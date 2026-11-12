/**
 * @file frame.h
 * @brief Marco: muestra a pantalla completa una imagen de services/slots
 * (la abren UPLD, SHOW y CLR por USB). B = atrás. Con el modo
 * Escritorio arriba (apps/desk) no se abre: el escritorio muestra la
 * imagen en su vista Marco con show() y draw().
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

/**
 * Carga el slot `n` (slots::NONE = en blanco), lo anota en slots::setShown
 * (el `current` de INFO) y pide redibujar. false si no hay imagen.
 */
bool show(uint8_t n);

/** Dibuja la imagen cargada por show(), centrada en `area`. */
void draw(gfx::Framebuffer &fb, const app_manager::Area &area);

/**
 * Dibuja el slot `n` centrado en `area` sin abrir el marco ni tocar lo que
 * muestra (la imagen de inicio de apps/home). false si no se pudo leer.
 */
bool drawSlot(gfx::Framebuffer &fb, const app_manager::Area &area, uint8_t n);

} // namespace frame
