/**
 * @file villa_tour.h
 * @brief Gira de villas: cada villa tiene un badge maestro con dorsal fijo
 * cfg::villa::MASTER_FIRST + v (v = índice de card::teamName()). El asistente
 * lo visita con el intercambio IR de siempre y su estampa queda en el álbum
 * como una de asistente: la villa v está visitada si el álbum la tiene.
 *
 * Solo header y sin estado propio: el progreso se deriva del álbum, así
 * sobrevive a lo que sobrevive album.bin y se borra con él. La PC lo compila
 * (tools/test_villa_tour.py) con album::find() de prueba.
 */
#pragma once

#include <stdint.h>

#include "../config/badge_config.h"
#include "album.h"
#include "card.h"

namespace villa_tour {

constexpr uint16_t MASTER_LAST =
    cfg::villa::MASTER_FIRST + card::TEAM_COUNT - 1;
static_assert(cfg::villa::MASTER_FIRST > cfg::album::ATTENDEES,
              "los maestros no pueden pisar los dorsales 1..ATTENDEES");
// ir_link::ECHO_NO (999) tampoco: lo comprueba ir_link.cpp.

/** ¿El dorsal es el de un maestro de villa? */
inline bool isMaster(uint16_t badgeNo) {
  return badgeNo >= cfg::villa::MASTER_FIRST && badgeNo <= MASTER_LAST;
}

/** Villa del maestro con ese dorsal (índice de teamName()); card::NONE si no
 * es. */
inline uint8_t villaOf(uint16_t badgeNo) {
  return isMaster(badgeNo)
             ? static_cast<uint8_t>(badgeNo - cfg::villa::MASTER_FIRST)
             : card::NONE;
}

/** ¿Ya tengo la estampa del maestro de la villa v? */
inline bool visited(uint8_t v) {
  return v < card::TEAM_COUNT &&
         album::find(card::ATTENDEE, cfg::villa::MASTER_FIRST + v) != nullptr;
}

/** Villas visitadas, 0..card::TEAM_COUNT. */
inline uint8_t visitedCount() {
  uint8_t n = 0;
  for (uint8_t v = 0; v < card::TEAM_COUNT; ++v)
    n += visited(v);
  return n;
}

} // namespace villa_tour
