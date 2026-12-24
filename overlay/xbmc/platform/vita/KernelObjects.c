/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Conta gli oggetti del kernel (semafori, mutex, thread, eventi) e scrive nel log quando la console
 *  ne rifiuta uno: pthread-embedded ignora questi errori, che riemergono piu' tardi come "Invalid argument".
 */
#include "BootLog.h"
#include <malloc.h>
#include <string.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

extern int _newlib_heap_size_user;

static int live[4], peak[4], failed;
static const char* const names[4] = {"semaphore", "mutex", "thread", "event flag"};

static SceUID made(int kind, SceUID id)
{
  if (id < 0)
  {
    if (__atomic_fetch_add(&failed, 1, __ATOMIC_RELAXED) < 8)
      vita_bootlog("KERNEL ERROR: %s not created 0x%08X (alive: %d semaphores, %d mutexes, %d threads, %d events)",
                   names[kind], id, live[0], live[1], live[2], live[3]);
    return id;
  }
  int n = __atomic_add_fetch(&live[kind], 1, __ATOMIC_RELAXED);
  if (n > peak[kind])
    peak[kind] = n;
  return id;
}

void vita_kernel_objects(const char* when)
{
  vita_bootlog("kernel objects (%s): semaphores %d (max %d), mutexes %d (max %d), threads %d (max %d), events %d (max %d), refused %d",
               when, live[0], peak[0], live[1], peak[1], live[2], peak[2], live[3], peak[3], failed);
}

void vita_memory_status(int frames)
{
  SceKernelFreeMemorySizeInfo m;
  m.size = sizeof(m);
  sceKernelGetFreeMemorySize(&m);
  struct mallinfo h = mallinfo();
  vita_bootlog("status: %d frames, heap %d MB used (peak %d) of %d, free user %d KB, video %d KB, contiguous %d KB, "
               "threads %d, semaphores %d, refused %d",
               frames, h.uordblks >> 20, h.arena >> 20, _newlib_heap_size_user >> 20, m.size_user / 1024, m.size_cdram / 1024,
               m.size_phycont / 1024, live[2], live[0], failed);
}

/* --- elenco dei thread, per il menu "Running processes": costa solo quando qualcuno lo guarda --- */
#define MAX_THREADS 96
static struct { SceUID id; char name[28]; } threads[MAX_THREADS];

static void threadBorn(SceUID id)
{
  for (int i = 0; id > 0 && i < MAX_THREADS; i++)
  {
    SceUID none = 0;
    if (__atomic_compare_exchange_n(&threads[i].id, &none, id, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
    {
      strcpy(threads[i].name, "helper");
      return;
    }
  }
}

static void threadGone(SceUID id)
{
  for (int i = 0; i < MAX_THREADS; i++)
    if (threads[i].id == id)
      __atomic_store_n(&threads[i].id, 0, __ATOMIC_RELEASE);
}

void vita_thread_name(const char* name)
{
  const SceUID id = sceKernelGetThreadId();
  for (int pass = 0; pass < 2; pass++)
  {
    for (int i = 0; i < MAX_THREADS; i++)
      if (threads[i].id == id)
      {
        strlcpy(threads[i].name, name, sizeof(threads[i].name));
        return;
      }
    threadBorn(id);
  }
}

int vita_threads(VitaThread* out, int max)
{
  int n = 0;
  for (int i = 0; i < MAX_THREADS && n < max; i++)
  {
    SceKernelThreadInfo t;
    memset(&t, 0, sizeof(t));
    t.size = sizeof(t);
    if (!threads[i].id || sceKernelGetThreadInfo(threads[i].id, &t) < 0)
      continue;
    out[n].id = threads[i].id;
    out[n].run_us = t.runClocks;
    strlcpy(out[n].name, threads[i].name, sizeof(out[n].name));
    n++;
  }
  return n;
}

#define GONE(kind, r) do { if ((r) >= 0) __atomic_sub_fetch(&live[kind], 1, __ATOMIC_RELAXED); } while (0)

SceUID __real_sceKernelCreateSema(const char*, SceUInt, int, int, SceKernelSemaOptParam*);
SceUID __wrap_sceKernelCreateSema(const char* n, SceUInt a, int i, int m, SceKernelSemaOptParam* o)
{ return made(0, __real_sceKernelCreateSema(n, a, i, m, o)); }
int __real_sceKernelDeleteSema(SceUID);
int __wrap_sceKernelDeleteSema(SceUID id) { int r = __real_sceKernelDeleteSema(id); GONE(0, r); return r; }

SceUID __real_sceKernelCreateMutex(const char*, SceUInt, int, SceKernelMutexOptParam*);
SceUID __wrap_sceKernelCreateMutex(const char* n, SceUInt a, int i, SceKernelMutexOptParam* o)
{ return made(1, __real_sceKernelCreateMutex(n, a, i, o)); }
int __real_sceKernelDeleteMutex(SceUID);
int __wrap_sceKernelDeleteMutex(SceUID id) { int r = __real_sceKernelDeleteMutex(id); GONE(1, r); return r; }

SceUID __real_sceKernelCreateThread(const char*, SceKernelThreadEntry, int, SceSize, SceUInt, int, const SceKernelThreadOptParam*);
SceUID __wrap_sceKernelCreateThread(const char* n, SceKernelThreadEntry e, int p, SceSize s, SceUInt a, int c, const SceKernelThreadOptParam* o)
{ SceUID id = made(2, __real_sceKernelCreateThread(n, e, p, s, a, c, o)); threadBorn(id); return id; }
int __real_sceKernelDeleteThread(SceUID);
int __wrap_sceKernelDeleteThread(SceUID id) { int r = __real_sceKernelDeleteThread(id); GONE(2, r); threadGone(id); return r; }
int __real_sceKernelExitDeleteThread(int);
int __wrap_sceKernelExitDeleteThread(int s) { GONE(2, 0); threadGone(sceKernelGetThreadId()); return __real_sceKernelExitDeleteThread(s); }

SceUID __real_sceKernelCreateEventFlag(const char*, int, int, SceKernelEventFlagOptParam*);
SceUID __wrap_sceKernelCreateEventFlag(const char* n, int a, int b, SceKernelEventFlagOptParam* o)
{ return made(3, __real_sceKernelCreateEventFlag(n, a, b, o)); }
int __real_sceKernelDeleteEventFlag(int);
int __wrap_sceKernelDeleteEventFlag(int id) { int r = __real_sceKernelDeleteEventFlag(id); GONE(3, r); return r; }
