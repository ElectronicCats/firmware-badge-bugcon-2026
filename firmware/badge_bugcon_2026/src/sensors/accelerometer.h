/**
 * @file accelerometer.h
 * @brief Driver del acelerómetro de 3 ejes LIS2DH (U10) por I²C.
 *
 * Responsabilidades:
 *  - Detectar el chip (dirección 0x18 o 0x19) y verificar WHO_AM_I.
 *  - Configurarlo en low-power a 10 Hz, ±2 g (F4.4): la misma configuración
 *    sirve despierto y en deep sleep, donde INT1 despierta al badge (ext0).
 *  - Leer muestras en mg.
 *  - Configurar INT1 (IO6) como detector de movimiento. La ISR solo publica
 *    EventType::MotionDetected; la lectura se hace fuera de la interrupción.
 *
 * Todo acceso pasa por shared_bus en modo I²C.
 */
#pragma once

#include <stdint.h>

namespace accelerometer {

struct Sample {
  int16_t xMg;
  int16_t yMg;
  int16_t zMg;
};

/** Detecta y configura el sensor. @return false si no responde. */
bool init();

/** true si init() encontró el sensor. */
bool isPresent();

/** Dirección I²C detectada (0 si no se encontró). */
uint8_t address();

/**
 * Relee WHO_AM_I y los registros de configuración escritos por init().
 * @return false si no coinciden o falla el I²C (bus corrompido por el tráfico
 *         SPI de la e-paper o sensor reiniciado). Lo usa la prueba de estrés
 *         del bus compartido (R-03).
 */
bool verifyConfig();

/** Lee una muestra de los tres ejes en mili-g (la simulada, si hay). */
bool read(Sample &out);

/**
 * Pruebas sin sensor (consola `acc sim`, DevKit): read() devuelve `sample`
 * en lugar de leer el LIS2DH; nullptr vuelve al sensor.
 */
void simulate(const Sample *sample);

/**
 * Habilita la interrupción de movimiento en INT1 (filtro pasa-altos para
 * ignorar la gravedad). Cada disparo publica EventType::MotionDetected.
 * @param thresholdMg  Umbral de aceleración (resolución de 16 mg a ±2 g).
 */
bool enableMotionInterrupt(uint16_t thresholdMg);

/** Deshabilita la interrupción de movimiento. */
void disableMotionInterrupt();

} // namespace accelerometer
