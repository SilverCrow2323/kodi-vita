/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "WinSystemVitaGLES.h"

#include "WinEventsVita.h"
#include "cores/RetroPlayer/process/RPProcessInfo.h"
#include "cores/VideoPlayer/DVDCodecs/DVDFactoryCodec.h"
#include "cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.h"
#include "cores/VideoPlayer/VideoRenderers/RenderFactory.h"
#include "platform/vita/BootLog.h"
#include "platform/vita/Standstill.h"
#include "settings/DisplaySettings.h"
#include "utils/XTimeUtils.h"
#include "windowing/GraphicContext.h"
#include "windowing/WindowSystemFactory.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>

#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <vitaGL.h>

namespace
{
constexpr int WIDTH = 960;
constexpr int HEIGHT = 544;
constexpr float REFRESH = 59.94f;
constexpr int VIDEO_CHIP = 20 * 1024 * 1024; // memory in one piece for VideoCodecVita.cpp
constexpr int RAM_THRESHOLD = 44 * 1024 * 1024; // RAM utente da lasciare fuori dai pool di vitaGL
std::atomic<bool> g_keepAwake{false};

class CScreenSaverVita : public KODI::WINDOWING::IOSScreenSaver
{
public:
  void Inhibit() override { g_keepAwake = true; }
  void Uninhibit() override { g_keepAwake = false; }
};
} // namespace

std::unique_ptr<KODI::WINDOWING::IOSScreenSaver> CWinSystemVitaGLES::GetOSScreenSaverImpl()
{
  return std::make_unique<CScreenSaverVita>();
}

bool CWinSystemVitaGLES::m_glReady = false;

CWinSystemVitaGLES::CWinSystemVitaGLES()
{
  m_winEvents = std::make_unique<CWinEventsVita>();
}

void CWinSystemVitaGLES::Register()
{
  KODI::WINDOWING::CWindowSystemFactory::RegisterWindowSystem(CreateWinSystem, "vita");
}

std::unique_ptr<CWinSystemBase> CWinSystemVitaGLES::CreateWinSystem()
{
  return std::make_unique<CWinSystemVitaGLES>();
}

bool CWinSystemVitaGLES::InitWindowSystem()
{
  if (!m_glReady) // vitaGL si inizializza una sola volta per processo
  {
    SceIoStat st;
    if (sceIoGetstat("ur0:data/libshacccg.suprx", &st) < 0 &&
        sceIoGetstat("ur0:data/external/libshacccg.suprx", &st) < 0)
    {
      vita_bootlog("ERROR: libshacccg.suprx is missing (install it with ShaRKBR33D)");
      return false;
    }
    vita_bootlog("vitaGL: init");
    vglUseTripleBuffering(GL_FALSE);
    vita_bootlog("libshacccg.suprx: %lld bytes", static_cast<long long>(st.st_size));
    const bool ok = vglInitWithCustomThreshold(0, WIDTH, HEIGHT, RAM_THRESHOLD, 0, VIDEO_CHIP, 0, SCE_GXM_MULTISAMPLE_NONE);
    vita_bootlog("vitaGL: result %d", ok);
    m_glReady = true;
    const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    vita_bootlog("vitaGL: ready (%s)", version ? version : "?");
    glClearColor(0.05f, 0.05f, 0.10f, 1.0f); // primo fotogramma: prova che siamo vivi
    glClear(GL_COLOR_BUFFER_BIT);
    vglSwapBuffers(GL_FALSE);
    vita_frame_drawn();
    vita_bootlog("vitaGL: first frame");
  }
  VIDEOPLAYER::CRendererFactory::ClearRenderer();
  CDVDFactoryCodec::ClearHWAccels();
  CLinuxRendererGLES::Register();
  return CWinSystemBase::InitWindowSystem();
}

bool CWinSystemVitaGLES::DestroyWindowSystem()
{
  return CWinSystemBase::DestroyWindowSystem();
}

bool CWinSystemVitaGLES::CreateNewWindow(const std::string& name, bool fullScreen, RESOLUTION_INFO& res)
{
  m_nWidth = WIDTH;
  m_nHeight = HEIGHT;
  m_fRefreshRate = REFRESH;
  m_bFullScreen = true;
  m_bWindowCreated = true;
  return true;
}

bool CWinSystemVitaGLES::SetFullScreen(bool fullScreen, RESOLUTION_INFO& res, bool blankOtherDisplays)
{
  CreateNewWindow("", true, res);
  CRenderSystemGLES::ResetRenderSystem(WIDTH, HEIGHT);
  return true;
}

void CWinSystemVitaGLES::UpdateResolutions()
{
  CWinSystemBase::UpdateResolutions();
  UpdateDesktopResolution(CDisplaySettings::GetInstance().GetResolutionInfo(RES_DESKTOP), "PS Vita",
                          WIDTH, HEIGHT, REFRESH, 0);
}

void CWinSystemVitaGLES::SetVSyncImpl(bool enable)
{
  vglWaitVblankStart(enable ? GL_TRUE : GL_FALSE);
}

void CWinSystemVitaGLES::PresentRender(bool rendered, bool videoLayer)
{
  if (!m_bRenderCreated)
    return;
  if (g_keepAwake)
    sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
  vita_frame_drawn(); // also when nothing on the screen has changed: the interface is alive
  if (rendered || videoLayer)
  {
    static bool first = true;
    static int frames = 0;
    ++frames;
    // ogni 30 s: se Kodi si chiude da solo, le ultime righe dicono com'erano messe memoria e thread
    static SceUInt64 last = 0;
    const SceUInt64 now = sceKernelGetProcessTimeWide();
    if (now - last > 30000000)
    {
      last = now;
      vita_memory_status(frames);
    }
    vglSwapBuffers(GL_FALSE);
    if (first)
    {
      first = false;
      vita_bootlog("Kodi: first interface frame");
    }
  }
  else
    KODI::TIME::Sleep(std::chrono::milliseconds(10));
}

void CWinSystemVitaGLES::Register(IDispResource* resource)
{
  std::unique_lock<CCriticalSection> lock(m_resourceSection);
  m_resources.push_back(resource);
}

void CWinSystemVitaGLES::Unregister(IDispResource* resource)
{
  std::unique_lock<CCriticalSection> lock(m_resourceSection);
  m_resources.erase(std::remove(m_resources.begin(), m_resources.end(), resource), m_resources.end());
}
