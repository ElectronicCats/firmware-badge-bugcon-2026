/**
 * @file champion.h
 * @brief Estampa de campeón (F11.2): al cerrar el evento el badge congela
 * sus estadísticas personales en "campeon.bin" y el gafete (apps/home) pasa
 * a mostrarlas. Es la raíz, así que es lo que queda en la e-paper al dormir
 * o al quitar la energía.
 *
 * Dispara: el comando USB `CAMPEON` (mesa de soporte, F13.5; vuelve a tomar
 * la foto) o el reloj al pasar cfg::champion::CLOSE_LOCAL, solo si está
 * fijado (`TIME`) y aún no hay foto. Con SW1 apagado el reloj se pierde, así
 * que la vía segura es el USB.
 *
 * La foto no cambia sola: es "final". Ajustes > Borrar progreso la borra.
 * Lo que dice lo escribe el propio badge: no sirve como prueba de premios
 * (D-21).
 */
#pragma once

#include <stdint.h>

namespace champion {

/** Estadísticas congeladas (campeon.bin tal cual). */
struct Stats {
  uint16_t album; // Huecos llenos (album::collected())
  uint16_t albumTotal;
  uint8_t specials; // Especiales de logro (sin las de reto)
  uint8_t specialsTotal;
  uint8_t stages; // Etapas de N3 superadas
  uint8_t stagesTotal;
  uint16_t played; // Penales (penalty_app::records())
  uint16_t won;
  uint8_t bestSaves;
  uint8_t bestStreak;
};

/** Lee campeon.bin. */
bool init();

/** Toma la foto y la guarda; false si no se pudo guardar. */
bool generate();

/** La foto, o nullptr si el evento no ha cerrado para este badge. */
const Stats *get();

/** Borra la foto (Borrar progreso): el gafete vuelve a ser el normal. */
bool clear();

/** Revisa la fecha de cierre. Registrar en el scheduler. */
void update();

} // namespace champion
