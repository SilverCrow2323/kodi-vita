/* SPDW kodi-vita: usa VitaIconv.c, la iconv della libc VitaSDK e' priva di codifiche */
#pragma once
#include <stddef.h>
typedef void* iconv_t;
#ifdef __cplusplus
extern "C" {
#endif
void* vita_iconv_open(const char* to, const char* from);
int vita_iconv_close(void* cd);
size_t vita_iconv(void* cd, char** in, size_t* inLeft, char** out, size_t* outLeft);
#ifdef __cplusplus
}
#endif
#define iconv_open vita_iconv_open
#define iconv_close vita_iconv_close
#define iconv vita_iconv
