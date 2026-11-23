/**
 * @file bringup.cpp
 * @brief Implementación de la consola de bring-up por bloques.
 */
#include "bringup.h"

#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <atomic>
#include <dirent.h>
#include <driver/gpio.h>
#include <driver/pulse_cnt.h>
#include <errno.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_random.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <lwip/sockets.h>
#include <nvs.h>
#include <soc/gpio_periph.h>
#include <soc/io_mux_reg.h>
#include <stdarg.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../drivers/shared_bus.h"
#include "../games/engine.h"
#include "../gfx/framebuffer.h"
#include "../gfx/qr.h"
#include "../peripherals/buttons.h"
#include "../peripherals/epaper.h"
#include "../peripherals/ir_receiver.h"
#include "../peripherals/leds.h"
#include "../sensors/accelerometer.h"
#include "../services/album.h"
#include "../services/album_avatars.h"
#include "../services/battery.h"
#include "../services/card.h"
#include "../services/challenge_engine.h"
#include "../services/identity.h"
#include "../services/ir_codes.h"
#include "../services/ir_link.h"
#include "../services/ir_protocol.h"
#include "../services/ir_remote.h"
#include "../services/power.h"
#include "../services/sdr/esdr_burst_proto.h"
#include "../services/sdr/sdr_host.h"
#include "../services/sdr/sdr_rx.h"
#include "../services/secrets.h"
#include "../services/specials.h"
#include "../services/storage.h"
#include "../services/usb_protocol.h"
#include "../services/villa_tour.h"
#include "../services/wifi_config.h"
#include "../services/wifi_page.h"
#include "../ui/app_manager.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "cup.h"
#include "futbolito.h"
#include "laberinto.h"
#include "lowbattery.h"
#include "penalty.h"
#include "remote.h"

namespace bringup {
namespace {

namespace bc = cfg::bringup;

// Bloques en el orden del bring-up de la placa.
// PART revisa la tabla de particiones grabada y FS el almacenamiento.
// FX es la demo de ui/led_fx. IRLOOP, IRX e IRCAR son del enlace IR:
// lazo TX -> RX, intercambio completo contra el par virtual y portadora;
// IRTV pasa los códigos de TV por el mismo lazo.
// ALBUM es `album stress`/`album check` (cortes durante el alta).
// TAP es `acc game`: golpes del modo juego del acelerómetro.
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
  PART,
  FS,
  FX,
  IRLOOP,
  IRX,
  IRCAR,
  IRTV,
  ALBUM,
  TAP,
  PWR
};
constexpr const char *NAMES[] = {"-",    "btn",   "led",    "acc",  "i2c",
                                 "bus",  "epd",   "irrx",   "irtx", "part",
                                 "fs",   "fx",    "irloop", "irx",  "ircar",
                                 "irtv", "album", "tap",    "pwr"};

enum Result : uint8_t { NOT_RUN, PASS, FAIL };
constexpr const char *RESULT_NAMES[] = {"--", "PASS", "FAIL"};
Result results[PWR] = {};

constexpr size_t MAX_ARGS = 8; // `ir timing` lleva 5 números
constexpr size_t BUTTON_COUNT = static_cast<size_t>(buttons::Id::Count);
constexpr uint8_t ALL_BUTTONS = (1u << BUTTON_COUNT) - 1;

constexpr leds::Color OFF = {0, 0, 0};
constexpr leds::Color GREEN = {0, 255, 0};
constexpr leds::Color WHITE = {255, 255, 255};
constexpr leds::Color LED_COLORS[] = {
    {255, 0, 0}, {0, 255, 0}, {0, 0, 255}, WHITE};
constexpr size_t LED_COLOR_STEPS = sizeof(LED_COLORS) / sizeof(LED_COLORS[0]);

// Al abrir el puerto (N2: la consola es parte de los secretos). Ninguna
// línea empieza con OK/ERR: los clientes del protocolo la saltan como un log.
constexpr const char *BANNER =
    "\r\n"
    "  _____\r\n"
    " / ___ \\    Copa BugCon 2026\r\n"
    "| (o o) |   %s v%s\r\n"
    " \\_____/    Consola serie: escribe 'help'.\r\n"
    "            No todo lo que hay está en la ayuda...\r\n";

constexpr const char *HELP =
    "Bring-up por bloques. Cada prueba termina con 'RESULT <bloque> "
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
    "  acc sim <x> <y> <z>  lectura simulada en mg para quien lee el\r\n"
    "                    acelerómetro (sin sensor); 'acc sim' la quita\r\n"
    "  acc game [s] [n] [mg]  modo juego (100 Hz + click en Z) por s\r\n"
    "                    segundos (30); PASS si hubo n golpes (0) y volvió "
    "a\r\n"
    "                    10 Hz con INT1. mg = umbral (cfg::futbolito)\r\n"
    "  acc tap           simula un golpe (también durante 'acc game')\r\n"
    "  acc tap st        golpe eléctrico con el autotest del sensor (~380 "
    "mg\r\n"
    "                    en Z, durante 'acc game'; usa mg <= 368)\r\n"
    "  i2c [addr]        escaneo del bus I2C; PASS si responde addr (sin "
    "addr:\r\n"
    "                    el LIS2DH)\r\n"
    "  gfx [rot] [inv]   escena de prueba del framebuffer en la e-paper\r\n"
    "                    (rot 0/90/180/270, inv 0/1)\r\n"
    "  qr <L|M> <texto>  QR (versión <= 10) en la e-paper y sus módulos en "
    "hex\r\n"
    "  qr shot           captura de la e-paper tras 'qr' (tools/ui_shot.py)\r\n"
    "  bus [n] [addr]    estrés I2C/SPI alternado, n ciclos (10000); addr =\r\n"
    "                    verificar con el ACK de otro dispositivo (sin "
    "LIS2DH)\r\n"
    "  epd [n]           BUSY/RST, test pattern y duración del refresco; "
    "con\r\n"
    "                    n, además n cuadros por la UI (parcial y completo\r\n"
    "                    cada PARTIALS_PER_FULL) y uno en blanco al final\r\n"
    "                    para ver fantasmas\r\n"
    "  irrx [s]          escucha IR s segundos (20): tramas BugBeam, CRC, "
    "pérdidas,\r\n"
    "                    glitches y otros controles (protocolo, A y C como\r\n"
    "                    Flipper Zero)\r\n"
    "  sniff [s]         como irrx, con el volcado crudo de cada trama (us)\r\n"
    "  irtx [n] [B]      envía n tramas PING (20) de B bytes (16) para 'irrx' "
    "en\r\n"
    "                    otro badge\r\n"
    "  irloop [n] [B]    n tramas (50) por el lazo TX->RX: contenido y "
    "tiempos.\r\n"
    "                    DevKit: puente IO18-IO17 y 'ir carrier 0'\r\n"
    "  irx [n]           n intercambios completos (10) contra el par virtual "
    "'Eco'\r\n"
    "                    por el lazo, alternando quién busca; mide la "
    "duración\r\n"
    "  ircar [hz]        mide la portadora (36000) en el pin del LED con el "
    "PCNT\r\n"
    "                    y su ciclo de trabajo (33 %)\r\n"
    "  irtv              cada código de TV por el lazo TX->RX contra "
    "la\r\n"
    "                    base. DevKit: puente IO18-IO17 y 'ir carrier 0'\r\n"
    "  villa             maestro de villa (dorsal 901..910) y villas "
    "visitadas\r\n"
    "  ir                estado del enlace IR, contadores y Copa por IR\r\n"
    "  ir port <0|1>     puerto IR activo (10 min)\r\n"
    "  ir send|cancel    busca otro badge e intercambia / cancela\r\n"
    "  ir loop <0|1> [n] lazo con el par virtual 'Eco' (probar la UI con un\r\n"
    "                    solo badge: A+B en el gafete intercambia con Eco);\r\n"
    "                    n = dorsal del Eco (999; 901..910 = maestros)\r\n"
    "  ir echo           con 'ir loop 1': Eco busca (probar el puerto "
    "activo)\r\n"
    "  ir cupecho        con 'ir loop 1': el Eco de la Copa busca (probar "
    "Copa por IR > Esperar)\r\n"
    "  ir carrier <hz>   portadora (0 = sin portadora, para el puente)\r\n"
    "  ir tv [i]         lista los códigos de TV / envía el i con su "
    "portadora\r\n"
    "                    y mide su ciclo de trabajo (50 %)\r\n"
    "  ir remote [b [k]] marcas del control remoto / botones de la\r\n"
    "                    marca b / tiempos del botón k\r\n"
    "  ir replay <b> <k> envía el botón k de la marca b (un toque de A)\r\n"
    "  ir press <b> <k>  mantiene el botón k de la marca b (repite) hasta "
    "'ir release'\r\n"
    "  ir release        suelta el botón de 'ir press'\r\n"
    "  ir export <b>     la marca b en formato .ir de Flipper Zero\r\n"
    "  ir import ...     lo usa tools/ir_import.py para cargar un .ir\r\n"
    "  ir put <b> <k> <ver> <bytes> escribe un botón dañado (versión y bytes "
    "de "
    "relleno, sin validar)\r\n"
    "  ir brand add <nombre> | ir brand rm <b>  agrega/borra una marca "
    "propia\r\n"
    "  ir timing [lm ls m s0 s1] tiempos de símbolo en us; sin\r\n"
    "                    números vuelve a los de badge_config.h\r\n"
    "  part              tabla de particiones, uso de NVS y de LittleFS\r\n"
    "  fs                archivos de LittleFS\r\n"
    "  fs test [n]       n ciclos (100) de guardar/leer/verificar + NVS\r\n"
    "  fs stress         guarda sin parar hasta 'stop' o un corte de "
    "energía\r\n"
    "  fs check          verifica lo que dejó 'fs stress' tras el corte\r\n"
    "  fs clean          borra los archivos de prueba\r\n"
    "  fs rm <archivo>   borra un archivo (p. ej. tvgone.bin: vuelve el "
    "aviso)\r\n"
    "  fx                demo de led_fx: ola, radar, gol, error y carga;\r\n"
    "                    confirmar con A/B o s/n\r\n"
    "  fx <efecto> [br]  wave|radar|goal|error|load|meter|fill en segundo\r\n"
    "                    plano; 'fx off'\r\n"
    "  fx stat           efecto, brillo, mA estimados, peor update() y LED "
    "0\r\n"
    "  ui                pila de apps, pantalla y tiempos de la UI\r\n"
    "  ui bat <0-100|-1> batería de la barra de estado (-1 = desconocida)\r\n"
    "  ui ir <0|1>       icono de puerto IR activo\r\n"
    "  ui time <h> <m>   hora del reloj (sin fecha: el día E; TIME por USB)\r\n"
    "  ui shot           captura de la pantalla en hex (tools/ui_shot.py)\r\n"
    "  key <botón> [ms]  simula up|down|left|right|a|b|boot; ms >= 800 =\r\n"
    "                    pulsación larga; 'key a+b' = A y B juntos\r\n"
    "  key <botón> down|up  solo presionar o solo soltar (sostener A)\r\n"
    "  game              motor de juego: estado de la prueba, latencia "
    "del\r\n"
    "                    medidor y tiempo entre cuadros\r\n"
    "  game demo [seed]  abre la prueba del motor (un penal: A sostenido =\r\n"
    "                    medidor en los LEDs, 3 cuadros de tiro); sin seed, "
    "al azar\r\n"
    "  game rng <seed> [stream] [n]  n números (8) del RNG del motor "
    "(PCG32)\r\n"
    "  game pen [seed]   abre los penales; seed = la próxima tanda\r\n"
    "                    (solo sin provisión)\r\n"
    "  game rec          récords de los penales (games.bin)\r\n"
    "  game cup [seed]   abre la Copa BugCon; seed = el próximo "
    "partido\r\n"
    "  game fut [seed]   abre el futbolito; seed = el próximo "
    "partido\r\n"
    "  game lab [nivel]  abre el laberinto en ese nivel (sin nivel: la "
    "lista)\r\n"
    "  card              mi estampa (gafete) y el catálogo de villas y\r\n"
    "                    posiciones\r\n"
    "  card nick <texto> nickname (hasta 16 B de UTF-8, admite espacios)\r\n"
    "  card team|pos <n> villa o posición del catálogo (-1 = ninguna)\r\n"
    "  card no <n>       dorsal (0 = sin dorsal; lo fijará la provisión)\r\n"
    "  card avatar       el avatar que subió AVTR, en hex\r\n"
    "  card reset        borra card.bin y avatar.bin (estampa por omisión)\r\n"
    "  album             contador x/N, estampas por tipo, rareza y "
    "villa\r\n"
    "  album list        una línea por estampa, en orden de llegada\r\n"
    "  album add <no> [team] [rar]  estampa de asistente de prueba\r\n"
    "  album special <id> [rar]     estampa especial de prueba (sin\r\n"
    "                    provisionar)\r\n"
    "  album award [i]   catálogo de especiales con las que tengo; "
    "con\r\n"
    "                    i, gana la i-ésima (sin provisionar)\r\n"
    "  album forge <no>  estampa con firma inválida (rareza alterada)\r\n"
    "  album fill <n> [s] dorsales 1..n y especiales 1..s de prueba con un\r\n"
    "                    solo guardado (especiales: sin provisionar)\r\n"
    "  album stress      agrega estampas sin parar hasta 'stop', lleno o un\r\n"
    "                    corte de energía\r\n"
    "  album check       verifica lo que dejaron 'fill' y 'stress' tras el "
    "corte\r\n"
    "  album clear       borra album.bin y los avatares\r\n"
    "  album av [no]     avatares recibidos (dorsal, CRC, cubeta); con no, "
    "su\r\n"
    "                    imagen en hex\r\n"
    "  album avadd <no> [g]  avatar de prueba para el asistente no (patrón "
    "g)\r\n"
    "  album avfill [g]  avatar de prueba para cada asistente que no tenga\r\n"
    "  album avstress    guarda avatares de prueba sin parar hasta 'stop' o "
    "un\r\n"
    "                    corte; 'album avcheck' los verifica\r\n"
    "  album qr          texto del QR del álbum, versión y "
    "corrección\r\n"
    "  chal              retos de N3: estado de cada etapa, "
    "vestidor y\r\n"
    "                    tiros; la flag se prueba con FLAG <texto>\r\n"
    "  chal clear        borra los tiros recibidos (chal.bin)\r\n"
    "  chal add <x> <y>  guarda un tiro (y = 32 hex) si el vestidor lo "
    "valida\r\n"
    "  id                identidad: provisión, dorsal, id de la clave, "
    "MAC\r\n"
    "                    y mi estampa firmada en hex\r\n"
    "  id test           autoprueba HMAC-SHA256 (RFC 4231), firma y token\r\n"
    "  id token <no> <nonce>  mi token hacia el dorsal no con su nonce\r\n"
    "  id prov <no> <K_dev hex>  provisión de desarrollo (64 hex, a NVS)\r\n"
    "  id clear          borra la identidad de NVS (modo sin provisionar)\r\n"
    "  wifi              AP de configuración: SSID, contraseña, "
    "clientes,\r\n"
    "                    tiempo restante, radio y heap libre\r\n"
    "  wifi on|off       enciende o apaga el AP y el servidor HTTP\r\n"
    "  wifi http <M> <ruta> [hex]  petición al propio servidor (GET /card,\r\n"
    "                    POST /card + 48 B en hex); responde 'HTTP <hex>'\r\n"
    "  wifi dns <nombre> [tipo]  consulta al DNS del portal cautivo (tipo 1\r\n"
    "                    = A, 28 = AAAA); responde 'DNS <hex>'\r\n"
    "  sdr               receptor SDR: encendido, MHz y heap\r\n"
    "  sdr on|off        Wi-Fi en promiscuo (solo con USB, sin el AP)\r\n"
    "  sdr freq <MHz>    centro de canal 2412..2472\r\n"
    "  sdr gain auto|<i> AGC o índice fijo 0..79\r\n"
    "  sdr cap [n] [r]   ráfaga de n muestras (4096) a r = 80|40|16 MS/s\r\n"
    "  sdr tx [n]        n probe requests crudas (5) en el canal "
    "sintonizado\r\n"
    "  sdr raw [k]       primeras k muestras de la ráfaga: 'I Q ganancia'\r\n"
    "  sdr dump          la última ráfaga en hex con CRC32 (DUMP … / OK)\r\n"
    "  pwr               estado de energía, holds, ms sin entrada,\r\n"
    "                    ms en cada estado y light sleeps\r\n"
    "  pwr usb <0|1>     1 = light sleep aun con el cable USB (pruebas;\r\n"
    "                    al reabrir, el primer comando puede perderse)\r\n"
    "  pwr wake <gpio>   el próximo light sleep fuerza el pin a despertar:\r\n"
    "                    0 = BOOT (pull-down), 17 = IR (IO18 sin salida);\r\n"
    "                    en `pwr deep`, el ULP baja el botón\r\n"
    "  pwr bat [mAh]     pilas consumidas (uAh) y nivel; con mAh las fija\r\n"
    "  pwr low           aviso \"Cambia las pilas\" y deep sleep (brownout)\r\n"
    "  pwr cpu <MHz>     frecuencia de CPU (80/160/240)\r\n"
    "  pwr light|deep <s> duerme s segundos tras 10 s para desconectar el "
    "USB\r\n"
    "                    (deep: también despierta con un botón)\r\n"
    "Protocolo USB (en MAYÚSCULAS; services/usb_protocol.h): INFO,\r\n"
    "  UPLD <n> + imagen, SHOW <n>, READ <n>, CLR, DBG, PWR; QA (prueba de\r\n"
    "  producción; también A+B al encender) y QA GOLD (badge "
    "dorado)\r\n";

// Resultados del init() de cada módulo (recordModule).
struct ModuleStatus {
  const char *name;
  bool ok;
};
ModuleStatus modules[bc::MAX_MODULES];
size_t moduleCount = 0;

// --- Estado de la prueba activa ---------------------------------------------
Test active = NONE;
// La UI queda en pausa mientras hay una prueba activa o mientras `gfx`, `qr`
// o `led R G B` dejan su imagen o su color (hasta el siguiente comando).
bool holdUi = false;
uint32_t startedAt = 0; // millis() al iniciar (o al reiniciar la espera)
uint32_t timeoutMs = 0; // Duración máxima de la espera actual

// btn
uint8_t seenMask = 0;

// led / fx: esperan la confirmación visual del operador
bool awaitingConfirm = false;

// led
size_t ledStep = 0;
uint32_t ledStepAt = 0;
bool ledShowOk = true;

// acc
bool accelStaticOk = false;
int32_t gravityMg = 0;
uint32_t motions = 0;
uint32_t taps = 0;
uint32_t tapsExpected = 0;

// bus
uint32_t busTarget = 0;
uint32_t busDone = 0;
uint32_t busFailures = 0;
uint8_t busProbeAddr = 0; // 0 = verificar registros del LIS2DH

// epd, gfx y qr
constexpr uint16_t EPD_W = cfg::epaper::WIDTH;
constexpr uint16_t EPD_H = cfg::epaper::HEIGHT;
uint8_t epdFrame[epaper::frameSize(EPD_W, EPD_H)];
int32_t refreshMs = -1;
uint32_t epdBench = 0; // `epd <n>`: cuadros por mostrar con show() (0 = no)
bool benching = false;
uint32_t epdShown = 0;       // Cuadros del banco ya refrescados
uint32_t epdFullsAtShow = 0; // epaper::stats().full al pedir el cuadro
uint32_t partialMin = 0, partialMax = 0, partialSum = 0, partialCount = 0;
uint32_t benchFullMax = 0, benchFullCount = 0;

// irrx / irtx / sniff / irloop / irx / ircar
uint32_t irFrames = 0;
uint32_t irBeam = 0; // Tramas BugBeam válidas (irrx, irloop) o intercambios ok
uint32_t irBadCrc = 0;
uint32_t irLost = 0;
uint32_t irGlitchesAtStart = 0;
int16_t irLastSeq = -1;
bool irSniff = false;
uint32_t irTarget = 0;
uint32_t irSent = 0;
uint32_t irSentAt = 0;
size_t irBytes = 0;
bool irWaiting = false; // irloop: trama en el lazo; irx: intercambio en curso
ir_frame::Frame irExpected = {};
uint16_t irExpectedDurations[ir_frame::MAX_DURATIONS];
uint16_t irMaxMarkErr = 0;
uint16_t irMaxSpaceErr = 0;
uint32_t irMaxMs = 0;
uint32_t irSumMs = 0;
uint32_t irSessionsBefore = 0;
uint8_t irEchoKey[identity::KEY_BYTES]; // Para verificar a Eco en irx
bool irPreviousPort = false;
uint32_t irCarrierHz = 0;
uint32_t irPreviousCarrier = 0;
uint32_t irCarrierDuty = 0; // ircar: % en alto durante la marca
size_t irTvNext = 0;        // irtv: inicio del siguiente tramo en los tiempos
bool irTvOk = false;
pcnt_unit_handle_t pcntUnit = nullptr;
pcnt_channel_handle_t pcntChannel = nullptr;

// pwr
bool pwrDeep = false;
uint32_t pwrSeconds = 0;

// fs
uint8_t fsData[bc::FS_TEST_BYTES];
uint8_t fsRead[bc::FS_TEST_BYTES];
uint32_t fsSeq = 0;

// album
uint16_t albumNext = 0;    // Siguiente dorsal de `album stress`
bool avatarStress = false; // `album avstress`: albumNext es un índice del álbum

// --- Utilidades --------------------------------------------------------------
void start(Test test, uint32_t timeout) {
  active = test;
  startedAt = millis();
  timeoutMs = timeout;
}

bool expired() { return millis() - startedAt >= timeoutMs; }

void finish(bool pass, const char *fmt, ...) {
  char detail[128];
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

void printHex(const void *data, size_t length) {
  const uint8_t *bytes = static_cast<const uint8_t *>(data);
  for (size_t i = 0; i < length; ++i) {
    Serial.printf("%02X", bytes[i]);
  }
}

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
  Serial.printf("  addr=0x%02X modo=%s config=%s x=%d y=%d z=%d |g|=%ld mg\r\n",
                accelerometer::address(),
                accelerometer::gameMode() ? "juego(100Hz,click)"
                                          : "normal(10Hz,INT1)",
                configOk ? "ok" : "MAL", s.xMg, s.yMg, s.zMg,
                static_cast<long>(gravityMg));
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

// --- acc game (tap) ----------------------------------------------------------
// Golpes en la mesa (n = cuántos se dieron) o 0 al manipularlo. Al
// terminar o con `stop`, de vuelta a 10 Hz con INT1.
void startTap(uint32_t seconds, uint32_t expected, uint16_t thsMg) {
  start(TAP, seconds * 1000);
  taps = 0;
  tapsExpected = expected;
  if (!accelerometer::setGameMode(true, thsMg)) {
    finish(false, "sin sensor o error de I2C");
    return;
  }
  const bool configOk = accelerometer::verifyConfig();
  Serial.printf("  config=%s; golpea la mesa %lu veces (%lu s)\r\n",
                configOk ? "ok" : "MAL", static_cast<unsigned long>(expected),
                static_cast<unsigned long>(seconds));
}

void finishTap() {
  const bool restored =
      accelerometer::setGameMode(false) && accelerometer::verifyConfig();
  finish(restored && taps == tapsExpected,
         "golpes=%lu esperados=%lu normal(10Hz,INT1)=%s",
         static_cast<unsigned long>(taps),
         static_cast<unsigned long>(tapsExpected), restored ? "ok" : "MAL");
}

void updateTap() {
  accelerometer::Sample tilt; // Como la app: X/Y/Z junto con el golpe
  accelerometer::read(tilt);
  if (accelerometer::readClick()) {
    ++taps;
    Serial.printf("  golpe %lu t=%lu ms\r\n", static_cast<unsigned long>(taps),
                  static_cast<unsigned long>(millis() - startedAt));
  }
  if (expired()) {
    finishTap();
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

// Respuesta del operador a `led` o `fx`; answered = false si no contestó.
void finishVisual(bool answered, bool looksRight) {
  ledsOff();
  if (active == LED && !ledShowOk) {
    finish(false, "rmtWrite falló");
  } else if (!answered) {
    finish(false, "sin confirmación del operador");
  } else {
    finish(looksRight, looksRight ? "visual ok" : "el operador reportó falla");
  }
}

// --- Escenas en la e-paper (gfx, qr) --------------------------------------
// Esperan el cuadro en camino (de la UI o de la escena anterior) y muestran
// epdFrame con un refresco completo, sin bloquear.
void waitEpaper() {
  while (epaper::busy()) {
    epaper::update();
    delay(cfg::epaper::POLL_PERIOD_MS);
  }
}

bool showEpaper() {
  if (!epaper::show(epdFrame, true)) {
    Serial.println("ERR la e-paper no responde (prueba 'epd')");
    return false;
  }
  return true;
}

// --- gfx ---------------------------------------------------------------------
// Escena de prueba del framebuffer en la e-paper. No es un bloque de
// QA: la imagen queda en pantalla hasta el siguiente comando.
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

// Cabe desde 128x64 y 64x128 (rotada 90/270).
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
  waitEpaper(); // epdFrame puede ser el cuadro en camino
  gfx::Framebuffer fb(epdFrame, EPD_W, EPD_H,
                      static_cast<gfx::Rotation>(rotation / 90), inverted);
  const uint32_t drawStart = micros();
  drawTestScene(fb, rotation);
  const uint32_t drawUs = micros() - drawStart;
  if (!showEpaper()) {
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
void startEpaper(uint32_t bench) {
  epdBench = bench;
  benching = false;
  epdShown = 0;
  partialMin = UINT32_MAX;
  partialMax = partialSum = partialCount = 0;
  benchFullMax = benchFullCount = 0;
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

// Cuadro k del banco: texto y un bloque que salta por una cuadrícula de 4×4
// y una franja que se invierte, como la UI. El último (k = n) queda casi en
// blanco: ahí se ven los fantasmas que dejaron los parciales.
void drawBenchFrame(uint32_t k) {
  using gfx::Color;
  gfx::Framebuffer fb(epdFrame, EPD_W, EPD_H);
  fb.fill(Color::White);
  char label[32];
  if (k == epdBench) {
    snprintf(label, sizeof(label), "%lu cuadros: ¿fantasmas?",
             static_cast<unsigned long>(k));
    fb.drawRect(0, 0, EPD_W, EPD_H, Color::Black);
    fb.drawText(4, EPD_H / 2 - 5, label, gfx::FONT_6X10, Color::Black);
    return;
  }
  constexpr int16_t CELL = EPD_W / 4;
  const uint32_t cell = (k * 7) % 16; // Salta, no recorre en orden
  fb.fillRect((cell % 4) * CELL + 5, (cell / 4) * CELL + 5, CELL - 10,
              CELL - 10, Color::Black);
  fb.fillRect(0, EPD_H - 14, EPD_W, 14, k % 2 ? Color::Black : Color::White);
  snprintf(label, sizeof(label), "epd %lu/%lu", static_cast<unsigned long>(k),
           static_cast<unsigned long>(epdBench));
  fb.drawText(4, EPD_H - 12, label, gfx::FONT_6X10, Color::Invert);
}

bool showBenchFrame() {
  drawBenchFrame(epdShown);
  epdFullsAtShow = epaper::stats().full;
  refreshMs = -1;
  start(EPD, cfg::epaper::BUSY_TIMEOUT_MS + 1000);
  return epaper::show(epdFrame);
}

void finishBench() {
  benching = false;
  const epaper::Stats stats = epaper::stats();
  const bool pass = partialCount > 0 && stats.timeouts == 0 &&
                    partialMax <= bc::EPD_PARTIAL_MAX_MS &&
                    benchFullMax <= bc::EPD_REFRESH_MAX_MS;
  holdUi = true; // El cuadro en blanco queda para revisar los fantasmas
  finish(pass,
         "parcial=%lu/%lu/%lu ms (min/prom/max, n=%lu, max %lu) "
         "completo_max=%lu ms (n=%lu) timeouts=%lu",
         static_cast<unsigned long>(partialMin),
         static_cast<unsigned long>(partialSum / max(partialCount, 1UL)),
         static_cast<unsigned long>(partialMax),
         static_cast<unsigned long>(partialCount),
         static_cast<unsigned long>(bc::EPD_PARTIAL_MAX_MS),
         static_cast<unsigned long>(benchFullMax),
         static_cast<unsigned long>(benchFullCount),
         static_cast<unsigned long>(stats.timeouts));
}

void updateBench() {
  if (refreshMs >= 0) {
    const uint32_t ms = static_cast<uint32_t>(refreshMs);
    if (epaper::stats().full != epdFullsAtShow) {
      benchFullMax = max(benchFullMax, ms);
      ++benchFullCount;
    } else {
      partialMin = min(partialMin, ms);
      partialMax = max(partialMax, ms);
      partialSum += ms;
      ++partialCount;
    }
    if (epdShown++ == epdBench) {
      finishBench();
    } else if (epdShown % 100 == 0) {
      Serial.printf("  %lu/%lu cuadros, parcial max=%lu ms\r\n",
                    static_cast<unsigned long>(epdShown),
                    static_cast<unsigned long>(epdBench),
                    static_cast<unsigned long>(partialMax));
    }
    if (benching && !showBenchFrame()) {
      benching = false;
      finish(false, "show() falló en el cuadro %lu",
             static_cast<unsigned long>(epdShown));
    }
  } else if (expired()) {
    benching = false;
    finish(false, "el cuadro %lu no terminó (BUSY atascado)",
           static_cast<unsigned long>(epdShown));
  }
}

void updateEpaper() {
  if (benching) {
    updateBench();
    return;
  }
  if (refreshMs >= 0) {
    epaper::sleep();
    const bool inRange =
        refreshMs >= static_cast<int32_t>(bc::EPD_REFRESH_MIN_MS) &&
        refreshMs <= static_cast<int32_t>(bc::EPD_REFRESH_MAX_MS);
    if (inRange && epdBench > 0) {
      Serial.printf("  patrón: refresco=%ld ms; %lu cuadros...\r\n",
                    static_cast<long>(refreshMs),
                    static_cast<unsigned long>(epdBench));
      benching = true;
      if (!showBenchFrame()) {
        finish(false, "show() falló en el primer cuadro");
      }
      return;
    }
    finish(inRange, "refresco=%ld ms (esperado %lu-%lu)",
           static_cast<long>(refreshMs),
           static_cast<unsigned long>(bc::EPD_REFRESH_MIN_MS),
           static_cast<unsigned long>(bc::EPD_REFRESH_MAX_MS));
  } else if (expired()) {
    epaper::sleep();
    finish(false, "el refresco no terminó (BUSY atascado)");
  }
}

// --- IR: irrx / irtx / sniff / irloop / irx / ircar / ir --------------------
// Todo pasa por services/ir_link (sin eco propio, escucha antes de hablar).
// Las tramas de prueba son BugBeam de tipo PING: irrx en otro badge verifica
// el CRC y cuenta las perdidas por el seq.
ir_frame::Frame pingFrame(uint8_t seq, size_t bytes, bool randomData) {
  ir_frame::Frame frame = {};
  frame.type = ir_frame::Type::Ping;
  frame.seq = seq;
  frame.length = static_cast<uint8_t>(bytes);
  for (size_t i = 0; i < bytes; ++i) {
    frame.payload[i] = randomData ? static_cast<uint8_t>(esp_random())
                                  : static_cast<uint8_t>(seq * 31 + i * 7);
  }
  return frame;
}

void printDurations(const uint16_t *d, size_t n, size_t limit) {
  for (size_t i = 0; i < n && i < limit; ++i) {
    Serial.printf("%s%u", i % 16 == 0 && i > 0 ? "\r\n   " : " ", d[i]);
  }
  Serial.println(n > limit ? " ..." : "");
}

void startIrRx(uint32_t seconds, bool sniff) {
  irFrames = irBeam = irBadCrc = irLost = 0;
  irLastSeq = -1;
  irSniff = sniff;
  irGlitchesAtStart = ir_receiver::stats().glitches;
  Serial.printf("Escuchando IR %lu s (control remoto o 'irtx' en otro badge)"
                "%s\r\n",
                static_cast<unsigned long>(seconds),
                sniff ? "; volcado crudo en us (marca espacio ...)" : "");
  start(IRRX, seconds * 1000);
}

void finishIrRx() {
  finish(
      irFrames > 0,
      "tramas=%lu beam=%lu crc=%lu perdidas=%lu otras=%lu glitches=%lu",
      static_cast<unsigned long>(irFrames), static_cast<unsigned long>(irBeam),
      static_cast<unsigned long>(irBadCrc), static_cast<unsigned long>(irLost),
      static_cast<unsigned long>(irFrames - irBeam - irBadCrc),
      static_cast<unsigned long>(ir_receiver::stats().glitches -
                                 irGlitchesAtStart));
}

void onIrFrameInRx(const uint16_t *d, size_t n, ir_frame::Status status,
                   const ir_frame::Frame &frame) {
  ++irFrames;
  if (status == ir_frame::Status::Ok) {
    ++irBeam;
    if (frame.type == ir_frame::Type::Ping) {
      // irtx empieza en 0: las secuencias saltadas son tramas perdidas.
      irLost += static_cast<uint8_t>(frame.seq - irLastSeq - 1);
      irLastSeq = frame.seq;
    }
    Serial.printf("  BEAM %s seq=%u len=%u lider=%u/%u us\r\n",
                  ir_frame::typeName(frame.type), frame.seq, frame.length, d[0],
                  d[1]);
  } else {
    irBadCrc += status == ir_frame::Status::BadCrc;
    Serial.printf("  %s n=%u:", ir_frame::statusName(status),
                  static_cast<unsigned>(n));
    printDurations(d, n, 16);
    // Lo que diría Flipper Zero de un control remoto.
    const ir_protocol::Message m = ir_protocol::decode(d, n);
    if (m.variant != &ir_protocol::UNKNOWN) {
      Serial.printf("  CODE %s A=0x%lX C=0x%lX%s\r\n", m.variant->name,
                    static_cast<unsigned long>(m.address),
                    static_cast<unsigned long>(m.command),
                    m.repeat ? " repeticion" : "");
    }
  }
  if (irSniff) {
    Serial.printf("RAW %u", static_cast<unsigned>(n));
    printDurations(d, n, cfg::ir::MAX_PULSES);
  }
}

void startIrTx(uint32_t frames, size_t bytes) {
  irTarget = frames;
  irBytes = bytes;
  irSent = 0;
  irSentAt = millis() - bc::IR_TX_PERIOD_MS; // Primera trama de inmediato
  start(IRTX, 0);
}

void updateIrTx() {
  if (ir_link::transmitting()) {
    irSentAt = millis(); // El silencio entre tramas cuenta desde el final
    return;
  }
  if (millis() - irSentAt < bc::IR_TX_PERIOD_MS) {
    return;
  }
  if (irSent >= irTarget) {
    const ir_link::Stats s = ir_link::stats();
    finish(true,
           "enviadas=%lu aire=%lums envio_max=%luus (compara con "
           "'irrx' del receptor)",
           static_cast<unsigned long>(irSent),
           static_cast<unsigned long>(s.lastAirtimeMs),
           static_cast<unsigned long>(s.maxSendUs));
    return;
  }
  if (!ir_link::sendFrame(pingFrame(irSent, irBytes, false))) {
    finish(false, "el transmisor no aceptó la trama %lu",
           static_cast<unsigned long>(irSent));
    return;
  }
  ++irSent;
}

// irloop: cada trama sale por el LED y vuelve por el RX (puente IO18 -> IO17
// en el DevKit con 'ir carrier 0'; reflejo con portadora en la PCB). Se
// compara contenido y tiempos contra lo enviado.
void startIrLoop(uint32_t frames, size_t bytes) {
  irTarget = frames;
  irBytes = bytes;
  irSent = irBeam = irBadCrc = 0;
  irMaxMarkErr = irMaxSpaceErr = 0;
  irWaiting = false;
  ir_link::setLoopback(true, false);
  Serial.printf("Lazo IR: %lu tramas de %u B, portadora %lu Hz\r\n",
                static_cast<unsigned long>(frames),
                static_cast<unsigned>(bytes),
                static_cast<unsigned long>(ir_link::carrier()));
  start(IRLOOP, 0);
}

void finishIrLoop(bool cancelled) {
  ir_link::setLoopback(false, false);
  const ir_link::Stats s = ir_link::stats();
  const bool pass = !cancelled && irBeam == irTarget &&
                    irMaxMarkErr <= bc::IR_TIMING_TOL_US &&
                    irMaxSpaceErr <= bc::IR_TIMING_TOL_US;
  finish(pass,
         "ok=%lu/%lu crc=%lu err_marca=%uus err_espacio=%uus aire=%lums "
         "envio_max=%luus%s",
         static_cast<unsigned long>(irBeam),
         static_cast<unsigned long>(irTarget),
         static_cast<unsigned long>(irBadCrc), irMaxMarkErr, irMaxSpaceErr,
         static_cast<unsigned long>(s.lastAirtimeMs),
         static_cast<unsigned long>(s.maxSendUs),
         irBeam == 0 && ir_link::carrier() != 0
             ? " (en el DevKit con puente: 'ir carrier 0')"
             : "");
}

void onIrFrameInLoop(const uint16_t *d, size_t n, ir_frame::Status status,
                     const ir_frame::Frame &frame) {
  if (!irWaiting) {
    return;
  }
  irWaiting = false;
  const size_t expected =
      ir_frame::encode(irExpected, ir_link::timing(), irExpectedDurations,
                       ir_frame::MAX_DURATIONS);
  if (status == ir_frame::Status::Ok && frame.seq == irExpected.seq &&
      frame.length == irExpected.length &&
      memcmp(frame.payload, irExpected.payload, frame.length) == 0) {
    ++irBeam;
  } else {
    irBadCrc += 1;
    Serial.printf("  trama %u: %s n=%u (esperadas %u)\r\n", irExpected.seq,
                  ir_frame::statusName(status), static_cast<unsigned>(n),
                  static_cast<unsigned>(expected));
  }
  for (size_t i = 0; i < n && i < expected; ++i) {
    const uint16_t err = abs(static_cast<int>(d[i]) - irExpectedDurations[i]);
    uint16_t &worst = i % 2 == 0 ? irMaxMarkErr : irMaxSpaceErr;
    worst = max(worst, err);
  }
}

void updateIrLoop() {
  if (irWaiting) {
    if (millis() - irSentAt > bc::IR_LOOP_TIMEOUT_MS) {
      irWaiting = false;
      ++irBadCrc;
      Serial.printf("  trama %u: no regresó\r\n", irExpected.seq);
    }
    return;
  }
  if (ir_link::transmitting()) {
    return;
  }
  if (irSent >= irTarget) {
    finishIrLoop(false);
    return;
  }
  irExpected = pingFrame(irSent, irBytes, true);
  if (!ir_link::sendFrame(irExpected)) {
    return; // Canal ocupado: se reintenta en la siguiente vuelta
  }
  ++irSent;
  irSentAt = millis();
  irWaiting = true;
}

// La fase del avatar tras la estampa (la última, o la que va).
void printIrAvatar(const char *label, const ir_link::AvatarStatus &a) {
  Serial.printf("%s estado=%s tx=%u/%u rx=%u/%u ms=%lu loop=%lu fin=%s "
                "completo=%d intacto=%d guardado=%s\r\n",
                label, a.active ? "activa" : "libre", a.sent, ir_avatar::CHUNKS,
                a.received, ir_avatar::CHUNKS, static_cast<unsigned long>(a.ms),
                static_cast<unsigned long>(a.loopMs),
                ir_avatar::resultName(a.result), a.complete, a.intact,
                a.complete ? album_avatars::resultName(a.saved) : "-");
}

// irx: intercambios completos contra el par virtual "Eco" por el lazo. Los
// papeles se alternan: en los pares busco yo; en los nones busca "Eco" y yo
// contesto con el puerto activo.
uint32_t sessionsDone() {
  const ir_link::Stats s = ir_link::stats();
  return s.sessionsOk + s.sessionsFailed;
}

void startIrExchange(uint32_t runs) {
  irTarget = runs;
  irSent = irBeam = 0;
  irMaxMs = 0;
  irSumMs = 0;
  irWaiting = false;
  irSentAt = millis() - cfg::ir::LINGER_MS - bc::IR_TX_PERIOD_MS;
  irPreviousPort = ir_link::portActive();
  identity::devKey(ir_link::echoNo(), irEchoKey);
  ir_link::setLoopback(true, true);
  Serial.printf("Intercambio por el lazo contra 'Eco': %lu veces\r\n",
                static_cast<unsigned long>(runs));
  start(IRX, 0);
}

void finishIrExchange(bool cancelled) {
  ir_link::cancel();
  ir_link::setLoopback(false, false);
  ir_link::setPort(irPreviousPort);
  const bool pass =
      !cancelled && irBeam == irTarget && irMaxMs < bc::IR_XCHG_MAX_MS;
  finish(pass, "ok=%lu/%lu prom=%lums max=%lums (meta < %lu ms)",
         static_cast<unsigned long>(irBeam),
         static_cast<unsigned long>(irTarget),
         static_cast<unsigned long>(irBeam ? irSumMs / irBeam : 0),
         static_cast<unsigned long>(irMaxMs),
         static_cast<unsigned long>(bc::IR_XCHG_MAX_MS));
}

void updateIrExchange() {
  if (irWaiting) {
    const uint32_t limit = cfg::ir::SEARCH_MS + cfg::ir::SESSION_MS +
                           cfg::ir::POSTURE_MS + bc::IR_LOOP_TIMEOUT_MS;
    if ((sessionsDone() == irSessionsBefore && millis() - irSentAt < limit) ||
        ir_link::avatarActive()) {
      return; // Sigue (las canceladas no cuentan: no hay)
    }
    irWaiting = false;
    irSentAt = millis();
    const ir_session::Result result = ir_link::result();
    const ir_session::Peer &peer = ir_link::peer();
    const uint32_t ms = ir_link::lastExchangeMs();
    // Eco firma con la clave de desarrollo de su dorsal en este badge; lo que
    // recibió Eco es mi estampa con mi token.
    const ir_session::Peer &atEcho = ir_link::echoPeer();
    const uint16_t me = card::get().badgeNo;
    const bool signedOk =
        identity::verifyCard(irEchoKey, &peer.card) &&
        identity::verifyToken(irEchoKey, ir_link::echoNo(), me, peer.localNonce,
                              peer.token) &&
        identity::verifyCard(identity::key(), &atEcho.card) &&
        identity::verifyToken(identity::key(), me, ir_link::echoNo(),
                              atEcho.localNonce, atEcho.token);
    const bool ok = result == ir_session::Result::Ok &&
                    strncmp(peer.card.nickname, "Eco", 3) == 0 &&
                    peer.confirmed && signedOk;
    if (ok) {
      ++irBeam;
      irSumMs += ms;
      irMaxMs = max(irMaxMs, ms);
    }
    // Tiro que recibió cada lado (0 = sin tiro).
    const auto shareX = [](const ir_session::Peer &p) {
      return p.hasShare ? p.share[0] | p.share[1] << 8 : 0;
    };
    Serial.printf(
        "  %lu %s: %s %lu ms par=\"%.16s\" no=%u confirmado=%d "
        "firmas=%d tiros=%u/%u\r\n",
        static_cast<unsigned long>(irSent),
        irSent % 2 == 1 ? "busco" : "contesto", ir_session::resultName(result),
        static_cast<unsigned long>(ms), peer.card.nickname, peer.card.badgeNo,
        peer.confirmed, signedOk, shareX(peer), shareX(atEcho));
    printIrAvatar("  IRAV", ir_link::avatarStatus());
    printIrAvatar("  IRAVECO", ir_link::avatarStatus(true));
    return;
  }
  if (irSent >= irTarget) {
    finishIrExchange(false);
    return;
  }
  // Una pausa entre intercambios para que el que contestó termine de esperar.
  if (millis() - irSentAt < cfg::ir::LINGER_MS + bc::IR_TX_PERIOD_MS ||
      ir_link::avatarActive()) {
    return;
  }
  irSessionsBefore = sessionsDone();
  const bool iSearch = irSent % 2 == 0;
  ir_link::setPort(!iSearch);
  if (!(iSearch ? ir_link::startExchange() : ir_link::echoSearch())) {
    finishIrExchange(true);
    return;
  }
  ++irSent;
  irSentAt = millis();
  irWaiting = true;
}

// ircar: el PCNT cuenta los flancos de subida en el pin del LED (entrada del
// pad, sirve también en la PCB) durante una marca larga.

// Ciclo de trabajo de la portadora: % de lecturas del pin del LED en
// alto durante `us` µs, que deben caer dentro de una marca. Bloquea `us` µs.
uint32_t sampleDutyPercent(uint32_t us) {
  PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[cfg::pins::IR_TX]);
  const gpio_num_t pin = static_cast<gpio_num_t>(cfg::pins::IR_TX);
  uint32_t high = 0;
  uint32_t total = 0;
  for (const uint32_t from = micros(); micros() - from < us; ++total) {
    high += gpio_get_level(pin);
  }
  return total ? high * 100 / total : 0;
}

void pcntRelease() {
  if (pcntUnit != nullptr) {
    pcnt_unit_stop(pcntUnit);
    pcnt_unit_disable(pcntUnit);
  }
  if (pcntChannel != nullptr) {
    pcnt_del_channel(pcntChannel);
  }
  if (pcntUnit != nullptr) {
    pcnt_del_unit(pcntUnit);
  }
  pcntChannel = nullptr;
  pcntUnit = nullptr;
}

void startIrCarrier(uint32_t hz) {
  irPreviousCarrier = ir_link::carrier();
  irCarrierHz = hz;
  pcnt_unit_config_t unitConfig = {};
  unitConfig.low_limit = -1;
  unitConfig.high_limit = INT16_MAX;
  pcnt_chan_config_t channelConfig = {};
  channelConfig.edge_gpio_num = cfg::pins::IR_TX;
  channelConfig.level_gpio_num = -1;
  const uint16_t mark[] = {static_cast<uint16_t>(bc::IR_CARRIER_MARK_US)};
  start(IRCAR, 1000);
  if (pcnt_new_unit(&unitConfig, &pcntUnit) != ESP_OK ||
      pcnt_new_channel(pcntUnit, &channelConfig, &pcntChannel) != ESP_OK ||
      pcnt_channel_set_edge_action(pcntChannel,
                                   PCNT_CHANNEL_EDGE_ACTION_INCREASE,
                                   PCNT_CHANNEL_EDGE_ACTION_HOLD) != ESP_OK ||
      pcnt_unit_enable(pcntUnit) != ESP_OK ||
      pcnt_unit_clear_count(pcntUnit) != ESP_OK ||
      pcnt_unit_start(pcntUnit) != ESP_OK) {
    pcntRelease();
    finish(false, "no se pudo configurar el PCNT");
    return;
  }
  if (!ir_link::setCarrier(hz) || !ir_link::sendRaw(mark, 1)) {
    pcntRelease();
    ir_link::setCarrier(irPreviousCarrier);
    finish(false, "el transmisor está ocupado");
    return;
  }
  irCarrierDuty = sampleDutyPercent(bc::IR_DUTY_SAMPLE_US);
}

void updateIrCarrier() {
  if (ir_link::transmitting() && !expired()) {
    return;
  }
  int edges = 0;
  pcnt_unit_get_count(pcntUnit, &edges);
  pcntRelease();
  ir_link::setCarrier(irPreviousCarrier);
  const uint32_t expected =
      static_cast<uint64_t>(irCarrierHz) * bc::IR_CARRIER_MARK_US / 1000000;
  const uint32_t measured =
      static_cast<uint64_t>(edges) * 1000000 / bc::IR_CARRIER_MARK_US;
  const uint32_t errPermil =
      expected ? abs(edges - static_cast<int>(expected)) * 1000 / expected : 0;
  const int dutyErr =
      static_cast<int>(irCarrierDuty) - lroundf(cfg::ir::CARRIER_DUTY * 100);
  finish(expected > 0 && errPermil <= bc::IR_CARRIER_TOL_PERMIL &&
             abs(dutyErr) <= bc::IR_DUTY_TOL_PCT,
         "pedida=%luHz medida=%luHz flancos=%d/%lu error=%lu.%lu%% "
         "ciclo=%lu%%",
         static_cast<unsigned long>(irCarrierHz),
         static_cast<unsigned long>(measured), edges,
         static_cast<unsigned long>(expected),
         static_cast<unsigned long>(errPermil / 10),
         static_cast<unsigned long>(errPermil % 10),
         static_cast<unsigned long>(irCarrierDuty));
}

// irtv: cada código sale con ir_link::sendCode() y regresa partido en
// tramas donde tiene un silencio de FRAME_GAP_US o más (las repeticiones de
// Sony, la trama invertida de Sharp); cada trama se compara con su tramo.
void startIrTv() {
  irSent = irBeam = 0;
  irMaxMarkErr = irMaxSpaceErr = 0;
  irWaiting = false;
  ir_link::setLoopback(true, false);
  Serial.printf("Lazo de códigos de TV: %u códigos, portadora del enlace "
                "%lu Hz\r\n",
                static_cast<unsigned>(ir_codes::COUNT),
                static_cast<unsigned long>(ir_link::carrier()));
  start(IRTV, 0);
}

void finishIrTv(bool cancelled) {
  ir_link::setLoopback(false, false);
  const bool pass = !cancelled && irBeam == ir_codes::COUNT &&
                    irMaxMarkErr <= bc::IR_TIMING_TOL_US &&
                    irMaxSpaceErr <= bc::IR_TIMING_TOL_US;
  finish(pass, "ok=%lu/%u err_marca=%uus err_espacio=%uus%s",
         static_cast<unsigned long>(irBeam),
         static_cast<unsigned>(ir_codes::COUNT), irMaxMarkErr, irMaxSpaceErr,
         irBeam == 0 && ir_link::carrier() != 0
             ? " (en el DevKit con puente: 'ir carrier 0')"
             : "");
}

void onIrFrameInTv(const uint16_t *d, size_t n) {
  if (!irWaiting) {
    return;
  }
  const ir_codes::Code &code = ir_codes::CODES[irSent - 1];
  size_t end = irTvNext;
  while (end < code.length &&
         !(end % 2 == 1 && code.durations[end] >= cfg::ir::FRAME_GAP_US)) {
    ++end;
  }
  ++irFrames;
  irTvOk = irTvOk && n == end - irTvNext;
  for (size_t i = 0; i < n && irTvNext + i < end; ++i) {
    const size_t at = irTvNext + i;
    const uint16_t err = abs(static_cast<int>(d[i]) - code.durations[at]);
    uint16_t &worst = at % 2 == 0 ? irMaxMarkErr : irMaxSpaceErr;
    worst = max(worst, err);
  }
  irTvNext = end + 1; // Salta el silencio entre tramas
}

void updateIrTv() {
  if (irWaiting) {
    if (ir_link::transmitting()) {
      irSentAt = millis(); // La espera cuenta desde el final
      return;
    }
    if (millis() - irSentAt < bc::IR_TV_SETTLE_MS) {
      return;
    }
    irWaiting = false;
    const ir_codes::Code &code = ir_codes::CODES[irSent - 1];
    const bool ok = irTvOk && irTvNext >= code.length;
    irBeam += ok;
    Serial.printf("  %lu %s %s %luHz n=%u tramas=%lu: %s\r\n",
                  static_cast<unsigned long>(irSent - 1), code.brand,
                  code.protocol, static_cast<unsigned long>(code.carrierHz),
                  code.length, static_cast<unsigned long>(irFrames),
                  ok ? "ok" : "FALLA");
    return;
  }
  if (irSent >= ir_codes::COUNT) {
    finishIrTv(false);
    return;
  }
  const ir_codes::Code &code = ir_codes::CODES[irSent];
  if (!ir_link::sendCode(code.durations, code.length, code.carrierHz)) {
    return; // Canal ocupado: se reintenta en la siguiente vuelta
  }
  irTvNext = 0;
  irTvOk = true;
  irFrames = 0;
  ++irSent;
  irSentAt = millis();
  irWaiting = true;
}

void onIrFrameInTest(const uint16_t *d, size_t n, ir_frame::Status status,
                     const ir_frame::Frame &frame) {
  if (active == IRRX) {
    onIrFrameInRx(d, n, status, frame);
  } else if (active == IRLOOP) {
    onIrFrameInLoop(d, n, status, frame);
  } else if (active == IRTV) {
    onIrFrameInTv(d, n);
  }
}

// `ir`: estado y ajustes del enlace.
void printIrStatus() {
  const ir_link::Stats s = ir_link::stats();
  const ir_frame::Timing &t = ir_link::timing();
  const ir_session::Peer &peer = ir_link::peer();
  Serial.printf(
      "IR estado=%s puerto=%d (%lus) lazo=%d portadora=%luHz "
      "tiempos=%u/%u/%u/%u/%u ultimo=%s %lums par=\"%.16s\" no=%u\r\n",
      ir_session::stateName(ir_link::state()), ir_link::portActive(),
      static_cast<unsigned long>(ir_link::portRemainingMs() / 1000),
      ir_link::loopback(), static_cast<unsigned long>(ir_link::carrier()),
      t.leaderMark, t.leaderSpace, t.mark, t.zeroSpace, t.oneSpace,
      ir_session::resultName(ir_link::result()),
      static_cast<unsigned long>(ir_link::lastExchangeMs()), peer.card.nickname,
      peer.card.badgeNo);
  Serial.printf("IRSTAT tx=%lu rx=%lu ok=%lu crc=%lu len=%lu otras=%lu "
                "glitches=%lu desbordes=%lu sesiones_ok=%lu fallidas=%lu "
                "envio_max=%luus\r\n",
                static_cast<unsigned long>(s.framesTx),
                static_cast<unsigned long>(s.framesRx),
                static_cast<unsigned long>(s.framesOk),
                static_cast<unsigned long>(s.badCrc),
                static_cast<unsigned long>(s.badLength),
                static_cast<unsigned long>(s.notBeam),
                static_cast<unsigned long>(ir_receiver::stats().glitches),
                static_cast<unsigned long>(ir_receiver::stats().overflows),
                static_cast<unsigned long>(s.sessionsOk),
                static_cast<unsigned long>(s.sessionsFailed),
                static_cast<unsigned long>(s.maxSendUs));
  printIrAvatar("IRAV", ir_link::avatarStatus());
  if (ir_link::loopback()) {
    printIrAvatar("IRAVECO", ir_link::avatarStatus(true));
  }
  // Copa por IR: su propia sesión, aparte de la de estampas; eco = la
  // del par virtual del lazo (`ir loop 1`).
  const cup_link::Session &cup = ir_link::cupSession();
  const cup_link::Session &eco = ir_link::cupEchoSession();
  Serial.printf("IRCOPA estado=%s ultimo=%s escucha=%d lista=%d lado=%u "
                "rival=%u semilla=%lu jugada=%u eco=%s/%u\r\n",
                ir_session::stateName(cup.state()),
                ir_session::resultName(cup.result()), cup.listening(),
                cup.ready(), cup.mySide(), cup.peerBadgeNo(),
                static_cast<unsigned long>(cup.seed()), cup.playIndex(),
                ir_session::stateName(eco.state()), eco.playIndex());
}

// Un campo de 4 bytes de un `.ir` de Flipper: el valor, byte menos
// significativo primero.
void printFlipperBytes(const char *field, uint32_t v) {
  Serial.printf("%s: %02lX %02lX %02lX %02lX\r\n", field,
                static_cast<unsigned long>(v & 0xFF),
                static_cast<unsigned long>((v >> 8) & 0xFF),
                static_cast<unsigned long>((v >> 16) & 0xFF),
                static_cast<unsigned long>(v >> 24));
}

// `ir export <b>`: la marca b como un archivo `.ir` de Flipper Zero. Un botón
// reconocido sale parsed; "Otro" y Sharp (que Flipper no conoce) en crudo con
// la portadora de su variante. Los vacíos y los dañados no salen.
void printIrExport(uint8_t brand) {
  static_assert(ir_frame::MAX_DURATIONS >= cfg::remote::MAX_DURATIONS, "");
  uint16_t *d = irExpectedDurations;
  Serial.printf("EXPORT %u %s\r\nFiletype: IR signals file\r\nVersion: 1\r\n",
                brand, ir_remote::brandName(brand));
  for (uint8_t k = 0; k < ir_remote::BUTTONS; ++k) {
    bool parsed = false;
    const size_t n = ir_remote::load(brand, k, d, false, &parsed);
    if (n == 0) {
      continue;
    }
    const ir_protocol::Message m = ir_protocol::decode(d, n);
    Serial.printf("#\r\nname: %s\r\n", ir_remote::flipperName(k));
    if (parsed && strcmp(m.variant->name, "Sharp") != 0) {
      Serial.printf("type: parsed\r\nprotocol: %s\r\n", m.variant->name);
      printFlipperBytes("address", m.address);
      printFlipperBytes("command", m.command);
    } else {
      Serial.printf("type: raw\r\nfrequency: %lu\r\nduty_cycle: 0.330000\r\n"
                    "data:",
                    static_cast<unsigned long>(m.variant->carrierHz));
      for (size_t i = 0; i < n; ++i) {
        Serial.printf(" %u", d[i]);
      }
      Serial.print("\r\n");
    }
  }
}

void runIr(const char *mode, size_t argc, const long *numbers) {
  bool ok = true;
  if (argc == 1) {
    printIrStatus();
    return;
  } else if (strcmp(mode, "port") == 0 && argc == 3) {
    ir_link::setPort(numbers[2] != 0);
  } else if (strcmp(mode, "send") == 0 && argc == 2) {
    ok = ir_link::startExchange();
  } else if (strcmp(mode, "cancel") == 0 && argc == 2) {
    ir_link::cancel();
  } else if (strcmp(mode, "loop") == 0 && (argc == 3 || argc == 4)) {
    ir_link::setEchoNo(argc == 4 && numbers[3] > 0 && numbers[3] < 65536
                           ? numbers[3]
                           : ir_link::ECHO_NO);
    ir_link::setLoopback(numbers[2] != 0, numbers[2] != 0);
  } else if (strcmp(mode, "echo") == 0 && argc == 2) {
    ok = ir_link::echoSearch();
  } else if (strcmp(mode, "cupecho") == 0 && argc == 2) {
    // El eco de la Copa busca: prueba "Esperar a otro badge" con el lazo.
    ok = ir_link::loopback() && ir_link::cupEchoSession().search(millis());
  } else if (strcmp(mode, "carrier") == 0 && argc == 3) {
    ok = numbers[2] >= 0 && numbers[2] <= 100000 &&
         ir_link::setCarrier(numbers[2]);
  } else if (strcmp(mode, "timing") == 0 && argc == 7) {
    ir_frame::Timing t = {};
    uint16_t *fields[] = {&t.leaderMark, &t.leaderSpace, &t.mark, &t.zeroSpace,
                          &t.oneSpace};
    for (size_t i = 0; i < 5; ++i) {
      ok = ok && numbers[2 + i] > 0 && numbers[2 + i] <= 20000;
      *fields[i] = static_cast<uint16_t>(numbers[2 + i]);
    }
    ok = ok && ir_link::setTiming(t);
  } else if (strcmp(mode, "timing") == 0 && argc == 2) {
    ok = ir_link::setTiming(ir_frame::DEFAULT_TIMING);
  } else if (strcmp(mode, "tv") == 0 && argc == 2) {
    for (size_t i = 0; i < ir_codes::COUNT; ++i) {
      const ir_codes::Code &code = ir_codes::CODES[i];
      uint32_t airUs = 0;
      for (size_t j = 0; j < code.length; ++j) {
        airUs += code.durations[j];
      }
      Serial.printf("TV %u %s %s %luHz n=%u aire=%lums\r\n",
                    static_cast<unsigned>(i), code.brand, code.protocol,
                    static_cast<unsigned long>(code.carrierHz), code.length,
                    static_cast<unsigned long>(airUs / 1000));
    }
  } else if (strcmp(mode, "remote") == 0 && argc == 2) {
    // BRAND <b> botones=<aprendidos> propia=<0|1> <nombre> de cada marca.
    uint16_t masks[ir_remote::BRANDS];
    ir_remote::learned(masks);
    for (uint8_t b = 0; b < ir_remote::BRANDS; ++b) {
      if (ir_remote::brandName(b) != nullptr) {
        Serial.printf("BRAND %u botones=%d propia=%d %s\r\n", b,
                      __builtin_popcount(masks[b]), ir_remote::isUserBrand(b),
                      ir_remote::brandName(b));
      }
    }
  } else if (strcmp(mode, "remote") == 0 && argc <= 4) {
    // REMOTE <b> <k> <botón> <protocolo|-> <Hz> n=<tiempos> [A=0x… C=0x…]
    // <parsed|raw> de cada botón de la marca b (n=0 = vacío; dirección y
    // comando como en Flipper Zero, si se reconoce; parsed = guardado así y
    // se envía con los tiempos de su protocolo); con k, solo ése y además
    // RAW con lo que se envía.
    // El búfer de irloop: `ir` no corre con una prueba en curso.
    static_assert(ir_frame::MAX_DURATIONS >= cfg::remote::MAX_DURATIONS, "");
    uint16_t *d = irExpectedDurations;
    const long b = numbers[2];
    const long first = argc == 4 ? numbers[3] : 0;
    const long last = argc == 4 ? numbers[3] + 1 : ir_remote::BUTTONS;
    ok = b >= 0 && b < ir_remote::BRANDS &&
         ir_remote::brandName(b) != nullptr && first >= 0 &&
         last <= ir_remote::BUTTONS;
    for (long k = first; ok && k < last; ++k) {
      bool parsed = false;
      const size_t n = ir_remote::load(b, k, d, false, &parsed);
      const ir_protocol::Message m = ir_protocol::decode(d, n);
      Serial.printf("REMOTE %ld %ld %s %s %luHz n=%u", b, k,
                    ir_remote::buttonName(k), n ? m.variant->name : "-",
                    static_cast<unsigned long>(n ? m.variant->carrierHz : 0),
                    static_cast<unsigned>(n));
      if (n > 0 && m.variant != &ir_protocol::UNKNOWN) {
        Serial.printf(" A=0x%lX C=0x%lX", static_cast<unsigned long>(m.address),
                      static_cast<unsigned long>(m.command));
      }
      Serial.print(n == 0 ? "\r\n" : parsed ? " parsed\r\n" : " raw\r\n");
      if (argc == 4) {
        Serial.printf("RAW %u", static_cast<unsigned>(n));
        printDurations(d, n, n);
      }
    }
  } else if (strcmp(mode, "put") == 0 && argc == 6) {
  } else if (strcmp(mode, "press") == 0 && argc == 4) {
    ok = numbers[2] >= 0 && numbers[2] < 256 && numbers[3] >= 0 &&
         numbers[3] < 256 && remote::send(numbers[2], numbers[3], true);
  } else if (strcmp(mode, "release") == 0 && argc == 2) {
    ir_link::stopHeld();
  } else if (strcmp(mode, "export") == 0 && argc == 3) {
    ok = numbers[2] >= 0 && numbers[2] < ir_remote::BRANDS &&
         ir_remote::brandName(numbers[2]) != nullptr;
    if (ok) {
      printIrExport(numbers[2]);
    }
    // ir put <b> <k> <versión> <bytes>: un botón con esa versión y `bytes`
    // bytes de relleno (0x11), sin validar: para probar los "(dañado)".
    uint8_t filler[64];
    memset(filler, 0x11, sizeof(filler));
    ok = numbers[2] >= 0 && numbers[2] < 256 && numbers[3] >= 0 &&
         numbers[3] < 256 && numbers[4] >= 0 && numbers[4] < 65536 &&
         numbers[5] >= 0 && numbers[5] <= sizeof(filler) &&
         ir_remote::putRaw(numbers[2], numbers[3], numbers[4], filler,
                           numbers[5]);
  } else if (strcmp(mode, "replay") == 0 && argc == 4) {
    ok = numbers[2] >= 0 && numbers[2] < 256 && numbers[3] >= 0 &&
         numbers[3] < 256 && remote::send(numbers[2], numbers[3]);
  } else if (strcmp(mode, "tv") == 0 && argc == 3) {
    const ir_codes::Code *code =
        numbers[2] >= 0 && static_cast<size_t>(numbers[2]) < ir_codes::COUNT
            ? &ir_codes::CODES[numbers[2]]
            : nullptr;
    ok = code != nullptr &&
         ir_link::sendCode(code->durations, code->length, code->carrierHz);
    if (ok) { // Dentro de la primera marca (100 % sin portadora)
      Serial.printf("TV ciclo=%lu%%\r\n",
                    static_cast<unsigned long>(
                        sampleDutyPercent(code->durations[0] * 3 / 4)));
    }
  } else {
    Serial.println(
        "ERR uso: ir [port <0|1> | send | cancel | loop <0|1> | "
        "echo | carrier <hz> | timing [lm ls m s0 s1] | tv [i] | "
        "remote [b [k]] | replay <b> <k> | press <b> <k> | release | "
        "export <b> | import ... | put <b> <k> <ver> <bytes> | "
        "brand add <nombre> | brand rm <b>]");
    return;
  }
  Serial.println(ok ? "OK" : "ERR ocupado o valor no válido");
}

// --- pwr ---------------------------------------------------------------------
// POWER estado=<ACTIVO|REPOSO|SUENO|USB> holds=<wifi,ir|-> inactivo=<ms>
//       ACTIVO=<ms> REPOSO=<ms> SUENO=<ms> USB=<ms>
//       ligero=<sueños> pin=<despertares por pin> dormido=<ms>
//       respuesta=<ms del último despertar por pin a la entrada, -1 = nunca>
//       profundo=<deep sleeps> causa=<-|timer|boton:<gpio>|int1|otra>
//       arranque=<ms del fin del deep sleep al LED, -1 = no se sabe>
void printPowerState() {
  Serial.printf("POWER estado=%s holds=", power::stateName(power::state()));
  const uint8_t holds = power::holds();
  for (uint8_t i = 0; i < static_cast<uint8_t>(power::Hold::Count); ++i) {
    if (holds & (1u << i)) {
      Serial.printf("%s%s", holds & ((1u << i) - 1) ? "," : "",
                    power::holdName(static_cast<power::Hold>(i)));
    }
  }
  Serial.printf("%s inactivo=%lu", holds ? "" : "-",
                static_cast<unsigned long>(power::idleMs()));
  for (uint8_t i = 0; i < static_cast<uint8_t>(power::State::Count); ++i) {
    const auto state = static_cast<power::State>(i);
    Serial.printf(" %s=%lu", power::stateName(state),
                  static_cast<unsigned long>(power::timeInMs(state)));
  }
  const power::SleepStats sleep = power::sleepStats();
  Serial.printf(" ligero=%lu pin=%lu dormido=%lu respuesta=%ld",
                static_cast<unsigned long>(sleep.sleeps),
                static_cast<unsigned long>(sleep.pinWakes),
                static_cast<unsigned long>(sleep.sleptMs),
                static_cast<long>(sleep.responseMs));
  Serial.printf(" profundo=%lu causa=%s arranque=%ld\r\n",
                static_cast<unsigned long>(sleep.deepSleeps), sleep.wakeCause,
                static_cast<long>(sleep.wakeMs));
}

void startPower(const char *mode, long value) {
  if (mode[0] == '\0') {
    printPowerState();
    return;
  }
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
  if (strcmp(mode, "usb") == 0) {
    power::allowSleepOnUsb(value != 0);
    Serial.println("OK");
    return;
  }
  if (strcmp(mode, "bat") == 0) {
    // `pwr bat` lee; `pwr bat <mAh>` fija lo consumido (prueba del indicador).
    if (value > 0) {
      battery::setConsumedUah(static_cast<uint32_t>(value) * 1000);
    } else {
      battery::update();
    }
    Serial.printf("OK consumido_uah=%lu nivel=%d\r\n",
                  static_cast<unsigned long>(battery::consumedUah()),
                  static_cast<int>(battery::level()));
    return;
  }
  if (strcmp(mode, "low") == 0) { // Como el arranque tras un brownout
    Serial.println("OK");
    Serial.flush();
    lowbattery::sleepNow();
  }
  if (strcmp(mode, "wake") == 0) {
    Serial.println(power::testWake(static_cast<int8_t>(value))
                       ? "OK"
                       : "ERR pin que no despierta o prueba en curso");
    return;
  }
  if ((strcmp(mode, "light") != 0 && strcmp(mode, "deep") != 0) || value <= 0) {
    Serial.println("ERR uso: pwr cpu <MHz> | pwr light|deep <s> | pwr usb "
                   "<0|1> | pwr wake <gpio> | pwr bat [mAh]");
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
  app_manager::showRoot(); // El gafete es la última imagen
  epaper::sleep();         // Estado real de reposo; `epd` la reinicializa
  Serial.flush();
  if (pwrDeep) {
    // Despierta con un reinicio (reset=DEEPSLEEP) por el timer, un botón o
    // el ULP de `pwr wake <botón>`.
    power::deepSleepNow(pwrSeconds * 1000);
  }
  esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(pwrSeconds) * 1000000ULL);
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
// completo en una prueba de cortes, así que NVS solo guarda datos que se
// escriben una vez.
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

void runFs(const char *mode, long cycles, const char *name) {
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
  } else if (strcmp(mode, "rm") == 0 && name[0] != '\0') {
    Serial.println(storage::remove(name) ? "OK" : "ERR no se pudo borrar");
  } else {
    Serial.println("ERR usa: fs [test [n] | stress | check | clean | rm <f>]");
  }
}

// --- fx ----------------------------------------------------------------------
// Demo de ui/led_fx con confirmación visual. `fx <efecto>` deja el
// efecto en segundo plano y la consola sigue libre: así se ve que no bloquea.
constexpr led_fx::Effect FX_DEMO[] = {
    led_fx::Effect::Wave, led_fx::Effect::Radar, led_fx::Effect::Goal,
    led_fx::Effect::Error, led_fx::Effect::Loading};
constexpr size_t FX_DEMO_STEPS = sizeof(FX_DEMO) / sizeof(FX_DEMO[0]);
size_t fxStep = 0;

void printFxStats() {
  const led_fx::Stats s = led_fx::stats();
  Serial.printf(
      "FX efecto=%s brillo=%u cuadro=%u mA~%u cuadros=%lu "
      "peor_update=%luus led0=%02x%02x%02x\r\n",
      led_fx::name(led_fx::current()), led_fx::brightness(), s.frameBrightness,
      s.estimatedMa, static_cast<unsigned long>(s.frames),
      static_cast<unsigned long>(s.maxUpdateUs), s.led0.r, s.led0.g, s.led0.b);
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
// Estado de ui/app_manager. `led` es lo que tardó el LED en encenderse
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
  char clock[20] = "-";
  tm now;
  if (app_manager::localTime(now)) {
    snprintf(clock, sizeof(clock), "%04d-%02d-%02dT%02d:%02d:%02d",
             now.tm_year + 1900, now.tm_mon + 1, now.tm_mday, now.tm_hour,
             now.tm_min, now.tm_sec);
  }
  Serial.printf("UI pila=%s pantalla=%s pausa=%s hora=%s cuadros=%lu "
                "peor_dibujo=%luus peor_cuadro=%lums led=%lums peor_led=%lums "
                "(+%lu ms de botones)\r\n",
                path, s.display ? "epaper" : "no",
                app_manager::paused() ? "si" : "no", clock,
                static_cast<unsigned long>(s.frames),
                static_cast<unsigned long>(s.maxDrawUs),
                static_cast<unsigned long>(s.maxFrameMs),
                static_cast<unsigned long>(s.lastFeedbackMs),
                static_cast<unsigned long>(s.maxFeedbackMs),
                static_cast<unsigned long>(cfg::buttons::DEBOUNCE_MS +
                                           cfg::buttons::POLL_PERIOD_MS));
}

// Captura de un cuadro (`ui shot`, `qr shot`): "SHOT <ancho> <alto>", una
// línea hex por fila (MSB = izquierda, 1 = tinta, como en la e-paper) y "OK".
// ../tools/ui_shot.py la convierte en PNG.
void printShot(const gfx::Framebuffer &fb) {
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
    printShot(app_manager::frame());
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

// --- qr ----------------------------------------------------------------------
// Código de gfx/qr en la e-paper: arriba, lo más grande que cabe, con
// la versión al pie; queda hasta el siguiente comando. Responde con los
// módulos en hex para verificarlos en la PC.
gfx::qr::Code qrCode;

void runQr(const char *args) {
  using gfx::Color;
  if (strcmp(args, "shot") == 0) {
    holdUi = true; // La captura no borra el código de la pantalla
    printShot(gfx::Framebuffer(epdFrame, EPD_W, EPD_H));
    return;
  }
  const char letter = toupper(static_cast<unsigned char>(args[0]));
  if ((letter != 'L' && letter != 'M') || args[1] != ' ' || args[2] == '\0') {
    Serial.println("ERR uso: qr <L|M> <texto> | qr shot");
    return;
  }
  const char *text = args + 2;
  uint32_t start = micros();
  if (!gfx::qr::encode(text,
                       letter == 'L' ? gfx::qr::Ecc::Low : gfx::qr::Ecc::Medium,
                       qrCode)) {
    Serial.printf("ERR %u B no caben en la versión %u con ECC %c\r\n",
                  static_cast<unsigned>(strlen(text)), gfx::qr::MAX_VERSION,
                  letter);
    return;
  }
  const uint32_t encodeUs = micros() - start;

  waitEpaper(); // epdFrame puede ser el cuadro en camino
  const gfx::Font &font = gfx::FONT_6X10;
  const int16_t infoH = font.lineHeight + 2;
  gfx::Framebuffer fb(epdFrame, EPD_W, EPD_H);
  fb.fill(Color::Black);
  start = micros();
  const int16_t scale = gfx::qr::draw(fb, qrCode, 0, 0, EPD_W, EPD_H - infoH);
  const uint32_t drawUs = micros() - start;
  char info[40];
  snprintf(info, sizeof(info), "v%u %c  %u mód  ", qrCode.version(),
           gfx::qr::eccName(qrCode.ecc), qrCode.size);
  snprintf(info + strlen(info), sizeof(info) - strlen(info),
           scale > 0 ? "x%d" : "no cabe", scale);
  fb.drawText(2, EPD_H - infoH + 1, info, font, Color::White);
  if (!showEpaper()) {
    return;
  }
  holdUi = true;

  // "QR <módulos> ...", una línea hex por fila (MSB = izquierda, 1 = oscuro)
  // y "OK".
  Serial.printf(
      "QR %u v%u ecc=%c escala=%d codificar=%lu us dibujar=%lu us\r\n",
      qrCode.size, qrCode.version(), gfx::qr::eccName(qrCode.ecc), scale,
      static_cast<unsigned long>(encodeUs), static_cast<unsigned long>(drawUs));
  for (uint8_t y = 0; y < qrCode.size; ++y) {
    for (uint8_t x = 0; x < qrCode.size; x += 8) {
      uint8_t bits = 0;
      for (uint8_t i = 0; i < 8; ++i) {
        bits = (bits << 1) | qrCode.dark(x + i, y);
      }
      Serial.printf("%02X", bits);
    }
    Serial.print("\r\n");
  }
  Serial.println("OK");
}

// Simula un botón: el evento sigue el mismo camino que uno real (bus de
// eventos -> destello del LED -> app), así se prueba la UI por serie. `edge`
// "down" o "up" publica solo el presionar o el soltar: sostener A para el
// medidor de los juegos.
void injectKey(const char *name, long ms, const char *edge = "") {
  if (strcasecmp(name, "a+b") == 0) {
    // A y B presionados a la vez (modo rápido IR del gafete).
    const uint8_t a = static_cast<uint8_t>(buttons::Id::A);
    const uint8_t b = static_cast<uint8_t>(buttons::Id::B);
    event_bus::publish(EventType::ButtonPressed, a, 0);
    event_bus::publish(EventType::ButtonPressed, b, 0);
    event_bus::publish(EventType::ButtonReleased, b, ms);
    event_bus::publish(EventType::ButtonReleased, a, ms);
    Serial.println("OK");
    return;
  }
  for (size_t i = 0; i < BUTTON_COUNT; ++i) {
    if (strcasecmp(name, buttons::name(static_cast<buttons::Id>(i))) != 0) {
      continue;
    }
    if (strcmp(edge, "up") != 0) {
      event_bus::publish(EventType::ButtonPressed, i, 0);
    }
    if (ms >= static_cast<long>(cfg::buttons::LONG_PRESS_MS)) {
      event_bus::publish(EventType::ButtonLongPress, i, ms);
    }
    if (strcmp(edge, "down") != 0) {
      event_bus::publish(EventType::ButtonReleased, i, ms);
    }
    Serial.println("OK");
    return;
  }
  Serial.println(
      "ERR uso: key up|down|left|right|a|b|boot|a+b [ms] | key <botón> "
      "down|up");
}

// --- game --------------------------------------------------------------------
// Prueba del motor de juego (games/engine.h) con un tiro de penal:
// estados, RNG con semilla, temporizadores, cuadros al ritmo de la pantalla y
// el medidor en los LEDs. `game demo [semilla]` la abre; `key a down|up`
// sostiene A por serie. Cada paso deja una línea "GAME ..." para medir. No es
// el juego: los penales de verdad son apps/penalty.
namespace demo {

enum class Phase : uint8_t { Ready, Meter, Shot, Result };
constexpr const char *PHASE_NAMES[] = {"listo", "medidor", "tiro", "resultado"};
constexpr const char *AIM_NAMES[] = {"arriba", "centro", "abajo"};
constexpr uint32_t METER_PERIOD_MS = 1200; // Vaivén del medidor
constexpr uint8_t SHOT_FRAMES = 3;         // Cuadros de la trayectoria
constexpr uint32_t RESULT_MS = 2000;
constexpr uint8_t MAX_POWER = 230; // Más fuerte: por encima del travesaño

game::State<Phase> phase;
game::Rng rng;
game::Frames frames;
game::Timer resultTimer;
uint32_t seed = 0;
uint8_t aim = 1; // Índice de AIM_NAMES
uint8_t power = 0;
uint8_t keeper = 1;
bool scored = false;
uint32_t meterLatencyMs = 0; // ButtonPressed de A → primer cuadro del medidor
uint32_t frameAt = 0;        // Cuándo se pidió el cuadro anterior
uint32_t minGapMs = UINT32_MAX;
uint32_t maxGapMs = 0;
uint32_t drawnAtShot = 0; // app_manager::stats().frames al tirar
uint32_t shots = 0;

void enter(Phase next) {
  phase.set(next, millis());
  app_manager::invalidate();
}

void onExit() {
  if (led_fx::current() == led_fx::Effect::Meter) {
    led_fx::stop();
  }
}

void onEnter() { enter(Phase::Ready); }

bool onEvent(const Event &event) {
  const bool press = event.type == EventType::ButtonPressed;
  const auto id = static_cast<buttons::Id>(event.source);
  if (phase.is(Phase::Ready) && press &&
      (id == buttons::Id::Up || id == buttons::Id::Down)) {
    aim = id == buttons::Id::Up ? (aim + 2) % 3 : (aim + 1) % 3;
    app_manager::invalidate();
    return true;
  }
  if (id != buttons::Id::A) {
    return false;
  }
  if (phase.is(Phase::Ready) && press) {
    led_fx::meter(0); // El cuadro sale aquí mismo
    meterLatencyMs = millis() - event.timestamp;
    Serial.printf("GAME medidor latencia=%lums\r\n",
                  static_cast<unsigned long>(meterLatencyMs));
    enter(Phase::Meter);
  } else if (phase.is(Phase::Meter) &&
             event.type == EventType::ButtonReleased) {
    const uint32_t now = millis();
    power = game::pingPong(phase.elapsed(now), METER_PERIOD_MS);
    keeper = rng.below(3);
    scored = power <= MAX_POWER && keeper != aim;
    led_fx::stop();
    frames.start(SHOT_FRAMES, now);
    frameAt = now;
    drawnAtShot = app_manager::stats().frames;
    ++shots;
    Serial.printf("GAME cuadro 0\r\n");
    enter(Phase::Shot);
  }
  return true; // A no hace nada más en las otras fases
}

void tick() {
  const uint32_t now = millis();
  switch (phase.get()) {
  case Phase::Meter:
    led_fx::meter(game::pingPong(phase.elapsed(now), METER_PERIOD_MS));
    break;
  case Phase::Shot:
    if (frames.advance(now, app_manager::idle(), cfg::game::FRAME_MS)) {
      const uint32_t gap = now - frameAt;
      minGapMs = min(minGapMs, gap);
      maxGapMs = max(maxGapMs, gap);
      frameAt = now;
      Serial.printf("GAME cuadro %u +%lums\r\n", frames.index(),
                    static_cast<unsigned long>(gap));
      app_manager::invalidate();
    } else if (frames.done()) {
      Serial.printf("GAME tiro semilla=%lu n=%lu dir=%u pot=%u portero=%u "
                    "%s dibujados=%lu\r\n",
                    static_cast<unsigned long>(seed),
                    static_cast<unsigned long>(shots), aim, power, keeper,
                    scored              ? "gol"
                    : power > MAX_POWER ? "afuera"
                                        : "atajada",
                    static_cast<unsigned long>(app_manager::stats().frames -
                                               drawnAtShot));
      led_fx::play(scored ? led_fx::Effect::Goal : led_fx::Effect::Error);
      resultTimer.start(now, RESULT_MS);
      enter(Phase::Result);
    }
    break;
  case Phase::Result:
    if (resultTimer.fired(now)) {
      enter(Phase::Ready);
    }
    break;
  default:
    break;
  }
}

// Cancha de lado: portería a la derecha con tres alturas; el balón llega en
// SHOT_FRAMES cuadros y el portero se lanza en el último.
void drawShot(gfx::Framebuffer &fb, const app_manager::Area &body) {
  using gfx::Color;
  const int16_t goalH = body.h - 2;
  const int16_t goalX = body.x + body.w - 18;
  const int16_t goalY = body.y + 1;
  const int16_t third = goalH / 3;
  fb.drawRect(goalX, goalY, 16, goalH, Color::Black);
  const uint8_t last = SHOT_FRAMES - 1;
  const uint8_t i = frames.index();
  const uint8_t keeperAt = i == last ? keeper : 1;
  fb.fillRect(goalX + 2, goalY + keeperAt * third + 1, 4, third - 2,
              Color::Black);
  const int16_t ball = 5;
  const int16_t x0 = body.x + 4;
  const int16_t y0 = body.y + (body.h - ball) / 2;
  const int16_t x1 = goalX + 8;
  const int16_t y1 =
      power > MAX_POWER ? body.y : goalY + aim * third + (third - ball) / 2;
  fb.fillRect(x0 + (x1 - x0) * i / last, y0 + (y1 - y0) * i / last, ball, ball,
              Color::Black);
}

void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  app_manager::Area body = theme::drawTitle(fb, area, "Motor de juego");
  const Phase now = phase.get();
  body = theme::drawSoftkeys(fb, body,
                             now == Phase::Ready   ? "Tirar"
                             : now == Phase::Meter ? "Suelta"
                                                   : nullptr,
                             now == Phase::Meter ? nullptr : "Salir");
  if (now == Phase::Shot) {
    drawShot(fb, body);
    return;
  }
  char lines[2][24];
  if (now == Phase::Ready) {
    snprintf(lines[0], sizeof(lines[0]), "Mantén A");
    snprintf(lines[1], sizeof(lines[1]), "Dir: %s", AIM_NAMES[aim]);
  } else if (now == Phase::Meter) {
    snprintf(lines[0], sizeof(lines[0]), "Potencia...");
    snprintf(lines[1], sizeof(lines[1]), "Dir: %s", AIM_NAMES[aim]);
  } else {
    snprintf(lines[0], sizeof(lines[0]), "%s",
             scored              ? "¡GOL!"
             : power > MAX_POWER ? "¡Afuera!"
                                 : "¡Atajada!");
    snprintf(lines[1], sizeof(lines[1]), "Pot %u%% Port %s", power * 100 / 255,
             AIM_NAMES[keeper]);
  }
  const int16_t lh = theme::FONT.lineHeight;
  const int16_t y = body.y + (body.h - 2 * lh) / 2;
  theme::drawCentered(fb, body, y, lines[0]);
  theme::drawCentered(fb, body, y + lh, lines[1]);
}

const app_manager::App APP = {"game_demo", false, onEnter, onExit,
                              onEvent,     draw,  tick};

} // namespace demo

void runGame(const char *mode, size_t argc, const long *numbers) {
  if (mode[0] == '\0') {
    Serial.printf("GAME estado=%s semilla=%lu tiros=%lu dir=%s pot=%u "
                  "portero=%s latencia_medidor=%lums cuadro_min=%lums "
                  "cuadro_max=%lums (FRAME_MS=%lu)\r\n",
                  demo::PHASE_NAMES[static_cast<uint8_t>(demo::phase.get())],
                  static_cast<unsigned long>(demo::seed),
                  static_cast<unsigned long>(demo::shots),
                  demo::AIM_NAMES[demo::aim], demo::power,
                  demo::AIM_NAMES[demo::keeper],
                  static_cast<unsigned long>(demo::meterLatencyMs),
                  static_cast<unsigned long>(
                      demo::minGapMs == UINT32_MAX ? 0 : demo::minGapMs),
                  static_cast<unsigned long>(demo::maxGapMs),
                  static_cast<unsigned long>(cfg::game::FRAME_MS));
  } else if (strcmp(mode, "demo") == 0 && argc <= 3) {
    // Sin semilla, una al azar (como lo hará la partida de 1 jugador).
    demo::seed = argc == 3 ? static_cast<uint32_t>(numbers[2]) : esp_random();
    demo::rng.seed(demo::seed);
    demo::aim = 1;
    demo::shots = 0;
    demo::minGapMs = UINT32_MAX;
    demo::maxGapMs = 0;
    if (app_manager::depth() == 0 ||
        app_manager::at(app_manager::depth() - 1) != &demo::APP) {
      app_manager::push(demo::APP);
    } else {
      demo::enter(demo::Phase::Ready);
    }
    Serial.printf("OK semilla=%lu\r\n", static_cast<unsigned long>(demo::seed));
  } else if (strcmp(mode, "rng") == 0 && argc >= 3 && argc <= 5) {
    // Para comparar con pcg32() de tools/test_game_engine.py.
    game::Rng rng(static_cast<uint32_t>(numbers[2]),
                  argc >= 4 ? static_cast<uint32_t>(numbers[3]) : 0);
    const long count = argc == 5 ? constrain(numbers[4], 1L, 64L) : 8;
    Serial.print("RNG");
    for (long i = 0; i < count; ++i) {
      Serial.printf(" %08lX", static_cast<unsigned long>(rng.next()));
    }
    Serial.print("\r\n");
  } else if (strcmp(mode, "pen") == 0 && argc <= 3) {
    // Con la semilla se saben los tiros de la CPU (games/penalty.h): en un
    // badge provisionado sería ganar el Guante de Oro sin atajar.
    if (argc == 3 && identity::provisioned()) {
      Serial.println("ERR badge provisionado: sin semilla");
      return;
    }
    penalty_app::setSeed(argc == 3 ? static_cast<uint32_t>(numbers[2]) : 0);
    if (app_manager::at(app_manager::depth() - 1) != &penalty_app::APP) {
      app_manager::open(penalty_app::APP.name);
    }
    Serial.println("OK penales");
  } else if (strcmp(mode, "cup") == 0 && argc <= 3) {
    // La Copa no da estampas: la semilla se acepta también con provisión.
    cup_app::setSeed(argc == 3 ? static_cast<uint32_t>(numbers[2]) : 0);
    if (app_manager::at(app_manager::depth() - 1) != &cup_app::APP) {
      app_manager::open(cup_app::APP.name);
    }
    Serial.println("OK copa");
  } else if (strcmp(mode, "fut") == 0 && argc <= 3) {
    // Sin premio: la semilla se acepta también con provisión.
    futbolito_app::setSeed(argc == 3 ? static_cast<uint32_t>(numbers[2]) : 0);
    if (app_manager::at(app_manager::depth() - 1) != &futbolito_app::APP) {
      app_manager::open(futbolito_app::APP.name);
    }
    Serial.println("OK futbolito");
  } else if (strcmp(mode, "lab") == 0 && argc <= 3) {
    // Si ya está abierto, lo reabre en el nivel pedido.
    laberinto_app::setLevel(argc == 3 ? static_cast<uint8_t>(numbers[2]) : 0);
    if (app_manager::at(app_manager::depth() - 1) == &laberinto_app::APP) {
      app_manager::pop();
    }
    app_manager::open(laberinto_app::APP.name);
    Serial.println("OK laberinto");
  } else if (strcmp(mode, "rec") == 0 && argc == 2) {
    const penalty_app::Records &r = penalty_app::records();
    Serial.printf("PEN partidas=%u ganadas=%u racha=%u mejor_racha=%u "
                  "atajadas=%u visto=%u,%u,%u guante=%d\r\n",
                  r.played, r.won, r.streak, r.bestStreak, r.bestSaves,
                  r.seen[0], r.seen[1], r.seen[2],
                  specials::owned(specials::Id::GoldenGlove));
  } else {
    Serial.println("ERR uso: game [demo [semilla] | rng <semilla> [stream] "
                   "[n] | pen [semilla] | cup [semilla] | fut [semilla] | "
                   "lab [nivel] | rec]");
  }
}

// --- card --------------------------------------------------------------------
// Edita la estampa que muestra el gafete sin pasar por la app Mi
// Estampa; el configurador usa NICK, CARD y AVTR.
void printCard() {
  const card::Card &mine = card::get();
  char nick[card::NICK_BYTES + 1];
  card::nickname(nick, sizeof(nick));
  char handle[card::HANDLE_BYTES + 1] = {};
  memcpy(handle, mine.handle, card::HANDLE_BYTES);
  const char *team = card::teamName(mine.team);
  const char *position = card::positionName(mine.position);
  Serial.printf("CARD nick=\"%s\" team=%d (%s) pos=%d (%s) no=%u stats=%u,%u,"
                "%u,%u handle=\"%s\" flags=0x%02X sig=",
                nick, mine.team == card::NONE ? -1 : mine.team,
                team != nullptr ? team : "ninguna",
                mine.position == card::NONE ? -1 : mine.position,
                position != nullptr ? position : "ninguna", mine.badgeNo,
                mine.stats[0], mine.stats[1], mine.stats[2], mine.stats[3],
                handle, mine.flags);
  printHex(mine.sig, sizeof(mine.sig));
  Serial.print("\r\n");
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
  if (strcmp(mode, "avatar") == 0 && argc == 2) {
    uint8_t image[cfg::card::AVATAR_BYTES]; // En la pila: solo la consola
    if (!card::avatar(image)) {
      Serial.println("ERR sin avatar");
      return;
    }
    Serial.print("AVATAR ");
    printHex(image, sizeof(image));
    Serial.print("\r\n");
    return;
  }
  if (strcmp(mode, "nick") == 0 && argc >= 3) {
    ok = card::setNickname(nick) == card::Edit::Ok;
  } else if (strcmp(mode, "team") == 0 && argc == 3) {
    ok = card::setTeam(catalogIndex(value));
  } else if (strcmp(mode, "pos") == 0 && argc == 3) {
    ok = card::setPosition(catalogIndex(value));
  } else if (strcmp(mode, "no") == 0 && argc == 3 && value >= 0 &&
             value <= 0xFFFF) {
    ok = card::setBadgeNo(value); // Falla si está provisionado
  } else if (strcmp(mode, "reset") == 0 && argc == 2) {
    ok = card::reset();
  } else {
    Serial.println("ERR uso: card [nick <texto> | team <n> | pos <n> | no <n> "
                   "| avatar | reset]");
    return;
  }
  if (!ok) {
    Serial.println("ERR valor no válido o no se pudo guardar");
    return;
  }
  app_manager::invalidate(); // El gafete muestra el cambio
  Serial.println("OK");
}

// --- album -------------------------------------------------------------------
// Estampas de prueba para el álbum hasta que haya
// intercambios reales entre badges. Datos fijos por número para poder
// repetirlas. Las de asistente van firmadas como las de otro badge: con la
// clave de desarrollo que tendría este badge con ese dorsal (como Eco) y con
// su token hacia mí, así tools/verify_album.py --self-mac las verifica. Las
// especiales, con mi clave, como las de services/specials.
card::Card testCard(uint8_t type, uint16_t number, uint8_t team,
                    uint8_t rarity) {
  card::Card c = {};
  c.version = card::VERSION;
  c.type = type;
  c.badgeNo = number;
  char nick[card::NICK_BYTES + 1];
  snprintf(nick, sizeof(nick), "%s %u",
           type == card::ATTENDEE ? "Prueba" : "Especial", number);
  memcpy(c.nickname, nick, strlen(nick));
  c.team = team;
  c.position = number % card::positionCount();
  for (uint8_t s = 0; s < card::STAT_COUNT; ++s) {
    c.stats[s] = (number * 7 + s * 29) % 100;
  }
  c.rarity = rarity;
  if (type != card::ATTENDEE) {
    identity::signCard(&c);
  }
  return c;
}

uint8_t testRarity(uint16_t number) {
  return number % 20 == 0  ? card::GOLD
         : number % 5 == 0 ? card::SILVER
                           : card::COMMON;
}

// `fill` y `stress` usan un nonce fijo por dorsal: así `album check` rehace
// cada entrada y la compara con la guardada.
uint32_t testNonce(uint16_t number) { return number * 0x9E3779B9u; }

// Estampa de asistente firmada y su token hacia mí con `nonce`.
card::Card testAttendee(uint16_t number, uint8_t team, uint8_t rarity,
                        uint32_t nonce, uint8_t *token) {
  card::Card c = testCard(card::ATTENDEE, number, team, rarity);
  if (villa_tour::isMaster(number)) {
    // Un maestro lleva su pedazo del reto de villas (20 hex) en el handle.
    char piece[card::HANDLE_BYTES + 1];
    snprintf(piece, sizeof(piece), "%08lx%08lx%04x",
             static_cast<unsigned long>(testNonce(number)),
             static_cast<unsigned long>(~testNonce(number)), number);
    memcpy(c.handle, piece, card::HANDLE_BYTES);
    c.flags |= card::FLAG_HANDLE;
  }
  uint8_t key[identity::KEY_BYTES];
  identity::devKey(number, key);
  identity::cardSig(key, &c, c.sig);
  identity::tokenWith(key, number, card::get().badgeNo, nonce, token);
  return c;
}

card::Card fillCard(uint16_t number, uint8_t *token) {
  return testAttendee(number, number % card::teamCount(), testRarity(number),
                      testNonce(number), token);
}

void printAlbum() {
  const album::Stats s = album::stats();
  Serial.printf("ALBUM collected=%u/%u total=%u attendees=%u out_of_range=%u "
                "challenges=%u specials=%u rarity=%u/%u/%u bytes=%lu "
                "save=%lu/%lums last=%s\r\n",
                album::collected(), cfg::album::ATTENDEES, s.total, s.attendees,
                s.outOfRange, s.challenges, s.specials, s.rarity[card::COMMON],
                s.rarity[card::SILVER], s.rarity[card::GOLD],
                static_cast<unsigned long>(s.bytes),
                static_cast<unsigned long>(s.lastSaveMs),
                static_cast<unsigned long>(s.maxSaveMs),
                album::resultName(album::lastResult()));
  Serial.print("TEAMS");
  for (uint8_t i = 0; i < card::teamCount(); ++i) {
    Serial.printf(" %u=%u", i, static_cast<unsigned>(album::teamCount(i)));
  }
  Serial.printf(" none=%u\r\n",
                static_cast<unsigned>(album::teamCount(card::NONE)));
  const album_avatars::Stats a = album_avatars::stats();
  Serial.printf("AV avatars=%u buckets=%u init=%lums save=%lu/%lums\r\n",
                a.avatars, a.buckets, static_cast<unsigned long>(a.initMs),
                static_cast<unsigned long>(a.lastSaveMs),
                static_cast<unsigned long>(a.maxSaveMs));
}

void printVilla() {
  const uint16_t no = identity::badgeNo();
  char bitmap[card::TEAM_COUNT + 1];
  for (uint8_t v = 0; v < card::TEAM_COUNT; ++v) {
    bitmap[v] = villa_tour::visited(v) ? '1' : '0';
  }
  bitmap[card::TEAM_COUNT] = '\0';
  Serial.printf(
      "VILLA master=%d villa=%d visited=%u/%u %s\r\n", villa_tour::isMaster(no),
      villa_tour::villaOf(no) == card::NONE ? -1 : villa_tour::villaOf(no),
      villa_tour::visitedCount(), card::TEAM_COUNT, bitmap);
}

void listAlbum() {
  for (size_t i = 0; i < album::count(); ++i) {
    const album::Entry &e = *album::at(i);
    char nick[card::NICK_BYTES + 1] = {};
    memcpy(nick, e.card.nickname, card::NICK_BYTES);
    Serial.printf("  %3u #%-4u type=%u team=%d rar=%u tok=", e.order,
                  e.card.badgeNo, e.card.type,
                  e.card.team == card::NONE ? -1 : e.card.team, e.card.rarity);
    printHex(e.token, sizeof(e.token));
    Serial.printf(" nonce=%08lX \"%s\"\r\n",
                  static_cast<unsigned long>(album::nonceOf(e)), nick);
  }
  Serial.printf("OK %u estampas\r\n", static_cast<unsigned>(album::count()));
}

// Tras `album fill`/`album stress` y un corte: album.bin cargó (si no, el
// álbum queda vacío y tools/fs_powercut.py --album lo ve como pérdida), cada
// entrada es la que generan fill/stress, en orden de llegada, sin repetidas
// y sin la mía. Las de `album add`/`forge` no pasan (nonce al azar).
void runAlbumCheck() {
  start(ALBUM, 0);
  const uint32_t begin = millis();
  const uint16_t mine = card::get().badgeNo;
  uint16_t lastOrder = 0;
  uint16_t maxNo = 0;
  for (size_t i = 0; i < album::count(); ++i) {
    const album::Entry &e = *album::at(i);
    const card::Card &c = e.card;
    album::Entry expected = {};
    if (c.type == card::ATTENDEE) {
      expected.card = fillCard(c.badgeNo, expected.token);
      const uint32_t nonce = testNonce(c.badgeNo);
      memcpy(expected.nonce, &nonce, sizeof(expected.nonce));
      maxNo = max(maxNo, c.badgeNo);
    } else {
      expected.card = testCard(c.type, c.badgeNo, card::NONE, card::GOLD);
      // O la del catálogo: stress pasa los hitos de colección.
      if (memcmp(&expected.card, &c, sizeof(c)) != 0) {
        specials::make(c.type, c.badgeNo, expected.card);
      }
    }
    expected.order = e.order;
    const char *problem =
        e.order <= lastOrder                   ? "orden fuera de secuencia"
        : album::find(c.type, c.badgeNo) != &e ? "repetida"
        : c.type == card::ATTENDEE && c.badgeNo == mine ? "es la mía"
        : memcmp(&expected, &e, sizeof(e)) != 0         ? "contenido distinto"
                                                        : nullptr;
    if (problem != nullptr) {
      finish(false, "entrada %u (tipo %u #%u): %s", static_cast<unsigned>(i),
             c.type, c.badgeNo, problem);
      return;
    }
    lastOrder = e.order;
  }
  // tmp=1: el corte dejó el temporal de storage::save(); el siguiente
  // guardado lo reemplaza.
  finish(true, "count=%u cap=%u collected=%u max_no=%u tmp=%d check=%lums",
         static_cast<unsigned>(album::count()),
         static_cast<unsigned>(cfg::album::CAPACITY), album::collected(), maxNo,
         storage::exists("album.bin.tmp"),
         static_cast<unsigned long>(millis() - begin));
}

// Agrega las estampas de fill una a una (cada una reescribe album.bin, como
// un intercambio IR) para cortar la energía a media escritura. "saved=" sale
// después de cada guardado completo: tras el corte esa estampa debe seguir.
void startAlbumStress() {
  avatarStress = false;
  uint16_t maxNo = 0;
  for (size_t i = 0; i < album::count(); ++i) {
    const card::Card &c = album::at(i)->card;
    if (c.type == card::ATTENDEE) {
      maxNo = max(maxNo, c.badgeNo);
    }
  }
  albumNext = maxNo + 1;
  Serial.printf("OK guardando desde #%u con %u estampas ('stop', lleno o "
                "corta la energía)\r\n",
                albumNext, static_cast<unsigned>(album::count()));
  start(ALBUM, 0);
}

void updateAvatarStress();

void updateAlbumStress() {
  if (avatarStress) {
    updateAvatarStress();
    return;
  }
  if (albumNext == card::get().badgeNo) {
    ++albumNext; // La mía no se pega
  }
  uint8_t token[album::TOKEN_BYTES];
  const card::Card c = fillCard(albumNext, token);
  const album::Result result = album::add(c, token, testNonce(albumNext));
  app_manager::invalidate();
  if (result == album::Result::Full) {
    finish(true, "álbum lleno con %u estampas",
           static_cast<unsigned>(album::count()));
  } else if (result != album::Result::Added) {
    finish(false, "#%u: %s", albumNext, album::resultName(result));
  } else {
    Serial.printf("saved=%u #%u %lums\r\n",
                  static_cast<unsigned>(album::count()), albumNext,
                  static_cast<unsigned long>(album::stats().lastSaveMs));
    ++albumNext;
  }
}

void fillAlbum(long attendees, long specials) {
  const uint32_t begin = millis();
  uint16_t added = 0;
  uint16_t full = 0;
  auto tally = [&](album::Result result) {
    added += result == album::Result::Added;
    full += result == album::Result::Full;
  };
  for (long no = 1; no <= attendees; ++no) {
    uint8_t token[album::TOKEN_BYTES];
    const card::Card c = fillCard(no, token);
    tally(album::add(c, token, testNonce(no), false));
  }
  for (long id = 1; id <= specials; ++id) {
    tally(album::add(testCard(card::SPECIAL, id, card::NONE, card::GOLD),
                     nullptr, 0, false));
  }
  const uint32_t addMs = millis() - begin;
  const bool ok = album::save();
  app_manager::invalidate();
  Serial.printf("%s added=%u full=%u count=%u add=%lums save=%lums\r\n",
                ok ? "OK" : "ERR no se pudo guardar", added, full,
                static_cast<unsigned>(album::count()),
                static_cast<unsigned long>(addMs),
                static_cast<unsigned long>(album::stats().lastSaveMs));
}

// Avatar de prueba: se reconoce por el dorsal y la generación `gen`, sin
// guardar nada aparte (`album avcheck` lo vuelve a calcular).
void testAvatar(uint16_t number, uint8_t gen, uint8_t *out) {
  for (size_t i = 0; i < album_avatars::BYTES; ++i) {
    out[i] = static_cast<uint8_t>(number * 37 + i * 11 + gen * 101 + (i >> 3));
  }
}

void listAvatars() {
  for (size_t i = 0; i < album::count(); ++i) {
    const album::Entry &e = *album::at(i);
    const uint16_t crc = album_avatars::crc(e.card.badgeNo);
    if (e.card.type == card::ATTENDEE && crc != 0) {
      Serial.printf(
          "  #%-4u crc=%04X order=%u bucket=%u slot=%u\r\n", e.card.badgeNo,
          crc, e.order,
          static_cast<unsigned>((e.order - 1) / album_avatars::SLOTS),
          static_cast<unsigned>((e.order - 1) % album_avatars::SLOTS));
    }
  }
  Serial.printf("OK %u avatares\r\n", album_avatars::count());
}

void printAvatar(long number) {
  uint8_t image[album_avatars::BYTES];
  const uint32_t begin = millis();
  if (!album_avatars::get(number, image)) {
    Serial.printf("ERR #%ld no tiene avatar\r\n", number);
    return;
  }
  const uint32_t ms = millis() - begin;
  Serial.print("OK ");
  printHex(image, sizeof(image));
  Serial.printf(" read=%lums\r\n", static_cast<unsigned long>(ms));
}

void addAvatar(long number, long gen) {
  uint8_t image[album_avatars::BYTES];
  testAvatar(number, gen, image);
  const album_avatars::Result result = album_avatars::set(number, image);
  Serial.printf("%s %s #%ld avatars=%u save=%lums\r\n",
                result == album_avatars::Result::Failed ||
                        result == album_avatars::Result::NoStamp
                    ? "ERR"
                    : "OK",
                album_avatars::resultName(result), number,
                album_avatars::count(),
                static_cast<unsigned long>(album_avatars::stats().lastSaveMs));
}

void fillAvatars(long gen) {
  const uint32_t begin = millis();
  uint16_t saved = 0;
  uint16_t failed = 0;
  uint8_t image[album_avatars::BYTES];
  for (size_t i = 0; i < album::count(); ++i) {
    const card::Card &c = album::at(i)->card;
    if (c.type != card::ATTENDEE || album_avatars::crc(c.badgeNo) != 0) {
      continue;
    }
    testAvatar(c.badgeNo, gen, image);
    const album_avatars::Result result = album_avatars::set(c.badgeNo, image);
    saved += result == album_avatars::Result::Saved;
    failed += result == album_avatars::Result::Failed;
  }
  const album_avatars::Stats s = album_avatars::stats();
  Serial.printf("%s saved=%u failed=%u avatars=%u buckets=%u total=%lums "
                "save=%lu/%lums\r\n",
                failed == 0 ? "OK" : "ERR", saved, failed, s.avatars, s.buckets,
                static_cast<unsigned long>(millis() - begin),
                static_cast<unsigned long>(s.lastSaveMs),
                static_cast<unsigned long>(s.maxSaveMs));
}

void startAvatarStress() {
  avatarStress = true;
  albumNext = 0;
  Serial.printf("OK guardando avatares de %u estampas ('stop' o corta la "
                "energía)\r\n",
                static_cast<unsigned>(album::count()));
  start(ALBUM, 0);
}

void updateAvatarStress() {
  // Tras un corte sigue donde iba: salta a los que ya tienen avatar.
  while (albumNext < album::count() &&
         (album::at(albumNext)->card.type != card::ATTENDEE ||
          album_avatars::crc(album::at(albumNext)->card.badgeNo) != 0)) {
    ++albumNext;
  }
  if (albumNext >= album::count()) {
    avatarStress = false;
    finish(true, "avatares=%u de %u estampas", album_avatars::count(),
           static_cast<unsigned>(album::count()));
    return;
  }
  const uint16_t number = album::at(albumNext)->card.badgeNo;
  uint8_t image[album_avatars::BYTES];
  testAvatar(number, 0, image);
  const album_avatars::Result result = album_avatars::set(number, image);
  if (result == album_avatars::Result::Failed) {
    avatarStress = false;
    finish(false, "#%u: %s", number, album_avatars::resultName(result));
    return;
  }
  Serial.printf("saved=%u #%u %lums\r\n", album_avatars::count(), number,
                static_cast<unsigned long>(album_avatars::stats().lastSaveMs));
  ++albumNext;
}

// Tras `album avfill`/`avstress` y un corte: cada avatar que el índice dice
// que hay se lee y es el de generación 0 de su dorsal, y ningún lugar vacío
// dejó algo a medias. tmp=1: el corte dejó el temporal de storage::save().
void runAvatarCheck() {
  start(ALBUM, 0);
  const uint32_t begin = millis();
  uint16_t checked = 0;
  uint8_t image[album_avatars::BYTES];
  uint8_t expected[album_avatars::BYTES];
  for (size_t i = 0; i < album::count(); ++i) {
    const card::Card &c = album::at(i)->card;
    if (c.type != card::ATTENDEE || album_avatars::crc(c.badgeNo) == 0) {
      continue;
    }
    testAvatar(c.badgeNo, 0, expected);
    const char *problem = !album_avatars::get(c.badgeNo, image) ? "no se lee"
                          : memcmp(image, expected, sizeof(image)) != 0
                              ? "contenido distinto"
                              : nullptr;
    if (problem != nullptr) {
      finish(false, "#%u: %s", c.badgeNo, problem);
      return;
    }
    ++checked;
  }
  bool tmp = false;
  char name[16];
  for (size_t k = 0; k < album_avatars::BUCKETS; ++k) {
    snprintf(name, sizeof(name), "av%u.bin.tmp", static_cast<unsigned>(k));
    tmp = tmp || storage::exists(name);
  }
  finish(checked == album_avatars::count(),
         "avatares=%u verificados=%u tmp=%d check=%lums",
         album_avatars::count(), checked, tmp,
         static_cast<unsigned long>(millis() - begin));
}

void runAlbum(const char *mode, size_t argc, const long *numbers) {
  auto arg = [&](size_t i, long fallback) {
    return i < argc ? numbers[i] : fallback;
  };
  const long number = arg(2, -1);
  constexpr long CAPACITY = cfg::album::CAPACITY;
  album::Result result = album::Result::None;
  if (mode[0] == '\0') {
    printAlbum();
    return;
  } else if (strcmp(mode, "list") == 0) {
    listAlbum();
    return;
  } else if (strcmp(mode, "check") == 0) {
    runAlbumCheck();
    return;
  } else if (strcmp(mode, "stress") == 0) {
    startAlbumStress();
    return;
  } else if (strcmp(mode, "av") == 0) {
    if (number < 0) {
      listAvatars();
    } else {
      printAvatar(number);
    }
    return;
  } else if (strcmp(mode, "avadd") == 0 && number > 0 && number <= 0xFFFF) {
    addAvatar(number, arg(3, 0));
    return;
  } else if (strcmp(mode, "avfill") == 0) {
    fillAvatars(arg(2, 0));
    return;
  } else if (strcmp(mode, "avstress") == 0) {
    startAvatarStress();
    return;
  } else if (strcmp(mode, "avcheck") == 0) {
    runAvatarCheck();
    return;
  } else if (strcmp(mode, "qr") == 0) {
    char text[album::QR_TEXT_MAX];
    album::qrText(text);
    const bool ok = gfx::qr::encode(text, gfx::qr::Ecc::Medium, qrCode);
    Serial.printf("%s %s v%u ecc=%c %u/%u\r\n", ok ? "OK" : "ERR", text,
                  qrCode.version(), gfx::qr::eccName(qrCode.ecc),
                  album::collected(), cfg::album::ATTENDEES);
    return;
  } else if (strcmp(mode, "clear") == 0) {
    const bool ok = album::clear();
    app_manager::invalidate();
    Serial.println(ok ? "OK" : "ERR no se pudo borrar album.bin o avatares");
    return;
  }
  if (strcmp(mode, "award") == 0 && argc < 3) {
    for (size_t i = 0; i < static_cast<size_t>(specials::Id::Count); ++i) {
      const specials::Id id = static_cast<specials::Id>(i);
      const specials::Def &d = specials::def(id);
      Serial.printf("  %2u type=%u #%-3u rar=%u %s \"%s\" (%s)\r\n",
                    static_cast<unsigned>(i), d.type, d.number, d.rarity,
                    specials::owned(id) ? "TENGO" : "falta", d.name, d.text);
    }
    Serial.printf("OK %u especiales\r\n",
                  static_cast<unsigned>(specials::Id::Count));
    return;
  }
  // Una especial de la consola va firmada con mi clave: en un badge
  // provisionado sería una estampa ganada sin ganarla.
  const bool special = strcmp(mode, "special") == 0 ||
                       strcmp(mode, "award") == 0 ||
                       (strcmp(mode, "fill") == 0 && arg(3, 0) > 0);
  if (special && identity::provisioned()) {
    Serial.println("ERR badge provisionado: las especiales se ganan");
    return;
  }
  if (strcmp(mode, "award") == 0 && number >= 0 &&
      number < static_cast<long>(specials::Id::Count)) {
    result = specials::award(static_cast<specials::Id>(number));
  } else if (strcmp(mode, "fill") == 0 && number >= 0 && number <= CAPACITY &&
             arg(3, 0) >= 0 && arg(3, 0) <= CAPACITY) {
    fillAlbum(number, arg(3, 0));
    return;
  } else if ((strcmp(mode, "add") == 0 || strcmp(mode, "forge") == 0) &&
             number >= 0 && number <= 0xFFFF) {
    const bool forge = mode[0] == 'f';
    const long team =
        forge ? number % card::teamCount() : arg(3, number % card::teamCount());
    const uint32_t nonce = esp_random();
    uint8_t token[album::TOKEN_BYTES];
    card::Card c = testAttendee(
        number, team < 0 ? card::NONE : team,
        forge ? testRarity(number) : arg(4, testRarity(number)), nonce, token);
    if (forge) {
      // "Me subí a oro" después de firmar: el badge la guarda (no puede
      // verificar firmas ajenas) y tools/verify_album.py la rechaza.
      c.rarity = c.rarity == card::GOLD ? card::SILVER : card::GOLD;
    }
    result = album::add(c, token, nonce);
  } else if (strcmp(mode, "special") == 0 && number >= 0 && number <= 0xFFFF) {
    result = album::add(
        testCard(card::SPECIAL, number, card::NONE, arg(3, card::GOLD)),
        nullptr, 0);
  } else {
    Serial.println(
        "ERR uso: album [list | add <no> [team] [rar] | special "
        "<id> [rar] | award [i] | forge <no> | fill <n> [s] | "
        "stress | check | av [no] | avadd <no> [g] | avfill [g] | avstress | "
        "avcheck | clear | qr]");
    return;
  }
  app_manager::invalidate();
  const bool ok = result == album::Result::Added ||
                  result == album::Result::Updated ||
                  result == album::Result::Duplicate;
  Serial.printf("%s %s %u/%u save=%lums\r\n", ok ? "OK" : "ERR",
                album::resultName(result), album::collected(),
                cfg::album::ATTENDEES,
                static_cast<unsigned long>(album::stats().lastSaveMs));
}

// --- id ----------------------------------------------------------------------
// Identidad. `id prov` es la provisión de desarrollo; la de producción
// la hace tools/provision.py. La clave nunca se imprime: solo su id
// (SHA-256 truncado), y la estampa firmada para verificarla en la PC
// (tools/identity.py).
void printIdentity() {
  const uint8_t *mac = identity::mac();
  Serial.printf("ID prov=%d no=%u key=%08lX mac=%02X:%02X:%02X:%02X:%02X:%02X "
                "card=",
                identity::provisioned(), identity::badgeNo(),
                static_cast<unsigned long>(identity::keyId()), mac[0], mac[1],
                mac[2], mac[3], mac[4], mac[5]);
  printHex(&card::get(), sizeof(card::Card));
  Serial.print("\r\n");
}

bool parseHex(const char *text, uint8_t *out, size_t length) {
  if (strlen(text) != length * 2) {
    return false;
  }
  for (size_t i = 0; i < length; ++i) {
    char pair[3] = {text[2 * i], text[2 * i + 1], '\0'};
    char *end = nullptr;
    out[i] = strtoul(pair, &end, 16);
    if (end != pair + 2) {
      return false;
    }
  }
  return true;
}

// strtoul completo (los nonces no caben en long); sin saturar.
bool parseUnsigned(const char *text, unsigned long max, unsigned long &value) {
  char *end = nullptr;
  errno = 0;
  value = strtoul(text, &end, 0);
  return end != text && *end == '\0' && text[0] != '-' && errno == 0 &&
         value <= max;
}

void runId(size_t argc, char **argv) {
  const char *mode = argc > 1 ? argv[1] : "";
  unsigned long no = 0;
  unsigned long nonce = 0;
  if (argc == 1) {
    printIdentity();
  } else if (strcmp(mode, "test") == 0 && argc == 2) {
    const bool ok = identity::selfTest();
    uint8_t tok[identity::TOKEN_BYTES];
    const uint32_t begin = micros();
    identity::token(1, 0, tok); // Lo que cuesta cada token (y cada firma)
    const uint32_t us = micros() - begin;
    Serial.printf("%s token=%luus\r\n",
                  ok ? "OK autoprueba" : "ERR autoprueba fallida",
                  static_cast<unsigned long>(us));
  } else if (strcmp(mode, "token") == 0 && argc == 4 &&
             parseUnsigned(argv[2], 0xFFFF, no) &&
             parseUnsigned(argv[3], 0xFFFFFFFFUL, nonce)) {
    uint8_t tok[identity::TOKEN_BYTES];
    identity::token(no, nonce, tok);
    Serial.print("TOKEN ");
    printHex(tok, sizeof(tok));
    Serial.print("\r\n");
  } else if (strcmp(mode, "prov") == 0 && argc == 4 &&
             parseUnsigned(argv[2], 0xFFFF, no)) {
    uint8_t key[identity::KEY_BYTES];
    const bool ok =
        parseHex(argv[3], key, sizeof(key)) && identity::provision(no, key);
    memset(key, 0, sizeof(key));
    card::syncIdentity();
    app_manager::invalidate(); // El gafete muestra el dorsal
    Serial.println(ok ? "OK" : "ERR dorsal 0, clave no válida o NVS");
  } else if (strcmp(mode, "clear") == 0 && argc == 2) {
    const bool ok = identity::clear();
    card::syncIdentity();
    app_manager::invalidate();
    Serial.println(ok ? "OK" : "ERR no se pudo borrar de NVS");
  } else {
    Serial.println("ERR uso: id [test | token <no> <nonce> | prov <no> <hex> "
                   "| clear]");
  }
}

// --- wifi --------------------------------------------------------------------
// Prueba del servidor HTTP sin teléfono: el propio badge se conecta a su
// servidor desde otra tarea (la petición espera al loop). Por 127.0.0.1: lwIP
// no regresa por loopback lo que va a la IP del AP (4.3.2.1 da
// EHOSTUNREACH); `wifi` muestra si esa interfaz está arriba con DHCP. `dns`:
// la misma prueba por UDP al DNS del portal cautivo (una respuesta).
struct HttpTest {
  char request[cfg::usb::MAX_LINE];
  size_t length;
  bool dns;
};
HttpTest httpTest;
std::atomic<bool> httpBusy{false};
constexpr size_t HTTP_REPLY_MAX = sizeof(wifi_page::GZ) + 512; // + cabecera

void httpTask(void *) {
  uint8_t *reply = static_cast<uint8_t *>(malloc(HTTP_REPLY_MAX));
  size_t got = 0;
  const bool dns = httpTest.dns;
  const int sock = socket(AF_INET, dns ? SOCK_DGRAM : SOCK_STREAM, 0);
  sockaddr_in addr = {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(dns ? 53 : 80);
  addr.sin_addr.s_addr = inet_addr("127.0.0.1");
  const timeval timeout = {10, 0};
  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  const bool ok =
      reply != nullptr && sock >= 0 &&
      connect(sock, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0 &&
      send(sock, httpTest.request, httpTest.length, 0) ==
          static_cast<int>(httpTest.length) &&
      // El servidor ignora "Connection: close" (keep-alive): sin esto, recv
      // esperaría al timeout. Con el fin de envío, cierra tras responder.
      (dns || shutdown(sock, SHUT_WR) == 0);
  int n = 0;
  while (ok && got < HTTP_REPLY_MAX &&
         (n = recv(sock, reply + got, HTTP_REPLY_MAX - got, 0)) > 0) {
    got += n;
    if (dns) {
      break; // Un datagrama
    }
  }
  if (sock >= 0) {
    close(sock);
  }
  // Toda la respuesta en una sola escritura: los logs del loop no la parten.
  char *hex = static_cast<char *>(malloc(2 * got + 16));
  if (!ok || hex == nullptr) {
    Serial.printf("ERR %s sin conexión (errno=%d)\r\n", dns ? "DNS" : "HTTP",
                  errno);
  } else {
    int length = snprintf(hex, 16, dns ? "DNS " : "HTTP ");
    for (size_t i = 0; i < got; ++i) {
      length += sprintf(hex + length, "%02X", reply[i]);
    }
    length += sprintf(hex + length, "\r\n");
    Serial.write(reinterpret_cast<uint8_t *>(hex), length);
  }
  free(hex);
  free(reply);
  httpBusy = false;
  vTaskDelete(nullptr);
}

void printWifi() {
  wifi_mode_t mode = WIFI_MODE_NULL;
  const bool radio = esp_wifi_get_mode(&mode) == ESP_OK; // false = sin init
  // Interfaz del AP arriba y con el servidor DHCP para el teléfono.
  esp_netif_t *ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
  esp_netif_ip_info_t ip = {};
  esp_netif_dhcp_status_t dhcp = ESP_NETIF_DHCP_INIT;
  const bool apUp = ap != nullptr && esp_netif_is_netif_up(ap) &&
                    esp_netif_get_ip_info(ap, &ip) == ESP_OK &&
                    esp_netif_dhcps_get_status(ap, &dhcp) == ESP_OK &&
                    dhcp == ESP_NETIF_DHCP_STARTED;
  char ipText[16] = "-";
  if (apUp) {
    snprintf(ipText, sizeof(ipText), IPSTR, IP2STR(&ip.ip));
  }
  Serial.printf("WIFI active=%d radio=%d ip=%s ssid=%s pass=%s clients=%u "
                "remaining=%lu saves=%lu heap=%lu min=%lu\r\n",
                wifi_config::active(), radio, ipText, wifi_config::ssid(),
                wifi_config::password(), wifi_config::clients(),
                static_cast<unsigned long>(wifi_config::remainingMs()),
                static_cast<unsigned long>(wifi_config::saves()),
                static_cast<unsigned long>(ESP.getFreeHeap()),
                static_cast<unsigned long>(ESP.getMinFreeHeap()));
}

void startHttpTest() {
  httpBusy = true;
  if (xTaskCreate(httpTask, "http_test", 4096, nullptr, 1, nullptr) != pdPASS) {
    httpBusy = false;
    Serial.println("ERR sin memoria para la tarea");
  }
}

void runWifi(size_t argc, char **argv) {
  const char *mode = argc > 1 ? argv[1] : "";
  if (argc == 1) {
    printWifi();
  } else if (strcmp(mode, "on") == 0) {
    Serial.println(wifi_config::start() ? "OK" : "ERR no se pudo encender");
  } else if (strcmp(mode, "off") == 0) {
    wifi_config::stop();
    Serial.println("OK");
  } else if (strcmp(mode, "http") == 0 && argc >= 4 && argc <= 5) {
    // wifi http <MÉTODO> <ruta> [cuerpo en hex]
    const char *body = argc == 5 ? argv[4] : "";
    const size_t bodyBytes = strlen(body) / 2;
    const int head =
        snprintf(httpTest.request, sizeof(httpTest.request),
                 "%s %s HTTP/1.1\r\nHost: 4.3.2.1\r\nConnection: close\r\n"
                 "Content-Length: %u\r\n\r\n",
                 argv[2], argv[3], static_cast<unsigned>(bodyBytes));
    if (!wifi_config::active() || httpBusy || head < 0 ||
        head + bodyBytes > sizeof(httpTest.request) ||
        !parseHex(body, reinterpret_cast<uint8_t *>(httpTest.request) + head,
                  bodyBytes)) {
      Serial.println("ERR sin AP, prueba en curso o cuerpo inválido");
      return;
    }
    httpTest.length = head + bodyBytes;
    httpTest.dns = false;
    startHttpTest();
  } else if (strcmp(mode, "dns") == 0 && argc >= 3 && argc <= 4) {
    // wifi dns <nombre> [tipo]: consulta estándar con RD, id 0x4242
    if (!wifi_config::active() || httpBusy) {
      Serial.println("ERR sin AP o prueba en curso");
      return;
    }
    const uint16_t type = argc == 4 ? atoi(argv[3]) : 1;
    uint8_t *q = reinterpret_cast<uint8_t *>(httpTest.request);
    const uint8_t header[12] = {0x42, 0x42, 0x01, 0, 0, 1, 0, 0, 0, 0, 0, 0};
    memcpy(q, header, sizeof(header));
    size_t at = sizeof(header);
    for (char *label = strtok(argv[2], "."); label != nullptr;
         label = strtok(nullptr, ".")) {
      const size_t n = strlen(label);
      if (n > 63 || at + 1 + n + 5 > sizeof(httpTest.request)) {
        Serial.println("ERR nombre inválido");
        return;
      }
      q[at++] = n;
      memcpy(q + at, label, n);
      at += n;
    }
    const uint8_t tail[5] = {0, static_cast<uint8_t>(type >> 8),
                             static_cast<uint8_t>(type), 0, 1}; // Clase IN
    memcpy(q + at, tail, sizeof(tail));
    httpTest.length = at + sizeof(tail);
    httpTest.dns = true;
    startHttpTest();
  } else {
    Serial.println(
        "ERR uso: wifi [on | off | http <MÉTODO> <ruta> [hex] | dns <nombre> "
        "[tipo]]");
  }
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
  } else if (active == IRLOOP) {
    finishIrLoop(true);
  } else if (active == IRTV) {
    finishIrTv(true);
  } else if (active == IRX) {
    finishIrExchange(true);
  } else if (active == PWR) {
    active = NONE;
    Serial.println("OK sueño cancelado");
  } else if (active == FS) {
    active = NONE;
    Serial.printf("OK stress detenido en seq=%lu\r\n",
                  static_cast<unsigned long>(fsSeq));
  } else if (active == TAP) {
    finishTap();
  } else if (active == ALBUM) {
    active = NONE;
    app_manager::invalidate();
    avatarStress = false;
    Serial.printf("OK stress detenido con %u estampas\r\n",
                  static_cast<unsigned>(album::count()));
  } else {
    ledsOff();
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

// --- sdr ---------------------------------------------------------------------
uint32_t sdrSamples = 0; // De la última ráfaga correcta, para `sdr raw`

int signed10(uint32_t v) {
  return (v & 0x200) ? static_cast<int>(v) - 1024 : v;
}

// sdr cap [n] [80|40|16]: una ráfaga y su resumen (DC, RMS sin DC, pico,
// rango del índice de ganancia de la AGC).
void runSdrCapture(long n, long msps) {
  const uint32_t rate = msps == 80 ? 0 : msps == 40 ? 1 : msps == 16 ? 6 : 99;
  const uint32_t *iq = nullptr;
  uint32_t us = 0;
  if (!sdr_rx::capture(n, rate, &iq, &us)) {
    sdrSamples = 0;
    Serial.printf("ERR ráfaga (n=%ld, %ld MS/s, %lu us, sdr on?)\r\n", n, msps,
                  static_cast<unsigned long>(us));
    return;
  }
  sdrSamples = n;
  double si = 0, sq = 0, p = 0;
  int peak = 0, gmin = 255, gmax = 0;
  for (long k = 0; k < n; ++k) {
    const int i = signed10(iq[k] & 0x3ff), q = signed10((iq[k] >> 10) & 0x3ff);
    const int g = (iq[k] >> 20) & 0xff;
    si += i;
    sq += q;
    p += i * i + q * q;
    peak = max(peak, max(abs(i), abs(q)));
    gmin = min(gmin, g);
    gmax = max(gmax, g);
  }
  const double mi = si / n, mq = sq / n;
  const double ac = p / n - mi * mi - mq * mq;
  const double rms = ac > 0 ? sqrt(ac) : 0;
  Serial.printf("CAP mhz=%lu n=%ld msps=%ld us=%lu dc=%.1f,%.1f rms=%.2f "
                "dbfs=%.1f peak=%d gain=%d..%d\r\n",
                static_cast<unsigned long>(sdr_rx::frequency()), n, msps,
                static_cast<unsigned long>(us), mi, mq, rms,
                rms > 0 ? 20 * log10(rms / 512) : -99.0, peak, gmin, gmax);
}

// sdr dump: la última ráfaga cruda. "DUMP mhz= n= msps= crc=" (CRC32 de zlib
// sobre las n palabras de 32 bits, little-endian), n palabras en hex de 8
// dígitos, 64 por línea, y "OK". El anfitrión compara el CRC: el CDC puede
// perder bytes si nadie lee.
void runSdrDump() {
  const sdr_rx::Burst b = sdr_rx::lastBurst();
  if (b.n == 0 || sdr_host::active()) {
    Serial.println("ERR sin ráfaga (sdr on y sdr cap primero)");
    return;
  }
  const uint32_t *iq =
      reinterpret_cast<const uint32_t *>(cfg::sdr::WINDOW_START);
  Serial.printf("DUMP mhz=%lu n=%lu msps=%lu crc=%08lx\r\n",
                static_cast<unsigned long>(b.mhz),
                static_cast<unsigned long>(b.n),
                b.rate == 0   ? 80ul
                : b.rate == 1 ? 40ul
                              : 16ul,
                static_cast<unsigned long>(esdr_crc32(
                    reinterpret_cast<const uint8_t *>(iq), b.n * 4)));
  char line[64 * 8 + 3];
  for (uint32_t i = 0; i < b.n;) {
    size_t len = 0;
    for (uint32_t k = 0; k < 64 && i < b.n; ++k, ++i) {
      len +=
          snprintf(line + len, 9, "%08lx", static_cast<unsigned long>(iq[i]));
    }
    line[len++] = '\r';
    line[len++] = '\n';
    Serial.write(reinterpret_cast<const uint8_t *>(line), len);
  }
  Serial.println("OK");
}

void runSdr(size_t argc, char **argv) {
  const char *mode = argc > 1 ? argv[1] : "";
  long a = -1, b = -1;
  const bool numA = argc > 2 && parseNumber(argv[2], a);
  const bool numB = argc > 3 && parseNumber(argv[3], b);
  if (argc == 1) {
    Serial.printf("SDR on=%d host=%d mhz=%lu heap=%lu largest=%lu min=%lu\r\n",
                  sdr_rx::active(), sdr_host::active(),
                  static_cast<unsigned long>(sdr_rx::frequency()),
                  static_cast<unsigned long>(ESP.getFreeHeap()),
                  static_cast<unsigned long>(ESP.getMaxAllocHeap()),
                  static_cast<unsigned long>(ESP.getMinFreeHeap()));
  } else if (strcmp(mode, "on") == 0 && argc == 2) {
    Serial.println(sdr_rx::begin() ? "OK"
                                   : "ERR sin USB, AP encendido o Wi-Fi");
  } else if (strcmp(mode, "host") == 0 && argc == 2) {
    // Tras el OK el puerto es del visor hasta RELEASE, `sdr off` o 1 min en
    // silencio
    Serial.println(sdr_host::begin()
                       ? "OK host"
                       : "ERR sesión activa, sin USB, AP encendido o Wi-Fi");
  } else if (strcmp(mode, "dump") == 0 && argc == 2) {
    runSdrDump();
  } else if (strcmp(mode, "off") == 0 && argc == 2) {
    sdr_rx::end();
    Serial.println("OK");
  } else if (strcmp(mode, "freq") == 0 && argc == 3 && numA) {
    Serial.println(sdr_rx::tune(a) ? "OK" : "ERR centro de canal 2412..2472");
  } else if (strcmp(mode, "gain") == 0 && argc == 3 &&
             (strcmp(argv[2], "auto") == 0 || numA)) {
    Serial.println(sdr_rx::setGain(numA, numA ? a : 0) ? "OK" : "ERR 0..79");
  } else if (strcmp(mode, "cap") == 0 && argc <= 4 && (argc < 3 || numA) &&
             (argc < 4 || numB)) {
    runSdrCapture(argc > 2 ? a : 4096, argc > 3 ? b : 80);
  } else if (strcmp(mode, "tx") == 0 && argc <= 3 && (argc < 3 || numA)) {
    const uint32_t want = argc > 2 ? a : cfg::sdr::TX_FRAMES;
    const uint32_t sent = sdr_rx::transmit(want);
    if (sent == 0) {
      Serial.printf("ERR tx (1..%lu, sdr on?)\r\n",
                    static_cast<unsigned long>(cfg::sdr::TX_MAX_FRAMES));
    } else {
      Serial.printf("TX mhz=%lu sent=%lu/%lu\r\n",
                    static_cast<unsigned long>(sdr_rx::frequency()),
                    static_cast<unsigned long>(sent),
                    static_cast<unsigned long>(want));
    }
  } else if (strcmp(mode, "raw") == 0 && argc <= 3 && (argc < 3 || numA)) {
    // Primeras k muestras de la última ráfaga como "I Q ganancia"
    const uint32_t *iq =
        reinterpret_cast<const uint32_t *>(cfg::sdr::WINDOW_START);
    const uint32_t k =
        argc > 2 && a > 0 && a < (long)sdrSamples ? a : sdrSamples;
    for (uint32_t i = 0; i < k; ++i) {
      Serial.printf("%d %d %lu\r\n", signed10(iq[i] & 0x3ff),
                    signed10((iq[i] >> 10) & 0x3ff),
                    static_cast<unsigned long>((iq[i] >> 20) & 0xff));
    }
    Serial.println("OK");
  } else {
    Serial.println("ERR uso: sdr [on | off | freq <MHz> | gain auto|<0..79> | "
                   "cap [n] [80|40|16] | tx [n] | raw [k] | dump | host]");
  }
}

// `ir import`, para tools/ir_import.py (una línea mide a lo más MAX_LINE: un
// crudo llega por partes):
//   parsed <b> <k> <protocolo> <dirección> <comando>
//   raw <b> <k> <hz>  ·  data <t> …  ·  end
// De la portadora de un crudo solo se revisa el rango: sale a 38 kHz, como una
// señal sin protocolo en Flipper (uno reconocido, con la de su variante).
void runIrImport(char *args) {
  static uint8_t brand = 0;
  static uint8_t button = 0;
  static size_t count = 0;
  static bool receiving = false;
  char *rest = nullptr;
  auto next = [&] { return strtok_r(nullptr, " ", &rest); };
  const char *verb = strtok_r(args, " ", &rest);
  long v[4] = {};
  auto number = [&](int i) {
    const char *t = next();
    return t != nullptr && parseNumber(t, v[i]);
  };
  // <b> <k> de una marca y un botón que existen en v[0], v[1].
  auto target = [&] {
    return number(0) && number(1) && v[0] >= 0 && v[0] < ir_remote::BRANDS &&
           ir_remote::brandName(v[0]) != nullptr && v[1] >= 0 &&
           v[1] < ir_remote::BUTTONS;
  };
  const char *usage = "ERR uso: ir import parsed|raw|data|end ...";
  if (verb == nullptr) {
    Serial.println(usage);
  } else if (strcmp(verb, "parsed") == 0) {
    const char *name = target() ? next() : nullptr;
    const ir_protocol::Variant *variant =
        name != nullptr ? ir_protocol::byName(name) : nullptr;
    if (name == nullptr || !number(2) || !number(3)) {
      Serial.println(usage);
    } else if (variant == nullptr || variant == &ir_protocol::UNKNOWN) {
      Serial.println("ERR protocol");
    } else {
      const ir_protocol::Message m = {variant, static_cast<uint32_t>(v[2]),
                                      static_cast<uint32_t>(v[3]), false};
      Serial.println(v[2] >= 0 && v[3] >= 0 &&
                             ir_remote::saveParsed(v[0], v[1], m)
                         ? "OK"
                         : "ERR valor, sin lugar o no se pudo guardar");
    }
  } else if (strcmp(verb, "raw") == 0) {
    if (!target() || !number(2)) {
      Serial.println(usage);
    } else if (v[2] < static_cast<long>(cfg::ir::CARRIER_MIN_HZ) ||
               v[2] > static_cast<long>(cfg::ir::CARRIER_MAX_HZ)) {
      Serial.println("ERR carrier");
    } else {
      brand = v[0];
      button = v[1];
      count = 0;
      receiving = true;
      Serial.println("OK");
    }
  } else if (strcmp(verb, "data") == 0 && receiving) {
    bool ok = true;
    for (const char *t = next(); ok && t != nullptr; t = next()) {
      long us = 0;
      ok = parseNumber(t, us) && us > 0 && us <= 65535 &&
           count < cfg::remote::MAX_DURATIONS;
      if (ok) {
        irExpectedDurations[count++] = us;
      }
    }
    receiving = ok;
    Serial.println(ok ? "OK" : "ERR tiempo o largo");
  } else if (strcmp(verb, "end") == 0 && receiving) {
    receiving = false;
    Serial.println(ir_remote::save(brand, button, irExpectedDurations, count)
                       ? "OK"
                       : "ERR largo, sin lugar o no se pudo guardar");
  } else {
    Serial.println(usage);
  }
}

// ir brand add <nombre> | ir brand rm <b>: marcas propias del control remoto.
void runIrBrand(size_t argc, char **argv, const char *name) {
  long b = -1;
  if (argc >= 4 && strcmp(argv[2], "add") == 0) {
    b = ir_remote::addBrand(name);
    if (b >= 0) {
      Serial.printf("BRAND %ld %s\r\n", b, ir_remote::brandName(b));
    }
  } else if (argc == 4 && strcmp(argv[2], "rm") == 0 &&
             parseNumber(argv[3], b)) {
    b = b >= 0 && b < 256 && ir_remote::removeBrand(b) ? b : -1;
  } else {
    Serial.println("ERR uso: ir brand add <nombre> | ir brand rm <b>");
    return;
  }
  Serial.println(b >= 0 ? "OK" : "ERR vacío, repetido, sin lugar o marca fija");
}

void handleLine(char *line) {
  // `card nick`, `qr` e `ir brand add` admiten espacios: el texto se toma antes
  // de cortar la línea.
  char text[cfg::usb::MAX_LINE] = "";
  for (const char *prefix :
       {"card nick ", "qr ", "ir brand add ", "ir import "}) {
    if (strncmp(line, prefix, strlen(prefix)) == 0) {
      strlcpy(text, line + strlen(prefix), sizeof(text));
    }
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
  if (strcmp(cmd, "acc") == 0 && argc == 3 && strcmp(argv[1], "tap") == 0 &&
      strcmp(argv[2], "st") == 0) {
    Serial.println(accelerometer::pulseSelfTest() ? "OK acc tap st"
                                                  : "ERR fuera del modo juego");
    return;
  }
  if (strcmp(cmd, "ir") == 0 && argc > 1 && strcmp(argv[1], "brand") == 0) {
    runIrBrand(argc, argv, text);
    return;
  }
  if (strcmp(cmd, "acc") == 0 && argc == 2 && strcmp(argv[1], "tap") == 0) {
    accelerometer::simulateTap(); // Lo entrega el próximo readClick()
    Serial.println("OK acc tap");
    return;
  }
  if (active != NONE) {
    Serial.printf("ERR prueba '%s' en curso (usa 'stop')\r\n", NAMES[active]);
    return;
  }

  // Todos los argumentos son números salvo el modo de `pwr`, `fs`, `fx`, `ui`,
  // `card`, `album`, `chal`, `ir` y `acc`, el botón de `key`, `led off`, el
  if (strcmp(cmd, "ir") == 0 && argc > 1 && strcmp(argv[1], "import") == 0) {
    runIrImport(text);
    return;
  }
  // texto de `card nick` y `qr`, `id` (lee sus argumentos: claves y nonces de
  // 32 bits), `wifi` y el down|up de `key`.
  long numbers[MAX_ARGS] = {};
  const bool keyEdge =
      strcmp(cmd, "key") == 0 && argc == 3 &&
      (strcmp(argv[2], "down") == 0 || strcmp(argv[2], "up") == 0);
  const bool isText =
      (strcmp(cmd, "card") == 0 && argc > 1 && strcmp(argv[1], "nick") == 0) ||
      strcmp(cmd, "qr") == 0 || strcmp(cmd, "id") == 0 ||
      strcmp(cmd, "wifi") == 0 || keyEdge || strcmp(cmd, "sdr") == 0 ||
      (strcmp(cmd, "chal") == 0 && argc > 1 && strcmp(argv[1], "add") == 0) ||
      (strcmp(cmd, "fs") == 0 && argc > 1 && strcmp(argv[1], "rm") == 0);
  const size_t firstNumber =
      isText ? argc
      : strcmp(cmd, "pwr") == 0 || strcmp(cmd, "fs") == 0 ||
              strcmp(cmd, "fx") == 0 || strcmp(cmd, "ui") == 0 ||
              strcmp(cmd, "key") == 0 || strcmp(cmd, "card") == 0 ||
              strcmp(cmd, "album") == 0 || strcmp(cmd, "chal") == 0 ||
              strcmp(cmd, "ir") == 0 || strcmp(cmd, "game") == 0 ||
              strcmp(cmd, "acc") == 0 ||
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
  } else if (strcmp(cmd, "acc") == 0 && argc == 1) {
    startAccel();
  } else if (strcmp(cmd, "acc") == 0 && strcmp(argv[1], "sim") == 0 &&
             (argc == 2 || argc == 5)) {
    const accelerometer::Sample sample = {
        static_cast<int16_t>(constrain(arg(2, 0), -2000L, 2000L)),
        static_cast<int16_t>(constrain(arg(3, 0), -2000L, 2000L)),
        static_cast<int16_t>(constrain(arg(4, 0), -2000L, 2000L))};
    accelerometer::simulate(argc == 5 ? &sample : nullptr);
    // t= para medir cuánto tardan en seguirla los LEDs del futbolito.
    Serial.printf("OK acc sim %s t=%lu\r\n", argc == 5 ? "on" : "off",
                  static_cast<unsigned long>(millis()));
  } else if (strcmp(cmd, "acc") == 0 && strcmp(argv[1], "game") == 0 &&
             argc <= 5) {
    startTap(constrain(arg(2, 30), 1L, 600L), max(arg(3, 0), 0L),
             constrain(arg(4, 0), 0L, 2032L));
  } else if (strcmp(cmd, "acc") == 0) {
    Serial.println(
        "ERR uso: acc | acc sim [<x> <y> <z>] | acc game [s] [n] [mg] | "
        "acc tap [st]");
  } else if (strcmp(cmd, "i2c") == 0) {
    runI2cScan(constrain(arg(1, 0), 0L, 0x7FL));
  } else if (strcmp(cmd, "gfx") == 0) {
    runGfx(arg(1, 0), arg(2, 0) != 0);
  } else if (strcmp(cmd, "qr") == 0) {
    runQr(text);
  } else if (strcmp(cmd, "bus") == 0) {
    startBus(max(arg(1, bc::BUS_STRESS_CYCLES), 1L),
             constrain(arg(2, 0), 0L, 0x7FL));
  } else if (strcmp(cmd, "epd") == 0) {
    startEpaper(constrain(arg(1, 0), 0L, 100000L));
  } else if (strcmp(cmd, "irrx") == 0 || strcmp(cmd, "sniff") == 0) {
    startIrRx(max(arg(1, bc::IR_RX_TEST_MS / 1000), 1L), cmd[0] == 's');
  } else if (strcmp(cmd, "irtx") == 0) {
    startIrTx(max(arg(1, bc::IR_TX_FRAMES), 1L),
              constrain(arg(2, bc::IR_PING_BYTES), 0L,
                        static_cast<long>(ir_frame::MAX_PAYLOAD)));
  } else if (strcmp(cmd, "irloop") == 0) {
    startIrLoop(max(arg(1, bc::IR_LOOP_FRAMES), 1L),
                constrain(arg(2, bc::IR_PING_BYTES), 0L,
                          static_cast<long>(ir_frame::MAX_PAYLOAD)));
  } else if (strcmp(cmd, "irx") == 0) {
    startIrExchange(max(arg(1, bc::IR_XCHG_RUNS), 1L));
  } else if (strcmp(cmd, "ircar") == 0) {
    startIrCarrier(constrain(arg(1, cfg::ir::CARRIER_HZ), 1000L, 100000L));
  } else if (strcmp(cmd, "irtv") == 0) {
    startIrTv();
  } else if (strcmp(cmd, "ir") == 0) {
    runIr(argc > 1 ? argv[1] : "", argc, numbers);
  } else if (strcmp(cmd, "part") == 0) {
    runPartitions();
  } else if (strcmp(cmd, "fs") == 0) {
    runFs(argc > 1 ? argv[1] : "", arg(2, bc::FS_TEST_CYCLES),
          argc > 2 ? argv[2] : "");
  } else if (strcmp(cmd, "fx") == 0 && argc == 1) {
    startFxDemo();
  } else if (strcmp(cmd, "fx") == 0) {
    runFx(argv[1], arg(2, -1));
  } else if (strcmp(cmd, "ui") == 0) {
    runUi(argc > 1 ? argv[1] : "", argc, arg(2, 0), arg(3, 0));
  } else if (keyEdge) {
    injectKey(argv[1], 0, argv[2]);
  } else if (strcmp(cmd, "key") == 0 && argc >= 2) {
    injectKey(argv[1], arg(2, 0));
  } else if (strcmp(cmd, "game") == 0) {
    runGame(argc > 1 ? argv[1] : "", argc, numbers);
  } else if (strcmp(cmd, "card") == 0) {
    runCard(argc > 1 ? argv[1] : "", argc, arg(2, 0), text);
  } else if (strcmp(cmd, "album") == 0) {
    runAlbum(argc > 1 ? argv[1] : "", argc, numbers);
  } else if (strcmp(cmd, "chal") == 0) {
    if (argc > 1 && strcmp(argv[1], "clear") == 0 &&
        !challenge_engine::clearShares()) {
      Serial.print("ERR no se pudo borrar chal.bin\r\n");
      return;
    }
    if (argc > 1 && strcmp(argv[1], "add") == 0) {
      // El mismo camino que un tiro por IR (prueba la tabla del vestidor).
      uint8_t share[challenge_engine::SHARE_BYTES];
      unsigned long x = 0;
      if (argc != 4 || !parseUnsigned(argv[2], 0xFFFF, x) ||
          !parseHex(argv[3], share + 2, sizeof(share) - 2)) {
        Serial.print("ERR uso: chal add <x> <y en 32 hex>\r\n");
        return;
      }
      share[0] = x & 0xFF;
      share[1] = x >> 8;
      constexpr const char *NAMES[] = {"nuevo", "repetido", "falso", "lleno",
                                       "flash"};
      Serial.printf(
          "TIRO %s\r\n",
          NAMES[static_cast<uint8_t>(challenge_engine::addShare(share))]);
    }
    Serial.print("CHAL");
    for (size_t i = 0; i < challenge_engine::count(); ++i) {
      Serial.printf(" %u=%s", static_cast<unsigned>(i + 1),
                    challenge_engine::stateName(challenge_engine::state(i)));
    }
    Serial.printf(" vestidor=%d villas=%d tiros=%u\r\n",
                  challenge_engine::available(0),
                  challenge_engine::available(challenge_engine::VILLA_STAGE),
                  static_cast<unsigned>(challenge_engine::shareCount()));
  } else if (strcmp(cmd, "id") == 0) {
    runId(argc, argv);
  } else if (strcmp(cmd, "wifi") == 0) {
    runWifi(argc, argv);
  } else if (strcmp(cmd, "villa") == 0) {
    printVilla();
  } else if (strcmp(cmd, "sdr") == 0) {
    runSdr(argc, argv);
  } else if (strcmp(cmd, "pwr") == 0) {
    startPower(argc > 1 ? argv[1] : "", arg(2, 0));
  } else if (strcasecmp(cmd, "golazo") == 0) {
    // Comando oculto de N2 (services/secrets): no va en HELP. Funciona en un
    // badge provisionado, como FLAG.
    Serial.print("     o      ___\r\n"
                 "    /|\\_ o|   |  ¡GOOOOL!\r\n"
                 "    / \\    |___|\r\n");
    Serial.printf("GOLAZO %s\r\n", album::resultName(secrets::hiddenCommand()));
  } else {
    Serial.printf("ERR comando desconocido '%s' (usa 'help')\r\n", cmd);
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
  case TAP:
    updateTap();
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
  case IRLOOP:
    updateIrLoop();
    break;
  case IRX:
    updateIrExchange();
    break;
  case IRCAR:
    updateIrCarrier();
    break;
  case IRTV:
    updateIrTv();
    break;
  case FS:
    updateFsStress();
    break;
  case ALBUM:
    updateAlbumStress();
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
  ir_link::setObserver(onIrFrameInTest); // ir_link lee las tramas
  usb_protocol::setConsole(handleLine);  // Las líneas que no son del protocolo
  return event_bus::subscribe(EventType::ButtonPressed, onButtonPressed) &&
         event_bus::subscribe(EventType::MotionDetected, onMotion) &&
         event_bus::subscribe(EventType::DisplayRefreshDone, onDisplayDone);
}

void update() {
  static bool host = false;
  const bool connected = usb_protocol::hostConnected();
  // El visor web manda su SYNC al abrir el puerto y usb_protocol le cede el
  // puerto en su ventana de guarda: el banner le rompería la identidad. Sale
  // después de la guarda y solo si no hay sesión del visor.
  static uint32_t connectedAt = 0;
  static bool bannerPending = false;
  if (connected && !host) {
    connectedAt = millis();
    bannerPending = true;
  }
  if (bannerPending && (!connected || millis() - connectedAt >=
                                          cfg::usb::HOST_CONNECT_GUARD_MS)) {
    bannerPending = false;
    if (connected && !sdr_host::active()) {
      Serial.printf(BANNER, cfg::fw::NAME, cfg::fw::VERSION);
    }
  }
  host = connected;
  updateTest();
  // Sin pausa, la UI respondería a los mismos botones y pisaría los LEDs y la
  // pantalla de la prueba.
  app_manager::setPaused(active != NONE || holdUi);
}

} // namespace bringup
