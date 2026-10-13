/**
 * @file challenge_engine.h
 * @brief Retos de N3, "La Gran Final" (F9): etapas, estados, pistas y
 * verificación local de la flag.
 *
 * - Etapas: STAGES[] en challenge_engine.cpp, en el orden de la cadena. Cada
 *   una da su estampa de reto (specials::Id::Stage1..3) y tiene una pista.
 * - Verificación: el firmware no guarda ninguna flag, solo
 *   SHA-256("BB26FLAG" || etapa (u8, desde 1) || flag en UTF-8) por etapa
 *   (tools/identity.py flag). El código es público (GPL-3.0, D-22) y el
 *   flash se puede leer (D-10), así que el hash se puede atacar fuera de
 *   línea: cada flag debe tener ≥ 64 bits al azar (p. ej. "BB26{" + 16
 *   caracteres en base32), nunca una palabra o frase adivinable.
 * - Estados: Locked (falta la etapa anterior), Open o Solved. Solved = tengo
 *   la estampa de la etapa en el álbum, así que el progreso no necesita
 *   archivo propio y sobrevive a todo lo que sobrevive el álbum. Una flag
 *   correcta de una etapa bloqueada no cuenta.
 * - Logros: resolver una etapa pega su estampa con specials::award(), que
 *   publica SpecialAwarded ("¡Reto superado!" en apps/album).
 *
 * Entrega: comando USB `FLAG <texto>` (services/usb_protocol). Las pistas y
 * los estados los muestra la app "Retos" (apps/challenges).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "specials.h"

namespace challenge_engine {

constexpr size_t HASH_BYTES = 32;

enum class State : uint8_t { Locked, Open, Solved };

enum class Result : uint8_t {
  Solved, // Flag correcta: estampa pegada (o ya la tenía)
  Wrong,  // No es la flag de ninguna etapa
  Locked, // Es la de una etapa cuya anterior no está resuelta
  Error,  // Correcta, pero no se pudo guardar la estampa (álbum)
};

/** Número de etapas. */
size_t count();

State state(size_t stage);
const char *stateName(State state);

/** Estampa que da la etapa (su nombre es el de la etapa). */
specials::Id award(size_t stage);

/** Pista de la etapa; nullptr mientras esté bloqueada. */
const char *hint(size_t stage);

/**
 * Prueba `flag` (sin los espacios de los extremos) contra todas las etapas.
 * `stage` recibe el índice de la etapa (0..count()-1) salvo con Wrong.
 */
Result submit(const char *flag, size_t &stage);

/** Hash de verificación de `flag` en la etapa `number` (desde 1). */
void flagHash(uint8_t number, const char *flag, size_t length, uint8_t *out);

} // namespace challenge_engine
