/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "WinEventsVita.h"

#include "ServiceBroker.h"
#include "application/AppInboundProtocol.h"
#include "input/mouse/MouseStat.h"
#include "platform/vita/Tweaks.h"
#include "input/keyboard/XBMC_keysym.h"

#include <memory>

#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/touch.h>

namespace
{
struct Mapping
{
  uint32_t pad;
  XBMCKey key;
  bool repeat;
};

constexpr Mapping MAP[] = {
    {SCE_CTRL_UP, XBMCK_UP, true},
    {SCE_CTRL_DOWN, XBMCK_DOWN, true},
    {SCE_CTRL_LEFT, XBMCK_LEFT, true},
    {SCE_CTRL_RIGHT, XBMCK_RIGHT, true},
    {SCE_CTRL_CROSS, XBMCK_RETURN, false},
    {SCE_CTRL_CIRCLE, XBMCK_BACKSPACE, false},
    {SCE_CTRL_TRIANGLE, XBMCK_c, false},  // menu contestuale
    {SCE_CTRL_SQUARE, XBMCK_x, false},    // stop
    {SCE_CTRL_START, XBMCK_SPACE, false}, // play/pausa
    {SCE_CTRL_LTRIGGER, XBMCK_PAGEUP, true},
    {SCE_CTRL_RTRIGGER, XBMCK_PAGEDOWN, true},
};
constexpr uint64_t HOLD_US = 600000;
constexpr uint64_t FIRST_REPEAT_US = 400000;
constexpr uint64_t NEXT_REPEAT_US = 90000;

bool Send(XBMC_Event& event)
{
  auto port = CServiceBroker::GetAppPort();
  if (port)
    port->OnEvent(event);
  return port != nullptr;
}

bool SendKey(XBMCKey key, bool down)
{
  XBMC_Event event{};
  event.type = down ? XBMC_KEYDOWN : XBMC_KEYUP;
  event.key.keysym.sym = key;
  event.key.keysym.mod = XBMCKMOD_NONE;
  return Send(event);
}
} // namespace

CWinEventsVita::CWinEventsVita()
{
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
}

bool CWinEventsVita::MessagePump()
{
  VITA::TweaksTick();
  const bool buttons = PumpButtons();
  const bool touch = PumpTouch();
  return buttons || touch;
}

bool CWinEventsVita::PumpButtons()
{
  SceCtrlData pad{};
  if (sceCtrlPeekBufferPositive(0, &pad, 1) < 0)
    return false;
  uint32_t now = pad.buttons;
  if (pad.ly < 48)
    now |= SCE_CTRL_UP;
  if (pad.ly > 208)
    now |= SCE_CTRL_DOWN;
  if (pad.lx < 48)
    now |= SCE_CTRL_LEFT;
  if (pad.lx > 208)
    now |= SCE_CTRL_RIGHT;

  const uint64_t time = sceKernelGetProcessTimeWide();
  const uint32_t changed = now ^ m_held;
  const bool repeat = !changed && now && time >= m_repeatAt;
  bool sent = false;
  for (const auto& m : MAP)
  {
    if (changed & m.pad)
      sent |= SendKey(m.key, now & m.pad);
    else if (repeat && m.repeat && (now & m.pad))
      sent |= SendKey(m.key, true);
  }
  // SELECT: tocco = menu Tweaks, tenuto premuto = video a schermo intero
  // SELECT con un altro pulsante e' di PSVshell e simili: si ignora
  if (now & SCE_CTRL_SELECT && now & ~SCE_CTRL_SELECT)
    m_selectAt = 0;
  else if (changed & now & SCE_CTRL_SELECT)
    m_selectAt = time;
  else if (m_selectAt && (now & SCE_CTRL_SELECT) && time - m_selectAt >= HOLD_US)
  {
    m_selectAt = 0;
    SendKey(XBMCK_TAB, true);
    sent |= SendKey(XBMCK_TAB, false);
  }
  else if (m_selectAt && !(now & SCE_CTRL_SELECT))
  {
    m_selectAt = 0;
    VITA::ToggleTweaksMenu();
    sent = true;
  }
  if (changed)
    m_repeatAt = time + FIRST_REPEAT_US;
  else if (repeat)
    m_repeatAt = time + NEXT_REPEAT_US;
  m_held = now;
  return sent;
}

bool CWinEventsVita::PumpTouch()
{
  SceTouchData touch{};
  if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1) < 0)
    return false;
  const bool down = touch.reportNum > 0;
  if (!down && !m_touching)
    return false;
  if (down)
  {
    const auto x = static_cast<uint16_t>(touch.report[0].x / 2); // pannello 1920x1088 -> 960x544
    const auto y = static_cast<uint16_t>(touch.report[0].y / 2);
    if (m_touching && x == m_x && y == m_y)
      return false;
    m_x = x;
    m_y = y;
    XBMC_Event move{};
    move.type = XBMC_MOUSEMOTION;
    move.motion.x = m_x;
    move.motion.y = m_y;
    Send(move);
  }
  if (down != m_touching)
  {
    XBMC_Event button{};
    button.type = down ? XBMC_MOUSEBUTTONDOWN : XBMC_MOUSEBUTTONUP;
    button.button.button = XBMC_BUTTON_LEFT;
    button.button.x = m_x;
    button.button.y = m_y;
    Send(button);
    m_touching = down;
  }
  return true;
}
