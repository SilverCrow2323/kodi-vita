/* SPDW kodi-vita: compatibilita' POSIX per PS Vita */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
int ioctl(int, unsigned long, ...);
#ifdef __cplusplus
}
#endif
