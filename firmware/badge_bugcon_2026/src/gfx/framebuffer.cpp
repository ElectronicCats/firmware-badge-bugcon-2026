/**
 * @file framebuffer.cpp
 * @brief Implementación del framebuffer de 1 bpp.
 */
#include "framebuffer.h"

#include <string.h>

namespace gfx {
namespace {

constexpr char FALLBACK = '?';

// Siguiente punto de código de un texto UTF-8. Las fuentes solo llegan a
// U+00FF, así que las secuencias de 3-4 bytes (y las mal formadas) se
// devuelven como FALLBACK.
uint16_t nextCodepoint(const char *&p) {
  const uint8_t lead = static_cast<uint8_t>(*p++);
  if (lead < 0x80) {
    return lead;
  }
  if ((lead & 0xE0) == 0xC0 && (*p & 0xC0) == 0x80) {
    return ((lead & 0x1F) << 6) | (*p++ & 0x3F);
  }
  while ((*p & 0xC0) == 0x80) { // Salta los bytes de continuación
    ++p;
  }
  return FALLBACK;
}

const Glyph *glyphFor(const Font &font, uint16_t codepoint) {
  if (codepoint >= font.first && codepoint <= font.last &&
      font.glyphs[codepoint - font.first].advance != 0) {
    return &font.glyphs[codepoint - font.first];
  }
  return codepoint == FALLBACK ? nullptr : glyphFor(font, FALLBACK);
}

} // namespace

Framebuffer::Framebuffer(uint8_t *buffer, uint16_t width, uint16_t height,
                         Rotation rotation, bool inverted)
    : buffer_(buffer), physicalWidth_(width), physicalHeight_(height),
      rowBytes_((width + 7) / 8), rotation_(rotation), inverted_(inverted) {}

int16_t Framebuffer::width() const {
  const bool swapped =
      rotation_ == Rotation::R90 || rotation_ == Rotation::R270;
  return swapped ? physicalHeight_ : physicalWidth_;
}

int16_t Framebuffer::height() const {
  const bool swapped =
      rotation_ == Rotation::R90 || rotation_ == Rotation::R270;
  return swapped ? physicalWidth_ : physicalHeight_;
}

bool Framebuffer::locate(int16_t x, int16_t y, size_t &index,
                         uint8_t &mask) const {
  int px = x;
  int py = y;
  switch (rotation_) {
  case Rotation::R0:
    break;
  case Rotation::R90: // El origen lógico queda arriba a la derecha
    px = physicalWidth_ - 1 - y;
    py = x;
    break;
  case Rotation::R180:
    px = physicalWidth_ - 1 - x;
    py = physicalHeight_ - 1 - y;
    break;
  case Rotation::R270: // El origen lógico queda abajo a la izquierda
    px = y;
    py = physicalHeight_ - 1 - x;
    break;
  }
  if (px < 0 || py < 0 || px >= physicalWidth_ || py >= physicalHeight_) {
    return false;
  }
  index = py * rowBytes_ + px / 8;
  mask = 0x80 >> (px % 8);
  return true;
}

void Framebuffer::fill(Color color) {
  if (color == Color::Invert) {
    for (size_t i = 0; i < size(); ++i) {
      buffer_[i] ^= 0xFF;
    }
    return;
  }
  const bool white = (color == Color::White) != inverted_;
  memset(buffer_, white ? 0xFF : 0x00, size());
}

void Framebuffer::setPixel(int16_t x, int16_t y, Color color) {
  size_t index;
  uint8_t mask;
  if (!locate(x, y, index, mask)) {
    return;
  }
  if (color == Color::Invert) {
    buffer_[index] ^= mask;
  } else if ((color == Color::White) != inverted_) {
    buffer_[index] |= mask;
  } else {
    buffer_[index] &= ~mask;
  }
}

bool Framebuffer::getPixel(int16_t x, int16_t y) const {
  size_t index;
  uint8_t mask;
  if (!locate(x, y, index, mask)) {
    return false;
  }
  return ((buffer_[index] & mask) != 0) != inverted_;
}

void Framebuffer::drawHLine(int16_t x, int16_t y, int16_t length, Color color) {
  for (int16_t i = 0; i < length; ++i) {
    setPixel(x + i, y, color);
  }
}

void Framebuffer::drawVLine(int16_t x, int16_t y, int16_t length, Color color) {
  for (int16_t i = 0; i < length; ++i) {
    setPixel(x, y + i, color);
  }
}

void Framebuffer::drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                           Color color) {
  // Bresenham: cada píxel se pinta una sola vez (importa con Color::Invert).
  const int dx = x1 > x0 ? x1 - x0 : x0 - x1;
  const int dy = y1 > y0 ? y0 - y1 : y1 - y0; // Negativo
  const int sx = x0 < x1 ? 1 : -1;
  const int sy = y0 < y1 ? 1 : -1;
  int error = dx + dy;
  while (true) {
    setPixel(x0, y0, color);
    if (x0 == x1 && y0 == y1) {
      return;
    }
    const int twice = 2 * error;
    if (twice >= dy) {
      error += dy;
      x0 += sx;
    }
    if (twice <= dx) {
      error += dx;
      y0 += sy;
    }
  }
}

void Framebuffer::drawRect(int16_t x, int16_t y, int16_t w, int16_t h,
                           Color color) {
  if (w <= 0 || h <= 0) {
    return;
  }
  // Las esquinas se pintan una sola vez (importa con Color::Invert).
  drawHLine(x, y, w, color);
  if (h > 1) {
    drawHLine(x, y + h - 1, w, color);
  }
  drawVLine(x, y + 1, h - 2, color);
  if (w > 1) {
    drawVLine(x + w - 1, y + 1, h - 2, color);
  }
}

void Framebuffer::fillRect(int16_t x, int16_t y, int16_t w, int16_t h,
                           Color color) {
  for (int16_t row = 0; row < h; ++row) {
    drawHLine(x, y + row, w, color);
  }
}

void Framebuffer::drawBitmap(int16_t x, int16_t y, const uint8_t *bits,
                             int16_t w, int16_t h, Color color) {
  const int16_t stride = (w + 7) / 8;
  for (int16_t row = 0; row < h; ++row) {
    for (int16_t col = 0; col < w; ++col) {
      if (bits[row * stride + col / 8] & (0x80 >> (col % 8))) {
        setPixel(x + col, y + row, color);
      }
    }
  }
}

int16_t Framebuffer::drawText(int16_t x, int16_t y, const char *text,
                              const Font &font, Color color) {
  int16_t cursor = x;
  while (*text != '\0') {
    const uint16_t codepoint = nextCodepoint(text);
    if (codepoint == '\n') {
      cursor = x;
      y += font.lineHeight;
      continue;
    }
    const Glyph *glyph = glyphFor(font, codepoint);
    if (glyph == nullptr) {
      continue;
    }
    drawBitmap(cursor + glyph->xOffset, y + font.ascent + glyph->yOffset,
               font.bitmap + glyph->offset, glyph->width, glyph->height, color);
    cursor += glyph->advance;
  }
  return cursor;
}

int16_t Framebuffer::textWidth(const char *text, const Font &font) {
  int16_t widest = 0;
  int16_t line = 0;
  while (*text != '\0') {
    const uint16_t codepoint = nextCodepoint(text);
    if (codepoint == '\n') {
      line = 0;
      continue;
    }
    const Glyph *glyph = glyphFor(font, codepoint);
    line += glyph != nullptr ? glyph->advance : 0;
    widest = line > widest ? line : widest;
  }
  return widest;
}

} // namespace gfx
