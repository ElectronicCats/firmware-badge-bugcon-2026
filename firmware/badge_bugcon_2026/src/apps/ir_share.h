/**
 * @file ir_share.h
 * @brief Apps del intercambio de estampas por IR (F3.5), al estilo de los
 * Sony Ericsson (Conectividad › Infrarrojo):
 *
 *  - MENU ("ir"): Enviar mi estampa · Recibir · Activar/Desactivar puerto.
 *  - SEND ("irxchg"): "Buscando…" con el radar de LEDs hasta que otro badge
 *    conteste; B cancela. También la abre el gafete con A+B (modo rápido): si
 *    los dos badges lo hacen a la vez, ir_session decide quién contesta.
 *  - RECEIVE ("irrecv"): activa el puerto (10 min) y espera. Al salir el
 *    puerto sigue activo en segundo plano (icono "IR" en la barra de estado).
 *  - Resultado: el sobre abierto con "¡Nueva! x/N" o "Repetida x/N" (según
 *    services/album; "Estampa recibida" si no se pudo pegar), el nickname y
 *    la selección del otro, y el gol en los LEDs. Aparece sobre cualquier
 *    pantalla si el intercambio llega con el puerto activo en segundo plano.
 *
 * La lógica del enlace vive en services/ir_link; aquí solo se dibuja y se
 * reacciona a EventType::IrLinkChanged. services/album guarda la estampa
 * recibida (F5.2).
 */
#pragma once

#include "../ui/app_manager.h"

namespace ir_share {

/** Se suscribe a IrLinkChanged (icono, LEDs y pantalla de resultado). */
bool init();

extern const app_manager::App MENU;
extern const app_manager::App SEND;
extern const app_manager::App RECEIVE;

} // namespace ir_share
