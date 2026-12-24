/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include "windowing/WinEvents.h"

#include <cstdint>

/* Pulsanti e stick sinistro -> tasti Kodi (con ripetizione); touch frontale -> mouse. */
class CWinEventsVita : public IWinEvents
{
public:
  CWinEventsVita();
  bool MessagePump() override;

private:
  bool PumpButtons();
  bool PumpTouch();
  uint32_t m_held = 0;
  uint64_t m_repeatAt = 0;
  uint64_t m_selectAt = 0;
  bool m_touching = false;
  uint16_t m_x = 0;
  uint16_t m_y = 0;
};
