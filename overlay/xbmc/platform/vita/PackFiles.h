/*
 *  Codi on Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <psp2/io/dirent.h>
#include <psp2/io/stat.h>
#include <psp2/types.h>

/* The files of the app are in one, app0:data.pak (spdw/pak.py): faster to install, and to open. PackFiles.c answers
 * the calls for them, and lets all others through. These return 1 if the path is one of its own. */
int vita_pack_open(const char* path, int flags, SceUID* result);
int vita_pack_folder(const char* path, SceUID* result);
int vita_pack_stat(const char* path, SceIoStat* stat, int* result);
/* files and folders opened by the above */
#define VITA_PACK_FD 0x5A000000
#define VITA_IN_PACK(fd) (((unsigned)(fd) & 0xFF000000u) == VITA_PACK_FD)
#ifdef __cplusplus
extern "C"
#endif
void vita_pack_log(void);
SceSSize vita_pack_read(SceUID fd, void* data, SceSize size);
