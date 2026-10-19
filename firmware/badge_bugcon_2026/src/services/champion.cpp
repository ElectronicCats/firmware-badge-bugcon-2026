/**
 * @file champion.cpp
 * @brief Foto de las estadísticas al cierre del evento (F11.2).
 */
#include "champion.h"

#include <time.h>

#include "../apps/penalty.h" // Excepción de capas: los récords viven ahí
#include "../config/badge_config.h"
#include "../ui/app_manager.h"
#include "../utils/log.h"
#include "album.h"
#include "challenge_engine.h"
#include "specials.h"
#include "storage.h"

namespace champion {
namespace {

constexpr const char *TAG = "campeon";
constexpr const char *FILE_NAME = "campeon.bin";
constexpr uint16_t FILE_VERSION = 1;
// campeon.bin es Stats tal cual: si cambia, subir FILE_VERSION.
static_assert(sizeof(Stats) == 14, "formato de campeon.bin");

Stats stats;
bool taken = false;

} // namespace

bool init() {
  uint16_t version = 0;
  taken = storage::load(FILE_NAME, version, &stats, sizeof(stats)) ==
              static_cast<int32_t>(sizeof(stats)) &&
          version == FILE_VERSION;
  return true;
}

bool generate() {
  Stats next = {};
  next.album = album::collected();
  next.albumTotal = cfg::album::ATTENDEES;
  for (uint8_t i = 0; i < static_cast<uint8_t>(specials::Id::Count); ++i) {
    const auto id = static_cast<specials::Id>(i);
    if (specials::def(id).type == card::SPECIAL) {
      ++next.specialsTotal;
      next.specials += specials::owned(id);
    }
  }
  next.stagesTotal = challenge_engine::count();
  for (size_t i = 0; i < challenge_engine::count(); ++i) {
    next.stages +=
        challenge_engine::state(i) == challenge_engine::State::Solved;
  }
  const penalty_app::Records &rec = penalty_app::records();
  next.played = rec.played;
  next.won = rec.won;
  next.bestSaves = rec.bestSaves;
  next.bestStreak = rec.bestStreak;
  if (!storage::save(FILE_NAME, FILE_VERSION, &next, sizeof(next))) {
    LOG_E(TAG, "no se pudo guardar %s", FILE_NAME);
    return false;
  }
  stats = next;
  taken = true;
  LOG_I(TAG, "foto album=%u/%u especiales=%u/%u retos=%u/%u penales=%u/%u",
        stats.album, stats.albumTotal, stats.specials, stats.specialsTotal,
        stats.stages, stats.stagesTotal, stats.won, stats.played);
  return true;
}

const Stats *get() { return taken ? &stats : nullptr; }

bool clear() {
  taken = false;
  return !storage::exists(FILE_NAME) || storage::remove(FILE_NAME);
}

void update() {
  if (taken || time(nullptr) < cfg::champion::CLOSE_LOCAL) {
    return;
  }
  LOG_I(TAG, "cierre del evento por fecha");
  // Si falla el flash, el siguiente update() lo reintenta.
  if (generate() && app_manager::depth() == 1) {
    app_manager::invalidate(true); // Con otra app arriba, al regresar
  }
}

} // namespace champion
