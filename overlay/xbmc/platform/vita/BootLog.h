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
void vita_deep_paths_clean(void); // DeepPaths.c
/* Memoria e oggetti del kernel in una riga sola. */
void vita_memory_status(int frames);
/* Thread in corso: nome del chiamante, ed elenco con il tempo di CPU usato da ognuno. */
typedef struct
{
  int id;
  unsigned long long run_us;
  char name[28];
} VitaThread;
void vita_thread_name(const char* name);
int vita_threads(VitaThread* out, int max);
/* Registro degli aggiornamenti all'avvio (update.log). */
void vita_updatelog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void vita_error_screen_reserve(void);
void vita_error_screen(const char* why);
#ifdef __cplusplus
}
#endif
