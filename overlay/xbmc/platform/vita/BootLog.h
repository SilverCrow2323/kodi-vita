/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Log sincrono: ogni riga e' aperta, scritta e chiusa, quindi sopravvive a un blocco. */
void vita_bootlog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
/* Mostra il motivo dell'errore e gli ultimi log, poi aspetta X. */
/* Quanti semafori, mutex e thread sono in uso. */
void vita_kernel_objects(const char* when);
/* Indirizzi di ritorno nella pila (solo prima di chiudere). */
void vita_stack_trace(void);
/* Memoria e oggetti del kernel in una riga sola. */
void vita_memory_status(int frames);
void vita_error_screen_reserve(void);
void vita_error_screen(const char* why);
#ifdef __cplusplus
}
#endif
