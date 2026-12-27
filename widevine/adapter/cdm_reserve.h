/*
 * Derived from VitaSurf's vita/platform/vita_heap.c.
 * Copyright 2026 VitaSurf contributors
 * Licensed under the GNU General Public License version 2.
 */

/*
 * The addresses a Widevine module needs, kept before Kodi's heap takes them.
 *
 * Widevine spans about 23.5 MB in one piece. Once the heap has grown there
 * may be no such stretch left, so cdm_reserve() is called before it does and
 * the ELF loader takes the block over (cdm_reserve_take) when the module is
 * loaded. A user without the module loses no memory: nothing is reserved.
 */
#ifndef KODI_VITA_CDM_RESERVE_H
#define KODI_VITA_CDM_RESERVE_H

#ifdef __cplusplus
extern "C" {
#endif

#ifndef VITA_CDM_MODULE_PATH
#define VITA_CDM_MODULE_PATH "ux0:data/kodi/cdm/libwidevinecdm.so"
#endif

/**
 * Keep the span the module at path needs, if there is one. Uses kernel calls
 * only, so it can run before newlib has a heap (from _init_vita_heap) as well
 * as first thing in main().
 *
 * \return the KB kept; 0 where there is no module; negative on failure
 */
int cdm_reserve(const char *path);

/** For the ELF loader: the reserved block, once. 0 when there is none. */
int cdm_reserve_take(void **base, unsigned int *size);

#ifdef __cplusplus
}
#endif

#endif
