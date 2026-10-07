/**
 * @file usb_protocol.h
 * @brief Protocolo USB del badge (F2.9, §3.5 del plan): los comandos del
 * e-ink-Keychain con su mismo contrato, y la entrada serie de la consola.
 *
 * Modo USB (F2.10, D-06): Hardware CDC del ESP32-S3 (USB Serial/JTAG,
 * VID:PID 303A:1001, sin controlador en Windows 10+, macOS ni Linux). El
 * configurador web (F6.1) se hospeda en la web y habla con el badge por Web
 * Serial. TinyUSB CDC + MSC con la unidad BUGCON26 (configurador embebido,
 * patrón html_data.h del keychain) queda para la actualización post-evento:
 * pide USBMode=default en sketch.yaml y reemplazar hostConnected().
 *
 * Contrato (igual que el keychain): líneas ASCII terminadas en "\n" (se acepta
 * y se responde "\r\n"), **una respuesta por comando**, "OK ..." o
 * "ERR <motivo>"; payloads binarios de longitud fija. El host ignora las
 * líneas que no empiezan con OK/ERR (logs) y no manda otro comando hasta
 * recibir la respuesta. Tras abrir el puerto espera cfg::usb::
 * HOST_CONNECT_GUARD_MS (≥ 0.3 s): lo que llegue antes se descarta.
 *
 *   INFO             -> OK BB26 <fw> no=<dorsal> panel=<W>x<H> album=<k>/<N>
 *                       slots=<n> current=<slot|-1> used=<bits, slot 0 primero>
 *   UPLD <n> + B B   -> OK          guarda el slot n y lo muestra
 *   SHOW <n>         -> OK          muestra el slot n
 *   READ <n>         -> OK <B>\r\n + B bytes
 *   CLR              -> OK          pantalla en blanco (los slots no cambian)
 *   DBG              -> OK busy=<0|1> float=<0|1> postrst=<0|1> panel=<0|1>
 *
 *   Errores: ERR badcmd | badslot | empty | timeout | flash
 *
 * B = cfg::slots::BYTES (1 bpp, filas completas, MSB primero, 1 = blanco, del
 * tamaño de `panel`); el payload de UPLD debe llegar completo en
 * cfg::usb::PAYLOAD_TIMEOUT_MS. La imagen se muestra sin bloquear (apps/frame,
 * evento ImageShowRequested): el OK no espera al refresco y todavía no lleva
 * el "slow=<ms>" del keychain (TODO(panel), F2.1).
 *
 * Las líneas cuya primera palabra va toda en MAYÚSCULAS son del protocolo (las
 * que no existen responden ERR badcmd); las demás van a la consola de
 * bring-up (setConsole), que usa minúsculas. NICK, CARD, AVTR y ALBM llegan con
 * F5.7; TIME, FLAG y QA con sus fases: agregar un comando = una línea en
 * COMMANDS[].
 */
#pragma once

namespace usb_protocol {

/** Recibe cada línea que no es del protocolo, ya sin el fin de línea. */
using LineHandler = void (*)(char *line);
void setConsole(LineHandler handler);

/**
 * Hay un host con el puerto abierto (pide datos), no solo cable: sin VBUS en un
 * GPIO (H-3) es la forma de saber que hay USB (F4.6).
 */
bool hostConnected();

/** Lee el puerto serie y atiende un comando por vuelta. Registrar en el
 * scheduler. */
void update();

} // namespace usb_protocol
