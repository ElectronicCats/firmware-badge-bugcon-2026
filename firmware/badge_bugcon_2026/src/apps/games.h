/**
 * @file games.h
 * @brief La sección "Juegos" del menú: lista de los juegos.
 *
 * Penales contra la CPU (apps/penalty) y Copa BugCon (apps/cup).
 * Cada juego es su propia app y se abre por nombre.
 */
#pragma once

#include "../ui/app_manager.h"

namespace games {

extern const app_manager::App APP; // "games"

} // namespace games
