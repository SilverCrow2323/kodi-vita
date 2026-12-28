/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Annota nel log gli indirizzi di ritorno presenti nella pila, confrontabili con kodi.elf:
 *  arm-vita-eabi-addr2line -Cfe kodi.elf 0x...   Va chiamata solo quando il programma sta per chiudersi:
 *  un'eccezione non gestita lascia la pila intatta, quindi si vede anche chi l'ha lanciata.
 */
#include "BootLog.h"
#include <psp2/kernel/threadmgr.h>
#include <stdint.h>
#include <stdio.h>

extern char __executable_start[], etext[];

void vita_stack_trace_from(void* from, void* stack_end)
{
  const uintptr_t lo = (uintptr_t)__executable_start, hi = (uintptr_t)etext;
  uint32_t* sp = (uint32_t*)((uintptr_t)from & ~3u);
  uint32_t* end = stack_end ? (uint32_t*)stack_end : sp + 256;
  if (end > sp + 1200)
    end = sp + 1200;
  char list[300];
  int n = 0, found = 0;
  list[0] = 0;
  for (; sp < end && found < 30; sp++)
  {
    uint32_t v = *sp;
    if (v < lo + 8 || v >= hi || (v & 3) == 2)
      continue;
    int call;
    if (v & 1)
    {
      const uint16_t* p = (const uint16_t*)(v & ~1u);
      call = ((p[-2] & 0xF800) == 0xF000 && (p[-1] & 0xC000) == 0xC000) || (p[-1] & 0xFF87) == 0x4780;
    }
    else
    {
      uint32_t w = ((const uint32_t*)v)[-1];
      call = (w & 0x0F000000) == 0x0B000000 || (w & 0xFE000000) == 0xFA000000 || (w & 0x0FFFFFF0) == 0x012FFF30;
    }
    if (call)
    {
      n += snprintf(list + n, sizeof(list) - n, " %08X", (unsigned)(v - lo + 0x81000000u));
      if (++found % 10 == 0)
      {
        vita_bootlog("stack:%s", list);
        n = 0;
        list[0] = 0;
      }
    }
  }
  if (n)
    vita_bootlog("stack:%s", list);
}

void vita_stack_trace(void)
{
  SceKernelThreadInfo t;
  t.size = sizeof(t);
  const int known = sceKernelGetThreadInfo(sceKernelGetThreadId(), &t) >= 0; /* mai oltre la fine della pila */
  vita_stack_trace_from(__builtin_frame_address(0), known ? (char*)t.stack + t.stackSize : NULL);
}
