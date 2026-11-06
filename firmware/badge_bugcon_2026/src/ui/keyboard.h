/**
 * @file keyboard.h
 * @brief Teclado en pantalla con el D-pad: nickname de Mi Estampa y nombre de
 * una marca del control remoto.
 *
 * Tres renglones de letras (Latin-1, lo que cubren las fuentes) y uno de
 * acciones (Aa, 123, espacio, borrar, OK); el texto va en el título con "_"
 * de cursor. Sostener « borra todo; B cancela sin guardar.
 */
#pragma once

#include <stddef.h>

#include "app_manager.h"

namespace keyboard {

constexpr size_t MAX_BYTES = 16; // UTF-8, como el nickname de la estampa

/**
 * Abre el teclado con `initial` (se corta a MAX_BYTES). OK llama a
 * `save(texto)`: nullptr cierra el teclado; un texto lo deja abierto con ese
 * motivo encima de las teclas y el error en los LEDs (vacío, repetido, no se
 * pudo guardar).
 */
void open(const char *initial, const char *(*save)(const char *text));

} // namespace keyboard
