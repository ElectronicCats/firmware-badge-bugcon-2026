/**
 * @file card_face.h
 * @brief Cara de una estampa: lo que comparten el detalle del álbum (F5.3) y
 * la app Mi Estampa (F5.4).
 *
 * De arriba abajo: el nickname con la fuente más grande que quepa (con el
 * avatar a su izquierda si se da), la posición con la rareza y al pie las
 * estadísticas (en las especiales, su descripción). Todo sale del área, como
 * el resto del tema. El título lo pone cada app.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../gfx/framebuffer.h"
#include "../services/card.h"
#include "app_manager.h"

namespace card_face {

/**
 * Dibuja la estampa `c` en `area`. `avatar` (cfg::card::AVATAR_BYTES en el
 * formato de los slots, 1 = blanco) va a la izquierda del nickname, reducido
 * si no cabe 1:1; nullptr = sin avatar (las del álbum: no viaja por IR).
 */
void draw(gfx::Framebuffer &fb, const app_manager::Area &area,
          const card::Card &c, const uint8_t *avatar = nullptr);

/**
 * Avatar en un cuadro de side×side con la esquina en (x, y): 1:1 si cabe; si
 * no, reducido (cada píxel es negro si lo es la mayoría de los que cubre).
 */
void drawAvatar(gfx::Framebuffer &fb, int16_t x, int16_t y, int16_t side,
                const uint8_t *avatar);

/**
 * Estadísticas en un renglón en `out`: la primera combinación de fuente y
 * formato ("ATK 50 DEF 40 HAX 70 SUE 30" o compacto "ATK50 DEF40...") en la
 * que caben en maxW con dos cifras, así todas las estampas se ven igual.
 * Devuelve la fuente con la que se dibuja.
 */
const gfx::Font &statsLine(const uint8_t *stats, int16_t maxW, char *out,
                           size_t size);

} // namespace card_face
