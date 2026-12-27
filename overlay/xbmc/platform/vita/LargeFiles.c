/*
 *  Copyright (C) 2026 SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The SDK's lseek(), stat() and fstat() keep sizes and positions in 32 bits: a file over 2 GB had a
// size below 0, and could not be read past 2 GB. The Vita's own calls have 64: see compat/vita_port.h

#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

typedef struct
{
  int id;
  unsigned char type; // 0 is a file
} Descriptor;

Descriptor* __vita_fd_grab(int fd);
void __vita_fd_drop(Descriptor* descriptor);
int __vita_sce_errno_to_errno(int code, int kind);

static void widen(const struct stat* in, struct stat64* out, long long size)
{
  memset(out, 0, sizeof(*out));
  out->st_dev = in->st_dev;
  out->st_ino = in->st_ino;
  out->st_mode = in->st_mode;
  out->st_nlink = in->st_nlink;
  out->st_uid = in->st_uid;
  out->st_gid = in->st_gid;
  out->st_rdev = in->st_rdev;
  out->st_atime = in->st_atime;
  out->st_mtime = in->st_mtime;
  out->st_ctime = in->st_ctime;
  out->st_blksize = in->st_blksize;
  out->st_size = size;
  out->st_blocks = (size + S_BLKSIZE - 1) / S_BLKSIZE;
}

int stat64(const char* path, struct stat64* out)
{
  struct stat s;
  if (stat(path, &s) != 0)
    return -1;
  SceIoStat own;
  widen(&s, out, S_ISREG(s.st_mode) && sceIoGetstat(path, &own) >= 0 ? own.st_size : s.st_size);
  return 0;
}

int fstat64(int fd, struct stat64* out)
{
  struct stat s;
  if (fstat(fd, &s) != 0)
    return -1;
  long long size = s.st_size;
  Descriptor* d = __vita_fd_grab(fd);
  if (d)
  {
    SceIoStat own;
    if (d->type == 0 && sceIoGetstatByFd(d->id, &own) >= 0)
      size = own.st_size;
    __vita_fd_drop(d);
  }
  widen(&s, out, size);
  return 0;
}

long long lseek64(int fd, long long offset, int whence)
{
  Descriptor* d = __vita_fd_grab(fd);
  if (!d)
  {
    errno = EBADF;
    return -1;
  }
  const int file = d->type == 0;
  const long long at = file ? sceIoLseek(d->id, offset, whence) : 0;
  __vita_fd_drop(d);
  if (!file)
    return lseek(fd, (off_t)offset, whence);
  if (at < 0)
  {
    errno = __vita_sce_errno_to_errno((int)at, 0);
    return -1;
  }
  return at;
}
