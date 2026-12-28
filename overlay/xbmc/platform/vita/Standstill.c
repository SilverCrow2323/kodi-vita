/*
 *  Copyright (C) 2026 SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Says in boot.log where the interface is when it has not drawn anything for some seconds: what it waits for is
// not to be seen in Kodi's log. Its thread notes where it goes to sleep; another one looks at that now and then.

#include "BootLog.h"
#include "PackFiles.h"
#include "Standstill.h"

#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <string.h>

#define LIMIT 5000000ull // microseconds

void* vita_main_tls;
void* volatile vita_main_sp;
const char* volatile vita_main_does;

static void* stack_end;
static volatile SceUInt64 last_frame;
static volatile int told;

void vita_stack_trace_from(void* from, void* stack_end);

static SceUID main_thread;
static volatile SceKernelSysClock clocks_at_frame;

static SceKernelSysClock Clocks(SceKernelThreadInfo* t)
{
  memset(t, 0, sizeof(*t));
  t->size = sizeof(*t);
  return sceKernelGetThreadInfo(main_thread, t) >= 0 ? t->runClocks : 0;
}

void vita_frame_drawn(void)
{
  const SceUInt64 now = sceKernelGetProcessTimeWide(), before = last_frame;
  last_frame = now;
  static SceUInt64 asked;
  if (now - asked > 500000) // once in a while is enough
  {
    SceKernelThreadInfo t;
    asked = now;
    clocks_at_frame = Clocks(&t);
  }
  if (told)
  {
    told = 0;
    vita_bootlog("the interface goes on, after %u s", (unsigned)((now - before) / 1000000));
  }
}

// ---- closing: who waits for whom, if it takes long

#define PLACES 128

static struct
{
  SceUID thread;
  void* sp;
  SceUInt64 since;
} waits[PLACES];
static volatile SceUInt64 closing;

int vita_wait_begins(void* sp)
{
  const SceUID me = sceKernelGetThreadId();
  for (int i = 0; i < PLACES; i++)
  {
    const int at = ((unsigned)me / 2 + i) % PLACES;
    SceUID none = 0;
    if (__atomic_compare_exchange_n(&waits[at].thread, &none, me, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
    {
      waits[at].sp = sp;
      waits[at].since = sceKernelGetProcessTimeWide();
      return at;
    }
  }
  return -1;
}

void vita_wait_ends(int place)
{
  if (place >= 0)
    __atomic_store_n(&waits[place].thread, 0, __ATOMIC_RELEASE);
}

void vita_closing(void)
{
  closing = sceKernelGetProcessTimeWide();
}

static void Closing(void)
{
  static int listed;
  const SceUInt64 now = sceKernelGetProcessTimeWide(), passed = now - closing;
  if (passed > 60000000)
  {
    // settings are saved before anything else, and SQLite finishes or takes back what it was writing at the next start
    vita_bootlog("closed by force: something did not stop");
    sceKernelExitProcess(0);
  }
  if (listed || passed < 25000000)
    return;
  listed = 1;
  for (int i = 0; i < PLACES; i++)
  {
    const SceUID id = waits[i].thread;
    SceKernelThreadInfo t;
    memset(&t, 0, sizeof(t));
    t.size = sizeof(t);
    if (!id || sceKernelGetThreadInfo(id, &t) < 0)
      continue;
    vita_bootlog("closing takes long: thread %x \"%s\" has waited for %u s", id, t.name, (unsigned)((now - waits[i].since) / 1000000));
    vita_stack_trace_from(waits[i].sp, (char*)t.stack + t.stackSize);
  }
}

static int Watch(SceSize size, void* arguments)
{
  for (;;)
  {
    sceKernelDelayThread(1000000);
    if (closing)
      Closing();
    if (told || !last_frame || sceKernelGetProcessTimeWide() - last_frame < LIMIT)
      continue;
    const char* does = vita_main_does;
    void* sp = vita_main_sp;
    told = 1;
    SceKernelThreadInfo t;
    const unsigned ran = (unsigned)((Clocks(&t) - clocks_at_frame) / 1000);
    vita_bootlog("the interface stands still: %s; it ran for %u ms, status %x, waits %x %x, core %d", does ? does : "it is busy",
                 ran, t.status, t.waitType, t.waitId, t.currentCpuId);
    if (sp)
      vita_stack_trace_from(sp, stack_end); // when it is busy, where it last waited
  }
  return 0;
}

void vita_watch_interface(void)
{
  SceKernelThreadInfo t;
  t.size = sizeof(t);
  if (sceKernelGetThreadInfo(sceKernelGetThreadId(), &t) >= 0)
    stack_end = (char*)t.stack + t.stackSize;
  main_thread = sceKernelGetThreadId();
  last_frame = sceKernelGetProcessTimeWide(); // the time of the boot screen does not count
  vita_main_tls = sceKernelGetTLSAddr(0x89);
  const SceUID id = sceKernelCreateThread("standstill", Watch, 100, 0x4000, 0, 0, NULL);
  if (id >= 0)
    sceKernelStartThread(id, 0, NULL);
}

// what may take long and has no lock of ours in it
#define NOTED(type, name, params, args, what) \
  type __real_##name params; \
  type __wrap_##name params \
  { \
    VITA_NOTE(what) \
    const type result = __real_##name args; \
    VITA_NOTE_END \
    return result; \
  }

NOTED(int, sceKernelDelayThread, (SceUInt us), (us), "it sleeps")
NOTED(int, sceKernelWaitThreadEnd, (SceUID t, int* s, SceUInt* u), (t, s, u), "it waits for the end of a thread")
SceSSize __real_sceIoRead(SceUID f, void* b, SceSize n);
SceSSize __wrap_sceIoRead(SceUID f, void* b, SceSize n)
{
  VITA_NOTE("it reads a file")
  const SceSSize result = VITA_IN_PACK(f) ? vita_pack_read(f, b, n) : __real_sceIoRead(f, b, n);
  VITA_NOTE_END
  return result;
}
NOTED(SceSSize, sceIoWrite, (SceUID f, const void* b, SceSize n), (f, b, n), "it writes a file")
NOTED(int, sceIoSyncByFd, (SceUID f, int x), (f, x), "it saves a file")
NOTED(int, sceNetEpollWait, (int e, SceNetEpollEvent* v, int n, int t), (e, v, n, t), "it waits for the network")
NOTED(int, sceNetConnect, (int s, const SceNetSockaddr* a, unsigned int l), (s, a, l), "it connects")
NOTED(int, sceNetRecvfrom, (int s, void* b, unsigned int n, int f, SceNetSockaddr* a, unsigned int* l), (s, b, n, f, a, l), "it reads from the network")
