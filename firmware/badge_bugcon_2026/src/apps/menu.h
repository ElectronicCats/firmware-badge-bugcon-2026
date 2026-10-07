/**
 * @file menu.h
 * @brief Menú principal "SE-retro" (F2.6): cuadrícula 3×3 con un icono por
 * sección y el título de la elegida arriba.
 *
 * El D-pad mueve la selección (con vuelta), A abre la app de la sección por
 * su nombre; si todavía no está en APPS[], abre una pantalla "Próximamente".
 * B regresa (lo hace app_manager).
 */
#pragma once

#include "../ui/app_manager.h"

namespace menu {
extern const app_manager::App APP;
} // namespace menu
