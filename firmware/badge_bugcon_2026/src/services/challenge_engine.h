/**
 * @file challenge_engine.h
 * @brief Retos de N3, "La Gran Final" (F9): etapas, estados, pistas,
 * verificación local de la flag y tiros (shares Shamir) recolectados.
 *
 * - Datos: el código es público (GPL-3.0, D-22), así que nada de N3 vive
 *   aquí. La partición `vestidor` (64 KB, la graba la provisión con lo que
 *   genera tools/challenges/, privado) empieza con la cabecera Vestidor y
 *   en 0x2000 trae la tabla de tiros; el blob de la etapa 2 (0x1000) el
 *   firmware no lo lee. Sin cabecera válida
 *   (DevKit sin provisionar) available() = false: no hay pistas, texto
 *   cifrado ni tiro, y ninguna flag es correcta.
 * - Etapas: STAGES[] en challenge_engine.cpp, en el orden de la cadena. Cada
 *   una da su estampa de reto (specials::Id::Stage1..3).
 * - Verificación: el vestidor solo trae
 *   SHA-256("BB26FLAG" || etapa (u8, desde 1) || flag en UTF-8) por etapa
 *   (tools/identity.py flag). El flash se puede leer (D-10), así que el hash
 *   se puede atacar fuera de línea: cada flag lleva ≥ 64 bits al azar.
 * - Estados: Locked (falta la etapa anterior), Open o Solved. Solved = tengo
 *   la estampa de la etapa en el álbum, así que el progreso no necesita
 *   archivo propio y sobrevive a todo lo que sobrevive el álbum. Una flag
 *   correcta de una etapa bloqueada no cuenta.
 * - Logros: resolver una etapa pega su estampa con specials::award(), que
 *   publica SpecialAwarded ("¡Reto superado!" en apps/album).
 * - Tiros (etapa 3): mi tiro viene del vestidor y viaja en mi CARD en cada
 *   intercambio IR (ir_session); los de otros badges se guardan en chal.bin
 *   (hasta cfg::challenges::MAX_SHARES, uno por x, sin el mío) solo si
 *   coinciden con su compromiso en la tabla del vestidor (F9.5: un tiro
 *   inventado por IR no ocupa lugar). El badge no los combina: se leen con
 *   `SHARES` por USB.
 *
 * Entrega: comando USB `FLAG <texto>` (services/usb_protocol). Las pistas y
 * los estados los muestra la app "Retos" (apps/challenges); el texto cifrado
 * de la etapa 1, "Acerca de".
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "ir_session.h"
#include "specials.h"

namespace challenge_engine {

constexpr size_t HASH_BYTES = 32;
constexpr size_t SHARE_BYTES = ir_session::SHARE_BYTES;

enum class State : uint8_t { Locked, Open, Solved };

enum class Result : uint8_t {
  Solved, // Flag correcta: estampa pegada (o ya la tenía)
  Wrong,  // No es la flag de ninguna etapa
  Locked, // Es la de una etapa cuya anterior no está resuelta
  Error,  // Correcta, pero no se pudo guardar la estampa (álbum)
};

/** Lee el vestidor y chal.bin, y guarda los tiros que llegan por IR. Va en
 * MODULES[] después de ir_link. */
bool init();

/** El vestidor tiene datos de N3. */
bool available();

/** Número de etapas. */
size_t count();

State state(size_t stage);
const char *stateName(State state);

/** Estampa que da la etapa (su nombre es el de la etapa). */
specials::Id award(size_t stage);

/** Pista de la etapa; nullptr mientras esté bloqueada o sin vestidor. */
const char *hint(size_t stage);

/** Texto cifrado de la etapa 1 ("Acerca de"); nullptr sin vestidor. */
const char *cipher();

/**
 * Prueba `flag` (sin los espacios de los extremos) contra todas las etapas.
 * `stage` recibe el índice de la etapa (0..count()-1) salvo con Wrong.
 */
Result submit(const char *flag, size_t &stage);

/** Hash de verificación de `flag` en la etapa `number` (desde 1). */
void flagHash(uint8_t number, const char *flag, size_t length, uint8_t *out);

enum class ShareResult : uint8_t { Added, Duplicate, Fake, Full, Error };

/** Guarda un tiro de otro badge (lo que llega por IR, o `chal add`) si es
 * legítimo; Duplicate = ya lo tenía (o es el mío). */
ShareResult addShare(const uint8_t *share);

/** Tiros que tengo: el mío (si hay vestidor) primero y los recibidos. */
size_t shareCount();
/** Tiro i (SHARE_BYTES: x u16 little endian, y tal como vino). */
const uint8_t *share(size_t i);
/** Borra los tiros recibidos (chal.bin). */
bool clearShares();

} // namespace challenge_engine
