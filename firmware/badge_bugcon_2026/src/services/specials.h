/**
 * @file specials.h
 * @brief Estampas especiales: las genera el propio badge (no hay
 * roles ni estaciones) y las pega en su álbum (services/album).
 *
 * - Catálogo: DEFS[] en specials.cpp, una línea por estampa con su tipo
 *   (card::SPECIAL = logro, hito o secreto; card::CHALLENGE = reto), su
 *   número, rareza, nombre (campo nickname) y descripción (campo handle).
 *   (tipo, número) identifica la estampa en el álbum, en ALBM, en la web y
 *   en tools/verify_album.py: una vez repartidos los badges no se renumera.
 * - Quién las da: los hitos de colección los revisa este servicio al
 *   arrancar y con cada cambio del álbum (AlbumChanged); Debut, con el primer
 *   botón (N1). Las demás las da quien detecta el logro con award():
 *   Guante de Oro (penales), los secretos de N2 y los retos de
 *   N3 (services/challenge_engine).
 * - Firma: con mi clave, como mi estampa (identity::signCard). Una especial
 *   no tiene a quién pedirle token: la firma con K_dev es la prueba de que la
 *   generó mi badge, y como la clave es por badge, no sirve en el álbum de
 *   otro. tools/verify_album.py la verifica con la clave del
 *   que exporta. Si cambia mi clave (provisión, `card no` en desarrollo) se
 *   vuelven a firmar las especiales del álbum (al arrancar y con
 *   CardChanged).
 * - Por IR solo llegan estampas de asistente (services/album): una especial
 *   no se puede recibir de otro badge.
 *
 * Cada estampa nueva publica EventType::SpecialAwarded (la UI la anuncia).
 * Va en MODULES[] después de album.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "album.h"
#include "card.h"

namespace specials {

/** Índices de DEFS[] (el número de la estampa está en la tabla). */
enum class Id : uint8_t {
  Debut,         // Primer botón (N1)
  FirstExchange, // Primer intercambio IR
  Collect10,     // 10/400 en el álbum
  Collect50,
  Collect100,
  GoldenGlove, // Penales
  Konami,      // Secretos de N2
  HiddenCommand,
  Morse,
  Stage1, // Cadena de retos N3
  Stage2,
  Stage3,
  VillaTour, // Los 10 maestros de villa (services/villa_tour)
  VillaCtf,  // Reto que abre la gira de villas
  Count
};

struct Def {
  uint8_t type; // card::SPECIAL o card::CHALLENGE
  uint16_t number;
  uint8_t rarity;
  const char *name; // ≤ card::NICK_BYTES de UTF-8 (Latin-1: la fuente)
  const char *text; // ≤ card::HANDLE_BYTES
  bool (*earned)(); // Hito que este servicio revisa solo; nullptr = award()
};

/** Se suscribe a botones, AlbumChanged y CardChanged; re-firma y revisa los
 * hitos con el álbum ya cargado. */
bool init();

const Def &def(Id id);

/** Pega la estampa (firmada) si no la tengo. Added = nueva. */
album::Result award(Id id);

bool owned(Id id);

/**
 * La estampa de catálogo con este tipo y número, firmada con mi clave (lo
 * que award() pega). false si no está en el catálogo.
 */
bool make(uint8_t type, uint16_t number, card::Card &out);

} // namespace specials
