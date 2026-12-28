/*
 *  Copyright (C) 2026 SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <psp2/kernel/threadmgr.h>

#ifdef __cplusplus
extern "C" {
#endif
extern void* vita_main_tls;
extern void* volatile vita_main_sp;
extern const char* volatile vita_main_does;
void vita_watch_interface(void);
void vita_frame_drawn(void);
int vita_wait_begins(void* sp);
void vita_wait_ends(int place);
void vita_closing(void);
#ifdef __cplusplus
}
#endif

// around what may take long: only the interface's thread leaves a note
#define VITA_NOTE(what) \
  const int noted_ = sceKernelGetTLSAddr(0x89) == vita_main_tls && !vita_main_does; \
  if (noted_) \
  { \
    vita_main_sp = __builtin_frame_address(0); \
    vita_main_does = (what); \
  }
#define VITA_NOTE_END \
  if (noted_) \
    vita_main_does = NULL;
