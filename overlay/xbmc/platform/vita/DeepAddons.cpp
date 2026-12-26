#include "DeepAddons.h"

#include "URL.h"
#include "filesystem/ZipManager.h"
#include "utils/URIUtils.h"

#include <algorithm>
#include <mutex>
#include <set>
#include <vector>

#include <psp2/io/dirent.h>

namespace
{
std::mutex lock;

std::set<std::string>& Ids() // con lock preso
{
  static std::set<std::string> ids;
  static bool read = false;
  if (!read)
  {
    read = true;
    const SceUID dir = sceIoDopen(VITA::DEEP_ADDONS);
    SceIoDirent entry = {};
    while (dir >= 0 && sceIoDread(dir, &entry) > 0)
    {
      if (SCE_S_ISDIR(entry.d_stat.st_mode) && entry.d_name[0] != '.')
        ids.insert(entry.d_name);
      entry = {};
    }
    if (dir >= 0)
      sceIoDclose(dir);
  }
  return ids;
}
} // namespace

bool VITA::IsDeepAddon(const std::string& id)
{
  std::lock_guard<std::mutex> guard(lock);
  return Ids().count(id) > 0;
}

void VITA::SetDeepAddon(const std::string& id, bool deep)
{
  std::lock_guard<std::mutex> guard(lock);
  if (deep)
    Ids().insert(id);
  else
    Ids().erase(id);
}

bool VITA::IsTooDeep(const std::string& archive)
{
  CURL url(archive);
  if (!url.IsProtocol("zip"))
    url = URIUtils::CreateArchivePath("zip", url, "");
  std::vector<SZipEntry> entries;
  if (!g_ZipManager.GetZipList(url, entries))
    return false;
  for (const SZipEntry& entry : entries)
  {
    std::string name = entry.name;
    URIUtils::RemoveSlashAtEnd(name);
    // data/kodi-spdw/addons/, poi il percorso nello zip, che comincia con la cartella dell'addon
    if (3 + std::count(name.begin(), name.end(), '/') + 1 > 10)
      return true;
  }
  return false;
}
