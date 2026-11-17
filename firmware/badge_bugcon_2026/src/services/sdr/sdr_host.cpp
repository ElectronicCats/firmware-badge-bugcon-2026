// SPDX-License-Identifier: GPL-3.0-or-later
//
// El despachador de comandos sigue a esdr_host.c de Minino (GPL-3.0-or-later),
// que a su vez sigue al firmware ESP-SDR de ESPARGOS. El puerto, la tarea y el
// arbitraje con usb_protocol son propios del badge.

#include "sdr_host.h"

#include <Arduino.h>
#include <string.h>

#include "../../utils/log.h"
#include "../usb_protocol.h"
#include "esdr_burst_proto.h"
#include "esdr_spectrum.h"
#include "esdr_transport.h"
#include "sdr_rx.h"

namespace sdr_host {
namespace {

constexpr const char *TAG = "sdr-host";

volatile bool running = false;
volatile bool stopRequested = false;
bool ownsRadio = false; // El receptor lo encendió la sesión: ella lo apaga
bool portDead = false;  // El visor dejó de leer: la sesión se cierra

char line[ESDR_LINE_MAX];
size_t used = 0;
bool overflow = false;
int pending = 0; // Línea completa que esdr_host_stop_requested() ya leyó
uint32_t startedAt = 0;
uint32_t lastLineAt = 0;
bool gainManual = false;
uint32_t gainIndex = 40;

// --- El puerto ---------------------------------------------------------------
// Serial.write() del HWCDC espera hasta su timeout por llamada y devuelve lo
// que cupo: se reintenta mientras avance, y si pasa HOST_WRITE_STALL_MS sin
// avanzar el visor se fue.
void portWrite(const void *data, size_t len) {
  const uint8_t *p = static_cast<const uint8_t *>(data);
  uint32_t progressAt = millis();
  while (len > 0 && !portDead) {
    const size_t n = Serial.write(p, len);
    if (n > 0) {
      p += n;
      len -= n;
      progressAt = millis();
    } else if (millis() - progressAt >= cfg::sdr::HOST_WRITE_STALL_MS) {
      portDead = true;
    } else {
      delay(1);
    }
  }
}

void portLine(const char *text) { portWrite(text, strlen(text)); }

void portReply(const char *text, size_t len) {
  if (len == 0) {
    portLine("ERR reply\n");
  } else {
    portWrite(text, len);
  }
}

// Una línea por llamada: 1 = completa en `line`, -1 = demasiado larga, 0 =
// sigue.
int feed(uint8_t c) {
  if (c == '\r') {
    return 0;
  }
  if (c != '\n') {
    if (used < sizeof(line) - 1) {
      line[used++] = static_cast<char>(c);
    } else {
      overflow = true;
    }
    return 0;
  }
  line[used] = '\0';
  const bool tooLong = overflow;
  used = 0;
  overflow = false;
  return tooLong ? -1 : 1;
}

int pollLine() {
  if (pending != 0) {
    const int r = pending;
    pending = 0;
    return r;
  }
  while (Serial.available() > 0) {
    lastLineAt = millis();
    const int r = feed(static_cast<uint8_t>(Serial.read()));
    if (r != 0) {
      return r;
    }
  }
  return 0;
}

// --- Capturas ----------------------------------------------------------------
// La carga se empaqueta sobre las palabras crudas de la ventana de captura y el
// CRC cubre los bytes empaquetados, que es lo que verifica el visor.
bool sendCapture(uint32_t samples, uint32_t rate, esdr_format_t format) {
  const uint32_t *words = nullptr;
  uint32_t captureUs = 0;
  char reply[ESDR_REPLY_MAX];

  if (!sdr_rx::capture(samples, rate, &words, &captureUs)) {
    portLine("ERR capture_timeout\n");
    return false;
  }
  uint32_t *packed = const_cast<uint32_t *>(words);
  const size_t bytes = format == ESDR_FORMAT_IQ8
                           ? esdr_pack_iq8(packed, samples)
                           : esdr_pack_iq10(packed, samples);
  const uint32_t crc =
      esdr_crc32(reinterpret_cast<const uint8_t *>(packed), bytes);
  if (esdr_reply_data(reply, sizeof(reply), samples, crc, captureUs) == 0) {
    portLine("ERR reply\n");
    return false;
  }
  portWrite(reply, strlen(reply));
  portWrite(packed, bytes);
  return true;
}

bool rateSupported(uint32_t rate) {
  return rate == ESDR_RATE_80MSPS || rate == ESDR_RATE_40MSPS ||
         rate == ESDR_RATE_16MSPS;
}

// --- Comandos ----------------------------------------------------------------
using ReplyFn = size_t (*)(char *, size_t);

// Termina la sesión (RELEASE o MININO): true.
bool handle(const esdr_request_t &req) {
  char reply[ESDR_REPLY_MAX];
  const auto simple = [&](ReplyFn fn) {
    portReply(reply, fn(reply, sizeof(reply)));
  };

  switch (req.cmd) {
  case ESDR_CMD_SYNC:
    portReply(reply, esdr_reply_sync(reply, sizeof(reply), req.nonce));
    break;
  case ESDR_CMD_INFO:
    simple(esdr_reply_info);
    break;
  case ESDR_CMD_CAPS:
    simple(esdr_reply_caps);
    break;
  case ESDR_CMD_VERSION:
    simple(esdr_reply_version);
    break;
  case ESDR_CMD_LIMITS:
    simple(esdr_reply_limits);
    break;
  case ESDR_CMD_RANGE:
    simple(esdr_reply_range);
    break;
  case ESDR_CMD_TRANSPORT:
    simple(esdr_reply_transport);
    break;

  case ESDR_CMD_GAIN:
    if (req.gain_query) {
      portReply(reply,
                esdr_reply_gain(reply, sizeof(reply), gainManual, gainIndex));
    } else if (!sdr_rx::setGain(req.gain_manual, req.gain_index)) {
      portLine("ERR gain\n");
    } else {
      gainManual = req.gain_manual;
      if (gainManual) {
        gainIndex = req.gain_index;
      }
      portLine("OK\n");
    }
    break;

  case ESDR_CMD_FREQ:
    portLine(sdr_rx::tune(req.freq_mhz) ? "OK\n" : "ERR frequency\n");
    break;
  case ESDR_CMD_BANDWIDTH:
    portLine("OK\n");
    break;
  case ESDR_CMD_GPIO:
    portLine("ERR gpio\n");
    break;
  case ESDR_CMD_BAUD:
    portLine("ERR baud_transport\n");
    break;

  case ESDR_CMD_CAP16:
  case ESDR_CMD_CAP20:
    if (!rateSupported(req.rate)) {
      portLine("ERR rate\n");
    } else if (req.samples < ESDR_MIN_SAMPLES ||
               req.samples > ESDR_MAX_SAMPLES) {
      portLine("ERR samples\n");
    } else {
      sendCapture(req.samples, req.rate,
                  static_cast<esdr_format_t>(req.format));
    }
    break;

  case ESDR_CMD_RXRUN: {
    if (!rateSupported(req.rate)) {
      portLine("ERR rate\n");
      break;
    }
    if (req.samples < ESDR_MIN_SAMPLES || req.samples > ESDR_MAX_SAMPLES ||
        req.repeats == 0 || req.repeats > 1000 ||
        (req.format != ESDR_FORMAT_IQ8 && req.format != ESDR_FORMAT_IQ10)) {
      portLine("ERR samples\n");
      break;
    }
    bool ok = true;
    for (uint32_t j = 0; j < req.repeats && ok && !portDead; ++j) {
      if (esdr_host_stop_requested()) {
        break;
      }
      ok = sendCapture(req.samples, req.rate,
                       static_cast<esdr_format_t>(req.format));
      esdr_host_yield();
    }
    if (ok) {
      portLine("END\n");
    }
    break;
  }

  case ESDR_CMD_SPEC:
    // El espectro lo calcula el badge y el comando sigue hasta que el visor lo
    // corta.
    esdr_spectrum_command(req.args, sdr_rx::frequency(), sdr_rx::capture);
    break;

  case ESDR_CMD_RELEASE:
    gainManual = false;
    gainIndex = 40;
    sdr_rx::setGain(false, 0);
    portLine("OK\n");
    return true;
  case ESDR_CMD_MININO:
    portLine("OK\n");
    return true;

  case ESDR_CMD_UNKNOWN:
  default:
    portLine("ERR command\n");
    break;
  }
  return false;
}

// --- La sesión ---------------------------------------------------------------
void session(void *) {
  while (!stopRequested && !portDead && sdr_rx::active()) {
    const int status = pollLine();
    if (status == 0) {
      if (millis() - lastLineAt >= cfg::sdr::HOST_IDLE_MS) {
        break;
      }
      vTaskDelay(pdMS_TO_TICKS(cfg::sdr::HOST_POLL_MS));
      continue;
    }
    lastLineAt = millis();
    if (status < 0) {
      portLine("ERR command_length\n");
    } else if (line[0] != '\0') {
      esdr_request_t req;
      if (!esdr_parse_line(line, &req)) {
        portLine("ERR command\n");
      } else if (handle(req)) {
        break;
      }
    }
  }
  LOG_I(TAG, "sesión cerrada tras %lu ms, pila libre %u B",
        static_cast<unsigned long>(millis() - startedAt),
        static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
  if (ownsRadio) {
    sdr_rx::end();
  }
  usb_protocol::claim(false);
  running = false;
  vTaskDelete(nullptr);
}

} // namespace

bool begin(const char *firstLine) {
  if (running) {
    return false;
  }
  ownsRadio = !sdr_rx::active();
  if (ownsRadio && !sdr_rx::begin()) {
    return false;
  }
  stopRequested = false;
  portDead = false;
  used = 0;
  overflow = false;
  pending = 0;
  if (firstLine != nullptr) {
    strlcpy(line, firstLine, sizeof(line));
    pending = 1; // La sesión lo contesta antes de leer el puerto
  }
  gainManual = false;
  gainIndex = 40;
  startedAt = lastLineAt = millis();
  usb_protocol::claim(true);
  running = true;
  if (xTaskCreatePinnedToCore(session, "sdr-host", cfg::sdr::HOST_STACK_BYTES,
                              nullptr, 1, nullptr,
                              ARDUINO_RUNNING_CORE) != pdPASS) {
    running = false;
    usb_protocol::claim(false);
    if (ownsRadio) {
      sdr_rx::end();
    }
    return false;
  }
  return true;
}

void end() { stopRequested = true; }

bool active() { return running; }

} // namespace sdr_host

// --- El transporte de los módulos del protocolo (esdr_transport.h) -----------
extern "C" {

void esdr_host_write(const void *data, size_t len) {
  sdr_host::portWrite(data, len);
}

bool esdr_host_stop_requested(void) {
  using namespace sdr_host;
  if (stopRequested || pending != 0) {
    return true;
  }
  // Cualquier byte corta un RXRUN o SPEC en curso; una línea no vacía se guarda
  // para que el visor no la pierda.
  bool stopped = false;
  for (unsigned j = 0; j < 128 && Serial.available() > 0; ++j) {
    stopped = true;
    lastLineAt = millis();
    const int r = feed(static_cast<uint8_t>(Serial.read()));
    if (r != 0) {
      if (r < 0 || line[0] != '\0') {
        pending = r;
      }
      break;
    }
  }
  return stopped;
}

uint64_t esdr_host_elapsed_ms(void) { return millis() - sdr_host::startedAt; }

void esdr_host_yield(void) { vTaskDelay(1); }

} // extern "C"
