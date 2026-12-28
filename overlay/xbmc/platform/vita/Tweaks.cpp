/*
 *  Codi on Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "Tweaks.h"

#include "BootLog.h"
#include "BootScreen.h"
#include "Extras.h"
#include "Report.h"
#include "FileItem.h"
#include "GUILargeTextureManager.h"
#include "ServiceBroker.h"
#include "addons/AddonManager.h"
#include "addons/Skin.h"
#include "addons/addoninfo/AddonInfo.h"
#include "addons/addoninfo/AddonType.h"
#include "application/ApplicationComponents.h"
#include "application/ApplicationPlayer.h"
#include "dialogs/GUIDialogSelect.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIWindowManager.h"
#include "guilib/GUIFontManager.h"
#include "guilib/GUIFont.h"
#include "guilib/GUIMessage.h"
#include "guilib/TextureManager.h"
#include "input/actions/Action.h"
#include "input/actions/ActionIDs.h"
#include "interfaces/generic/ScriptInvocationManager.h"
#include "messaging/ApplicationMessenger.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "utils/StringUtils.h"
#include "utils/Variant.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <malloc.h>
#include <string>
#include <thread>
#include <vector>

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>

extern "C"
{
extern int vita_video_output, vita_video_used, vita_video_skips;
extern int vita_safe_start;
extern int vita_hw_video, vita_hw_state;
extern int vita_max_pixels, vita_max_bandwidth, vita_skip_loop_filter, vita_image_side;
extern int _newlib_heap_size_user;
}

extern "C" void vita_shared_forget(void);

namespace
{
constexpr const char* INI = "ux0:data/kodi-spdw/tweaks.ini";
constexpr const char* IPTV = "pvr.iptvsimple";
constexpr const char* STARTING = "ux0:data/kodi-spdw/starting.txt"; // main.cpp

enum Id
{
  CPU,
  QUALITY,
  HARDWARE,
  DECODE,
  VIDEO,
  IMAGES,
  LIGHT_UI,
  UPDATES,
  FIRST_SECTION, // da qui le sezioni della schermata iniziale, in una pagina a parte
  S_MOVIES = FIRST_SECTION,
  S_TVSHOWS,
  S_MUSIC,
  S_MUSICVIDEOS,
  S_PICTURES,
  S_RADIO,
  S_GAMES,
  S_WEATHER,
  SAVED_COUNT
};

struct Tweak
{
  const char* key;
  const char* label;
  std::vector<const char*> options;
  int value;
  int recommended;
};

Tweak tweaks[SAVED_COUNT] = {
    {"cpu", "Console speed", {"Full (444 MHz)", "Balanced (333 MHz)", "Battery saver (222 MHz)"}, 0, 0},
    {"quality", "Maximum stream quality", {"240p", "360p", "480p", "544p"}, 2, 2},
    {"hwvideo", "Video chip", {"Off", "On"}, 1, 1},
    {"decode", "Video decoding", {"Best quality", "Fast", "Fastest"}, 1, 1},
    {"video", "Video output", {"Automatic", "GPU", "Compatible"}, 0, 0},
    {"images", "Artwork size", {"Small", "Normal"}, 1, 1},
    {"lightui", "Light interface", {"Off", "On"}, 1, 1},
    {"updates", "Updates", {"At start, once a day", "At every start", "In background", "Never"}, 0, 0},
    {"home_movies", "Movies", {"Hidden", "Shown"}, 1, 1},
    {"home_tvshows", "TV shows", {"Hidden", "Shown"}, 1, 1},
    {"home_music", "Music", {"Hidden", "Shown"}, 0, 0},
    {"home_musicvideos", "Music videos", {"Hidden", "Shown"}, 0, 0},
    {"home_pictures", "Pictures", {"Hidden", "Shown"}, 0, 0},
    {"home_radio", "Radio", {"Hidden", "Shown"}, 0, 0},
    {"home_games", "Games", {"Hidden", "Shown"}, 0, 0},
    {"home_weather", "Weather", {"Hidden", "Shown"}, 0, 0},
};

/* Voci che nascondono le sezioni: Estuary e Confluence, poi Quartz. */
constexpr const char* SECTION_SETTINGS[SAVED_COUNT - FIRST_SECTION][2] = {
    {"HomeMenuNoMovieButton", "MoviesSectionHide"}, {"HomeMenuNoTVShowButton", "TVSectionHide"},
    {"HomeMenuNoMusicButton", "MusicSectionHide"},  {"HomeMenuNoMusicVideoButton", nullptr},
    {"HomeMenuNoPicturesButton", "PicturesSectionHide"}, {"HomeMenuNoRadioButton", nullptr},
    {"HomeMenuNoGamesButton", nullptr}, {"HomeMenuNoWeatherButton", nullptr}};

bool safeNext = false; // asked in the menu
std::atomic<bool> applyInterface{false};
std::atomic<bool> applyUpdates{false};
std::atomic<int> fps{0};

void Apply(int id)
{
  const int v = tweaks[id].value;
  switch (id)
  {
    case CPU:
    {
      static constexpr int arm[] = {444, 333, 222}, gpu[] = {222, 166, 111};
      scePowerSetArmClockFrequency(arm[v]);
      scePowerSetBusClockFrequency(v == 2 ? 166 : 222);
      scePowerSetGpuClockFrequency(gpu[v]);
      scePowerSetGpuXbarClockFrequency(v == 2 ? 111 : 166);
      break;
    }
    case QUALITY:
    {
      static constexpr int pixels[] = {426 * 240, 640 * 360, 854 * 480, 1024 * 576};
      static constexpr int rate[] = {700000, 1300000, 2500000, 3500000};
      vita_max_pixels = pixels[v];
      vita_max_bandwidth = rate[v];
      break;
    }
    case HARDWARE:
      vita_hw_video = v;
      break;
    case DECODE:
    {
      static constexpr int skip[] = {0, 8, 48}; // AVDISCARD_DEFAULT, NONREF, ALL
      vita_skip_loop_filter = skip[v];
      break;
    }
    case VIDEO:
      vita_video_output = v;
      break;
    case IMAGES:
      vita_image_side = v ? 1024 : 512;
      break;
    case LIGHT_UI:
      applyInterface = true;
      break;
    case UPDATES:
      applyUpdates = true;
      break;
    default:
      applyInterface = true;
      break;
  }
}

void Save()
{
  FILE* f = fopen(INI, "w");
  if (!f)
    return;
  for (const auto& t : tweaks)
    fprintf(f, "%s=%d\n", t.key, t.value);
  fclose(f);
}

int HeapUsed()
{
  return mallinfo().uordblks;
}

bool IsVideoPlaying()
{
  const auto player = CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>();
  return player && player->IsPlayingVideo();
}

void Builtin(const std::string& command)
{
  CServiceBroker::GetAppMessenger()->PostMsg(TMSG_EXECUTE_BUILT_IN, -1, -1, nullptr, command);
}

void FreeImages()
{
  auto* gui = CServiceBroker::GetGUI();
  gui->GetLargeTextureManager().CleanupUnusedImages(true);
  gui->GetTextureManager().FreeUnusedTextures();
}

/* Lavori che possono durare: fuori dal thread dell'interfaccia, uno per volta. */
std::atomic<bool> busy{false};
template<typename F>
void Background(F work)
{
  if (busy.exchange(true))
    return;
  try
  {
    std::thread(
        [work]
        {
          try
          {
            work();
          }
          catch (const std::exception& e)
          {
            vita_bootlog("tweaks: %s", e.what());
          }
          busy = false;
        })
        .detach();
  }
  catch (const std::exception& e)
  {
    vita_bootlog("tweaks: %s", e.what());
    busy = false;
  }
}

constexpr const char* MEDIA = "special://xbmc/media/tweaks/";
constexpr int LIST = 3;
constexpr int MEMORY_BAR = 20;

/* Finestra con grafica propria (media/tweaks/Tweaks.xml, generato da spdw/tweaks.py): uguale in ogni skin. */
class CTweaksDialog : public CGUIDialogSelect
{
public:
  CTweaksDialog() : CGUIDialogSelect(VITA::WINDOW_TWEAKS)
  {
    SetProperty("xmlfile", std::string(MEDIA) + "Tweaks.xml");
    m_loadType = KEEP_IN_MEMORY; // si chiude mentre un suo controllo sta ancora gestendo il pulsante
    m_res.iWidth = 1920;
    m_res.iHeight = 1080;
    m_res.fPixelRatio = 1.0f;
    m_res.Overscan.right = 1920;
    m_res.Overscan.bottom = 1080;
    SetCoordsRes(m_res);
  }

  void AllocResources(bool forceLoad = false) override
  {
    for (const int size : {26, 30, 34, 40}) // cambiare skin le cancella: LoadTTF non ripete quelle presenti
      g_fontManager.LoadTTF("spdw" + std::to_string(size),
                            "special://xbmc/addons/skin.estuary/fonts/NotoSans-Regular.ttf", 0xFFF0F0F0, 0,
                            size, FONT_STYLE_NORMAL, false, 1.0f, 1.0f, &m_res);
    SetCoordsRes(m_res);
    CGUIDialogSelect::AllocResources(forceLoad);
  }

  void OnInitWindow() override
  {
    m_page = MAIN;
    VITA::ExtrasForget();
    Fill();
    CGUIDialogSelect::OnInitWindow();
    Refresh(); // la barra della memoria esiste solo ora
  }

  enum Page
  {
    MAIN,
    HOME,
    LOOKS,
    ADDONS,
    VIDEO_PAGE,
    HELP
  };

  void OpenPage(Page page)
  {
    m_page = page;
    if (page != MAIN)
      m_mainRow = m_last;
    m_last = page != MAIN ? 1 : m_mainRow;
    Fill();
    m_viewControl.SetItems(*m_vecList);
    m_viewControl.SetSelectedItem(m_last);
    Refresh();
  }

  bool OnBack(int actionID) override
  {
    if (m_page == MAIN)
      return CGUIDialogSelect::OnBack(actionID);
    OpenPage(MAIN);
    return true;
  }

  void Fill()
  {
    Reset();
    m_rows.clear();
    if (m_page != MAIN)
      Row("reset", BACK, "Back", "Returns to the main menu.");
    if (m_page == VIDEO_PAGE)
    {
      for (const int id : {QUALITY, HARDWARE, DECODE, VIDEO, CPU, IMAGES, LIGHT_UI})
        Tune(id);
      Row("reset", RESET, "Recommended settings", "Goes back to the settings chosen for the PS Vita.");
      return;
    }
    if (m_page == HELP)
    {
      Row("updates", REPORT, "Save a problem report", "One file to send: ux0:data/kodi-spdw/report.txt. Addresses and passwords are taken out.");
      Row("addons", STOP_ADDONS, "Stop running add-ons", "Use it when an add-on is stuck or slows everything down.");
      Row("reset", SAFE_START, "Safe start next time", "Opens without your add-ons and skin. Or hold L while Codi starts.");
      Row("updates", UPDATE_NEXT, "Update at next start", "Checks everything the next time you open Codi.");
      Row("free", LOGS, "View logs", "This session, start-up, updates and errors.");
      Row("cpu", PROCESSES, "Running processes", "What is using the CPU right now.");
      return;
    }
    if (m_page == LOOKS)
    {
      m_looks = {{"skin.spdw", "SKINDEFAULT", "SPDW"}, {"skin.spdw", "Cinema", "Cinema"}, {"skin.spdw", "Arctic", "Arctic"}};
      static constexpr const char* help[] = {"Large tiles, and TV first.", "A side menu, and rows of pictures.",
                                             "One large picture, and little else."};
      ADDON::VECADDONS skins;
      CServiceBroker::GetAddonMgr().GetAddons(skins, ADDON::AddonType::SKIN);
      for (const auto& s : skins)
        if (s->ID() != "skin.spdw")
          m_looks.push_back({s->ID(), s->ID() == "skin.estuary" ? "SPDW" : "SKINDEFAULT", s->Name()});
      for (size_t i = 0; i < m_looks.size(); i++)
        Row("images", FIRST_LOOK + i, m_looks[i].name.c_str(), i < 3 ? help[i] : "Made for televisions: smaller letters.");
      return;
    }
    if (m_page == ADDONS)
    {
      Row("tv", TV_LIST, "TV list (M3U)", "The address of your own list of channels, for Live TV.");
      for (int i = 0; i < VITA::EXTRAS_COUNT; i++)
        Row(VITA::EXTRAS[i].icon, FIRST_EXTRA + i, VITA::EXTRAS[i].label, VITA::EXTRAS[i].help);
      Row("addons", BROWSE, "More add-ons", "Everything in Kodi's repository.");
      return;
    }
    if (m_page == HOME)
    {
      for (int i = FIRST_SECTION; i < SAVED_COUNT; i++)
        Row("full", i, tweaks[i].label, "Hidden sections leave the home screen. Nothing is deleted, and files still play.");
      return;
    }
    if (IsVideoPlaying())
    {
      Row("full", FULLSCREEN, "Full screen video", "Switch between the menus and the video.");
      Row("stop", STOP_VIDEO, "Stop video", "Stops playback and gives its memory back.");
    }
    Row("addons", EXTRAS, "Extras", "Pluto TV, YouTube, TV lists, skins: installs them from the sites of their authors.");
    Row("images", LOOK, "Look", "SPDW, Cinema or Arctic, and the other skins.");
    Row("images", SECTIONS, "Home sections", "Hide what you do not use: music, pictures, games and more.");
    if (CServiceBroker::GetAddonMgr().IsAddonInstalled(IPTV))
      Row("tv", LIVE_TV, "Live TV", "Off frees the memory of the channel list and guide.");
    Row("video", TO_VIDEO, "Video and speed", "Quality, decoding, console speed, artwork.");
    Tune(UPDATES);
    Row("free", FREE, "Free memory now", "Drops artwork that is not on screen. Also happens by itself when memory is low.");
    Row("reset", TO_HELP, "Help", "Something is wrong? Problem report, logs, stuck add-ons.");
    SetSelected(std::min(m_last, m_vecList->Size() - 1));
    SetProperty("build", "Codi on Vita, based on Kodi 21.3  |  build " SPDW_BUILD);
  }

  bool OnAction(const CAction& action) override
  {
    if (action.GetID() == ACTION_MOVE_LEFT || action.GetID() == ACTION_MOVE_RIGHT)
    {
      const int i = m_viewControl.GetSelectedItem();
      if (i >= 0 && i < static_cast<int>(m_rows.size()) && HasChoice(m_rows[i]))
        Run(i, action.GetID() == ACTION_MOVE_LEFT ? -1 : 1);
      return true;
    }
    return CGUIDialogSelect::OnAction(action);
  }

  void Refresh()
  {
    SetProperty("cpu", StringUtils::Format("{} MHz", scePowerGetArmClockFrequency()));
    SetProperty("fps", StringUtils::Format("{} fps", fps.load()));
    const int used = HeapUsed() >> 20, total = _newlib_heap_size_user >> 20;
    SetProperty("ram", StringUtils::Format("{} / {} MB", used, total));
    SetProperty("battery", StringUtils::Format("{}%{}", scePowerGetBatteryLifePercent(),
                                               scePowerIsBatteryCharging() ? "  charging" : ""));
    CGUIMessage bar(GUI_MSG_ITEM_SELECT, GetID(), MEMORY_BAR, used * 100 / total);
    OnMessage(bar);
    for (int i = 0; i < std::min<int>(m_vecList->Size(), m_rows.size()); i++)
      m_vecList->Get(i)->SetLabel2(Value(m_rows[i]));
  }

protected:
  void OnSelect(int idx) override
  {
    m_vecList->Get(idx)->Select(false);
    if (idx < static_cast<int>(m_rows.size()))
      Run(idx, 1);
  }

private:
  enum Action
  {
    LIVE_TV = SAVED_COUNT,
    UPDATE_NEXT,
    FREE,
    STOP_ADDONS,
    PROCESSES,
    LOGS,
    SECTIONS,
    BACK,
    EXTRAS,
    LOOK,
    TV_LIST,
    BROWSE,
    TO_VIDEO,
    TO_HELP,
    REPORT,
    SAFE_START,
    RESET,
    FULLSCREEN,
    STOP_VIDEO,
    FIRST_LOOK = 100,
    FIRST_EXTRA = 200
  };

  static bool HasChoice(int row) { return row <= UPDATE_NEXT; }

  void Tune(int id)
  {
    static constexpr const char* help[FIRST_SECTION] = {
        "Full is the smoothest. Lower speeds save battery.",
        "Highest stream Codi may pick. Lower it if video stutters. Applies to the next video.",
        "Decodes H.264 with the video chip of the console. Turn it off if a video looks wrong.",
        "For videos that the chip cannot do. Faster skips some smoothing of the picture.",
        "Compatible uses the CPU: choose it if you hear a video but cannot see it.",
        "Small artwork needs less memory with add-ons full of posters.",
        "Removes sliding animations and big backdrops in the skin.",
        "At start: add-ons update before Codi opens, then nothing runs in background."};
    Row(tweaks[id].key, id, tweaks[id].label, help[id]);
  }

  void Row(const char* icon, int id, const char* label, const char* help)
  {
    auto item = std::make_shared<CFileItem>(label);
    item->SetArt("icon", std::string(MEDIA) + icon + ".png");
    item->SetProperty("help", help);
    item->SetProperty("choice", HasChoice(id) ? "1" : "");
    m_vecList->Add(item);
    m_rows.push_back(id);
  }

  struct Style
  {
    std::string skin, colors, name;
  };

  static bool InUse(const Style& s)
  {
    if (!g_SkinInfo || g_SkinInfo->ID() != s.skin)
      return false;
    const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
    const std::string colors = settings->GetString(CSettings::SETTING_LOOKANDFEEL_SKINCOLORS);
    const bool other = colors == "Cinema" || colors == "Arctic";
    return s.skin != "skin.spdw" || colors == s.colors || (s.name == "SPDW" && !other);
  }

  std::string Value(int row) const
  {
    if (row >= FIRST_EXTRA)
      return VITA::ExtraStatus(row - FIRST_EXTRA);
    if (row >= FIRST_LOOK)
      return InUse(m_looks[row - FIRST_LOOK]) ? "In use" : "";
    if (row == LOOK && g_SkinInfo)
    {
      const std::string colors =
          CServiceBroker::GetSettingsComponent()->GetSettings()->GetString(CSettings::SETTING_LOOKANDFEEL_SKINCOLORS);
      return g_SkinInfo->ID() == "skin.spdw" && (colors == "Cinema" || colors == "Arctic") ? colors : g_SkinInfo->Name();
    }
    if (row == TV_LIST)
      return VITA::TvList().empty() ? "None" : "In use";
    if (row == VIDEO && tweaks[VIDEO].value == 0 && vita_video_used)
      return vita_video_used == 1 ? "Automatic (GPU)" : "Automatic (Compatible)";
    if (row == HARDWARE && tweaks[row].value && vita_hw_state)
      return vita_hw_state == 1 ? "On (in use)" : "On (not for the last video)";
    if (row == DECODE && vita_video_skips > 0)
      return StringUtils::Format("{} ({} jumps)", tweaks[row].options[tweaks[row].value], vita_video_skips);
    if (row == SECTIONS)
      return StringUtils::Format("{} of {} shown",
                                 std::count_if(tweaks + FIRST_SECTION, tweaks + SAVED_COUNT,
                                               [](const Tweak& t) { return t.value != 0; }),
                                 SAVED_COUNT - FIRST_SECTION);
    if (row < SAVED_COUNT)
      return tweaks[row].options[tweaks[row].value];
    if (row == LIVE_TV)
      return busy ? "..." : CServiceBroker::GetAddonMgr().IsAddonDisabled(IPTV) ? "Off" : "On";
    if (row == UPDATE_NEXT)
      return m_updateNext ? "Yes" : "No";
    if (row == FREE && m_freed >= 0)
      return StringUtils::Format("{} MB freed", m_freed);
    if (row == STOP_ADDONS && m_stopped)
      return busy ? "..." : "Done";
    if (row == REPORT)
      return m_report == 1 ? "Saved: report.txt" : m_report == 2 ? "Not possible" : "";
    if (row == SAFE_START)
      return safeNext ? "Yes" : vita_safe_start ? "On now" : "No";
    if (row == RESET && IsDefault())
      return "In use";
    return "";
  }

  static bool IsDefault()
  {
    for (const auto& t : tweaks)
      if (t.value != t.recommended)
        return false;
    return true;
  }

  void Run(int idx, int step)
  {
    m_last = idx;
    const int row = m_rows[idx];
    if (row < SAVED_COUNT)
    {
      Tweak& t = tweaks[row];
      const int count = t.options.size();
      t.value = (t.value + step + count) % count;
      Apply(row);
      Save();
      vita_bootlog("tweak: %s=%d", t.key, t.value);
    }
    else if (row == LIVE_TV)
      Background(
          []
          {
            auto& addons = CServiceBroker::GetAddonMgr();
            if (addons.IsAddonDisabled(IPTV))
              addons.EnableAddon(IPTV);
            else
              addons.DisableAddon(IPTV, ADDON::AddonDisabledReason::USER);
          });
    else if (row == UPDATE_NEXT)
    {
      constexpr const char* FLAG = "ux0:data/kodi-spdw/update.now";
      m_updateNext = !m_updateNext;
      if (!m_updateNext)
        sceIoRemove(FLAG);
      else if (FILE* f = fopen(FLAG, "w"))
        fclose(f);
    }
    else if (row >= FIRST_EXTRA)
      VITA::ExtraRun(row - FIRST_EXTRA);
    else if (row >= FIRST_LOOK)
    {
      const Style s = m_looks[row - FIRST_LOOK];
      if (!InUse(s))
      {
        Close();
        VITA::SetLook(s.skin, s.colors);
      }
      return;
    }
    else if (row == TV_LIST)
      VITA::AskTvList();
    else if (row == BROWSE)
    {
      Close();
      Builtin("ActivateWindow(AddonBrowser,addons://repos/,return)");
      return;
    }
    else if (row == REPORT)
      m_report = VITA::SaveReport() ? 1 : 2;
    else if (row == SAFE_START)
    {
      safeNext = !safeNext;
      sceIoRemove(STARTING);
      if (safeNext)
        if (FILE* f = fopen(STARTING, "w"))
        {
          fputs("2\n", f);
          fclose(f);
        }
    }
    else if (row == SECTIONS || row == BACK || row == EXTRAS || row == LOOK || row == TO_VIDEO || row == TO_HELP)
    {
      OpenPage(row == TO_VIDEO ? VIDEO_PAGE : row == TO_HELP ? HELP : row == SECTIONS ? HOME : row == LOOK ? LOOKS : row == EXTRAS ? ADDONS : MAIN);
      return;
    }
    else if (row == PROCESSES || row == LOGS)
    {
      Close();
      row == LOGS ? VITA::OpenLogs() : VITA::OpenProcesses();
      return;
    }
    else if (row == FREE)
    {
      const int before = HeapUsed();
      FreeImages();
      m_freed = std::max(0, before - HeapUsed()) >> 20;
    }
    else if (row == STOP_ADDONS)
    {
      m_stopped = true;
      Background([] { CScriptInvocationManager::GetInstance().StopRunningScripts(false); });
    }
    else if (row == RESET)
    {
      for (int i = 0; i < SAVED_COUNT; i++)
      {
        tweaks[i].value = tweaks[i].recommended;
        Apply(i);
      }
      Save();
    }
    else
    {
      Builtin(row == FULLSCREEN ? "Action(FullScreen)" : "PlayerControl(Stop)");
      Close();
    }
    Refresh();
  }

  RESOLUTION_INFO m_res;
  std::vector<int> m_rows;
  int m_last = 0;
  int m_mainRow = 0;
  Page m_page = MAIN;
  std::vector<Style> m_looks;
  int m_freed = -1;
  bool m_stopped = false;
  bool m_updateNext = false;

  int m_report = 0;
};

CTweaksDialog* Dialog()
{
  auto* gui = CServiceBroker::GetGUI();
  return gui ? static_cast<CTweaksDialog*>(gui->GetWindowManager().GetWindow(VITA::WINDOW_TWEAKS)) : nullptr;
}
} // namespace

CGUIWindow* VITA::CreateTweaksWindow()
{
  return new CTweaksDialog;
}

void VITA::LoadTweaks()
{
  if (FILE* f = fopen(INI, "r"))
  {
    char key[32];
    int value;
    while (fscanf(f, " %31[^=]=%d", key, &value) == 2)
      for (auto& t : tweaks)
        if (t.key == std::string(key) && value >= 0 && value < static_cast<int>(t.options.size()))
          t.value = value;
    fclose(f);
  }
  else
    Save();
  constexpr const char* CHIP = "ux0:data/kodi-spdw/hwvideo.try";
  SceIoStat st;
  if (sceIoGetstat(CHIP, &st) >= 0)
  {
    vita_bootlog("video chip: the last time Codi stopped while starting it, so it is off now (SELECT, Video chip)");
    sceIoRemove(CHIP);
    tweaks[HARDWARE].value = 0;
    Save();
  }
  for (int i = 0; i < SAVED_COUNT; i++)
    Apply(i);
  vita_bootlog("tweaks: cpu %d, quality %d, decode %d, images %d, light interface %d, updates %d", tweaks[CPU].value,
               tweaks[QUALITY].value, tweaks[DECODE].value, tweaks[IMAGES].value, tweaks[LIGHT_UI].value,
               tweaks[UPDATES].value);
}

int VITA::UpdateMode()
{
  return tweaks[UPDATES].value;
}

void VITA::ApplyUpdateMode()
{
  applyUpdates = false;
  // Kodi lavora in sottofondo solo se richiesto: 0 = automatico, 2 = mai
  const int want = UpdateMode() == UPDATE_BACKGROUND ? 0 : 2;
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  if (settings->GetInt(CSettings::SETTING_ADDONS_AUTOUPDATES) == want)
    return;
  settings->SetInt(CSettings::SETTING_ADDONS_AUTOUPDATES, want);
  settings->Save();
}

void VITA::ToggleTweaksMenu()
{
  auto* dialog = Dialog();
  if (!dialog)
    return;
  if (auto* info = CServiceBroker::GetGUI()->GetWindowManager().GetWindow<CGUIDialog>(WINDOW_INFO);
      info && info->IsDialogRunning())
  {
    info->Close();
    return;
  }
  if (dialog->IsDialogRunning())
    dialog->Close();
  else // per messaggio, cosi' si apre fuori dalla lettura dei pulsanti
    CServiceBroker::GetAppMessenger()->PostMsg(TMSG_GUI_DIALOG_OPEN, WINDOW_TWEAKS, 1, nullptr);
}

void VITA::TweaksTick()
{
  static uint64_t last = 0;
  static int frames = 0;
  const uint64_t now = sceKernelGetProcessTimeWide();
  frames++;
  if (now - last < 1000000)
    return;
  fps = static_cast<int>(frames * 1000000ull / (now - last));
  frames = 0;
  last = now;

  auto* gui = CServiceBroker::GetGUI();
  if (!gui || !gui->GetWindowManager().GetActiveWindow() || !gui->GetWindowManager().Initialized())
    return;

  // sopra i tre quarti dello heap si liberano da sole le immagini non visibili (al massimo ogni 10 s)
  static uint64_t lastFree = 0;
  const bool low = HeapUsed() > _newlib_heap_size_user / 4 * 3 && now - lastFree > 10000000;
  if (low)
  {
    lastFree = now;
    FreeImages();
    vita_shared_forget();
    vita_bootlog("low memory: unused images freed, heap now %d MB", HeapUsed() >> 20);
  }
  if (auto* dialog = Dialog(); dialog && dialog->IsDialogRunning())
    dialog->Refresh();
  InfoTick();
  if (applyUpdates)
    ApplyUpdateMode();
  static int seconds; // of a working interface
  if (seconds >= 0 && ++seconds >= 15)
  {
    seconds = -1;
    if (!safeNext)
      sceIoRemove(STARTING);
    if (vita_safe_start)
      Builtin("Notification(Safe start,Your add-ons and TV wait until the next start,12000)");
  }
  static int drawn;
  if (drawn >= 0 && ++drawn >= 60) // Kodi draws by itself now
    drawn = vita_boot_free() ? -1 : 0;
  static std::string skin; // ogni skin ha le sue impostazioni: si ripetono quando cambia
  if (g_SkinInfo && g_SkinInfo->ID() != skin)
  {
    skin = g_SkinInfo->ID();
    applyInterface = true;
  }
  if (applyInterface.exchange(false))
  {
    for (int i = FIRST_SECTION; i < SAVED_COUNT; i++)
      for (const char* name : SECTION_SETTINGS[i - FIRST_SECTION])
        if (name)
          Builtin(std::string(tweaks[i].value ? "Skin.Reset(" : "Skin.SetBool(") + name + ")");
    const char* command = tweaks[LIGHT_UI].value ? "Skin.SetBool(" : "Skin.Reset(";
    for (const char* s : {"no_slide_animations", "no_fanart"}) // Estuary; le altre skin li ignorano
      Builtin(std::string(command) + s + ")");
  }
}
