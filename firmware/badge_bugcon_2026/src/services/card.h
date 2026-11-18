/**
 * @file card.h
 * @brief Mi estampa: nickname, villa, posición y dorsal,
 * guardada en el registro "card.bin" de LittleFS (lo que cambia durante el
 * evento no va en NVS).
 *
 * Primer usuario: el gafete (apps/home). La editan los comandos USB
 * NICK, CARD y AVTR (configurador web), la consola de bring-up
 * (`card ...`) y la app Mi Estampa.
 *
 * Identidad (services/identity): la estampa siempre está firmada con
 * mi clave (sig) y lleva el dorsal de la provisión. Sin provisionar, el
 * dorsal lo fija la consola (`card no`) y se guarda aquí; identity deriva de
 * él la clave de desarrollo. Va en MODULES[] después de identity.
 *
 * Avatar: imagen de cfg::card::AVATAR_BYTES en "avatar.bin" (formato de los
 * slots); FLAG_AVATAR dice si hay. Lo sube el configurador web por USB
 * (AVTR). No va en la estampa (mide 64 B): services/ir_link lo manda aparte,
 * después de la estampa, salvo con FLAG_AVATAR_PRIVATE.
 *
 * Cada cambio guardado publica EventType::CardChanged para que la UI
 * redibuje: este servicio no conoce la UI.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace card {

constexpr uint8_t VERSION = 1;      // Versión de la estampa (campo version)
constexpr size_t NICK_BYTES = 16;   // UTF-8, sin NUL obligatorio
constexpr size_t HANDLE_BYTES = 20; // UTF-8, sin NUL obligatorio; opcional
constexpr uint8_t NONE = 0xFF;      // Sin villa o sin posición
constexpr uint8_t TEAM_COUNT = 10;  // Villas de teamName()

// Campo flags: los pone el badge según lo que tiene la estampa.
constexpr uint8_t FLAG_AVATAR = 0x01; // Hay avatar (avatar.bin)
constexpr uint8_t FLAG_HANDLE = 0x02; // El handle no está vacío
// No mandar mi avatar por IR (por omisión se manda); lo pone setAvatarShared().
constexpr uint8_t FLAG_AVATAR_PRIVATE = 0x04;

enum Type : uint8_t { ATTENDEE = 0, CHALLENGE = 1, SPECIAL = 2 };
enum Rarity : uint8_t { COMMON = 0, SILVER = 1, GOLD = 2, RARITY_COUNT };
// Estadísticas (campo stats), en este orden.
enum Stat : uint8_t { ATK = 0, DEF = 1, HAX = 2, LUCK = 3, STAT_COUNT };

/** Estampa v1, igual en flash y por IR: 64 B, little endian. */
struct Card {
  uint8_t version;
  uint8_t type;
  uint16_t badgeNo; // 0 = sin provisionar (sin dorsal)
  char nickname[NICK_BYTES];
  uint8_t team;              // Índice de teamName(); NONE = sin villa
  uint8_t position;          // Índice de positionName(); NONE = sin posición
  uint8_t stats[STAT_COUNT]; // ATK, DEF, HAX, SUERTE
  uint8_t rarity;
  uint8_t flags; // FLAG_*
  char handle[HANDLE_BYTES];
  uint8_t sig[16]; // HMAC-SHA256(K_dev, bytes 0..47)[0..15] (identity)
};
static_assert(sizeof(Card) == 64, "la estampa v1 mide 64 B");
static_assert(offsetof(Card, sig) == 48, "la firma cubre los bytes 0..47");

/**
 * Lee card.bin. Sin archivo (o inválido) queda la estampa por omisión:
 * "Jugador XXXX" (fin de la MAC), sin villa ni posición. Devuelve false
 * si LittleFS no está montado (la estampa por omisión sigue disponible).
 */
bool init();

const Card &get();

/** El nickname sigue siendo el de omisión ("Jugador XXXX"). */
bool defaultNickname();

/** Nickname terminado en NUL; `size` >= NICK_BYTES + 1 para no recortarlo. */
void nickname(char *out, size_t size);

/** Resultado de una edición; con cualquier error no cambia nada. */
enum class Edit : uint8_t {
  Ok,
  Version,  // La estampa no es de VERSION
  Nickname, // Vacío, con caracteres de control o UTF-8 mal formado
  Team,     // Fuera del catálogo
  Position, // Fuera del catálogo
  Stats,    // Una > cfg::card::STAT_MAX o la suma > STAT_BUDGET
  Handle,   // Con caracteres de control o UTF-8 mal formado
  Flash,    // No se pudo guardar
};

/**
 * Cambia el nickname y guarda. Quita los espacios de los extremos y recorta a
 * NICK_BYTES sin partir un carácter UTF-8.
 */
Edit setNickname(const char *text);

/**
 * Escribe los campos editables desde los bytes 0..47 de una estampa (comando
 * USB CARD): nickname (no vacío), team, position, stats y handle, con los
 * textos normalizados como setNickname(). version debe ser VERSION; type,
 * badge_no y rarity los pone el badge (se ignoran) y de flags solo cuenta
 * FLAG_AVATAR_PRIVATE (la casilla "Compartir mi avatar" de las páginas, que
 * mandan de vuelta los flags que leyeron). Firma y guarda.
 */
Edit setFields(const void *fields);

/**
 * Motivo corto de un error, el mismo por USB (`ERR <motivo>`) y por el Wi-Fi
 * de configuración (services/wifi_config): badver, badnick, badteam, badpos,
 * badstats, badhandle o flash. nullptr con Ok.
 */
const char *editReason(Edit result);

/** Guarda el avatar (cfg::card::AVATAR_BYTES) y marca FLAG_AVATAR. */
bool setAvatar(const uint8_t *image);
/** Lee el avatar en `image`; false si no hay o está dañado. */
bool avatar(uint8_t *image);

/** Si mi avatar sale por IR (FLAG_AVATAR_PRIVATE apagada); firma y guarda. */
bool avatarShared();
bool setAvatarShared(bool shared);

/** Cambian un campo y guardan; false si el valor no es válido o falla. */
bool setTeam(uint8_t team);         // < teamCount() o NONE
bool setPosition(uint8_t position); // < positionCount() o NONE
// Dorsal de desarrollo; false si el badge está provisionado (manda NVS).
bool setBadgeNo(uint16_t badgeNo);

/**
 * Vuelve a tomar el dorsal de identity (o le da el de desarrollo) y re-firma.
 * Guarda card.bin solo si cambió el dorsal: la firma se rehace en cada
 * arranque. Publica CardChanged si cambió la firma (dorsal o clave). Llamarla
 * tras identity::provision() o clear() (sin provisionar queda como dorsal de
 * desarrollo el que tenía).
 */
void syncIdentity();

/** Borra card.bin y avatar.bin y vuelve a la estampa por omisión. */
bool reset();

// Catálogo (PROVISIONAL: pendiente de confirmar). nullptr si el índice no
// existe.
uint8_t teamCount();
const char *teamName(uint8_t team);
uint8_t positionCount();
const char *positionName(uint8_t position);
const char *rarityName(uint8_t rarity); // "Común", "Plata", "Oro"
const char *statName(uint8_t stat);     // "ATK", "DEF", "HAX", "SUE"

} // namespace card
