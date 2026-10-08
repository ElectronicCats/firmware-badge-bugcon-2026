/**
 * @file identity.h
 * @brief Identidad del badge (F5.1, §3.3 del plan): dorsal y clave K_dev,
 * firma de la estampa y tokens de intercambio.
 *
 * - Provisión (F12.4): la herramienta calcula
 *   K_dev = HMAC-SHA256(K_master, MAC || badge_no) y la escribe en NVS (clave
 *   cfg::identity::NVS_KEY, registro Record de abajo) junto con el dorsal.
 *   K_master nunca entra al firmware. NVS solo se escribe en la provisión
 *   (D-15).
 * - Sin provisionar (desarrollo): la clave se deriva igual, pero con la clave
 *   maestra pública DEV_MASTER y el dorsal que fije la consola (`card no`).
 *   Todo funciona (firmas, tokens, álbum) y una herramienta con DEV_MASTER
 *   verifica lo que sale de un DevKit; el backend, con K_master, lo rechaza.
 * - Firma de la estampa: sig = HMAC-SHA256(K_dev, bytes 0..47)[0..15].
 * - Token de intercambio (A envía a B):
 *   tok = HMAC-SHA256(K_A, "XCHG" || A.no || B.no || nonce_B)[0..7], con los
 *   números en u16 y el nonce en u32 little endian (como la estampa). nonce_B
 *   es el del HELLO de B: B lo guarda junto al token (album::Entry).
 * - Tag del QR del álbum (F5.6):
 *   tag = HMAC-SHA256(K_dev, "ALBQ" || badge_no || bitmap)[0..7], con el
 *   bitmap de album::bitmap() (cfg::album::BITMAP_BYTES). Solo dice que el
 *   bitmap salió de ese badge: no es un token, no cuenta para el ranking.
 *
 * Verificación: las claves son simétricas y por badge, así que un badge NO
 * puede verificar la firma ni el token de otro (no tiene K_A). Eso lo hace el
 * backend (o tools/identity.py), que re-deriva K_A con K_master. Un badge
 * solo verifica lo hecho con una clave que conoce: la suya o la de un par de
 * prueba derivada de DEV_MASTER (el "Eco" del lazo IR).
 *
 * Las mismas funciones están en tools/identity.py (referencia del backend,
 * de provision.py y de verify_album.py).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace identity {

constexpr size_t KEY_BYTES = 32;    // K_dev
constexpr size_t MAC_BYTES = 6;     // MAC base (la de esptool)
constexpr size_t SIG_BYTES = 16;    // Campo sig de la estampa
constexpr size_t SIGNED_BYTES = 48; // Bytes 0..47 de la estampa
constexpr size_t TOKEN_BYTES = 8;
constexpr uint8_t RECORD_VERSION = 1; // Versión de la provisión

/** Registro de NVS que escribe la provisión (36 B, little endian). */
struct Record {
  uint8_t version; // RECORD_VERSION
  uint8_t reserved;
  uint16_t badgeNo; // 1..65535
  uint8_t key[KEY_BYTES];
};
static_assert(sizeof(Record) == 36, "el registro de identidad mide 36 B");

/** Clave maestra de desarrollo: pública, no sirve para el ranking. */
extern const char DEV_MASTER[];

/**
 * Lee la identidad de NVS. Sin ella (o inválida) queda el modo sin
 * provisionar con dorsal 0. false solo si no se pudo leer la MAC.
 */
bool init();

bool provisioned();

/** Dorsal: el de la provisión, o el de desarrollo (0 = sin dorsal). */
uint16_t badgeNo();

/**
 * Sin provisionar: fija el dorsal de desarrollo y re-deriva la clave (no se
 * guarda; lo persiste card.bin). false si el badge está provisionado.
 */
bool setDevBadgeNo(uint16_t badgeNo);

/** Escribe la identidad en NVS y la usa. false si no es válida o falla. */
bool provision(uint16_t badgeNo, const uint8_t *key);
/** Borra la identidad de NVS: vuelve al modo sin provisionar (dorsal 0). */
bool clear();

/** Mi clave (KEY_BYTES): la provisionada o la de desarrollo. */
const uint8_t *key();
/** Primeros bytes de SHA-256(K_dev): identifica la clave sin mostrarla. */
uint32_t keyId();
const uint8_t *mac();

// --- Con mi clave -----------------------------------------------------------
/** Firma una estampa (`card`, 64 B): escribe sig. */
void signCard(void *card);
/** Token de mi estampa hacia `to`, con el nonce de su HELLO. */
void token(uint16_t to, uint32_t nonce, uint8_t *out);

// --- Con una clave dada (las mismas de tools/identity.py) -------------------
/** K = HMAC-SHA256(master, mac || badge_no). */
void deriveKey(const void *master, size_t masterLength, const uint8_t *mac,
               uint16_t badgeNo, uint8_t *out);
/** La clave de desarrollo que tendría este badge con el dorsal `badgeNo`. */
void devKey(uint16_t badgeNo, uint8_t *out);
void cardSig(const uint8_t *key, const void *card, uint8_t *sig);
void tokenWith(const uint8_t *key, uint16_t from, uint16_t to, uint32_t nonce,
               uint8_t *out);
/** Tag del QR del álbum: `bitmap` de cfg::album::BITMAP_BYTES, `out` de
 * TOKEN_BYTES. */
void albumTag(const uint8_t *key, uint16_t badgeNo, const uint8_t *bitmap,
              uint8_t *out);
/** Comparan en tiempo constante. */
bool verifyCard(const uint8_t *key, const void *card);
bool verifyToken(const uint8_t *key, uint16_t from, uint16_t to, uint32_t nonce,
                 const uint8_t *tok);

/**
 * Autoprueba: vector de RFC 4231 (HMAC-SHA256), firma y token propios
 * verificados, y una estampa y un token alterados rechazados.
 */
bool selfTest();

} // namespace identity
