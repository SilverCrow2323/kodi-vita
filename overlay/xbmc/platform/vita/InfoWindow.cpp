/*
 *  Codi on Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Finestra "vitainfo" del menu SELECT: log e processi in corso. Legge e misura solo mentre e' aperta.
 */
#include "BootLog.h"
#include "FileItem.h"
#include "ServiceBroker.h"
#include "Tweaks.h"
#include "dialogs/GUIDialogSelect.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIFont.h"
#include "guilib/GUIFontManager.h"
#include "guilib/GUIMessage.h"
#include "guilib/GUITextBox.h"
#include "guilib/GUIWindowManager.h"
#include "input/actions/Action.h"
#include "input/actions/ActionIDs.h"
#include "messaging/ApplicationMessenger.h"
#include "utils/StringUtils.h"
#include "utils/Variant.h"

#include <algorithm>
#include <map>
#include <malloc.h>
#include <string>
#include <vector>

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <spdlog/spdlog.h>

extern "C" int _newlib_heap_size_user;

namespace
{
constexpr const char* MEDIA = "special://xbmc/media/tweaks/";
constexpr int LIST = 3, TEXT = 5, TEXT_BAR = 61;
constexpr int ROWS = 40;
constexpr int TAIL = 24 * 1024; // quanto testo mostrare: la fine del log

struct LogFile
{
  const char* path;
  const char* label;
};
constexpr LogFile LOGS[] = {
    {"ux0:data/kodi-spdw/temp/kodi.log", "Codi - this session (kodi.log)"},
    {"ux0:data/kodi-spdw/temp/kodi.old.log", "Codi - previous session (kodi.old.log)"},
    {"ux0:data/kodi-spdw/boot.log", "Start-up and memory - this session"},
    {"ux0:data/kodi-spdw/boot.old.log", "Start-up and memory - previous session"},
    {"ux0:data/kodi-spdw/update.log", "Updates"},
    {"ux0:data/kodi-spdw/stderr.log", "Python and library errors"},
    {"ux0:data/kodi-spdw/stdout.log", "Other output"},
};

std::string Size(long long bytes)
{
  return bytes < 1024 ? StringUtils::Format("{} bytes", bytes) : StringUtils::Format("{} KB", bytes >> 10);
}

/* Ultima parte del file, senza data e con errori e avvisi colorati. */
std::string ReadLog(const char* path)
{
  const SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0);
  if (f < 0)
    return "This log does not exist yet.";
  const long long size = sceIoLseek(f, 0, SCE_SEEK_END);
  const long long from = std::max(0LL, size - TAIL);
  sceIoLseek(f, from, SCE_SEEK_SET);
  std::string raw(size - from, 0);
  const int n = sceIoRead(f, raw.data(), raw.size());
  sceIoClose(f);
  raw.resize(std::max(0, n));
  if (from > 0) // riparte da una riga intera
    raw.erase(0, std::min(raw.size(), raw.find('\n') + 1));
  if (raw.empty())
    return "This log is empty.";

  std::string out;
  out.reserve(raw.size() + 2048);
  if (from > 0)
    out += StringUtils::Format("(last {} of {})\n", Size(raw.size()), Size(size));
  for (std::string& line : StringUtils::Split(raw, '\n'))
  {
    const char* color = line.find(" error <") != std::string::npos || line.find("ERROR") != std::string::npos
                            ? "FFFF8A6B"
                            : line.find(" warning <") != std::string::npos ? "FFFFC860" : nullptr;
    // "2026-12-24 17:38:42.349 T:0        info <general>: testo" -> "17:38:42  testo"
    const size_t text = line.find(">: ");
    if (line.size() > 24 && line[4] == '-' && line[23] == ' ' && text != std::string::npos && text < 70)
      line = line.substr(11, 8) + "  " + line.substr(text + 3);
    StringUtils::Replace(line, "[", "("); // le parentesi quadre sarebbero comandi di testo
    StringUtils::Replace(line, "]", ")");
    out += color ? StringUtils::Format("[COLOR {}]{}[/COLOR]\n", color, line) : line + "\n";
  }
  return out;
}

struct TextBox : CGUITextBox
{
  static int Rows(const CGUITextBox& box)
  {
    constexpr auto rows = &TextBox::GetRows; // protetto in Kodi
    return (box.*rows)();
  }
};

class CInfoWindow : public CGUIDialogSelect
{
public:
  CInfoWindow() : CGUIDialogSelect(VITA::WINDOW_INFO)
  {
    SetProperty("xmlfile", std::string(MEDIA) + "Info.xml");
    m_res.iWidth = 1920;
    m_res.iHeight = 1080;
    m_res.fPixelRatio = 1.0f;
    m_res.Overscan.right = 1920;
    m_res.Overscan.bottom = 1080;
    SetCoordsRes(m_res);
  }

  void Prepare(bool logs) { m_logs = logs; }

  void AllocResources(bool forceLoad = false) override
  {
    for (const int size : {24, 26, 30, 34, 40})
      g_fontManager.LoadTTF("spdw" + std::to_string(size),
                            "special://xbmc/addons/skin.estuary/fonts/NotoSans-Regular.ttf", 0xFFF0F0F0, 0,
                            size, FONT_STYLE_NORMAL, false, 1.0f, 1.0f, &m_res);
    SetCoordsRes(m_res);
    CGUIDialogSelect::AllocResources(forceLoad);
  }

  void OnInitWindow() override
  {
    Reset();
    SetProperty("mode", "list");
    SetProperty("status", "");
    SetProperty("title", m_logs ? "Logs" : "Running processes");
    SetProperty("hint", m_logs ? "Cross: open      Circle: back      Folder: ux0:data/kodi-spdw"
                               : "CPU use of each thread, updated every second. 100% is one core      Circle: back");
    m_before.clear();
    m_time = 0;
    if (m_logs)
      for (const auto& l : LOGS)
      {
        SceIoStat st{};
        const bool there = sceIoGetstat(l.path, &st) >= 0;
        auto item = std::make_shared<CFileItem>(l.label);
        item->SetLabel2(there ? Size(st.st_size) : "none");
        m_vecList->Add(item);
      }
    else
      for (int i = 0; i < ROWS; i++)
        m_vecList->Add(std::make_shared<CFileItem>(" "));
    if (m_logs)
      SetSelected(m_last);
    Refresh();
    CGUIDialogSelect::OnInitWindow();
  }

  void OnDeinitWindow(int next) override
  {
    CGUIMessage clear(GUI_MSG_LABEL_RESET, GetID(), TEXT);
    OnMessage(clear);
    CGUIDialogSelect::OnDeinitWindow(next);
  }

  bool OnBack(int action) override
  {
    if (GetProperty("mode").asString() == "text")
    {
      SetProperty("mode", "list");
      SetProperty("title", "Logs");
      CGUIMessage clear(GUI_MSG_LABEL_RESET, GetID(), TEXT);
      OnMessage(clear);
      SetProperty("status", "");
      m_focusList = true;
      return true;
    }
    const bool r = CGUIDialogSelect::OnBack(action);
    VITA::ToggleTweaksMenu(); // si torna al menu da cui si e' partiti
    return r;
  }

  bool OnAction(const CAction& action) override
  {
    if (GetProperty("mode").asString() == "text")
    {
      int step = 0;
      switch (action.GetID())
      {
        case ACTION_MOVE_UP: step = -1; break;
        case ACTION_MOVE_DOWN: step = 1; break;
        case ACTION_PAGE_UP: step = -18; break;
        case ACTION_PAGE_DOWN: step = 18; break;
      }
      if (step)
      {
        Scroll(m_line + step);
        return true;
      }
    }
    return CGUIDialogSelect::OnAction(action);
  }

  void FrameMove() override
  {
    // la lista torna visibile solo dopo qualche fotogramma: si riprova finche' accetta il fuoco
    if (m_focusList && GetProperty("mode").asString() == "list")
    {
      const auto* list = GetControl(LIST);
      if (list && list->CanFocus())
      {
        CGUIMessage focus(GUI_MSG_SETFOCUS, GetID(), LIST);
        OnMessage(focus);
        m_focusList = GetFocusedControlID() != LIST;
      }
    }
    else if (m_toEnd && --m_toEnd == 0)
      Scroll(1 << 20); // i log interessano dalla fine
    CGUIDialogSelect::FrameMove();
  }

  void Scroll(int line)
  {
    const auto* box = static_cast<const CGUITextBox*>(GetControl(TEXT));
    if (!box)
      return;
    const int visible = static_cast<int>(box->GetHeight() / 34); // righe intere nel riquadro
    const int rows = TextBox::Rows(*box);
    m_line = std::clamp(line, 0, std::max(0, rows - visible));
    CGUIMessage message(GUI_MSG_PAGE_CHANGE, TEXT_BAR, TEXT, m_line);
    OnMessage(message);
    SetProperty("status", StringUtils::Format("line {} of {}", std::min(m_line + visible, rows), rows));
  }

  void Refresh()
  {
    if (m_logs)
      return;
    VitaThread list[96];
    const int n = vita_threads(list, 96);
    const unsigned long long now = sceKernelGetProcessTimeWide();
    const double span = m_time ? static_cast<double>(now - m_time) : 0;
    struct Row
    {
      std::string name;
      double cpu;
      double seconds;
    };
    std::vector<Row> rows;
    std::map<int, unsigned long long> current;
    double total = 0;
    int helpers = 0;
    double helperCpu = 0;
    for (int i = 0; i < n; i++)
    {
      const auto old = m_before.find(list[i].id);
      const double cpu = span > 0 && old != m_before.end() && list[i].run_us >= old->second
                             ? (list[i].run_us - old->second) * 100.0 / span
                             : 0;
      current[list[i].id] = list[i].run_us;
      total += cpu;
      if (std::string(list[i].name) == "helper" && cpu < 1)
      {
        helpers++;
        helperCpu += cpu;
      }
      else
        rows.push_back({list[i].name, cpu, list[i].run_us / 1e6});
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b)
              { return a.cpu != b.cpu ? a.cpu > b.cpu : a.seconds > b.seconds; });
    if (helpers)
      rows.push_back({StringUtils::Format("{} idle helper threads", helpers), helperCpu, 0});
    m_before = current;
    m_time = now;
    SetProperty("status", StringUtils::Format("{} threads  |  CPU {:.0f}% of 300%  |  Memory {} / {} MB", n, total,
                                              mallinfo().uordblks >> 20, _newlib_heap_size_user >> 20));
    for (int i = 0; i < m_vecList->Size(); i++)
    {
      auto item = m_vecList->Get(i);
      const bool used = i < static_cast<int>(rows.size());
      item->SetLabel(used ? rows[i].name : " ");
      item->SetLabel2(used ? StringUtils::Format("{:.0f}%   {:.1f} s", rows[i].cpu, rows[i].seconds) : "");
    }
  }

protected:
  void OnSelect(int idx) override
  {
    m_vecList->Get(idx)->Select(false);
    if (!m_logs || idx >= static_cast<int>(std::size(LOGS)))
      return;
    m_last = idx;
    spdlog::apply_all([](const std::shared_ptr<spdlog::logger>& l) { l->flush(); });
    fflush(stdout);
    CGUIMessage text(GUI_MSG_LABEL_SET, GetID(), TEXT);
    text.SetLabel(ReadLog(LOGS[idx].path));
    OnMessage(text);
    SetProperty("title", LOGS[idx].label);
    SetProperty("mode", "text");
    m_toEnd = 4; // dopo che il testo e' stato impaginato
  }

private:
  RESOLUTION_INFO m_res;
  bool m_logs = true;
  int m_last = 0;
  bool m_focusList = false;
  int m_toEnd = 0;
  int m_line = 0;
  std::map<int, unsigned long long> m_before;
  unsigned long long m_time = 0;
};

CInfoWindow* Window()
{
  auto* gui = CServiceBroker::GetGUI();
  return gui ? static_cast<CInfoWindow*>(gui->GetWindowManager().GetWindow(VITA::WINDOW_INFO)) : nullptr;
}

void Open(bool logs)
{
  if (auto* w = Window())
  {
    w->Prepare(logs);
    CServiceBroker::GetAppMessenger()->PostMsg(TMSG_GUI_DIALOG_OPEN, VITA::WINDOW_INFO, 1, nullptr);
  }
}
} // namespace

CGUIWindow* VITA::CreateInfoWindow()
{
  return new CInfoWindow;
}
void VITA::OpenLogs()
{
  Open(true);
}
void VITA::OpenProcesses()
{
  Open(false);
}
void VITA::InfoTick()
{
  if (auto* w = Window(); w && w->IsDialogRunning())
    w->Refresh();
}
