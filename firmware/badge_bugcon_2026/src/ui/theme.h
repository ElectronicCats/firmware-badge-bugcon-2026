/**
 * @file theme.h
 * @brief Tema "SE-retro" (F2.6): fuente, iconos de 1 bpp y las barras de
 * título y de teclas que comparten todas las apps.
 *
 * Diseñado para la e-paper aunque hoy se pruebe en la OLED:
 *  - Tinta negra sobre blanco. La OLED invierte al dibujar (app_manager).
 *  - Sin animaciones en pantalla: en la e-paper cada cuadro es un refresco
 *    parcial de cientos de ms. El movimiento lo ponen los LEDs (led_fx).
 *  - Pocas zonas negras grandes que cambien entre cuadros (dejan fantasma con
 *    el refresco parcial): la selección es una celda en negativo, no una
 *    pantalla invertida.
 *  - Los tamaños salen del área que recibe cada app, no de la pantalla: el
 *    mismo código sirve en la OLED (128×64) y en el panel de D-03.
 *
 * Es estilo, no lógica: las apps deciden qué dibujar y dónde.
 */
#pragma once

#include <stdint.h>

#include "../gfx/framebuffer.h"
#include "app_manager.h"

namespace theme {

/** Fuente del texto y de las barras: FONT_6X12 (12 px, F2.3). */
extern const gfx::Font &FONT;

/**
 * La fuente más grande (negritas de 32 a 16 px) con la que `text` (una o más
 * líneas separadas por '\n') cabe en maxW × maxH; si ninguna cabe, FONT. Para
 * el nickname del gafete, marcadores y cifras grandes.
 */
const gfx::Font &fitFont(const char *text, int16_t maxW, int16_t maxH);

/**
 * Texto grande centrado en `box` con fitFont(); en dos renglones (cortando en
 * el espacio más cercano a la mitad) solo si así cabe una fuente mayor. Para
 * el nickname del gafete y de las estampas del álbum.
 */
void drawBigText(gfx::Framebuffer &fb, const app_manager::Area &box,
                 const char *text);

// --- Iconos ------------------------------------------------------------------
constexpr int16_t ICON_SIZE = 16;

/**
 * Icono de 16×16: una fila por uint16_t, bit 15 = columna izquierda y
 * 1 = tinta, para que el arte se lea en el código (src/ui/icons.cpp).
 */
struct Icon {
  uint16_t rows[ICON_SIZE];
};

// Secciones del menú principal.
extern const Icon ICON_CARD;       // Mi Estampa
extern const Icon ICON_ALBUM;      // Álbum
extern const Icon ICON_IR;         // Infrarrojo
extern const Icon ICON_GAMES;      // Juegos (balón)
extern const Icon ICON_TOOLS;      // Herramientas
extern const Icon ICON_CHALLENGES; // Retos (candado)
extern const Icon ICON_SETTINGS;   // Ajustes
extern const Icon ICON_AGENDA;     // Agenda
extern const Icon ICON_ABOUT;      // Acerca de
// Otros.
extern const Icon ICON_TROPHY;   // Copa: pantalla de arranque
extern const Icon ICON_ENVELOPE; // Estampa recibida por IR

/** Dibuja el icono con cada píxel como un cuadro de scale×scale. */
void drawIcon(gfx::Framebuffer &fb, int16_t x, int16_t y, const Icon &icon,
              int16_t scale, gfx::Color color);

// --- Texto y barras ----------------------------------------------------------
/** Texto centrado en el ancho de `area`, con su parte superior en y. */
void drawCentered(gfx::Framebuffer &fb, const app_manager::Area &area,
                  int16_t y, const char *text,
                  gfx::Color color = gfx::Color::Black,
                  const gfx::Font &font = FONT);

/**
 * Título centrado con una línea debajo, del alto de la barra de estado
 * (cfg::ui::BAR_HEIGHT). Devuelve el área que queda debajo.
 */
app_manager::Area drawTitle(gfx::Framebuffer &fb, const app_manager::Area &area,
                            const char *title);

/**
 * Barra de teclas al pie, como las softkeys de los teléfonos SE: lo que hace
 * A a la izquierda y lo que hace B a la derecha (nullptr = nada). Devuelve el
 * área que queda arriba.
 */
app_manager::Area drawSoftkeys(gfx::Framebuffer &fb,
                               const app_manager::Area &area, const char *a,
                               const char *b);

} // namespace theme
