/**
 * @file usb_protocol.h
 * @brief Protocolo USB del badge: los comandos del
 * e-ink-Keychain con su mismo contrato, y la entrada serie de la consola.
 *
 * Modo USB: Hardware CDC del ESP32-S3 (USB Serial/JTAG,
 * VID:PID 303A:1001, sin controlador en Windows 10+, macOS ni Linux). El
 * configurador web (web/configurator, abierto desde file://) habla con el
 * badge por Web Serial. TinyUSB CDC + MSC con la unidad BUGCON26 (configurador
 * embebido, patrón html_data.h del keychain) queda como mejora futura: pide
 * USBMode=default en sketch.yaml y reemplazar hostConnected().
 *
 * Contrato (igual que el keychain): líneas ASCII terminadas en "\n" (se acepta
 * "\r\n" y se responde "\r\n"), **una respuesta por comando**, "OK ..." o
 * "ERR <motivo>"; payloads binarios de longitud fija justo después de la
 * línea. El host ignora las líneas que no empiezan con OK/ERR (logs) y no
 * manda otro comando hasta recibir la respuesta. Tras abrir el puerto espera
 * cfg::usb::HOST_CONNECT_GUARD_MS (≥ 0.3 s): lo que llegue antes se descarta.
 *
 *   INFO             -> OK BB26 <fw> no=<dorsal> panel=<W>x<H> album=<k>/<N>
 *                       slots=<n> current=<slot|-1> used=<bits, slot 0 primero>
 *                       home=<slot|-1>  (la imagen de inicio; -1 = el gafete)
 *   UPLD <n> + B B   -> OK          guarda el slot n y lo muestra
 *   SHOW <n>         -> OK          muestra el slot n
 *   READ <n>         -> OK <B>\r\n + B bytes
 *   DEL <n>          -> OK          deja el slot n vacío (si era el inicio,
 *                                   vuelve al gafete). ERR flash
 *   CLR              -> OK          pantalla en blanco (los slots no cambian)
 *   HOME <n>|OFF     -> OK          el slot n reemplaza al gafete en reposo
 *                                   (franja y pie encima); OFF = el gafete.
 *                                   ERR badslot | empty | flash
 *   DBG              -> OK busy=<0|1> float=<0|1> postrst=<0|1> panel=<0|1>
 *   NICK <texto>     -> OK          nickname (UTF-8; se recortan los espacios
 *                                   de los extremos y lo que pase de 16 B)
 *   CARD + 48 B      -> OK          campos editables de mi estampa
 *   AVTR + A B       -> OK          avatar
 *   AVRD             -> OK <A>\r\n + A bytes   el avatar guardado
 *                                   ERR empty (sin avatar) | flash
 *   ALBM             -> OK <bytes>\r\n + bytes   álbum con tokens
 *   ALAV             -> OK <bytes>\r\n + bytes   avatares recibidos por IR
 *   PWR              -> OK estado=<e> ACTIVO=<ms> REPOSO=<ms> SUENO=<ms>
 *                       USB=<ms> ligero=<n> dormido=<ms> profundo=<n>
 *                       completos=<n> parciales=<n> completo_ms=<ms>
 *                       completo_max_ms=<ms> parcial_ms=<ms>
 *                       parcial_max_ms=<ms> epd_timeouts=<n> ir=<n>
 *                       apps=<app>:<ms>,<app>:<ms>,...   energía
 *   FLAG <texto>     -> OK <etapa>  flag de un reto de N3: verificada
 *                                   por hash (services/challenge_engine);
 *                                   ERR wrong | locked (falta la etapa
 *                                   anterior) | flash (no se guardó)
 *   GOLAZO           -> OK          comando oculto de N2
 *                                   (services/secrets), como `golazo` en la
 *                                   consola; ERR flash si no se guardó
 *   SHARES           -> OK <n> <x>:<y hex>,<x>:<y hex>,...   tiros de N3:
 *                                   el mío primero, x en decimal;
 *                                   ERR locked sin la etapa 3 abierta
 *   TIME <s>         -> OK          fija el reloj: segundos desde 1970
 *                                   en hora local, no UTC (no hay zona
 *                                   horaria); ERR badtime si es antes de 2025
 *   LED <rrggbb>     -> OK          los 6 LEDs de ese color, en hex
 *                                   (notificador); 000000 los apaga; ERR
 *                                   badcolor
 *   CAMPEON          -> OK album=<k>/<N> especiales=<k>/<N> retos=<k>/<N>
 *                       penales=<ganados>/<jugados> atajadas=<n> racha=<n>
 *                       pantalla=<0|1>   estampa de campeón
 *                       (services/champion): toma la foto y deja el gafete
 *                       en la e-paper antes de responder (~2 s); pantalla=0
 *                       si no se pudo dibujar; ERR flash
 *   TOKENS <entrada> <salida> <caché_lect> <caché_escr> <total_7d> <meta>
 *          [<nombre>]
 *                    -> OK          tokens de IA de hoy (día local de la PC)
 *                                   y de 7 días para la vista Tokens del modo
 *                                   Escritorio; enteros
 *                                   decimales u64, un espacio entre ellos;
 *                                   meta = presupuesto diario (0 = sin meta).
 *                                   `nombre` (herramienta o modelo, hasta
 *                                   cfg::desk::TOKENS_NAME_MAX B, "Total" si
 *                                   falta) elige la página de ↑/↓: uno nuevo
 *                                   la agrega al final. Solo RAM, con la hora
 *                                   de llegada; no abre la app. ERR badtokens
 *                                   si falta un campo, un número no es un
 *                                   entero decimal, se desborda o el nombre
 *                                   es inválido (vacío, con espacios en las
 *                                   orillas o de más de TOKENS_NAME_MAX B);
 *                                   ERR full con TOKENS_PAGES páginas
 *
 *   Un 7.º campo no es un error: es el nombre de la página (todo lo que
 *   sigue al 6.º número, espacios incluidos: "Claude Code"). Sin él, la
 *   página se llama "Total".
 *
 *   Errores: ERR badcmd | badslot | empty | timeout | flash, y los de
 *   NICK/CARD: badnick | badver | badteam | badpos | badstats | badhandle
 *
 * B = cfg::slots::BYTES (1 bpp, filas completas, MSB primero, 1 = blanco, del
 * tamaño de `panel`); el payload de UPLD, CARD y AVTR debe llegar completo en
 * cfg::usb::PAYLOAD_TIMEOUT_MS. La imagen se muestra sin bloquear (apps/frame,
 * evento ImageShowRequested): el OK no espera al refresco. UPLD, SHOW y CLR
 * responden "OK slow=<ms>" (como el keychain) si el último refresco de la
 * e-paper pasó de cfg::bringup::EPD_REFRESH_MAX_MS: BUSY o RES# fallan.
 *
 * CARD: los bytes 0..47 de la estampa v1 (card::Card). Se toman
 * nickname (no vacío), team, position (índice o 0xFF = ninguna), stats (cada
 * una <= cfg::card::STAT_MAX, suma <= STAT_BUDGET) y handle (puede ir vacío);
 * version debe ser 1 y type, badge_no, rarity y flags se ignoran (los pone el
 * badge). Los textos van rellenos con NUL. El badge firma la estampa; con un
 * error no cambia nada.
 *
 * AVTR: A = cfg::card::AVATAR_BYTES, imagen de AVATAR_WIDTH x AVATAR_HEIGHT
 * en el formato de los slots.
 *
 * ALBM: cabecera de 80 B y luego una entrada de 80 B (album::Entry: estampa
 * firmada, token, orden, nonce) por estampa, en orden de llegada; todo en
 * little endian. Con K_master (o DEV_MASTER si provisioned = 0) se verifican
 * firmas y tokens: tools/verify_album.py. Sale de una vez (~40 ms lleno); si
 * el host deja de leer, se corta tras cfg::usb::SEND_STALL_MS.
 *
 *   0   "ALBM"        4 B
 *   4   formato       u8 = 1
 *   5   provisioned   u8 (0 = claves de desarrollo)
 *   6   mac           6 B, la MAC base con la que se derivó mi K_dev
 *   12  count         u16, entradas que siguen
 *   14  reservado     2 B en ceros
 *   16  mi estampa    64 B firmada; su badge_no es el receptor de los tokens
 *
 * ALAV: los avatares que recibió el badge por IR (services/album_avatars), en
 * little endian: "ALAV", formato u8 = 1, count u16 y count registros de
 * dorsal u16, crc u16 (ir_avatar::crcOf de la imagen) e imagen de
 * cfg::ir::AVATAR_BYTES (64x64, 1 bpp, filas completas, MSB primero, 1 =
 * blanco). Un registro con crc 0 no es un avatar (se dañó al leerlo) y se
 * ignora. El dorsal está en ALBM como asistente. Se lee de a cubeta (~0.3 s con
 * 400); mismo corte por cfg::usb::SEND_STALL_MS que ALBM.
 *
 * PWR: contadores desde el encendido o un reset; sobreviven al deep sleep
 * (cuyo tiempo cuenta como SUENO). <e> = ACTIVO | REPOSO | SUENO | USB (con
 * el puerto abierto, siempre USB). ligero/dormido = light sleeps y ms
 * dormido en ellos (dentro de REPOSO y SUENO); profundo = deep sleeps;
 * completos/parciales = refrescos de la e-paper; *_ms = duración del último
 * y la más larga de cada tipo, epd_timeouts = refrescos en que BUSY no bajó
 * (salud del panel, epaper::Stats); ir = transmisiones IR de
 * cualquier protocolo; apps = ms con cada app de APPS[] arriba (en ese orden;
 * incluye el light sleep, no el deep sleep). Con la corriente medida de cada
 * estado, refresco y app da el consumo.
 *
 * Las líneas cuya primera palabra va toda en MAYÚSCULAS son del protocolo (las
 * que no existen responden ERR badcmd); las demás van a la consola de
 * bring-up (setConsole), que usa minúsculas. Agregar un comando = una línea
 * en COMMANDS[].
 */
#pragma once

#include <stdint.h>
#include <time.h>

#include "../config/badge_config.h"
#include "token_store.h"

namespace usb_protocol {

/** Recibe cada línea que no es del protocolo, ya sin el fin de línea. */
using LineHandler = void (*)(char *line);
void setConsole(LineHandler handler);

/**
 * Hay un host con el puerto abierto (pide datos), no solo cable. El estado USB
 * de power también cuenta el bus vivo con el puerto cerrado.
 */
bool hostConnected();

/** Una página de `TOKENS`: lo último que llegó con ese nombre, para
 * la vista Tokens de apps/desk. El análisis de la línea vive en
 * services/token_store.h (lógica sin Arduino, probada en la PC). */
using Tokens = token_store::Page;
/** Páginas recibidas desde el arranque (0 = "Sin datos"), en orden de
 * llegada; `tokens(i)` con i < tokenPages(). */
uint8_t tokenPages();
const Tokens &tokens(uint8_t page);

/**
 * Cede el puerto a otro servicio (la sesión del visor SDR, sdr_host): mientras
 * `owned` update() no lee ni responde nada. Al devolverlo se descarta lo que
 * quedó a medias y lo pendiente del puerto. update() abre esa sesión solo al
 * recibir el `SYNC <nonce>` con que el visor web empieza.
 */
void claim(bool owned);

/** Lee el puerto serie y atiende un comando por vuelta. Registrar en el
 * scheduler. */
void update();

} // namespace usb_protocol
