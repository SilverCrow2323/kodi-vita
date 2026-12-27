/*
 * Kodi Vita: InputStream Adaptive's own Widevine decrypter, patched, over the
 * runtime and the stand-in module: a licence is asked for and taken, samples
 * are decrypted, and what is not decrypted does not come out. Kodi and the
 * licence server are the stubs here. run-decrypter.sh builds and runs it.
 *
 *   decrypter-test MODULE_DIR STORAGE_DIR
 *
 * Licensed under the GNU General Public License version 2.
 */

#include "SrvBroker.h"
#include "decrypters/widevine/WVCdmAdapter.h"
#include "decrypters/widevine/WVCencSingleSampleDecrypter.h"
#include "decrypters/widevine/WVDecrypter.h"
#include "utils/CurlUtils.h"

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <kodi/c-api/filesystem.h>
#include <kodi/c-api/gui/dialogs/ok.h>
#include <kodi/c-api/gui/dialogs/progress.h>
#include <kodi/c-api/gui/dialogs/yes_no.h>
#include <kodi/c-api/gui/general.h>
#include <unistd.h>

extern "C"
{
#include "cdm_fetch.h"
}

namespace
{

#define CHECK(what) \
  do \
  { \
    if (!(what)) \
    { \
      printf("FAIL: %s:%d: %s\n", __FILE__, __LINE__, #what); \
      fflush(stdout); \
      _exit(1); \
    } \
  } while (0)

const char KEY[17] = "0123456789abcdef";
const std::vector<uint8_t> KID{0xa0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
const uint8_t IV[16] = {9, 8, 7, 6, 5, 4, 3, 2, 1};

std::string g_storage;
std::string g_licence; // what the server answers
int g_requests = 0;

// The user, and the download (fetch-test.sh tests the real one)
bool g_yes = false;
int g_cancelAfter = -1; // how often the dialog is looked at before a cancel
int g_asked = 0;
int g_told = 0;
int g_downloads = 0;
int g_open = 0;
std::string g_lines;
std::string g_from; // what the download gives; nothing for a failure
std::string g_to;
std::atomic<int> g_left{0};
std::atomic<bool> g_stopped{false};

char* Copy(const std::string& text)
{
  return strdup(text.c_str());
}

// The part of Kodi this code calls
void SetUpKodi()
{
  static AddonToKodiFuncTable_Addon functions{};
  static AddonToKodiFuncTable_kodi_addon addon{};
  static AddonGlobalInterface interface{};
  functions.free_string = [](const KODI_ADDON_BACKEND_HDL, char* text) { free(text); };
  functions.addon_log_msg = [](const KODI_ADDON_BACKEND_HDL, const int level, const char* text)
  {
    if (getenv("VERBOSE"))
      printf("  %d %s\n", level, text);
  };
  addon.get_user_path = [](const KODI_ADDON_BACKEND_HDL) { return Copy(g_storage); };
  addon.is_setting_using_default = [](const KODI_ADDON_BACKEND_HDL, const char*)
  { return true; };
  addon.get_setting_bool = [](const KODI_ADDON_BACKEND_HDL, const char*, bool* value)
  {
    *value = false;
    return true;
  };
  addon.get_localized_string = [](const KODI_ADDON_BACKEND_HDL, long) -> char*
  { return nullptr; };
  functions.kodi_addon = &addon;

  static AddonToKodiFuncTable_kodi_filesystem files{};
  files.translate_special_protocol = [](void*, const char* path) { return Copy(path); };
  functions.kodi_filesystem = &files;

  static AddonToKodiFuncTable_kodi_gui gui{};
  static AddonToKodiFuncTable_kodi_gui_dialogYesNo yesNo{};
  static AddonToKodiFuncTable_kodi_gui_dialogOK ok{};
  static AddonToKodiFuncTable_kodi_gui_dialogProgress progress{};
  yesNo.show_and_get_input_single_text =
      [](void*, const char*, const char* text, bool* canceled, const char*, const char*)
  {
    CHECK(strstr(text, "1.2 GB") && strstr(text, "Google's terms"));
    g_asked++;
    *canceled = false;
    return g_yes;
  };
  ok.show_and_get_input_single_text = [](void*, const char*, const char* text)
  {
    g_told++;
    g_lines = text;
  };
  progress.new_dialog = [](void*) -> KODI_GUI_HANDLE
  {
    g_open++;
    return &g_open;
  };
  progress.delete_dialog = [](void*, KODI_GUI_HANDLE) { g_open--; };
  progress.open = [](void*, KODI_GUI_HANDLE) {};
  progress.set_heading = [](void*, KODI_GUI_HANDLE, const char*) {};
  progress.set_line = [](void*, KODI_GUI_HANDLE, unsigned int, const char* text)
  { g_lines += text; };
  progress.set_can_cancel = [](void*, KODI_GUI_HANDLE, bool) {};
  progress.show_progress_bar = [](void*, KODI_GUI_HANDLE, bool) {};
  progress.set_percentage = [](void*, KODI_GUI_HANDLE, int percent)
  { CHECK(percent >= 0 && percent <= 100); };
  progress.is_canceled = [](void*, KODI_GUI_HANDLE)
  { return g_cancelAfter >= 0 && g_cancelAfter-- == 0; };
  gui.dialogYesNo = &yesNo;
  gui.dialogOK = &ok;
  gui.dialogProgress = &progress;
  functions.kodi_gui = &gui;
  interface.toKodi = &functions;
  kodi::addon::CPrivateBase::m_interface = &interface;
}

uint8_t Cipher(uint8_t byte, size_t at)
{
  return byte ^ static_cast<uint8_t>(KEY[at % 16]) ^ IV[at % 16];
}

struct Sample
{
  std::vector<uint8_t> clear;
  AP4_DataBuffer in;
  std::vector<AP4_UI16> clearBytes;
  std::vector<AP4_UI32> cipherBytes;

  // runs of clear and encrypted bytes. The counter goes on through a cenc
  // sample's encrypted runs, and starts again at each of a cbcs one's
  Sample(std::vector<AP4_UI16> c, std::vector<AP4_UI32> e, bool cbcs) : clearBytes(c), cipherBytes(e)
  {
    std::vector<uint8_t> data;
    size_t counter = 0;
    for (size_t i = 0; i < c.size(); ++i)
    {
      if (cbcs)
        counter = 0;
      for (size_t n = 0; n < c[i] + e[i]; ++n)
      {
        clear.push_back(static_cast<uint8_t>(clear.size() * 5 + 1));
        data.push_back(n < c[i] ? clear.back() : Cipher(clear.back(), counter++));
      }
    }
    in.SetData(data.data(), static_cast<AP4_Size>(data.size()));
  }
};

AP4_Result Decrypt(Adaptive_CencSingleSampleDecrypter* decrypter,
                   Sample& sample,
                   bool cbcs,
                   AP4_DataBuffer& out)
{
  const AP4_UI32 pool = decrypter->AddPool();
  AP4_DataBuffer annexb;
  CryptoInfo info;
  info.m_mode = cbcs ? CryptoMode::AES_CBC : CryptoMode::AES_CTR;
  decrypter->SetFragmentInfo(pool, KID, 4, annexb, 0, info);
  const AP4_Result result = decrypter->DecryptSampleData(
      pool, sample.in, out, IV, static_cast<unsigned int>(sample.clearBytes.size()),
      sample.clearBytes.data(), sample.cipherBytes.data());
  decrypter->RemovePool(pool);
  return result;
}

void Good(Adaptive_CencSingleSampleDecrypter* decrypter, Sample sample, bool cbcs)
{
  AP4_DataBuffer out;
  CHECK(Decrypt(decrypter, sample, cbcs, out) == AP4_SUCCESS);
  CHECK(out.GetDataSize() == sample.clear.size() &&
        memcmp(out.GetData(), sample.clear.data(), sample.clear.size()) == 0);
}

void Bad(Adaptive_CencSingleSampleDecrypter* decrypter, Sample sample, bool cbcs)
{
  AP4_DataBuffer out;
  CHECK(Decrypt(decrypter, sample, cbcs, out) != AP4_SUCCESS);
  CHECK(out.GetDataSize() == 0);
}

} // unnamed namespace

AddonGlobalInterface* kodi::addon::CPrivateBase::m_interface = nullptr;

extern "C"
{
bool cdm_fetch_start(const cdm_fetch_config* config)
{
  CHECK(strncmp(config->list_url, "https://dl.google.com/", 22) == 0);
  g_to = config->dir;
  g_downloads++;
  g_stopped = false;
  g_left = 3;
  return true;
}
void cdm_fetch_cancel(void)
{
  g_stopped = true;
}
bool cdm_fetch_running(void)
{
  if (g_left == 0)
    return false;
  if (--g_left == 0 || g_stopped)
  {
    g_left = 0;
    if (!g_stopped && !g_from.empty())
      std::filesystem::copy_file(g_from, g_to + "/libwidevinecdm.so");
    return false;
  }
  return true;
}
void cdm_fetch_get_status(cdm_fetch_status* status)
{
  memset(status, 0, sizeof(*status));
  status->phase = CDM_FETCH_DOWNLOAD;
  status->done = 600ull << 20;
  status->total = 1200ull << 20;
  strcpy(status->why, "the reason");
}
}

// The licence server
namespace UTILS::CURL
{
CUrl::CUrl(std::string_view) {}
CUrl::~CUrl() {}
int CUrl::Open(bool)
{
  g_requests++;
  return 200;
}
void CUrl::AddHeader(std::string_view, std::string_view) {}
std::string CUrl::GetResponseHeader(std::string_view) { return ""; }
ReadStatus CUrl::Read(std::string& data, size_t)
{
  data = g_licence;
  return ReadStatus::IS_EOF;
}
} // namespace UTILS::CURL

int main(int argc, char** argv)
{
  CHECK(argc == 3);
  setvbuf(stdout, nullptr, _IOLBF, 0);
  g_storage = argv[2];
  SetUpKodi();
  CSrvBroker::GetInstance()->Init({});
  const std::string url = "https://licence.example/path|Content-Type=application/octet-stream|R{SSM}|";
  std::vector<uint8_t> init{'i', 'n', 'i', 't', 'd', 'a', 't', 'a'};

  // no module: Kodi asks for it, and without it nothing opens
  const std::string dir = g_storage + "/cdm";
  const std::string module = std::string(argv[1]) + "/libwidevinecdm.so";
  std::filesystem::create_directory(dir);
  const auto open = [&]()
  {
    CWVDecrypter host;
    host.SetLibraryPath(dir + "/");
    g_lines.clear();
    const bool opened = host.OpenDRMSystem(url, {}, 0);
    CHECK(g_open == 0);
    return opened;
  };
  // no is no
  CHECK(!open() && g_asked == 1 && g_downloads == 0);
  // yes, then stopped: nothing more is said
  g_yes = true;
  g_cancelAfter = 1;
  CHECK(!open() && g_downloads == 1 && g_stopped && g_told == 0);
  CHECK(g_lines.find("Downloading") != std::string::npos &&
        g_lines.find("600 / 1200 MB") != std::string::npos);
  // yes, and it fails: the user is told why
  g_cancelAfter = -1;
  CHECK(!open() && g_downloads == 2 && g_told == 1);
  CHECK(g_lines.find("the reason") != std::string::npos);
  // it comes, but does not load
  g_from = argv[0];
  CHECK(!open() && g_told == 2 && g_lines.find("Restart Kodi") != std::string::npos);
  // that is not a missing one: nothing is asked
  CHECK(!open() && g_asked == 4 && g_told == 2);
  std::filesystem::remove(dir + "/libwidevinecdm.so");
  // it comes, and the stream opens at once
  g_from = module;
  CHECK(open() && g_downloads == 4 && g_told == 2 && g_asked == 5);
  CHECK(open() && g_asked == 5);
  for (int round = 0; round < 2; ++round)
  {
    CWVDecrypter host;
    host.SetLibraryPath(argv[1]);
    CHECK(host.OpenDRMSystem(url, {}, 0));
    g_licence = KEY;
    g_requests = 0;
    auto* decrypter =
        host.CreateSingleSampleDecrypter(init, "", KID, "", false, CryptoMode::AES_CTR);
    CHECK(decrypter && g_requests == 1);
    // the check that has to find the keys as the licence is taken
    CHECK(host.HasLicenseKey(decrypter, KID));

    DRM::DecrypterCapabilites caps{};
    host.GetCapabilities(decrypter, KID, DRM::DecrypterCapabilites::SSD_MEDIA_VIDEO, caps);
    CHECK(caps.flags == (DRM::DecrypterCapabilites::SSD_SUPPORTS_DECODING |
                         DRM::DecrypterCapabilites::SSD_SINGLE_DECRYPT));

    Good(decrypter, Sample({0}, {500}, false), false);
    Good(decrypter, Sample({100, 7, 30}, {16, 0, 1000}, false), false);
    Good(decrypter, Sample({40}, {0}, false), false);
    Good(decrypter, Sample({100, 7, 30}, {16, 0, 1000}, true), true);

    // the module refuses 13 bytes, and gives 11 back short
    Bad(decrypter, Sample({9}, {13}, false), false);
    Bad(decrypter, Sample({9}, {11}, false), false);
    // and in cbcs a run that follows would do, and hide it
    Bad(decrypter, Sample({9, 9}, {13, 160}, true), true);
    Good(decrypter, Sample({9, 9}, {160, 160}, true), true);
    host.DestroySingleSampleDecrypter(decrypter);

    // a licence that is refused leaves no session
    g_licence = "not a licence";
    CHECK(!host.CreateSingleSampleDecrypter(init, "", KID, "", false, CryptoMode::AES_CTR));
  }
  {
    setenv("FAKE_SECURE_ONLY", "1", 1);
    CWVDecrypter host;
    host.SetLibraryPath(argv[1]);
    CHECK(host.OpenDRMSystem(url, {}, 0));
    g_licence = KEY;
    auto* decrypter =
        host.CreateSingleSampleDecrypter(init, "", KID, "", false, CryptoMode::AES_CTR);
    CHECK(decrypter);
    for (uint32_t media : {DRM::DecrypterCapabilites::SSD_MEDIA_VIDEO + 0,
                           DRM::DecrypterCapabilites::SSD_MEDIA_AUDIO + 0})
    {
      DRM::DecrypterCapabilites caps{};
      host.GetCapabilities(decrypter, KID, media, caps);
      // video by the module's own decoder; sound has no such way
      CHECK(caps.flags == (media == DRM::DecrypterCapabilites::SSD_MEDIA_VIDEO
                               ? (DRM::DecrypterCapabilites::SSD_SUPPORTS_DECODING |
                                  DRM::DecrypterCapabilites::SSD_SECURE_PATH |
                                  DRM::DecrypterCapabilites::SSD_ANNEXB_REQUIRED)
                               : DRM::DecrypterCapabilites::SSD_INVALID));
    }
    host.DestroySingleSampleDecrypter(decrypter);
  }
  printf("PASS: decrypter\n");
  fflush(stdout);
  _exit(0);
}
