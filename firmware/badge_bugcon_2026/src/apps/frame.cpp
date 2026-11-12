/**
 * @file frame.cpp
 * @brief Marco con la imagen de un slot.
 */
#include "frame.h"

#include <Arduino.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../services/slots.h"
#include "../utils/log.h"

namespace frame {
namespace {

constexpr const char *TAG = "frame";
constexpr int32_t IMG_W = cfg::slots::WIDTH;
constexpr int32_t IMG_H = cfg::slots::HEIGHT;
constexpr int32_t ROW_BYTES = (IMG_W + 7) / 8;

uint8_t image[cfg::slots::BYTES];
uint8_t requested = slots::NONE; // Lo que pidió el último evento
bool loaded = false;             // false = pantalla en blanco

bool imageWhite(int32_t x, int32_t y) {
  return image[y * ROW_BYTES + x / 8] & (0x80 >> (x % 8));
}

void load() { show(requested); }

void onExit() { slots::setShown(slots::NONE); }

void onShowRequested(const Event &event, void *) {
  requested = event.source;
  const app_manager::App *top = app_manager::at(app_manager::depth() - 1);
  if (top == &APP) {
    load(); // Ya está arriba: solo cambia la imagen
  } else if (strcmp(top->name, "escritorio") != 0) { // Lo muestra su marco
    app_manager::push(APP);
  }
}

} // namespace

const app_manager::App APP = {"frame", false, load,   onExit,
                              nullptr, draw,  nullptr};

bool init() {
  return event_bus::subscribe(EventType::ImageShowRequested, onShowRequested);
}

bool show(uint8_t n) {
  loaded = n != slots::NONE && slots::load(n, image);
  if (n != slots::NONE && !loaded) {
    LOG_W(TAG, "no se pudo leer el slot %u", n);
  }
  slots::setShown(loaded ? n : slots::NONE);
  app_manager::invalidate();
  return loaded;
}

// Dibuja `image` centrada en `area`.
static void drawImage(gfx::Framebuffer &fb, const app_manager::Area &area) {
  // Tamaño en pantalla: 1:1 si cabe; si no, reducida conservando la
  // proporción.
  int32_t w = IMG_W;
  int32_t h = IMG_H;
  if (w > area.w || h > area.h) {
    if (IMG_W * area.h > IMG_H * area.w) {
      w = area.w;
      h = max<int32_t>(1, IMG_H * area.w / IMG_W);
    } else {
      h = area.h;
      w = max<int32_t>(1, IMG_W * area.h / IMG_H);
    }
  }
  const int32_t left = area.x + (area.w - w) / 2;
  const int32_t top = area.y + (area.h - h) / 2;
  for (int32_t y = 0; y < h; ++y) {
    const int32_t y0 = y * IMG_H / h;
    const int32_t y1 = max(y0 + 1, (y + 1) * IMG_H / h);
    for (int32_t x = 0; x < w; ++x) {
      const int32_t x0 = x * IMG_W / w;
      const int32_t x1 = max(x0 + 1, (x + 1) * IMG_W / w);
      int32_t white = 0;
      for (int32_t sy = y0; sy < y1; ++sy) {
        for (int32_t sx = x0; sx < x1; ++sx) {
          white += imageWhite(sx, sy);
        }
      }
      if (2 * white < (x1 - x0) * (y1 - y0)) {
        fb.setPixel(left + x, top + y, gfx::Color::Black);
      }
    }
  }
}

void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  if (loaded) {
    drawImage(fb, area);
  }
}

bool drawSlot(gfx::Framebuffer &fb, const app_manager::Area &area, uint8_t n) {
  if (!slots::load(n, image)) {
    return false;
  }
  drawImage(fb, area);
  loaded = false; // El búfer es compartido: show() lo vuelve a llenar
  return true;
}

} // namespace frame
