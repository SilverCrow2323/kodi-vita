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
/* Su questo target off_t e' a 32 bit: file oltre 2 GB da gestire con sceIo (vedi STATO.md). */
#define stat64 stat
#define __stat64 stat
#define fstat64 fstat
#define lseek64 lseek
#define fseeko64 fseeko
#define ftello64 ftello
#define fopen64 fopen
#define off64_t off_t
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
#define __off64_t off_t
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
