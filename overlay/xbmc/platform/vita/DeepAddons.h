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
/* the names an add-on's zip needs in the usual folder are more than there are */
bool IsTooDeep(const std::string& archive);
} // namespace VITA
