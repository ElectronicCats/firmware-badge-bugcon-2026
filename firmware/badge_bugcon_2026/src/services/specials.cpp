/**
 * @file specials.cpp
 * @brief Catálogo de especiales, hitos de colección y re-firma.
 */
#include "specials.h"

#include <Arduino.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../utils/log.h"
#include "identity.h"
#include "power.h"
#include "villa_tour.h"

namespace specials {
namespace {

constexpr const char *TAG = "specials";

// PROVISIONAL hasta confirmar el catálogo: nombres y textos se pueden cambiar
// (las ya pegadas se quedan como llegaron); tipo y número, no. En el orden de
// Id. El texto dice cómo se gana (sale en el aviso, en el detalle del álbum y
// en web/album), sin jerga: ≤ card::HANDLE_BYTES.
const Def DEFS[] = {
    {card::SPECIAL, 1, card::COMMON, "Debut", "Primer botón", nullptr},
    {card::SPECIAL, 2, card::COMMON, "Primer pase", "Primer intercambio",
     [] { return album::stats().attendees > 0; }},
    {card::SPECIAL, 3, card::COMMON, "Convocado", "10 estampas",
     [] { return album::collected() >= 10; }},
    {card::SPECIAL, 4, card::SILVER, "Titular", "50 estampas",
     [] { return album::collected() >= 50; }},
    {card::SPECIAL, 5, card::GOLD, "Capitán", "100 estampas",
     [] { return album::collected() >= 100; }},
    {card::SPECIAL, 10, card::GOLD, "Guante de Oro", "Récord en penales",
     nullptr},
    {card::SPECIAL, 20, card::SILVER, "Código Konami", "Secreto con flechas",
     nullptr},
    {card::SPECIAL, 21, card::SILVER, "Consola oculta", "Comando de consola",
     nullptr},
    {card::SPECIAL, 22, card::SILVER, "Mensaje Morse", "Badge de cabeza",
     nullptr},
    {card::CHALLENGE, 1, card::GOLD, "La Previa", "Etapa 1 de Retos", nullptr},
    {card::CHALLENGE, 2, card::GOLD, "El Vestidor", "Etapa 2 de Retos",
     nullptr},
    {card::CHALLENGE, 3, card::GOLD, "Tanda final", "Etapa 3 de Retos",
     nullptr},
    // Un maestro de villa no la gana intercambiando con otros maestros.
    {card::SPECIAL, 30, card::GOLD, "Gira de villas", "Visita las 10 villas",
     [] {
       return !villa_tour::isMaster(identity::badgeNo()) &&
              villa_tour::visitedCount() == card::TEAM_COUNT;
     }},
    {card::CHALLENGE, 4, card::GOLD, "Reto de villas", "Reto de la gira",
     nullptr},
};
static_assert(sizeof(DEFS) / sizeof(DEFS[0]) == static_cast<size_t>(Id::Count),
              "una línea de DEFS por Id");
static_assert(sizeof(DEFS) / sizeof(DEFS[0]) <=
                  cfg::album::CAPACITY - cfg::album::ATTENDEES,
              "las especiales caben en el álbum lleno");

card::Card build(const Def &d) {
  card::Card c = {};
  c.version = card::VERSION;
  c.type = d.type;
  c.badgeNo = d.number;
  memcpy(c.nickname, d.name, min(strlen(d.name), card::NICK_BYTES));
  c.team = card::NONE;
  c.position = card::NONE;
  c.rarity = d.rarity;
  memcpy(c.handle, d.text, min(strlen(d.text), card::HANDLE_BYTES));
  identity::signCard(&c);
  return c;
}

// Especiales que no verifican con mi clave actual (la cambió la provisión o
// `card no`): se firman de nuevo. Solo las hay en mi álbum si las puse yo.
void resign() {
  bool changed = false;
  for (size_t i = 0; i < album::specialCount(); ++i) {
    card::Card c = album::specialAt(i)->card;
    if (!identity::verifyCard(identity::key(), &c)) {
      identity::signCard(&c);
      changed |= album::add(c, nullptr, 0, false) == album::Result::Updated;
    }
  }
  if (changed && album::save()) {
    LOG_I(TAG, "especiales firmadas con la clave nueva");
  }
}

void checkMilestones() {
  for (size_t i = 0; i < static_cast<size_t>(Id::Count); ++i) {
    const Id id = static_cast<Id>(i);
    if (DEFS[i].earned != nullptr && !owned(id) && DEFS[i].earned()) {
      award(id);
    }
  }
}

// Los botones de la QA de fábrica no son el primer botón del
// asistente; además el aviso de la especial taparía la QA.
void onButton(const Event &, void *) {
  const uint8_t qa = 1u << static_cast<uint8_t>(power::Hold::Qa);
  if (!owned(Id::Debut) && !(power::holds() & qa)) {
    award(Id::Debut);
  }
}

void onAlbumChanged(const Event &, void *) { checkMilestones(); }
void onCardChanged(const Event &, void *) { resign(); }

} // namespace

bool init() {
  const bool subscribed =
      event_bus::subscribe(EventType::ButtonPressed, onButton) &&
      event_bus::subscribe(EventType::AlbumChanged, onAlbumChanged) &&
      event_bus::subscribe(EventType::CardChanged, onCardChanged);
  resign();
  checkMilestones(); // Álbumes de versiones anteriores del firmware
  return subscribed;
}

const Def &def(Id id) { return DEFS[static_cast<size_t>(id)]; }

album::Result award(Id id) {
  const Def &d = def(id);
  if (owned(id)) {
    return album::Result::Duplicate;
  }
  const album::Result result = album::add(build(d), nullptr, 0);
  LOG_I(TAG, "%s: %s", d.name, album::resultName(result));
  if (result == album::Result::Added) {
    event_bus::publish(EventType::SpecialAwarded, d.type, d.number);
  }
  return result;
}

bool owned(Id id) {
  const Def &d = def(id);
  return album::find(d.type, d.number) != nullptr;
}

bool make(uint8_t type, uint16_t number, card::Card &out) {
  for (const Def &d : DEFS) {
    if (d.type == type && d.number == number) {
      out = build(d);
      return true;
    }
  }
  return false;
}

} // namespace specials
