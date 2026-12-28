/*
 *  Codi on Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "BootLog.h"
#include "BootScreen.h"
#include "PackFiles.h"
#include "Extras.h"
#include "Tweaks.h"
#include <psp2/kernel/threadmgr.h>
#include "FileItem.h"
#include "application/AppEnvironment.h"
#include "application/AppParams.h"
#include "platform/xbmc.h"

#include <clocale>
#include <cxxabi.h>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>

#include <psp2/apputil.h>
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/power.h>
#include <psp2/sysmodule.h>

extern "C"
{
/* std::thread usa la pila predefinita: quella di serie e' troppo piccola per Kodi, Python e FFmpeg */
unsigned int _pthread_stack_default_user = 768 * 1024;
int vita_safe_start = 0;
int _newlib_heap_size_user = 224 * 1024 * 1024;
unsigned int sceUserMainThreadStackSize = 4 * 1024 * 1024;
unsigned int sceLibcHeapSize = 8 * 1024 * 1024;
}

namespace
{
void OnTerminate()
{
  try
  {
    if (std::current_exception())
      std::rethrow_exception(std::current_exception());
    vita_bootlog("TERMINATE without exception");
  }
  catch (const std::exception& e)
  {
    vita_bootlog("UNHANDLED EXCEPTION: %s", e.what());
  }
  catch (...)
  {
    vita_bootlog("UNHANDLED EXCEPTION of unknown type");
  }
  vita_stack_trace();
  vita_error_screen("Unhandled exception.");
  sceKernelExitProcess(1);
  for (;;)
    ;
}

void LogMemory()
{
  SceKernelFreeMemorySizeInfo m{};
  m.size = sizeof(m);
  sceKernelGetFreeMemorySize(&m);
  vita_bootlog("free memory: user %d KB, video %d KB, contiguous %d KB", m.size_user / 1024,
               m.size_cdram / 1024, m.size_phycont / 1024);
}
// Copia una sola volta le impostazioni di partenza: quelle cambiate dall'utente restano sue
void SeedFile(const char* from, const char* to)
{
  if (FILE* f = fopen(to, "rb"))
  {
    fclose(f);
    return;
  }
  FILE* in = fopen(from, "rb");
  FILE* out = in ? fopen(to, "wb") : nullptr;
  char buffer[4096];
  size_t n;
  while (out && (n = fread(buffer, 1, sizeof(buffer), in)) > 0)
    fwrite(buffer, 1, n, out);
  if (in)
    fclose(in);
  if (out)
    fclose(out);
  vita_bootlog("default settings: %s %s", to, out ? "ok" : "NOT created");
}

/* STARTING is removed once the interface has been running for a while (Tweaks.cpp). Two starts in a row that did not
 * get there, or L held down, and Kodi opens with nothing of what was installed on top of it. */
constexpr const char* STARTING = "ux0:data/kodi-spdw/starting.txt";
bool SafeStart()
{
  int before = 0;
  if (FILE* f = fopen(STARTING, "r"))
  {
    if (fscanf(f, "%d", &before) != 1)
      before = 1;
    fclose(f);
  }
  SceCtrlData pad{};
  const bool held = sceCtrlPeekBufferPositive(0, &pad, 1) >= 0 && (pad.buttons & SCE_CTRL_LTRIGGER);
  vita_safe_start = held || before >= 2;
  if (vita_safe_start)
    vita_bootlog("SAFE START: %s", held ? "L was held down" : "the last two starts did not finish");
  if (FILE* f = fopen(STARTING, "w"))
  {
    fprintf(f, "%d\n", vita_safe_start ? 0 : before + 1);
    fclose(f);
  }
  return vita_safe_start;
}
} // namespace

int main(int argc, char* argv[])
{
  (void)argc;
  (void)argv;
  sceIoMkdir("ux0:data/kodi-spdw", 0777);
  sceIoMkdir("ux0:data/kodi-spdw/temp", 0777);
  // il log dell'avvio precedente resta: serve se Kodi si e' chiuso da solo
  sceIoRemove("ux0:data/kodi-spdw/boot.old.log");
  sceIoRename("ux0:data/kodi-spdw/boot.log", "ux0:data/kodi-spdw/boot.old.log");
  vita_bootlog("===== Codi on Vita (Kodi 21.3), build " SPDW_BUILD " =====");
  vita_pack_log();
  // Python termina il processo se i tre flussi standard non sono file validi
  if (FILE* f = fopen("ux0:data/kodi-spdw/stdin.txt", "w"))
    fclose(f);
  if (!freopen("ux0:data/kodi-spdw/stdin.txt", "r", stdin) ||
      !freopen("ux0:data/kodi-spdw/stdout.log", "w", stdout))
    vita_bootlog("WARNING: standard streams not reopened");
  // errori fatali di Python e delle librerie: altrimenti andrebbero persi
  if (freopen("ux0:data/kodi-spdw/stderr.log", "w", stderr))
    setvbuf(stderr, nullptr, _IONBF, 0);
  {
    struct stat a, b, c;
    vita_bootlog("streams: %d/%d %d/%d %d/%d", fileno(stdin), fstat(fileno(stdin), &a), fileno(stdout),
                 fstat(fileno(stdout), &b), fileno(stderr), fstat(fileno(stderr), &c));
  }
  vita_thread_name("Kodi interface");
  sceKernelChangeThreadPriority(0, 144); // l'interfaccia passa davanti agli add-on
  std::set_terminate(OnTerminate);
  vita_error_screen_reserve();
  LogMemory();
  vita_boot_start();
  vita_boot_step(3, "Console settings");

  for (const char* d : {"userdata", "userdata/addon_data", "userdata/addon_data/pvr.iptvsimple",
                        "userdata/addon_data/script.module.inputstreamhelper"})
    sceIoMkdir((std::string("ux0:data/kodi-spdw/") + d).c_str(), 0777);
  SeedFile("app0:system/spdw/iptv-1.xml",
           "ux0:data/kodi-spdw/userdata/addon_data/pvr.iptvsimple/instance-settings-1.xml");
  SeedFile("app0:system/spdw/guisettings.xml", "ux0:data/kodi-spdw/userdata/guisettings.xml");
  VITA::PrepareLook();

  // InputStream Helper does not know the Vita and stops add-ons that can play: its own option turns it off
  SeedFile("app0:system/spdw/inputstreamhelper.xml",
           "ux0:data/kodi-spdw/userdata/addon_data/script.module.inputstreamhelper/settings.xml");

  if (SafeStart())
    VITA::SafeLook();
  VITA::LoadTweaks(); // frequenze e scelte del menu SELECT

  vita_boot_step(8, "Network");
  vita_bootlog("network: module 0x%08X", sceSysmoduleLoadModule(SCE_SYSMODULE_NET));
  // la memoria e' condivisa da tutte le connessioni: con 1 MB pochi video aperti insieme bloccavano la rete
  for (int mb : {4, 2, 1})
  {
    SceNetInitParam np = {malloc(mb * 1024 * 1024), mb * 1024 * 1024, 0};
    const int r = np.memory ? sceNetInit(&np) : -1;
    vita_bootlog("network: init 0x%08X (%d MB)", r, mb);
    if (r >= 0)
      break;
    free(np.memory);
  }
  vita_bootlog("network: netctl 0x%08X", sceNetCtlInit());

  setenv("KODI_HOME", "app0:", 1);
  setenv("KODI_BIN_HOME", "app0:", 1);
  setenv("KODI_DATA", "ux0:data/kodi-spdw", 1);
  setenv("KODI_TEMP", "ux0:data/kodi-spdw/temp", 1);
  setenv("TMPDIR", "ux0:data/kodi-spdw/temp", 1);
  setenv("HOME", "ux0:data/kodi-spdw", 1);
  setenv("SSL_CERT_FILE", "app0:system/certs/cacert.pem", 1);
  setenv("PYTHONHOME", "app0:system/python", 1);
  setlocale(LC_NUMERIC, "C");

  auto params = std::make_shared<CAppParams>();
  params->SetStartFullScreen(true);
  params->SetStandAlone(true);
  params->SetPlatformDirectories(true);

  vita_deep_paths_clean();
  vita_bootlog("environment ready, entering XBMC_Run");
  CAppEnvironment::SetUp(params);
  const int status = XBMC_Run(true);
  CAppEnvironment::TearDown();
  vita_boot_stop();
  vita_bootlog("clean exit, status %d", status);
  if (status != 0)
  {
    SceIoStat st;
    const bool shacc = sceIoGetstat("ur0:data/libshacccg.suprx", &st) >= 0 ||
                       sceIoGetstat("ur0:data/external/libshacccg.suprx", &st) >= 0;
    vita_error_screen(shacc ? "Codi could not start: the reason is in the lines below."
                            : "MISSING ur0:data/libshacccg.suprx: install it with ShaRKBR33D and start Codi again.");
  }
  sceIoRemove(STARTING);
  sceKernelExitProcess(status);
  return status;
}
