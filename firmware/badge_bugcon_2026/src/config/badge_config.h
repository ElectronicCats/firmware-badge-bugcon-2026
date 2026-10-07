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
// Pantalla e-paper
// ---------------------------------------------------------------------------
namespace epaper {
constexpr uint32_t SPI_FREQ_HZ =
    4000000;                     // Conservador por los pull-ups del bus
constexpr uint16_t WIDTH = 122;  // VERIFICAR: modelo de panel no definido
constexpr uint16_t HEIGHT = 250; // VERIFICAR: modelo de panel no definido
constexpr uint8_t BUSY_ACTIVE_LEVEL =
    HIGH; // VERIFICAR: SSD16xx = alto mientras trabaja
constexpr bool USE_POWER_PIN = false; // true solo si JP1 se puentea en 2-3
constexpr uint32_t RESET_PULSE_MS = 10;
constexpr uint32_t BUSY_TIMEOUT_MS = 5000;
constexpr uint32_t POLL_PERIOD_MS = 20;
} // namespace epaper

// ---------------------------------------------------------------------------
// OLED SSD1306 de 128x64 por I²C: pantalla de la UI en el DevKit mientras no
// hay panel e-paper (D-03), y opcional en el SAO de la PCB.
// ---------------------------------------------------------------------------
namespace oled {
constexpr uint8_t ADDRESS = 0x3C;
constexpr uint16_t WIDTH = 128;
constexpr uint16_t HEIGHT = 64;
// Bytes de RAM por transacción: el búfer de Wire es de 128 B y cada
// transacción lleva además el byte de control.
constexpr size_t CHUNK_BYTES = 32;
} // namespace oled

// ---------------------------------------------------------------------------
// UI: ui/app_manager (F2.5) y ui/theme (F2.6)
// ---------------------------------------------------------------------------
namespace ui {
constexpr uint32_t POLL_PERIOD_MS = 5;
constexpr size_t STACK_DEPTH = 6; // Pantallas apiladas como máximo
// Barras de estado, de título y de teclas: una línea de theme::FONT (12 px) +
// separador + 1 px de aire.
constexpr int16_t BAR_HEIGHT = 14;
// Pantalla de arranque: dos pasadas de la ola de LEDs (o hasta un botón).
constexpr uint32_t BOOT_MS = 2400;
// Sin botones durante este tiempo, la UI regresa al gafete (F2.11): si el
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

// Límites de ui/led_fx (F2.7). La consola de bring-up (`led R G B br`) los
// ignora a propósito para poder medir el consumo máximo.
constexpr uint8_t MAX_BRIGHTNESS = 64; // Tope del brillo que elige el usuario
// Corriente de un canal (R, G o B) a 255. VERIFICAR en F1.3 con
// `led 255 0 0 255` en la PCB: (I medida - I con `led off`) / 6.
constexpr uint16_t CHANNEL_MA = 12;
// Presupuesto de los LEDs encendidos (+5–15 mA de la tabla de F4): led_fx baja
// el brillo del cuadro si la estimación lo rebasa.
constexpr uint16_t MAX_CURRENT_MA = 15;
constexpr uint32_t FX_FRAME_MS = 20; // 50 cuadros/s
} // namespace leds

// ---------------------------------------------------------------------------
// Infrarrojo
// ---------------------------------------------------------------------------
namespace ir {
constexpr uint32_t CARRIER_HZ = 36000;   // Igual que el TSOP34436
constexpr uint8_t CARRIER_DUTY = 85;     // ~33 % con resolución de 8 bits
constexpr size_t MAX_PULSES = 128;       // Duraciones guardadas por trama
constexpr uint32_t FRAME_GAP_US = 10000; // Silencio que cierra una trama
constexpr uint32_t POLL_PERIOD_MS = 5;

// Símbolos BugBeam (borrador de §3.4 del plan). Valores iniciales: F3.2 los
// fija tras caracterizar el TSOP en placa. VERIFICAR.
constexpr uint16_t BEAM_LEADER_MARK_US = 2400;
constexpr uint16_t BEAM_LEADER_SPACE_US = 1200;
constexpr uint16_t BEAM_BIT_MARK_US = 350;
constexpr uint16_t BEAM_ZERO_SPACE_US = 400;
constexpr uint16_t BEAM_ONE_SPACE_US = 1100;
// Umbrales de decodificación (a medio camino entre los símbolos).
constexpr uint16_t BEAM_LEADER_MIN_MARK_US = 1800;
constexpr uint16_t BEAM_ONE_MIN_SPACE_US = 750;
// El TSOP necesita ráfagas de >= 10 ciclos (~280 µs a 36 kHz): algo mucho
// más corto es ruido (útil para evaluar la falta de C24, H-7).
constexpr uint16_t GLITCH_MAX_US = 150;
} // namespace ir

// ---------------------------------------------------------------------------
// Almacenamiento (tabla en partitions.csv, raíz del sketch)
// ---------------------------------------------------------------------------
namespace storage {
// Etiquetas de partitions.csv: si cambian allá, cambiarlas aquí.
constexpr const char *FS_LABEL = "littlefs";
constexpr const char *VESTIDOR_LABEL = "vestidor"; // Reto N3 (F9), no se monta
constexpr uint8_t VESTIDOR_SUBTYPE = 0x40;
constexpr const char *FS_BASE_PATH = "/fs";
constexpr size_t MAX_PATH = 48; // FS_BASE_PATH + "/" + nombre + ".tmp"
constexpr uint32_t FILE_MAGIC = 0x36324242; // "BB26" en little endian
constexpr const char *NVS_NAMESPACE = "badge";
} // namespace storage

// ---------------------------------------------------------------------------
// Consola de bring-up por bloques (F1.1, base de la app qa de F12.3)
// ---------------------------------------------------------------------------
namespace bringup {
constexpr uint32_t POLL_PERIOD_MS = 10;
constexpr size_t COMMAND_MAX = 64; // Longitud máxima de un comando
// Al conectarse el monitor, Linux devuelve en eco lo que el badge tenía
// pendiente (log de arranque) hasta que pone la terminal en modo crudo: la
// consola descarta lo que llegue en este lapso. Los scripts deben esperarlo
// tras abrir el puerto.
constexpr uint32_t HOST_CONNECT_GUARD_MS = 200;
constexpr size_t MAX_MODULES = 10; // Resultados de init() que guarda `info`
constexpr uint32_t BUTTON_TEST_MS = 30000;
constexpr uint32_t LED_STEP_MS = 400;
constexpr uint32_t FX_DEMO_STEP_MS = 3000; // Duración de cada efecto en bucle
constexpr uint32_t CONFIRM_TIMEOUT_MS =
    15000; // Confirmación visual del operador
constexpr uint32_t MOTION_TEST_MS = 5000;
// |g| esperado con el badge en reposo (± 20 %).
constexpr int32_t GRAVITY_MIN_MG = 800;
constexpr int32_t GRAVITY_MAX_MG = 1200;
// Criterio de F1: 10 000 transacciones alternadas I²C/SPI sin glitches.
constexpr uint32_t BUS_STRESS_CYCLES = 10000;
constexpr uint32_t BUS_SLICE_MS = 20; // Tiempo máximo por vuelta del scheduler
// Refresco completo aceptable. Muy rápido = BUSY no funciona; muy lento =
// BUSY/RST defectuoso (lección del keychain: ~1.6 s). VERIFICAR con el panel.
constexpr uint32_t EPD_REFRESH_MIN_MS = 300;
constexpr uint32_t EPD_REFRESH_MAX_MS = 4000;
constexpr uint32_t IR_RX_TEST_MS = 20000;
constexpr uint32_t IR_TX_FRAMES = 20;
constexpr uint32_t IR_TX_PERIOD_MS = 250;
// `oled`: la SSD1306 de cfg::oled. Pantalla completa antes del tablero.
constexpr uint32_t OLED_STEP_MS = 1000;
// Con USB conectado la batería (J1) queda fuera del circuito: `pwr` da este
// tiempo para desconectarlo antes de dormir y medir en J1.
constexpr uint32_t PWR_UNPLUG_DELAY_MS = 10000;
// `fs`: registro de prueba del tamaño de un álbum chico (~25 estampas).
constexpr size_t FS_TEST_BYTES = 2048;
constexpr uint32_t FS_TEST_CYCLES = 100;
} // namespace bringup

// ---------------------------------------------------------------------------
// Sistema: eventos, planificador y depuración
// ---------------------------------------------------------------------------
namespace sys {
constexpr uint32_t SERIAL_BAUD = 115200;
constexpr size_t SERIAL_TX_BUFFER = 2048; // Cabe el log de arranque completo
constexpr size_t EVENT_QUEUE_LENGTH = 32;
constexpr size_t MAX_SUBSCRIBERS = 24;
constexpr size_t MAX_SCHEDULED_TASKS = 12;
constexpr size_t EVENTS_PER_LOOP =
    8; // Eventos despachados por vuelta de loop()
} // namespace sys

} // namespace cfg
