/**
 * @file tvgone.h
 * @brief TV-Gone: manda los códigos de apagado de services/ir_codes.
 *
 * Se abre desde Infrarrojo > TV-Gone.
 *  - La primera vez, el aviso de uso responsable; A = "Acepto" (queda en
 *    tvgone.bin y no vuelve a salir hasta "Borrar datos" en Ajustes).
 *  - Pantalla de inicio: "Apunta la punta de arriba a la TV, de cerca" (el LED IR va a ~6 mA) y la
 *    región con ←/→ (América, Europa o Todas; se guarda). A = iniciar.
 *  - Secuencia: cada código de la región con ir_link::sendCode() y
 *    cfg::tvgone::CODE_GAP_MS de silencio entre uno y otro; progreso en los
 *    LEDs (led_fx::meter) y en la e-paper (código n de m y la marca). B
 *    cancela: sale de la app y no manda el siguiente. Si el IR está ocupado
 *    (un intercambio BugBeam), espera a que se libere.
 *  - Al terminar, "Listo" con el tiempo; A repite.
 *
 * No pide power::holdAwake(): la secuencia (~3 s) cabe de sobra en los
 * cfg::power::ACTIVE_MS que siguen al botón que la inicia. Log `tvgone …`
 * por cada código, para las pruebas por la consola.
 */
#pragma once

#include "../ui/app_manager.h"

namespace tvgone {

extern const app_manager::App APP;

/** Borra tvgone.bin: el aviso vuelve a salir y la región regresa a América
 * ("Borrar datos" de Ajustes). */
bool reset();

} // namespace tvgone
