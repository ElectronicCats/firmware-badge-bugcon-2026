/**
 * @file card.h
 * @brief App Mi Estampa: ver y editar mi estampa en el badge.
 *
 *  - Vista ("card", "Mi Estampa" en el menú): el título con el dorsal y la
 *    villa y la cara de la estampa (ui/card_face) con el avatar que subió
 *    AVTR a la izquierda del nickname. A = Editar. El avatar se lee de
 *    LittleFS (≈ 9 ms) al abrir la vista y cuando cambia mi estampa, no en
 *    cada dibujo.
 *  - Editar: Nickname, Villa, Posición, Estadísticas y "Desde el
 *    teléfono" (abre apps/wifi_setup: el Wi-Fi del badge y la página
 *    para editar los mismos campos en el teléfono).
 *  - Nickname: teclado en pantalla con el D-pad. El texto va en el título;
 *    tres renglones de 10 caracteres (letras con ñ, o cifras, acentos y
 *    signos) y uno de acciones: Aa (mayúsculas), 123/abc (página), espacio,
 *    « (borrar; sostener A sobre él borra todo) y OK (guardar). Las flechas
 *    dan la vuelta. No deja pasar de card::NICK_BYTES (UTF-8).
 *  - Villa / Posición: lista del catálogo y "Ninguna"; "*" marca la
 *    actual. A guarda.
 *  - Estadísticas: Ataque, Defensa, Hack y Suerte con su barra y los puntos
 *    libres en el título. Arriba/abajo eligen, izquierda/derecha -/+1
 *    (sostenidas -/+10). Cada una va de 0 a cfg::card::STAT_MAX y entre
 *    todas a lo más STAT_BUDGET (el mismo presupuesto que valida CARD). A
 *    guarda.
 *
 *  - Invitación (invite()): "¿Personalizas tu estampa?" con la estampa como
 *    la verán los demás; A = "Sí" abre Editar, B = "Después". La abre el
 *    aviso de Debut al cerrarse (apps/album): una vez por álbum, solo si el
 *    nickname sigue siendo el de omisión.
 *  - Recordatorio (exchange()): antes de intercambiar por IR, una vez por
 *    encendido y solo con el nickname de omisión, "¿Ponerle tu nombre?" con
 *    la estampa; A = "Editar", B = "Seguir" (abre el intercambio).
 *
 * En todas, B regresa sin guardar. Lo que no se puede (letra de más, sin
 * puntos, nickname vacío) lo dicen los LEDs (led_fx Error). Los cambios
 * pasan por services/card (setNickname, setTeam, setPosition, setFields), que
 * valida, firma y guarda; la UI se redibuja con CardChanged.
 *
 * Los tamaños salen del área: las teclas A/B al pie se omiten si no caben
 * con el teclado o las estadísticas (en el panel de 200×200, sí caben). Nada se
 * anima: cada cambio es un refresco de la e-paper.
 */
#pragma once

#include "../ui/app_manager.h"

namespace card_app {

extern const app_manager::App APP;

/** Invitación del primer uso, si el nickname es el de omisión. */
void invite();

/**
 * Abre `app` (Enviar o Recibir por IR). Antes, una vez por encendido, el
 * recordatorio si el nickname es el de omisión; "Seguir" abre `app`.
 */
bool exchange(const app_manager::App &app);

/**
 * Mi avatar (el que subió AVTR) para card_face::draw, o nullptr si no hay.
 * Se lee de LittleFS solo la primera vez y tras un CardChanged.
 */
const uint8_t *avatar();

/** Se suscribe a CardChanged: la vista vuelve a leer el avatar. */
bool init();

} // namespace card_app
