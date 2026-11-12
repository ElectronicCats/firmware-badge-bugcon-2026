/**
 * @file slots.h
 * @brief Slots de imagen del gafete/marco (patrón del keychain).
 *
 * cfg::slots::COUNT imágenes de cfg::slots::BYTES en el formato del keychain
 * y de la e-paper: 1 bpp, filas completas, MSB primero, 1 = blanco, del tamaño
 * de la pantalla tal como la ve la UI. Se guardan tal como llegaron
 * ("slotN.bin", registro atómico de services/storage): la rotación al panel
 * solo se aplica al dibujar. Las suben y leen los comandos USB UPLD y READ, y
 * apps/frame las muestra; el modo Escritorio las usa en su vista Marco.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace slots {

constexpr uint8_t NONE = 0xFF; // Ningún slot (pantalla en blanco, CLR)

/** Guarda la imagen `n` (cfg::slots::BYTES). */
bool save(uint8_t n, const uint8_t *image);

/**
 * Lee la imagen `n` en `image` (cfg::slots::BYTES). false si no existe, está
 * dañada o es de otro tamaño (se guardó con otro panel).
 */
bool load(uint8_t n, uint8_t *image);

bool exists(uint8_t n);

/** Slot en pantalla (lo fija apps/frame); NONE si no se muestra ninguno. */
uint8_t shown();
void setShown(uint8_t n);

/**
 * Slot que reemplaza al gafete en la pantalla de reposo ("home.bin", 1 byte);
 * NONE = el gafete (valor de fábrica). Lo fijan el comando HOME y Ajustes.
 */
uint8_t home();
bool setHome(uint8_t n);

} // namespace slots
