/**
 * @file font.h
 * @brief Formato de las fuentes bitmap de 1 bpp (generadas por
 * tools/fontgen.py).
 *
 * Cada glifo es un bitmap con filas alineadas a byte, MSB primero y
 * 1 = tinta (el mismo formato que Framebuffer::drawBitmap). Las fuentes cubren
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

// Fuentes disponibles (src/gfx/fonts/). Provisionales hasta F2.3.
extern const Font FONT_6X10;

} // namespace gfx
