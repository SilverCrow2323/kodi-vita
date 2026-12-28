/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "Extras.h"

#include "BootLog.h"
#include "ServiceBroker.h"
#include "addons/AddonInstaller.h"
#include "addons/AddonManager.h"
#include "addons/Repository.h"
#include "addons/RepositoryUpdater.h"
#include "addons/addoninfo/AddonInfo.h"
#include "addons/addoninfo/AddonType.h"
#include "application/ApplicationComponents.h"
#include "application/ApplicationSkinHandling.h"
#include "guilib/GUIKeyboardFactory.h"
#include "interfaces/generic/ScriptInvocationManager.h"
#include "utils/StringUtils.h"
#include "utils/Variant.h"

#include <atomic>
#include <cstdio>
#include <mutex>
#include <thread>

#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>

using namespace ADDON;

namespace
{
constexpr const char* IPTV = "pvr.iptvsimple";
constexpr const char* DATA = "ux0:data/kodi-spdw";

std::mutex lock;
std::string notes[VITA::EXTRAS_COUNT]; // progress or outcome
std::atomic<int> working{-1};
int asked = -1; // chosen once: the second time removes it

void Note(int i, const std::string& text)
{
  std::unique_lock<std::mutex> l(lock);
  notes[i] = text;
}

AddonPtr Installed(const std::string& id)
{
  AddonPtr addon;
  CServiceBroker::GetAddonMgr().GetAddon(id, addon, OnlyEnabled::CHOICE_NO);
  return addon;
}

bool Read(const std::string& id)
{
  auto& manager = CServiceBroker::GetAddonMgr();
  const AddonPtr repo = Installed(id);
  if (!repo)
    return false;
  if (manager.IsAddonDisabled(id))
    manager.EnableAddon(id);
  return CRepositoryUpdater::UpdateNow(std::static_pointer_cast<CRepository>(repo));
}

/* Downloads and installs, with what it needs. */
bool Fetch(int i, const std::string& id)
{
  auto& installer = CAddonInstaller::GetInstance();
  if (!installer.InstallOrUpdate(id, BackgroundJob::CHOICE_YES, ModalJob::CHOICE_NO))
    return false;
  sceKernelDelayThread(300 * 1000);
  while (installer.HasJob(id))
  {
    unsigned int percent = 0;
    bool downloaded = false;
    if (installer.GetProgress(id, percent, downloaded))
      Note(i, downloaded ? "Installing..." : StringUtils::Format("Downloading {}%", percent));
    sceKernelDelayThread(250 * 1000);
  }
  return Installed(id) != nullptr;
}

/* Kodi's own repository, or SlyGuy's. His add-ons want his repository add-on, and Kodi never installs one by itself:
 * ours has only the address, and is on for as long as it takes to get his. */
bool ReadRepository(int i, const std::string& which)
{
  if (which != "slyguy")
    return Read("repository.xbmc.org");
  constexpr const char* HIS = "repository.slyguy";
  constexpr const char* OURS = "repository.spdw.slyguy";
  if (!Installed(HIS))
  {
    const bool there = Read(OURS) && Fetch(i, HIS);
    CServiceBroker::GetAddonMgr().DisableAddon(OURS, AddonDisabledReason::USER);
    if (!there)
      return false;
  }
  return Read(HIS);
}

void Install(int i)
{
  const VITA::Extra& e = VITA::EXTRAS[i];
  auto& manager = CServiceBroker::GetAddonMgr();
  AddonPtr found;
  Note(i, "Reading the list...");
  const bool read = ReadRepository(i, e.repository);
  if (!manager.FindInstallableById(e.id, found) || !found)
  {
    Note(i, read ? "Not available now" : "Site not reached");
    return;
  }
  Note(i, "Downloading...");
  if (!Fetch(i, e.id))
  {
    Note(i, "Could not be installed");
    return;
  }
  if (!StringUtils::StartsWith(e.id, "skin."))
  {
    // compiles its code, and what it brought with it: it opens faster from the first time
    Note(i, "Preparing...");
    auto& scripts = CScriptInvocationManager::GetInstance();
    const std::string path = "special://xbmc/system/spdw/prepare.py";
    const int id = scripts.ExecuteAsync(path, AddonPtr(), {path, DATA});
    while (id >= 0 && scripts.IsRunning(id))
      sceKernelDelayThread(250 * 1000);
  }
  Note(i, "");
}

void Remove(int i)
{
  auto& installer = CAddonInstaller::GetInstance();
  const AddonPtr addon = Installed(VITA::EXTRAS[i].id);
  if (!addon)
    return;
  Note(i, "Removing...");
  installer.UnInstall(addon, false);
  for (int n = 0; n < 120 && Installed(VITA::EXTRAS[i].id); n++)
    sceKernelDelayThread(250 * 1000);
  Note(i, Installed(VITA::EXTRAS[i].id) ? "Could not be removed" : "");
}

bool ReadFile(const char* path, std::string& text)
{
  FILE* f = fopen(path, "rb");
  if (!f)
    return false;
  char buffer[4096];
  size_t n;
  while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
    text.append(buffer, n);
  fclose(f);
  return true;
}
} // namespace

std::string VITA::ExtraStatus(int i)
{
  {
    std::unique_lock<std::mutex> l(lock);
    if (!notes[i].empty())
      return notes[i];
  }
  const AddonPtr addon = Installed(EXTRAS[i].id);
  if (!addon)
    return "Install";
  if (asked == i)
    return "Remove? Press again";
  return CServiceBroker::GetAddonMgr().CanUninstall(addon) ? "Installed" : "Built in";
}

void VITA::ExtrasForget()
{
  asked = -1;
  if (working < 0)
    for (int i = 0; i < EXTRAS_COUNT; i++)
      Note(i, "");
}

void VITA::ExtraRun(int i)
{
  if (working >= 0)
    return;
  const AddonPtr addon = Installed(EXTRAS[i].id);
  const bool again = asked == i;
  asked = -1;
  Note(i, "");
  if (addon)
  {
    if (!CServiceBroker::GetAddonMgr().CanUninstall(addon))
      return;
    if (addon->IsInUse())
    {
      Note(i, "In use");
      return;
    }
    if (!again)
    {
      asked = i;
      return;
    }
  }
  working = i;
  const bool remove = addon != nullptr;
  try
  {
    std::thread(
        [i, remove]
        {
          vita_thread_name("Extras");
          vita_bootlog("extras: %s %s", remove ? "removing" : "installing", EXTRAS[i].id);
          try
          {
            remove ? Remove(i) : Install(i);
          }
          catch (const std::exception& e)
          {
            Note(i, "Error");
            vita_bootlog("extras: %s", e.what());
          }
          vita_bootlog("extras: %s", ExtraStatus(i).c_str());
          working = -1;
        })
        .detach();
  }
  catch (const std::exception& e)
  {
    working = -1;
    Note(i, "Not enough memory");
  }
}

std::string VITA::TvList()
{
  const AddonPtr addon = Installed(IPTV);
  bool enabled = false;
  if (!addon || !addon->GetSettingBool(ADDON_SETTING_INSTANCE_ENABLED_VALUE, enabled, 1) || !enabled)
    return "";
  int remote = 1;
  addon->GetSettingInt("m3uPathType", remote, 1);
  return addon->GetSetting(remote ? "m3uUrl" : "m3uPath", 1);
}

void VITA::AskTvList()
{
  const AddonPtr addon = Installed(IPTV);
  if (!addon)
    return;
  const std::string before = TvList();
  std::string address = before.empty() ? "http://" : before;
  if (!CGUIKeyboardFactory::ShowAndGetInput(address, CVariant{"Address of the M3U list, or a file such as ux0:data/tv.m3u"}, true))
    return;
  StringUtils::Trim(address);
  if (address == before)
    return;
  const bool on = !address.empty() && address != "http://" && address != "https://";
  if (on)
  {
    const bool remote = address.find("://") != std::string::npos;
    addon->UpdateSettingInt("m3uPathType", remote, 1);
    addon->UpdateSettingString(remote ? "m3uUrl" : "m3uPath", address, 1);
  }
  addon->UpdateSettingBool(ADDON_SETTING_INSTANCE_ENABLED_VALUE, on, 1);
  const bool saved = addon->SaveSettings(1);
  vita_bootlog("extras: TV list %s, %s", on ? "changed" : "removed", saved ? "saved" : "NOT saved");
  std::thread(
      []
      {
        auto& manager = CServiceBroker::GetAddonMgr(); // off and on again: it reads the new list
        if (!manager.IsAddonDisabled(IPTV))
          manager.DisableAddon(IPTV, AddonDisabledReason::USER);
        manager.EnableAddon(IPTV);
      })
      .detach();
}

void VITA::SetLook(const std::string& skin, const std::string& colors)
{
  vita_bootlog("look: %s %s", skin.c_str(), colors.c_str());
  CServiceBroker::GetAppComponents().GetComponent<CApplicationSkinHandling>()->SwitchSkin(skin, colors);
}

namespace
{
constexpr const char* SETTINGS = "ux0:data/kodi-spdw/userdata/guisettings.xml";

/* Where a setting starts and ends in the text. */
bool FindSetting(const std::string& text, const char* id, size_t& a, size_t& b)
{
  a = text.find(std::string("<setting id=\"") + id + "\"");
  if (a == std::string::npos)
    return false;
  const size_t close = text.find('>', a);
  if (close == std::string::npos)
    return false;
  if (text[close - 1] == '/')
    b = close + 1;
  else
  {
    b = text.find("</setting>", close);
    if (b == std::string::npos)
      return false;
    b += 10;
  }
  return true;
}

std::string SkinInUse(const std::string& text)
{
  size_t a, b;
  if (FindSetting(text, "lookandfeel.skin", a, b))
    if (const size_t open = text.find('>', a) + 1; open < b && text[open - 2] != '/')
      return text.substr(open, text.rfind("</", b) - open);
  return "skin.estuary";
}

bool WriteLook(std::string text)
{
  size_t a, b;
  for (const char* id : {"lookandfeel.skincolors", "lookandfeel.skintheme", "lookandfeel.font", "lookandfeel.skin"})
    if (FindSetting(text, id, a, b))
      text.erase(a, b - a);
  const size_t end = text.rfind("</settings>");
  if (end == std::string::npos)
    return false;
  text.insert(end, "    <setting id=\"lookandfeel.skin\">skin.spdw</setting>\n");
  const std::string part = std::string(SETTINGS) + ".new";
  FILE* f = fopen(part.c_str(), "wb");
  const bool ok = f && fwrite(text.data(), 1, text.size(), f) == text.size();
  if (!f || fclose(f) != 0 || !ok)
    return false;
  remove(SETTINGS);
  return rename(part.c_str(), SETTINGS) == 0;
}
} // namespace

void VITA::SafeLook()
{
  std::string text;
  if (!ReadFile(SETTINGS, text))
    return;
  const std::string now = SkinInUse(text);
  if (now != "skin.spdw" && now != "skin.estuary" && WriteLook(text))
    vita_bootlog("safe start: the skin was %s", now.c_str());
}

void VITA::PrepareLook()
{
  constexpr const char* DONE = "ux0:data/kodi-spdw/userdata/look.txt";
  SceIoStat st;
  if (sceIoGetstat(DONE, &st) >= 0)
    return;
  std::string text;
  if (!ReadFile(SETTINGS, text))
    return;
  const std::string now = SkinInUse(text);
  // a skin that the user installed stays; those that were in the package before are now in Extras
  const bool mine = now != "skin.estuary" && sceIoGetstat((std::string(DATA) + "/addons/" + now).c_str(), &st) >= 0;
  if (!mine && !WriteLook(text))
    return;
  if (FILE* f = fopen(DONE, "w"))
  {
    fprintf(f, "Was %s. Change it in the SELECT menu, Look.\n", now.c_str());
    fclose(f);
  }
  vita_bootlog("look: was %s, now %s", now.c_str(), mine ? now.c_str() : "skin.spdw");
}
