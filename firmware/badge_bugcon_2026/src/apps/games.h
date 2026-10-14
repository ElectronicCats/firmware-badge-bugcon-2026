/**
 * @file games.h
 * @brief La sección "Juegos" del menú: lista de los juegos (F7).
 *
 * Penales contra la CPU (apps/penalty, F7.2) y Copa BugCon (apps/cup, F7.4).
 * Cada juego es su propia app y se abre por nombre.
 */
#pragma once

#include "../ui/app_manager.h"

namespace games {

extern const app_manager::App APP; // "games"

} // namespace games
