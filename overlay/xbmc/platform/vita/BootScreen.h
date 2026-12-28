/*
 *  Kodi on Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Boot animation and progress bars. They are drawn by a thread of their own, straight to the display, from the first
 * moment until the home screen: loading is not slowed down by it, and the picture does not stop while Kodi is busy. */
void vita_boot_start(void);
/* The next element begins. The overall bar goes up to "percent" while it loads. */
void vita_boot_step(int percent, const char* name);
/* How far the element is, 0 to 1 (below 0: not known), and what it is doing. */
void vita_boot_item(float fraction, const char* detail);
/* Shown on the right, such as "Circle: skip". */
void vita_boot_hint(const char* text);
void vita_boot_finish(void); /* waits for the bars to fill, then leaves the display to Kodi */
void vita_boot_stop(void);   /* at once: an error has to be shown */
int vita_boot_free(void);    /* when Kodi has drawn its own frames; 0: not yet, ask again */
#ifdef __cplusplus
}
#endif
