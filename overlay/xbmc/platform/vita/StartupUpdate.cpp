/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "StartupUpdate.h"

#include "BootLog.h"
#include "BootScreen.h"
#include "ServiceBroker.h"
#include "Tweaks.h"
#include "addons/AddonInstaller.h"
#include "addons/AddonManager.h"
#include "addons/Repository.h"
#include "addons/RepositoryUpdater.h"
#include "addons/addoninfo/AddonInfo.h"
#include "addons/addoninfo/AddonType.h"
#include "interfaces/generic/ScriptInvocationManager.h"
#include "messaging/ApplicationMessenger.h"
#include "pvr/PVRManager.h"
#include "threads/CriticalSection.h"
#include "utils/StringUtils.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/netctl.h>

extern "C" int vita_safe_start; // main.cpp

using namespace ADDON;

namespace
{
constexpr const char* DATA = "ux0:data/kodi-spdw";

/* What is going on, for BootScreen.c. The work counts from 0 to 90, as the steps do. */
struct Progress
{
  float from = 0, to = 90;
  std::atomic<bool> stop{false}, done{false};

  void Step(const std::string& text, float a, float b)
  {
    from = a;
    to = b;
    vita_boot_step(45 + static_cast<int>(b * 0.33f), text.c_str());
    vita_updatelog("%s", text.c_str());
  }
  void Detail(const std::string& text, float at) { vita_boot_item((at - from) / (to - from), text.c_str()); }
  void Note(const std::string& text) { vita_updatelog("      %s", text.c_str()); }
};

std::shared_ptr<Progress> progress; // esiste solo se in questo avvio si aggiorna

bool Exists(const std::string& path)
{
  SceIoStat st;
  return sceIoGetstat(path.c_str(), &st) >= 0;
}

bool Online()
{
  int state = 0;
  return sceNetCtlInetGetState(&state) >= 0 && state == SCE_NETCTL_STATE_CONNECTED;
}

void Pause(int ms)
{
  sceKernelDelayThread(ms * 1000);
}

void SaveTime()
{
  if (FILE* f = fopen("ux0:data/kodi-spdw/last_update.txt", "w"))
  {
    fprintf(f, "%lld %s\n", static_cast<long long>(time(nullptr)), SPDW_BUILD);
    fclose(f);
  }
}

bool IsDue()
{
  const int mode = VITA::UpdateMode();
  if (Exists("ux0:data/kodi-spdw/update.now"))
  {
    sceIoRemove("ux0:data/kodi-spdw/update.now");
    return true;
  }
  if (mode != VITA::UPDATE_DAILY)
    return mode == VITA::UPDATE_ALWAYS;
  long long last = 0;
  if (FILE* f = fopen("ux0:data/kodi-spdw/last_update.txt", "r"))
  {
    char build[16] = "";
    if (fscanf(f, "%lld %15s", &last, build) != 2 || strcmp(build, SPDW_BUILD)) // a new build prepares its own things
      last = 0;
    fclose(f);
  }
  const long long passed = time(nullptr) - last;
  return passed < 0 || passed > 20 * 3600;
}

void Repositories(Progress& p)
{
  VECADDONS repos;
  CServiceBroker::GetAddonMgr().GetAddons(repos, AddonType::REPOSITORY);
  const float size = repos.empty() ? 0 : 40.0f / repos.size();
  for (size_t i = 0; i < repos.size() && !p.stop; i++)
  {
    p.Detail(StringUtils::Format("{} ({} of {})", repos[i]->Name(), i + 1, repos.size()), 5 + i * size);
    const auto start = sceKernelGetProcessTimeWide();
    const bool ok = CRepositoryUpdater::UpdateNow(std::static_pointer_cast<CRepository>(repos[i]));
    p.Note(StringUtils::Format("{}: {} ({:.1f} s)", repos[i]->Name(), ok ? "checked" : "could not be reached",
                               (sceKernelGetProcessTimeWide() - start) / 1e6));
  }
}

void Addons(Progress& p)
{
  auto& manager = CServiceBroker::GetAddonMgr();
  auto& installer = CAddonInstaller::GetInstance();
  const VECADDONS updates = manager.GetAvailableUpdates();
  if (updates.empty())
  {
    p.Note("All add-ons and dependencies are up to date");
    return;
  }
  p.Note(StringUtils::Format("{} updates found", updates.size()));
  const float size = 30.0f / updates.size();
  for (size_t i = 0; i < updates.size() && !p.stop; i++)
  {
    const auto& a = updates[i];
    const std::string name = StringUtils::Format("{} {}", a->Name(), a->Version().asString());
    const float base = 45 + i * size;
    p.Detail(StringUtils::Format("{} ({} of {})", name, i + 1, updates.size()), base);
    bool ok = installer.InstallOrUpdate(a->ID(), BackgroundJob::CHOICE_YES, ModalJob::CHOICE_NO);
    while (ok && installer.HasJob(a->ID()) && !p.stop)
    {
      unsigned int percent = 0;
      bool downloaded = false;
      if (installer.GetProgress(a->ID(), percent, downloaded))
        p.Detail(StringUtils::Format("{} ({} of {}) - {}", name, i + 1, updates.size(),
                                     downloaded ? "installing" : StringUtils::Format("downloading {}%", percent)),
                 base + size * (downloaded ? 0.75f : percent / 150.0f));
      Pause(150);
    }
    if (p.stop)
      break;
    AddonPtr now;
    ok = ok && manager.GetAddon(a->ID(), now, OnlyEnabled::CHOICE_NO) && now->Version() == a->Version();
    p.Note(name + (ok ? ": updated" : ": could not be updated"));
  }
}

void Prepare(Progress& p)
{
  constexpr const char* STATE = "ux0:data/kodi-spdw/temp/prepare.progress";
  constexpr const char* STOP = "ux0:data/kodi-spdw/temp/prepare.stop";
  sceIoRemove(STATE);
  sceIoRemove(STOP);
  auto& scripts = CScriptInvocationManager::GetInstance();
  const std::string path = "special://xbmc/system/spdw/prepare.py";
  const int id = scripts.ExecuteAsync(path, AddonPtr(), {path, DATA});
  int done = 0, total = 0;
  char name[128] = "";
  const auto read = [&]
  {
    if (FILE* f = fopen(STATE, "r"))
    {
      if (fscanf(f, "%d|%d|%127[^\n]", &done, &total, name) < 3)
        name[0] = 0;
      fclose(f);
    }
  };
  while (id >= 0 && scripts.IsRunning(id))
  {
    if (p.stop && !Exists(STOP))
      if (FILE* f = fopen(STOP, "w"))
        fclose(f);
    read();
    if (total > 0)
      p.Detail(StringUtils::Format("{} (file {} of {})", name, done, total), 75 + 15.0f * done / total);
    Pause(200);
  }
  read();
  p.Note(StringUtils::Format("Add-on code: {}", name[0] ? name : "nothing to prepare"));
}

void CleanUp(Progress& p)
{
  // gli zip gia' installati restano in addons/packages e occupano solo spazio
  int files = 0;
  long long bytes = 0;
  const std::string folder = std::string(DATA) + "/addons/packages";
  const SceUID d = sceIoDopen(folder.c_str());
  SceIoDirent e{};
  while (d >= 0 && sceIoDread(d, &e) > 0)
  {
    const std::string file = e.d_name;
    if (StringUtils::EndsWithNoCase(file, ".zip") && sceIoRemove((folder + "/" + file).c_str()) >= 0)
    {
      files++;
      bytes += e.d_stat.st_size;
    }
    e = {};
  }
  if (d >= 0)
    sceIoDclose(d);
  if (files)
    p.Note(StringUtils::Format("{} old packages removed, {} MB", files, bytes >> 20));
}

void Work(const std::shared_ptr<Progress>& p)
{
  vita_thread_name("Start-up update");
  const auto start = sceKernelGetProcessTimeWide();
  try
  {
    p->Step("Waiting for the network", 0, 5);
    for (int i = 0; i < 80 && !Online() && !p->stop; i++)
      Pause(100);
    const bool online = Online();
    if (online)
    {
      p->Step("Checking repositories", 5, 45);
      Repositories(*p);
      if (!p->stop)
      {
        p->Step("Updating add-ons and dependencies", 45, 75);
        Addons(*p);
      }
    }
    else
      p->Note("No connection: updates skipped");
    if (!p->stop)
    {
      p->Step("Preparing add-ons for a faster start", 75, 90);
      Prepare(*p);
      CleanUp(*p);
      if (online && !p->stop)
        SaveTime();
    }
  }
  catch (const std::exception& e)
  {
    p->Note(StringUtils::Format("Error: {}", e.what()));
  }
  vita_updatelog("%s after %.1f s", p->stop ? "Stopped by the user" : "Finished",
                 (sceKernelGetProcessTimeWide() - start) / 1e6);
  p->done = true;
}

/* Senza una playlist attiva i canali non arriveranno mai: inutile aspettarli. */
bool HasTvSource()
{
  AddonPtr addon;
  if (!CServiceBroker::GetAddonMgr().GetAddon("pvr.iptvsimple", addon, OnlyEnabled::CHOICE_YES))
    return false;
  for (const AddonInstanceId id : addon->GetKnownInstanceIds())
  {
    bool enabled = false;
    if (addon->GetSettingBool(ADDON_SETTING_INSTANCE_ENABLED_VALUE, enabled, id) && enabled)
      return true;
  }
  return false;
}

/* Waits for the work to end, or for the user to press Circle. */
template<typename F>
void Wait(Progress& p, F finished)
{
  vita_boot_hint("Circle: skip");
  while (!finished() && !p.stop)
  {
    CServiceBroker::GetAppMessenger()->ProcessMessages();
    SceCtrlData pad{};
    if (sceCtrlPeekBufferPositive(0, &pad, 1) >= 0 && (pad.buttons & SCE_CTRL_CIRCLE))
      p.stop = true;
    Pause(8);
  }
  vita_boot_hint("");
}
} // namespace

void VITA::StartupUpdate()
{
  VITA::ApplyUpdateMode();
  if (vita_safe_start || !IsDue())
    return;
  // il registro tiene solo gli ultimi avvii
  SceIoStat st;
  if (sceIoGetstat("ux0:data/kodi-spdw/update.log", &st) >= 0 && st.st_size > 64 * 1024)
    sceIoRemove("ux0:data/kodi-spdw/update.log");
  vita_updatelog("===== Start-up update, build " SPDW_BUILD " =====");
  vita_bootlog("start-up update: begin");
  progress = std::make_shared<Progress>();
  try
  {
    auto p = progress;
    std::thread([p] { Work(p); }).detach();
    Wait(*progress, [&] { return progress->done.load(); });
  }
  catch (const std::exception& e)
  {
    vita_updatelog("Not possible: %s", e.what());
    progress.reset();
  }
  vita_bootlog("start-up update: end");
}

void VITA::StartupUpdateFinish()
{
  if (!progress)
    return;
  auto& pvr = CServiceBroker::GetPVRManager();
  if (!progress->stop && HasTvSource())
  {
    progress->done = false;
    vita_boot_step(99, "TV channels");
    const auto start = sceKernelGetProcessTimeWide();
    Wait(*progress, [&] { return pvr.IsStarted() || sceKernelGetProcessTimeWide() - start > 15000000; });
    vita_updatelog("      TV %s after %.1f s", pvr.IsStarted() ? "ready" : "not ready",
                   (sceKernelGetProcessTimeWide() - start) / 1e6);
  }
  progress.reset();
}
