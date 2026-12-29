/*
 *  Codi on Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include "cores/AudioEngine/Interfaces/AESink.h"
#include "cores/AudioEngine/Utils/AEDeviceInfo.h"

#include <memory>
#include <string>
#include <vector>

class CAESinkVita : public IAESink
{
public:
  ~CAESinkVita() override { Deinitialize(); }
  static void Register();
  static std::unique_ptr<IAESink> Create(std::string& device, AEAudioFormat& desiredFormat);
  static void Enumerate(AEDeviceInfoList& list, bool force);

  const char* GetName() override { return "VITA"; }
  bool Initialize(AEAudioFormat& format, std::string& device) override;
  void Deinitialize() override;
  double GetCacheTotal() override;
  unsigned int AddPackets(uint8_t** data, unsigned int frames, unsigned int offset) override;
  void GetDelay(AEDelayStatus& status) override;
  void Drain() override;

private:
  bool Play();
  int m_port = -1;
  unsigned int m_rate = 48000;
  std::vector<int16_t> m_buffers[2]; // sceAudioOut legge il buffer dopo il ritorno: ne servono due
  int m_current = 0;
  unsigned int m_filled = 0; // campioni gia' nel blocco che si sta riempiendo
};
