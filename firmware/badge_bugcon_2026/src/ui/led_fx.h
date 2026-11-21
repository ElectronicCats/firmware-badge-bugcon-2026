/**
 * @file led_fx.h
 * @brief Animaciones no bloqueantes de los 6 WS2812.
 *
 * Las apps piden un efecto con play() y siguen; update() (registrado en el
 * scheduler) dibuja un cuadro cada cfg::leds::FX_FRAME_MS a partir del
 * tiempo transcurrido, así que la velocidad no depende de la carga del loop.
 *
 * Límites globales (cfg::leds):
 *  - brillo: setBrightness() no pasa de MAX_BRIGHTNESS;
 *  - corriente: si la estimación del cuadro rebasa MAX_CURRENT_MA, el cuadro
 *    se dibuja con menos brillo (mismos colores, más tenues).
 *
 * Los efectos en bucle siguen hasta stop() o hasta otro play(); los de una
 * vez (Goal, Error, Tap) terminan solos y apagan los LEDs: fuera de uso
 * quedan en (0,0,0), que es lo único que reduce su consumo (la PCB no tiene
 * gating).
 *
 * Las apps usan led_fx, no leds:: directamente. La consola de bring-up sí usa
 * leds:: (sin límites, para medir) y llama a stop() antes.
 */
#pragma once

#include <stdint.h>

#include "../peripherals/leds.h"

namespace led_fx {

enum class Effect : uint8_t {
  None,
  Wave,  // Ola de estadio: verde, blanco y rojo recorren la cadena (bucle)
  Radar, // Radar IR: un punto va y viene mientras se busca otro badge (bucle)
  Goal,  // ¡Gol!: destellos de la bandera (R B V V B R) y desvanecido en verde
         // (una vez)
  Error, // Tres parpadeos rojos (una vez)
  Loading, // Carga: los LEDs se encienden uno por uno en azul (bucle)
  Tap,     // Destello de un LED que se apaga en 200 ms (una vez; ver tap())
  Meter,   // Medidor de potencia de los juegos (fijo hasta stop(); ver meter())
  Morse,   // Un texto en Morse con los 6 LEDs en blanco (una vez; ver morse())
  Fill,    // Los 6 LEDs de un color fijo (hasta stop(); ver fill())
  Rods,    // Futbolito: 2 LEDs = posición de tus barras (hasta stop(); rods())
  Tilt,    // Laberinto: hacia dónde rueda la pelotita (hasta stop(); tilt())
  Count
};

/** Nombre corto del efecto ("wave", "radar"...), para la consola y logs. */
const char *name(Effect effect);

/** Inicia un efecto desde su primer cuadro (reemplaza al actual). */
void play(Effect effect);

/**
 * Respuesta a un botón (< 50 ms): enciende el LED `index` de `color` y
 * lo desvanece. El primer cuadro sale antes de regresar. play(Tap) repite el
 * último LED y color de tap() (al arrancar, el LED 0 en blanco).
 */
void tap(uint8_t index, leds::Color color);

/**
 * Medidor de potencia (penales): barra verde-amarillo-rojo de 1 LED
 * (level 0) a los 6 (255), con el último LED parcial para que suba parejo.
 * El juego lo llama en cada tick() con el nivel nuevo y el cuadro sale antes
 * de regresar si cambió (< 30 ms). Queda hasta stop() u otro play();
 * play(Meter) repite el último nivel.
 */
void meter(uint8_t level);

/**
 * Parpadea `text` en Morse (A–Z; cualquier otro carácter es un espacio entre
 * palabras), un punto = cfg::leds::MORSE_UNIT_MS. Guarda el puntero: `text`
 * debe vivir mientras dure. play(Morse) repite el último texto (al arrancar,
 * ninguno). @return duración en ms, con la pausa final entre letras.
 */
uint32_t morse(const char *text);

/**
 * Los 6 LEDs de `color` (N1), con los límites de brillo y corriente.
 * Queda hasta stop() u otro play(); play(Fill) repite el último color (al
 * arrancar, blanco).
 */
void fill(leds::Color color);

/**
 * Barras del futbolito: dos LEDs verdes adyacentes, del par de la
 * izquierda (position 0) al de la derecha (COUNT - 2); `kick` los pone en
 * blanco un instante. Como meter(): el juego lo llama en cada lectura y el
 * cuadro sale antes de regresar si cambió (< 30 ms). Queda hasta stop() u
 * otro play().
 */
void rods(uint8_t position, bool kick = false);

/**
 * Dirección del laberinto: `dir` 0 = ninguna (apagados), 1 = arriba (los 2
 * del centro en azul), 2 = abajo (los del centro en ámbar), 3 = izquierda (los
 * 2 de la izquierda en verde), 4 = derecha (los 2 de la derecha en verde).
 * `bump` (chocó con una pared) los pone en blanco un instante. Como rods():
 * el juego lo llama en cada lectura y el cuadro sale antes de regresar si
 * cambió (< 30 ms). Queda hasta stop() u otro play().
 */
void tilt(uint8_t dir, bool bump = false);

/** Detiene el efecto y apaga los LEDs. */
void stop();

/** Efecto en curso; None si no hay o si uno de una vez ya terminó. */
Effect current();

/** Brillo elegido por el usuario (se limita a cfg::leds::MAX_BRIGHTNESS). */
void setBrightness(uint8_t brightness);
uint8_t brightness();

struct Stats {
  uint32_t frames;      // Cuadros enviados a la cadena desde el arranque
  uint32_t maxUpdateUs; // Peor duración de update() (incluye leds::show())
  uint16_t estimatedMa; // Corriente estimada del último cuadro
  // Brillo del último cuadro tras el límite de corriente
  uint8_t frameBrightness;
  leds::Color led0; // Color del LED 0 en el último cuadro, antes del brillo
};
Stats stats();

/** Dibuja el cuadro actual. Registrar en el scheduler con FX_FRAME_MS. */
void update();

} // namespace led_fx
