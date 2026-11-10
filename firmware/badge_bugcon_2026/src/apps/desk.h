/**
 * @file desk.h
 * @brief Modo Escritorio (post-evento): el badge conectado por USB en
 * el escritorio. Menú > Herramientas.
 *
 * Cuatro vistas (cinco con BADGE_SDR), Izquierda/Derecha cambian de una a
 * otra (con un refresco completo):
 *  - Reloj: la hora en grande y la fecha (app_manager::localTime(), se fija
 *    con `TIME` por USB: `tools/badge_usb.py time`); cambia cada minuto.
 *  - Marco: un slot de imagen a pantalla completa (services/slots, apps/frame,
 *    patrón del keychain); Arriba/Abajo pasan a la siguiente imagen. Al
 *    entrar, "Luz"/"Salir" tapan el pie de la imagen hasta el siguiente
 *    botón, para que se vea cómo salir. Un UPLD
 *    o SHOW por USB con el escritorio abierto cae aquí, no en apps/frame.
 *  - Temporizador: cuenta regresiva de cfg::desk::TIMER_MIN minutos
 *    (Arriba/Abajo la cambian, A inicia o para); los LEDs bajan como un
 *    medidor y al terminar hacen la ola hasta que se presiona un botón.
 *  - Tokens: los tokens de IA de hoy que manda la PC con `TOKENS`
 *    (usb_protocol::tokens(); tools/ai_tokens.py), una página por
 *    herramienta o modelo (Arriba/Abajo las recorren), en grande, más
 *    entrada, salida, caché y 7 días; "Sin datos" hasta el primero y "Sin
 *    actualizar" tras cfg::desk::TOKENS_STALE_MIN. Se redibuja como mucho
 *    cada cfg::desk::TOKENS_REDRAW_MS. Con meta y USB, los LEDs son el
 *    medidor hoy/meta de la página (los 6 en rojo al llegar); A lo prende y
 *    apaga.
 *  - SDR (solo con BADGE_SDR): tarjeta de entrada; con USB, A abre la app
 *    sdr (apps/sdr) y B en ella regresa a esta vista. Sin USB dice por qué
 *    no abre.
 *
 * LEDs: A en el reloj y el marco cambia la luz ambiental (apagada, cálida,
 * blanca, ola); el comando USB `LED <rrggbb>` los usa de notificador desde la
 * PC. Al salir del escritorio se apagan.
 *
 * Con USB (estado USB de services/power) o con el temporizador en marcha la
 * app no regresa al gafete por cfg::ui::IDLE_ROOT_MS (un temporizador que se
 * cancela solo no sirve; con pilas el medidor de LEDs no deja dormir). Si
 * no, con pilas se comporta como cualquier app (al minuto sin botones vuelve
 * al gafete y el badge puede dormir): el reloj cada minuto y los LEDs no caben
 * en el presupuesto de las AAA.
 */
#pragma once

#include "../ui/app_manager.h"

namespace desk {

extern const app_manager::App APP;

/** Se suscribe a ImageShowRequested (UPLD/SHOW con el escritorio arriba). */
bool init();

} // namespace desk
