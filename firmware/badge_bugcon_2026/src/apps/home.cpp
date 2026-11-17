/**
 * @file home.cpp
 * @brief Gafete: la pantalla de reposo.
 *
 * De arriba abajo:
 *  - franja negra con la selección ("Copa BugCon 2026" si no hay);
 *  - mi estampa completa (ui/card_face, como en Mi Estampa): el avatar y el
 *    nickname, la posición con la rareza y las estadísticas. El nickname no
 *    baja de NICK_FONT: si no cabe junto al avatar, el avatar se achica o
 *    se omite;
 *  - al pie, "A: menú" al centro y el dorsal a la derecha (si hay).
 * Tras el cierre del evento (services/champion) es la estampa de
 * campeón: la copa arriba, el nickname y las estadísticas congeladas sobre
 * el pie (en lugar de las de la estampa).
 *
 * Con una imagen de inicio (services/slots::active: la fijan ←/→ aquí,
 * Ajustes y el comando HOME) la imagen ocupa todo el panel y solo quedan
 * encima la franja y el pie; la estampa de campeón la reemplaza.
 *
 * ←/→ pasan entre la plantilla (el gafete) y los slots llenos
 * (slots::next) y lo dejan como inicio, así sigue ahí al despertar. Si hay
 * algún slot lleno, el pie dice a la izquierda cuál se ve ("<Plantilla>",
 * "<Slot 2>"); sin ninguno no hay a dónde ir: ←/→ abren un aviso que lo
 * explica y dice cómo subir una imagen. ↑/↓
 * abren las luces de N1 (la porra).
 *
 * Todo sale del área, así que sirve con el panel acostado o de pie. Sin barra
 * de estado ni animaciones: es la imagen que se queda en la e-paper al dormir o
 * apagar, y no debe mostrar nada que caduque (hora, batería). Los datos vienen
 * de services/card.
 */
#include "home.h"

#include <Arduino.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../peripherals/buttons.h"
#include "../services/card.h"
#include "../services/champion.h"
#include "../services/slots.h"
#include "../services/villa_tour.h"
#include "../ui/card_face.h"
#include "../ui/theme.h"
#include "card.h"
#include "frame.h"
#include "ir_share.h"

namespace home {
namespace {

using app_manager::Area;
using gfx::Color;

constexpr const char *EVENT = "Copa BugCon 2026";
// Siempre al pie: sin la tarjeta, nada más dice que A abre el menú.
constexpr const char *MENU_HINT = "A: menú";
// Badge maestro de villa: siempre escuchando, no hay nada que intercambiar a
// mano.
constexpr const char *MASTER_HINT = "Maestro";
// Lo que se ve, en el pie, si hay slots llenos: el mismo nombre y número
// que en el configurador.
constexpr const char *TEMPLATE = "Plantilla";
constexpr int16_t MARGIN = 2; // A los lados del texto
// El nickname más chico del gafete: lo que importa es leer el nombre de lejos.
// Con 16 caracteres mide 192 px, así que cabe en el panel de 200.
const gfx::Font &NICK_FONT = gfx::FONT_12X24B;

// Estampa de campeón: copa y renglones de estadísticas pegados al
// pie. Achica [top, bottom) al hueco que queda para el nickname.
void drawChampion(gfx::Framebuffer &fb, const Area &area, int16_t &top,
                  int16_t &bottom, const champion::Stats &s) {
  constexpr int ROWS = 5;
  const char *labels[ROWS] = {"Álbum", "Especiales", "Retos", "Penales",
                              "Atajadas"};
  char values[ROWS][12];
  snprintf(values[0], sizeof(values[0]), "%u/%u", s.album, s.albumTotal);
  snprintf(values[1], sizeof(values[1]), "%u/%u", s.specials, s.specialsTotal);
  snprintf(values[2], sizeof(values[2]), "%u/%u", s.stages, s.stagesTotal);
  snprintf(values[3], sizeof(values[3]), "%u de %u", s.won, s.played);
  snprintf(values[4], sizeof(values[4]), "%u", s.bestSaves);
  const gfx::Font &font = gfx::FONT_8X16B;
  const int16_t row = font.lineHeight + 1;
  bottom -= ROWS * row + 2;
  fb.drawHLine(area.x, bottom, area.w, Color::Black);
  for (int i = 0; i < ROWS; ++i) {
    const int16_t y = bottom + 2 + i * row;
    fb.drawText(area.x + MARGIN, y, labels[i], font, Color::Black);
    const int16_t w = gfx::Framebuffer::textWidth(values[i], font);
    fb.drawText(area.x + area.w - MARGIN - w, y, values[i], font, Color::Black);
  }
  // Copa y "Campeón" arriba.
  constexpr int16_t SCALE = 2;
  const int16_t size = theme::ICON_SIZE * SCALE;
  theme::drawIcon(fb, area.x + MARGIN, top + 2, theme::ICON_TROPHY, SCALE,
                  Color::Black);
  const gfx::Font &title = gfx::FONT_12X24B;
  fb.drawText(area.x + 2 * MARGIN + size + 4,
              top + 2 + (size - title.lineHeight) / 2, "Campeón", title,
              Color::Black);
  top += size + 4;
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  const card::Card &mine = card::get();
  const gfx::Font &font = theme::FONT;
  const int16_t bar = cfg::ui::BAR_HEIGHT;

  // Imagen de inicio (slot elegido en Ajustes o con HOME): ocupa todo el
  // panel y la franja y el pie van encima. La estampa de campeón gana; si el
  // slot no se puede leer, se dibuja el gafete.
  const champion::Stats *final = champion::get();
  const uint8_t homeSlot = final == nullptr ? slots::active() : slots::NONE;
  const bool picture =
      homeSlot != slots::NONE && frame::drawSlot(fb, area, homeSlot);

  // Selección: franja negra arriba, como el frente de la playera.
  const bool master = villa_tour::isMaster(mine.badgeNo);
  const char *team =
      card::teamName(master ? villa_tour::villaOf(mine.badgeNo) : mine.team);
  fb.fillRect(area.x, area.y, area.w, bar, Color::Black);
  theme::drawCentered(fb, area, area.y + 1, team != nullptr ? team : EVENT,
                      Color::White);

  // Pie: cómo abrir el menú y dorsal (la posición va en la estampa).
  int16_t bottom = area.y + area.h - bar;
  if (picture) {
    fb.fillRect(area.x, bottom, area.w, bar, Color::White); // Fondo del texto
  }
  fb.drawHLine(area.x, bottom + 1, area.w, Color::Black);
  const char *hint = master ? MASTER_HINT : MENU_HINT;
  theme::drawCentered(fb, area, bottom + 2, hint);
  if (final == nullptr && slots::next(slots::NONE, 1) != slots::NONE) {
    char item[16];
    if (picture) {
      snprintf(item, sizeof(item), "<Slot %u>", homeSlot);
    } else {
      snprintf(item, sizeof(item), "<%s>", TEMPLATE);
    }
    theme::clip(item, sizeof(item),
                (area.w - gfx::Framebuffer::textWidth(hint, font)) / 2 -
                    2 * MARGIN,
                font);
    fb.drawText(area.x + MARGIN, bottom + 2, item, font, Color::Black);
  }
  if (mine.badgeNo != 0) {
    char number[8];
    snprintf(number, sizeof(number), "#%u", mine.badgeNo);
    const int16_t width = gfx::Framebuffer::textWidth(number, font);
    fb.drawText(area.x + area.w - MARGIN - width, bottom + 2, number, font,
                Color::Black);
  }

  int16_t top = area.y + bar;
  if (picture) {
    return;
  }
  if (final == nullptr) {
    card_face::draw(fb,
                    {area.x, top, area.w, static_cast<int16_t>(bottom - top)},
                    mine, card_app::avatar(), NICK_FONT);
    return;
  }
  drawChampion(fb, area, top, bottom, *final);
  char nick[card::NICK_BYTES + 1];
  card::nickname(nick, sizeof(nick));
  theme::drawBigText(fb,
                     {static_cast<int16_t>(area.x + MARGIN), top,
                      static_cast<int16_t>(area.w - 2 * MARGIN),
                      static_cast<int16_t>(bottom - top)},
                     nick);
}

// ←/→ sin ningún slot lleno: dice para qué sirven y cómo llenar uno. B regresa.
void drawNoSlots(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Imágenes de inicio");
  body = theme::drawSoftkeys(fb, body, nullptr, "Atrás");
  fb.drawText(body.x + 2, body.y + theme::FONT.lineHeight / 2,
              "Izquierda/Derecha cambian\n"
              "entre tu gafete y las\n"
              "imágenes de los slots.\n\n"
              "Aún no hay ninguna.\n"
              "Súbelas desde el configurador\n"
              "(Pantalla completa).",
              theme::FONT, Color::Black);
}

const app_manager::App NO_SLOTS = {"noslots", true,        nullptr, nullptr,
                                   nullptr,   drawNoSlots, nullptr};

// A abre el menú al SOLTARLO: así A+B (en cualquier orden) es el modo rápido
// de intercambio por IR sin abrir antes el menú. El LED de A responde
// al presionar (app_manager), así que no se siente más lento.
bool menuArmed = false;

bool onEvent(const Event &event) {
  using buttons::Id;
  const bool isA = event.source == static_cast<uint8_t>(Id::A);
  const bool isB = event.source == static_cast<uint8_t>(Id::B);
  if (event.type == EventType::ButtonPressed && (isA || isB) &&
      app_manager::isHeld(isA ? Id::B : Id::A)) {
    menuArmed = false;
    return card_app::exchange(ir_share::SEND);
  }
  if (event.type == EventType::ButtonPressed && isA) {
    menuArmed = true;
    return true;
  }
  if (event.type == EventType::ButtonReleased && isA && menuArmed) {
    menuArmed = false;
    return app_manager::open("menu");
  }
  // ←/→: la plantilla y los slots llenos. Con todos vacíos no hay a dónde
  // ir: se explica en pantalla. Con la estampa de campeón no hay nada que
  // cambiar: abren las luces como ↑/↓.
  const bool left = event.source == static_cast<uint8_t>(Id::Left);
  if (event.type == EventType::ButtonPressed &&
      (left || event.source == static_cast<uint8_t>(Id::Right)) &&
      champion::get() == nullptr) {
    const uint8_t from = slots::active();
    const uint8_t to = slots::next(from, left ? -1 : 1);
    if (slots::next(slots::NONE, 1) == slots::NONE) {
      return app_manager::push(NO_SLOTS);
    }
    if (to != from && slots::setHome(to)) {
      app_manager::invalidate(true); // Otra imagen: sin fantasmas
    }
    return true;
  }
  // ↑/↓ abren las luces de N1 (la porra).
  if (event.type == EventType::ButtonPressed &&
      event.source <= static_cast<uint8_t>(Id::Right)) {
    return app_manager::open("luces");
  }
  return false;
}

} // namespace

const app_manager::App APP = {"home",  false, nullptr, nullptr,
                              onEvent, draw,  nullptr};

} // namespace home
