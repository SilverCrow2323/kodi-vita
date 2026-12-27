/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Semafori leggeri per pthread-embedded. L'originale crea un semaforo del kernel per ogni mutex (e tre
 *  per ogni condizione) anche se nessuno aspettera' mai: Kodi ne aveva oltre 8000. Qui il contatore sta
 *  in memoria e il semaforo del kernel nasce solo alla prima attesa vera. Si aggancia con --wrap.
 *
 *  count > 0: permessi liberi;  count < 0: numero di thread in attesa.
 */
#ifndef LIGHTSEMA_TEST
#include "Standstill.h"

#include <psp2/kernel/error.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <vitasdk/utils.h>
#endif
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>

/* valori di pte_osResult */
enum { SEMA_OK = 0, SEMA_NO_RESOURCES, SEMA_GENERAL_FAILURE, SEMA_TIMEOUT, SEMA_INTERRUPTED };

typedef struct
{
  int count;
  SceUID kernel; /* 0 = non ancora creato */
} LightSema;

/* come pspThreadData in vita_osal.c */
typedef struct
{
  void* entry;
  void* argv;
  SceUID evid;
} ThreadData;

static SceUID kernelSema(LightSema* s)
{
  for (;;)
  {
    SceUID id = __atomic_load_n(&s->kernel, __ATOMIC_ACQUIRE);
    if (id)
      return id;
    SceUID mine = sceKernelCreateSema("", 0, 0, INT_MAX, NULL);
    if (mine < 0)
    {
      sceKernelDelayThread(1000); /* console piena: si riprova invece di fallire */
      continue;
    }
    SceUID none = 0;
    if (__atomic_compare_exchange_n(&s->kernel, &none, mine, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
      return mine;
    sceKernelDeleteSema(mine);
    return none;
  }
}

/* Rinuncia all'attesa. 1 = rinunciato; 0 = nel frattempo il permesso e' arrivato (e va consumato). */
static int giveUp(LightSema* s)
{
  int c = __atomic_load_n(&s->count, __ATOMIC_ACQUIRE);
  while (c < 0)
    if (__atomic_compare_exchange_n(&s->count, &c, c + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
      return 1;
  while (sceKernelWaitSema(s->kernel, 1, NULL) < 0)
    sceKernelDelayThread(1000);
  return 0;
}

static int cancelled(void)
{
  ThreadData** slot = (ThreadData**)vitasdk_get_pthread_data(0);
  unsigned int bits = 0;
  if (!slot || !*slot)
    return 0;
  sceKernelPollEventFlag((*slot)->evid, 1, SCE_EVENT_WAITAND, &bits);
  return bits & 1;
}

static int sleepOn(LightSema* s, const unsigned int* msecs, int cancellable)
{
  SceUID id = kernelSema(s);
  const uint64_t start = sceKernelGetProcessTimeWide();
  const uint64_t limit = msecs ? (uint64_t)*msecs * 1000 : UINT64_MAX;
  for (;;)
  {
    /* le attese annullabili si svegliano ogni tanto per controllare la richiesta */
    uint64_t passed = sceKernelGetProcessTimeWide() - start;
    uint64_t left = passed < limit ? limit - passed : 0;
    SceUInt slice = left > 1000000000u ? 1000000000u : (SceUInt)left;
    if (cancellable && slice > 50000)
      slice = 50000;
    int r = SCE_KERNEL_ERROR_WAIT_TIMEOUT;
    if (slice)
      r = sceKernelWaitSema(id, 1, &slice);
    if (r >= 0)
      return SEMA_OK;
    if (r != (int)SCE_KERNEL_ERROR_WAIT_TIMEOUT)
      sceKernelDelayThread(1000);
    if (cancellable && cancelled())
      return giveUp(s) ? SEMA_INTERRUPTED : SEMA_OK;
    if (sceKernelGetProcessTimeWide() - start >= limit)
      return giveUp(s) ? SEMA_TIMEOUT : SEMA_OK;
  }
}

static int pend(LightSema* s, const unsigned int* msecs, int cancellable)
{
  if (cancellable && cancelled())
    return SEMA_INTERRUPTED;
  if (__atomic_fetch_sub(&s->count, 1, __ATOMIC_ACQ_REL) > 0)
    return SEMA_OK;
  VITA_NOTE("it waits for another thread")
  const int place = vita_wait_begins(__builtin_frame_address(0));
  const int result = sleepOn(s, msecs, cancellable);
  vita_wait_ends(place);
  VITA_NOTE_END
  return result;
}

int __wrap_pte_osSemaphoreCreate(int initial, int* handle)
{
  LightSema* s = malloc(sizeof(*s));
  if (!s)
    return SEMA_NO_RESOURCES;
  s->count = initial;
  s->kernel = 0;
  *handle = (int)(intptr_t)s;
  return SEMA_OK;
}

int __wrap_pte_osSemaphoreDelete(int handle)
{
  LightSema* s = (LightSema*)(intptr_t)handle;
  if (s)
  {
    if (s->kernel)
      sceKernelDeleteSema(s->kernel);
    free(s);
  }
  return SEMA_OK;
}

int __wrap_pte_osSemaphorePost(int handle, int n)
{
  LightSema* s = (LightSema*)(intptr_t)handle;
  int old = __atomic_fetch_add(&s->count, n, __ATOMIC_ACQ_REL);
  if (old < 0) /* sveglia solo chi sta aspettando */
    sceKernelSignalSema(kernelSema(s), -old < n ? -old : n);
  return SEMA_OK;
}

int __wrap_pte_osSemaphorePend(int handle, unsigned int* msecs)
{
  return pend((LightSema*)(intptr_t)handle, msecs, 0);
}

int __wrap_pte_osSemaphoreCancellablePend(int handle, unsigned int* msecs)
{
  return pend((LightSema*)(intptr_t)handle, msecs, 1);
}

/* pthread-embedded accetta CLOCK_MONOTONIC ma poi confronta le scadenze con l'ora di sistema: ogni attesa
 * a tempo di Python scadeva subito e girava a vuoto. Rifiutandolo, Python usa l'ora di sistema. */
int __wrap_pthread_condattr_setclock(void* attr, int clock)
{
  (void)attr;
  return clock == 1 /* CLOCK_REALTIME */ ? 0 : 22 /* EINVAL */;
}
