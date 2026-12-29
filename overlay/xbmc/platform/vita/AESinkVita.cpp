/*
 *  Codi on Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "AESinkVita.h"

#include "BootLog.h"

#include "cores/AudioEngine/AESinkFactory.h"
#include "utils/log.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include <psp2/audioout.h>

namespace
{
constexpr unsigned int GRAIN = 2048; // 43 ms a 48 kHz: con 1024 bastava un ritardo di 21 ms per sentire un buco
const enum AEChannel STEREO[] = {AE_CH_FL, AE_CH_FR, AE_CH_NULL};
constexpr unsigned int RATES[] = {48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000};

/* Dice in boot.log se alle casse arriva davvero un suono: una riga quando cambia, piu' un riepilogo ogni 30 s. */
void Meter(const int16_t* data)
{
  static int peak, blocks, silent, state = -1;
  int now = 0;
  for (unsigned int i = 0; i < GRAIN * 2; i += 7)
    now = std::max(now, std::abs(static_cast<int>(data[i])));
  peak = std::max(peak, now);
  silent += now < 8;
  if (++blocks % 47) // circa due secondi
    return;
  static int seconds, lastPeak;
  lastPeak = std::max(lastPeak, peak);
  const int sound = peak >= 8;
  if (sound != state || ++seconds >= 15)
  {
    vita_bootlog("audio: %s, peak %d, silent blocks %d of %d", sound ? "sound" : "silence", lastPeak, silent, blocks);
    state = sound;
    seconds = lastPeak = silent = blocks = 0;
  }
  peak = 0;
}
} // namespace

void CAESinkVita::Register()
{
  AE::AESinkRegEntry entry;
  entry.sinkName = "VITA";
  entry.createFunc = CAESinkVita::Create;
  entry.enumerateFunc = CAESinkVita::Enumerate;
  AE::CAESinkFactory::RegisterSink(entry);
}

std::unique_ptr<IAESink> CAESinkVita::Create(std::string& device, AEAudioFormat& desiredFormat)
{
  auto sink = std::make_unique<CAESinkVita>();
  if (sink->Initialize(desiredFormat, device))
    return sink;
  return {};
}

void CAESinkVita::Enumerate(AEDeviceInfoList& list, bool force)
{
  CAEDeviceInfo info;
  info.m_deviceName = "main";
  info.m_displayName = "PS Vita";
  info.m_displayNameExtra = "Speakers / headphones";
  info.m_deviceType = AE_DEVTYPE_PCM;
  info.m_channels = STEREO;
  info.m_dataFormats.push_back(AE_FMT_S16NE);
  for (unsigned int rate : RATES)
    info.m_sampleRates.push_back(rate);
  list.push_back(info);
}

bool CAESinkVita::Initialize(AEAudioFormat& format, std::string& device)
{
  Deinitialize();
  m_rate = std::find(std::begin(RATES), std::end(RATES), format.m_sampleRate) != std::end(RATES)
               ? format.m_sampleRate
               : 48000;
  m_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, m_rate, SCE_AUDIO_OUT_MODE_STEREO);
  vita_bootlog("audio: port %#x, %u Hz", static_cast<unsigned>(m_port), m_rate);
  if (m_port < 0)
  {
    CLog::Log(LOGERROR, "AESinkVita: could not open the audio port ({:#x})", static_cast<unsigned>(m_port));
    return false;
  }
  int vol[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB};
  sceAudioOutSetVolume(
      m_port,
      static_cast<SceAudioOutChannelFlag>(SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH),
      vol);
  for (auto& b : m_buffers)
    b.assign(GRAIN * 2, 0);
  m_current = 0;
  m_filled = 0;

  format.m_dataFormat = AE_FMT_S16NE;
  format.m_sampleRate = m_rate;
  format.m_channelLayout = STEREO;
  format.m_frames = GRAIN;
  format.m_frameSize = 2 * sizeof(int16_t);
  return true;
}

void CAESinkVita::Deinitialize()
{
  if (m_port < 0)
    return;
  Drain();
  sceAudioOutReleasePort(m_port);
  m_port = -1;
}

double CAESinkVita::GetCacheTotal()
{
  return 2.0 * GRAIN / m_rate;
}

unsigned int CAESinkVita::AddPackets(uint8_t** data, unsigned int frames, unsigned int offset)
{
  if (m_port < 0)
    return 0;
  // La porta vuole blocchi interi, i pacchetti di Kodi spesso non lo sono (MP3 1152 campioni, AC3 1536): si suona
  // solo a blocco pieno. Riempire il resto di silenzio, come fino alla build 17, faceva gracchiare
  const unsigned int count = std::min(frames, GRAIN - m_filled);
  std::memcpy(m_buffers[m_current].data() + m_filled * 2, data[0] + offset * 4, count * 4);
  m_filled += count;
  if (m_filled == GRAIN && !Play())
  {
    m_filled -= count;
    return 0;
  }
  return count;
}

bool CAESinkVita::Play()
{
  Meter(m_buffers[m_current].data());
  if (sceAudioOutOutput(m_port, m_buffers[m_current].data()) < 0) // blocca finche' c'e' posto
    return false;
  m_current ^= 1;
  m_filled = 0;
  return true;
}

void CAESinkVita::GetDelay(AEDelayStatus& status)
{
  const int rest = m_port < 0 ? 0 : sceAudioOutGetRestSample(m_port);
  status.SetDelay(static_cast<double>(std::max(rest, 0) + m_filled) / m_rate);
}

void CAESinkVita::Drain()
{
  if (m_port < 0)
    return;
  if (m_filled) // l'ultimo pezzo: solo qui il resto e' silenzio
  {
    std::memset(m_buffers[m_current].data() + m_filled * 2, 0, (GRAIN - m_filled) * 4);
    Play();
    m_filled = 0;
  }
  sceAudioOutOutput(m_port, nullptr);
}
