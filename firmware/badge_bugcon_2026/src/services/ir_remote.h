/**
 * @file ir_remote.h
 * @brief Marcas y botones del control remoto universal (apps/remote).
 *
 * Cada marca es una categoría con los botones de BUTTON_NAMES (Encender,
 * Vol+, …); cada botón guarda una lectura IR propia en
 * `ir<marca>_<botón>.bin` (el protocolo, la dirección y el comando si se
 * reconoce, o los tiempos en crudo del sniffer), así que se graba, se repite
 * y se borra sin tocar los demás.
 *
 * Marcas: las fijas (PRESET_BRANDS, las de TV-Gone y las que más se venden en
 * México) y hasta cfg::remote::USER_BRANDS que agrega el usuario, con su
 * nombre en `remote.bin`. El número de una marca es fijo (es el nombre de sus
 * archivos): las fijas solo crecen al final y las propias ocupan un hueco
 * que se libera al borrarlas.
 *
 * Nunca se ocupa el último cfg::remote::FS_RESERVE_BYTES de LittleFS (lo
 * necesitan el álbum y la estampa). Lógica sin Arduino: la prueba de PC
 * (tools/test_ir_remote.py) la compila con un storage en memoria.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../config/badge_config.h"
#include "ir_protocol.h"

namespace ir_remote {

constexpr uint8_t PRESET_BRANDS = 12;
constexpr uint8_t BRANDS = PRESET_BRANDS + cfg::remote::USER_BRANDS;
constexpr uint8_t BUTTONS = 16;   // learned() es un uint16_t
constexpr size_t NAME_BYTES = 16; // Nombre de una marca propia (UTF-8)

/** Nombre de la marca; nullptr si es un hueco libre de marca propia. */
const char *brandName(uint8_t brand);

/** true si la agregó el usuario (se puede borrar). */
bool isUserBrand(uint8_t brand);

/** Nombre del botón (sin espacios: también sale en la consola). */
const char *buttonName(uint8_t button);

/**
 * Nombre del botón en un archivo `.ir` de Flipper Zero ("Power", "Vol_up"…):
 * el que `ir export` escribe y tools/ir_import.py entiende.
 */
const char *flipperName(uint8_t button);

/** Por qué addBrand() o renameBrand() no pudo (números negativos). */
enum NameError : int {
  NAME_EMPTY = -1,     // Vacío (o solo espacios) o de más de NAME_BYTES
  NAME_TAKEN = -2,     // Ya lo tiene otra marca: no se distinguirían
  NAME_FULL = -3,      // Ya hay cfg::remote::USER_BRANDS marcas propias
  NAME_NOT_SAVED = -4, // No se pudo escribir remote.bin (o es una fija)
};

/**
 * Agrega una marca propia con `name` (sin espacios de más). Devuelve su
 * número o un NameError.
 */
int addBrand(const char *name);

/**
 * Cambia el nombre de una marca propia (sus botones no cambian). Devuelve
 * `brand` o un NameError; su mismo nombre no cuenta como repetido.
 */
int renameBrand(uint8_t brand, const char *name);

/** Borra una marca propia con todos sus botones; false si es fija. */
bool removeBrand(uint8_t brand);

/**
 * Guarda la lectura de un botón (`n` tiempos, cfg::remote::MAX_DURATIONS
 * como máximo, impar: empieza y termina con marca) reemplazando la anterior.
 * Como Flipper Zero: si ir_protocol::decode() la reconoce, se guarda su
 * protocolo, dirección y comando; si no ("Otro"), los tiempos en crudo.
 * false si la marca no existe, no hay lugar (hasRoom) o no se pudo escribir.
 */
bool save(uint8_t brand, uint8_t button, const uint16_t *durations, size_t n);

/**
 * Guarda `m` como un botón reconocido (importar un `.ir`): false si la marca
 * o el botón no existen, `m` es "Otro" o una repetición, su dirección o su
 * comando no caben en los bits de su variante, no hay lugar o no se pudo
 * escribir.
 */
bool saveParsed(uint8_t brand, uint8_t button, const ir_protocol::Message &m);

/**
 * Tiempos para enviar el botón en `out` (cfg::remote::MAX_DURATIONS): los
 * crudos o, si se guardó reconocido, los de ir_protocol::encode() con ese
 * `toggle` (`*parsed` = true). 0 si está vacío o el archivo no es válido
 * (otra versión o tamaño, protocolo desconocido, dirección o comando que no
 * caben, un tiempo en 0): la app lo muestra "(dañado)" si learned() lo
 * cuenta. La portadora es la de ir_protocol::decode() de los tiempos, siempre
 * dentro de cfg::ir::CARRIER_MIN_HZ…MAX_HZ.
 */
size_t load(uint8_t brand, uint8_t button, uint16_t *out, bool toggle = false,
            bool *parsed = nullptr);

/**
 * Escribe un botón con cualquier versión y contenido, sin validar nada: solo
 * para probar cómo se comporta un archivo dañado (consola `ir remote put`).
 */
bool putRaw(uint8_t brand, uint8_t button, uint16_t version, const void *data,
            size_t n);

/** Borra la lectura de un botón (true si ya no existe). */
bool erase(uint8_t brand, uint8_t button);

/**
 * Botones aprendidos de cada marca (bit b = botón b) en `masks[BRANDS]`, con
 * una sola lectura del directorio.
 */
void learned(uint16_t masks[BRANDS]);

/** Hay lugar para un botón más sin tocar la reserva. */
bool hasRoom();

/** Borra marcas propias y botones aprendidos ("Borrar datos" de Ajustes). */
bool reset();

} // namespace ir_remote
