/**
 * @file menu.h
 * @brief Menú principal: lista provisional con las 9 secciones de F2.6 (la
 * cuadrícula 3×3 con iconos llega con ui/theme).
 *
 * Arriba/abajo eligen, A abre la app de la sección por su nombre; si todavía
 * no está en APPS[], abre una pantalla "Próximamente". B regresa (lo hace
 * app_manager).
 */
#pragma once

#include "../ui/app_manager.h"

namespace menu {
extern const app_manager::App APP;
} // namespace menu
