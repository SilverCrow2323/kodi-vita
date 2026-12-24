/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

/* Menu "SPDW Tweaks" (tasto SELECT): prestazioni, video, memoria. Salvate in ux0:data/kodi-spdw/tweaks.ini */
class CGUIWindow;

#define SPDW_BUILD "9"

namespace VITA
{
constexpr int WINDOW_TWEAKS = 12020; // "vitatweaks" per skin e keymap
CGUIWindow* CreateTweaksWindow();
void LoadTweaks();       // all'avvio, prima di Kodi
void ToggleTweaksMenu(); // apre il menu, o lo chiude se e' aperto (thread dell'interfaccia)
void TweaksTick();       // a ogni giro del thread dell'interfaccia
} // namespace VITA
