#ifndef LOG_STORE_HPP
#define LOG_STORE_HPP

#include <cstddef>

#include "esp_err.h"

/** Monta la partición `storage` (FATFS + wear levelling). */
esp_err_t log_store_init(void);

/** Añade una línea al log crítico. */
void log_event(const char *format, ...);

/** Lee los últimos bytes del log. Devuelve el número de bytes leídos. */
size_t log_store_read(char *buffer, size_t max_length);

#endif
