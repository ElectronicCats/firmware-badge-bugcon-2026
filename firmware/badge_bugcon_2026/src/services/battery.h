/**
 * @file battery.h
 * @brief Indicador de pilas por software (el hardware no mide la batería).
 *
 * Acumula, por cada estado de energía, el tiempo × la corriente estimada de
 * cfg::battery::STATE_UA y lo resta de cfg::battery::CAPACITY_UAH. Lo
 * consumido se guarda en LittleFS cada cfg::battery::SAVE_STEP_UAH. El
 * firmware no distingue un cambio de pilas de un apagado con SW1: se reinicia
 * con reset() desde Ajustes › Pilas nuevas.
 *
 * Es una estimación: las corrientes son del presupuesto de energía (VERIFICAR con
 * el perfilador) y la capacidad real de una alcalina depende de la marca, la
 * corriente y la temperatura. Por eso la barra de estado solo muestra cinco
 * niveles y nunca un porcentaje. Con USB el tiempo no cuenta.
 */
#pragma once

#include <stdint.h>

#include "../config/badge_config.h"

namespace battery {

/**
 * Nivel para la barra de estado según lo consumido: 100, 75, 50, 25 o 0
 * (vacía). Más de 3 cuartos que quedan = 100, y así hasta el último décimo.
 */
constexpr int8_t levelFor(uint32_t consumedUah) {
  const uint32_t cap = cfg::battery::CAPACITY_UAH;
  const uint32_t left = consumedUah >= cap ? 0 : cap - consumedUah;
  return left > cap / 4 * 3   ? 100
         : left > cap / 2     ? 75
         : left > cap / 4     ? 50
         : left > cap / 10    ? 25
                              : 0;
}

/** Lee lo consumido (LittleFS) y dibuja el nivel en la barra. */
bool init();

/** Suma lo consumido desde la última vez; guarda y actualiza la barra. */
void update();

/** Pilas nuevas: lo consumido vuelve a 0. @return false si no se pudo guardar. */
bool reset();

uint32_t consumedUah();
int8_t level();

/** Solo pruebas (`pwr bat <mAh>`): fija lo consumido y lo guarda. */
bool setConsumedUah(uint32_t uah);

} // namespace battery
