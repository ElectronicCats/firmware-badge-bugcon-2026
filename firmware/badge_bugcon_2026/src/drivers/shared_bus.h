/**
 * @file shared_bus.h
 * @brief Árbitro del bus compartido I²C / SPI (IO15 = SDA/MOSI, IO16 =
 * SCL/SCK).
 *
 * En esta PCB las líneas /SDA y /SCL alimentan a la vez:
 *   - el bus I²C: acelerómetro LIS2DH (U10) y conector SAO (J2);
 *   - el SPI de 4 hilos de la e-paper (J4.11 = SDI, J4.12 = SCLK).
 *
 * El ESP32-S3 no puede tener los dos periféricos en los mismos pines al
 * mismo tiempo, así que este módulo:
 *   1. Serializa el acceso con un mutex (nadie usa Wire/SPI sin pedirlo).
 *   2. Reconfigura la matriz de GPIO al modo pedido solo cuando cambia
 *      (Wire.end() + SPI.begin() o viceversa).
 *
 * Patrón de uso obligatorio en los drivers:
 *
 *   if (!shared_bus::acquire(shared_bus::Mode::I2C)) return false;
 *   Wire.beginTransmission(...); ...
 *   shared_bus::release();
 *
 * Nota de hardware: mientras hay tráfico SPI los dispositivos I²C ven
 * las líneas moverse. Con CS# de la e-paper en alto y SPI modo 0, los datos
 * cambian con SCK en bajo, por lo que no se generan START/STOP de I²C.
 * Verificar con osciloscopio (§12, punto 3 del documento de conexiones).
 */
#pragma once

#include <stdint.h>

#include "../config/badge_config.h"

namespace shared_bus {

enum class Mode : uint8_t { None, I2C, SPI };

/** Crea el mutex. No configura ningún periférico todavía. */
bool init();

/**
 * Toma el bus y lo deja en el modo pedido.
 * @return false si no se obtuvo en `timeoutMs` o falló la reconfiguración.
 */
bool acquire(Mode mode, uint32_t timeoutMs = cfg::bus::LOCK_TIMEOUT_MS);

/** Libera el bus. El modo actual se conserva para evitar cambios innecesarios.
 */
void release();

/** Modo en el que quedó configurado el hardware. */
Mode currentMode();

} // namespace shared_bus
