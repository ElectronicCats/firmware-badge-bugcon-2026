/**
 * @file usb_protocol.cpp
 * @brief Comandos USB del keychain y lectura de líneas del puerto serie.
 */
#include "usb_protocol.h"

#include <Arduino.h>
#include <errno.h>
#include <hal/usb_serial_jtag_ll.h>
#include <stddef.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../peripherals/epaper.h"
#include "../peripherals/ir_transmitter.h"
#include "../ui/app_manager.h"
#include "../ui/led_fx.h"
#include "../utils/log.h"
#include "album.h"
#include "card.h"
#include "challenge_engine.h"
#include "champion.h"
#include "identity.h"
#include "power.h"
#include "secrets.h"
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

// Payload binario en camino (UPLD, CARD, AVTR) y la imagen de READ/SHOW.
uint8_t buffer[cfg::slots::BYTES];
static_assert(cfg::card::AVATAR_BYTES <= sizeof(buffer) &&
                  sizeof(card::Card) <= sizeof(buffer),
              "los payloads caben en el búfer");
const char *receiving = nullptr; // Comando que espera payload
size_t expected = 0;
size_t received = 0;
uint32_t receiveStartedAt = 0;
void (*onPayload)() = nullptr; // Se llama con el payload completo
// La última línea terminó en "\r": su "\n" no es el primer byte del payload.
bool skipLf = false;
uint8_t uploadSlot = 0;

// Cabecera de ALBM (80 B, little endian), seguida de las entradas del álbum.
struct AlbumHeader {
  char magic[4];  // "ALBM"
  uint8_t format; // ALBUM_FORMAT
  uint8_t provisioned;
  uint8_t mac[identity::MAC_BYTES]; // Con el dorsal, re-deriva K_dev
  uint16_t count;                   // Entradas que siguen
  uint8_t reserved[2];
  card::Card mine; // Firmada; su dorsal es el receptor de los tokens
};
static_assert(sizeof(AlbumHeader) == sizeof(album::Entry),
              "la cabecera de ALBM mide lo que una entrada");
constexpr uint8_t ALBUM_FORMAT = 1;

void replyOk() { Serial.print("OK\r\n"); }

void replyErr(const char *reason) { Serial.printf("ERR %s\r\n", reason); }

// UPLD, SHOW y CLR: el "slow=<ms>" del keychain. El OK sale antes de dibujar,
// así que avisa del último refresco: con BUSY o RES# mal, todos tardan (o
// llegan al timeout) y el configurador lo muestra desde la primera imagen.
void replyDrawn() {
  const epaper::Stats epd = epaper::stats();
  const uint32_t ms = max(epd.lastFullMs, epd.lastPartialMs);
  if (ms > cfg::bringup::EPD_REFRESH_MAX_MS) {
    Serial.printf("OK slow=%lu\r\n", static_cast<unsigned long>(ms));
  } else {
    replyOk();
  }
}

void replyEdit(card::Edit result) {
  if (result == card::Edit::Ok) {
    replyOk();
  } else {
    replyErr(card::editReason(result));
  }
}

void requestShow(uint8_t slot) {
  event_bus::publish(EventType::ImageShowRequested, slot, 0);
}

// Lee `size` B de payload en las siguientes vueltas y luego llama a `done`.
void expectPayload(const char *command, size_t size, void (*done)()) {
  receiving = command;
  expected = size;
  received = 0;
  receiveStartedAt = millis();
  onPayload = done;
}

uint8_t slotOf(const char *arg) { return arg[0] - '0'; }

// Escribe `size` B cuando caben en la cola TX. Con la cola llena,
// Serial.write() del HWCDC espera hasta 2 s por llamada: un host que deja de
// leer a media exportación congelaba el loop una vez por entrada. false si no
// hubo lugar en cfg::usb::SEND_STALL_MS (el host recibe menos bytes de los
// anunciados y descarta la respuesta por timeout). Sin log: tampoco cabría.
bool writeAll(const void *data, size_t size) {
  const uint32_t startedAt = millis();
  while (static_cast<size_t>(Serial.availableForWrite()) < size) {
    if (millis() - startedAt >= cfg::usb::SEND_STALL_MS) {
      return false;
    }
    delay(1);
  }
  Serial.write(static_cast<const uint8_t *>(data), size);
  return true;
}

// --- Comandos ----------------------------------------------------------------
void runInfo(const char *) {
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

void uploadDone() {
  if (!slots::save(uploadSlot, buffer)) {
    replyErr("flash");
    return;
  }
  requestShow(uploadSlot);
  replyDrawn();
}

void runUpload(const char *arg) {
  uploadSlot = slotOf(arg);
  expectPayload("UPLD", cfg::slots::BYTES, uploadDone);
}

void runShow(const char *arg) {
  const uint8_t slot = slotOf(arg);
  if (!slots::exists(slot)) {
    replyErr("empty");
  } else if (!slots::load(slot, buffer)) {
    replyErr("flash");
  } else {
    requestShow(slot);
    replyDrawn();
  }
}

void runRead(const char *arg) {
  const uint8_t slot = slotOf(arg);
  if (!slots::exists(slot)) {
    replyErr("empty");
  } else if (!slots::load(slot, buffer)) {
    replyErr("flash");
  } else {
    Serial.printf("OK %u\r\n", static_cast<unsigned>(cfg::slots::BYTES));
    Serial.write(buffer, cfg::slots::BYTES);
  }
}

void runClear(const char *) {
  requestShow(slots::NONE);
  replyDrawn();
}

// Diagnóstico de BUSY y RES# del keychain: BUSY activo en reposo es normal
// con el panel en deep sleep; es falla si sigue activo tras el reset. El
// diagnóstico resetea el panel, así que se vuelve a inicializar (panel=0: no
// hay panel o no respondió).
void runDebug(const char *) {
  const epaper::BusyDiag diag = epaper::diagnoseBusy();
  const bool panel = epaper::init();
  Serial.printf("OK busy=%d float=%d postrst=%d panel=%d\r\n", diag.idle,
                diag.floating, diag.afterReset, panel);
}

void runNick(const char *arg) { replyEdit(card::setNickname(arg)); }

void cardDone() { replyEdit(card::setFields(buffer)); }

void runCard(const char *) {
  expectPayload("CARD", identity::SIGNED_BYTES, cardDone);
}

void avatarDone() {
  if (card::setAvatar(buffer)) {
    replyOk();
  } else {
    replyErr("flash");
  }
}

void runAvatar(const char *) {
  expectPayload("AVTR", cfg::card::AVATAR_BYTES, avatarDone);
}

// Álbum con tokens para el backend y tools/verify_album.py (§3.3): mi
// estampa y mi MAC en la cabecera y luego las entradas tal como están en
// album.bin. Bloquea mientras el host lee (~40 ms con el álbum lleno), así
// ningún log se mete entre los bytes.
void runAlbum(const char *) {
  AlbumHeader header = {};
  memcpy(header.magic, "ALBM", sizeof(header.magic));
  header.format = ALBUM_FORMAT;
  header.provisioned = identity::provisioned();
  memcpy(header.mac, identity::mac(), sizeof(header.mac));
  header.count = album::count();
  header.mine = card::get();
  char reply[16];
  const int length =
      snprintf(reply, sizeof(reply), "OK %u\r\n",
               static_cast<unsigned>(sizeof(header) +
                                     header.count * sizeof(album::Entry)));
  if (!writeAll(reply, length) || !writeAll(&header, sizeof(header))) {
    return;
  }
  for (size_t i = 0; i < header.count; ++i) {
    if (!writeAll(album::at(i), sizeof(album::Entry))) {
      return;
    }
  }
}

// Instrumentación de energía (F4.7). Una sola línea, ~300 B con 11 apps: cabe
// en la cola TX (cfg::sys::SERIAL_TX_BUFFER).
void runPower(const char *) {
  Serial.printf("OK estado=%s", power::stateName(power::state()));
  for (uint8_t i = 0; i < static_cast<uint8_t>(power::State::Count); ++i) {
    const auto state = static_cast<power::State>(i);
    Serial.printf(" %s=%lu", power::stateName(state),
                  static_cast<unsigned long>(power::timeInMs(state)));
  }
  const power::SleepStats sleep = power::sleepStats();
  const epaper::Stats epd = epaper::stats();
  Serial.printf(" ligero=%lu dormido=%lu profundo=%lu completos=%lu "
                "parciales=%lu completo_ms=%lu completo_max_ms=%lu "
                "parcial_ms=%lu parcial_max_ms=%lu epd_timeouts=%lu ir=%lu "
                "apps=",
                static_cast<unsigned long>(sleep.sleeps),
                static_cast<unsigned long>(sleep.sleptMs),
                static_cast<unsigned long>(sleep.deepSleeps),
                static_cast<unsigned long>(epd.full),
                static_cast<unsigned long>(epd.partial),
                static_cast<unsigned long>(epd.lastFullMs),
                static_cast<unsigned long>(epd.maxFullMs),
                static_cast<unsigned long>(epd.lastPartialMs),
                static_cast<unsigned long>(epd.maxPartialMs),
                static_cast<unsigned long>(epd.timeouts),
                static_cast<unsigned long>(ir_transmitter::sent()));
  for (size_t i = 0; i < app_manager::appCount(); ++i) {
    const app_manager::AppTime app = app_manager::appTime(i);
    Serial.printf("%s%s:%lu", i > 0 ? "," : "", app.name,
                  static_cast<unsigned long>(app.ms));
  }
  Serial.print("\r\n");
}

// App qa (F12.3): `QA` abre la prueba guiada y `QA GOLD` el badge dorado; si
// ya está arriba, la reinicia. Los resultados llegan después en líneas
// `RESULT qa_<bloque> …` y `RESULT qa …`.
void runQa(const char *arg) {
  const bool gold = strcmp(arg, "GOLD") == 0;
  if (!gold && arg[0] != '\0') {
    replyErr("badcmd");
    return;
  }
  const char *name = gold ? "qa_gold" : "qa";
  const app_manager::App *top = app_manager::at(app_manager::depth() - 1);
  if (top != nullptr && strcmp(top->name, name) == 0) {
    app_manager::pop();
  }
  if (app_manager::open(name)) {
    replyOk();
  } else {
    replyErr("busy");
  }
}

// Retos de N3 (F9.1): la flag se verifica por su hash en el badge. OK trae
// la etapa superada (también si ya la tenía).
void runFlag(const char *arg) {
  size_t stage = 0;
  switch (challenge_engine::submit(arg, stage)) {
  case challenge_engine::Result::Solved:
    Serial.printf("OK %u\r\n", static_cast<unsigned>(stage + 1));
    break;
  case challenge_engine::Result::Wrong:
    replyErr("wrong");
    break;
  case challenge_engine::Result::Locked:
    replyErr("locked");
    break;
  case challenge_engine::Result::Error:
    replyErr("flash");
    break;
  }
}

// Tiros de N3 (F9.4): el mío primero, como x:y en hex. Solo con la etapa 3
// abierta.
void runShares(const char *) {
  if (challenge_engine::state(challenge_engine::count() - 1) ==
      challenge_engine::State::Locked) {
    replyErr("locked");
    return;
  }
  const size_t n = challenge_engine::shareCount();
  Serial.printf("OK %u", static_cast<unsigned>(n));
  for (size_t i = 0; i < n; ++i) {
    const uint8_t *share = challenge_engine::share(i);
    Serial.printf("%c%u:", i == 0 ? ' ' : ',', share[0] | share[1] << 8);
    for (size_t b = 2; b < challenge_engine::SHARE_BYTES; ++b) {
      Serial.printf("%02x", share[b]);
    }
  }
  Serial.print("\r\n");
}

// El comando oculto de N2 (services/secrets), por si lo escriben como lo
// deletrea el Morse.
void runGolazo(const char *) {
  const album::Result result = secrets::hiddenCommand();
  if (result == album::Result::Added || result == album::Result::Duplicate) {
    replyOk();
  } else {
    replyErr("flash"); // Álbum lleno o sin guardar, como FLAG
  }
}

// Reloj del modo Escritorio (F11.1): segundos desde 1970 en hora local
// (tools/badge_usb.py time los calcula con la zona de la PC).
void runTime(const char *arg) {
  char *end = nullptr;
  const long long seconds = strtoll(arg, &end, 10);
  if (end == arg || *end != '\0' ||
      !app_manager::setTime(static_cast<time_t>(seconds))) {
    replyErr("badtime");
    return;
  }
  replyOk();
}

// Notificador del modo Escritorio (F11.1): un script de la PC pinta los LEDs
// (p. ej. rojo si falló la compilación); 000000 los apaga. Con los límites
// de brillo y corriente de led_fx. update() los apaga al quitar el USB: el
// efecto fijo no deja dormir y se comería las pilas.
bool pcLed = false;

void runLed(const char *arg) {
  if (strlen(arg) != 6 || strspn(arg, "0123456789abcdefABCDEF") != 6) {
    replyErr("badcolor");
    return;
  }
  const unsigned long rgb = strtoul(arg, nullptr, 16);
  if (rgb == 0) {
    led_fx::stop();
  } else {
    led_fx::fill({static_cast<uint8_t>(rgb >> 16),
                  static_cast<uint8_t>(rgb >> 8), static_cast<uint8_t>(rgb)});
  }
  pcLed = rgb != 0;
  replyOk();
}

// Tokens de IA del modo Escritorio (F11.10): seis enteros decimales separados
// por un espacio y, opcional, el nombre de la página. Solo RAM: tras un
// reset, "Sin datos".
Tokens tokenData[cfg::desk::TOKENS_PAGES] = {};
uint8_t tokenCount = 0;

// Nombre de página: 1..TOKENS_NAME_MAX B sin espacios en las orillas (el
// texto se dibuja tal cual, en UTF-8; los controles ya los tira update()).
bool validTokenName(const char *name) {
  const size_t n = strlen(name);
  return n > 0 && n <= cfg::desk::TOKENS_NAME_MAX && name[0] != ' ' &&
         name[n - 1] != ' ';
}

void runTokens(const char *arg) {
  uint64_t values[6];
  const char *p = arg;
  const char *name = "Total";
  for (size_t i = 0; i < 6; ++i) {
    if (*p < '0' || *p > '9') { // strtoull aceptaría "-1" o " 1"
      replyErr("badtokens");
      return;
    }
    char *end = nullptr;
    errno = 0;
    values[i] = strtoull(p, &end, 10);
    const bool last = i == 5;
    if (errno == ERANGE || (*end != ' ' && !(last && *end == '\0'))) {
      replyErr("badtokens");
      return;
    }
    if (last && *end == ' ') {
      name = end + 1;
    }
    p = end + 1;
  }
  if (!validTokenName(name)) {
    replyErr("badtokens");
    return;
  }
  uint8_t page = 0;
  while (page < tokenCount && strcmp(tokenData[page].name, name) != 0) {
    ++page;
  }
  if (page == cfg::desk::TOKENS_PAGES) {
    replyErr("full");
    return;
  }
  Tokens &t = tokenData[page];
  if (page == tokenCount) {
    t = {};
    strcpy(t.name, name); // Ya medido por validTokenName()
    ++tokenCount;
  }
  static_assert(offsetof(Tokens, at) == sizeof(values), "seis u64 al inicio");
  const bool changed =
      t.changes == 0 || memcmp(values, &t, sizeof(values)) != 0;
  memcpy(&t, values, sizeof(values));
  t.at = time(nullptr);
  t.changes += changed;
  replyOk();
}

// Estampa de campeón (F11.2, mesa de soporte): toma la foto y deja el gafete
// con refresco completo antes del OK, así ya se puede desconectar.
void runChampion(const char *) {
  if (!champion::generate()) {
    replyErr("flash");
    return;
  }
  const bool drawn = app_manager::showRoot();
  const champion::Stats &s = *champion::get();
  Serial.printf("OK album=%u/%u especiales=%u/%u retos=%u/%u penales=%u/%u "
                "atajadas=%u racha=%u pantalla=%d\r\n",
                s.album, s.albumTotal, s.specials, s.specialsTotal, s.stages,
                s.stagesTotal, s.won, s.played, s.bestSaves, s.bestStreak,
                drawn);
}

enum class Arg : uint8_t {
  None, // Sin argumentos
  Slot, // Un número de slot (validado antes de run)
  Text, // El resto de la línea, tal cual (puede ir vacío)
};

struct Command {
  const char *name;
  Arg arg;
  void (*run)(const char *arg);
};

const Command COMMANDS[] = {
    {"INFO", Arg::None, runInfo},     {"UPLD", Arg::Slot, runUpload},
    {"SHOW", Arg::Slot, runShow},     {"READ", Arg::Slot, runRead},
    {"CLR", Arg::None, runClear},     {"DBG", Arg::None, runDebug},
    {"NICK", Arg::Text, runNick},     {"CARD", Arg::None, runCard},
    {"AVTR", Arg::None, runAvatar},   {"ALBM", Arg::None, runAlbum},
    {"PWR", Arg::None, runPower},     {"QA", Arg::Text, runQa},
    {"FLAG", Arg::Text, runFlag},     {"GOLAZO", Arg::None, runGolazo},
    {"SHARES", Arg::None, runShares}, {"TIME", Arg::Text, runTime},
    {"LED", Arg::Text, runLed},       {"CAMPEON", Arg::None, runChampion},
    {"TOKENS", Arg::Text, runTokens},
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
    if (command.arg == Arg::None && arg[0] != '\0') {
      break; // "CLR 1": como el keychain, comando desconocido
    }
    if (command.arg == Arg::Slot && (strlen(arg) != 1 || arg[0] < '0' ||
                                     arg[0] >= '0' + cfg::slots::COUNT)) {
      replyErr("badslot");
    } else {
      command.run(arg);
    }
    return;
  }
  replyErr("badcmd");
}

// --- Payload (UPLD, CARD, AVTR) ----------------------------------------------
void updatePayload() {
  if (skipLf && Serial.available() > 0) {
    skipLf = false;
    if (Serial.peek() == '\n') {
      Serial.read();
    }
  }
  const int available = Serial.available();
  if (available > 0) {
    received +=
        Serial.read(buffer + received,
                    min(static_cast<size_t>(available), expected - received));
  }
  if (received < expected) {
    if (millis() - receiveStartedAt >= cfg::usb::PAYLOAD_TIMEOUT_MS) {
      LOG_W(TAG, "%s: llegaron %u de %u B", receiving,
            static_cast<unsigned>(received), static_cast<unsigned>(expected));
      receiving = nullptr;
      replyErr("timeout");
    }
    return;
  }
  receiving = nullptr;
  onPayload();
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
      skipLf = c == '\r';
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

uint8_t tokenPages() { return tokenCount; }

const Tokens &tokens(uint8_t page) { return tokenData[page]; }

void update() {
  if (pcLed && (led_fx::current() != led_fx::Effect::Fill ||
                power::state() != power::State::Usb)) {
    pcLed = false; // Otro efecto lo reemplazó o se quitó el USB
    if (led_fx::current() == led_fx::Effect::Fill) {
      led_fx::stop();
    }
  }
  if (pollHost()) {
    // Lo que mandaba el host anterior ya no se atiende.
    if (receiving != nullptr) {
      LOG_W(TAG, "%s cancelado: se conectó otro host", receiving);
      receiving = nullptr;
    }
    length = 0;
    overflow = false;
    escape = 0;
    skipLf = false;
  }
  if (millis() - connectedAt < cfg::usb::HOST_CONNECT_GUARD_MS) {
    while (Serial.available() > 0) {
      Serial.read();
    }
    return;
  }
  if (receiving != nullptr) {
    updatePayload();
  } else {
    pollLines();
  }
}

} // namespace usb_protocol
