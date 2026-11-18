/**
 * @file album_avatars.h
 * @brief Avatares de 64×64 recibidos por IR, ligados a su estampa del álbum.
 *
 * Un archivo por avatar no cabe (cada uno ocupa al menos un bloque de 4 KiB:
 * 480 × 4 KiB es más que la partición) y uno solo reescribiría cientos de KB
 * en cada alta. Se guardan en "cubetas": av<k>.bin tiene SLOTS lugares y
 * k = (order - 1) / SLOTS, con el `order` de la estampa en album::Entry
 * (1..CAPACITY, no cambia en toda su vida). El lugar es (order - 1) % SLOTS,
 * así que no hay búsqueda: cada estampa tiene el suyo. Una cubeta guarda
 * primero las cabeceras de sus lugares (dorsal y CRC-16, ir_avatar::crcOf(); 0
 * = vacío) y luego las imágenes. SLOTS = 23 llena 3 bloques justos (11 868 B +
 * 16 B de cabecera de storage): 21 cubetas, 252 KB con los 480 lugares; el
 * temporal de un guardado pide 12 KB más (cfg::remote::FS_RESERVE_BYTES los
 * deja libres).
 *
 * - Una cubeta se guarda completa con storage::save() (atómica): un corte deja
 *   la cubeta de antes o la de después, y album.bin ni se toca. Si el dorsal
 *   de un lugar no es el de la estampa con ese `order` (se perdió album.bin),
 *   el lugar no cuenta.
 * - Solo se guarda el avatar de un asistente que ya está en el álbum: primero
 *   la estampa, luego el avatar. Uno nuevo del mismo dorsal reemplaza al
 *   anterior; con el mismo CRC no se escribe nada.
 * - crc() sale de un índice en RAM (2 B por estampa) que init() arma al
 *   arrancar con solo las cabeceras (92 B por cubeta); no toca el flash.
 *   get() lee la cubeta (12 KB, ≈ 12 ms) y verifica el CRC de la imagen.
 * - Las cubetas se arman en el heap solo mientras se usan (12 KB): sin
 *   memoria, el avatar no se guarda.
 * - album::clear() las borra.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../config/badge_config.h"
#include "ir_avatar.h"

namespace album_avatars {

constexpr size_t BYTES = ir_avatar::BYTES;
constexpr size_t SLOTS = cfg::album::AVATAR_SLOTS;
constexpr size_t BUCKETS = (cfg::album::CAPACITY + SLOTS - 1) / SLOTS;

/** Arma el índice con las cubetas que hay. Después de album::init(). */
void init();

/** CRC del avatar guardado de ese asistente; 0 si no hay. Sin tocar el flash.
 */
uint16_t crc(uint16_t badgeNo);

/** Copia el avatar (BYTES) de ese asistente; false si no hay o está dañado. */
bool get(uint16_t badgeNo, uint8_t *out);

enum class Result : uint8_t {
  Saved,     // Nuevo o reemplazado
  Unchanged, // Ya tenía ese mismo avatar
  NoStamp,   // El dorsal no está en el álbum como asistente
  Failed,    // Sin memoria o no se pudo guardar (no cambia nada)
};
const char *resultName(Result result);

/** Guarda el avatar (BYTES) de un asistente del álbum. */
Result set(uint16_t badgeNo, const uint8_t *image);

/**
 * Recorre los avatares guardados y válidos (CRC de la imagen correcto), una
 * lectura de flash por cubeta, y llama visit() con cada uno; con false se
 * detiene y forEach() también lo devuelve. Es lo que usa la exportación USB.
 */
using Visitor = bool (*)(uint16_t badgeNo, uint16_t crc, const uint8_t *image,
                         void *context);
bool forEach(Visitor visit, void *context);

/** Cuántos asistentes tienen avatar. */
uint16_t count();

/** Borra todas las cubetas. */
bool clear();

struct Stats {
  uint16_t avatars;
  uint16_t buckets;    // Cubetas con al menos un avatar
  uint32_t lastSaveMs; // Duración del último guardado (set())
  uint32_t maxSaveMs;
  uint32_t initMs; // Duración de init()
};
Stats stats();

} // namespace album_avatars
