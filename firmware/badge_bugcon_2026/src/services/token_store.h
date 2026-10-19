/**
 * @file token_store.h
 * @brief Páginas de tokens de IA del modo Escritorio (F11.10): el análisis de
 * la línea `TOKENS` y el almacén de las páginas.
 *
 * La línea es `TOKENS <entrada> <salida> <caché_lect> <caché_escr>
 * <total_7d> <meta> [<nombre>]`: seis enteros decimales u64 separados por un
 * espacio y, opcional, el nombre de la página (la herramienta o el modelo).
 * Los errores son `badtokens` (falta o sobra un campo, no es número, se
 * desborda o el nombre es inválido) y `full` (ya hay
 * cfg::desk::TOKENS_PAGES páginas y el nombre no está entre ellas).
 *
 * Cada página es lo último que llegó con ese nombre: la guarda con la hora
 * del badge (time(nullptr) al llegar) y un contador que sube solo cuando
 * cambia algún número (la vista Tokens lo usa para no redibujar la e-paper
 * más de una vez por minuto).
 *
 * Sin Arduino: la PC lo compila y lo prueba (tools/test_token_store.py), como
 * services/ir_protocol.h.
 */
#pragma once

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../config/badge_config.h"

namespace token_store {

/** Una página de `TOKENS`: los números de hoy, la meta y la hora de llegada. */
struct Page {
  uint64_t input; // Hoy (día local de la PC)
  uint64_t output;
  uint64_t cacheRead;
  uint64_t cacheWrite;
  uint64_t week;    // Total de los últimos 7 días
  uint64_t goal;    // Meta diaria; 0 = sin meta
  time_t at;        // La hora del badge al llegar
  uint32_t changes; // Sube cuando cambia algún número (≥ 1 con datos)
  char name[cfg::desk::TOKENS_NAME_MAX + 1];
};
static_assert(offsetof(Page, at) == sizeof(uint64_t) * 6,
              "los seis números van al principio, en orden");

enum class Result : uint8_t { Ok, BadTokens, Full };

/** Nombre de página: 1..TOKENS_NAME_MAX B, sin espacios en las orillas. */
inline bool validName(const char *name) {
  const size_t n = strlen(name);
  return n > 0 && n <= cfg::desk::TOKENS_NAME_MAX && name[0] != ' ' &&
         name[n - 1] != ' ';
}

/**
 * Analiza `arg` (el texto que va después de "TOKENS ") y guarda la página.
 * `pages` tiene cfg::desk::TOKENS_PAGES huecos y `count` dice cuántos hay.
 * Un nombre que ya existe actualiza su página; uno nuevo se agrega al final.
 */
inline Result accept(const char *arg, Page *pages, uint8_t &count, time_t now) {
  uint64_t values[6];
  const char *p = arg;
  const char *name = "Total";
  for (size_t i = 0; i < 6; ++i) {
    if (*p < '0' || *p > '9') { // strtoull aceptaría "-1" o " 1"
      return Result::BadTokens;
    }
    char *end = nullptr;
    errno = 0;
    values[i] = strtoull(p, &end, 10);
    const bool last = i == 5;
    if (errno == ERANGE || (*end != ' ' && !(last && *end == '\0'))) {
      return Result::BadTokens;
    }
    if (last && *end == ' ') {
      name = end + 1; // Lo que sigue es el nombre de la página
    }
    p = end + 1;
  }
  if (!validName(name)) {
    return Result::BadTokens;
  }
  uint8_t page = 0;
  while (page < count && strcmp(pages[page].name, name) != 0) {
    ++page;
  }
  if (page == count) { // Nombre nuevo
    if (count >= cfg::desk::TOKENS_PAGES) {
      return Result::Full;
    }
    pages[page] = {};
    strcpy(pages[page].name, name); // Ya medido por validName()
    ++count;
  }
  Page &t = pages[page];
  const bool changed =
      t.changes == 0 || memcmp(values, &t, sizeof(values)) != 0;
  memcpy(&t, values, sizeof(values));
  t.at = now;
  t.changes += changed;
  return Result::Ok;
}

} // namespace token_store
