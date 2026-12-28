/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <string>

/* Pages "Extras" and "Look" of the SELECT menu: add-ons that are not in the package come from the sites of their
 * authors, with one button. */
namespace VITA
{
struct Extra
{
  const char* id;
  const char* label;
  const char* help;
  const char* repository; // where it is, when it is not Kodi's own
  const char* icon;
};
constexpr Extra EXTRAS[] = {
    {"slyguy.pluto.tv.provider", "Pluto TV", "Free channels and films. By SlyGuy: adds his repository (slyguy.uk).", "slyguy", "tv"},
    {"slyguy.samsung.tv.plus", "Samsung TV Plus", "Free channels. By SlyGuy: adds his repository (slyguy.uk).", "slyguy", "tv"},
    {"plugin.video.youtube", "YouTube", "Experimental: not seen playing on a Vita yet. It may ask for a personal API key.", "", "video"},
    {"plugin.video.raitv", "RaiPlay", "Experimental: not seen playing on a Vita yet. Works in Italy.", "", "video"},
    {"plugin.video.arteplussept", "Arte +7", "Experimental: not seen playing on a Vita yet. Films and documentaries.", "", "video"},
    {"skin.quartz", "Quartz (skin)", "From Kodi's repository. Then choose it in Look.", "", "images"},
    {"skin.confluence", "Confluence (skin)", "From Kodi's repository. The look of Kodi before 2017.", "", "images"},
};
constexpr int EXTRAS_COUNT = sizeof(EXTRAS) / sizeof(EXTRAS[0]);

std::string ExtraStatus(int index); // what the row shows
void ExtraRun(int index);           // installs it, or removes it when chosen twice
void ExtrasForget();                // the menu was opened again: no pending "choose again"

std::string TvList(); // the address in use, empty if none
void AskTvList();     // keyboard (interface thread)

void SetLook(const std::string& skin, const std::string& colors); // interface thread
void SafeLook(); // before Kodi: back to the skin of the package
void PrepareLook(); // once, before Kodi: the SPDW skin becomes the one in use
} // namespace VITA
