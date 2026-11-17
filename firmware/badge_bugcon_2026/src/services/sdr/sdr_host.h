// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file sdr_host.h
 * @brief El badge como receptor del visor web ESPARGOS por el CDC del USB.
 *
 * Una sesión habla el protocolo de ráfagas (esdr_burst_proto.h) sobre el mismo
 * puerto de usb_protocol y la consola. Mientras dura, el puerto es del visor:
 * usb_protocol no lo lee (usb_protocol::claim) y la sesión corre en su propia
 * tarea, así el loop, los botones y la e-paper siguen vivos.
 *
 * Se abre de tres formas: el visor manda su primer `SYNC` (usb_protocol lo
 * reconoce y lo pasa como `firstLine`, para contestarlo antes de que el visor
 * reinicie el badge por DTR), la app SDR (mantener A) o la consola (`sdr
 * host`).
 *
 * Termina con RELEASE o MININO del visor, `end()`, un minuto sin líneas
 * (cfg::sdr::HOST_IDLE_MS), el receptor apagado (`sdr off`, sin USB) o un
 * visor que dejó de leer. Después la consola y usb_protocol siguen sin reset.
 */
#pragma once

#include "../../config/badge_config.h"

namespace sdr_host {

/** Enciende el receptor si hace falta y abre la sesión; `firstLine` (sin fin
 * de línea) es el comando que ya llegó y la sesión contesta primero. false si
 * ya hay una o el receptor no sube (sin USB, AP encendido, Wi-Fi). */
bool begin(const char *firstLine = nullptr);

/** Pide cerrar la sesión; la tarea termina sola en unos milisegundos. */
void end();

bool active();

} // namespace sdr_host
