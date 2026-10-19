/**
 * @file remote.cpp
 * @brief Lista de botones, captura y repetición del control remoto universal.
 */
#include "remote.h"

#include <Arduino.h>

#include "../config/badge_config.h"
#include "../peripherals/ir_receiver.h"
#include "../services/ir_link.h"
#include "../services/ir_protocol.h"
#include "../services/storage.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "../utils/log.h"

namespace remote {
namespace {

constexpr const char *TAG = "remote";

using app_manager::Area;
using buttons::Id;
using gfx::Color;

constexpr uint16_t FILE_VERSION = 1;
constexpr uint8_t COUNT = cfg::remote::BUTTONS;

// Un solo búfer para aprender y para repetir: ir_transmitter::send() copia
// los tiempos al RMT, así que queda libre en cuanto sendCode() regresa.
uint16_t durations[cfg::remote::MAX_DURATIONS];
size_t length = 0;  // Tiempos capturados
uint8_t frames = 0; // Tramas capturadas
uint32_t lastUs = 0;
uint32_t lastMs = 0;
uint32_t learnAt = 0;

const char *names[COUNT] = {}; // Protocolo de cada botón; nullptr = vacío
uint8_t selected = 0;
bool aDown = false; // A se presionó en esta pantalla (no al abrirla)
bool learning = false;
char message[32] = "";
ir_link::Observer previous = nullptr; // La QA (y detrás, la consola)

void fileName(uint8_t button, char *out, size_t size) {
  snprintf(out, size, "remote%u.bin", button);
}

bool isPress(const Event &event, Id id) {
  return event.type == EventType::ButtonPressed &&
         event.source == static_cast<uint8_t>(id);
}

bool is(const Event &event, EventType type, Id id) {
  return event.type == type && event.source == static_cast<uint8_t>(id);
}

void say(const char *text, uint8_t button, const char *protocol) {
  snprintf(message, sizeof(message), "%s %u: %s", text, button + 1, protocol);
  app_manager::invalidate();
}

void startLearning() {
  learning = true;
  length = 0;
  frames = 0;
  learnAt = millis();
  LOG_I(TAG, "aprender %u", selected);
  led_fx::play(led_fx::Effect::Radar);
  app_manager::invalidate();
}

void stopLearning(const char *text, led_fx::Effect effect) {
  learning = false;
  strlcpy(message, text, sizeof(message));
  if (effect == led_fx::Effect::None) {
    led_fx::stop();
  } else {
    led_fx::play(effect);
  }
  app_manager::invalidate();
}

void finishLearning() {
  char name[16];
  fileName(selected, name, sizeof(name));
  if (!storage::save(name, FILE_VERSION, durations,
                     length * sizeof(durations[0]))) {
    LOG_W(TAG, "no se guardó %s", name);
    stopLearning("No se pudo guardar", led_fx::Effect::Error);
    return;
  }
  names[selected] = ir_protocol::recognize(durations, length).name;
  LOG_I(TAG, "aprendido %u %s n=%u tramas=%u", selected, names[selected],
        static_cast<unsigned>(length), frames);
  stopLearning("", led_fx::Effect::Goal);
  say("Aprendido", selected, names[selected]);
}

// Llega en el despacho de eventos (ir_link), antes que tick().
void onIrFrame(const uint16_t *d, size_t n, ir_frame::Status status,
               const ir_frame::Frame &frame) {
  if (previous != nullptr) {
    previous(d, n, status, frame);
  }
  // Una trama BugBeam íntegra es de otro badge. Las de Panasonic y RC6 tienen
  // la forma de BugBeam con el CRC o el largo mal: esas sí se aprenden.
  if (!learning || status == ir_frame::Status::Ok ||
      status == ir_frame::Status::BadVersion ||
      frames >= cfg::remote::MAX_FRAMES) {
    return;
  }
  n -= n % 2 == 0; // Termina en marca (un desborde del RX la puede cortar)
  if (frames == 0 && n < cfg::remote::MIN_DURATIONS) {
    return;
  }
  const uint32_t endUs = ir_receiver::lastFrameEndUs();
  uint32_t airUs = 0;
  for (size_t i = 0; i < n; ++i) {
    airUs += d[i];
  }
  if (length + (frames > 0) + n > cfg::remote::MAX_DURATIONS) {
    frames = cfg::remote::MAX_FRAMES; // Lo que ya cabe es la pulsación
    if (length == 0) {
      stopLearning("Código muy largo", led_fx::Effect::Error);
    }
    return;
  }
  if (frames > 0) {
    // Del fin de la trama anterior al inicio de esta. Se recorta a 65.5 ms
    // (uint16_t) como en services/ir_codes: la TV lo toma igual como botón
    // sostenido.
    const int32_t gapUs = static_cast<int32_t>(endUs - lastUs - airUs);
    durations[length++] = static_cast<uint16_t>(
        constrain(gapUs, static_cast<int32_t>(cfg::ir::FRAME_GAP_US), 0xFFFF));
  }
  for (size_t i = 0; i < n; ++i) {
    const int32_t trim =
        i % 2 == 0 ? -cfg::remote::MARK_TRIM_US : cfg::remote::MARK_TRIM_US;
    durations[length++] =
        static_cast<uint16_t>(constrain(d[i] + trim, 1, 0xFFFF));
  }
  ++frames;
  lastUs = endUs;
  lastMs = millis();
}

void tick() {
  // Uso diario (F11.3): como un control de verdad, se queda abierto hasta B;
  // con la app arriba no hay deep sleep, solo light sleep.
  app_manager::holdOpen();
  if (!learning) {
    return;
  }
  const uint32_t now = millis();
  if (frames > 0 && (frames >= cfg::remote::MAX_FRAMES ||
                     now - lastMs >= cfg::remote::END_MS)) {
    finishLearning();
  } else if (frames == 0 && now - learnAt >= cfg::remote::LEARN_MS) {
    LOG_I(TAG, "sin código %u", selected);
    stopLearning("No llegó ningún código", led_fx::Effect::Error);
  }
}

void onEnter() {
  for (uint8_t i = 0; i < COUNT; ++i) {
    const size_t n = load(i, durations);
    names[i] = n > 0 ? ir_protocol::recognize(durations, n).name : nullptr;
  }
  message[0] = '\0';
  aDown = false;
  learning = false;
}

void onExit() {
  if (learning) {
    learning = false;
    led_fx::stop();
  }
}

bool onEvent(const Event &event) {
  if (learning) {
    if (!isPress(event, Id::B)) {
      return event.source == static_cast<uint8_t>(Id::A);
    }
    LOG_I(TAG, "cancelado %u", selected);
    stopLearning("Cancelado", led_fx::Effect::None);
    return true;
  }
  if (isPress(event, Id::Up) || isPress(event, Id::Down)) {
    selected = (selected + (isPress(event, Id::Up) ? COUNT - 1 : 1)) % COUNT;
    message[0] = '\0';
    app_manager::invalidate();
  } else if (isPress(event, Id::A)) {
    aDown = true;
  } else if (is(event, EventType::ButtonLongPress, Id::A) && aDown) {
    aDown = false;
    startLearning();
  } else if (is(event, EventType::ButtonReleased, Id::A) && aDown) {
    aDown = false;
    if (names[selected] == nullptr) {
      startLearning();
    } else if (send(selected)) {
      say("Enviado", selected, names[selected]);
    } else {
      strlcpy(message, "IR ocupado", sizeof(message));
      app_manager::invalidate();
    }
  } else {
    return event.source == static_cast<uint8_t>(Id::A);
  }
  return true;
}

void drawLearn(gfx::Framebuffer &fb, const Area &area) {
  char title[24];
  snprintf(title, sizeof(title), "Aprender botón %u", selected + 1);
  Area body = theme::drawTitle(fb, area, title);
  body = theme::drawSoftkeys(fb, body, nullptr, "Cancelar");
  fb.drawText(body.x + 2, body.y + theme::FONT.lineHeight,
              "Apunta el control al\nbadge, de cerca, y\npresiona el botón "
              "que\nquieres copiar.\n\nB cancela.",
              theme::FONT, Color::Black);
}

void drawList(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Control remoto");
  body = theme::drawSoftkeys(fb, body, names[selected] ? "Enviar" : "Aprender",
                             "Atrás");
  const int16_t line = theme::FONT.lineHeight;
  const int16_t row = line + 3;
  char text[24];
  for (uint8_t i = 0; i < COUNT; ++i) {
    const int16_t y = body.y + i * row;
    Color ink = Color::Black;
    if (i == selected) {
      fb.fillRect(body.x, y, body.w, row, Color::Black);
      ink = Color::White;
    }
    snprintf(text, sizeof(text), "%u  %s", i + 1,
             names[i] ? names[i] : "(vacío)");
    fb.drawText(body.x + 4, y + (row - line) / 2, text, theme::FONT, ink);
  }
  const int16_t y = body.y + COUNT * row + line / 2;
  theme::drawCentered(fb, body, y, message);
  theme::drawCentered(fb, body, y + line, "A sostenido: aprender");
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  if (learning) {
    drawLearn(fb, area);
  } else {
    drawList(fb, area);
  }
}

} // namespace

const app_manager::App APP = {"remote", false, onEnter, onExit,
                              onEvent,  draw,  tick};

void init() {
  previous = ir_link::observer();
  ir_link::setObserver(onIrFrame);
}

size_t load(uint8_t button, uint16_t *out) {
  char name[16];
  fileName(button, name, sizeof(name));
  uint16_t version = 0;
  const int32_t bytes =
      button < COUNT && storage::exists(name)
          ? storage::load(name, version, out,
                          cfg::remote::MAX_DURATIONS * sizeof(out[0]))
          : -1;
  // Un número impar de tiempos: empieza y termina con marca.
  return bytes > 0 && bytes % 4 == 2 ? bytes / 2 : 0;
}

bool send(uint8_t button) {
  if (learning && frames > 0) {
    return false; // El búfer tiene una captura a medias
  }
  const size_t n = load(button, durations);
  if (n == 0) {
    return false;
  }
  const ir_protocol::Protocol &protocol = ir_protocol::recognize(durations, n);
  if (!ir_link::sendCode(durations, n, protocol.carrierHz)) {
    return false;
  }
  LOG_I(TAG, "enviar %u %s %luHz n=%u", button, protocol.name,
        static_cast<unsigned long>(protocol.carrierHz),
        static_cast<unsigned>(n));
  return true;
}

bool reset() {
  bool ok = true;
  char name[16];
  for (uint8_t i = 0; i < COUNT; ++i) {
    fileName(i, name, sizeof(name));
    ok = (!storage::exists(name) || storage::remove(name)) && ok;
    names[i] = nullptr;
  }
  return ok;
}

} // namespace remote
