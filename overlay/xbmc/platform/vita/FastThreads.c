/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  pthread-embedded cerca ogni variabile di thread in una lista e ogni mutex ricorsivo (tutti quelli di
 *  Kodi) passa da li' due volte per sapere "chi sono". Qui le variabili stanno in un vettore e l'identita'
 *  del thread e' l'indirizzo della sua area privata. Si aggancia con --wrap, come LightSema.c.
 */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void* sceKernelGetTLSAddr(int index);
void* vitasdk_get_tls_data(int thread);

/* --- variabili di thread. Il primo campo resta un "next" nullo: pte_osThreadDelete libera il blocco --- */
typedef struct
{
  void* next;
  unsigned int size;
  void* values[];
} Block;

static unsigned int lastKey;

int __wrap_pte_osTlsAlloc(unsigned int* key)
{
  *key = __atomic_fetch_add(&lastKey, 1, __ATOMIC_RELAXED);
  return 0;
}

void* __wrap_pte_osTlsGetValue(unsigned int key)
{
  const Block* b = *(Block**)vitasdk_get_tls_data(0);
  return b && key < b->size ? b->values[key] : NULL;
}

int __wrap_pte_osTlsSetValue(unsigned int key, void* value)
{
  Block** slot = (Block**)vitasdk_get_tls_data(0);
  Block* b = *slot;
  if (!b || key >= b->size)
  {
    const unsigned int old = b ? b->size : 0, size = (key | 15) + 17;
    b = realloc(b, sizeof(Block) + size * sizeof(void*));
    if (!b)
      return 1; /* PTE_OS_NO_RESOURCES */
    memset(b->values + old, 0, (size - old) * sizeof(void*));
    b->next = NULL;
    b->size = size;
    *slot = b;
  }
  b->values[key] = value;
  return 0;
}

/* --- mutex: stessa struttura e stesso protocollo di pthread-embedded --- */
typedef struct
{
  int sema;
  int lock; /* 0 libero, 1 preso, -1 preso e forse qualcuno aspetta */
  int count;
  int kind; /* 0 normale, 1 ricorsivo, 2 controllo errori */
  void* owner;
} Mutex;

#define STATIC_FIRST ((Mutex*)-3) /* PTHREAD_ERRORCHECK_MUTEX_INITIALIZER e seguenti */

int pte_mutex_check_need_init(Mutex** m);
unsigned int pte_relmillisecs(const struct timespec* t);
int __wrap_pte_osSemaphorePend(int s, unsigned int* msecs);
int __wrap_pte_osSemaphorePost(int s, int n);

static inline void* me(void)
{
  return sceKernelGetTLSAddr(0x89); /* la stessa casella che usa newlib: diversa per ogni thread */
}

static inline int take(Mutex* x)
{
  int free = 0;
  return __atomic_compare_exchange_n(&x->lock, &free, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

static int wait(Mutex* x, const struct timespec* until)
{
  /* quasi sempre si libera subito: qualche giro costa meno che addormentarsi */
  for (int i = 0; i < 60; i++)
  {
    if (__atomic_load_n(&x->lock, __ATOMIC_RELAXED) == 0 && take(x))
      return 0;
    __asm__ volatile("yield");
  }
  while (__atomic_exchange_n(&x->lock, -1, __ATOMIC_ACQUIRE) != 0)
  {
    unsigned int ms = until ? pte_relmillisecs(until) : 0;
    const int r = __wrap_pte_osSemaphorePend(x->sema, until ? &ms : NULL);
    if (r == 3 /* PTE_OS_TIMEOUT */)
      return ETIMEDOUT;
    if (r != 0)
      return EINVAL;
  }
  return 0;
}

static int lock(Mutex** m, const struct timespec* until, int block)
{
  if (!*m)
    return EINVAL;
  if (*m >= STATIC_FIRST)
  {
    const int r = pte_mutex_check_need_init(m);
    if (r)
      return r;
  }
  Mutex* x = *m;
  if (x->kind == 0)
    return take(x) ? 0 : block ? wait(x, until) : EBUSY;

  void* self = me();
  if (x->owner == self) /* solo questo thread puo' averci scritto se stesso */
  {
    if (x->kind != 1)
      return block ? EDEADLK : EBUSY;
    x->count++;
    return 0;
  }
  if (!take(x))
  {
    const int r = block ? wait(x, until) : EBUSY;
    if (r)
      return r;
  }
  x->count = 1;
  x->owner = self;
  return 0;
}

int __wrap_pthread_mutex_lock(Mutex** m) { return lock(m, NULL, 1); }
int __wrap_pthread_mutex_trylock(Mutex** m) { return lock(m, NULL, 0); }
int __wrap_pthread_mutex_timedlock(Mutex** m, const struct timespec* t) { return lock(m, t, 1); }

int __wrap_pthread_mutex_unlock(Mutex** m)
{
  Mutex* x = *m;
  if (!x)
    return EINVAL;
  if (x >= STATIC_FIRST)
    return EINVAL;
  if (x->kind != 0)
  {
    if (x->owner != me())
      return EPERM;
    if (x->kind == 1 && --x->count)
      return 0;
    x->owner = NULL;
  }
  const int old = __atomic_exchange_n(&x->lock, 0, __ATOMIC_RELEASE);
  if (old < 0)
    return __wrap_pte_osSemaphorePost(x->sema, 1) == 0 ? 0 : EINVAL;
  return old || x->kind != 0 ? 0 : EPERM;
}
