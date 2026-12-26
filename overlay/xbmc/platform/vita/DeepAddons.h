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
constexpr int MAX_NAMES = 10 - 3; // in data/kodi-spdw/addons/
constexpr int MAX_DEEP_NAMES = 10 - 1; // in kodi-addons/; one with more is not installed
} // namespace VITA
