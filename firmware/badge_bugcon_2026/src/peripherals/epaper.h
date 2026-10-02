/**
 * @file epaper.h
 * @brief Capa de transporte de la pantalla e-paper (J4, FPC de 24 pines).
 *
 * Alcance de este módulo (base de la arquitectura):
 *  - Control de pines CS#, D/C#, RES#, BUSY y alimentación opcional (IO5).
 *  - Envío de comandos y datos por SPI usando shared_bus en modo SPI.
 *  - Secuencia de reset, espera de BUSY y refresco NO bloqueante: al
 *    terminar se publica EventType::DisplayRefreshDone.
 *
 * Fuera de alcance: framebuffer, fuentes y la secuencia de inicialización
 * específica del panel (LUT, ventana de RAM, etc.). El modelo exacto del
 * panel no está en el esquema; los comandos usados son los comunes a los
 * controladores SSD16xx y deben VERIFICARSE con el datasheet del panel.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace epaper {

/** Configura GPIOs, enciende el panel (si aplica), lo resetea y envía SW reset.
 */
bool init();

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

/** Llena la RAM de blanco. No refresca; llamar después a startRefresh(). */
bool clear();

/** Inicia un refresco completo y regresa de inmediato. */
bool startRefresh();

/** Vigila el fin del refresco. Registrar en el scheduler. */
void update();

/** Pone el controlador en sueño profundo (requiere reset para despertar). */
bool sleep();

/** Niveles leídos del pin BUSY (diagnóstico `DBG` del keychain). */
struct BusyDiag {
  int idle;       // En reposo, tal cual
  int pulldown;   // Con pull-down interno: detecta el pin flotando
  int afterReset; // Tras un pulso de reset: debe quedar en nivel inactivo
};

/**
 * Diagnóstico del cableado de BUSY y RES#. BUSY en nivel activo en reposo es
 * normal si el panel está en deep sleep; solo es falla si sigue activo
 * después del reset. Deja el panel reseteado: llamar a init() antes de usarlo.
 */
BusyDiag diagnoseBusy();

/** Bytes que ocupa un plano de 1 bit por píxel. */
constexpr size_t frameSize(uint16_t width, uint16_t height) {
  return static_cast<size_t>((width + 7) / 8) * height;
}

} // namespace epaper
