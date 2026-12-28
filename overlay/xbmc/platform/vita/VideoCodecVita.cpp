/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "VideoCodecVita.h"

#include "BootLog.h"
#include "cores/VideoPlayer/Buffers/VideoBuffer.h"
#include "cores/VideoPlayer/DVDCodecs/DVDCodecs.h"
#include "cores/VideoPlayer/DVDCodecs/DVDFactoryCodec.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecFFmpeg.h"
#include "cores/VideoPlayer/Interface/DemuxPacket.h"
#include "cores/VideoPlayer/Interface/TimingConstants.h"
#include "cores/VideoPlayer/Process/ProcessInfo.h"
#include "utils/BitstreamConverter.h"
#include "utils/log.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <psp2/io/fcntl.h>
#include <psp2/kernel/dmac.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/sysmodule.h>

extern "C"
{
extern int vita_hw_video; // the setting
extern int vita_hw_state; // 0 not used yet, 1 the chip is decoding, 2 it was not possible
}

namespace
{
constexpr const char* MARKER = "ux0:data/kodi-spdw/hwvideo.try"; // still there at the next start: the console stopped
constexpr auto TYPE = SCE_VIDEODEC_TYPE_HW_AVCDEC;
constexpr size_t ROOM = 256;

std::atomic<bool> inUse{false}; // there is one chip

int Align(int v, int a)
{
  return (v + a - 1) & ~(a - 1);
}

class Bits
{
public:
  Bits(const uint8_t* d, size_t n)
  {
    for (size_t i = 0; i < n; i++) // without the bytes that keep start codes away
      if (!(i >= 2 && d[i] == 3 && d[i - 1] == 0 && d[i - 2] == 0))
        m_data.push_back(d[i]);
  }
  unsigned Get(int n)
  {
    unsigned v = 0;
    while (n--)
    {
      const size_t byte = m_at >> 3;
      v = v << 1 | (byte < m_data.size() ? m_data[byte] >> (7 - (m_at & 7)) & 1 : 0);
      m_at++;
    }
    return v;
  }
  unsigned Ue()
  {
    int zeros = 0;
    while (zeros < 32 && !Get(1))
    {
      zeros++;
      if (Over())
        return 0;
    }
    return zeros ? (1u << zeros) - 1 + Get(zeros) : 0;
  }
  int Se()
  {
    const unsigned v = Ue();
    return v & 1 ? static_cast<int>(v / 2 + 1) : -static_cast<int>(v / 2);
  }
  bool Over() const { return m_at > m_data.size() * 8; }

private:
  std::vector<uint8_t> m_data;
  size_t m_at = 0;
};

void SkipScaling(Bits& b, int size)
{
  int last = 8, next = 8;
  for (int i = 0; i < size; i++)
  {
    if (next)
      next = (last + b.Se() + 256) % 256;
    last = next ? next : last;
  }
}

int Allocate(const char* name, int size, void** base)
{
  // memory in one piece, which the chip needs; WinSystemVitaGLES leaves it free
  for (const auto type : {SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW})
  {
    const int unit = type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW ? 256 * 1024 : 1024 * 1024;
    const int block = sceKernelAllocMemBlock(name, type, Align(size, unit), nullptr);
    if (block >= 0)
    {
      if (sceKernelGetMemBlockBase(block, base) >= 0)
        return block;
      sceKernelFreeMemBlock(block);
    }
  }
  return -1;
}
} // namespace

CVideoCodecVita::CVideoCodecVita(CProcessInfo& processInfo) : CDVDVideoCodec(processInfo)
{
}

CVideoCodecVita::~CVideoCodecVita()
{
  Stop();
  if (m_owner)
    inUse = false;
}

std::unique_ptr<CDVDVideoCodec> CVideoCodecVita::Create(CProcessInfo& processInfo)
{
  return std::make_unique<CVideoCodecVita>(processInfo);
}

void CVideoCodecVita::Register()
{
  CDVDFactoryCodec::RegisterHWVideoCodec("vita", CVideoCodecVita::Create);
}

bool CVideoCodecVita::ParseSps(const uint8_t* data, size_t size, Sps& sps)
{
  if (size < 5 || (data[0] & 0x1F) != 7)
    return false;
  Bits b(data + 1, size - 1);
  sps = {};
  sps.profile = b.Get(8);
  b.Get(8);
  sps.level = b.Get(8);
  b.Ue();
  unsigned chroma = 1, depth = 0;
  for (const int p : {100, 110, 122, 244, 44, 83, 86, 118, 128, 138, 139, 134, 135})
    if (p == sps.profile)
    {
      chroma = b.Ue();
      if (chroma == 3)
        b.Get(1);
      depth = b.Ue() + b.Ue();
      b.Get(1);
      if (b.Get(1))
        for (int i = 0; i < (chroma == 3 ? 12 : 8); i++)
          if (b.Get(1))
            SkipScaling(b, i < 6 ? 16 : 64);
      break;
    }
  b.Ue();
  const unsigned order = b.Ue();
  if (order == 0)
    b.Ue();
  else if (order == 1)
  {
    b.Get(1);
    b.Se();
    b.Se();
    const unsigned n = b.Ue();
    if (n > 255)
      return false;
    for (unsigned i = 0; i < n; i++)
      b.Se();
  }
  sps.refs = b.Ue();
  b.Get(1);
  const unsigned w = b.Ue() + 1, h = b.Ue() + 1;
  const bool frames = b.Get(1);
  if (w > 256 || h > 256 || sps.refs > 16)
    return false;
  sps.width = w * 16;
  sps.height = h * 16 * (frames ? 1 : 2);
  if (!frames)
    b.Get(1);
  b.Get(1);
  if (b.Get(1))
  {
    const int y = frames ? 2 : 4;
    sps.left = b.Ue() * 2;
    sps.right = b.Ue() * 2;
    sps.top = b.Ue() * y;
    sps.bottom = b.Ue() * y;
  }
  sps.plain = chroma == 1 && depth == 0 && frames;
  return !b.Over() && sps.left + sps.right < sps.width && sps.top + sps.bottom < sps.height;
}

/* Looks for the description of the stream before the first picture. True if it is there and is a new one. */
bool CVideoCodecVita::FindSps(const uint8_t* d, size_t n, bool lengths)
{
  const uint8_t *from = nullptr, *to = nullptr;
  if (lengths) // avcC: version, profile, ..., number of SPS, length, SPS
  {
    if (n > 8 && (d[5] & 0x1F) > 0)
    {
      const size_t size = d[6] << 8 | d[7];
      if (8 + size <= n)
        from = d + 8, to = from + size;
    }
  }
  else
    for (size_t i = 0; i + 3 < n; i++)
      if (d[i] == 0 && d[i + 1] == 0 && d[i + 2] == 1)
      {
        const int type = d[i + 3] & 0x1F;
        if (from)
        {
          to = d + i;
          break;
        }
        if (type == 7)
          from = d + i + 3, to = d + n;
        else if (type >= 1 && type <= 5)
          break;
        i += 2;
      }
  if (!from)
    return false;
  while (to > from && to[-1] == 0)
    to--;
  if (m_spsBytes.size() == static_cast<size_t>(to - from) && !memcmp(m_spsBytes.data(), from, to - from))
    return false;
  Sps sps;
  if (!ParseSps(from, to - from, sps))
    return false;
  m_spsBytes.assign(from, to);
  m_sps = sps;
  return true;
}

const char* CVideoCodecVita::Unsupported() const
{
  if (m_sps.profile != 66 && m_sps.profile != 77 && m_sps.profile != 100)
    return "profile";
  if (!m_sps.plain)
    return "interlaced, or colours of more than 8 bits";
  if (m_sps.width > 1280 || m_sps.height > 720 + 16 || m_sps.width < 64 || m_sps.height < 64)
    return "size";
  return nullptr;
}

bool CVideoCodecVita::Open(CDVDStreamInfo& hints, CDVDCodecOptions& options)
{
  if (!vita_hw_video || hints.codec != AV_CODEC_ID_H264 || hints.cryptoSession || hints.stills || hints.ptsinvalid ||
      (hints.codecOptions & CODEC_FORCE_SOFTWARE))
    return false;
  m_hints = hints;
  const uint8_t* extra = hints.extradata.GetData();
  const size_t size = hints.extradata.GetSize();
  const bool lengths = extra && size > 7 && extra[0] == 1;
  if (extra && size > 4 && FindSps(extra, size, lengths))
    if (const char* why = Unsupported())
    {
      vita_bootlog("video chip: not for this stream (%s): %dx%d, profile %d", why, m_sps.width, m_sps.height, m_sps.profile);
      vita_hw_state = 2;
      return false;
    }
  if (lengths)
  {
    m_converter = std::make_unique<CBitstreamConverter>();
    if (!m_converter->Open(AV_CODEC_ID_H264, m_hints.extradata.GetData(), size, true))
      return false;
  }
  if (inUse.exchange(true))
  {
    vita_bootlog("video chip: busy");
    return false;
  }
  m_owner = true;
  sceSysmoduleLoadModule(SCE_SYSMODULE_AVCDEC);
  if (m_sps.width && !Start())
  {
    vita_hw_state = 2;
    return false; // the factory goes on with FFmpeg
  }
  m_processInfo.SetVideoDecoderName(GetName(), true);
  m_processInfo.SetVideoDeintMethod("none");
  return true;
}

bool CVideoCodecVita::Start()
{
  Stop();
  if (FILE* f = fopen(MARKER, "w"))
  {
    fclose(f);
    m_marker = true;
  }
  m_query.horizontal = m_sps.width;
  m_query.vertical = m_sps.height;
  m_query.numOfRefFrames = std::max(m_sps.refs, 2);
  SceVideodecQueryInitInfoHwAvcdec init{};
  init.size = sizeof(init);
  init.horizontal = m_query.horizontal;
  init.vertical = m_query.vertical;
  init.numOfRefFrames = m_query.numOfRefFrames;
  init.numOfStreams = 1;
  SceAvcdecDecoderInfo need{};
  const char* step = "library";
  int r = sceVideodecInitLibrary(TYPE, &init);
  m_library = r >= 0;
  if (r >= 0)
  {
    step = "memory size";
    r = sceAvcdecQueryDecoderMemSize(TYPE, &m_query, &need);
  }
  if (r >= 0)
  {
    step = "memory";
    void* base = nullptr;
    const unsigned size = Align(need.frameMemSize, 1024 * 1024);
    r = m_block = Allocate("video chip", size, &base);
    m_decoder.frameBuf.pBuf = base;
    m_decoder.frameBuf.size = size;
  }
  if (r >= 0)
  {
    step = "picture memory";
    m_pitch = Align(m_sps.width, 32);
    m_frameSize = m_pitch * m_sps.height * 3 / 2;
    void* base = nullptr;
    r = m_frameBlock = Allocate("video picture", m_frameSize, &base);
    m_frame = static_cast<uint8_t*>(base);
  }
  if (r >= 0)
  {
    step = "decoder";
    r = sceAvcdecCreateDecoder(TYPE, &m_decoder, &m_query);
    m_created = r >= 0;
  }
  vita_bootlog("video chip: %s %dx%d, profile %d, level %d, %d references, %d KB (0x%08X)", r >= 0 ? "ready for" : step,
               m_sps.width, m_sps.height, m_sps.profile, m_sps.level, static_cast<int>(m_query.numOfRefFrames),
               static_cast<int>(need.frameMemSize / 1024), r);
  if (r < 0)
  {
    Stop();
    return false;
  }
  m_processInfo.SetVideoPixelFormat("yuv420p");
  m_processInfo.SetVideoDimensions(m_sps.width - m_sps.left - m_sps.right, m_sps.height - m_sps.top - m_sps.bottom);
  m_waitKey = true;
  m_silent = m_errors = 0;
  return true;
}

void CVideoCodecVita::Stop()
{
  if (m_created)
    sceAvcdecDeleteDecoder(&m_decoder);
  m_created = false;
  if (m_library)
    sceVideodecTermLibrary(TYPE);
  m_library = false;
  for (int* block : {&m_block, &m_frameBlock})
  {
    if (*block >= 0)
      sceKernelFreeMemBlock(*block);
    *block = -1;
  }
  m_decoder = {};
  m_frame = nullptr;
  m_pending = false;
  m_times.clear();
  if (m_pictures)
    vita_bootlog("video chip: %d pictures, %.1f ms each, and %.1f ms to copy", m_pictures,
                 m_time / 1000.0 / m_pictures, m_copyTime / 1000.0 / m_pictures);
  m_pictures = 0;
  m_time = m_copyTime = 0;
  if (m_marker)
    sceIoRemove(MARKER);
  m_marker = false;
}

CDVDVideoCodec::VCReturn CVideoCodecVita::Software(const char* why)
{
  vita_bootlog("video chip: %s, going on with the processor", why);
  vita_hw_state = 2;
  Stop();
  m_hints.codecOptions |= CODEC_FORCE_SOFTWARE;
  m_software = std::make_unique<CDVDVideoCodecFFmpeg>(m_processInfo);
  CDVDCodecOptions options;
  if (!m_software->Open(m_hints, options))
    return VC_FATAL;
  // nothing was shown yet: it starts from the same point
  for (auto& p : m_history)
  {
    DemuxPacket packet;
    packet.pData = p.data.data();
    packet.iSize = p.data.size();
    packet.pts = p.pts;
    packet.dts = p.dts;
    packet.duration = p.duration;
    packet.recoveryPoint = p.key;
    m_software->AddData(packet);
    packet.pData = nullptr;
  }
  m_history.clear();
  return VC_BUFFER;
}

bool CVideoCodecVita::AddData(const DemuxPacket& packet)
{
  if (m_software)
    return m_software->AddData(packet);
  if (!packet.pData || packet.iSize <= 0)
    return true;
  if (m_eof)
    Reset();
  if (m_pending) // the last one is still waiting: the player asks again
    return false;

  const uint8_t* data = packet.pData;
  size_t size = packet.iSize;
  if (m_converter)
  {
    if (!m_converter->Convert(packet.pData, packet.iSize))
      return true;
    data = m_converter->GetConvertBuffer();
    size = m_converter->GetConvertSize();
  }
  if (!m_proven && m_history.size() < 90)
    m_history.push_back({std::vector<uint8_t>(packet.pData, packet.pData + packet.iSize), packet.pts, packet.dts,
                         packet.duration, packet.recoveryPoint});

  const bool fresh = FindSps(data, size, false);
  if (fresh || !m_created)
  {
    if (!m_spsBytes.size())
    {
      if (++m_silent > 300)
        Software("no description of the stream");
      return true;
    }
    const char* why = Unsupported();
    if (why || !Start())
    {
      const bool late = m_proven; // the packets of before are gone, this one is not
      Software(why ? why : "it did not start");
      if (late && m_software)
        m_software->AddData(packet);
      return true;
    }
  }
  if (m_waitKey && !packet.recoveryPoint)
  {
    if (++m_silent > 300)
      Software("no key frame");
    return true;
  }
  m_waitKey = false;

  if (m_unit.size() < size + ROOM)
    m_unit.resize(size + ROOM + size / 4);
  memcpy(m_unit.data(), data, size);
  memset(m_unit.data() + size, 0, ROOM);
  m_unitSize = size;
  const double time = packet.pts != DVD_NOPTS_VALUE ? packet.pts : packet.dts;
  if (time != DVD_NOPTS_VALUE)
    m_times.insert(time);
  m_pending = true;
  return true;
}

void CVideoCodecVita::Reset()
{
  if (m_software)
    return m_software->Reset();
  m_pending = false;
  m_eof = false;
  m_times.clear();
  m_history.clear();
  m_waitKey = true;
  m_silent = 0;
  if (!m_created)
    return;
  // a new decoder in the same memory: nothing of the old position is left in it
  sceAvcdecDeleteDecoder(&m_decoder);
  const SceAvcdecBuf memory = m_decoder.frameBuf;
  m_decoder = {};
  m_decoder.frameBuf = memory;
  m_created = sceAvcdecCreateDecoder(TYPE, &m_decoder, &m_query) >= 0;
  if (!m_created)
    Software("it did not start again");
}

void CVideoCodecVita::Good()
{
  vita_hw_state = 1;
  if (!m_proven)
    vita_bootlog("video chip: first picture");
  m_proven = true;
  m_history.clear();
  if (m_marker && m_pictures >= 25)
  {
    sceIoRemove(MARKER);
    m_marker = false;
  }
}

CDVDVideoCodec::VCReturn CVideoCodecVita::Decode(bool stop, VideoPicture* picture)
{
  SceAvcdecPicture out{};
  out.size = sizeof(out);
  out.frame.pixelType = SCE_AVCDEC_PIXELFORMAT_YUV420_RASTER;
  out.frame.framePitch = m_pitch;
  out.frame.frameWidth = m_sps.width;
  out.frame.frameHeight = m_sps.height;
  out.frame.pPicture[0] = m_frame;
  SceAvcdecPicture* list[1] = {&out};
  SceAvcdecArrayPicture array{};
  array.numOfElm = 1;
  array.pPicture = list;

  const uint64_t start = sceKernelGetProcessTimeWide();
  int r;
  if (stop)
    r = sceAvcdecDecodeStop(&m_decoder, &array);
  else
  {
    SceAvcdecAu au{};
    au.es.pBuf = m_unit.data();
    au.es.size = m_unitSize;
    au.pts.upper = au.pts.lower = au.dts.upper = au.dts.lower = 0xFFFFFFFF; // the order is enough: see m_times
    r = sceAvcdecDecode(&m_decoder, &au, &array);
    if (r != static_cast<int>(SCE_AVCDEC_ERROR_ES_BUFFER_FULL))
      m_pending = false; // otherwise it is given again
    else if (!array.numOfOutput)
      m_pending = false; // full, and nothing to take away: it would never end
  }
  m_time += sceKernelGetProcessTimeWide() - start;

  if (array.numOfOutput)
  {
    m_errors = m_silent = 0;
    m_pictures++;
    if (!Fill(picture, out))
      return VC_ERROR;
    Good();
    return VC_PICTURE;
  }
  if (stop)
    return VC_EOF;
  m_silent++;
  if (r < 0 && ++m_errors <= 5)
    vita_bootlog("video chip: error 0x%08X, %d bytes", r, static_cast<int>(m_unitSize));
  if (m_errors > 20 || m_silent > 60)
    return Software(r < 0 ? "too many errors" : "no pictures");
  return VC_BUFFER;
}

bool CVideoCodecVita::Fill(VideoPicture* picture, const SceAvcdecPicture& out)
{
  picture->Reset();
  CVideoBuffer* buffer =
      m_processInfo.GetVideoBufferManager().Get(AV_PIX_FMT_YUV420P, m_frameSize + 64, nullptr);
  if (!buffer)
  {
    CLog::Log(LOGERROR, "CVideoCodecVita: no memory for a picture");
    return false;
  }
  picture->videoBuffer = buffer;
  const int w = m_sps.width - m_sps.left - m_sps.right, h = m_sps.height - m_sps.top - m_sps.bottom;
  uint8_t* base = buffer->GetMemPtr();
  const int shift = (64 - (reinterpret_cast<uintptr_t>(base) & 63)) & 63; // whole cache lines
  const int luma = m_pitch * m_sps.height, chroma = luma / 4;
  const int strides[YuvImage::MAX_PLANES] = {m_pitch, m_pitch / 2, m_pitch / 2};
  const int half = m_sps.top / 2 * m_pitch / 2 + m_sps.left / 2;
  const int offsets[YuvImage::MAX_PLANES] = {shift + m_sps.top * m_pitch + m_sps.left, shift + luma + half,
                                             shift + luma + chroma + half};
  buffer->SetPixelFormat(AV_PIX_FMT_YUV420P);
  buffer->SetDimensions(w, h, strides, offsets);
  if (!(m_flags & DVD_CODEC_CTRL_DROP))
  {
    // the processor reads that memory very slowly: another part of the console moves it
    const uint64_t start = sceKernelGetProcessTimeWide();
    if (sceDmacMemcpy(base + shift, m_frame, m_frameSize) < 0)
      memcpy(base + shift, m_frame, m_frameSize);
    m_copyTime += sceKernelGetProcessTimeWide() - start;
  }

  picture->iWidth = w;
  picture->iHeight = h;
  double aspect = m_hints.aspect > 0 ? m_hints.aspect : static_cast<double>(w) / h;
  if (aspect < 0.2 || aspect > 6)
    aspect = static_cast<double>(w) / h;
  picture->iDisplayHeight = h;
  picture->iDisplayWidth = static_cast<int>(lrint(h * aspect)) & -3;
  if (picture->iDisplayWidth > picture->iWidth)
  {
    picture->iDisplayWidth = w;
    picture->iDisplayHeight = static_cast<int>(lrint(w / aspect)) & -3;
  }
  picture->pixelFormat = AV_PIX_FMT_YUV420P;
  picture->color_space = m_hints.colorSpace;
  picture->color_range = m_hints.colorRange == AVCOL_RANGE_JPEG;
  picture->color_primaries = m_hints.colorPrimaries;
  picture->m_originalColorPrimaries = m_hints.colorPrimaries;
  picture->color_transfer = m_hints.colorTransferCharacteristic;
  picture->chroma_position = AVCHROMA_LOC_LEFT;
  picture->colorBits = 8;
  picture->iRepeatPicture = 0;
  picture->iFlags = m_flags & DVD_CODEC_CTRL_DROP ? DVP_FLAG_DROPPED : 0;
  picture->dts = DVD_NOPTS_VALUE;
  picture->pts = DVD_NOPTS_VALUE;
  if (!m_times.empty())
  {
    picture->pts = *m_times.begin();
    m_times.erase(m_times.begin());
  }
  while (m_times.size() > 40) // times of frames that never came out
    m_times.erase(m_times.begin());
  return true;
}

CDVDVideoCodec::VCReturn CVideoCodecVita::GetPicture(VideoPicture* picture)
{
  if (m_software)
    return m_software->GetPicture(picture);
  if (m_eof)
    return VC_EOF;
  if (m_pending)
    return Decode(false, picture);
  if ((m_flags & DVD_CODEC_CTRL_DRAIN) && m_created && m_proven)
  {
    const VCReturn r = Decode(true, picture);
    m_eof = r == VC_EOF;
    return r;
  }
  return m_flags & DVD_CODEC_CTRL_DRAIN ? VC_EOF : VC_BUFFER;
}

void CVideoCodecVita::SetSpeed(int speed)
{
  if (m_software)
    m_software->SetSpeed(speed);
}

const char* CVideoCodecVita::GetName()
{
  return m_software ? m_software->GetName() : "vita-h264";
}

bool CVideoCodecVita::GetCodecStats(double& pts, int& dropped, int& skipped)
{
  return m_software ? m_software->GetCodecStats(pts, dropped, skipped)
                    : CDVDVideoCodec::GetCodecStats(pts, dropped, skipped);
}

void CVideoCodecVita::SetCodecControl(int flags)
{
  m_flags = flags;
  if (m_software)
    m_software->SetCodecControl(flags);
}
