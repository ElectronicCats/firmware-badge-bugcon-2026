/**
 * @file album.h
 * @brief Álbum de estampas (F5.2): las estampas recibidas, deduplicadas, con
 * su token de intercambio, en el registro "album.bin" de LittleFS.
 *
 * - Alta: add() valida la estampa y la guarda. Una estampa se identifica por
 *   (tipo, número): el dorsal en las de asistente y el id en las especiales y
 *   de reto (F5.5). Si ya estaba, se actualizan sus datos (el otro pudo
 *   cambiar su nickname) pero se conserva el primer token que llegó: con uno
 *   por par basta para el ranking (§3.3).
 * - Intercambio IR: init() se suscribe a IrLinkChanged y guarda la estampa de
 *   ir_link::peer() cuando un intercambio termina en Ok (solo de asistente:
 *   las especiales las genera cada badge, services/specials). Va en MODULES[]
 *   antes de que la UI se suscriba, así la pantalla de resultado (ir_share) ya
 *   puede preguntar lastResult() y collected().
 * - Persistencia atómica: cada cambio reescribe album.bin completo con
 *   storage::save() (archivo .tmp y renombrado). Un corte deja el álbum de
 *   antes o el de después; el cambio solo se aplica en RAM si se guardó.
 *   Cada guardado publica EventType::AlbumChanged.
 * - Índices en RAM (se rehacen tras cada alta): por número (asistentes por
 *   dorsal; luego retos y especiales) y por selección (asistentes de cada
 *   selección por dorsal). Las consultas no tocan el flash: el álbum lleno se
 *   recorre en microsegundos.
 *
 * Firma y token (§3.3, services/identity): se guardan tal como llegan, con
 * el nonce que cubre el token. El badge no los puede verificar (son de la
 * clave del otro): los verifica el backend al sincronizar (ALBM, F5.7) y una
 * estampa con firma inválida no cuenta allá.
 *
 * Mi propia estampa no se guarda (cambia cuando edito la mía): collected()
 * la cuenta como "ya pegada" si tengo dorsal.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../config/badge_config.h"
#include "card.h"

namespace album {

constexpr size_t TOKEN_BYTES = 8; // §3.3, igual que ir_session::TOKEN_BYTES

/** Una estampa del álbum (80 B, igual en RAM y en album.bin). */
struct Entry {
  card::Card card;            // Tal como llegó, con su firma
  uint8_t token[TOKEN_BYTES]; // Token del intercambio (ceros: sin token)
  uint16_t order;             // Orden de llegada: 1 = la primera
  // Mi nonce del intercambio (u32 little endian): el que cubre el token. En
  // ceros en las guardadas antes de F5.1 (eran 6 B reservados).
  uint8_t nonce[4];
  uint8_t reserved[2]; // En ceros (p. ej. la hora, cuando exista)
};
static_assert(sizeof(Entry) == 80, "una entrada del álbum mide 80 B");

inline uint32_t nonceOf(const Entry &e) {
  return e.nonce[0] | e.nonce[1] << 8 | e.nonce[2] << 16 |
         static_cast<uint32_t>(e.nonce[3]) << 24;
}

enum class Result : uint8_t {
  None,      // Todavía no se ha agregado nada
  Added,     // Estampa nueva
  Updated,   // Repetida, con datos nuevos (nickname, selección...)
  Duplicate, // Repetida, sin cambios (no se escribe el flash)
  Invalid,   // Versión, tipo, rareza, número o nickname no válidos, o la mía
  Full,      // No cabe (cfg::album::CAPACITY)
  Failed,    // No se pudo guardar (no cambia nada)
};
const char *resultName(Result result);

/** Lee album.bin y se suscribe a IrLinkChanged. false si LittleFS no está. */
bool init();

/**
 * Agrega o actualiza una estampa. `token` (TOKEN_BYTES) puede ser nullptr;
 * `nonce` es mi nonce del intercambio, el que cubre el token. Con
 * save = false no escribe el flash (cargas en lote): después, save().
 */
Result add(const card::Card &card, const uint8_t *token, uint32_t nonce,
           bool save = true);
bool save();

/** Borra album.bin y vacía el álbum. */
bool clear();

/** Resultado del último add() (p. ej. del último intercambio IR). */
Result lastResult();

/** Busca una estampa por tipo y número; nullptr si no está. */
const Entry *find(uint8_t type, uint16_t number);

// --- Índices -----------------------------------------------------------------
/** Todas, en orden de llegada (como están en album.bin). */
size_t count();
const Entry *at(size_t index);

/** Asistentes de una selección por dorsal. `team` = card::NONE (o un índice
 * fuera del catálogo) da las que no tienen selección. */
size_t teamCount(uint8_t team);
const Entry *teamAt(uint8_t team, size_t index);

/** Retos y especiales (todo lo que no es de asistente), por tipo y número. */
size_t specialCount();
const Entry *specialAt(size_t index);

/**
 * Huecos llenos de 1..cfg::album::ATTENDEES: estampas de asistente con dorsal
 * en ese rango, más la mía si tengo dorsal. Es la "x" de "x/N".
 */
uint16_t collected();

/**
 * Los huecos de collected() como bitmap (cfg::album::BITMAP_BYTES): el
 * dorsal n en el bit n - 1, MSB primero (como los módulos del QR).
 */
void bitmap(uint8_t *out);

/**
 * Texto del QR del álbum (F5.6, §3.6): la vista rápida web en un teléfono.
 * cfg::album::QR_URL + "<dorsal>/<bitmap>/<tag>": el dorsal en decimal, el
 * bitmap (80 caracteres) y el tag de identity::albumTag() (13) en base32 de
 * RFC 4648 sin relleno, todo en el alfabeto alfanumérico del QR. Las
 * especiales no van: el QR es la vista rápida de los dorsales y así su
 * versión no cambia; se ven con la sync (ALBM). Referencia:
 * tools/verify_album.py --qr.
 */
constexpr size_t QR_TEXT_MAX = sizeof(cfg::album::QR_URL) + 5 + 1 +
                               (cfg::album::BITMAP_BYTES * 8 + 4) / 5 + 1 +
                               (TOKEN_BYTES * 8 + 4) / 5; // Con el '\0'
void qrText(char *out);

struct Stats {
  uint16_t total;
  uint16_t attendees;
  uint16_t challenges;
  uint16_t specials;
  uint16_t rarity[card::RARITY_COUNT];
  uint16_t outOfRange; // Asistentes con dorsal > ATTENDEES (repuestos, Eco)
  uint32_t bytes;      // Tamaño de los datos en album.bin
  uint32_t lastSaveMs; // Duración del último save()
  uint32_t maxSaveMs;
};
Stats stats();

} // namespace album
