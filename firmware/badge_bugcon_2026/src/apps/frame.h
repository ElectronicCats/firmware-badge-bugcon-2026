/**
 * @file frame.h
 * @brief Marco: muestra a pantalla completa una imagen de services/slots
 * (F2.9: la abren UPLD, SHOW y CLR por USB; F11 la vuelve el marco
 * post-evento). B = atrás.
 *
 * La imagen mide lo que la pantalla de la e-paper y se dibuja 1:1. En una
 * pantalla más chica (la SSD1306 del DevKit) se reduce conservando la
 * proporción: cada píxel es negro si lo es la mayoría de su bloque.
 */
#pragma once

#include "../ui/app_manager.h"

namespace frame {

extern const app_manager::App APP;

/** Se suscribe a ImageShowRequested: abre el marco con esa imagen. */
bool init();

} // namespace frame
