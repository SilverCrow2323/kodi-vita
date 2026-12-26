/*
 * Kodi Vita: offer to get the Widevine module when it is missing.
 *
 * Copyright 2026 Kodi Vita contributors
 * Licensed under the GNU General Public License version 2.
 */

#include "cdm_get.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>

#include <kodi/AddonBase.h>
#include <kodi/Filesystem.h>
#include <kodi/gui/dialogs/OK.h>
#include <kodi/gui/dialogs/Progress.h>
#include <kodi/gui/dialogs/YesNo.h>
#include <sys/stat.h>

extern "C"
{
#include "cdm_fetch.h"
#include "cdm_log.h"
}

namespace vitacdm
{
namespace
{

// The list InputStream Helper reads
constexpr const char* LIST_URL =
    "https://dl.google.com/dl/edgedl/chromeos/recovery/recovery.json";

bool IsFile(const std::string& path)
{
  struct stat info;
  return stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0;
}

void Log(const char* line)
{
  // not CDM_DBG: it has nowhere to log to before there is a CDM adapter
  kodi::Log(ADDON_LOG_INFO, "%s", line);
}

std::string Text(uint32_t id, const char* english)
{
  return kodi::addon::GetLocalizedString(id, english);
}

bool Start(const std::string& dir)
{
  // Kodi's own certificates, where there is such a file. If not, curl's.
  const std::string certificates =
      kodi::vfs::TranslateSpecialProtocol("special://xbmc/system/certs/cacert.pem");
  cdm_fetch_config config{};
  config.dir = dir.c_str();
  config.list_url = LIST_URL;
  config.ca_bundle = IsFile(certificates) ? certificates.c_str() : nullptr;
  return cdm_fetch_start(&config);
}

std::string Phase(const cdm_fetch_status& status)
{
  switch (status.phase)
  {
    case CDM_FETCH_DOWNLOAD:
      return Text(30244, "Downloading");
    case CDM_FETCH_VERIFY:
      return Text(30245, "Checking the download");
    case CDM_FETCH_UNPACK:
      return Text(30246, "Looking for Widevine in it");
    default:
      return Text(30247, "Asking Google for the download");
  }
}

} // unnamed namespace

bool GetModule(std::string dir, bool& downloaded)
{
  while (!dir.empty() && dir.back() == '/')
    dir.pop_back();
  const std::string module = dir + "/libwidevinecdm.so";
  if (dir.empty() || IsFile(module))
    return !dir.empty();

  // one stream asks, and any other waits to see what came of it
  static std::mutex mutex;
  std::lock_guard<std::mutex> lock(mutex);
  if (IsFile(module))
    return true;

  const std::string heading = Text(30242, "Widevine");
  bool canceled = false;
  if (!cdm_fetch_running())
  {
    if (!kodi::gui::dialogs::YesNo::ShowAndGetInput(
            heading,
            Text(30243, "This video needs Google's Widevine, which Kodi does not include. Get it "
                        "from Google now, under Google's terms? It is a 1.2 GB download, deleted "
                        "afterwards, and can take 40 minutes or more."),
            canceled) ||
        canceled)
      return false;
    if (!Start(dir))
    {
      kodi::Log(ADDON_LOG_ERROR, "The Widevine download could not be started");
      return false;
    }
  }

  {
    kodi::gui::dialogs::CProgress progress;
    progress.SetHeading(heading);
    progress.SetCanCancel(true);
    progress.ShowProgressBar(true);
    progress.Open();
    while (cdm_fetch_running())
    {
      if (progress.IsCanceled() && !canceled)
      {
        canceled = true;
        cdm_fetch_cancel();
      }
      cdm_fetch_status status;
      cdm_fetch_get_status(&status);
      progress.SetLine(0, Phase(status));
      char amount[48] = "";
      if (status.total != 0)
        snprintf(amount, sizeof(amount), "%u / %u MB",
                 static_cast<unsigned int>(status.done >> 20),
                 static_cast<unsigned int>(status.total >> 20));
      progress.SetLine(1, amount);
      progress.SetPercentage(
          status.total ? static_cast<int>(std::min<uint64_t>(status.done * 100 / status.total, 100))
                       : 0);
      cdm_log_drain(Log);
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    cdm_log_drain(Log);
  }

  if (IsFile(module))
  {
    downloaded = true;
    return true;
  }
  if (!canceled)
  {
    cdm_fetch_status status;
    cdm_fetch_get_status(&status);
    kodi::gui::dialogs::OK::ShowAndGetInput(
        heading, Text(30248, "Widevine could not be downloaded.") + "\n" + status.why);
  }
  return false;
}

void SayRestart()
{
  kodi::gui::dialogs::OK::ShowAndGetInput(
      Text(30242, "Widevine"),
      Text(30249, "Widevine was downloaded. Restart Kodi, then play the video again."));
}

} // namespace vitacdm
