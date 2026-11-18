/**
 * @file theme.h
 * @brief Tema "SE-retro": fuente, iconos de 1 bpp y las barras de
 * título y de teclas que comparten todas las apps.
 *
 * Diseñado para la e-paper:
 *  - Tinta negra sobre blanco.
 *  - Sin animaciones en pantalla: en la e-paper cada cuadro es un refresco
 *    parcial de cientos de ms. El movimiento lo ponen los LEDs (led_fx).
 *  - Pocas zonas negras grandes que cambien entre cuadros (dejan fantasma con
 *    el refresco parcial): la selección es una celda en negativo, no una
 *    pantalla invertida.
 *  - Los tamaños salen del área que recibe cada app, no de la pantalla: el
 *    mismo código sirve en el panel de 200×200 y en otros tamaños.
 *
 * Es estilo, no lógica: las apps deciden qué dibujar y dónde.
 */
#pragma once

#include <stdint.h>

#include "../gfx/framebuffer.h"
#include "app_manager.h"

namespace theme {

/** Fuente del texto y de las barras: FONT_6X12 (12 px). */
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
 * 1 = tinta, para que el arte se lea en el código (src/ui/icons.cpp, generado
 * por tools/img2bitmap.py desde firmware/art/icons/).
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

// --- Sprites ----------------------------------------------------------
/**
 * Dibujo de 1 bpp en el formato de Framebuffer::drawBitmap: `ink` se pinta de
 * negro y `paper` (o nada si es nullptr) de blanco, así el sprite tapa lo que
 * tiene debajo (la red de la portería, el portero) sin invertirlo. Generado
 * por tools/img2bitmap.py desde firmware/art/ (src/ui/icons.cpp).
 */
struct Sprite {
  int16_t w;
  int16_t h;
  const uint8_t *ink;
  const uint8_t *paper;
};

extern const Sprite SPRITE_BALL;             // Balón en el punto de penal
extern const Sprite SPRITE_BALL_FAR;         // Balón lejos (en el aire, cancha)
extern const Sprite SPRITE_KEEPER;           // Portero de frente
extern const Sprite SPRITE_KEEPER_DIVE_LEFT; // Lanzado, cabeza a la izquierda
extern const Sprite SPRITE_KEEPER_DIVE_RIGHT; // El mismo en espejo
extern const Sprite SPRITE_PITCH;             // Cancha vista desde arriba
extern const Sprite SPRITE_DOLL;     // Muñeco del futbolito desde arriba (tuyo)
extern const Sprite SPRITE_DOLL_CPU; // El mismo en blanco (de la CPU)
extern const Sprite SPRITE_LOGO;     // Logo de Electronic Cats (Acerca de)

/** Sprite centrado en (cx, cy): primero el papel, luego la tinta. */
void drawSprite(gfx::Framebuffer &fb, int16_t cx, int16_t cy,
                const Sprite &sprite);

// Logos de las villas (tools/villa_logos.py): cabe en LOGO_BIG o LOGO_SHIELD
// por lado, sin deformar. Los usa teamLogo().
extern const Sprite SPRITE_VILLA_HARDWARE_96, SPRITE_VILLA_HARDWARE_24,
    SPRITE_VILLA_RF_96, SPRITE_VILLA_RF_24, SPRITE_VILLA_ROOKIE_96,
    SPRITE_VILLA_ROOKIE_24, SPRITE_VILLA_OT_96, SPRITE_VILLA_OT_24,
    SPRITE_VILLA_PAYMENTS_96, SPRITE_VILLA_PAYMENTS_24,
    SPRITE_VILLA_BUGBOUNTY_96, SPRITE_VILLA_BUGBOUNTY_24, SPRITE_VILLA_WOSEC_96,
    SPRITE_VILLA_WOSEC_24, SPRITE_VILLA_APT_96, SPRITE_VILLA_APT_24,
    SPRITE_VILLA_NACIONHACKER_96, SPRITE_VILLA_NACIONHACKER_24,
    SPRITE_VILLA_LIVEHACKING_96, SPRITE_VILLA_LIVEHACKING_24;

constexpr int16_t LOGO_BIG = 96;    // Luces y el selector de villa
constexpr int16_t LOGO_SHIELD = 24; // Escudo de la estampa

/**
 * Logo de la villa `team` (índice de card::teamName()) de LOGO_BIG o, con
 * `shield`, de LOGO_SHIELD. nullptr si esa villa no tiene logo de ese tamaño
 * o es card::NONE: la pantalla deja solo el nombre en texto.
 */
const Sprite *teamLogo(uint8_t team, bool shield = false);

/**
 * Avatar de 96×96 (cfg::card::AVATAR_*, 1 = blanco) con el logo LOGO_BIG de
 * la villa `team` centrado sobre blanco: el de un maestro de villa, en su
 * gafete y el que manda por IR. false si esa villa no tiene logo.
 */
bool villaAvatar(uint8_t team, uint8_t *out);

// --- Texto y barras ----------------------------------------------------------
/** Texto centrado en el ancho de `area`, con su parte superior en y. */
void drawCentered(gfx::Framebuffer &fb, const app_manager::Area &area,
                  int16_t y, const char *text,
                  gfx::Color color = gfx::Color::Black,
                  const gfx::Font &font = FONT);

/** Alto de la barra de drawTitle() con ese escudo (nullptr = sin escudo). */
int16_t titleHeight(const Sprite *shield = nullptr);

/**
 * Título centrado con una línea debajo, del alto de la barra de estado
 * (cfg::ui::BAR_HEIGHT). Con `shield` (un teamLogo(team, true)) lo dibuja a la
 * izquierda del texto y la barra crece lo que haga falta. Devuelve el área que
 * queda debajo.
 */
app_manager::Area drawTitle(gfx::Framebuffer &fb, const app_manager::Area &area,
                            const char *title, const Sprite *shield = nullptr);

/**
 * Barra de teclas al pie, como las softkeys de los teléfonos SE: lo que hace
 * A a la izquierda y lo que hace B a la derecha (nullptr = nada), cada uno
 * junto al glifo de su botón (la letra en negativo). Devuelve el área que
 * queda arriba.
 */
app_manager::Area drawSoftkeys(gfx::Framebuffer &fb,
                               const app_manager::Area &area, const char *a,
                               const char *b);

/**
 * Pista de la tecla →: una flecha y `text`, centrados en el ancho de `area`
 * con su parte superior en y (un renglón de FONT).
 */
void drawHint(gfx::Framebuffer &fb, const app_manager::Area &area, int16_t y,
              const char *text);

/**
 * Los dos renglones del pie de `area`, arriba de las teclas: el resultado de
 * la última acción (`message`) y abajo la pista (`hint`; con `arrow`, la de la
 * tecla →, con drawHint). Un '\n' en `message` pone su 2.ª parte (qué hacer)
 * en lugar de la pista. nullptr o "" = renglón en blanco. Devuelve el área de
 * arriba.
 */
app_manager::Area drawFooter(gfx::Framebuffer &fb,
                             const app_manager::Area &area, const char *message,
                             const char *hint, bool arrow = false);

/**
 * Recorta `text` (UTF-8, en un búfer de `size` bytes) para que mida a lo más
 * maxW px en `font`; si hubo que cortar, termina en "...".
 */
void clip(char *text, size_t size, int16_t maxW, const gfx::Font &font);

// --- Listas ------------------------------------------------------------------
/**
 * Texto de un renglón: devuelve el de la izquierda y puede escribir en
 * `right` (LIST_RIGHT bytes, vacío al llamar) el de la derecha.
 */
constexpr size_t LIST_RIGHT = 24;
using ListLabel = const char *(*)(size_t i, char *right);

/**
 * Lista con desplazamiento en `body`: renglones de cfg::ui::LIST_ROW_H, el
 * elegido en negativo, texto de la izquierda recortado con clip() si se
 * encima con el de la derecha y, solo si no caben todos, una barra de
 * desplazamiento de cfg::ui::SCROLLBAR_W en el borde derecho. `top` (primer
 * renglón visible) es de la app y se ajusta aquí para que se vea `selected`.
 * Devuelve el área debajo de los renglones que caben.
 */
app_manager::Area drawList(gfx::Framebuffer &fb, const app_manager::Area &body,
                           size_t count, size_t selected, size_t &top,
                           ListLabel label);

/**
 * ↑/↓ presionados mueven `selected` con vuelta (de la última a la primera);
 * sostenidos, completan una página de la última lista dibujada, sin vuelta.
 * Piden un cuadro si la selección cambió. false si el evento no era ↑/↓
 * presionado o sostenido.
 */
bool listEvent(const Event &event, size_t count, size_t &selected);

} // namespace theme
