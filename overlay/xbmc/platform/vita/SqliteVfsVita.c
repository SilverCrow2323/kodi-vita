/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

/* VFS SQLite per PS Vita. Kodi apre piu' connessioni allo stesso file nello stesso processo:
   i lock sono quindi tenuti in una tabella interna, con le regole standard di SQLite. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sqlite3.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <psp2/kernel/rng.h>

typedef struct Shared
{
  struct Shared* next;
  char* path;
  int refs;
  int readers; /* connessioni con almeno SHARED */
  int level;   /* livello massimo oltre SHARED: 0, RESERVED, PENDING, EXCLUSIVE */
} Shared;

typedef struct VitaFile
{
  sqlite3_file base;
  int fd;
  int lock;
  int deleteOnClose;
  char* path;
  Shared* shared;
} VitaFile;

static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static Shared* g_files;

static int full(int fd, char* p, int n, sqlite3_int64 o, int writing)
{
  if (lseek(fd, (off_t)o, SEEK_SET) != (off_t)o)
    return -1;
  int t = 0;
  while (t < n)
  {
    int r = writing ? write(fd, p + t, n - t) : read(fd, p + t, n - t);
    if (r < 0)
      return -1;
    if (r == 0)
      break;
    t += r;
  }
  return t;
}

static int vUnlock(sqlite3_file* f, int to);

static int vClose(sqlite3_file* f)
{
  VitaFile* v = (VitaFile*)f;
  vUnlock(f, SQLITE_LOCK_NONE);
  if (v->fd >= 0)
    close(v->fd);
  if (v->deleteOnClose && v->path)
    unlink(v->path);
  if (v->shared)
  {
    pthread_mutex_lock(&g_mutex);
    if (--v->shared->refs == 0)
    {
      Shared** p = &g_files;
      while (*p != v->shared)
        p = &(*p)->next;
      *p = v->shared->next;
      free(v->shared->path);
      free(v->shared);
    }
    pthread_mutex_unlock(&g_mutex);
  }
  free(v->path);
  memset(v, 0, sizeof(*v));
  v->fd = -1;
  return SQLITE_OK;
}

static int vRead(sqlite3_file* f, void* b, int n, sqlite3_int64 o)
{
  int r = full(((VitaFile*)f)->fd, b, n, o, 0);
  if (r < 0)
    return SQLITE_IOERR_READ;
  if (r < n)
  {
    memset((char*)b + r, 0, n - r);
    return SQLITE_IOERR_SHORT_READ;
  }
  return SQLITE_OK;
}

static int vSize(sqlite3_file* f, sqlite3_int64* s)
{
  off_t e = lseek(((VitaFile*)f)->fd, 0, SEEK_END);
  if (e < 0)
    return SQLITE_IOERR_FSTAT;
  *s = e;
  return SQLITE_OK;
}

static int vWrite(sqlite3_file* f, const void* b, int n, sqlite3_int64 o)
{
  /* exFAT/FAT non hanno buchi: se si scrive oltre la fine, riempi di zeri */
  sqlite3_int64 end;
  if (vSize(f, &end) != SQLITE_OK)
    return SQLITE_IOERR_WRITE;
  static const char zero[512];
  while (end < o)
  {
    int c = o - end > (int)sizeof(zero) ? (int)sizeof(zero) : (int)(o - end);
    if (full(((VitaFile*)f)->fd, (char*)zero, c, end, 1) != c)
      return SQLITE_FULL;
    end += c;
  }
  int r = full(((VitaFile*)f)->fd, (char*)b, n, o, 1);
  return r == n ? SQLITE_OK : r < 0 ? SQLITE_IOERR_WRITE : SQLITE_FULL;
}

static int vTruncate(sqlite3_file* f, sqlite3_int64 s)
{
  return ftruncate(((VitaFile*)f)->fd, (off_t)s) == 0 ? SQLITE_OK : SQLITE_IOERR_TRUNCATE;
}

static int vSync(sqlite3_file* f, int flags)
{
  (void)flags;
  return fsync(((VitaFile*)f)->fd) == 0 ? SQLITE_OK : SQLITE_IOERR_FSYNC;
}

static int vLock(sqlite3_file* f, int want)
{
  VitaFile* v = (VitaFile*)f;
  Shared* s = v->shared;
  int rc = SQLITE_OK;
  if (!s || v->lock >= want)
    return SQLITE_OK;
  pthread_mutex_lock(&g_mutex);
  if (want == SQLITE_LOCK_SHARED)
  {
    if (s->level >= SQLITE_LOCK_PENDING)
      rc = SQLITE_BUSY;
    else
    {
      s->readers++;
      v->lock = SQLITE_LOCK_SHARED;
    }
  }
  else if (v->lock < SQLITE_LOCK_RESERVED && s->level)
    rc = SQLITE_BUSY; /* un'altra connessione sta scrivendo */
  else if (want == SQLITE_LOCK_RESERVED)
    s->level = v->lock = SQLITE_LOCK_RESERVED;
  else if (s->readers > 1)
  {
    s->level = v->lock = SQLITE_LOCK_PENDING; /* blocca i nuovi lettori e attende gli altri */
    rc = SQLITE_BUSY;
  }
  else
    s->level = v->lock = SQLITE_LOCK_EXCLUSIVE;
  pthread_mutex_unlock(&g_mutex);
  return rc;
}

static int vUnlock(sqlite3_file* f, int to)
{
  VitaFile* v = (VitaFile*)f;
  Shared* s = v->shared;
  if (!s || v->lock <= to)
    return SQLITE_OK;
  pthread_mutex_lock(&g_mutex);
  if (v->lock > SQLITE_LOCK_SHARED)
    s->level = 0;
  if (to == SQLITE_LOCK_NONE)
    s->readers--;
  v->lock = to;
  pthread_mutex_unlock(&g_mutex);
  return SQLITE_OK;
}

static int vCheckReserved(sqlite3_file* f, int* out)
{
  VitaFile* v = (VitaFile*)f;
  pthread_mutex_lock(&g_mutex);
  *out = v->shared && v->shared->level >= SQLITE_LOCK_RESERVED;
  pthread_mutex_unlock(&g_mutex);
  return SQLITE_OK;
}

static int vControl(sqlite3_file* f, int op, void* a) { (void)f; (void)op; (void)a; return SQLITE_NOTFOUND; }
static int vSector(sqlite3_file* f) { (void)f; return 4096; }
static int vTraits(sqlite3_file* f) { (void)f; return 0; }

static const sqlite3_io_methods g_io = {
    .iVersion = 1,
    .xClose = vClose,
    .xRead = vRead,
    .xWrite = vWrite,
    .xTruncate = vTruncate,
    .xSync = vSync,
    .xFileSize = vSize,
    .xLock = vLock,
    .xUnlock = vUnlock,
    .xCheckReservedLock = vCheckReserved,
    .xFileControl = vControl,
    .xSectorSize = vSector,
    .xDeviceCharacteristics = vTraits,
};

static int vOpen(sqlite3_vfs* vfs, const char* name, sqlite3_file* f, int flags, int* out)
{
  (void)vfs;
  VitaFile* v = (VitaFile*)f;
  memset(v, 0, sizeof(*v));
  v->fd = -1;
  if (!name)
    return SQLITE_CANTOPEN; /* i temporanei stanno in RAM (SQLITE_TEMP_STORE=3) */
  int o = flags & SQLITE_OPEN_READWRITE ? O_RDWR : O_RDONLY;
  if (flags & SQLITE_OPEN_CREATE)
    o |= O_CREAT;
  if (flags & SQLITE_OPEN_EXCLUSIVE)
    o |= O_EXCL;
  v->fd = open(name, o, 0777);
  if (v->fd < 0)
    return SQLITE_CANTOPEN;
  v->path = strdup(name);
  v->deleteOnClose = !!(flags & SQLITE_OPEN_DELETEONCLOSE);
  if (!v->path)
    goto nomem;
  if (flags & SQLITE_OPEN_MAIN_DB)
  {
    pthread_mutex_lock(&g_mutex);
    Shared* s = g_files;
    while (s && strcmp(s->path, name))
      s = s->next;
    if (!s && (s = calloc(1, sizeof(*s))))
    {
      if ((s->path = strdup(name)))
      {
        s->next = g_files;
        g_files = s;
      }
      else
      {
        free(s);
        s = NULL;
      }
    }
    if (s)
      s->refs++;
    v->shared = s;
    pthread_mutex_unlock(&g_mutex);
    if (!s)
      goto nomem;
  }
  if (out)
    *out = flags;
  v->base.pMethods = &g_io;
  return SQLITE_OK;
nomem:
  close(v->fd);
  free(v->path);
  v->path = NULL;
  v->fd = -1;
  return SQLITE_NOMEM;
}

static int vDelete(sqlite3_vfs* vfs, const char* name, int sync)
{
  (void)vfs;
  (void)sync;
  if (unlink(name) == 0)
    return SQLITE_OK;
  struct stat st;
  return stat(name, &st) < 0 ? SQLITE_IOERR_DELETE_NOENT : SQLITE_IOERR_DELETE;
}

static int vAccess(sqlite3_vfs* vfs, const char* name, int flags, int* out)
{
  (void)vfs;
  struct stat st;
  *out = stat(name, &st) == 0 && (flags != SQLITE_ACCESS_EXISTS || st.st_size > 0);
  return SQLITE_OK;
}

static int vFull(sqlite3_vfs* vfs, const char* name, int n, char* out)
{
  (void)vfs;
  sqlite3_snprintf(n, out, "%s", name);
  return (int)strlen(name) < n ? SQLITE_OK : SQLITE_CANTOPEN;
}

static int vRandom(sqlite3_vfs* vfs, int n, char* b)
{
  (void)vfs;
  for (int i = 0; i < n; i += 64)
    if (sceKernelGetRandomNumber(b + i, n - i > 64 ? 64 : n - i) < 0)
      return i;
  return n;
}

static int vSleep(sqlite3_vfs* vfs, int us) { (void)vfs; usleep(us); return us; }

static int vTime64(sqlite3_vfs* vfs, sqlite3_int64* t)
{
  (void)vfs;
  struct timeval v;
  gettimeofday(&v, NULL);
  *t = 210866760000000LL + (sqlite3_int64)v.tv_sec * 1000 + v.tv_usec / 1000;
  return SQLITE_OK;
}

static int vTime(sqlite3_vfs* vfs, double* t)
{
  sqlite3_int64 i;
  vTime64(vfs, &i);
  *t = i / 86400000.0;
  return SQLITE_OK;
}

static int vLastError(sqlite3_vfs* vfs, int n, char* b) { (void)vfs; (void)n; (void)b; return errno; }

static sqlite3_vfs g_vfs = {
    .iVersion = 2,
    .szOsFile = sizeof(VitaFile),
    .mxPathname = 1024,
    .zName = "vita",
    .xOpen = vOpen,
    .xDelete = vDelete,
    .xAccess = vAccess,
    .xFullPathname = vFull,
    .xRandomness = vRandom,
    .xSleep = vSleep,
    .xCurrentTime = vTime,
    .xGetLastError = vLastError,
    .xCurrentTimeInt64 = vTime64,
};

int sqlite3_os_init(void) { return sqlite3_vfs_register(&g_vfs, 1); }
int sqlite3_os_end(void) { return SQLITE_OK; }
