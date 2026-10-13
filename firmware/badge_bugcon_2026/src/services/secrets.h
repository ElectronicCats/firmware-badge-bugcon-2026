/**
 * @file secrets.h
 * @brief Secretos de N2, "curiosos" (F9.3): cada uno pega su estampa
 * especial con specials::award() (aviso "¡Estampa especial!" en apps/album).
 *
 * 1. Código Konami: ↑↑↓↓←→←→BA en cualquier pantalla (specials::Id::Konami).
 *    Los botones siguen haciendo lo de siempre en la app de arriba.
 * 2. Comando oculto de la consola serie: `golazo` (sin importar mayúsculas;
 *    también `GOLAZO` del protocolo USB). No sale en `help`; la consola
 *    saluda con un banner al abrir el puerto (apps/bringup).
 *    specials::Id::HiddenCommand.
 * 3. Badge de cabeza (cfg::secrets, sostenido UPSIDE_CONFIRM_MS): los LEDs
 *    dicen "GOLAZO" en Morse, que es el comando oculto. Mirarlo completo de
 *    cabeza da specials::Id::Morse; al enderezarlo se apaga, y para verlo
 *    otra vez hay que voltearlo de nuevo (no se repite solo: un badge que
 *    queda de cabeza no gasta las pilas).
 *
 * El código es público (GPL-3.0, D-22): N2 es para curiosos, leer el fuente
 * también es descubrirlo. Las estampas se firman con mi K_dev (F5.5), así
 * que solo valen en mi álbum.
 */
#pragma once

#include "album.h"

namespace secrets {

/** Se suscribe a los botones (Konami). */
bool init();

/** Lee el acelerómetro (de cabeza → Morse). Registrar en el scheduler con
 * cfg::secrets::POLL_PERIOD_MS. */
void update();

/** El comando oculto: pega su estampa. */
album::Result hiddenCommand();

} // namespace secrets
