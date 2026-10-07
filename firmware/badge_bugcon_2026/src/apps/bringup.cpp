/**
 * @file bringup.cpp
 * @brief Implementación de la consola de bring-up por bloques.
 */
#include "bringup.h"

#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <dirent.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <hal/usb_serial_jtag_ll.h>
#include <nvs.h>
#include <stdarg.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../drivers/shared_bus.h"
#include "../gfx/framebuffer.h"
#include "../peripherals/buttons.h"
#include "../peripherals/epaper.h"
#include "../peripherals/ir_receiver.h"
#include "../peripherals/ir_transmitter.h"
#include "../peripherals/leds.h"
#include "../peripherals/oled.h"
#include "../sensors/accelerometer.h"
#include "../services/card.h"
#include "../services/storage.h"
#include "../ui/app_manager.h"
#include "../ui/led_fx.h"

namespace bringup {
namespace {

namespace bc = cfg::bringup;

// Bloques en el orden de F1.2; OLED es opcional (SAO o módulo del DevKit).
// PART revisa la tabla de particiones grabada y FS el almacenamiento (F2.8).
// FX es la demo de ui/led_fx (F2.7).
// PWR no es un bloque: es la cuenta regresiva de `pwr` antes de dormir.
enum Test : uint8_t {
  NONE,
  BTN,
  LED,
  ACC,
  I2C,
  BUS,
  EPD,
  IRRX,
  IRTX,
  OLED,
  PART,
  FS,
  FX,
  PWR
};
constexpr const char *NAMES[] = {"-",    "btn", "led",  "acc",  "i2c",
                                 "bus",  "epd", "irrx", "irtx", "oled",
                                 "part", "fs",  "fx",   "pwr"};

enum Result : uint8_t { NOT_RUN, PASS, FAIL };
constexpr const char *RESULT_NAMES[] = {"--", "PASS", "FAIL"};
Result results[PWR] = {};

constexpr size_t MAX_ARGS = 5;
constexpr size_t BUTTON_COUNT = static_cast<size_t>(buttons::Id::Count);
constexpr uint8_t ALL_BUTTONS = (1u << BUTTON_COUNT) - 1;

// Trama de prueba IR: líder + 16 bits (seq, ~seq) + marca final.
constexpr size_t BEAM_TEST_BITS = 16;
constexpr size_t BEAM_TEST_LENGTH = 2 + 2 * BEAM_TEST_BITS + 1;

constexpr leds::Color OFF = {0, 0, 0};
constexpr leds::Color GREEN = {0, 255, 0};
constexpr leds::Color WHITE = {255, 255, 255};
constexpr leds::Color LED_COLORS[] = {
    {255, 0, 0}, {0, 255, 0}, {0, 0, 255}, WHITE};
constexpr size_t LED_COLOR_STEPS = sizeof(LED_COLORS) / sizeof(LED_COLORS[0]);

constexpr const char *HELP =
    "Bring-up por bloques (F1.1). Cada prueba termina con 'RESULT <bloque> "
    "PASS|FAIL'.\r\n"
    "  info              chip, MAC, motivo del reinicio e init() de cada "
    "módulo\r\n"
    "  sum               resumen de resultados\r\n"
    "  stop              cancela la prueba en curso\r\n"
    "  btn               presionar los 7 botones (30 s)\r\n"
    "  led               secuencia R/G/B/W + cada LED; confirmar con A/B o "
    "s/n\r\n"
    "  led R G B [br]    color fijo (0-255) para medir consumo; 'led off'\r\n"
    "  acc               WHO_AM_I, |g| en reposo e INT1 al sacudir (5 s)\r\n"
    "  i2c [addr]        escaneo del bus I2C; PASS si responde addr (sin "
    "addr:\r\n"
    "                    el LIS2DH)\r\n"
    "  oled [addr]       SSD1306 128x64 (0x3C): init, pantalla completa y\r\n"
    "                    tablero; confirmar con A/B o s/n\r\n"
    "  gfx [rot] [inv]   escena de prueba del framebuffer en la SSD1306\r\n"
    "                    (rot 0/90/180/270, inv 0/1)\r\n"
    "  bus [n] [addr]    estrés I2C/SPI alternado, n ciclos (10000); addr =\r\n"
    "                    verificar con el ACK de otro dispositivo (sin "
    "LIS2DH)\r\n"
    "  epd               BUSY/RST, test pattern y duración del refresco\r\n"
    "  irrx [s]          escucha IR s segundos (20): tramas, ruido, "
    "pérdidas\r\n"
    "  irtx [n]          envía n tramas de prueba (20) para 'irrx' en otro "
    "badge\r\n"
    "  part              tabla de particiones, uso de NVS y de LittleFS\r\n"
    "  fs                archivos de LittleFS\r\n"
    "  fs test [n]       n ciclos (100) de guardar/leer/verificar + NVS\r\n"
    "  fs stress         guarda sin parar hasta 'stop' o un corte de "
    "energía\r\n"
    "  fs check          verifica lo que dejó 'fs stress' tras el corte\r\n"
    "  fs clean          borra los archivos de prueba\r\n"
    "  fx                demo de led_fx: ola, radar, gol, error y carga;\r\n"
    "                    confirmar con A/B o s/n\r\n"
    "  fx <efecto> [br]  wave|radar|goal|error|load en segundo plano; 'fx "
    "off'\r\n"
    "  fx stat           efecto, brillo, mA estimados y peor update()\r\n"
    "  ui                pila de apps, pantalla y tiempos de la UI (F2.5)\r\n"
    "  ui bat <0-100|-1> batería de la barra de estado (-1 = desconocida)\r\n"
    "  ui ir <0|1>       icono de puerto IR activo\r\n"
    "  ui time <h> <m>   hora de la barra de estado\r\n"
    "  ui shot           captura de la pantalla en hex (tools/ui_shot.py)\r\n"
    "  key <botón> [ms]  simula up|down|left|right|a|b|boot; ms >= 800 =\r\n"
    "                    pulsación larga\r\n"
    "  card              mi estampa (gafete) y el catálogo de selecciones y\r\n"
    "                    posiciones\r\n"
    "  card nick <texto> nickname (hasta 16 B de UTF-8, admite espacios)\r\n"
    "  card team|pos <n> selección o posición del catálogo (-1 = ninguna)\r\n"
    "  card no <n>       dorsal (0 = sin dorsal; lo fijará la provisión)\r\n"
    "  card reset        borra card.bin y vuelve a la estampa por omisión\r\n"
    "  pwr cpu <MHz>     frecuencia de CPU (80/160/240)\r\n"
    "  pwr light|deep <s> duerme s segundos tras 10 s para desconectar el "
    "USB\r\n";

// Resultados del init() de cada módulo (recordModule).
struct ModuleStatus {
  const char *name;
  bool ok;
};
ModuleStatus modules[bc::MAX_MODULES];
size_t moduleCount = 0;

// --- Estado de la prueba activa ---------------------------------------------
Test active = NONE;
// La UI queda en pausa mientras hay una prueba activa o mientras `gfx` o
// `led R G B` dejan su imagen o su color (hasta el siguiente comando).
bool holdUi = false;
uint32_t startedAt = 0; // millis() al iniciar (o al reiniciar la espera)
uint32_t timeoutMs = 0; // Duración máxima de la espera actual

// btn
uint8_t seenMask = 0;

// led / oled: esperan la confirmación visual del operador
bool awaitingConfirm = false;

// led
size_t ledStep = 0;
uint32_t ledStepAt = 0;
bool ledShowOk = true;

// oled
uint8_t oledAddr = 0;

// acc
bool accelStaticOk = false;
int32_t gravityMg = 0;
uint32_t motions = 0;

// bus
uint32_t busTarget = 0;
uint32_t busDone = 0;
uint32_t busFailures = 0;
uint8_t busProbeAddr = 0; // 0 = verificar registros del LIS2DH

// epd
uint8_t epdFrame[epaper::frameSize(cfg::epaper::WIDTH, cfg::epaper::HEIGHT)];
int32_t refreshMs = -1;

// irrx / irtx
uint32_t irFrames = 0;
uint32_t irValid = 0;
uint32_t irLost = 0;
uint32_t irGlitches = 0;
int16_t irLastSeq = -1;
uint32_t irTarget = 0;
uint32_t irSent = 0;
uint32_t irSentAt = 0;

// pwr
bool pwrDeep = false;
uint32_t pwrSeconds = 0;

// fs
uint8_t fsData[bc::FS_TEST_BYTES];
uint8_t fsRead[bc::FS_TEST_BYTES];
uint32_t fsSeq = 0;

// --- Utilidades --------------------------------------------------------------
void start(Test test, uint32_t timeout) {
  active = test;
  startedAt = millis();
  timeoutMs = timeout;
}

bool expired() { return millis() - startedAt >= timeoutMs; }

void finish(bool pass, const char *fmt, ...) {
  char detail[96];
  va_list args;
  va_start(args, fmt);
  vsnprintf(detail, sizeof(detail), fmt, args);
  va_end(args);
  results[active] = pass ? PASS : FAIL;
  Serial.printf("RESULT %s %s %s\r\n", NAMES[active], pass ? "PASS" : "FAIL",
                detail);
  active = NONE;
  awaitingConfirm = false;
}

void askConfirm(const char *question) {
  awaitingConfirm = true;
  start(active, bc::CONFIRM_TIMEOUT_MS);
  Serial.printf("%s A o 's' = sí, B o 'n' = no\r\n", question);
}

// También detiene el efecto de led_fx que hubiera en segundo plano, para que
// no pise los colores de las pruebas que usan leds:: directamente.
void ledsOff() { led_fx::stop(); }

void listButtons(uint8_t mask, char *out, size_t size) {
  out[0] = '\0';
  for (size_t i = 0; i < BUTTON_COUNT; ++i) {
    if (mask & (1u << i)) {
      strlcat(out, buttons::name(static_cast<buttons::Id>(i)), size);
      strlcat(out, " ", size);
    }
  }
}

const char *resetReasonName(esp_reset_reason_t reason) {
  switch (reason) {
  case ESP_RST_POWERON:
    return "POWERON";
  case ESP_RST_EXT:
    return "EXT";
  case ESP_RST_SW:
    return "SW";
  case ESP_RST_PANIC:
    return "PANIC";
  case ESP_RST_INT_WDT:
  case ESP_RST_TASK_WDT:
  case ESP_RST_WDT:
    return "WDT";
  case ESP_RST_DEEPSLEEP:
    return "DEEPSLEEP";
  case ESP_RST_BROWNOUT:
    return "BROWNOUT";
  case ESP_RST_USB:
    return "USB";
  default:
    return "OTRO";
  }
}

// --- info / sum --------------------------------------------------------------
void printInfo() {
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA); // La misma que reporta esptool
  const esp_reset_reason_t reason = esp_reset_reason();
  Serial.printf("INFO fw=%s chip=%s rev=%u cpu=%luMHz flash=%luMB heap=%lu "
                "mac=%02X:%02X:%02X:%02X:%02X:%02X reset=%s(%d) acc=0x%02X "
                "uptime=%lus eventos_perdidos=%lu\r\n",
                cfg::fw::VERSION, ESP.getChipModel(), ESP.getChipRevision(),
                static_cast<unsigned long>(getCpuFrequencyMhz()),
                static_cast<unsigned long>(ESP.getFlashChipSize() >> 20),
                static_cast<unsigned long>(ESP.getFreeHeap()), mac[0], mac[1],
                mac[2], mac[3], mac[4], mac[5], resetReasonName(reason),
                static_cast<int>(reason), accelerometer::address(),
                static_cast<unsigned long>(millis() / 1000),
                static_cast<unsigned long>(event_bus::droppedCount()));
  Serial.print("MODULOS");
  for (size_t i = 0; i < moduleCount; ++i) {
    Serial.printf(" %s=%s", modules[i].name, modules[i].ok ? "OK" : "FALLO");
  }
  Serial.print("\r\n");
}

void printSummary() {
  for (size_t test = BTN; test < PWR; ++test) {
    Serial.printf("  %-5s %s\r\n", NAMES[test], RESULT_NAMES[results[test]]);
  }
}

// --- btn ---------------------------------------------------------------------
void startButtons() {
  uint8_t stuck = 0;
  for (size_t i = 0; i < BUTTON_COUNT; ++i) {
    if (buttons::isPressed(static_cast<buttons::Id>(i))) {
      stuck |= 1u << i;
    }
  }
  if (stuck != 0) {
    char names[48];
    listButtons(stuck, names, sizeof(names));
    Serial.printf("  aviso: presionados al iniciar (¿en corto?): %s\r\n",
                  names);
  }
  ledsOff();
  seenMask = 0;
  Serial.printf(
      "Presiona los %u botones (UP DOWN LEFT RIGHT A B BOOT), %lu s\r\n",
      static_cast<unsigned>(BUTTON_COUNT),
      static_cast<unsigned long>(bc::BUTTON_TEST_MS / 1000));
  start(BTN, bc::BUTTON_TEST_MS);
}

void onButtonInTest(buttons::Id id) {
  const uint8_t bit = 1u << static_cast<uint8_t>(id);
  if (seenMask & bit) {
    return;
  }
  seenMask |= bit;
  leds::setPixel(static_cast<size_t>(id) % leds::count(), GREEN);
  leds::show();
  Serial.printf("  %s ok (%d/%u)\r\n", buttons::name(id),
                __builtin_popcount(seenMask),
                static_cast<unsigned>(BUTTON_COUNT));
  if (seenMask == ALL_BUTTONS) {
    ledsOff();
    finish(true, "7/7");
  }
}

void updateButtons() {
  if (expired()) {
    char missing[48];
    listButtons(ALL_BUTTONS & ~seenMask, missing, sizeof(missing));
    ledsOff();
    finish(false, "faltan: %s", missing);
  }
}

// --- led ---------------------------------------------------------------------
void startLeds() {
  ledsOff();
  ledStep = 0;
  ledStepAt = millis() - bc::LED_STEP_MS; // Primer paso de inmediato
  ledShowOk = true;
  leds::setBrightness(
      cfg::leds::DEFAULT_BRIGHTNESS); // Por si quedó de `led R G B br`
  Serial.println("Observa los LEDs: rojo, verde, azul, blanco y luego uno por "
                 "uno (D6..D11)");
  start(LED, 0);
}

void updateLeds() {
  if (millis() - ledStepAt < bc::LED_STEP_MS) {
    return;
  }
  ledStepAt = millis();
  leds::clear();
  if (ledStep < LED_COLOR_STEPS) {
    leds::fill(LED_COLORS[ledStep]);
  } else if (ledStep < LED_COLOR_STEPS + leds::count()) {
    leds::setPixel(ledStep - LED_COLOR_STEPS, WHITE);
  } else {
    askConfirm("¿Se vieron bien todos los colores y los 6 LEDs?");
  }
  ledShowOk &= leds::show();
  ++ledStep;
}

void setLedColor(long r, long g, long b, long brightness) {
  ledsOff();
  holdUi = true; // Sin destellos de la UI mientras se mide
  leds::setBrightness(constrain(brightness, 0, 255));
  leds::fill({static_cast<uint8_t>(constrain(r, 0, 255)),
              static_cast<uint8_t>(constrain(g, 0, 255)),
              static_cast<uint8_t>(constrain(b, 0, 255))});
  Serial.println(leds::show() ? "OK" : "ERR rmtWrite");
}

// --- acc ---------------------------------------------------------------------
void startAccel() {
  start(ACC, bc::MOTION_TEST_MS);
  if (!accelerometer::isPresent()) {
    finish(false, "LIS2DH no responde en 0x18/0x19");
    return;
  }
  accelerometer::Sample s = {};
  const bool configOk = accelerometer::verifyConfig();
  const bool readOk = accelerometer::read(s);
  gravityMg = lroundf(sqrtf(static_cast<float>(s.xMg) * s.xMg +
                            static_cast<float>(s.yMg) * s.yMg +
                            static_cast<float>(s.zMg) * s.zMg));
  accelStaticOk = configOk && readOk && gravityMg >= bc::GRAVITY_MIN_MG &&
                  gravityMg <= bc::GRAVITY_MAX_MG;
  Serial.printf("  addr=0x%02X config=%s x=%d y=%d z=%d |g|=%ld mg\r\n",
                accelerometer::address(), configOk ? "ok" : "MAL", s.xMg, s.yMg,
                s.zMg, static_cast<long>(gravityMg));
  motions = 0;
  Serial.printf("Sacude el badge (%lu s) para probar INT1\r\n",
                static_cast<unsigned long>(bc::MOTION_TEST_MS / 1000));
}

void updateAccel() {
  if (expired()) {
    finish(accelStaticOk && motions > 0, "addr=0x%02X |g|=%ld mg int1=%lu",
           accelerometer::address(), static_cast<long>(gravityMg),
           static_cast<unsigned long>(motions));
  }
}

// --- i2c ---------------------------------------------------------------------
// expected = 0: PASS si responde el LIS2DH (PCB); si no, esa dirección.
void runI2cScan(uint8_t expected) {
  start(I2C, 0);
  if (!shared_bus::acquire(shared_bus::Mode::I2C)) {
    finish(false, "no se obtuvo el bus");
    return;
  }
  char found[80] = "";
  bool expectedFound = false;
  for (uint8_t addr = 0x08; addr < 0x78; ++addr) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() != 0) {
      continue;
    }
    char hex[8];
    snprintf(hex, sizeof(hex), "0x%02X ", addr);
    strlcat(found, hex, sizeof(found));
    if (expected != 0) {
      expectedFound |= addr == expected;
    } else {
      for (uint8_t candidate : cfg::accel::I2C_ADDRESSES) {
        expectedFound |= addr == candidate;
      }
    }
  }
  shared_bus::release();
  char target[8] = "LIS2DH";
  if (expected != 0) {
    snprintf(target, sizeof(target), "0x%02X", expected);
  }
  finish(expectedFound, "dispositivos: %s(esperado %s)",
         found[0] ? found : "ninguno ", target);
}

// --- oled --------------------------------------------------------------------
// Valida que el controlador acepte (ACK) la inicialización y la RAM; la
// imagen la confirma el operador. El driver es peripherals/oled (también lo
// usa la UI, que queda en pausa durante la prueba).
constexpr uint16_t OLED_W = cfg::oled::WIDTH;
constexpr uint16_t OLED_H = cfg::oled::HEIGHT;

// La imagen se dibuja con gfx::Framebuffer (blanco = píxel encendido).
uint8_t oledBuffer[(OLED_W + 7) / 8 * OLED_H];

// Tablero de 8x8 px en la RAM (aún oculto por "todo encendido"): valida la
// escritura y el direccionamiento.
bool oledWriteCheckerboard() {
  gfx::Framebuffer fb(oledBuffer, OLED_W, OLED_H);
  fb.fill(gfx::Color::Black);
  for (int16_t y = 0; y < fb.height(); y += 8) {
    for (int16_t x = (y / 8) % 2 * 8; x < fb.width(); x += 16) {
      fb.fillRect(x, y, 8, 8, gfx::Color::White);
    }
  }
  return oled::writeFrame(oledBuffer);
}

void startOled(uint8_t addr) {
  start(OLED, bc::OLED_STEP_MS);
  oledAddr = addr;
  if (!oled::init(addr) || !oled::setAllOn(true)) {
    finish(false, "0x%02X no acepta la inicialización (¿hay una SSD1306?)",
           addr);
    return;
  }
  if (!oledWriteCheckerboard()) {
    finish(false, "0x%02X dejó de responder al escribir la RAM", addr);
    return;
  }
  Serial.println("Observa la pantalla: toda encendida y luego un tablero de "
                 "cuadros de 8 px");
}

void updateOled() {
  if (!expired()) {
    return;
  }
  if (!oled::setAllOn(false)) {
    finish(false, "0x%02X dejó de responder", oledAddr);
    return;
  }
  askConfirm("¿Se vio toda la pantalla encendida y luego el tablero?");
}

// Respuesta del operador a `led`, `oled` o `fx`; answered = false si no
// contestó.
void finishVisual(bool answered, bool looksRight) {
  bool hardwareOk = true;
  if (active == LED || active == FX) {
    ledsOff();
    hardwareOk = active == FX || ledShowOk;
  } else {
    hardwareOk = oled::setPower(false);
  }
  if (!hardwareOk) {
    finish(false, active == LED ? "rmtWrite falló" : "sin ACK al apagar");
  } else if (!answered) {
    finish(false, "sin confirmación del operador");
  } else {
    finish(looksRight, looksRight ? "visual ok" : "el operador reportó falla");
  }
}

// --- gfx ---------------------------------------------------------------------
// Escena de prueba del framebuffer (F2.2) en la SSD1306. No es un bloque de
// QA (eso es `oled`): la imagen queda en pantalla hasta el siguiente comando.
// clang-format off
constexpr uint8_t BALL[] = { // 16x16, 1 = tinta
    0b00000111, 0b11100000,
    0b00011001, 0b10011000,
    0b00100011, 0b11000100,
    0b01000011, 0b11000010,
    0b01000001, 0b10000010,
    0b10010000, 0b00001001,
    0b10111000, 0b00011101,
    0b10111000, 0b00011101,
    0b10010000, 0b00001001,
    0b10000001, 0b10000001,
    0b01000011, 0b11000010,
    0b01000011, 0b11000010,
    0b00100001, 0b10000100,
    0b00011000, 0b00011000,
    0b00000111, 0b11100000,
    0b00000000, 0b00000000,
};
// clang-format on

// Cabe en 128x64 y en 64x128 (rotada 90/270).
void drawTestScene(gfx::Framebuffer &fb, long rotation) {
  using gfx::Color;
  const gfx::Font &font = gfx::FONT_6X10;
  const int16_t w = fb.width();
  const int16_t h = fb.height();
  auto centered = [&](int16_t y, const char *text, Color color) {
    const int16_t x = (w - gfx::Framebuffer::textWidth(text, font)) / 2;
    fb.drawText(x, y, text, font, color);
  };
  fb.fill(Color::Black);
  fb.drawRect(0, 0, w, h, Color::White);
  fb.fillRect(0, 0, 4, 4, Color::White); // Origen lógico
  centered(2, "BugCon 26", Color::White);
  centered(12, "¡Ñandú!", Color::White);
  centered(22, "¿Pingüino?", Color::White);
  fb.fillRect(2, 33, w - 4, 11, Color::White);
  centered(34, "GOL", Color::Black);
  fb.drawRect(w / 2 - 16, 30, 32, 17, Color::Invert); // Cruza la barra
  fb.drawBitmap(4, h - 20, BALL, 16, 16, Color::White);
  fb.drawLine(24, 48, 40, 60, Color::White);
  fb.drawLine(24, 60, 40, 48, Color::White);
  char label[8];
  snprintf(label, sizeof(label), "R%ld", rotation);
  fb.drawText(w - gfx::Framebuffer::textWidth(label, font) - 3, h - 12, label,
              font, Color::White);
}

void runGfx(long rotation, bool inverted) {
  if (rotation != 0 && rotation != 90 && rotation != 180 && rotation != 270) {
    Serial.println("ERR rotación inválida (0, 90, 180 o 270)");
    return;
  }
  gfx::Framebuffer fb(oledBuffer, OLED_W, OLED_H,
                      static_cast<gfx::Rotation>(rotation / 90), inverted);
  const uint32_t drawStart = micros();
  drawTestScene(fb, rotation);
  const uint32_t drawUs = micros() - drawStart;
  if (!oled::init() || !oled::writeFrame(oledBuffer)) {
    Serial.printf("ERR la SSD1306 no responde en 0x%02X\r\n",
                  cfg::oled::ADDRESS);
    return;
  }
  holdUi = true; // La escena queda hasta el siguiente comando
  Serial.printf("OK %dx%d rot=%ld inv=%d dibujo=%lu us\r\n", fb.width(),
                fb.height(), rotation, inverted,
                static_cast<unsigned long>(drawUs));
}

// --- bus ---------------------------------------------------------------------
// Tráfico SPI real en IO15/IO16 con CS# de la e-paper en alto (el panel lo
// ignora, pero el LIS2DH y el SAO ven moverse las líneas).
bool spiBurst() {
  static const uint8_t pattern[] = {0x00, 0xFF, 0xAA, 0x55,
                                    0x0F, 0xF0, 0x33, 0xCC};
  if (!shared_bus::acquire(shared_bus::Mode::SPI)) {
    return false;
  }
  SPI.beginTransaction(
      SPISettings(cfg::epaper::SPI_FREQ_HZ, MSBFIRST, SPI_MODE0));
  SPI.writeBytes(pattern, sizeof(pattern));
  SPI.endTransaction();
  shared_bus::release();
  return true;
}

// Solo ACK: más débil que releer registros, pero sirve con cualquier
// dispositivo (SAO, o un módulo I2C en el DevKit).
bool i2cAck(uint8_t addr) {
  if (!shared_bus::acquire(shared_bus::Mode::I2C)) {
    return false;
  }
  Wire.beginTransmission(addr);
  const bool ack = Wire.endTransmission() == 0;
  shared_bus::release();
  return ack;
}

void startBus(uint32_t cycles, uint8_t probeAddr) {
  start(BUS, 0);
  if (probeAddr == 0 && !accelerometer::isPresent()) {
    finish(false, "sin LIS2DH; usa 'bus <n> <addr>' con otro dispositivo");
    return;
  }
  if (probeAddr != 0 && !i2cAck(probeAddr)) {
    finish(false, "0x%02X no responde", probeAddr);
    return;
  }
  busTarget = cycles;
  busDone = 0;
  busFailures = 0;
  busProbeAddr = probeAddr;
  if (probeAddr == 0) {
    Serial.printf("Estrés del bus: %lu ciclos SPI -> I2C (registros del "
                  "LIS2DH)\r\n",
                  static_cast<unsigned long>(cycles));
  } else {
    Serial.printf("Estrés del bus: %lu ciclos SPI -> I2C (ACK de 0x%02X)\r\n",
                  static_cast<unsigned long>(cycles), probeAddr);
  }
}

void updateBus() {
  const uint32_t sliceStart = millis();
  while (busDone < busTarget && millis() - sliceStart < bc::BUS_SLICE_MS) {
    // Primero el tráfico SPI, después se verifica que el I2C sobrevivió.
    const bool spiOk = spiBurst();
    const bool i2cOk = busProbeAddr == 0 ? accelerometer::verifyConfig()
                                         : i2cAck(busProbeAddr);
    if (!spiOk || !i2cOk) {
      if (++busFailures <= 5) {
        Serial.printf("  falla en el ciclo %lu\r\n",
                      static_cast<unsigned long>(busDone));
      }
    }
    if (++busDone % 1000 == 0) {
      Serial.printf("  %lu/%lu fallas=%lu\r\n",
                    static_cast<unsigned long>(busDone),
                    static_cast<unsigned long>(busTarget),
                    static_cast<unsigned long>(busFailures));
    }
  }
  if (busDone >= busTarget) {
    finish(busFailures == 0, "ciclos=%lu fallas=%lu",
           static_cast<unsigned long>(busDone),
           static_cast<unsigned long>(busFailures));
  }
}

// --- epd ---------------------------------------------------------------------
void startEpaper() {
  start(EPD, cfg::epaper::BUSY_TIMEOUT_MS + 1000);
  const epaper::BusyDiag diag = epaper::diagnoseBusy();
  Serial.printf(
      "  BUSY reposo=%d flotante=%s tras_reset=%d (nivel activo=%d)\r\n",
      diag.idle, diag.floating ? "si" : "no", diag.afterReset,
      cfg::epaper::BUSY_ACTIVE_LEVEL);
  if (diag.floating) {
    finish(false, "BUSY flotante: no hay panel o el FPC de J4 está suelto");
    return;
  }
  if (!epaper::init()) {
    finish(false, "BUSY no se libera tras el reset (tras_reset=%d)",
           diag.afterReset);
    return;
  }
  // Tablero de 16 px; la celda superior izquierda en negro marca el origen y
  // la orientación. 1 = blanco (formato del keychain).
  constexpr size_t rowBytes = (cfg::epaper::WIDTH + 7) / 8;
  for (size_t i = 0; i < sizeof(epdFrame); ++i) {
    const size_t row = i / rowBytes;
    const size_t col = i % rowBytes; // En bytes de 8 px
    epdFrame[i] = (row / 16 + col / 2) % 2 == 0 ? 0x00 : 0xFF;
  }
  refreshMs = -1;
  if (!epaper::writeFrame(epdFrame, sizeof(epdFrame)) ||
      !epaper::startRefresh()) {
    finish(false, "fallo SPI al escribir el patrón");
    return;
  }
  Serial.println("  patrón enviado, esperando el refresco...");
}

void updateEpaper() {
  if (refreshMs >= 0) {
    epaper::sleep();
    const bool inRange =
        refreshMs >= static_cast<int32_t>(bc::EPD_REFRESH_MIN_MS) &&
        refreshMs <= static_cast<int32_t>(bc::EPD_REFRESH_MAX_MS);
    finish(inRange, "refresco=%ld ms (esperado %lu-%lu)",
           static_cast<long>(refreshMs),
           static_cast<unsigned long>(bc::EPD_REFRESH_MIN_MS),
           static_cast<unsigned long>(bc::EPD_REFRESH_MAX_MS));
  } else if (expired()) {
    epaper::sleep();
    finish(false, "el refresco no terminó (BUSY atascado)");
  }
}

// --- irrx / irtx -------------------------------------------------------------
size_t buildBeamTest(uint8_t seq, uint16_t *out) {
  const uint16_t value = (seq << 8) | static_cast<uint8_t>(~seq);
  size_t n = 0;
  out[n++] = cfg::ir::BEAM_LEADER_MARK_US;
  out[n++] = cfg::ir::BEAM_LEADER_SPACE_US;
  for (int bit = BEAM_TEST_BITS - 1; bit >= 0; --bit) {
    out[n++] = cfg::ir::BEAM_BIT_MARK_US;
    out[n++] = (value >> bit) & 1 ? cfg::ir::BEAM_ONE_SPACE_US
                                  : cfg::ir::BEAM_ZERO_SPACE_US;
  }
  out[n++] = cfg::ir::BEAM_BIT_MARK_US;
  return n;
}

// Número de secuencia de una trama de prueba válida, o -1.
int decodeBeamTest(const uint16_t *d, size_t n) {
  if (n != BEAM_TEST_LENGTH || d[0] < cfg::ir::BEAM_LEADER_MIN_MARK_US) {
    return -1;
  }
  uint16_t value = 0;
  for (size_t bit = 0; bit < BEAM_TEST_BITS; ++bit) {
    value = (value << 1) | (d[3 + 2 * bit] >= cfg::ir::BEAM_ONE_MIN_SPACE_US);
  }
  const uint8_t seq = value >> 8;
  return static_cast<uint8_t>(value) == static_cast<uint8_t>(~seq) ? seq : -1;
}

void startIrRx(uint32_t seconds) {
  irFrames = irValid = irLost = irGlitches = 0;
  irLastSeq = -1;
  Serial.printf(
      "Escuchando IR %lu s (control remoto o 'irtx' en otro badge)\r\n",
      static_cast<unsigned long>(seconds));
  start(IRRX, seconds * 1000);
}

void finishIrRx() {
  finish(irFrames > 0, "tramas=%lu validas=%lu perdidas=%lu ruido=%lu",
         static_cast<unsigned long>(irFrames),
         static_cast<unsigned long>(irValid),
         static_cast<unsigned long>(irLost),
         static_cast<unsigned long>(irGlitches));
}

void onIrFrameInTest(const uint16_t *d, size_t n) {
  ++irFrames;
  for (size_t i = 0; i < n; ++i) {
    irGlitches += d[i] < cfg::ir::GLITCH_MAX_US;
  }
  const int seq = decodeBeamTest(d, n);
  if (seq >= 0) {
    // irtx empieza en 0: las secuencias saltadas son tramas perdidas.
    irLost += static_cast<uint8_t>(seq - irLastSeq - 1);
    irLastSeq = seq;
    ++irValid;
    Serial.printf("  BEAM seq=%d lider=%u/%u us\r\n", seq, d[0], d[1]);
    return;
  }
  Serial.printf("  trama n=%u:", static_cast<unsigned>(n));
  for (size_t i = 0; i < n && i < 16; ++i) {
    Serial.printf(" %u", d[i]);
  }
  Serial.println(n > 16 ? " ..." : "");
}

void startIrTx(uint32_t frames) {
  irTarget = frames;
  irSent = 0;
  irSentAt = millis() - bc::IR_TX_PERIOD_MS; // Primera trama de inmediato
  start(IRTX, 0);
}

void updateIrTx() {
  if (millis() - irSentAt < bc::IR_TX_PERIOD_MS) {
    return;
  }
  irSentAt = millis();
  uint16_t frame[BEAM_TEST_LENGTH];
  const size_t length = buildBeamTest(static_cast<uint8_t>(irSent), frame);
  ir_receiver::setEnabled(false); // Sin eco propio
  const bool ok = ir_transmitter::sendRaw(frame, length);
  ir_receiver::setEnabled(true);
  if (!ok) {
    finish(false, "LEDC no inicializado");
  } else if (++irSent >= irTarget) {
    finish(true, "enviadas=%lu (compara con 'irrx' del receptor)",
           static_cast<unsigned long>(irSent));
  }
}

// --- pwr ---------------------------------------------------------------------
void startPower(const char *mode, long value) {
  if (strcmp(mode, "cpu") == 0) {
    // El core también acepta divisores del cristal (40, 20, 10, 8… MHz),
    // pero por debajo de 80 MHz el USB nativo deja de responder y la consola
    // se pierde hasta un reset.
    const bool usbSafe = value == 80 || value == 160 || value == 240;
    Serial.println(usbSafe && setCpuFrequencyMhz(value)
                       ? "OK"
                       : "ERR frecuencia inválida (80, 160 o 240)");
    return;
  }
  if ((strcmp(mode, "light") != 0 && strcmp(mode, "deep") != 0) || value <= 0) {
    Serial.println("ERR uso: pwr cpu <MHz> | pwr light|deep <s>");
    return;
  }
  pwrDeep = strcmp(mode, "deep") == 0;
  pwrSeconds = value;
  Serial.printf("Desconecta el USB: %s sleep de %lu s en %lu s\r\n", mode,
                static_cast<unsigned long>(pwrSeconds),
                static_cast<unsigned long>(bc::PWR_UNPLUG_DELAY_MS / 1000));
  start(PWR, bc::PWR_UNPLUG_DELAY_MS);
}

void updatePower() {
  if (!expired()) {
    return;
  }
  active = NONE;
  if (led_fx::current() != led_fx::Effect::None) {
    ledsOff(); // Si no, el último cuadro queda encendido durante el sueño
  }
  app_manager::showRoot(); // El gafete es la última imagen (F2.11)
  epaper::sleep();         // Estado real de reposo; `epd` la reinicializa
  Serial.flush();
  esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(pwrSeconds) * 1000000ULL);
  if (pwrDeep) {
    esp_deep_sleep_start(); // Despierta con un reinicio (reset=DEEPSLEEP)
  }
  esp_light_sleep_start();
  Serial.println("despierto tras light sleep");
}

// --- part --------------------------------------------------------------------
// Tabla grabada en 0x8000 contra partitions.csv: detecta un badge flasheado
// con otra tabla (p. ej. la default_8MB del core, que no tiene "littlefs").
struct ExpectedPartition {
  const char *label;
  esp_partition_type_t type;
  esp_partition_subtype_t subtype;
};
const ExpectedPartition EXPECTED_PARTITIONS[] = {
    {"nvs", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS},
    {"otadata", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA},
    {"app0", ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0},
    {"app1", ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1},
    {cfg::storage::FS_LABEL, ESP_PARTITION_TYPE_DATA,
     ESP_PARTITION_SUBTYPE_DATA_LITTLEFS},
    {cfg::storage::VESTIDOR_LABEL, ESP_PARTITION_TYPE_DATA,
     static_cast<esp_partition_subtype_t>(cfg::storage::VESTIDOR_SUBTYPE)},
    {"coredump", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP},
};

void runPartitions() {
  start(PART, 0);
  const esp_partition_t *running = esp_ota_get_running_partition();
  // esp_partition_next() libera el iterador al llegar al final.
  for (esp_partition_iterator_t it = esp_partition_find(
           ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, nullptr);
       it != nullptr; it = esp_partition_next(it)) {
    const esp_partition_t *p = esp_partition_get(it);
    Serial.printf("  %-9s tipo=0x%02X sub=0x%02X 0x%06lX %5lu KB%s\r\n",
                  p->label, p->type, p->subtype,
                  static_cast<unsigned long>(p->address),
                  static_cast<unsigned long>(p->size / 1024),
                  p == running ? " (en uso)" : "");
  }

  char missing[48] = "";
  for (const ExpectedPartition &e : EXPECTED_PARTITIONS) {
    if (esp_partition_find_first(e.type, e.subtype, e.label) == nullptr) {
      strlcat(missing, e.label, sizeof(missing));
      strlcat(missing, " ", sizeof(missing));
    }
  }
  if (missing[0] != '\0') {
    finish(false, "faltan: %s(¿se grabó partitions.csv?)", missing);
    return;
  }

  // NVS: el core la inicializa antes de setup().
  nvs_stats_t nvs = {};
  const bool nvsOk = nvs_get_stats(nullptr, &nvs) == ESP_OK;
  Serial.printf("  nvs: %s, %u de %u entradas usadas\r\n",
                nvsOk ? "OK" : "FALLÓ", static_cast<unsigned>(nvs.used_entries),
                static_cast<unsigned>(nvs.total_entries));

  // LittleFS lo monta storage::init() al arrancar (y lo formatea si hace
  // falta: badge nuevo o sistema de archivos de otra tabla).
  size_t total = 0;
  size_t used = 0;
  const bool mounted = storage::fsInfo(total, used);
  finish(nvsOk && mounted, "fs=%s %u/%u KB%s", mounted ? "OK" : "FALLO",
         static_cast<unsigned>(used / 1024),
         static_cast<unsigned>(total / 1024),
         storage::formattedOnBoot() ? " (formateada al arrancar)" : "");
}

// --- fs ----------------------------------------------------------------------
// Registro de prueba: seq en los primeros 4 bytes y un patrón que depende de
// seq en el resto, para detectar mezclas de dos escrituras. NVS queda fuera
// de `fs stress`: un reinicio a media escritura de un blob lo borró por
// completo (sesión 8), así que NVS solo guarda datos que se escriben una vez.
constexpr const char *FS_TEST_FILE = "qa.bin";
constexpr const char *FS_TEST_KEY = "qa_seq";
constexpr uint16_t FS_TEST_VERSION = 1;

void fillPattern(uint8_t *buffer, uint32_t seq) {
  memcpy(buffer, &seq, sizeof(seq));
  for (size_t i = sizeof(seq); i < bc::FS_TEST_BYTES; ++i) {
    buffer[i] = static_cast<uint8_t>(seq * 7 + i);
  }
}

// Lee el registro de prueba; devuelve false si falta o no es coherente.
bool loadPattern(uint32_t &seq) {
  uint16_t version = 0;
  if (storage::load(FS_TEST_FILE, version, fsRead, sizeof(fsRead)) !=
          static_cast<int32_t>(bc::FS_TEST_BYTES) ||
      version != FS_TEST_VERSION) {
    return false;
  }
  memcpy(&seq, fsRead, sizeof(seq));
  fillPattern(fsData, seq);
  return memcmp(fsData, fsRead, bc::FS_TEST_BYTES) == 0;
}

bool savePattern(uint32_t seq) {
  fillPattern(fsData, seq);
  return storage::save(FS_TEST_FILE, FS_TEST_VERSION, fsData,
                       bc::FS_TEST_BYTES);
}

void listFiles() {
  size_t total = 0;
  size_t used = 0;
  if (!storage::fsInfo(total, used)) {
    Serial.println("ERR LittleFS no montado");
    return;
  }
  DIR *dir = opendir(cfg::storage::FS_BASE_PATH);
  size_t files = 0;
  for (dirent *entry = dir ? readdir(dir) : nullptr; entry != nullptr;
       entry = readdir(dir)) {
    char path[cfg::storage::MAX_PATH];
    const int n = snprintf(path, sizeof(path), "%s/%s",
                           cfg::storage::FS_BASE_PATH, entry->d_name);
    struct stat info = {};
    if (n < 0 || static_cast<size_t>(n) >= sizeof(path) ||
        stat(path, &info) != 0) {
      info.st_size = 0; // Nombre más largo que los del badge
    }
    Serial.printf("  %-24s %7lu B\r\n", entry->d_name,
                  static_cast<unsigned long>(info.st_size));
    ++files;
  }
  if (dir != nullptr) {
    closedir(dir);
  }
  Serial.printf("OK %u archivos, %u/%u KB%s\r\n", static_cast<unsigned>(files),
                static_cast<unsigned>(used / 1024),
                static_cast<unsigned>(total / 1024),
                storage::formattedOnBoot() ? " (formateada al arrancar)" : "");
}

void runFsTest(uint32_t cycles) {
  start(FS, 0);
  if (!storage::mounted()) {
    finish(false, "LittleFS no montado");
    return;
  }
  uint16_t version = 0;
  storage::remove(FS_TEST_FILE);
  if (storage::load(FS_TEST_FILE, version, fsRead, sizeof(fsRead)) != -1) {
    finish(false, "load de un archivo inexistente no falló");
    return;
  }
  uint32_t worstMs = 0;
  const uint32_t testStart = millis();
  for (uint32_t i = 1; i <= cycles; ++i) {
    const uint32_t saveStart = millis();
    if (!savePattern(i)) {
      finish(false, "falló save en el ciclo %lu",
             static_cast<unsigned long>(i));
      return;
    }
    worstMs = max(worstMs, millis() - saveStart);
    uint32_t seq = 0;
    if (!loadPattern(seq) || seq != i) {
      finish(false, "lectura distinta en el ciclo %lu",
             static_cast<unsigned long>(i));
      return;
    }
  }
  const uint32_t elapsed = millis() - testStart;
  // Un búfer chico no se desborda: load() lo rechaza.
  if (storage::load(FS_TEST_FILE, version, fsRead, bc::FS_TEST_BYTES - 1) !=
      -1) {
    finish(false, "load aceptó un búfer chico");
    return;
  }
  // NVS: ida y vuelta de un blob (distinto en cada corrida) y su borrado.
  const uint32_t nvsValue = esp_random();
  uint32_t nvsRead = 0;
  const bool nvsOk =
      storage::setBlob(FS_TEST_KEY, &nvsValue, sizeof(nvsValue)) &&
      storage::getBlob(FS_TEST_KEY, &nvsRead, sizeof(nvsRead)) &&
      nvsRead == nvsValue && storage::eraseKey(FS_TEST_KEY) &&
      !storage::getBlob(FS_TEST_KEY, &nvsRead, sizeof(nvsRead));
  storage::remove(FS_TEST_FILE);
  finish(nvsOk, "%lu ciclos de %u B, %lu ms/ciclo (peor save %lu ms) nvs=%s",
         static_cast<unsigned long>(cycles),
         static_cast<unsigned>(bc::FS_TEST_BYTES),
         static_cast<unsigned long>(elapsed / cycles),
         static_cast<unsigned long>(worstMs), nvsOk ? "OK" : "FALLO");
}

// Tras un corte: el archivo debe estar completo (versión anterior o nueva).
void runFsCheck() {
  start(FS, 0);
  if (!storage::exists(FS_TEST_FILE)) {
    finish(false, "no hay %s%s", FS_TEST_FILE,
           storage::formattedOnBoot() ? " (se formateó al arrancar)" : "");
    return;
  }
  uint32_t seq = 0;
  if (!loadPattern(seq)) {
    finish(false, "%s corrupto", FS_TEST_FILE);
    return;
  }
  finish(true, "seq=%lu", static_cast<unsigned long>(seq));
}

void startFsStress() {
  if (!storage::mounted()) {
    Serial.println("ERR LittleFS no montado");
    return;
  }
  fsSeq = 0;
  loadPattern(fsSeq); // Continúa la secuencia del último corte
  Serial.printf("OK guardando %s desde seq=%lu ('stop' o corta la energía)\r\n",
                FS_TEST_FILE, static_cast<unsigned long>(fsSeq + 1));
  start(FS, 0);
}

void updateFsStress() {
  if (!savePattern(fsSeq + 1)) {
    finish(false, "falló save en seq=%lu", static_cast<unsigned long>(fsSeq));
    return;
  }
  ++fsSeq;
}

void runFs(const char *mode, long cycles) {
  if (mode[0] == '\0') {
    listFiles();
  } else if (strcmp(mode, "test") == 0) {
    runFsTest(max(cycles, 1L));
  } else if (strcmp(mode, "stress") == 0) {
    startFsStress();
  } else if (strcmp(mode, "check") == 0) {
    runFsCheck();
  } else if (strcmp(mode, "clean") == 0) {
    storage::remove(FS_TEST_FILE);
    Serial.println("OK");
  } else {
    Serial.println("ERR usa: fs [test [n] | stress | check | clean]");
  }
}

// --- fx ----------------------------------------------------------------------
// Demo de ui/led_fx (F2.7) con confirmación visual. `fx <efecto>` deja el
// efecto en segundo plano y la consola sigue libre: así se ve que no bloquea.
constexpr led_fx::Effect FX_DEMO[] = {
    led_fx::Effect::Wave, led_fx::Effect::Radar, led_fx::Effect::Goal,
    led_fx::Effect::Error, led_fx::Effect::Loading};
constexpr size_t FX_DEMO_STEPS = sizeof(FX_DEMO) / sizeof(FX_DEMO[0]);
size_t fxStep = 0;

void printFxStats() {
  const led_fx::Stats s = led_fx::stats();
  Serial.printf("FX efecto=%s brillo=%u cuadro=%u mA~%u cuadros=%lu "
                "peor_update=%luus\r\n",
                led_fx::name(led_fx::current()), led_fx::brightness(),
                s.frameBrightness, s.estimatedMa,
                static_cast<unsigned long>(s.frames),
                static_cast<unsigned long>(s.maxUpdateUs));
}

void playFxStep() {
  Serial.printf("  %s\r\n", led_fx::name(FX_DEMO[fxStep]));
  led_fx::play(FX_DEMO[fxStep]);
  start(FX, bc::FX_DEMO_STEP_MS);
}

void startFxDemo() {
  Serial.println("Observa los LEDs: ola, radar, gol, error y carga");
  fxStep = 0;
  playFxStep();
}

void updateFxDemo() {
  // Los efectos de una vez (gol, error) terminan solos; los de bucle duran
  // FX_DEMO_STEP_MS.
  if (led_fx::current() != led_fx::Effect::None && !expired()) {
    return;
  }
  if (++fxStep < FX_DEMO_STEPS) {
    playFxStep();
    return;
  }
  led_fx::stop();
  printFxStats();
  askConfirm("¿Se vieron ola, radar, gol, error y carga?");
}

void runFx(const char *mode, long brightness) {
  if (strcmp(mode, "stat") == 0) {
    printFxStats();
    return;
  }
  for (size_t i = 0; i < static_cast<size_t>(led_fx::Effect::Count); ++i) {
    const auto fx = static_cast<led_fx::Effect>(i);
    if (strcmp(mode, led_fx::name(fx)) == 0) {
      if (brightness >= 0) {
        led_fx::setBrightness(constrain(brightness, 0, 255));
      }
      led_fx::play(fx); // "off" es Effect::None: apaga
      Serial.printf("OK %s brillo=%u (máx %u)\r\n", led_fx::name(fx),
                    led_fx::brightness(), cfg::leds::MAX_BRIGHTNESS);
      return;
    }
  }
  Serial.println("ERR uso: fx [wave|radar|goal|error|load|off [br] | stat]");
}

// --- ui / key ----------------------------------------------------------------
// Estado de ui/app_manager (F2.5). `led` es lo que tardó el LED en encenderse
// desde que se publicó ButtonPressed; desde el contacto físico se suman el
// antirrebote y hasta un periodo de sondeo de los botones.
void printUi() {
  char path[64] = "";
  for (size_t i = 0; i < app_manager::depth(); ++i) {
    if (i > 0) {
      strlcat(path, ">", sizeof(path));
    }
    strlcat(path, app_manager::at(i)->name, sizeof(path));
  }
  const app_manager::Stats s = app_manager::stats();
  Serial.printf("UI pila=%s pantalla=%s pausa=%s cuadros=%lu peor_dibujo=%luus "
                "peor_cuadro=%lums led=%lums peor_led=%lums (+%lu ms de "
                "botones)\r\n",
                path, s.display ? "oled" : "no",
                app_manager::paused() ? "si" : "no",
                static_cast<unsigned long>(s.frames),
                static_cast<unsigned long>(s.maxDrawUs),
                static_cast<unsigned long>(s.maxFrameMs),
                static_cast<unsigned long>(s.lastFeedbackMs),
                static_cast<unsigned long>(s.maxFeedbackMs),
                static_cast<unsigned long>(cfg::buttons::DEBOUNCE_MS +
                                           cfg::buttons::POLL_PERIOD_MS));
}

// Captura del último cuadro (`ui shot`): "SHOT <ancho> <alto>", una línea
// hex por fila (MSB = izquierda, 1 = tinta, como en la e-paper) y "OK".
// ../tools/ui_shot.py la convierte en PNG.
void printShot() {
  const gfx::Framebuffer &fb = app_manager::frame();
  Serial.printf("SHOT %d %d\r\n", fb.width(), fb.height());
  for (int16_t y = 0; y < fb.height(); ++y) {
    for (int16_t x = 0; x < fb.width(); x += 8) {
      uint8_t bits = 0;
      for (int16_t i = 0; i < 8; ++i) {
        bits = (bits << 1) | (x + i < fb.width() && !fb.getPixel(x + i, y));
      }
      Serial.printf("%02X", bits);
    }
    Serial.print("\r\n");
  }
  Serial.println("OK");
}

void runUi(const char *mode, size_t argc, long a, long b) {
  if (mode[0] == '\0') {
    printUi();
    return;
  }
  if (strcmp(mode, "shot") == 0 && argc == 2) {
    printShot();
    return;
  }
  if (strcmp(mode, "bat") == 0 && argc == 3) {
    app_manager::setBattery(constrain(a, -1L, 100L));
  } else if (strcmp(mode, "ir") == 0 && argc == 3) {
    app_manager::setIrActive(a != 0);
  } else if (strcmp(mode, "time") == 0 && argc == 4 && a >= 0 && a < 24 &&
             b >= 0 && b < 60) {
    app_manager::setClock(a, b);
  } else {
    Serial.println(
        "ERR uso: ui [bat <0-100|-1> | ir <0|1> | time <h> <m> | shot]");
    return;
  }
  Serial.println("OK");
}

// Simula un botón: el evento sigue el mismo camino que uno real (bus de
// eventos -> destello del LED -> app), así se prueba la UI por serie.
void injectKey(const char *name, long ms) {
  for (size_t i = 0; i < BUTTON_COUNT; ++i) {
    if (strcasecmp(name, buttons::name(static_cast<buttons::Id>(i))) != 0) {
      continue;
    }
    event_bus::publish(EventType::ButtonPressed, i, 0);
    if (ms >= static_cast<long>(cfg::buttons::LONG_PRESS_MS)) {
      event_bus::publish(EventType::ButtonLongPress, i, ms);
    }
    event_bus::publish(EventType::ButtonReleased, i, ms);
    Serial.println("OK");
    return;
  }
  Serial.println("ERR uso: key up|down|left|right|a|b|boot [ms]");
}

// --- card --------------------------------------------------------------------
// Edita la estampa que muestra el gafete (F2.11) hasta que existan NICK (F5.7)
// y la app Mi Estampa (F5.4).
void printCard() {
  const card::Card &mine = card::get();
  char nick[card::NICK_BYTES + 1];
  card::nickname(nick, sizeof(nick));
  const char *team = card::teamName(mine.team);
  const char *position = card::positionName(mine.position);
  Serial.printf("CARD nick=\"%s\" team=%d (%s) pos=%d (%s) no=%u\r\n", nick,
                mine.team == card::NONE ? -1 : mine.team,
                team != nullptr ? team : "ninguna",
                mine.position == card::NONE ? -1 : mine.position,
                position != nullptr ? position : "ninguna", mine.badgeNo);
  Serial.print("TEAMS");
  for (uint8_t i = 0; i < card::teamCount(); ++i) {
    Serial.printf(" %u=%s", i, card::teamName(i));
  }
  Serial.print("\r\nPOSITIONS");
  for (uint8_t i = 0; i < card::positionCount(); ++i) {
    Serial.printf(" %u=%s", i, card::positionName(i));
  }
  Serial.print("\r\n");
}

// -1 = ninguno; lo que no está en el catálogo lo rechaza card::set*().
uint8_t catalogIndex(long value) {
  return value < 0 ? card::NONE : static_cast<uint8_t>(min(value, 254L));
}

void runCard(const char *mode, size_t argc, long value, const char *nick) {
  if (mode[0] == '\0') {
    printCard();
    return;
  }
  bool ok = false;
  if (strcmp(mode, "nick") == 0 && argc >= 3) {
    ok = card::setNickname(nick);
  } else if (strcmp(mode, "team") == 0 && argc == 3) {
    ok = card::setTeam(catalogIndex(value));
  } else if (strcmp(mode, "pos") == 0 && argc == 3) {
    ok = card::setPosition(catalogIndex(value));
  } else if (strcmp(mode, "no") == 0 && argc == 3 && value >= 0 &&
             value <= 0xFFFF) {
    ok = card::setBadgeNo(value);
  } else if (strcmp(mode, "reset") == 0 && argc == 2) {
    ok = card::reset();
  } else {
    Serial.println("ERR uso: card [nick <texto> | team <n> | pos <n> | no <n> "
                   "| reset]");
    return;
  }
  if (!ok) {
    Serial.println("ERR valor no válido o no se pudo guardar");
    return;
  }
  app_manager::invalidate(); // El gafete muestra el cambio
  Serial.println("OK");
}

// --- Comandos ----------------------------------------------------------------
void stop() {
  if (active == NONE && led_fx::current() != led_fx::Effect::None) {
    ledsOff();
    Serial.println("OK efecto detenido");
  } else if (active == NONE) {
    Serial.println("OK sin prueba en curso");
  } else if (active == IRRX) {
    finishIrRx(); // Las estadísticas parciales sí sirven
  } else if (active == PWR) {
    active = NONE;
    Serial.println("OK sueño cancelado");
  } else if (active == FS) {
    active = NONE;
    Serial.printf("OK stress detenido en seq=%lu\r\n",
                  static_cast<unsigned long>(fsSeq));
  } else {
    ledsOff();
    if (active == OLED) {
      oled::setPower(false);
    }
    finish(false, "cancelada");
  }
}

// Número completo en decimal, 0x hex u octal; rechaza basura al final
// (p. ej. "8\x7f80" si la terminal envía la tecla de borrar).
bool parseNumber(const char *text, long &value) {
  char *end = nullptr;
  value = strtol(text, &end, 0);
  return end != text && *end == '\0';
}

void handleLine(char *line) {
  // `card nick` admite espacios: el texto se toma antes de cortar la línea.
  constexpr const char *NICK_PREFIX = "card nick ";
  char nick[bc::COMMAND_MAX] = "";
  if (strncmp(line, NICK_PREFIX, strlen(NICK_PREFIX)) == 0) {
    strlcpy(nick, line + strlen(NICK_PREFIX), sizeof(nick));
  }

  char *argv[MAX_ARGS];
  size_t argc = 0;
  for (char *tok = strtok(line, " \t"); tok != nullptr && argc < MAX_ARGS;
       tok = strtok(nullptr, " \t")) {
    argv[argc++] = tok;
  }
  if (argc == 0) {
    return;
  }
  const char *cmd = argv[0];
  holdUi = false;

  if (strcmp(cmd, "stop") == 0) {
    stop();
    return;
  }
  if (awaitingConfirm && (strcmp(cmd, "s") == 0 || strcmp(cmd, "n") == 0)) {
    finishVisual(true, cmd[0] == 's');
    return;
  }
  if (active != NONE) {
    Serial.printf("ERR prueba '%s' en curso (usa 'stop')\r\n", NAMES[active]);
    return;
  }

  // Todos los argumentos son números salvo el modo de `pwr`, `fs`, `fx`, `ui`
  // y `card`, el botón de `key`, `led off` y el texto de `card nick`.
  long numbers[MAX_ARGS] = {};
  const bool isCardNick =
      strcmp(cmd, "card") == 0 && argc > 1 && strcmp(argv[1], "nick") == 0;
  const size_t firstNumber =
      isCardNick ? argc
      : strcmp(cmd, "pwr") == 0 || strcmp(cmd, "fs") == 0 ||
              strcmp(cmd, "fx") == 0 || strcmp(cmd, "ui") == 0 ||
              strcmp(cmd, "key") == 0 || strcmp(cmd, "card") == 0 ||
              (strcmp(cmd, "led") == 0 && argc == 2 &&
               strcmp(argv[1], "off") == 0)
          ? 2
          : 1;
  for (size_t i = firstNumber; i < argc; ++i) {
    if (!parseNumber(argv[i], numbers[i])) {
      Serial.printf("ERR argumento inválido '%s' (usa 'help')\r\n", argv[i]);
      return;
    }
  }
  auto arg = [&](size_t i, long fallback) {
    return i < argc ? numbers[i] : fallback;
  };

  if (strcmp(cmd, "help") == 0) {
    Serial.print(HELP);
  } else if (strcmp(cmd, "info") == 0) {
    printInfo();
  } else if (strcmp(cmd, "sum") == 0) {
    printSummary();
  } else if (strcmp(cmd, "btn") == 0) {
    startButtons();
  } else if (strcmp(cmd, "led") == 0 && argc == 2 &&
             strcmp(argv[1], "off") == 0) {
    ledsOff();
    leds::setBrightness(cfg::leds::DEFAULT_BRIGHTNESS);
    Serial.println("OK");
  } else if (strcmp(cmd, "led") == 0 && argc >= 4) {
    setLedColor(arg(1, 0), arg(2, 0), arg(3, 0),
                arg(4, cfg::leds::DEFAULT_BRIGHTNESS));
  } else if (strcmp(cmd, "led") == 0) {
    startLeds();
  } else if (strcmp(cmd, "acc") == 0) {
    startAccel();
  } else if (strcmp(cmd, "i2c") == 0) {
    runI2cScan(constrain(arg(1, 0), 0L, 0x7FL));
  } else if (strcmp(cmd, "oled") == 0) {
    startOled(constrain(arg(1, cfg::oled::ADDRESS), 1L, 0x7FL));
  } else if (strcmp(cmd, "gfx") == 0) {
    runGfx(arg(1, 0), arg(2, 0) != 0);
  } else if (strcmp(cmd, "bus") == 0) {
    startBus(max(arg(1, bc::BUS_STRESS_CYCLES), 1L),
             constrain(arg(2, 0), 0L, 0x7FL));
  } else if (strcmp(cmd, "epd") == 0) {
    startEpaper();
  } else if (strcmp(cmd, "irrx") == 0) {
    startIrRx(max(arg(1, bc::IR_RX_TEST_MS / 1000), 1L));
  } else if (strcmp(cmd, "irtx") == 0) {
    startIrTx(max(arg(1, bc::IR_TX_FRAMES), 1L));
  } else if (strcmp(cmd, "part") == 0) {
    runPartitions();
  } else if (strcmp(cmd, "fs") == 0) {
    runFs(argc > 1 ? argv[1] : "", arg(2, bc::FS_TEST_CYCLES));
  } else if (strcmp(cmd, "fx") == 0 && argc == 1) {
    startFxDemo();
  } else if (strcmp(cmd, "fx") == 0) {
    runFx(argv[1], arg(2, -1));
  } else if (strcmp(cmd, "ui") == 0) {
    runUi(argc > 1 ? argv[1] : "", argc, arg(2, 0), arg(3, 0));
  } else if (strcmp(cmd, "key") == 0 && argc >= 2) {
    injectKey(argv[1], arg(2, 0));
  } else if (strcmp(cmd, "card") == 0) {
    runCard(argc > 1 ? argv[1] : "", argc, arg(2, 0), nick);
  } else if (strcmp(cmd, "pwr") == 0) {
    startPower(argc > 1 ? argv[1] : "", arg(2, 0));
  } else {
    Serial.printf("ERR comando desconocido '%s' (usa 'help')\r\n", cmd);
  }
}

void pollSerial() {
  static char line[bc::COMMAND_MAX];
  static size_t length = 0;
  static bool overflow = false; // Se descarta hasta el fin de la línea
  static uint8_t escape = 0;    // 1 = tras ESC, 2 = dentro de "ESC ["
  static bool hostConnected = false;
  static uint32_t connectedAt = 0;

  // Eco del log de arranque al abrir el puerto tras reenumerar (reset, deep
  // sleep, flasheo): llega en fragmentos y se pegaba al primer comando
  // (`info` -> "init leds ... info"). El host solo pide datos (tokens IN)
  // mientras tiene el puerto abierto; Serial.isConnected() no sirve porque
  // ya es true desde el arranque.
  const bool connectedNow = usb_serial_jtag_ll_get_intraw_mask() &
                            USB_SERIAL_JTAG_INTR_TOKEN_REC_IN_EP1;
  usb_serial_jtag_ll_clr_intsts_mask(USB_SERIAL_JTAG_INTR_TOKEN_REC_IN_EP1);
  if (connectedNow && !hostConnected) {
    connectedAt = millis();
    length = 0;
    overflow = false;
    escape = 0;
  }
  hostConnected = connectedNow;
  if (millis() - connectedAt < bc::HOST_CONNECT_GUARD_MS) {
    while (Serial.available() > 0) {
      Serial.read();
    }
    return;
  }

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
      if (ready) {
        handleLine(line);
        return; // Un comando por vuelta mantiene el loop ágil
      }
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

// --- Eventos -----------------------------------------------------------------
void onButtonPressed(const Event &event, void *) {
  const auto id = static_cast<buttons::Id>(event.source);
  if (active == BTN) {
    onButtonInTest(id);
  } else if (awaitingConfirm &&
             (id == buttons::Id::A || id == buttons::Id::B)) {
    finishVisual(true, id == buttons::Id::A);
  }
}

void onMotion(const Event &, void *) {
  if (active == ACC) {
    ++motions;
  }
}

void onIrFrame(const Event &, void *) {
  uint16_t durations[cfg::ir::MAX_PULSES];
  // Siempre se lee: así el receptor libera su búfer para la siguiente trama.
  const size_t length = ir_receiver::readFrame(durations, cfg::ir::MAX_PULSES);
  if (active == IRRX && length > 0) {
    onIrFrameInTest(durations, length);
  }
}

void onDisplayDone(const Event &event, void *) {
  if (active == EPD) {
    refreshMs = event.value;
  }
}

// --- Prueba activa -----------------------------------------------------------
void updateTest() {
  if (awaitingConfirm) {
    if (expired()) {
      finishVisual(false, false);
    }
    return;
  }
  switch (active) {
  case BTN:
    updateButtons();
    break;
  case LED:
    updateLeds();
    break;
  case ACC:
    updateAccel();
    break;
  case BUS:
    updateBus();
    break;
  case EPD:
    updateEpaper();
    break;
  case IRRX:
    if (expired()) {
      finishIrRx();
    }
    break;
  case IRTX:
    updateIrTx();
    break;
  case OLED:
    updateOled();
    break;
  case FS:
    updateFsStress();
    break;
  case FX:
    updateFxDemo();
    break;
  case PWR:
    updatePower();
    break;
  default:
    break;
  }
}

} // namespace

void recordModule(const char *name, bool ok) {
  if (moduleCount < bc::MAX_MODULES) {
    modules[moduleCount++] = {name, ok};
  }
}

bool init() {
  return event_bus::subscribe(EventType::ButtonPressed, onButtonPressed) &&
         event_bus::subscribe(EventType::MotionDetected, onMotion) &&
         event_bus::subscribe(EventType::IrFrameReceived, onIrFrame) &&
         event_bus::subscribe(EventType::DisplayRefreshDone, onDisplayDone);
}

void update() {
  pollSerial();
  updateTest();
  // Sin pausa, la UI respondería a los mismos botones y pisaría los LEDs y la
  // pantalla de la prueba.
  app_manager::setPaused(active != NONE || holdUi);
}

} // namespace bringup
