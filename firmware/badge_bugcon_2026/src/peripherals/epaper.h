/**
 * @file epaper.h
 * @brief E-paper de 1.54" 200×200 con controlador SSD1681, por SPI.
 *
 * Es la pantalla de la UI: el panel de J4 en la PCB y el módulo WeAct en el
 * DevKit, con los mismos pines (cfg::pins::EPD_*, IO15/IO16 compartidos con
 * el I²C vía shared_bus).
 *
 *  - Control de pines CS#, D/C#, RES#, BUSY y alimentación opcional (IO5).
 *  - Envío de comandos y datos por SPI usando shared_bus en modo SPI.
 *  - Secuencia de reset, init del SSD1681 y refresco NO bloqueante: al
 *    terminar se publica EventType::DisplayRefreshDone.
 *
 * El cuadro va en el formato de gfx::Framebuffer (filas, MSB primero,
 * 1 = blanco), igual que la RAM del controlador.
 *
 * Para la UI: show() escribe el cuadro y lo refresca (parcial, o completo
 * cada cfg::epaper::PARTIALS_PER_FULL); guarda una copia (5 KB), que es la
 * referencia (RAM 0x26) del siguiente parcial.
 *
 * Energía: al terminar cada refresco el panel entra en deep sleep
 * (modo 1, < 1 µA); el siguiente show() lo despierta con un reset y lo
 * vuelve a configurar (~30 ms). Dormido, BUSY queda en alto.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace epaper {

/**
 * Configura GPIOs, enciende el panel (si aplica), lo resetea y carga la
 * configuración del SSD1681. Cancela el refresco en curso; el siguiente
 * show() es completo.
 */
bool init();

/** true si el último init() encontró el panel. */
bool isPresent();

/** Pulso de reset por hardware en RES#. */
void hardwareReset();

/** true mientras el controlador está ocupado (pin BUSY). */
bool isBusy();

/** Espera bloqueante con timeout; usar solo en init o en casos excepcionales.
 */
bool waitWhileBusy(uint32_t timeoutMs);

/** Envía un comando opcionalmente seguido de bytes de datos. */
bool sendCommand(uint8_t command, const uint8_t *data = nullptr,
                 size_t length = 0);

/** Envía un bloque de datos (D/C# en alto). */
bool sendData(const uint8_t *data, size_t length);

/** Escribe un plano completo (ancho × alto / 8 bytes) en la RAM del panel. */
bool writeFrame(const uint8_t *frame, size_t length);

/** Inicia un refresco completo y regresa de inmediato. */
bool startRefresh();

/**
 * Muestra un cuadro completo (cfg::epaper::WIDTH × HEIGHT) sin bloquear.
 * full = refresco completo (sin fantasmas); si no, parcial cuando se puede.
 * Despierta el panel si estaba dormido. false si no hay panel, hay otro
 * refresco en curso o falló el SPI.
 *
 * Tras un deep sleep del badge, si el primer cuadro es el que quedó en
 * pantalla (CRC guardado en la memoria RTC), no refresca: solo lo carga como
 * referencia del siguiente parcial y busy() queda en false.
 */
bool show(const uint8_t *frame, bool full = false);

/** true mientras hay un refresco en curso. */
bool busy();

/**
 * Parciales seguidos desde el último completo. Con el siguiente show() en
 * cfg::epaper::PARTIALS_PER_FULL, ese cuadro sale completo.
 */
uint8_t partialsSinceFull();

/**
 * Refrescos iniciados desde el encendido o un reset (sobreviven al deep sleep
 * del badge). Incluyen los de la consola. Las duraciones van del
 * MASTER_ACTIVATION a que BUSY baja (métrica de salud: muy largas = BUSY o
 * RES# fallan); un timeout cuenta como cfg::epaper::BUSY_TIMEOUT_MS.
 */
struct Stats {
  uint32_t full;
  uint32_t partial;
  uint32_t lastFullMs;
  uint32_t maxFullMs;
  uint32_t lastPartialMs;
  uint32_t maxPartialMs;
  uint32_t timeouts; // BUSY no bajó en BUSY_TIMEOUT_MS
};
Stats stats();

/** Vigila el fin del refresco. Registrar en el scheduler. */
void update();

/**
 * Pone el controlador en sueño profundo (update() lo hace al terminar cada
 * refresco; aquí no hace nada si ya duerme); show() o init() lo despiertan.
 * Corta el refresco en curso.
 */
bool sleep();

/** Niveles leídos del pin BUSY (diagnóstico `DBG` del keychain). */
struct BusyDiag {
  int idle;       // En reposo, tal cual
  bool floating;  // Sigue a los pull internos: no hay panel en J4
  int afterReset; // Tras un pulso de reset: debe quedar en nivel inactivo
};

/**
 * Diagnóstico del cableado de BUSY y RES#. BUSY en nivel activo en reposo es
 * normal si el panel está en deep sleep; solo es falla si sigue activo
 * después del reset. Deja el panel reseteado: init() o show() lo vuelven a
 * configurar.
 */
BusyDiag diagnoseBusy();

/** Bytes que ocupa un plano de 1 bit por píxel. */
constexpr size_t frameSize(uint16_t width, uint16_t height) {
  return static_cast<size_t>((width + 7) / 8) * height;
}

} // namespace epaper
