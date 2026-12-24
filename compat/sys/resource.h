/* VitaSDK dimentica extern "C" in questo header */
#pragma once
#include <sys/types.h>
#include <sys/time.h>
#ifdef __cplusplus
extern "C" {
#endif
#include_next <sys/resource.h>
#ifdef __cplusplus
}
#endif

/* la libc risponde sempre EINVAL: usiamo il tempo del processo */
#ifdef __cplusplus
extern "C"
#endif
int vita_getrusage(int who, struct rusage* usage);
#define getrusage vita_getrusage
