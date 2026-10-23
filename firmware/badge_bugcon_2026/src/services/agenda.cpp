/**
 * @file agenda.cpp
 * @brief Programa del evento.
 *
 * GENERADO por tools/agenda.py desde firmware/agenda.csv: no editar
 * a mano. Se cambia el CSV y se corre `./tools/agenda.py --all`.
 */
#include "agenda.h"

namespace agenda {

// clang-format off
const Talk TALKS[] = {
    {0, 0, 0, "--- --:-- Andrés Sabas",
     "Día y hora por confirmar\nSala por confirmar\n\nAndrés Sabas\n\nTítulo por confirmar"},
};
// clang-format on
const size_t COUNT = sizeof(TALKS) / sizeof(TALKS[0]);

} // namespace agenda
