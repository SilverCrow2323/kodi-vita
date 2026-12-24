/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "StartupUpdate.h"

#include "BootLog.h"
#include "ServiceBroker.h"
#include "Tweaks.h"
#include "addons/AddonInstaller.h"
#include "addons/AddonManager.h"
#include "addons/Repository.h"
#include "addons/RepositoryUpdater.h"
#include "addons/addoninfo/AddonInfo.h"
#include "addons/addoninfo/AddonType.h"
#include "guilib/GUIFont.h"
#include "guilib/GUIFontManager.h"
#include "guilib/GUITextLayout.h"
#include "guilib/GUITexture.h"
#include "interfaces/generic/ScriptInvocationManager.h"
#include "messaging/ApplicationMessenger.h"
#include "pvr/PVRManager.h"
#include "rendering/RenderSystem.h"
#include "threads/CriticalSection.h"
#include "utils/StringUtils.h"
#include "windowing/GraphicContext.h"
#include "windowing/WinSystem.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <deque>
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

using namespace ADDON;

namespace
{
constexpr const char* DATA = "ux0:data/kodi-spdw";

/* Cosa sta succedendo: lo scrive il lavoro, lo legge il disegno. */
struct Progress
{
  CCriticalSection section;
  std::string step, detail;
  std::deque<std::string> history;
  float from = 0, to = 0; // la barra va da "from" a "to" mentre dura il passo attuale
  int number = 0;
  std::atomic<bool> stop{false}, done{false};

  void Step(int n, const std::string& text, float a, float b)
  {
    std::unique_lock<CCriticalSection> lock(section);
    number = n;
    step = text;
    detail.clear();
    from = a;
    to = b;
    vita_updatelog("[%d/5] %s", n, text.c_str());
  }
  void Detail(const std::string& text, float a, float b)
  {
    std::unique_lock<CCriticalSection> lock(section);
    detail = text;
    from = a;
    to = b;
  }
  void Note(const std::string& text)
  {
    std::unique_lock<CCriticalSection> lock(section);
    history.push_back(text);
    if (history.size() > 4)
      history.pop_front();
    vita_updatelog("      %s", text.c_str());
  }
};

std::shared_ptr<Progress> progress; // esiste solo se in questo avvio si aggiorna

/* La schermata: sfondo gia' pronto (art.py), particella in orbita, testi e barra. */
class Screen
{
public:
  Screen()
  {
    auto& gfx = CServiceBroker::GetWinSystem()->GetGfxContext();
    m_res = gfx.GetResInfo();
    m_back.reset(CGUITexture::CreateTexture(0, 0, 960, 544, CTextureInfo("special://xbmc/media/update.jpg")));
    m_back->AllocResources();
    for (int i = 0; i < TAIL; i++)
    {
      const float size = 26.0f - i * 1.5f;
      m_dots[i].reset(CGUITexture::CreateTexture(0, 0, size, size, CTextureInfo("special://xbmc/media/particle.png")));
      m_dots[i]->AllocResources();
    }
    m_title = Text(34);
    m_step = Text(24);
    m_small = Text(19);
    m_tiny = Text(16);
  }

  ~Screen()
  {
    m_back->FreeResources();
    for (auto& d : m_dots)
      d->FreeResources();
  }

  void Draw(Progress& p)
  {
    std::string step, detail;
    std::vector<std::string> history;
    int number;
    float from, to;
    {
      std::unique_lock<CCriticalSection> lock(p.section);
      step = p.step;
      detail = p.detail;
      history.assign(p.history.begin(), p.history.end());
      number = p.number;
      from = p.from;
      to = p.to;
    }
    // dentro un passo la barra avanza sempre piu' piano, senza mai arrivare alla fine da sola
    const float target = p.done ? to : from + (to - from) * 0.9f;
    m_shown = std::max(m_shown, from);
    m_shown += (target - m_shown) * (p.done ? 0.2f : 0.004f);

    auto& gfx = CServiceBroker::GetWinSystem()->GetGfxContext();
    auto* render = CServiceBroker::GetRenderSystem();
    gfx.lock();
    gfx.Clear();
    gfx.SetRenderingResolution(m_res, true);
    render->BeginRender();
    const unsigned int now = sceKernelGetProcessTimeWide() / 1000;
    m_back->Process(now);
    m_back->Render();
    for (int i = TAIL - 1; i >= 0; i--)
    {
      const float angle = now * 0.0032f - i * 0.115f;
      auto& d = *m_dots[i];
      d.SetPosition(190 + std::cos(angle) * 122 - d.GetWidth() / 2, 232 + std::sin(angle) * 122 - d.GetHeight() / 2);
      d.SetAlpha(static_cast<unsigned char>(255 * (TAIL - i) / TAIL));
      d.Process(now);
      d.Render();
    }
    Print(m_title, "Getting Kodi ready", 366, 112, 0xFFF0F0F0);
    Print(m_step, step, 366, 168, 0xFF7ACAFE);
    Print(m_small, detail, 366, 206, 0xFFD0D0D0);
    CGUITexture::DrawQuad(CRect(366, 250, 906, 260), 0x30FFFFFF);
    CGUITexture::DrawQuad(CRect(366, 250, 366 + 5.4f * m_shown, 260), 0xFF12A0C7);
    Print(m_step, StringUtils::Format("{}%", static_cast<int>(m_shown)), 906, 268, 0xFFF0F0F0, XBFONT_RIGHT);
    Print(m_small, StringUtils::Format("Step {} of 5", number), 366, 272, 0xFFA0A0A0);
    float y = 336;
    for (const auto& line : history)
    {
      Print(m_tiny, line, 366, y, 0xFFA0A0A0);
      y += 26;
    }
    Print(m_tiny, p.stop ? "Opening Kodi..." : "Circle: open Kodi now", 190, 456, 0xFFA0A0A0, XBFONT_CENTER_X);
    render->EndRender();
    gfx.unlock();
    gfx.Flip(true, false);
  }

private:
  static constexpr int TAIL = 14;

  std::unique_ptr<CGUITextLayout> Text(int size)
  {
    auto* font = g_fontManager.LoadTTF("__update" + std::to_string(size) + "__",
                                       "special://xbmc/addons/skin.estuary/fonts/NotoSans-Regular.ttf",
                                       0xFFFFFFFF, 0, size, FONT_STYLE_NORMAL, false, 1.0f, 1.0f, &m_res);
    return std::make_unique<CGUITextLayout>(font, false, 0.0f);
  }

  void Print(std::unique_ptr<CGUITextLayout>& t, const std::string& s, float x, float y, UTILS::COLOR::Color c,
             uint32_t align = 0)
  {
    if (s.empty())
      return;
    t->Update(s, 0, false, true);
    t->Render(x, y, 0, c, 0, align | (align ? 0 : XBFONT_TRUNCATED), align ? 0 : 540);
  }

  RESOLUTION_INFO m_res;
  std::unique_ptr<CGUITexture> m_back, m_dots[TAIL];
  std::unique_ptr<CGUITextLayout> m_title, m_step, m_small, m_tiny;
  static float m_shown;
};
float Screen::m_shown = 0;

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
    fprintf(f, "%lld\n", static_cast<long long>(time(nullptr)));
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
    if (fscanf(f, "%lld", &last) != 1)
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
    p.Detail(StringUtils::Format("{} ({} of {})", repos[i]->Name(), i + 1, repos.size()), 5 + i * size,
             5 + (i + 1) * size);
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
    p.Detail(StringUtils::Format("{} ({} of {})", name, i + 1, updates.size()), base, base + size);
    bool ok = installer.InstallOrUpdate(a->ID(), BackgroundJob::CHOICE_YES, ModalJob::CHOICE_NO);
    while (ok && installer.HasJob(a->ID()) && !p.stop)
    {
      unsigned int percent = 0;
      bool downloaded = false;
      if (installer.GetProgress(a->ID(), percent, downloaded))
        p.Detail(StringUtils::Format("{} ({} of {}) - {}", name, i + 1, updates.size(),
                                     downloaded ? "installing" : StringUtils::Format("downloading {}%", percent)),
                 base + size * percent / 200.0f, base + size);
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
      p.Detail(StringUtils::Format("{} (file {} of {})", name, done, total), 75 + 15.0f * done / total, 90);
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
    p->Step(1, "Waiting for the network", 0, 5);
    for (int i = 0; i < 80 && !Online() && !p->stop; i++)
      Pause(100);
    const bool online = Online();
    if (online)
    {
      p->Step(2, "Checking repositories", 5, 45);
      Repositories(*p);
      if (!p->stop)
      {
        p->Step(3, "Updating add-ons and dependencies", 45, 75);
        Addons(*p);
      }
    }
    else
      p->Note("No connection: updates skipped");
    if (!p->stop)
    {
      p->Step(4, "Preparing add-ons for a faster start", 75, 90);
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

/* Disegna finche' il lavoro non finisce o l'utente non preme Cerchio. */
template<typename F>
void Show(Progress& p, F finished)
{
  Screen screen;
  while (!finished() && !p.stop)
  {
    CServiceBroker::GetAppMessenger()->ProcessMessages();
    SceCtrlData pad{};
    if (sceCtrlPeekBufferPositive(0, &pad, 1) >= 0 && (pad.buttons & SCE_CTRL_CIRCLE))
      p.stop = true;
    screen.Draw(p);
    Pause(8);
  }
  screen.Draw(p);
}
} // namespace

void VITA::StartupUpdate()
{
  VITA::ApplyUpdateMode();
  if (!IsDue())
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
    Show(*progress, [&] { return progress->done.load(); });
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
    progress->Step(5, "Loading TV channels and starting Kodi", 90, 100);
    const auto start = sceKernelGetProcessTimeWide();
    Show(*progress, [&] { return pvr.IsStarted() || sceKernelGetProcessTimeWide() - start > 40000000; });
    vita_updatelog("      TV %s after %.1f s", pvr.IsStarted() ? "ready" : "not ready",
                   (sceKernelGetProcessTimeWide() - start) / 1e6);
  }
  progress.reset();
}
