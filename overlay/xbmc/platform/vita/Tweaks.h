/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

/* Menu "SPDW Tweaks" (tasto SELECT): prestazioni, video, memoria. Salvate in ux0:data/kodi-spdw/tweaks.ini */
class CGUIWindow;

#define SPDW_BUILD "11"

namespace VITA
{
constexpr int WINDOW_TWEAKS = 12020; // "vitatweaks" per skin e keymap
constexpr int WINDOW_INFO = 12021;   // "vitainfo": log e processi
CGUIWindow* CreateTweaksWindow();
CGUIWindow* CreateInfoWindow();
void OpenLogs();
void OpenProcesses();

/* Quando aggiornare gli add-on. */
enum
{
  UPDATE_DAILY,
  UPDATE_ALWAYS,
  UPDATE_BACKGROUND,
  UPDATE_NEVER
};
int UpdateMode();
void ApplyUpdateMode(); // la riporta nelle impostazioni di Kodi
void LoadTweaks();       // all'avvio, prima di Kodi
void ToggleTweaksMenu(); // apre il menu, o lo chiude se e' aperto (thread dell'interfaccia)
void InfoTick(); // una volta al secondo, aggiorna la finestra solo se e' aperta
void TweaksTick();       // a ogni giro del thread dell'interfaccia
} // namespace VITA
