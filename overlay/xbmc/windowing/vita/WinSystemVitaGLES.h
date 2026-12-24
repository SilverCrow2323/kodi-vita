/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include "rendering/gles/RenderSystemGLES.h"
#include "threads/CriticalSection.h"
#include "windowing/WinSystem.h"

#include <memory>
#include <string>
#include <vector>

class CWinSystemVitaGLES : public CWinSystemBase, public CRenderSystemGLES
{
public:
  CWinSystemVitaGLES();
  static void Register();
  static std::unique_ptr<CWinSystemBase> CreateWinSystem();

  CRenderSystemBase* GetRenderSystem() override { return this; }
  const std::string GetName() override { return "vita"; }
  bool InitWindowSystem() override;
  bool DestroyWindowSystem() override;
  bool CreateNewWindow(const std::string& name, bool fullScreen, RESOLUTION_INFO& res) override;
  bool ResizeWindow(int newWidth, int newHeight, int newLeft, int newTop) override { return true; }
  bool SetFullScreen(bool fullScreen, RESOLUTION_INFO& res, bool blankOtherDisplays) override;
  void UpdateResolutions() override;
  bool CanDoWindowed() override { return false; }
  bool HasCursor() override { return false; }
  int NoOfBuffers() override { return 2; }
  bool MessagePump() override { return m_winEvents->MessagePump(); }
  void Register(IDispResource* resource) override;
  void Unregister(IDispResource* resource) override;
  void PresentRender(bool rendered, bool videoLayer) override;

protected:
  std::unique_ptr<KODI::WINDOWING::IOSScreenSaver> GetOSScreenSaverImpl() override;
  void SetVSyncImpl(bool enable) override;
  void PresentRenderImpl(bool rendered) override {}

private:
  static bool m_glReady;
  CCriticalSection m_resourceSection;
  std::vector<IDispResource*> m_resources;
};
