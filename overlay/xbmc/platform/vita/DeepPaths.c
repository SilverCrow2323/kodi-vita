/*
 *  Copyright (C) 2026 SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The Vita refuses an app any path with more than 10 names. What is deeper than that is kept in ux0:data/kodi-deep:
// a folder with 10 names or more has one of its own there, named by a hash of its path, for all that is in it.
//
//   ux0:data/kodi-spdw/addons/x/1/2/3/4/5/6/7/file      asked for, 12 names
//   ux0:data/kodi-deep/<hash of .../5/6/7>/file         where it is
//
// All that opens files here ends in the calls below, Python and FFmpeg too, and the linker sends them here
// (--wrap in link.sh). Paths with up to 10 names go on as they are. The index says which folders have one: to list
// them, to rename what is above them, and to clean up after a folder that another program deleted.

#include "BootLog.h"
#include "PackFiles.h"
#include "Standstill.h"

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#define STORE "ux0:data/kodi-deep"
#define INDEX STORE "/index.txt"
#define LIMIT 10
#define LONGEST 1024
#define ERROR_NOENT ((int)0x80010002)
#define ERROR_XDEV ((int)0x80010012)

SceUID __real_sceIoOpen(const char* path, int flags, SceMode mode);
SceUID __real_sceIoDopen(const char* path);
int __real_sceIoGetstat(const char* path, SceIoStat* stat);
int __real_sceIoChstat(const char* path, const SceIoStat* stat, unsigned int bits);
int __real_sceIoMkdir(const char* path, SceMode mode);
int __real_sceIoRmdir(const char* path);
int __real_sceIoRemove(const char* path);
int __real_sceIoRename(const char* from, const char* to);

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static char** folders; // the deep ones, as Clean() writes them
static int count, room, loaded;

// ---- paths

// "a/b/c" of "ux0:/a//b/./c/": the number of names, or 0 if it is not for us
static int Clean(const char* path, char* out)
{
  if (!path || strncmp(path, "ux0:", 4) != 0)
    return 0;
  int slashes = 0;
  for (const char* p = path + 4; *p; p++)
    slashes += *p == '/' || *p == '\\';
  if (slashes < LIMIT - 1)
    return 0;
  int names = 0;
  size_t n = 0;
  for (const char* p = path + 4; *p;)
  {
    const size_t length = strcspn(p, "/\\");
    if (length == 2 && p[0] == '.' && p[1] == '.')
    {
      while (n > 0 && out[--n] != '/')
        ;
      names -= names > 0;
    }
    else if (length > 0 && !(length == 1 && p[0] == '.'))
    {
      if (n + length + 2 > LONGEST)
        return 0;
      if (n)
        out[n++] = '/';
      memcpy(out + n, p, length);
      n += length;
      names++;
    }
    p += length;
    p += *p != 0;
  }
  out[n] = 0;
  return names;
}

static int Names(const char* clean)
{
  int n = *clean != 0;
  for (; *clean; clean++)
    n += *clean == '/';
  return n;
}

static void Folder(const char* clean, size_t length, char* out)
{
  uint64_t h = 14695981039346656037ull;
  for (size_t i = 0; i < length; i++) // the file system does not tell upper from lower case
  {
    const unsigned char c = clean[i];
    h = (h ^ (c >= 'A' && c <= 'Z' ? c + 32 : c)) * 1099511628211ull;
  }
  snprintf(out, 64, STORE "/%08x%08x", (unsigned)(h >> 32), (unsigned)h);
}

// where something with more than LIMIT names is
static void Place(const char* clean, char* out)
{
  const char* name = strrchr(clean, '/');
  char folder[64];
  Folder(clean, name - clean, folder);
  snprintf(out, LONGEST, "%s%s", folder, name);
}

// ---- the index. The mutex is held

static int Under(const char* folder, const char* top)
{
  const size_t n = strlen(top);
  return strncasecmp(folder, top, n) == 0 && (folder[n] == 0 || folder[n] == '/');
}

static int Find(const char* clean)
{
  for (int i = 0; i < count; i++)
    if (strcasecmp(folders[i], clean) == 0)
      return i;
  return -1;
}

static int Keep(const char* clean)
{
  if (count == room)
  {
    char** more = realloc(folders, (room + 64) * sizeof(char*));
    if (!more)
      return 0;
    folders = more;
    room += 64;
  }
  if (!(folders[count] = strdup(clean)))
    return 0;
  count++;
  return 1;
}

static void Load(void)
{
  if (loaded)
    return;
  loaded = 1;
  const SceUID f = __real_sceIoOpen(INDEX, SCE_O_RDONLY, 0);
  if (f < 0)
    return;
  const int size = (int)sceIoLseek(f, 0, SCE_SEEK_END);
  sceIoLseek(f, 0, SCE_SEEK_SET);
  char* text = size > 0 ? malloc(size + 1) : NULL;
  if (text && sceIoRead(f, text, size) == size)
  {
    text[size] = 0;
    char* rest;
    for (char* line = strtok_r(text, "\n", &rest); line; line = strtok_r(NULL, "\n", &rest))
      if (Names(line) >= LIMIT && Find(line) < 0)
        Keep(line);
  }
  free(text);
  sceIoClose(f);
}

static void Save(void)
{
  // a new file first: with the index gone, what is deep would be lost
  const SceUID f = __real_sceIoOpen(INDEX ".new", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
  if (f < 0)
    return;
  int good = 1;
  for (int i = 0; i < count && good; i++)
    good = sceIoWrite(f, folders[i], strlen(folders[i])) > 0 && sceIoWrite(f, "\n", 1) == 1;
  sceIoClose(f);
  if (good)
  {
    __real_sceIoRemove(INDEX);
    __real_sceIoRename(INDEX ".new", INDEX);
  }
}

static void Forget(int i)
{
  free(folders[i]);
  folders[i] = folders[--count];
}

static int Exists(const char* clean, int names)
{
  char path[LONGEST];
  if (names > LIMIT)
    Place(clean, path);
  else
    snprintf(path, sizeof(path), "ux0:%s", clean);
  SceIoStat s;
  return __real_sceIoGetstat(path, &s) >= 0 && SCE_S_ISDIR(s.st_mode);
}

// a place for something new in the folder of clean: 0, or an error
static int MakeRoom(const char* clean, int names)
{
  char parent[LONGEST], folder[64];
  const size_t length = strrchr(clean, '/') - clean;
  memcpy(parent, clean, length);
  parent[length] = 0;
  Load();
  if (Find(parent) >= 0)
    return 0;
  if (!Exists(parent, names - 1))
    return ERROR_NOENT;
  Folder(parent, length, folder);
  __real_sceIoMkdir("ux0:data", 0777);
  __real_sceIoMkdir(STORE, 0777);
  __real_sceIoMkdir(folder, 0777);
  if (!Keep(parent))
    return ERROR_NOENT;
  const SceUID f = __real_sceIoOpen(INDEX, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
  if (f < 0)
  {
    Forget(count - 1);
    return f;
  }
  sceIoWrite(f, parent, length);
  sceIoWrite(f, "\n", 1);
  sceIoClose(f);
  return 0;
}

// ---- the calls

static SceUID DeepOpen(const char* path, int flags, SceMode mode)
{
  char clean[LONGEST], place[LONGEST];
  const int names = Clean(path, clean);
  if (names <= LIMIT)
  {
    VITA_NOTE("it opens a file")
    const SceUID file = __real_sceIoOpen(path, flags, mode);
    VITA_NOTE_END
    return file;
  }
  Place(clean, place);
  if (flags & SCE_O_CREAT)
  {
    pthread_mutex_lock(&mutex);
    const int error = MakeRoom(clean, names);
    pthread_mutex_unlock(&mutex);
    if (error < 0)
      return error;
  }
  return __real_sceIoOpen(place, flags, mode);
}

SceUID __wrap_sceIoDopen(const char* path)
{
  SceUID packed;
  if (vita_pack_folder(path, &packed))
    return packed;
  char clean[LONGEST], place[LONGEST];
  const int names = Clean(path, clean);
  if (names < LIMIT)
    return __real_sceIoDopen(path);
  pthread_mutex_lock(&mutex);
  Load();
  const int deep = Find(clean) >= 0;
  pthread_mutex_unlock(&mutex);
  if (deep)
    Folder(clean, strlen(clean), place);
  else if (names == LIMIT)
    return __real_sceIoDopen(path);
  else
    Place(clean, place); // nothing in it yet
  return __real_sceIoDopen(place);
}

int __wrap_sceIoGetstat(const char* path, SceIoStat* stat)
{
  int packed;
  if (vita_pack_stat(path, stat, &packed))
    return packed;
  char clean[LONGEST], place[LONGEST];
  if (Clean(path, clean) <= LIMIT)
    return __real_sceIoGetstat(path, stat);
  Place(clean, place);
  return __real_sceIoGetstat(place, stat);
}

// The Vita refuses the permissions of others: chmod() always failed, and what copies a folder with
// shutil.copytree() after it (PlexKodiConnect's service). There is nothing to keep here
static int Lenient(int result)
{
  return result == (int)0x80010016 ? 0 : result;
}

int __wrap_sceIoChstat(const char* path, const SceIoStat* stat, unsigned int bits)
{
  char clean[LONGEST], place[LONGEST];
  if (Clean(path, clean) <= LIMIT)
    return Lenient(__real_sceIoChstat(path, stat, bits));
  Place(clean, place);
  return Lenient(__real_sceIoChstat(place, stat, bits));
}

static int DeepRemove(const char* path)
{
  char clean[LONGEST], place[LONGEST];
  if (Clean(path, clean) <= LIMIT)
    return __real_sceIoRemove(path);
  Place(clean, place);
  return __real_sceIoRemove(place);
}

static int DeepMkdir(const char* path, SceMode mode)
{
  char clean[LONGEST], place[LONGEST];
  const int names = Clean(path, clean);
  if (names <= LIMIT)
    return __real_sceIoMkdir(path, mode);
  pthread_mutex_lock(&mutex);
  const int error = MakeRoom(clean, names);
  pthread_mutex_unlock(&mutex);
  if (error < 0)
    return error;
  Place(clean, place);
  return __real_sceIoMkdir(place, mode);
}

static int DeepRmdir(const char* path)
{
  char clean[LONGEST], place[LONGEST];
  const int names = Clean(path, clean);
  if (names < LIMIT)
    return __real_sceIoRmdir(path);
  pthread_mutex_lock(&mutex);
  Load();
  const int i = Find(clean);
  if (i >= 0)
  {
    Folder(clean, strlen(clean), place);
    const int error = __real_sceIoRmdir(place); // not empty, for one
    if (error < 0 && error != ERROR_NOENT)
    {
      pthread_mutex_unlock(&mutex);
      return error;
    }
    Forget(i);
    Save();
  }
  pthread_mutex_unlock(&mutex);
  if (names == LIMIT)
    return __real_sceIoRmdir(path);
  Place(clean, place);
  return __real_sceIoRmdir(place);
}

static int DeepRename(const char* from, const char* to)
{
  // unlike the others, this one matters for short paths too: there may be deep ones below
  char a[LONGEST], b[LONGEST], placeA[LONGEST], placeB[LONGEST], old[64], new[64];
  pthread_mutex_lock(&mutex);
  Load();
  const int deepA = Clean(from, a), deepB = Clean(to, b);
  if (count == 0 && deepA <= LIMIT && deepB <= LIMIT)
  {
    pthread_mutex_unlock(&mutex);
    return __real_sceIoRename(from, to);
  }
  int result = 0;
  if (deepA > LIMIT)
    Place(a, placeA);
  if (deepB > LIMIT)
  {
    Place(b, placeB);
    result = MakeRoom(b, deepB);
  }

  // the clean form of a short path, which Clean() leaves out to be quick
  char longA[LONGEST + 32], longB[LONGEST + 32];
  int moved = 0;
  if (result >= 0 && !strncmp(from, "ux0:", 4) && !strncmp(to, "ux0:", 4) && strlen(from) < LONGEST - 32 &&
      strlen(to) < LONGEST - 32)
  {
    snprintf(longA, sizeof(longA), "ux0:%s////////////", from + 4);
    snprintf(longB, sizeof(longB), "ux0:%s////////////", to + 4);
    const int namesA = Clean(longA, a), namesB = Clean(longB, b);
    for (int i = 0; i < count; i++)
      moved += Under(folders[i], a);
    if (moved && namesA != namesB) // what is deep would not be at the new place, or the other way round
      result = ERROR_XDEV;
  }
  if (result >= 0)
    result = __real_sceIoRename(deepA > LIMIT ? placeA : from, deepB > LIMIT ? placeB : to);
  if (result >= 0 && moved)
  {
    for (int i = 0; i < count; i++)
    {
      if (!Under(folders[i], a))
        continue;
      char path[LONGEST * 2];
      snprintf(path, sizeof(path), "%s%s", b, folders[i] + strlen(a));
      Folder(folders[i], strlen(folders[i]), old);
      Folder(path, strlen(path), new);
      if (strcmp(old, new) != 0)
        __real_sceIoRename(old, new);
      char* copy = strdup(path);
      if (copy)
      {
        free(folders[i]);
        folders[i] = copy;
      }
    }
    Save();
  }
  pthread_mutex_unlock(&mutex);
  return result;
}

// at start-up: what belongs to a folder that is gone, as another program deleted it
void vita_deep_paths_clean(void)
{
  pthread_mutex_lock(&mutex);
  Load();
  int gone = 0;
  for (int i = count - 1; i >= 0; i--)
  {
    char top[LONGEST + 8], folder[64];
    snprintf(top, sizeof(top), "ux0:%s", folders[i]);
    char* end = top;
    for (int n = 0; n < LIMIT && end; n++)
      end = strchr(end + 1, '/');
    if (end)
      *end = 0;
    SceIoStat s;
    if (__real_sceIoGetstat(top, &s) != ERROR_NOENT)
      continue;
    Folder(folders[i], strlen(folders[i]), folder);
    const SceUID d = __real_sceIoDopen(folder);
    if (d >= 0)
    {
      SceIoDirent e;
      memset(&e, 0, sizeof(e));
      while (sceIoDread(d, &e) > 0)
      {
        char path[LONGEST];
        snprintf(path, sizeof(path), "%s/%s", folder, e.d_name);
        if (SCE_S_ISDIR(e.d_stat.st_mode))
          __real_sceIoRmdir(path);
        else
          __real_sceIoRemove(path);
      }
      sceIoDclose(d);
      __real_sceIoRmdir(folder);
    }
    Forget(i);
    gone++;
  }
  if (gone)
    Save();
  if (count || gone)
    vita_bootlog("deep folders: %d, %d left over and removed", count, gone);
  pthread_mutex_unlock(&mutex);
}

// ---- those that change something: what Python shares of it is no longer good (SharedFiles.c)

void vita_shared_changed(const char* path);

SceUID __wrap_sceIoOpen(const char* path, int flags, SceMode mode)
{
  SceUID packed;
  if (vita_pack_open(path, flags, &packed))
    return packed;
  const SceUID file = DeepOpen(path, flags, mode);
  if (flags & (SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC))
    vita_shared_changed(path);
  return file;
}

int __wrap_sceIoRemove(const char* path)
{
  const int result = DeepRemove(path);
  vita_shared_changed(path);
  return result;
}

int __wrap_sceIoMkdir(const char* path, SceMode mode)
{
  const int result = DeepMkdir(path, mode);
  vita_shared_changed(path);
  return result;
}

int __wrap_sceIoRmdir(const char* path)
{
  const int result = DeepRmdir(path);
  vita_shared_changed(path);
  return result;
}

int __wrap_sceIoRename(const char* from, const char* to)
{
  const int result = DeepRename(from, to);
  vita_shared_changed(from);
  vita_shared_changed(to);
  return result;
}
