/**
 * @file framebuffer.h
 * @brief Framebuffer de 1 bit por píxel con rotación e inversión al dibujar
 * (F2.2).
 *
 * El búfer usa el formato del keychain y de la RAM de la e-paper: filas
 * completas, MSB primero, 1 = blanco. Se guarda siempre en la orientación
 * física del panel; la rotación y la inversión solo se aplican al dibujar,
 * así que `data()` se envía tal cual a la pantalla (epaper::writeFrame).
 *
 * Es una clase, no un namespace como los periféricos, porque puede haber
 * varios (la e-paper, una escena de prueba, un búfer fuera de pantalla). No
 * reserva memoria: el búfer lo da quien lo crea, de tamaño
 * epaper::frameSize(width, height) = (width + 7) / 8 * height bytes.
 *
 * No depende de Arduino: se puede compilar y probar en la PC.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "font.h"

namespace gfx {

enum class Color : uint8_t { Black, White, Invert };

/** Rotación del dibujo en sentido horario respecto al panel. */
enum class Rotation : uint8_t { R0, R90, R180, R270 };

class Framebuffer {
public:
  /** width y height son los físicos del panel (antes de rotar). */
  Framebuffer(uint8_t *buffer, uint16_t width, uint16_t height,
              Rotation rotation = Rotation::R0, bool inverted = false);

  /** Dimensiones lógicas: las de la pantalla ya rotada. */
  int16_t width() const;
  int16_t height() const;

  void setRotation(Rotation rotation) { rotation_ = rotation; }
  Rotation rotation() const { return rotation_; }
  /** Con inversión, Black y White se intercambian al dibujar. */
  void setInverted(bool inverted) { inverted_ = inverted; }

  /** Búfer en orientación física, listo para la pantalla. */
  const uint8_t *data() const { return buffer_; }
  size_t size() const { return rowBytes_ * physicalHeight_; }
  size_t rowBytes() const { return rowBytes_; }

  void fill(Color color);
  void setPixel(int16_t x, int16_t y, Color color);
  /** true si el píxel es blanco; fuera de la pantalla, false. */
  bool getPixel(int16_t x, int16_t y) const;

  void drawHLine(int16_t x, int16_t y, int16_t length, Color color);
  void drawVLine(int16_t x, int16_t y, int16_t length, Color color);
  void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, Color color);
  void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, Color color);
  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, Color color);

  /**
   * Dibuja un bitmap de 1 bpp (filas alineadas a byte, MSB primero): los
   * bits en 1 se pintan de `color` y los 0 se dejan como están.
   */
  void drawBitmap(int16_t x, int16_t y, const uint8_t *bits, int16_t w,
                  int16_t h, Color color);

  /**
   * Escribe texto UTF-8 con (x, y) en la esquina superior izquierda de la
   * primera línea; '\n' baja una línea y regresa a x. Devuelve la x donde
   * terminó el texto.
   */
  int16_t drawText(int16_t x, int16_t y, const char *text, const Font &font,
                   Color color);

  /** Ancho en px de la línea más larga de `text`. */
  static int16_t textWidth(const char *text, const Font &font);

private:
  // Bit en el búfer físico de un punto lógico; false si queda fuera.
  bool locate(int16_t x, int16_t y, size_t &index, uint8_t &mask) const;

  uint8_t *buffer_;
  uint16_t physicalWidth_;
  uint16_t physicalHeight_;
  size_t rowBytes_;
  Rotation rotation_;
  bool inverted_;
};

} // namespace gfx
