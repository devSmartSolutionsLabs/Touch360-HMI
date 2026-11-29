#ifndef TIME_SYNC_HPP
#define TIME_SYNC_HPP

#include <ctime>

/** Configura zona horaria, recupera la última hora de NVS e inicia el guardado. */
void time_sync_init(void);

/** Inicia SNTP (llamar cuando hay conexión STA). */
void time_sync_start_sntp(void);

/** Guarda la hora actual en NVS si es válida. */
void time_sync_save(void);

/** Indica si la hora del sistema es válida (sincronizada o recuperada). */
bool time_sync_valid(void);

#endif
