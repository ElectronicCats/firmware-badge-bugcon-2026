/**
 * @file font.h
 * @brief Formato de las fuentes bitmap de 1 bpp (generadas por
 * tools/fontgen.py).
 *
 * Cada glifo es un bitmap con filas alineadas a byte, MSB primero y
 * 1 = tinta (el mismo formato que Framebuffer::drawBitmap), recortado a su
 * tinta en las fuentes que vienen de celdas fijas (PSF). Las fuentes cubren
 * Latin-1 (U+0020–U+00FF): el texto se escribe en UTF-8 y los caracteres
 * fuera de la fuente se dibujan como '?'.
 */
#pragma once

#include <stdint.h>

namespace gfx {

struct Glyph {
  uint16_t offset; // Inicio en Font::bitmap
  uint8_t width;   // Ancho del bitmap en px
  uint8_t height;  // Alto del bitmap en px
  int8_t xOffset;  // Del cursor a la columna izquierda del bitmap
  int8_t yOffset;  // De la línea base a la fila superior (negativo = arriba)
  uint8_t advance; // Avance del cursor; 0 = la fuente no tiene este glifo
};

struct Font {
  const uint8_t *bitmap;
  const Glyph *glyphs; // Uno por punto de código, de first a last
  uint16_t first;
  uint16_t last;
  uint8_t lineHeight; // Distancia entre líneas
  uint8_t ascent;     // De la parte superior de la línea a la línea base
};

// Fuentes disponibles (src/gfx/fonts/, `tools/fontgen.py --all`): ancho × alto
// de la celda; B = negrita. Las que nadie usa no ocupan flash (el enlazador
// las descarta). Licencias en src/gfx/fonts/LICENSE-OFL.txt.
extern const Font FONT_5X8;    // 8 px, misc-fixed (dominio público)
extern const Font FONT_6X10;   // 10 px, misc-fixed (dominio público)
extern const Font FONT_6X12;   // 12 px, Terminus Font (OFL 1.1)
extern const Font FONT_8X16B;  // 16 px, Terminus Font Bold (OFL 1.1)
extern const Font FONT_10X20B; // 20 px, Terminus Font Bold (OFL 1.1)
extern const Font FONT_12X24B; // 24 px, Terminus Font Bold (OFL 1.1)
extern const Font FONT_14X28B; // 28 px, Terminus Font Bold (OFL 1.1)
extern const Font FONT_16X32B; // 32 px, Terminus Font Bold (OFL 1.1)

} // namespace gfx
