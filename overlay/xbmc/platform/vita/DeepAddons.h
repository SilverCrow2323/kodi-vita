#pragma once
/* A path has at most 10 names on the Vita. In ux0:data/kodi-spdw/addons/ an add-on has 6 of them for
   itself, too few for some (YouTube, Plex). Those go in ux0:kodi-addons/, where they have 8.
   special://home/addons/<id>/ is there for them too, so an add-on finds another in either place. */
#include <string>

namespace VITA
{
constexpr const char* DEEP_ADDONS = "ux0:kodi-addons/";

bool IsDeepAddon(const std::string& id);
void SetDeepAddon(const std::string& id, bool deep);
/* the most names a path in an add-on's zip has, its own folder's with them; 0 if it can not be read */
int AddonNames(const std::string& archive);
// DeepPaths.c takes what is deeper than the Vita lets an app go, so kodi-addons/ is only for what is there
// from before: an update moves it to addons/
constexpr int MAX_NAMES = 64;
constexpr int MAX_DEEP_NAMES = 64;
} // namespace VITA
