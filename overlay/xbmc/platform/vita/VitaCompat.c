/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "BootLog.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <psp2/io/devctl.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <dlfcn.h>
#include <ifaddrs.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/statfs.h>
#include <sys/sysinfo.h>
#include <sys/uio.h>

#define BOOTLOG "ux0:data/kodi-spdw/boot.log"

void vita_bootlog(const char* fmt, ...)
{
  char b[512];
  int n = snprintf(b, sizeof(b), "[%8llu ms] ",
                   (unsigned long long)(sceKernelGetProcessTimeWide() / 1000));
  va_list a;
  va_start(a, fmt);
  int m = vsnprintf(b + n, sizeof(b) - n - 1, fmt, a);
  va_end(a);
  if (m < 0)
    return;
  n += m;
  if (n > (int)sizeof(b) - 2)
    n = sizeof(b) - 2;
  b[n++] = '\n';
  SceUID f = sceIoOpen(BOOTLOG, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
  if (f >= 0)
  {
    sceIoWrite(f, b, n);
    sceIoClose(f);
  }
}

void vita_updatelog(const char* fmt, ...)
{
  char b[512];
  const time_t now = time(NULL);
  struct tm t;
  localtime_r(&now, &t);
  int n = strftime(b, 32, "%Y-%m-%d %H:%M:%S  ", &t);
  va_list a;
  va_start(a, fmt);
  const int m = vsnprintf(b + n, sizeof(b) - n - 1, fmt, a);
  va_end(a);
  if (m < 0)
    return;
  n = n + m > (int)sizeof(b) - 2 ? (int)sizeof(b) - 2 : n + m;
  b[n++] = '\n';
  SceUID f = sceIoOpen("ux0:data/kodi-spdw/update.log", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
  if (f >= 0)
  {
    sceIoWrite(f, b, n);
    sceIoClose(f);
  }
}

/* Niente librerie dinamiche desktop: ogni richiesta fallisce in modo esplicito. */
/* Uniche eccezioni: IPTV Simple e InputStream Adaptive, collegati dentro l'eseguibile. */
extern int ADDON_Create(void*);
extern const char* ADDON_GetTypeVersion(int);
extern const char* ADDON_GetTypeMinVersion(int);
extern int isa_ADDON_Create(void*); /* rinominati da isa.sh */
extern const char* isa_ADDON_GetTypeVersion(int);
extern const char* isa_ADDON_GetTypeMinVersion(int);
static const char iptvHandle, isaHandle;
void* dlopen(const char* p, int f)
{
  (void)f;
  if (p && strstr(p, "pvr.iptvsimple"))
    return (void*)&iptvHandle;
  if (p && strstr(p, "inputstream.adaptive"))
    return (void*)&isaHandle;
  vita_bootlog("dlopen refused: %s", p ? p : "(null)"); return NULL;
}
void* dlsym(void* h, const char* s)
{
  const int isa = h == (void*)&isaHandle;
  if ((h != (void*)&iptvHandle && !isa) || !s)
    return NULL;
  if (!strcmp(s, "ADDON_Create"))
    return isa ? (void*)isa_ADDON_Create : (void*)ADDON_Create;
  if (!strcmp(s, "ADDON_GetTypeVersion"))
    return isa ? (void*)isa_ADDON_GetTypeVersion : (void*)ADDON_GetTypeVersion;
  if (!strcmp(s, "ADDON_GetTypeMinVersion"))
    return isa ? (void*)isa_ADDON_GetTypeMinVersion : (void*)ADDON_GetTypeMinVersion;
  return NULL;
}
int dlclose(void* h) { (void)h; return 0; }
char* dlerror(void) { return "dynamic libraries are not available on PS Vita"; }

int sysinfo(struct sysinfo* s)
{
  SceKernelFreeMemorySizeInfo i;
  memset(&i, 0, sizeof(i));
  memset(s, 0, sizeof(*s));
  i.size = sizeof(i);
  if (sceKernelGetFreeMemorySize(&i) < 0)
  {
    errno = EIO;
    return -1;
  }
  s->uptime = (long)(sceKernelGetProcessTimeWide() / 1000000);
  s->totalram = 365UL * 1024 * 1024; /* modalita' a memoria estesa */
  s->freeram = i.size_user;
  s->mem_unit = 1;
  return 0;
}

static int devinfo(const char* path, SceIoDevInfo* i)
{
  char dev[16];
  const char* c = strchr(path, ':');
  size_t n = c ? (size_t)(c - path) + 1 : 0;
  if (n == 0 || n >= sizeof(dev))
    strcpy(dev, "ux0:");
  else
  {
    memcpy(dev, path, n);
    dev[n] = 0;
  }
  memset(i, 0, sizeof(*i));
  if (sceIoDevctl(dev, 0x3001, NULL, 0, i, sizeof(*i)) < 0)
  {
    errno = EIO;
    return -1;
  }
  return 0;
}

int statfs(const char* p, struct statfs* s)
{
  SceIoDevInfo i;
  if (devinfo(p, &i) < 0)
    return -1;
  memset(s, 0, sizeof(*s));
  s->f_bsize = i.cluster_size ? i.cluster_size : 1;
  s->f_blocks = i.max_size / s->f_bsize;
  s->f_bfree = s->f_bavail = i.free_size / s->f_bsize;
  return 0;
}

ssize_t readv(int fd, const struct iovec* v, int n)
{
  ssize_t t = 0;
  for (int i = 0; i < n; i++)
  {
    ssize_t r = read(fd, v[i].iov_base, v[i].iov_len);
    if (r < 0)
      return t ? t : r;
    t += r;
    if ((size_t)r < v[i].iov_len)
      break;
  }
  return t;
}

ssize_t writev(int fd, const struct iovec* v, int n)
{
  ssize_t t = 0;
  for (int i = 0; i < n; i++)
  {
    ssize_t r = write(fd, v[i].iov_base, v[i].iov_len);
    if (r < 0)
      return t ? t : r;
    t += r;
    if ((size_t)r < v[i].iov_len)
      break;
  }
  return t;
}

int ioctl(int fd, unsigned long q, ...)
{
  if (q == FIONBIO)
  {
    va_list a;
    va_start(a, q);
    const int* on = va_arg(a, int*);
    va_end(a);
    const int f = fcntl(fd, F_GETFL, 0);
    return fcntl(fd, F_SETFL, on && *on ? f | O_NONBLOCK : f & ~O_NONBLOCK);
  }
  errno = ENOTTY;
  return -1;
}
void* mmap(void* a, size_t l, int p, int f, int fd, off_t o) { (void)a; (void)l; (void)p; (void)f; (void)fd; (void)o; errno = ENOMEM; return MAP_FAILED; }
int munmap(void* a, size_t l) { (void)a; (void)l; errno = EINVAL; return -1; }
int getifaddrs(struct ifaddrs** i) { *i = NULL; errno = ENOSYS; return -1; }
void freeifaddrs(struct ifaddrs* i) { (void)i; }

/* La Vita non ha processi figli ne' collegamenti simbolici. */
int execvp(const char* f, char* const a[]) { (void)f; (void)a; errno = ENOSYS; return -1; }
pid_t waitpid(pid_t p, int* s, int o) { (void)p; (void)s; (void)o; errno = ECHILD; return -1; }
ssize_t readlink(const char* p, char* b, size_t n) { (void)p; (void)b; (void)n; errno = EINVAL; return -1; }

/* Ambiente emulato per le DLL desktop: qui non serve. */
void init_emu_environ(void) {}
void update_emu_environ(void) {}
void cleanup_emu_environ(void) {}

#undef getrusage
int vita_getrusage(int who, struct rusage* u)
{
  (void)who;
  memset(u, 0, sizeof(*u));
  const SceUInt64 us = sceKernelGetProcessTimeWide();
  u->ru_utime.tv_sec = us / 1000000;
  u->ru_utime.tv_usec = us % 1000000;
  return 0;
}
