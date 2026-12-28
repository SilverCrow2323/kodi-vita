/*
 *  Kodi on Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "PackFiles.h"

#include "BootLog.h"

#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PACK "app0:data.pak"
#define FOLDER 0xFFFFFFFFu
#define NOT_FOUND ((int)0x80010002)
#define BAD_FILE ((int)0x80010009)
#define TOO_MANY ((int)0x80010018)
#define READ_ONLY ((int)0x8001001E)
#define OPEN_FILES 256

typedef struct
{
  uint32_t name, at, size;
} Entry;

static Entry* entries;
static const char* names;
static uint32_t count;
static SceUID pack = -1;
static SceDateTime date;
static volatile int state; /* 0 not looked at, 1 being read, 2 ready, 3 there is none */

/* A file or folder that is open. The generation tells a new one from an old number. */
static struct
{
  volatile int used;
  uint32_t entry, next;
  int64_t at;
} open_files[OPEN_FILES];

SceUID __real_sceIoOpen(const char* path, int flags, SceMode mode);
int __real_sceIoClose(SceUID fd);
SceSSize __real_sceIoRead(SceUID fd, void* data, SceSize size);
SceSSize __real_sceIoPread(SceUID fd, void* data, SceSize size, SceOff at);
SceOff __real_sceIoLseek(SceUID fd, SceOff offset, int whence);
long __real_sceIoLseek32(SceUID fd, long offset, int whence);
int __real_sceIoGetstatByFd(SceUID fd, SceIoStat* stat);
int __real_sceIoDread(SceUID fd, SceIoDirent* out);
int __real_sceIoDclose(SceUID fd);

/* lower case, and "/" before all else: what is in a folder comes right after it */
static inline unsigned char Rank(char c)
{
  return c == '/' ? 1 : c >= 'A' && c <= 'Z' ? c + 32 : (unsigned char)c;
}

static int Compare(const char* a, const char* b)
{
  while (*a && Rank(*a) == Rank(*b))
    a++, b++;
  return Rank(*a) - Rank(*b);
}

static void Load(void)
{
  int none = 0;
  if (!__atomic_compare_exchange_n(&state, &none, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
  {
    while (state == 1)
      sceKernelDelayThread(100);
    return;
  }
  uint32_t head[4];
  uint8_t* data = NULL;
  SceIoStat stat = {0};
  pack = __real_sceIoOpen(PACK, SCE_O_RDONLY, 0);
  if (pack >= 0 && __real_sceIoRead(pack, head, 16) == 16 && head[0] == 0x314B5053 && head[1] < 100000 &&
      head[2] < (16u << 20))
  {
    const SceSize size = head[1] * sizeof(Entry) + head[2];
    data = malloc(size);
    if (data && __real_sceIoRead(pack, data, size) == (SceSSize)size && data[size - 1] == 0)
    {
      entries = (Entry*)data;
      names = (const char*)(data + head[1] * sizeof(Entry));
      count = head[1];
      if (__real_sceIoGetstatByFd(pack, &stat) >= 0)
        date = stat.st_mtime;
      __atomic_store_n(&state, 2, __ATOMIC_RELEASE);
      return;
    }
  }
  if (pack >= 0)
    __real_sceIoClose(pack);
  free(data);
  __atomic_store_n(&state, 3, __ATOMIC_RELEASE);
}

/* The path below app0:, without doubled slashes, "." and "..". 0 if it is not for us. */
static int Clean(const char* path, char* out, size_t room)
{
  if (!path || strncasecmp(path, "app0:", 5) != 0)
    return 0;
  if (state < 2)
    Load();
  if (state != 2)
    return 0;
  size_t n = 0;
  for (const char* p = path + 5; *p;)
  {
    const size_t length = strcspn(p, "/\\");
    if (length == 2 && p[0] == '.' && p[1] == '.')
    {
      while (n > 0 && out[--n] != '/')
        ;
    }
    else if (length > 0 && !(length == 1 && p[0] == '.'))
    {
      if (n + length + 2 > room)
        return 0;
      if (n)
        out[n++] = '/';
      memcpy(out + n, p, length);
      n += length;
    }
    p += length;
    p += *p != 0;
  }
  out[n] = 0;
  return n > 0;
}

static int Find(const char* name)
{
  int low = 0, high = (int)count - 1;
  while (low <= high)
  {
    const int middle = (low + high) / 2, d = Compare(name, names + entries[middle].name);
    if (d == 0)
      return middle;
    if (d < 0)
      high = middle - 1;
    else
      low = middle + 1;
  }
  return -1;
}

/* Is the first folder of it ours? Then what is not in the index does not exist, and the card is not asked. */
static int Ours(const char* clean)
{
  char top[64];
  const size_t n = strcspn(clean, "/");
  if (n == 0 || n >= sizeof(top) || !clean[n])
    return 0;
  memcpy(top, clean, n);
  top[n] = 0;
  return Find(top) >= 0;
}

static void Stat(const Entry* e, SceIoStat* s)
{
  memset(s, 0, sizeof(*s));
  const int folder = e->size == FOLDER;
  s->st_mode = folder ? SCE_S_IFDIR | 0555 : SCE_S_IFREG | 0444;
  s->st_attr = folder ? SCE_SO_IFDIR | SCE_SO_IROTH | SCE_SO_IXOTH : SCE_SO_IFREG | SCE_SO_IROTH;
  s->st_size = folder ? 0 : e->size;
  s->st_ctime = s->st_atime = s->st_mtime = date;
}

static SceUID Take(int entry)
{
  for (int i = 0; i < OPEN_FILES; i++)
  {
    int none = 0;
    if (__atomic_compare_exchange_n(&open_files[i].used, &none, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
    {
      open_files[i].entry = entry;
      open_files[i].next = entry + 1;
      open_files[i].at = 0;
      return VITA_PACK_FD | i;
    }
  }
  vita_bootlog("files of the app: too many open");
  return TOO_MANY;
}

static int Slot(SceUID fd)
{
  const unsigned i = fd & 0xFFFFFF;
  return i < OPEN_FILES && open_files[i].used ? (int)i : -1;
}

/* Not in Load(): that can be before main(), when there is no log yet. */
void vita_pack_log(void)
{
  Load();
  if (state == 2)
    vita_bootlog("files of the app: %u in one", (unsigned)count);
  else
    vita_bootlog("files of the app: one by one (0x%08X)", (unsigned)pack);
}

int vita_pack_open(const char* path, int flags, SceUID* result)
{
  char clean[512];
  if (!Clean(path, clean, sizeof(clean)))
    return 0;
  const int e = Find(clean);
  if (e < 0 && !Ours(clean))
    return 0;
  if (flags & (SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC | SCE_O_APPEND))
    *result = READ_ONLY;
  else
    *result = e < 0 || entries[e].size == FOLDER ? NOT_FOUND : Take(e);
  return 1;
}

int vita_pack_folder(const char* path, SceUID* result)
{
  char clean[512];
  if (!Clean(path, clean, sizeof(clean)))
    return 0;
  const int e = Find(clean);
  if (e < 0 && !Ours(clean))
    return 0;
  *result = e < 0 || entries[e].size != FOLDER ? NOT_FOUND : Take(e);
  return 1;
}

int vita_pack_stat(const char* path, SceIoStat* stat, int* result)
{
  char clean[512];
  if (!Clean(path, clean, sizeof(clean)))
    return 0;
  const int e = Find(clean);
  if (e < 0 && !Ours(clean))
    return 0;
  *result = e < 0 ? NOT_FOUND : 0;
  if (e >= 0)
    Stat(&entries[e], stat);
  return 1;
}

static SceSSize ReadAt(int i, void* data, SceSize size, int64_t at)
{
  const Entry* e = &entries[open_files[i].entry];
  if (e->size == FOLDER || at < 0)
    return BAD_FILE;
  if (at >= e->size)
    return 0;
  if (size > e->size - at)
    size = e->size - at;
  return size ? __real_sceIoPread(pack, data, size, (SceOff)e->at + at) : 0;
}

SceSSize vita_pack_read(SceUID fd, void* data, SceSize size)
{
  const int i = Slot(fd);
  if (i < 0)
    return BAD_FILE;
  const SceSSize n = ReadAt(i, data, size, open_files[i].at);
  if (n > 0)
    open_files[i].at += n;
  return n;
}

SceSSize __wrap_sceIoPread(SceUID fd, void* data, SceSize size, SceOff at)
{
  if (!VITA_IN_PACK(fd))
    return __real_sceIoPread(fd, data, size, at);
  const int i = Slot(fd);
  return i < 0 ? BAD_FILE : ReadAt(i, data, size, at);
}

SceOff __wrap_sceIoLseek(SceUID fd, SceOff offset, int whence)
{
  if (!VITA_IN_PACK(fd))
    return __real_sceIoLseek(fd, offset, whence);
  const int i = Slot(fd);
  if (i < 0)
    return BAD_FILE;
  const int64_t to = offset + (whence == SCE_SEEK_CUR   ? open_files[i].at
                               : whence == SCE_SEEK_END ? (int64_t)entries[open_files[i].entry].size
                                                        : 0);
  if (to < 0)
    return (int)0x80010016;
  return open_files[i].at = to;
}

long __wrap_sceIoLseek32(SceUID fd, long offset, int whence)
{
  return VITA_IN_PACK(fd) ? (long)__wrap_sceIoLseek(fd, offset, whence) : __real_sceIoLseek32(fd, offset, whence);
}

int __wrap_sceIoGetstatByFd(SceUID fd, SceIoStat* stat)
{
  if (!VITA_IN_PACK(fd))
    return __real_sceIoGetstatByFd(fd, stat);
  const int i = Slot(fd);
  if (i < 0)
    return BAD_FILE;
  Stat(&entries[open_files[i].entry], stat);
  return 0;
}

int __wrap_sceIoClose(SceUID fd)
{
  if (!VITA_IN_PACK(fd))
    return __real_sceIoClose(fd);
  const int i = Slot(fd);
  if (i < 0)
    return BAD_FILE;
  __atomic_store_n(&open_files[i].used, 0, __ATOMIC_RELEASE);
  return 0;
}

int __wrap_sceIoDclose(SceUID fd)
{
  return VITA_IN_PACK(fd) ? __wrap_sceIoClose(fd) : __real_sceIoDclose(fd);
}

int __wrap_sceIoDread(SceUID fd, SceIoDirent* out)
{
  if (!VITA_IN_PACK(fd))
    return __real_sceIoDread(fd, out);
  const int i = Slot(fd);
  if (i < 0)
    return BAD_FILE;
  const char* top = names + entries[open_files[i].entry].name;
  const size_t n = strlen(top);
  for (uint32_t e = open_files[i].next; e < count; e++)
  {
    const char* name = names + entries[e].name;
    if (strncasecmp(name, top, n) != 0 || name[n] != '/')
      break;
    if (strchr(name + n + 1, '/'))
      continue; /* deeper */
    open_files[i].next = e + 1;
    memset(out, 0, sizeof(*out));
    Stat(&entries[e], &out->d_stat);
    strncpy(out->d_name, name + n + 1, sizeof(out->d_name) - 1);
    return 1;
  }
  open_files[i].next = count;
  return 0;
}
