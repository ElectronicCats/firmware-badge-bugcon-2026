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
 *  - Modo juego del futbolito (F7.10): 100 Hz y golpes (click) por INT1,
 *    leídos por sondeo con readClick().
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
 * Relee WHO_AM_I y los registros de configuración del modo actual (normal:
 * 10 Hz y movimiento en INT1; juego: 100 Hz y click en INT1).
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

/**
 * Modo juego (F7.10, futbolito): 100 Hz low-power y *click* simple en Z (con
 * su propio pasa-altos: la gravedad del badge acostado no cuenta; X/Y/Z
 * siguen sin filtro para la inclinación) en INT1 en lugar del movimiento, y
 * sin la ISR: inclinar no genera eventos (la app toma power::Hold::Game). false
 * = de vuelta a 10 Hz con el movimiento en INT1. Quien lo enciende lo apaga en
 * toda salida (onExit cubre B e IDLE_ROOT_MS); deepSleepNow() y un reinicio
 * (init()) lo apagan solos.
 * @param clickThsMg  Umbral del golpe; 0 = cfg::futbolito::CLICK_THS_MG.
 * @return false si no hay sensor o falló el I²C (queda en modo normal).
 */
bool setGameMode(bool on, uint16_t clickThsMg = 0);

/** true entre setGameMode(true) y setGameMode(false). */
bool gameMode();

/**
 * Golpe nuevo (sin ISR: la app lo llama cada ~20 ms junto con read()). El
 * click va a INT1 y aquí solo se lee el pin: leer CLICK_SRC durante el golpe
 * lo anula; se lee en el flanco para soltar el latch. Cada golpe publica
 * EventType::Tap (value = CLICK_SRC) y da true una sola vez. También entrega
 * el golpe de simulateTap(), aun sin modo juego.
 */
bool readClick();

/** Consola `acc tap`: el próximo readClick() da un golpe. */
void simulateTap();

/**
 * Consola `acc tap st`, solo en modo juego: golpe eléctrico con el autotest
 * del sensor (cfg::futbolito::SELF_TEST_TAP_MS, bloquea). Prueba el camino
 * real del click (umbral, INT1, readClick()) sin nadie que golpee; la
 * fuerza (~380 mg en Z en el LIS3DH) debe pasar el umbral.
 */
bool pulseSelfTest();

} // namespace accelerometer
