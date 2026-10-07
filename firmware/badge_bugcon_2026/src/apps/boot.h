/**
 * @file boot.h
 * @brief Pantalla de arranque (F2.6): la copa y el nombre del evento, fijos,
 * mientras los LEDs hacen la ola de estadio.
 *
 * La animación es solo de LEDs: en la e-paper la pantalla se dibuja una vez.
 * Se cierra sola tras cfg::ui::BOOT_MS o con cualquier botón, y deja ver la
 * raíz. No está en APPS[]: el .ino la abre con push() al arrancar.
 */
#pragma once

#include "../ui/app_manager.h"

namespace boot {
extern const app_manager::App APP;
} // namespace boot
