/* Incluso per primo in ogni file (-include): colma le differenze tra VitaSDK (GCC 15) e Linux. */
#pragma once
#include <sys/types.h>
#undef quad /* newlib lo definisce come macro e rompe i nomi in Kodi */
#include <limits.h>
#include <stdio.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef PATH_MAX
#define PATH_MAX 1024
#endif
/* off_t has 32 bits here, and the SDK's lseek() and stat() with it. These have 64, for files over 2 GB: LargeFiles.c */
#ifdef __cplusplus
extern "C" {
#endif
struct stat64
{
  dev_t st_dev;
  ino_t st_ino;
  mode_t st_mode;
  nlink_t st_nlink;
  uid_t st_uid;
  gid_t st_gid;
  dev_t st_rdev;
  long long st_size;
  time_t st_atime, st_mtime, st_ctime;
  blksize_t st_blksize;
  long long st_blocks;
};
int stat64(const char* path, struct stat64* out);
int fstat64(int fd, struct stat64* out);
long long lseek64(int fd, long long offset, int whence);
#ifdef __cplusplus
}
#endif
#define __stat64 stat64
#define fseeko64 fseeko
#define ftello64 ftello
#define fopen64 fopen
#define off64_t long long
#ifndef FIONBIO
#define FIONBIO 0x5421
#endif
#ifndef IPPROTO_IPV6
#define IPPROTO_IPV6 41
#endif
#ifndef IPV6_V6ONLY
#define IPV6_V6ONLY 26
#endif
#ifndef FIONREAD
#define FIONREAD 0x541B
#endif
#define __off64_t long long
#define fpos64_t fpos_t
#define fgetpos64 fgetpos
#define fsetpos64 fsetpos
#include <time.h>
#undef CLOCK_MONOTONIC_RAW /* dichiarato ma non supportato: lascerebbe valori a caso */
#include <sys/statfs.h>
#define getdelim __getdelim
#include <pthread.h>
#ifndef PTHREAD_PRIO_INHERIT
#define PTHREAD_PRIO_INHERIT 1
#endif
#define pthread_mutexattr_setprotocol(attr, protocol) (0)
#define INSTALL_PATH "app0:/"
#define BIN_INSTALL_PATH "app0:/"
#ifdef __cplusplus
#include <cmath>
#include <cstdint>
#include <math.h>
#endif
