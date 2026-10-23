/**
 * @file agenda.h
 * @brief Programa del evento (app agenda) y la charla en curso o la próxima.
 *
 * Los datos los genera tools/agenda.py en agenda.cpp desde
 * firmware/agenda.csv (lo llenan los organizadores): para cambiar el
 * programa se edita el CSV y se corre `./tools/agenda.py --all`, no el .cpp.
 * TALKS viene ordenada por día y hora; las charlas sin día u hora
 * (date = 0, "por confirmar") van al final y nunca son la próxima.
 *
 * Sin Arduino: la PC lo compila y prueba next() (tools/test_agenda.py).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <time.h>

namespace agenda {

struct Talk {
  uint32_t date;      // AAAAMMDD en hora local; 0 = por confirmar
  uint16_t start;     // Minutos desde las 00:00
  uint16_t end;       // Minutos desde las 00:00 (> start)
  const char *row;    // Renglón de la lista: "Vie 10:00 Ponente"
  const char *detail; // Pantalla de la charla, ya cortada en renglones
};

extern const Talk TALKS[];
extern const size_t COUNT; // ≥ 1: el script no genera un programa vacío

/** Fecha local como en Talk::date. */
inline uint32_t dateOf(const tm &local) {
  return (local.tm_year + 1900) * 10000u + (local.tm_mon + 1) * 100u +
         local.tm_mday;
}

/**
 * Índice de la charla en curso o, si no hay, la siguiente a `minute` del día
 * `date`; -1 si ya terminó el programa.
 */
inline int next(const Talk *talks, size_t count, uint32_t date,
                uint16_t minute) {
  for (size_t i = 0; i < count; ++i) {
    const Talk &t = talks[i];
    if (t.date > date || (t.date != 0 && t.date == date && t.end > minute)) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

} // namespace agenda
