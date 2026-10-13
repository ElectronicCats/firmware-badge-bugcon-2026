/**
 * @file wifi_config.h
 * @brief Configuración de la estampa por el Wi-Fi propio del badge (F6.11,
 * D-16, §3.6 del plan): SoftAP y servidor HTTP solo bajo demanda.
 *
 * start() levanta un AP WPA2 (SSID con el dorsal, contraseña al azar por
 * sesión, un cliente; cfg::wifi) y un servidor HTTP mínimo (esp_http_server
 * del core, D-17). El radio se apaga y se libera (esp_wifi_stop/deinit) con
 * stop(), SAVED_LINGER_MS después de guardar la estampa o tras
 * IDLE_TIMEOUT_MS sin peticiones. Nunca hay modo estación. Quien lo abre y
 * muestra la red (QR, texto, tiempo restante) es la app de F6.13.
 *
 * Rutas (en cfg::wifi::ADDRESS = 4.3.2.1, puerto 80); solo la estampa, nunca
 * K_dev, la identidad, el álbum ni la consola (§3.3):
 *
 *   GET  /       -> la página del teléfono (wifi_page.h, gzip; F6.12)
 *   GET  /card   -> 64 B: mi estampa firmada (card::Card, little endian)
 *   POST /card   -> cuerpo de 48 B, los bytes 0..47 de la estampa, como el
 *                   comando USB CARD (card::setFields). Responde "OK" (200)
 *                   o "ERR <motivo>" (400) con los motivos de CARD
 *                   (card::editReason) o "badsize" si el cuerpo no mide 48 B.
 *   "ERR busy" (503): el loop no atendió la petición en JOB_TIMEOUT_MS.
 *   Cualquier otra ruta -> 302 a http://4.3.2.1/ (portal cautivo).
 *
 * Portal cautivo (D-17, D-18): un DNS en el puerto 53 (captive_dns.h)
 * resuelve todo nombre a la IP del AP; las sondas de conectividad del
 * teléfono reciben la redirección y el sistema abre la página solo, sin que
 * el usuario escriba la IP. El QR y el texto de la URL quedan de respaldo.
 *
 * El avatar por Wi-Fi depende de D-20 (sería otra ruta a card::setAvatar).
 *
 * El servidor corre en su propia tarea y card no es thread-safe: cada
 * petición deja su trabajo a update(), que lo hace en el loop.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace wifi_config {

/** Va en MODULES[]; no enciende el radio. */
bool init();

/** Enciende el AP y el servidor; false (y el radio apagado) si falla. */
bool start();

/** Apaga el servidor y el radio y libera su memoria. */
void stop();

bool active();

// Datos de la sesión en curso (vacíos sin AP), para el QR y el texto de F6.13.
const char *ssid();
const char *password();
uint8_t clients();      // Teléfonos unidos
uint32_t remainingMs(); // Hasta el apagado por inactividad o tras guardar
uint32_t saves();       // Estampas guardadas por Wi-Fi en esta sesión

/** Atiende las peticiones y los tiempos límite. Registrar en el scheduler. */
void update();

} // namespace wifi_config
