/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "PlatformVita.h"

#include "AESinkVita.h"
#include "BootLog.h"
#include "ServicesVita.h"
#include "VideoCodecVita.h"
#include "windowing/vita/WinSystemVitaGLES.h"

#include <cstdlib>

CPlatform* CPlatform::CreateInstance()
{
  return new CPlatformVita();
}

bool CPlatformVita::InitStageOne()
{
  vita_bootlog("platform: stage one");
  if (!CPlatformPosix::InitStageOne())
    return false;
  setenv("OS", "Linux", 1); // gli addon Python controllano questa variabile
  VITA::RegisterServices();
  CWinSystemVitaGLES::Register();
  CAESinkVita::Register();
  CVideoCodecVita::Register();
  vita_bootlog("platform: graphics and audio registered");
  return true;
}
