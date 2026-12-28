/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Se Kodi si chiude per un errore, ne scrive il motivo sullo schermo (senza GPU) e aspetta un tasto.
 */
#include "BootLog.h"
#include "BootScreen.h"
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/io/fcntl.h>
#include <string.h>

/* 2 MB messi da parte all'avvio: poi vitaGL occupa tutta la memoria video */
static SceUID reserved = -1;
void vita_error_screen_reserve(void)
{
  reserved = sceKernelAllocMemBlock("kodi_errore", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 2 * 1024 * 1024, NULL);
  if (reserved < 0)
    vita_bootlog("WARNING: no reserved memory for the error screen 0x%08X", reserved);
}

static SceUID allocScreen(const char* n, SceKernelMemBlockType t, SceSize s, SceKernelAllocMemBlockOpt* o)
{
  if (reserved >= 0 && s <= 2 * 1024 * 1024)
    return reserved;
  SceUID id = sceKernelAllocMemBlock(n, t, s, o);
  if (id < 0)
    id = sceKernelAllocMemBlock(n, SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, (s + 0xFFFFF) & ~0xFFFFF, o);
  return id;
}
#define sceKernelAllocMemBlock allocScreen
#include "debugscreen/debugScreen.c"
#undef sceKernelAllocMemBlock

#define ROOT "ux0:data/kodi-spdw/"
static char text[24 * 1024 + 1];
static int shown;

static void line(const char* s)
{
  char b[117]; /* 120 colonne */
  strncpy(b, s, sizeof(b) - 1);
  b[sizeof(b) - 1] = 0;
  psvDebugScreenPrintf("%s\n", b);
}

/* ultime righe di un file; con filter solo quelle che lo contengono */
static void tail(const char* file, const char* filter, int max, int skip)
{
  SceUID f = sceIoOpen(file, SCE_O_RDONLY, 0);
  if (f < 0)
  {
    line("  (no file)");
    return;
  }
  SceOff size = sceIoLseek(f, 0, SCE_SEEK_END);
  sceIoLseek(f, size > 24 * 1024 ? size - 24 * 1024 : 0, SCE_SEEK_SET);
  int n = sceIoRead(f, text, sizeof(text) - 1);
  sceIoClose(f);
  text[n > 0 ? n : 0] = 0;
  const char* keep[32];
  int count = 0;
  for (char* s = strtok(text, "\r\n"); s; s = strtok(NULL, "\r\n"))
    if (!filter || strstr(s, filter))
      keep[count++ % max] = s;
  for (int i = count > max ? count - max : 0; i < count; i++)
    line((int)strlen(keep[i % max]) > skip ? keep[i % max] + skip : keep[i % max]);
  if (!count)
    line("  (empty)");
}

void vita_error_screen(const char* why)
{
  vita_boot_stop();
  if (__atomic_exchange_n(&shown, 1, __ATOMIC_SEQ_CST))
  {
    sceKernelExitDeleteThread(0);
    return;
  }
  vita_kernel_objects("on exit");
  vita_bootlog("error screen: %s", why);
  if (psvDebugScreenInit() < 0)
  {
    vita_bootlog("error screen not available");
    return;
  }
  psvDebugScreenPrintf("\e[36mKODI SPDW - stopped by an error\e[0m\n%s\n\n\e[33mboot.log\e[0m\n", why);
  tail(ROOT "boot.log", NULL, 16, 0);
  psvDebugScreenPrintf("\n\e[33mkodi.log (errors)\e[0m\n");
  tail(ROOT "temp/kodi.log", " error <", 10, 24);
  psvDebugScreenPrintf("\n\e[33mstderr.log\e[0m\n");
  tail(ROOT "stderr.log", NULL, 5, 0);
  psvDebugScreenPrintf("\n\e[36mTake a photo of this screen. Press X to exit.\e[0m");

  SceCtrlData pad;
  do /* un tasto gia' premuto non deve chiudere subito */
  {
    sceKernelDelayThread(20000);
    memset(&pad, 0, sizeof(pad));
    sceCtrlPeekBufferPositive(0, &pad, 1);
  } while (pad.buttons & SCE_CTRL_CROSS);
  do
  {
    sceKernelDelayThread(20000);
    sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
    sceCtrlPeekBufferPositive(0, &pad, 1);
  } while (!(pad.buttons & SCE_CTRL_CROSS));
}

/* uscite decise da librerie (Python, FFmpeg, libstdc++): di solito non lasciano traccia */
void __real_exit(int);
void __real_abort(void);
__attribute__((weak)) void __wrap_exit(int code)
{
  vita_bootlog("exit(%d) from %p", code, __builtin_return_address(0));
  if (code)
    vita_error_screen("A library closed the program (exit).");
  sceKernelExitProcess(code);
  __real_exit(code);
}
__attribute__((weak)) void __wrap_abort(void)
{
  vita_bootlog("abort() from %p", __builtin_return_address(0));
  vita_error_screen("Internal error (abort).");
  sceKernelExitProcess(1);
  __real_abort();
}
