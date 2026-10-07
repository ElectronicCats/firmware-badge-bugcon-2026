/**
 * @file usb_protocol.cpp
 * @brief Comandos USB del keychain y lectura de líneas del puerto serie.
 */
#include "usb_protocol.h"

#include <Arduino.h>
#include <hal/usb_serial_jtag_ll.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../peripherals/epaper.h"
#include "../utils/log.h"
#include "album.h"
#include "card.h"
#include "slots.h"

// D-06 / F2.10: el protocolo y hostConnected() suponen el Hardware CDC con
// Serial en el USB nativo (perfil `badge` de sketch.yaml).
#if !ARDUINO_USB_MODE || !ARDUINO_USB_CDC_ON_BOOT
#error "El badge usa USBMode=hwcdc y CDCOnBoot=cdc (D-06); ver sketch.yaml"
#endif

namespace usb_protocol {
namespace {

constexpr const char *TAG = "usb";

LineHandler console = nullptr;
bool connected = false;
uint32_t connectedAt = 0;

// Imagen de UPLD (en camino) y de READ.
uint8_t image[cfg::slots::BYTES];
bool receiving = false;
uint8_t receivingSlot = 0;
size_t received = 0;
uint32_t receiveStartedAt = 0;

void replyOk() { Serial.print("OK\r\n"); }

void replyErr(const char *reason) { Serial.printf("ERR %s\r\n", reason); }

void requestShow(uint8_t slot) {
  event_bus::publish(EventType::ImageShowRequested, slot, 0);
}

// --- Comandos ----------------------------------------------------------------
void runInfo(uint8_t) {
  char used[cfg::slots::COUNT + 1] = {};
  for (uint8_t n = 0; n < cfg::slots::COUNT; ++n) {
    used[n] = slots::exists(n) ? '1' : '0';
  }
  const uint8_t shown = slots::shown();
  Serial.printf("OK BB26 %s no=%u panel=%ux%u album=%u/%u slots=%u "
                "current=%d used=%s\r\n",
                cfg::fw::VERSION, card::get().badgeNo, cfg::slots::WIDTH,
                cfg::slots::HEIGHT, album::collected(), cfg::album::ATTENDEES,
                cfg::slots::COUNT, shown == slots::NONE ? -1 : shown, used);
}

void runUpload(uint8_t slot) {
  receiving = true;
  receivingSlot = slot;
  received = 0;
  receiveStartedAt = millis();
}

void runShow(uint8_t slot) {
  if (!slots::exists(slot)) {
    replyErr("empty");
  } else if (!slots::load(slot, image)) {
    replyErr("flash");
  } else {
    requestShow(slot);
    replyOk();
  }
}

void runRead(uint8_t slot) {
  if (!slots::exists(slot)) {
    replyErr("empty");
  } else if (!slots::load(slot, image)) {
    replyErr("flash");
  } else {
    Serial.printf("OK %u\r\n", static_cast<unsigned>(sizeof(image)));
    Serial.write(image, sizeof(image));
  }
}

void runClear(uint8_t) {
  requestShow(slots::NONE);
  replyOk();
}

// Diagnóstico de BUSY y RES# del keychain: BUSY activo en reposo es normal
// con el panel en deep sleep; es falla si sigue activo tras el reset. El
// diagnóstico resetea el panel, así que se vuelve a inicializar (panel=0: no
// hay panel o no respondió).
void runDebug(uint8_t) {
  const epaper::BusyDiag diag = epaper::diagnoseBusy();
  const bool panel = epaper::init();
  Serial.printf("OK busy=%d float=%d postrst=%d panel=%d\r\n", diag.idle,
                diag.floating, diag.afterReset, panel);
}

struct Command {
  const char *name;
  bool slot; // Lleva el número de slot como único argumento
  void (*run)(uint8_t slot);
};

const Command COMMANDS[] = {
    {"INFO", false, runInfo}, {"UPLD", true, runUpload},
    {"SHOW", true, runShow},  {"READ", true, runRead},
    {"CLR", false, runClear}, {"DBG", false, runDebug},
};

// La primera palabra va toda en mayúsculas: es del protocolo.
bool isProtocol(const char *line) {
  const char *c = line;
  while (*c >= 'A' && *c <= 'Z') {
    ++c;
  }
  return c != line && (*c == '\0' || *c == ' ');
}

void handleCommand(const char *line) {
  const char *space = strchr(line, ' ');
  const size_t length = space != nullptr ? space - line : strlen(line);
  const char *arg = space != nullptr ? space + 1 : "";
  for (const Command &command : COMMANDS) {
    if (strlen(command.name) != length ||
        strncmp(line, command.name, length) != 0) {
      continue;
    }
    if (!command.slot) {
      if (arg[0] != '\0') {
        break; // "CLR 1": como el keychain, comando desconocido
      }
      command.run(slots::NONE);
    } else if (strlen(arg) == 1 && arg[0] >= '0' &&
               arg[0] < '0' + cfg::slots::COUNT) {
      command.run(arg[0] - '0');
    } else {
      replyErr("badslot");
    }
    return;
  }
  replyErr("badcmd");
}

// --- Payload de UPLD ---------------------------------------------------------
void updateUpload() {
  const int available = Serial.available();
  if (available > 0) {
    received +=
        Serial.read(image + received, min(static_cast<size_t>(available),
                                          sizeof(image) - received));
  }
  if (received < sizeof(image)) {
    if (millis() - receiveStartedAt >= cfg::usb::PAYLOAD_TIMEOUT_MS) {
      receiving = false;
      LOG_W(TAG, "UPLD %u: llegaron %u de %u B", receivingSlot,
            static_cast<unsigned>(received),
            static_cast<unsigned>(sizeof(image)));
      replyErr("timeout");
    }
    return;
  }
  receiving = false;
  if (!slots::save(receivingSlot, image)) {
    replyErr("flash");
    return;
  }
  requestShow(receivingSlot);
  replyOk();
}

// --- Líneas ------------------------------------------------------------------
// Eco del log de arranque al abrir el puerto tras reenumerar (reset, deep
// sleep, flasheo): llega en fragmentos y se pegaba al primer comando
// (`info` -> "init leds ... info"). El host solo pide datos (tokens IN)
// mientras tiene el puerto abierto; Serial.isConnected() no sirve porque ya es
// true desde el arranque. Devuelve true al conectarse un host nuevo.
bool pollHost() {
  const bool connectedNow = usb_serial_jtag_ll_get_intraw_mask() &
                            USB_SERIAL_JTAG_INTR_TOKEN_REC_IN_EP1;
  usb_serial_jtag_ll_clr_intsts_mask(USB_SERIAL_JTAG_INTR_TOKEN_REC_IN_EP1);
  const bool arrived = connectedNow && !connected;
  if (arrived) {
    connectedAt = millis();
  }
  connected = connectedNow;
  return arrived;
}

char line[cfg::usb::MAX_LINE];
size_t length = 0;
bool overflow = false; // Se descarta hasta el fin de la línea
uint8_t escape = 0;    // 1 = tras ESC, 2 = dentro de "ESC ["

void pollLines() {
  while (Serial.available() > 0) {
    const uint8_t c = static_cast<uint8_t>(Serial.read());
    // Flechas y otras teclas especiales (ESC [ ... letra) se ignoran.
    if (escape == 1 && c == '[') {
      escape = 2;
      continue;
    }
    if (escape == 2 && c >= ' ') {
      escape = c >= 0x40 && c <= 0x7E ? 0 : 2; // Termina en la letra final
      continue;
    }
    escape = c == 0x1B ? 1 : 0;
    if (c == '\n' || c == '\r') {
      const bool ready = length > 0 && !overflow;
      if (overflow) {
        Serial.printf("ERR línea de más de %u caracteres\r\n",
                      static_cast<unsigned>(sizeof(line) - 1));
      }
      line[length] = '\0';
      length = 0;
      overflow = false;
      if (!ready) {
        continue;
      }
      if (isProtocol(line)) {
        handleCommand(line);
      } else if (console != nullptr) {
        console(line);
      } else {
        replyErr("badcmd");
      }
      return; // Un comando por vuelta mantiene el loop ágil
    } else if (c == '\b' || c == 0x7F) {
      // Borrar. arduino-cli monitor edita la línea localmente, pero las
      // terminales en modo crudo (screen, picocom) envían la tecla.
      if (length > 0) {
        --length;
      }
    } else if (c < ' ') {
      // Otros caracteres de control: se ignoran.
    } else if (length < sizeof(line) - 1) {
      line[length++] = static_cast<char>(c);
    } else {
      overflow = true;
    }
  }
}

} // namespace

void setConsole(LineHandler handler) { console = handler; }

bool hostConnected() { return connected; }

void update() {
  if (pollHost()) {
    // Lo que mandaba el host anterior ya no se atiende.
    if (receiving) {
      receiving = false;
      LOG_W(TAG, "UPLD cancelado: se conectó otro host");
    }
    length = 0;
    overflow = false;
    escape = 0;
  }
  if (millis() - connectedAt < cfg::usb::HOST_CONNECT_GUARD_MS) {
    while (Serial.available() > 0) {
      Serial.read();
    }
    return;
  }
  if (receiving) {
    updateUpload();
  } else {
    pollLines();
  }
}

} // namespace usb_protocol
