/**
 * @file badge_config.h
 * @brief Configuración centralizada del Badge BugCon 2026.
 *
 * ÚNICO lugar donde viven los pines, direcciones I²C, frecuencias, tiempos
 * y constantes del sistema. Ningún módulo debe tener números "mágicos" de
 * hardware: si cambia una revisión de la PCB, solo se edita este archivo.
 *
 * Fuente de los pines: firmware/Badge_Bugcon_2026_conexiones.md (§2.5 y §4),
 * extraído del esquema hardware/Badge_Bugcon_2026.kicad_sch.
 *
 * Los valores marcados con "VERIFICAR" no están definidos en el esquema y
 * deben confirmarse con el datasheet o en la placa real.
 */
#pragma once

#include <Arduino.h>

namespace cfg {

// ---------------------------------------------------------------------------
// Identificación del firmware
// ---------------------------------------------------------------------------
namespace fw {
constexpr const char *NAME = "Badge BugCon 2026";
constexpr const char *VERSION = "0.1.0";
// Licencia y código fuente (GPL-3.0): se muestran en "Acerca de". El '\n'
// parte la URL en dos líneas para que quepa en los 200 px del panel.
constexpr const char *LICENSE = "Licencia GPL-3.0";
constexpr const char *SOURCE = "github.com/ElectronicCats/\nbadge-bugcon-2026";
// La misma dirección en una línea, para el QR bajo el logo.
constexpr const char *SOURCE_URL =
    "https://github.com/ElectronicCats/badge-bugcon-2026";
// El configurador web, partido en dos renglones de <= 33 columnas: lo dicen
// "Editar estampa", "Acerca de" y la Agenda sin hora.
constexpr const char *CONFIGURATOR_HOST = "electroniccats.github.io";
constexpr const char *CONFIGURATOR_PATH = "/badge-bugcon-2026/configurator";
} // namespace fw

// ---------------------------------------------------------------------------
// Mapa de pines del ESP32-S3-MINI-1 (U4)
// ---------------------------------------------------------------------------
namespace pins {
// Bus compartido: las MISMAS líneas son I²C (LIS2DH, SAO) y SPI de la e-paper.
// Ver drivers/shared_bus.h. Pull-ups externos R10/R7 de 4.7 kΩ.
constexpr int8_t BUS_SDA = 15; // /SDA  -> I²C SDA  | SPI MOSI (J4.11)
constexpr int8_t BUS_SCL = 16; // /SCL  -> I²C SCL  | SPI SCK  (J4.12)

// Acelerómetro LIS2DH (U10)
constexpr int8_t ACCEL_INT1 = 6; // /INT1, salida push-pull activa en alto

// Pantalla e-paper (J4, FPC 24 pines, BS1 = GND -> SPI de 4 hilos)
constexpr int8_t EPD_CS = 1;    // /CS#   activo en bajo
constexpr int8_t EPD_DC = 2;    // /D/C#  0 = comando, 1 = datos
constexpr int8_t EPD_RST = 13;  // /RES#  activo en bajo
constexpr int8_t EPD_BUSY = 4;  // /BUSY  salida del panel
constexpr int8_t EPD_POWER = 5; // /ePaper_on, solo útil con JP1 en 2-3

// Botones (sin pull-up externo, activos en bajo, 0.1 µF a GND)
constexpr int8_t BTN_UP = 7;
constexpr int8_t BTN_DOWN = 8;
constexpr int8_t BTN_LEFT = 9;
constexpr int8_t BTN_RIGHT = 10;
constexpr int8_t BTN_A = 12;
constexpr int8_t BTN_B = 11;
constexpr int8_t BTN_BOOT = 0; // Strapping; usable como botón tras el arranque

// LEDs WS2812E-1313 (D6..D11), R11 de 470 Ω en serie
constexpr int8_t LED_DATA = 21;

// Infrarrojo
constexpr int8_t IR_RX = 17; // TSOP34436, salida activa en bajo
constexpr int8_t IR_TX = 18; // Gate de Q3, activo en alto

// USB nativo (Hardware CDC): D+ solo se lee, para despertar del light sleep
// cuando llega un host
constexpr int8_t USB_DP = 20;
} // namespace pins

// ---------------------------------------------------------------------------
// Bus compartido I²C / SPI
// ---------------------------------------------------------------------------
namespace bus {
constexpr uint32_t I2C_FREQ_HZ = 400000; // Fast-mode; LIS2DH soporta 400 kHz
constexpr uint16_t I2C_TIMEOUT_MS = 50;
constexpr uint32_t LOCK_TIMEOUT_MS = 200; // Espera máxima para tomar el bus
} // namespace bus

// ---------------------------------------------------------------------------
// Acelerómetro LIS2DH
// ---------------------------------------------------------------------------
namespace accel {
// SDO/SA0 está sin conectar (ver §12 del documento de conexiones), así que la
// dirección se detecta en tiempo de ejecución probando ambas.
constexpr uint8_t I2C_ADDRESSES[] = {0x19, 0x18};
constexpr uint8_t WHO_AM_I_VALUE = 0x33;
constexpr uint16_t MOTION_THRESHOLD_MG = 250; // Umbral de la interrupción INT1
} // namespace accel

// ---------------------------------------------------------------------------
// Pantalla e-paper: 1.54" de 200×200, controlador SSD1681. En el
// DevKit, módulo WeAct con los mismos pines.
// ---------------------------------------------------------------------------
namespace epaper {
constexpr uint32_t SPI_FREQ_HZ =
    4000000; // Conservador por los pull-ups del bus
constexpr uint16_t WIDTH = 200;
constexpr uint16_t HEIGHT = 200;
constexpr uint8_t BUSY_ACTIVE_LEVEL = HIGH; // SSD1681: alto mientras trabaja
constexpr bool USE_POWER_PIN = false; // true solo si JP1 se puentea en 2-3
constexpr uint32_t RESET_PULSE_MS = 10;
constexpr uint32_t BUSY_TIMEOUT_MS = 5000;
constexpr uint32_t POLL_PERIOD_MS = 20;
// Refrescos parciales seguidos antes de forzar uno completo, que limpia los
// fantasmas. Revisado en la PCB con `epd 30` (el cuadro en blanco del final
// cae en el 30.º parcial, sin fantasmas). La UI pide el completo antes, al
// cambiar de pantalla (cfg::ui::FULL_AT_SCREEN_CHANGE): esta es la red.
constexpr uint8_t PARTIALS_PER_FULL = 30;
} // namespace epaper

// ---------------------------------------------------------------------------
// UI: ui/app_manager y ui/theme
// ---------------------------------------------------------------------------
namespace ui {
constexpr uint32_t POLL_PERIOD_MS = 5;
constexpr size_t STACK_DEPTH = 6;  // Pantallas apiladas como máximo
constexpr size_t NOTICE_QUEUE = 4; // Avisos esperando a que se cierre otro
constexpr size_t MAX_APPS = 25;    // APPS[] del .ino (tiempo por app)
// Barras de estado, de título y de teclas: una línea de theme::FONT (12 px) +
// separador + 1 px de aire.
constexpr int16_t BAR_HEIGHT = 14;
// Alto de cada renglón de las listas (theme::drawList): una línea de
// theme::FONT + 3 px. VERIFICAR a 30 cm en la PCB.
constexpr int16_t LIST_ROW_H = 15;
// Ancho de la barra de desplazamiento de las listas que no caben (pista
// punteada de 1 px y bloque de este ancho). VERIFICAR a 30 cm en la PCB.
constexpr int16_t SCROLLBAR_W = 4;
// Al abrir o cerrar una pantalla con al menos estos parciales seguidos, el
// cuadro sale completo: así el completo de cfg::epaper::PARTIALS_PER_FULL no
// cae a media lista. VERIFICAR con un recorrido de la UI y `pwr`.
constexpr uint8_t FULL_AT_SCREEN_CHANGE = 15;
// Pantalla de arranque: dos pasadas de la ola de LEDs (o hasta un botón).
constexpr uint32_t BOOT_MS = 2400;
// Sin botones durante este tiempo, la UI regresa al gafete: si el
// badge se apaga con SW1, la e-paper se queda con él y no con un menú.
constexpr uint32_t IDLE_ROOT_MS = 60000;
} // namespace ui

// ---------------------------------------------------------------------------
// Botones
// ---------------------------------------------------------------------------
namespace buttons {
constexpr uint32_t POLL_PERIOD_MS = 5;
constexpr uint32_t DEBOUNCE_MS = 25;
constexpr uint32_t LONG_PRESS_MS = 800;
} // namespace buttons

// ---------------------------------------------------------------------------
// LEDs WS2812E
// ---------------------------------------------------------------------------
namespace leds {
constexpr size_t COUNT = 6;
constexpr uint8_t DEFAULT_BRIGHTNESS = 32; // 0-255; limita consumo del LDO
constexpr uint32_t RMT_RESOLUTION_HZ = 10000000; // 1 tick = 100 ns

// Límites de ui/led_fx. La consola de bring-up (`led R G B br`) los
// ignora a propósito para poder medir el consumo máximo.
constexpr uint8_t MAX_BRIGHTNESS = 64; // Tope del brillo que elige el usuario
// Corriente de un canal (R, G o B) a 255. VERIFICAR midiendo con
// `led 255 0 0 255` en la PCB: (I medida - I con `led off`) / 6.
constexpr uint16_t CHANNEL_MA = 12;
// Presupuesto de los LEDs encendidos (+5–15 mA sobre el consumo base): led_fx
// baja el brillo del cuadro si la estimación lo rebasa.
constexpr uint16_t MAX_CURRENT_MA = 15;
constexpr uint32_t FX_FRAME_MS = 20;    // 50 cuadros/s
constexpr uint32_t MORSE_UNIT_MS = 150; // Un punto de led_fx::morse()
} // namespace leds

// ---------------------------------------------------------------------------
// Infrarrojo
// ---------------------------------------------------------------------------
namespace ir {
// TX (peripherals/ir_transmitter): RMT con portadora por hardware. La
// portadora sale del reloj del grupo RMT (80 MHz), no de la resolución del
// canal, así que 36/38/40/56 kHz salen con < 0.1 % de error.
constexpr uint32_t CARRIER_HZ = 36000; // Igual que el TSOP34436
constexpr float CARRIER_DUTY = 0.33f; // Fracción del ciclo con el LED encendido
// Rango que acepta ir_transmitter::setCarrier() (el de Flipper:
// INFRARED_MIN/MAX_FREQUENCY); 0 = sin portadora, solo para el puente del
// DevKit.
constexpr uint32_t CARRIER_MIN_HZ = 10000;
constexpr uint32_t CARRIER_MAX_HZ = 1000000;
// Códigos de TV: el receptor filtra la fundamental de la portadora,
// que con la corriente fija por R12 (~6 mA) crece con sin(π·ciclo) y es
// máxima en 50 % (+15 % de amplitud contra 33 %), igual en todo protocolo. El
// enlace se queda en 33 %: su alcance corto es a propósito. VERIFICAR
// con TVs reales.
constexpr float TV_CARRIER_DUTY = 0.50f;
// Control remoto sostenido (ir_link::startHeld): una pulsación nueva no sale
// antes de CODE_GAP_MS desde el fin de la anterior (Flipper:
// INFRARED_TX_MIN_INTERVAL_MS) y una sostenida se corta sola a HOLD_MAX_MS
// (un botón atorado en la funda o en una bolsa no gasta las pilas).
// VERIFICAR el tope en las pruebas con personas usuarias.
constexpr uint32_t CODE_GAP_MS = 50;
constexpr uint32_t HOLD_MAX_MS = 30000;
constexpr uint32_t RMT_RESOLUTION_HZ = 1000000; // 1 tick = 1 µs
// RX (peripherals/ir_receiver): duraciones guardadas por trama. Cabe la trama
// BugBeam más larga (ir_frame::MAX_DURATIONS = 1619) y sobra para los
// controles comerciales del sniffer.
constexpr size_t MAX_PULSES = 1632;
constexpr uint32_t FRAME_GAP_US = 10000; // Silencio que cierra una trama
// Silencio propio tras cada transmisión antes de la siguiente (services/
// ir_link): sin él, dos tramas seguidas del mismo badge (p. ej. el CUPACK y
// luego el CUPDATA de la Copa por IR) llegan al otro como una sola.
constexpr uint32_t TX_GAP_MS = FRAME_GAP_US / 1000 + 10;
constexpr uint32_t POLL_PERIOD_MS = 5;
// El TSOP necesita ráfagas de >= 10 ciclos (~280 µs a 36 kHz): un pulso o
// hueco más corto es ruido y el receptor lo funde con lo que lo rodea (filtro
// de glitches: la PCB no tiene C24 en el TSOP).
constexpr uint16_t GLITCH_MAX_US = 150;

// Símbolos BugBeam, distancia de pulso: el bit se decide por
// el periodo marca + espacio, que el TSOP respeta aunque alargue o acorte la
// marca. Valores iniciales: se fijan tras caracterizar el TSOP en la PCB
// (la consola permite cambiarlos sin reflashear: `ir timing`). VERIFICAR.
constexpr uint16_t BEAM_LEADER_MARK_US = 2400;
constexpr uint16_t BEAM_LEADER_SPACE_US = 1200;
constexpr uint16_t BEAM_BIT_MARK_US = 350;
constexpr uint16_t BEAM_ZERO_SPACE_US = 400;
constexpr uint16_t BEAM_ONE_SPACE_US = 1100;
constexpr size_t BEAM_MAX_PAYLOAD = 96; // Bytes de datos por trama

// Sesión de intercambio (services/ir_session).
constexpr uint32_t PORT_ACTIVE_MS = 10 * 60 * 1000; // "Puerto IR activo"
constexpr uint32_t SEARCH_MS = 20000; // "Buscando…" antes de rendirse
// De la respuesta al HELLO al final. En una simulación con 20 % de tramas
// perdidas, 8 s y 5 reintentos suben el éxito de 98 % (5 s y 3 reintentos)
// a 100 %. Un intercambio
// sin pérdidas dura ~1.45 s.
constexpr uint32_t SESSION_MS = 8000;
// Espera a que EMPIECE la respuesta tras transmitir; mientras llega una
// trama la espera se alarga, así que no depende del largo de la respuesta.
constexpr uint32_t REPLY_MS = 150;
// Quien responde solo contesta (no reintenta por su cuenta): tras su última
// trama espera esto a que el otro repita; cubre REPLY_MS + BACKOFF_MAX_MS.
constexpr uint32_t LINGER_MS = 600;
constexpr uint8_t RETRIES = 5; // Repeticiones de la estampa sin respuesta
constexpr uint32_t BACKOFF_MIN_MS = 50;
constexpr uint32_t BACKOFF_MAX_MS = 200;
// Respuesta a un HELLO tras 0-ANSWER_JITTER_MS al azar: si hay varios puertos
// activos cerca, contesta el primero y los demás lo oyen y se callan.
constexpr uint32_t ANSWER_JITTER_MS = 40;

// Avatar tras la estampa (services/ir_avatar). En false no se anuncia la
// capacidad y el intercambio es el de siempre.
constexpr bool AVATAR_EXCHANGE = true;
// La fase del avatar termina como mucho a POSTURE_MS del HELLO contestado: es
// lo que dos personas sostienen los badges juntos (promedio medido). Al llegar,
// la estampa ya está guardada y el avatar queda con lo que haya llegado.
constexpr uint32_t POSTURE_MS = 30000;
// No se empieza si quedan menos: no alcanza ni para el saludo y dos trozos.
constexpr uint32_t AVATAR_MIN_MS = 5000;
// A se rinde tras tantos intentos seguidos sin avance (sin respuesta, o
// respuesta sin nada nuevo): con 20 % de tramas perdidas un intento falla 1 de
// cada 3 (hay que perder la ida o la vuelta), así que 10 seguidos casi nunca
// son mala suerte sino una postura rota.
constexpr uint8_t AVATAR_RETRIES = 10;
// B, que solo contesta, espera esto a la primera trama de A y a la siguiente
// mientras le falte algo (más que lo que tarda A en agotar sus intentos entre
// ráfagas cortas); con todo en su sitio solo espera LINGER_MS.
constexpr uint32_t AVATAR_SILENCE_MS = 8000;
// Lo que viaja: el avatar de 96×96 reducido a 64×64, 1 bpp, filas completas,
// MSB primero, 1 = blanco. Trozos de AVATAR_CHUNK B (máscara de 16 bits).
constexpr uint16_t AVATAR_SIDE = 64;
constexpr size_t AVATAR_BYTES = AVATAR_SIDE / 8 * AVATAR_SIDE;
constexpr size_t AVATAR_CHUNK = 89;
} // namespace ir

// ---------------------------------------------------------------------------
// Almacenamiento (tabla en partitions.csv, raíz del sketch)
// ---------------------------------------------------------------------------
namespace storage {
// Etiquetas de partitions.csv: si cambian allá, cambiarlas aquí.
constexpr const char *FS_LABEL = "littlefs";
constexpr const char *VESTIDOR_LABEL = "vestidor"; // Reto N3, no se monta
constexpr uint8_t VESTIDOR_SUBTYPE = 0x40;
constexpr const char *FS_BASE_PATH = "/fs";
constexpr size_t MAX_PATH = 48; // FS_BASE_PATH + "/" + nombre + ".tmp"
constexpr uint32_t FILE_MAGIC = 0x36324242; // "BB26" en little endian
constexpr const char *NVS_NAMESPACE = "badge";
} // namespace storage

// ---------------------------------------------------------------------------
// Identidad (services/identity)
// ---------------------------------------------------------------------------
namespace identity {
// Clave de NVS (namespace storage::NVS_NAMESPACE) con identity::Record: la
// escribe la provisión. Si cambia, cambiarla en tools/identity.py.
constexpr const char *NVS_KEY = "identity";
} // namespace identity

// ---------------------------------------------------------------------------
// Mi estampa (services/card, app Mi Estampa y comandos USB CARD/AVTR)
// ---------------------------------------------------------------------------
namespace card {
// Estadísticas (ATK, DEF, HAX, SUERTE): cada una 0..STAT_MAX y entre todas
// a lo más STAT_BUDGET. PROVISIONAL hasta definir el reparto final; la
// web usa los mismos valores.
constexpr uint8_t STAT_MAX = 99;
constexpr uint16_t STAT_BUDGET = 200;
// Avatar 1 bpp en el formato de los slots (filas completas, MSB primero,
// 1 = blanco). Cabe en el panel acostado o de pie.
constexpr uint16_t AVATAR_WIDTH = 96;
constexpr uint16_t AVATAR_HEIGHT = 96;
constexpr size_t AVATAR_BYTES =
    static_cast<size_t>((AVATAR_WIDTH + 7) / 8) * AVATAR_HEIGHT;
} // namespace card

// ---------------------------------------------------------------------------
// Álbum de estampas (services/album)
// ---------------------------------------------------------------------------
namespace album {
// Badges del evento: el álbum tiene un hueco por dorsal, 1..ATTENDEES,
// y el contador muestra "x/ATTENDEES".
constexpr uint16_t ATTENDEES = 400;
// Estampas guardadas como máximo: las 400 de asistentes, las especiales
// y margen para dorsales de repuesto. 80 B cada una en RAM y en album.bin.
constexpr size_t CAPACITY = 480;
// Avatares recibidos (services/album_avatars): lugares por cubeta de LittleFS.
// 23 de 64×64 llenan 3 bloques de 4 KiB; con 480 estampas son 21 cubetas.
constexpr size_t AVATAR_SLOTS = 23;
// QR de la vista rápida web: QR_URL + "<dorsal>/<bitmap>/<tag>".
// Todo en mayúsculas para que el QR use el modo alfanumérico (5.5 bits por
// carácter): ~120 caracteres = versión 5 con corrección M. VERIFICAR el
// dominio (aún sin hosting); web/album debe aceptar la ruta en mayúsculas.
constexpr char QR_URL[] = "HTTPS://BUGCON.MX/A/";
// Huecos 1..ATTENDEES, un bit por dorsal.
constexpr size_t BITMAP_BYTES = (ATTENDEES + 7) / 8;
} // namespace album

// ---------------------------------------------------------------------------
// Badges maestros de villa (services/villa_tour)
// ---------------------------------------------------------------------------
namespace villa {
// Dorsal del maestro de la villa v = MASTER_FIRST + v (v = índice de
// card::teamName()). Fuera de 1..album::ATTENDEES: no cuenta en el x/N del
// álbum. Igual que MASTER_FIRST en tools/provision.py y web/album.
constexpr uint16_t MASTER_FIRST = 901;
// card::TEAM_COUNT (services/card.h) no se ve desde aquí: el static_assert
// de que los 10 dorsales caben fuera de 1..ATTENDEES y de ir_link::ECHO_NO
// está en services/villa_tour.h.
} // namespace villa

// ---------------------------------------------------------------------------
// Slots de imagen del gafete/marco (services/slots; también el Marco del modo
// Escritorio)
// ---------------------------------------------------------------------------
namespace slots {
constexpr uint8_t COUNT = 4; // Igual que el keychain
// Imagen tal como la ve la UI, en el formato del keychain (1 bpp, filas
// completas, MSB primero, 1 = blanco), del tamaño del panel.
constexpr uint16_t WIDTH = epaper::WIDTH;
constexpr uint16_t HEIGHT = epaper::HEIGHT;
constexpr size_t BYTES = static_cast<size_t>((WIDTH + 7) / 8) * HEIGHT;
} // namespace slots

// ---------------------------------------------------------------------------
// USB (services/usb_protocol)
// ---------------------------------------------------------------------------
namespace usb {
// Hardware CDC del ESP32-S3 (USB Serial/JTAG, VID:PID 303A:1001) para
// el evento; TinyUSB CDC + MSC con la unidad BUGCON26 queda para después.
constexpr uint32_t POLL_PERIOD_MS = 10;
// Longitud máxima de una línea (protocolo o consola): `qr` necesita hasta
// 271 B de texto para llegar a la versión 10 con corrección L.
constexpr size_t MAX_LINE = 320;
// Al conectarse el host, Linux devuelve en eco lo que el badge tenía
// pendiente (log de arranque) hasta que pone la terminal en modo crudo: se
// descarta lo que llegue en este lapso. Los hosts (scripts, configurador)
// deben esperarlo tras abrir el puerto.
constexpr uint32_t HOST_CONNECT_GUARD_MS = 200;
// Payload binario (UPLD, CARD, AVTR): debe llegar completo en este tiempo
// (keychain).
constexpr uint32_t PAYLOAD_TIMEOUT_MS = 3000;
// Respuesta larga (ALBM): si el host deja de leer y la cola TX no tiene lugar
// en este lapso, el badge la corta y sigue (no espera los 2 s por escritura
// del HWCDC).
constexpr uint32_t SEND_STALL_MS = 250;
} // namespace usb

// ---------------------------------------------------------------------------
// Wi-Fi de configuración (services/wifi_config): SoftAP propio
// solo bajo demanda; nunca estación.
// ---------------------------------------------------------------------------
namespace wifi {
// SSID = prefijo + dorsal de 4 cifras (sin dorsal: fin de la MAC en hex), para
// que 400 badges no se confundan en la lista del teléfono.
constexpr const char *SSID_PREFIX = "BUGCON26-";
constexpr uint8_t CHANNEL = 6;
// WPA2 con contraseña al azar por sesión, mostrada solo en la pantalla del
// badge: solo quien la ve se une. 8 caracteres de un alfabeto sin
// letras ni cifras que se confundan (31^8 ≈ 8.5e11).
constexpr size_t PASSWORD_LENGTH = 8;
constexpr const char *PASSWORD_ALPHABET = "abcdefghjkmnpqrstuvwxyz23456789";
constexpr uint8_t MAX_CLIENTS = 1; // El teléfono del dueño
// Potencia máxima de TX en pasos de 0.25 dBm (8..84): el teléfono está a
// centímetros y con 3 × AAA cada pico cuenta. VERIFICAR alcance y
// consumo en la PCB con baterías.
constexpr int8_t TX_POWER_QDBM = 34; // 8.5 dBm
// Sin peticiones HTTP en este lapso, el radio se apaga.
constexpr uint32_t IDLE_TIMEOUT_MS = 180000;
// Tras guardar la estampa, lo que espera para que la respuesta llegue al
// teléfono antes de apagar el radio.
constexpr uint32_t SAVED_LINGER_MS = 3000;
// Lo que una petición espera a que el loop atienda la estampa (card no es
// thread-safe); después responde 503.
constexpr uint32_t JOB_TIMEOUT_MS = 2000;
constexpr uint8_t HTTP_MAX_SOCKETS = 3; // Los teléfonos abren varias
// Búferes del driver: por omisión el AP toma ~110 KB de heap. Una
// página de ~5 KB y 64 B de estampa no necesitan caudal: menos búferes
// estáticos y sin AMPDU. Con un Galaxy S24+ y un iPhone la página carga y
// guarda sin reintentos; si otro teléfono pierde paquetes, subir los
// búferes primero.
constexpr int STATIC_RX_BUFFERS = 4;  // 2..25 (core: 8)
constexpr int STATIC_TX_BUFFERS = 4;  // 1..64 (core: 8)
constexpr int MGMT_SHORT_BUFFERS = 8; // 6..32 (core: 32)
constexpr bool AMPDU = false;         // core: RX y TX
constexpr uint32_t POLL_PERIOD_MS = 10;
// IP del AP (red /24), en el texto y el QR de la página (apps/wifi_setup).
// Pública a propósito, no la 192.168.4.1 de omisión: Android (11+)
// marca "sin Internet" sin mandar su sonda HTTP si el DNS le da una IP
// privada, y entonces no abre el portal cautivo (visto en un Galaxy S24+). El
// teléfono no sale a esa red: la ve como su subred local.
constexpr const char *ADDRESS = "4.3.2.1";
// El tiempo restante en pantalla avanza en pasos de este tamaño: cada cambio
// es un refresco de la e-paper.
constexpr uint32_t COUNTDOWN_STEP_MS = 10000;
} // namespace wifi

// ---------------------------------------------------------------------------
// Indicador de pilas (services/battery): estimación por software
// ---------------------------------------------------------------------------
namespace battery {
// 3 × AAA alcalinas hasta ~3.1 V (~1.03 V por celda). VERIFICAR con una
// descarga real.
constexpr uint32_t CAPACITY_UAH = 750000;
// Corriente media de cada power::State (ACTIVO, REPOSO, SUEÑO, USB), del
// presupuesto de energía. VERIFICAR con el perfilador: es la perilla que
// ajusta el indicador a la medición. USB = 0: lo alimenta el host.
constexpr uint32_t STATE_UA[] = {30000, 5000, 4500, 0};
// Se guarda cada que se consumen ~0.2 % de las pilas (~500 escrituras por
// juego de pilas).
constexpr uint32_t SAVE_STEP_UAH = 1500;
constexpr uint32_t POLL_PERIOD_MS = 60000;
} // namespace battery

// ---------------------------------------------------------------------------
// Energía: estados ACTIVO/REPOSO/SUEÑO/USB (services/power)
// ---------------------------------------------------------------------------
namespace power {
// CPU en todos los estados; el Wi-Fi y el USB funcionan a 80 MHz. Por
// debajo, el USB nativo deja de responder. Los periféricos (RMT, SPI, I²C,
// LEDC) van con el APB, que se queda en 80 MHz.
constexpr uint32_t CPU_MHZ = 80;
constexpr uint32_t ACTIVE_MS = 30000; // Sin entrada → REPOSO
// En REPOSO → SUEÑO (deep sleep).
constexpr uint32_t IDLE_TO_SLEEP_MS = 20 * 60 * 1000;
constexpr uint32_t POLL_PERIOD_MS = 100;
// USB: sin SOF del host este lapso = cable fuera (o cargador sin
// datos). Cubre los parpadeos de Serial.isPlugged() con el enlace sano.
constexpr uint32_t USB_UNPLUG_MS = 500;
// Arranque por brownout: espera al primer SOF antes del aviso de pilas
// (enumerar tras conectar el cable). Sin USB, cuesta este tiempo despierto.
constexpr uint32_t USB_BOOT_WAIT_MS = 1500;
// Light sleep en REPOSO: tope de cada sueño. Al vencer, el loop da una
// vuelta (regreso al gafete, REPOSO → SUEÑO, fin del puerto IR) y vuelve a
// dormir. Cada vuelta cuesta ~1–2 ms despierto.
constexpr uint32_t LIGHT_SLEEP_MAX_MS = 1000;
// Tras despertar por un pin, despierto al menos esto: el antirrebote
// (buttons::DEBOUNCE_MS) confirma la pulsación y los flancos IR abren la
// trama, que luego sostiene ir_receiver::busy().
constexpr uint32_t WAKE_GRACE_MS = 100;
// `pwr wake`: el pin cambia a su nivel de despertar TEST_WAKE_DELAY_MS después
// de entrar al sueño y se suelta TEST_WAKE_HOLD_MS después de despertar (más
// que el antirrebote, para que cuente como pulsación; menos que
// TEST_WAKE_DELAY_MS, cuando el LEDC regresaría al nivel de reposo).
constexpr uint32_t TEST_WAKE_DELAY_MS = 250;
constexpr uint32_t TEST_WAKE_HOLD_MS = 100;
} // namespace power

// ---------------------------------------------------------------------------
// Juegos: motor común (games/engine.h)
// ---------------------------------------------------------------------------
namespace game {
// Mínimo entre cuadros de una animación de pantalla (game::Frames). El
// parcial de la e-paper tarda ~670 ms (641 ms + despertar), así que en
// la práctica manda la pantalla: Frames espera a app_manager::idle().
constexpr uint32_t FRAME_MS = 300;
// Penales (apps/penalty). Las reglas están en games/penalty.h.
// Vaivén del medidor: de 0 a lleno en la mitad del periodo.
constexpr uint32_t METER_PERIOD_MS = 1200;
constexpr uint32_t RESULT_MS = 1500; // Resultado del tiro antes del siguiente
// Guante de Oro: penalty::GOLDEN_GLOVE_SAVES (games/penalty.h, con su prueba).
// Copa BugCon (apps/cup). Las reglas están en games/cup.h. Narración
// de cada jugada antes de pasar a la siguiente (A la salta).
constexpr uint32_t CUP_RESULT_MS = 3000;
} // namespace game

// Copa por IR (services/cup_link): intercambio de plantillas, semilla
// por commit-reveal y táctica de cada jugada entre dos badges.
namespace cup_link {
// "Buscando…" o "Esperando…" antes de rendirse: los dos jugadores eligen
// su opción casi a la vez, pero hay que ponerse de acuerdo y apuntar.
constexpr uint32_t SEARCH_MS = 30000;
// Cada paso (saludo, plantilla, semilla, táctica) se reenvía a este ritmo
// mientras no llegue el CUPACK del otro; como ir_session, cuenta desde que
// termina la transmisión propia y se alarga con el canal ocupado.
constexpr uint32_t RESEND_MS = 250;
// Sin avanzar de paso en este tiempo (plantillas, semilla): Timeout.
constexpr uint32_t SESSION_MS = 20000;
// Esperando la táctica del otro, con la mía ya mandada (el jugador piensa su
// jugada aparte, eso no cuenta: el reloj arranca al someter la táctica).
// Más que IDLE_ROOT_MS: si el otro deja de tocar el badge, su Copa se cierra
// sola (y cancela) antes de que yo me rinda; con prisa no se le corta.
constexpr uint32_t PLAY_TIMEOUT_MS = ui::IDLE_ROOT_MS + 15000;
} // namespace cup_link

// Futbolito de mesa. Las reglas están en games/futbolito.h.
namespace futbolito {
// Golpe = click simple en Z del acelerómetro en modo juego. Provisional
// con el LIS3DH del DevKit; ajustar en la PCB con pilas: la masa
// cambia el golpe y la mesa de al lado no debe patear. `acc game` lo prueba
// con otro umbral sin regrabar.
constexpr uint16_t CLICK_THS_MG = 400;     // 16 mg por paso
constexpr uint32_t CLICK_LIMIT_MS = 50;    // Golpe = sube y baja en este tiempo
constexpr uint32_t CLICK_LATENCY_MS = 100; // Sin otro golpe (rebote de la mesa)
// `acc tap st`: 2 muestras a 100 Hz arriba del umbral (con 10 ms no siempre
// cae una; con 60 ms ya es más largo que CLICK_LIMIT_MS).
constexpr uint32_t SELF_TEST_TAP_MS = 20;
// App (apps/futbolito). Inclinar = levantar un borde: la gravedad en
// el eje TILT_AXIS (0 = X, 1 = Y) por TILT_SIGN, menos el cero tomado en la
// mesa; positivo = barras a la derecha (el borde derecho abajo, como si
// rodaran cuesta abajo). Probado en la PCB acostada (U10 en la cara de
// atrás): bajar un borde lateral mueve Y, el de arriba mueve X, y con el
// borde izquierdo abajo Y sube.
constexpr uint8_t TILT_AXIS = 1;
constexpr int8_t TILT_SIGN = -1;
// Shift ±1 a TILT_DEADBAND_MG (~5°) y ±2 a + TILT_STEP_MG (~12°); se suelta
// TILT_HYST_MG abajo (futbolito::tiltShift()). Provisionales.
constexpr int16_t TILT_DEADBAND_MG = 80;
constexpr int16_t TILT_STEP_MG = 120;
constexpr int16_t TILT_HYST_MG = 30;
// Plano = |z| ≥ FLAT_MG (~32°) durante FLAT_MS: empieza o reanuda y toma el
// cero. Levantado = |z| < LIFT_MG (~55°) durante LIFT_MS (un golpe no
// basta): pausa. Con ~32° la inclinación fuerte del juego lo pausaba (5
// veces en un partido de 37 s en la PCB); el máximo de las barras está a ~12°.
constexpr int16_t FLAT_MG = 850;
constexpr int16_t LIFT_MG = 580;
constexpr uint32_t FLAT_MS = 1000;
constexpr uint32_t LIFT_MS = 500;
// Golpear el badge lo ladea: la inclinación no cuenta este tiempo.
constexpr uint32_t TAP_BLANK_MS = 150;
constexpr uint32_t POLL_MS = 20; // X/Y/Z + golpe; los LEDs siguen al instante
// Mínimo entre ticks: la e-paper marca el ritmo (app_manager::idle(), ~0.7 s
// por parcial) y esto deja cada cuadro un momento quieto antes del siguiente.
// Primera perilla si el playtest lo siente lento o rápido.
constexpr uint32_t TICK_MS = 800;
} // namespace futbolito

namespace maze {
// App (apps/laberinto). En la PCB (U10 atrás) +X apunta al borde de arriba y
// +Y al derecho: bajar el borde derecho da Y < 0 y bajar el de arriba X < 0.
// La pelotita va hacia el borde que baja: derecha = −ΔY, abajo = +ΔX (Δ =
// lectura menos el cero tomado en la postura del jugador).
constexpr int8_t RIGHT_SIGN = -1; // Sobre Y
constexpr int8_t DOWN_SIGN = 1;   // Sobre X
// Dirección con zona muerta de TILT_DEADBAND_MG (~6°); se suelta
// TILT_HYST_MG abajo; dos ejes a menos de AXIS_MARGIN_MG no cambian de eje
// (maze::tiltDir()). Ruido medido en reposo: σ ≈ 20 mg con picos sueltos de
// ~70, por eso la dirección nueva cuenta tras STABLE_POLLS lecturas iguales.
// Inclinar ~2 cm en la mesa da 260–370 mg; "un poco" en la mano, 500–600.
// Provisionales hasta el playtest.
constexpr int16_t TILT_DEADBAND_MG = 100;
constexpr int16_t TILT_HYST_MG = 30;
constexpr int16_t AXIS_MARGIN_MG = 60;
constexpr uint8_t STABLE_POLLS = 3;
// Se juega en la mano o en la mesa: el cero se toma con |z| ≥ SETTLE_Z_MG
// (~45°) y X/Y quietos dentro de STILL_MG durante SETTLE_MS. De lado (|z| <
// LIFT_MG, ~63°) durante LIFT_MS: pausa.
constexpr int16_t SETTLE_Z_MG = 700;
constexpr int16_t STILL_MG = 120;
constexpr uint32_t SETTLE_MS = 1000;
// Al empezar un nivel (no al reanudar la pausa), el cero espera READ_MS para
// que se lean las instrucciones; A juega con las flechas antes si se quiere.
constexpr uint32_t READ_MS = 5000;
constexpr int16_t LIFT_MG = 450;
constexpr uint32_t LIFT_MS = 500;
constexpr uint32_t POLL_MS = 20; // Los LEDs siguen la inclinación al instante
// Mínimo entre ticks: la e-paper marca el ritmo (app_manager::idle(), ~0.74 s
// por parcial medido en la PCB). Primera perilla si se siente lento.
constexpr uint32_t TICK_MS = 800;
} // namespace maze

// ---------------------------------------------------------------------------
// Consola de bring-up por bloques (base de la app qa)
// ---------------------------------------------------------------------------
namespace bringup {
constexpr uint32_t POLL_PERIOD_MS = 10;
constexpr size_t MAX_MODULES = 16; // Resultados de init() que guarda `info`
constexpr uint32_t BUTTON_TEST_MS = 30000;
constexpr uint32_t LED_STEP_MS = 400;
constexpr uint32_t FX_DEMO_STEP_MS = 3000; // Duración de cada efecto en bucle
constexpr uint32_t CONFIRM_TIMEOUT_MS =
    15000; // Confirmación visual del operador
constexpr uint32_t MOTION_TEST_MS = 5000;
// |g| esperado con el badge en reposo (± 20 %).
constexpr int32_t GRAVITY_MIN_MG = 800;
constexpr int32_t GRAVITY_MAX_MG = 1200;
// Criterio: 10 000 transacciones alternadas I²C/SPI sin glitches.
constexpr uint32_t BUS_STRESS_CYCLES = 10000;
constexpr uint32_t BUS_SLICE_MS = 20; // Tiempo máximo por vuelta del scheduler
// Refresco completo aceptable. Muy rápido = BUSY no funciona; muy lento =
// BUSY/RST defectuoso. Medido en el DevKit (WeAct, mismo panel): 1.52 s.
constexpr uint32_t EPD_REFRESH_MIN_MS = 300;
constexpr uint32_t EPD_REFRESH_MAX_MS = 4000;
constexpr uint32_t EPD_PARTIAL_MAX_MS = 1000; // `epd <n>`: peor parcial
constexpr uint32_t IR_RX_TEST_MS = 20000;
constexpr uint32_t IR_TX_FRAMES = 20;
constexpr uint32_t IR_TX_PERIOD_MS = 250; // Silencio entre tramas de irtx
constexpr size_t IR_PING_BYTES = 16;      // Payload de las tramas de prueba
// `irloop`: tramas por el lazo TX -> RX (puente IO18-IO17 en el DevKit o
// reflejo en la PCB). Error de tiempo tolerado por duración: latencia de la
// ISR + filtro.
constexpr uint32_t IR_LOOP_FRAMES = 50;
constexpr uint32_t IR_LOOP_TIMEOUT_MS = 2000; // Por trama
constexpr uint16_t IR_TIMING_TOL_US = 40;
// `irtv`: cada código de TV por el mismo lazo. Espera tras el fin de
// la transmisión a que el RX cierre la última trama (FRAME_GAP_US + sondeo).
constexpr uint32_t IR_TV_SETTLE_MS = 100;
// `irx`: intercambios completos contra el par virtual del lazo. Criterio:
// < 3 s por intercambio en ambos sentidos.
constexpr uint32_t IR_XCHG_RUNS = 10;
constexpr uint32_t IR_XCHG_MAX_MS = 3000;
// `ircar`: marca continua contada con el PCNT en el pin del LED.
constexpr uint32_t IR_CARRIER_MARK_US = 30000;
// `ircar` e `ir tv <i>` también leen el pin del LED en un ciclo dentro de la
// marca y dan la fracción en alto = ciclo de trabajo de la portadora.
constexpr uint32_t IR_DUTY_SAMPLE_US = 5000;
constexpr uint8_t IR_DUTY_TOL_PCT = 3;         // ±3 puntos contra el pedido
constexpr uint32_t IR_CARRIER_TOL_PERMIL = 10; // ±1 %
// Con USB conectado la batería (J1) queda fuera del circuito: `pwr` da este
// tiempo para desconectarlo antes de dormir y medir en J1.
constexpr uint32_t PWR_UNPLUG_DELAY_MS = 10000;
// `fs`: registro de prueba del tamaño de un álbum chico (~25 estampas).
constexpr size_t FS_TEST_BYTES = 2048;
constexpr uint32_t FS_TEST_CYCLES = 100;
} // namespace bringup

// ---------------------------------------------------------------------------
// Retos de N3 (services/challenge_engine)
// ---------------------------------------------------------------------------
namespace challenges {
// Tiros de otros badges que guarda chal.bin (18 B c/u). Solo entran los que
// pasan la tabla del vestidor, así que con k ≤ MAX_SHARES + 1 la
// etapa 3 siempre se puede completar (tools/challenges/ lo revisa).
constexpr size_t MAX_SHARES = 16;
} // namespace challenges

// ---------------------------------------------------------------------------
// Secretos de N2 (services/secrets)
// ---------------------------------------------------------------------------
namespace secrets {
constexpr uint32_t POLL_PERIOD_MS = 200; // Lectura del acelerómetro (10 Hz)
// "De cabeza" = la gravedad en el eje UPSIDE_AXIS (0 = X, 1 = Y, 2 = Z) por
// UPSIDE_SIGN baja de -UPSIDE_MG; se endereza al subir de -UPSIDE_MG / 2.
// En la PCB el borde de arriba mueve X y los laterales Y (ver
// futbolito::TILT_AXIS); con U10 atrás, +X apunta al borde de arriba.
constexpr uint8_t UPSIDE_AXIS = 0;
constexpr int8_t UPSIDE_SIGN = 1;
constexpr int16_t UPSIDE_MG = 700;
constexpr uint32_t UPSIDE_CONFIRM_MS = 1000; // Sostenido antes del Morse
} // namespace secrets

// ---------------------------------------------------------------------------
// N1, app de luces (apps/lights)
// ---------------------------------------------------------------------------
namespace lights {
constexpr uint32_t SHAKE_POLL_MS = 100; // Lectura del acelerómetro
// Sacudida = SHAKE_HITS lecturas seguidas con |a| sobre SHAKE_MG, a no más de
// SHAKE_GAP_MS una de otra (en reposo ~1000 mg; a ±2 g, el máximo es ~3460).
// Con el LIS3DH del DevKit: una sacudida suave da 3-5 lecturas de 1.6-1.9 g
// en ~1 s, una fuerte hasta 2.9 g; levantar el badge, un solo pico de ~2 g, y
// dejarlo en la mesa ~1.3 g. VERIFICAR con la PCB: caminar con el
// badge colgado no debe llegar, una sacudida de la mano sí.
constexpr int16_t SHAKE_MG = 1500;
constexpr uint8_t SHAKE_HITS = 3;
constexpr uint32_t SHAKE_GAP_MS = 500; // Más tiempo sin lectura: se rearma
} // namespace lights

// ---------------------------------------------------------------------------
// TV-Gone (apps/tvgone)
// ---------------------------------------------------------------------------
namespace tvgone {
// Silencio entre el fin de un código y el siguiente, para que la TV cierre la
// trama antes de ver otra (el TV-B-Gone original deja ~200 ms). VERIFICAR
// con TVs reales: menos acorta la secuencia.
constexpr uint32_t CODE_GAP_MS = 200;
} // namespace tvgone

// ---------------------------------------------------------------------------
// Control remoto universal (apps/remote)
// ---------------------------------------------------------------------------
namespace remote {
// Marcas que agrega el usuario además de las fijas (services/ir_remote);
// sus nombres van en remote.bin y cada botón aprendido en
// ir<marca>_<botón>.bin.
constexpr uint8_t USER_BRANDS = 8;
// LittleFS que el control remoto nunca ocupa: el álbum, la estampa y los
// retos siempre deben poder guardarse (cada botón gasta un bloque de 4 KB si
// pasa de ~500 B). Con 1.4 MB de partición quedan ~200 botones. Son 256 KB
// para esos registros y 264 KB para los avatares recibidos (21 cubetas de
// 12 KB y el temporal de un guardado, services/album_avatars).
constexpr size_t FS_RESERVE_BYTES = 520 * 1024;
// Una pulsación aprendida: la trama y sus repeticiones (código de repetición
// de NEC, las 3 tramas de Sony, el par de Sharp), hasta MAX_FRAMES tramas o
// END_MS sin otra. Cabe una trama de 48 bits con 4 repeticiones (Kaseikyo)
// y un aire acondicionado de ~500 bits; un solo búfer en RAM (2 KB). Flipper
// Zero: MAX_TIMINGS_AMOUNT. VERIFICAR la RAM libre.
constexpr size_t MAX_DURATIONS = 1024;
constexpr uint8_t MAX_FRAMES = 4;
// Flipper Zero: INFRARED_RAW_RX_TIMING_DELAY_US = 150 ms. > silencio entre
// repeticiones (NEC ~97 ms).
constexpr uint32_t END_MS = 150;
// Una trama más corta no abre la captura: ruido o una repetición de NEC de
// un botón que ya venía presionado (sin la trama no sirve).
constexpr size_t MIN_DURATIONS = 9;
constexpr uint32_t LEARN_MS = 15000; // Esperando el control
// El TSOP alarga las marcas (y acorta los espacios) unos ciclos de
// portadora: se restan al capturar para repetir lo que mandó el control.
// VERIFICAR con el TSOP de la PCB; 0 = tal cual (DevKit).
constexpr int16_t MARK_TRIM_US = 0;
// Sostener un botón guardado en crudo ("Otro"): la captura completa otra vez
// tras este silencio (Flipper: INFRARED_RAW_TX_TIMING_DELAY_US).
constexpr uint32_t RAW_REPEAT_GAP_US = 180000;
} // namespace remote

// ---------------------------------------------------------------------------
// Modo Escritorio (apps/desk)
// ---------------------------------------------------------------------------
namespace desk {
// Temporizador: minutos al abrirlo (un Pomodoro) y tope de Arriba/Abajo.
constexpr uint8_t TIMER_MIN = 25;
constexpr uint8_t TIMER_MAX_MIN = 99;
// Tokens de IA: sin un `TOKENS` nuevo en este tiempo (reloj del
// badge) la página dice "Sin actualizar"; con números nuevos se redibuja
// como mucho una vez en este intervalo (la e-paper no aguanta cada 5 s).
constexpr uint8_t TOKENS_STALE_MIN = 10;
constexpr uint32_t TOKENS_REDRAW_MS = 60000;
// Páginas de ↑/↓ (una por herramienta o modelo, por nombre) y largo del
// nombre: con " (8/8)" llena los 33 caracteres de 6 px de la pantalla.
constexpr uint8_t TOKENS_PAGES = 8;
constexpr uint8_t TOKENS_NAME_MAX = 27;
} // namespace desk

// ---------------------------------------------------------------------------
// Estampa de campeón (services/champion)
// ---------------------------------------------------------------------------
namespace champion {
// Cierre del evento en hora local (como TIME): vie 2026-11-27 18:00.
// VERIFICAR la hora de la clausura con los organizadores. Solo
// dispara si el reloj está fijado; si no, `CAMPEON` por USB en la mesa.
constexpr int64_t CLOSE_LOCAL = 1795802400;
constexpr uint32_t POLL_PERIOD_MS = 1000;
} // namespace champion

// ---------------------------------------------------------------------------
// App qa de producción. Botones, LEDs y e-paper usan los tiempos y
// rangos de cfg::bringup.
// ---------------------------------------------------------------------------
namespace qa {
constexpr uint32_t POLL_PERIOD_MS = 10; // Respuestas del badge dorado
// IR: PINGs al badge dorado, que los devuelve. PASS con IR_ECHOES ecos en a
// lo más IR_TRIES envíos (uno perdido no tira el badge).
constexpr uint8_t IR_ECHOES = 3;
// A+B al encender: se sostienen tanto tiempo para entrar (una presión
// accidental al encender no abre la QA). `QA` por USB no lo necesita.
constexpr uint32_t BOOT_HOLD_MS = 2000;
constexpr uint8_t IR_TRIES = 6;
constexpr uint32_t IR_REPLY_MS = 1500; // Espera por eco (2 tramas cortas)
} // namespace qa

// ---------------------------------------------------------------------------
// Receptor SDR (services/sdr/sdr_rx)
// ---------------------------------------------------------------------------
namespace sdr {
// Ventana de SRAM donde el MAC dump del S3 escribe las muestras
// (SENSITIVE_INTERNAL_SRAM_MAC_DUMP_USAGE = 4). Se saca del heap.
constexpr uint32_t WINDOW_START = 0x3fcd0000;
constexpr uint32_t WINDOW_END = 0x3fce0000;
constexpr uint32_t MAX_SAMPLES = 16380;        // Lo que anuncia "S3SDR 6 burst"
constexpr uint32_t CAPTURE_TIMEOUT_US = 20000; // La ráfaga mayor tarda ~1 ms
constexpr uint32_t SETTLE_US = 3000;     // Tras sintonizar, antes de capturar
constexpr uint32_t POLL_PERIOD_MS = 200; // Revisa que siga el USB
// Visor web de ESPARGOS que maneja el receptor por USB (sin "https://": en
// la tarjeta de escritorio cabe a 6 px por letra).
constexpr const char *VIEWER_URL = "espargos.net/espsdr/app/";
// Canales Wi-Fi de 2.4 GHz: la PHY solo se probó en sus centros.
constexpr uint32_t FREQ_MIN_MHZ = 2412;
constexpr uint32_t FREQ_MAX_MHZ = 2472;
constexpr uint32_t GAIN_MAX = 79; // Índice de phy_force_rx_gain
// Búferes del Wi-Fi: el receptor no usa las tramas, pero en promiscuo el
// driver llenaba los 32 RX dinámicos del core (~51 KB) con el tráfico ajeno y
// el heap mínimo caía a 1 KB. Con los mínimos, las que no caben se pierden.
constexpr int STATIC_RX_BUFFERS = 2; // 2..25 (core: 8)
constexpr int DYNAMIC_RX_BUFFERS =
    4; // ≥ los estáticos; 0 = sin límite (core: 32)
constexpr int STATIC_TX_BUFFERS = 2;  // 1..64 (core: 8); con 1 la TX se atasca
constexpr int MGMT_SHORT_BUFFERS = 6; // 6..32 (core: 32)
// TX de prueba: probe requests crudas (sdr_rx::transmit). Una pulsación emite
// una tanda corta y sale; el límite evita saturar el canal desde la consola.
constexpr uint32_t TX_FRAMES = 5;       // Tramas por tanda
constexpr uint32_t TX_MAX_FRAMES = 100; // Tope por llamada
constexpr uint32_t TX_GAP_US = 1000;    // Entre tramas y entre reintentos
constexpr uint32_t TX_RETRIES = 20;     // Si el búfer TX sigue ocupado
constexpr char TX_SSID[] = "BUGCON-SDR-TX";
// Sesión del visor web (sdr_host): una tarea que lee el puerto en exclusiva.
constexpr uint32_t HOST_IDLE_MS = 60000; // Sin líneas del visor: se cierra
constexpr uint32_t HOST_WRITE_STALL_MS = 2000; // El visor dejó de leer
constexpr uint32_t HOST_POLL_MS = 5; // Espera entre lecturas del puerto
constexpr uint32_t HOST_STACK_BYTES = 6144;
} // namespace sdr

// ---------------------------------------------------------------------------
// Sistema: eventos, planificador y depuración
// ---------------------------------------------------------------------------
namespace sys {
constexpr uint32_t SERIAL_BAUD = 115200;
constexpr size_t SERIAL_TX_BUFFER = 2048; // Cabe el log de arranque completo
// El HWCDC descarta lo que llega con su cola RX llena (256 B por omisión) y
// usb_protocol la vacía cada 10 ms: un `qr` largo perdía su fin de línea. El
// host manda el payload de UPLD de corrido, así que debe caber completo, más
// su comando y alguna línea más.
constexpr size_t SERIAL_RX_BUFFER = slots::BYTES + 2 * usb::MAX_LINE;
constexpr size_t EVENT_QUEUE_LENGTH = 32;
constexpr size_t MAX_SUBSCRIBERS = 40;
constexpr size_t MAX_SCHEDULED_TASKS = 16;
constexpr size_t EVENTS_PER_LOOP =
    8; // Eventos despachados por vuelta de loop()
} // namespace sys

} // namespace cfg
