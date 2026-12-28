/*
 *  Copyright (C) 2026 SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The SDK's localtime_r() fails where the local time is before 1970: west of Greenwich that is every
// time near 0, and Python's datetime.fromtimestamp(0) (YouTube) with it. This one takes its place.

// Contributed by Breezyslasher (pull request 1).

#include <errno.h>
#include <time.h>

#include <psp2/rtc.h>

#define TICKS_1970 62135596800000000ULL // microseconds from year 1 to 1970

struct tm* localtime_r(const time_t* restrict t, struct tm* restrict out)
{
  SceRtcTick utc, local;
  utc.tick = TICKS_1970 + (long long)*t * 1000000;
  long long seconds = *t;
  if (sceRtcConvertUtcToLocalTime(&utc, &local) >= 0)
    seconds += ((long long)local.tick - (long long)utc.tick) / 1000000;
  const time_t shifted = (time_t)seconds;
  if (shifted != seconds)
  {
    errno = EOVERFLOW;
    return NULL;
  }
  return gmtime_r(&shifted, out);
}
