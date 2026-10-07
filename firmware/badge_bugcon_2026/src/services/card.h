/**
 * @file card.h
 * @brief Mi estampa (§3.2 del plan): nickname, selección, posición y dorsal,
 * guardada en el registro "card.bin" de LittleFS (D-15: lo que cambia durante
 * el evento no va en NVS).
 *
 * Primer usuario: el gafete (apps/home, F2.11). F5 agrega el avatar, las
 * estadísticas y la edición en el badge; F5.7 el comando USB NICK. Mientras
 * tanto la consola de bring-up la edita (`card ...`).
 *
 * Identidad (services/identity, F5.1): la estampa siempre está firmada con
 * mi clave (sig) y lleva el dorsal de la provisión. Sin provisionar, el
 * dorsal lo fija la consola (`card no`) y se guarda aquí; identity deriva de
 * él la clave de desarrollo. Va en MODULES[] después de identity.
 *
 * Quien cambie la estampa pide redibujar (app_manager::invalidate()): este
 * servicio no conoce la UI.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace card {

constexpr uint8_t VERSION = 1;    // Versión de la estampa (campo version)
constexpr size_t NICK_BYTES = 16; // UTF-8, sin NUL obligatorio
constexpr uint8_t NONE = 0xFF;    // Sin selección o sin posición

enum Type : uint8_t { ATTENDEE = 0, CHALLENGE = 1, SPECIAL = 2 };
enum Rarity : uint8_t { COMMON = 0, SILVER = 1, GOLD = 2, RARITY_COUNT };
// Estadísticas (campo stats), en este orden.
enum Stat : uint8_t { ATK = 0, DEF = 1, HAX = 2, LUCK = 3, STAT_COUNT };

/** Estampa v1, igual en flash y por IR (§3.2): 64 B, little endian. */
struct Card {
  uint8_t version;
  uint8_t type;
  uint16_t badgeNo; // 0 = sin provisionar (sin dorsal)
  char nickname[NICK_BYTES];
  uint8_t team;              // Índice de teamName(); NONE = sin selección
  uint8_t position;          // Índice de positionName(); NONE = sin posición
  uint8_t stats[STAT_COUNT]; // ATK, DEF, HAX, SUERTE (F5.4)
  uint8_t rarity;
  uint8_t flags;
  char handle[20];
  uint8_t sig[16]; // HMAC-SHA256(K_dev, bytes 0..47)[0..15] (identity)
};
static_assert(sizeof(Card) == 64, "la estampa v1 mide 64 B");
static_assert(offsetof(Card, sig) == 48, "la firma cubre los bytes 0..47");

/**
 * Lee card.bin. Sin archivo (o inválido) queda la estampa por omisión:
 * "Jugador XXXX" (fin de la MAC), sin selección ni posición. Devuelve false
 * si LittleFS no está montado (la estampa por omisión sigue disponible).
 */
bool init();

const Card &get();

/** Nickname terminado en NUL; `size` >= NICK_BYTES + 1 para no recortarlo. */
void nickname(char *out, size_t size);

/**
 * Cambia el nickname y guarda. Quita los espacios de los extremos y recorta a
 * NICK_BYTES sin partir un carácter UTF-8. false si queda vacío, trae
 * caracteres de control o no se pudo guardar (no cambia nada).
 */
bool setNickname(const char *text);

/** Cambian un campo y guardan; false si el valor no es válido o falla. */
bool setTeam(uint8_t team);         // < teamCount() o NONE
bool setPosition(uint8_t position); // < positionCount() o NONE
// Dorsal de desarrollo; false si el badge está provisionado (manda NVS).
bool setBadgeNo(uint16_t badgeNo);

/**
 * Vuelve a tomar el dorsal de identity (o le da el de desarrollo) y re-firma.
 * Guarda card.bin solo si cambió el dorsal: la firma se rehace en cada
 * arranque. Llamarla tras identity::provision() o clear() (sin provisionar
 * queda como dorsal de desarrollo el que tenía).
 */
void syncIdentity();

/** Borra card.bin y vuelve a la estampa por omisión. */
bool reset();

// Catálogo (PROVISIONAL hasta F0.8). nullptr si el índice no existe.
uint8_t teamCount();
const char *teamName(uint8_t team);
uint8_t positionCount();
const char *positionName(uint8_t position);
const char *rarityName(uint8_t rarity); // "Común", "Plata", "Oro"
const char *statName(uint8_t stat);     // "ATK", "DEF", "HAX", "SUE"

} // namespace card
