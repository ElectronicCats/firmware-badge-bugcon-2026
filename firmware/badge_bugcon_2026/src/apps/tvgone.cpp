/**
 * @file tvgone.cpp
 * @brief Aviso, inicio, secuencia y resultado de TV-Gone.
 */
#include "tvgone.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../services/ir_codes.h"
#include "../services/ir_link.h"
#include "../services/storage.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "../utils/log.h"

namespace tvgone {
namespace {

constexpr const char *TAG = "tvgone";

using app_manager::Area;
using buttons::Id;
using gfx::Color;

constexpr const char *FILE_NAME = "tvgone.bin";
constexpr uint16_t FILE_VERSION = 1;

struct Region {
  const char *name;
  uint8_t mask; // Bits de ir_codes::Code::regions
};
const Region REGIONS[] = {
    {"América", ir_codes::AMERICA},
    {"Europa", ir_codes::EUROPE},
    {"Todas", ir_codes::AMERICA | ir_codes::EUROPE},
};
constexpr uint8_t REGION_COUNT = sizeof(REGIONS) / sizeof(REGIONS[0]);

struct Saved {
  uint8_t accepted; // 1 = ya aceptó el aviso
  uint8_t region;   // Índice en REGIONS
};
Saved saved = {0, 0};

enum class Phase : uint8_t { Warn, Ready, Run, Done };
Phase phase = Phase::Ready;

size_t next = 0;    // Siguiente índice de ir_codes::CODES por revisar
uint8_t sent = 0;   // Códigos enviados en esta secuencia
uint8_t total = 0;  // Códigos de la región
bool onAir = false; // Hay un código mandado que no se ha visto terminar
uint32_t gapFrom = 0;
uint32_t startedAt = 0;
uint32_t tookMs = 0;

bool isPress(const Event &event, Id id) {
  return event.type == EventType::ButtonPressed &&
         event.source == static_cast<uint8_t>(id);
}

uint8_t mask() { return REGIONS[saved.region].mask; }

uint8_t countInRegion() {
  uint8_t n = 0;
  for (size_t i = 0; i < ir_codes::COUNT; ++i) {
    n += (ir_codes::CODES[i].regions & mask()) != 0;
  }
  return n;
}

void save() {
  if (!storage::save(FILE_NAME, FILE_VERSION, &saved, sizeof(saved))) {
    LOG_W(TAG, "no se guardó %s", FILE_NAME);
  }
}

void start() {
  next = 0;
  sent = 0;
  total = countInRegion();
  onAir = false;
  startedAt = millis();
  phase = Phase::Run;
  LOG_I(TAG, "inicio region=%s n=%u", REGIONS[saved.region].name, total);
  led_fx::meter(0);
  app_manager::invalidate();
}

void finish(uint32_t now) {
  tookMs = now - startedAt;
  phase = Phase::Done;
  LOG_I(TAG, "fin %u/%u %lu ms", sent, total,
        static_cast<unsigned long>(tookMs));
  led_fx::play(led_fx::Effect::Goal);
  app_manager::invalidate();
}

// Un código a la vez: espera a que acabe el anterior (y su silencio) y a que
// el IR esté libre; sendCode() regresa false si un intercambio lo ocupa.
void tick() {
  if (phase != Phase::Run || ir_link::transmitting()) {
    return;
  }
  const uint32_t now = millis();
  if (onAir) {
    onAir = false;
    gapFrom = now;
  }
  if (sent == total) {
    finish(now);
    return;
  }
  if (sent > 0 && now - gapFrom < cfg::tvgone::CODE_GAP_MS) {
    return;
  }
  while ((ir_codes::CODES[next].regions & mask()) == 0) {
    ++next; // sent < total: hay otro de la región más adelante
  }
  const ir_codes::Code &code = ir_codes::CODES[next];
  if (!ir_link::sendCode(code.durations, code.length, code.carrierHz)) {
    return;
  }
  onAir = true;
  ++next;
  ++sent;
  LOG_I(TAG, "%u/%u %s", sent, total, code.brand);
  led_fx::meter(sent * 255 / total);
  app_manager::invalidate();
}

void onEnter() {
  uint16_t version = 0;
  if (storage::load(FILE_NAME, version, &saved, sizeof(saved)) !=
          static_cast<int32_t>(sizeof(saved)) ||
      saved.region >= REGION_COUNT) {
    saved = {0, 0};
  }
  phase = saved.accepted ? Phase::Ready : Phase::Warn;
}

// B a media secuencia: el código en el aire termina y ya no sale otro.
void onExit() {
  if (phase == Phase::Run) {
    LOG_I(TAG, "cancelado %u/%u", sent, total);
  }
  phase = Phase::Ready;
  led_fx::stop();
}

bool onEvent(const Event &event) {
  switch (phase) {
  case Phase::Warn:
    if (!isPress(event, Id::A)) {
      return false;
    }
    saved.accepted = 1;
    save();
    phase = Phase::Ready;
    break;
  case Phase::Ready:
  case Phase::Done:
    // La región solo se ve (y se cambia) en Ready.
    if (phase == Phase::Ready &&
        (isPress(event, Id::Left) || isPress(event, Id::Right))) {
      const uint8_t step = isPress(event, Id::Left) ? REGION_COUNT - 1 : 1;
      saved.region = (saved.region + step) % REGION_COUNT;
      save();
    } else if (isPress(event, Id::A)) {
      start();
    } else {
      return false;
    }
    break;
  case Phase::Run:
    return false; // B: cancela (onExit)
  }
  app_manager::invalidate();
  return true;
}

void drawWarn(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Uso responsable");
  body = theme::drawSoftkeys(fb, body, "Acepto", "Atrás");
  fb.drawText(
      body.x + 2, body.y + theme::FONT.lineHeight / 2,
      "TV-Gone apaga televisores\ncon el infrarrojo.\n\n"
      "Úsalo solo con televisores\ntuyos o con permiso de su\ndueño.\n\n"
      "No apagues las pantallas\ndel evento.",
      theme::FONT, Color::Black);
}

void drawReady(gfx::Framebuffer &fb, const Area &body) {
  const int16_t row = theme::FONT.lineHeight;
  char text[32];
  snprintf(text, sizeof(text), "< Región: %s >", REGIONS[saved.region].name);
  theme::drawCentered(fb, body, body.y + row, "Apunta la punta de arriba");
  theme::drawCentered(fb, body, body.y + 2 * row, "a la TV, de cerca,");
  theme::drawCentered(fb, body, body.y + 3 * row, "y presiona A.");
  theme::drawCentered(fb, body, body.y + 5 * row, text);
  snprintf(text, sizeof(text), "%u códigos", countInRegion());
  theme::drawCentered(fb, body, body.y + 6 * row, text);
  theme::drawCentered(fb, body, body.y + 8 * row,
                      "Región: dónde se compró la TV.");
  theme::drawCentered(fb, body, body.y + 9 * row, "Si no sabes, elige Todas.");
}

void drawRun(gfx::Framebuffer &fb, const Area &body) {
  const int16_t row = theme::FONT.lineHeight;
  char text[32];
  snprintf(text, sizeof(text), "Enviando %u de %u", sent, total);
  theme::drawCentered(fb, body, body.y + row, text);
  if (sent > 0) {
    const char *brand = ir_codes::CODES[next - 1].brand;
    const gfx::Font &big = theme::fitFont(brand, body.w - 4, 2 * row);
    theme::drawCentered(fb, body, body.y + 3 * row, brand, Color::Black, big);
  }
  const int16_t barW = body.w - 20;
  const int16_t y = body.y + 6 * row;
  fb.drawRect(body.x + 10, y, barW, row, Color::Black);
  fb.fillRect(body.x + 10, y, total ? barW * sent / total : 0, row,
              Color::Black);
  theme::drawCentered(fb, body, y + 2 * row, "Sigue apuntando a la TV");
}

void drawDone(gfx::Framebuffer &fb, const Area &body) {
  const int16_t row = theme::FONT.lineHeight;
  char text[32];
  theme::drawCentered(fb, body, body.y + row, "Listo", Color::Black,
                      theme::fitFont("Listo", body.w, 2 * row));
  snprintf(text, sizeof(text), "%u códigos en %lu.%lu s", sent,
           static_cast<unsigned long>(tookMs / 1000),
           static_cast<unsigned long>(tookMs % 1000 / 100));
  theme::drawCentered(fb, body, body.y + 4 * row, text);
  theme::drawCentered(fb, body, body.y + 6 * row, "¿Sigue prendida?");
  theme::drawCentered(fb, body, body.y + 7 * row, "Acércate y repite.");
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  if (phase == Phase::Warn) {
    drawWarn(fb, area);
    return;
  }
  Area body = theme::drawTitle(fb, area, "TV-Gone");
  const bool running = phase == Phase::Run;
  body = theme::drawSoftkeys(fb, body,
                             running                ? nullptr
                             : phase == Phase::Done ? "Repetir"
                                                    : "Iniciar",
                             running ? "Cancelar" : "Atrás");
  if (running) {
    drawRun(fb, body);
  } else if (phase == Phase::Done) {
    drawDone(fb, body);
  } else {
    drawReady(fb, body);
  }
}

} // namespace

const app_manager::App APP = {"tvgone", false, onEnter, onExit,
                              onEvent,  draw,  tick};

bool reset() {
  return !storage::exists(FILE_NAME) || storage::remove(FILE_NAME);
}

} // namespace tvgone
