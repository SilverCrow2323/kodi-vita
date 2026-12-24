/* SPDW kodi-vita: compatibilita' POSIX per PS Vita */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
struct sysinfo { long uptime; unsigned long loads[3], totalram, freeram, sharedram, bufferram, totalswap, freeswap; unsigned short procs; unsigned long totalhigh, freehigh; unsigned int mem_unit; };
int sysinfo(struct sysinfo*);
#ifdef __cplusplus
}
#endif
