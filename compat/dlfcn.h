/* SPDW kodi-vita: compatibilita' POSIX per PS Vita */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#define RTLD_LAZY 1
#define RTLD_NOW 2
#define RTLD_GLOBAL 4
#define RTLD_LOCAL 0
#define RTLD_DEFAULT ((void*)0)
void* dlopen(const char*, int); void* dlsym(void*, const char*); int dlclose(void*); char* dlerror(void);
#ifdef __cplusplus
}
#endif
