/* SPDW kodi-vita: compatibilita' POSIX per PS Vita */
#pragma once
#include <sys/types.h>
#ifdef __cplusplus
extern "C" {
#endif
struct statfs { long f_type; unsigned long f_bsize; unsigned long long f_blocks, f_bfree, f_bavail; };
int statfs(const char*, struct statfs*);
#define statfs64 statfs
#ifdef __cplusplus
}
#endif
