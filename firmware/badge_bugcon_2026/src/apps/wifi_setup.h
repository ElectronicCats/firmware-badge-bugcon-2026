/**
 * @file wifi_setup.h
 * @brief Editar la estampa desde el teléfono: abre el Wi-Fi de
 * configuración (services/wifi_config) y muestra cómo unirse.
 *
 * Se abre desde Mi Estampa > Editar > "Desde el teléfono". Al entrar enciende
 * el AP; al salir (B, B sostenido o fin de la sesión) lo apaga.
 *
 *  - Título: el estado. "Escanea el QR" (sin teléfono), "Abre la página"
 *    (teléfono unido), "¡Guardada!" (estampa guardada, el radio se apaga a
 *    los SAVED_LINGER_MS).
 *  - QR: sin teléfono, el de unirse a la red
 *    (`WIFI:T:WPA;S:<ssid>;P:<contraseña>;;`, lo leen las cámaras de Android
 *    e iOS); con el teléfono unido, el de la página (`http://4.3.2.1/`), de
 *    respaldo: con el portal cautivo el teléfono la abre solo.
 *  - A la derecha, en texto: SSID, contraseña y "Quedan m:ss" (en pasos de
 *    cfg::wifi::COUNTDOWN_STEP_MS para no refrescar la e-paper cada
 *    segundo).
 *  - Al pie, con el teléfono unido: "Abre 4.3.2.1 en el navegador", para el
 *    teléfono que no abre la página solo.
 *
 * Al terminar la sesión: si se guardó, regresa al gafete (ya redibujado por
 * CardChanged); si se agotó el tiempo, a la pantalla anterior. Mientras el AP
 * está encendido no aplica el regreso al gafete por inactividad: el usuario
 * está en el teléfono, no en los botones.
 */
#pragma once

#include "../ui/app_manager.h"

namespace wifi_setup {
extern const app_manager::App APP;
} // namespace wifi_setup
