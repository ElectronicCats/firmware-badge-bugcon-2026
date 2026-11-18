/**
 * @file album.cpp
 * @brief Portada, páginas y detalle del álbum.
 */
#include "album.h"

#include <Arduino.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../peripherals/buttons.h"
#include "../services/album.h"
#include "../services/album_avatars.h"
#include "../services/card.h"
#include "../services/specials.h"
#include "../services/villa_tour.h"
#include "../ui/card_face.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "card.h"
#include "ir_share.h"

namespace album_app {
namespace {

using app_manager::Area;
using buttons::Id;
using gfx::Color;

// Huecos de la cuadrícula. Grandes (número y nickname) si caben al menos 2×2;
// si no, chicos (solo el número).
constexpr int16_t SMALL_W = 30;
constexpr int16_t SMALL_H = 16;
constexpr int16_t LARGE_W = 48;
constexpr int16_t LARGE_H = 26;

bool isPress(const Event &event, Id id) {
  return event.type == EventType::ButtonPressed &&
         event.source == static_cast<uint8_t>(id);
}

bool isLongPress(const Event &event, Id id) {
  return event.type == EventType::ButtonLongPress &&
         event.source == static_cast<uint8_t>(id);
}

void nickname(const card::Card &c, char *out, size_t size) {
  const size_t copied = min(strnlen(c.nickname, card::NICK_BYTES), size - 1);
  memcpy(out, c.nickname, copied);
  out[copied] = '\0';
}

// --- Secciones ---------------------------------------------------------------
enum class Kind : uint8_t { Last, All, Team, Special, Villas };

struct Section {
  Kind kind;
  uint8_t team; // Kind::Team; card::NONE = sin villa
};

bool hasNoTeam() { return album::teamCount(card::NONE) > 0; }

// La estampa de asistente que llegó al final; nullptr = ninguna.
const album::Entry *last() {
  const album::Entry *best = nullptr;
  for (size_t i = 0; i < album::count(); ++i) {
    const album::Entry *e = album::at(i);
    if (e->card.type == card::ATTENDEE &&
        (best == nullptr || e->order > best->order)) {
      best = e;
    }
  }
  return best;
}

// Portada: "Última" (solo si hay), Todas, las villas del catálogo, "Sin villa"
// (solo si hay), Especiales y Villas (la gira de los badges maestros).
size_t sectionCount() {
  return card::teamCount() + 3 + (hasNoTeam() ? 1 : 0) +
         (last() != nullptr ? 1 : 0);
}

Section sectionAt(size_t index) {
  const size_t teams = card::teamCount();
  if (last() != nullptr) {
    if (index == 0) {
      return {Kind::Last, 0};
    }
    --index;
  }
  if (index == 0) {
    return {Kind::All, 0};
  }
  if (index <= teams) {
    return {Kind::Team, static_cast<uint8_t>(index - 1)};
  }
  if (index == teams + 1 && hasNoTeam()) {
    return {Kind::Team, card::NONE};
  }
  return index == teams + 1 + (hasNoTeam() ? 1 : 0) ? Section{Kind::Special, 0}
                                                    : Section{Kind::Villas, 0};
}

const char *sectionName(const Section &s) {
  if (s.kind == Kind::All) {
    return "Todas";
  }
  if (s.kind == Kind::Special) {
    return "Especiales";
  }
  if (s.kind == Kind::Villas) {
    return "Villas";
  }
  const char *team = card::teamName(s.team);
  return team != nullptr ? team : "Sin villa";
}

// Huecos de la sección: en Todas uno por dorsal; en las demás, las que tengo.
size_t itemCount(const Section &s) {
  if (s.kind == Kind::All) {
    return cfg::album::ATTENDEES;
  }
  return s.kind == Kind::Special ? album::specialCount()
                                 : album::teamCount(s.team);
}

struct Item {
  uint16_t number;
  const card::Card *card; // nullptr = hueco vacío
  bool mine;              // Mi estampa (ya viene pegada en su hueco)
};

Item itemAt(const Section &s, size_t index) {
  Item item = {0, nullptr, false};
  const album::Entry *entry = nullptr;
  if (s.kind == Kind::All) {
    item.number = index + 1;
    if (item.number == card::get().badgeNo) {
      item.card = &card::get();
      item.mine = true;
      return item;
    }
    entry = album::find(card::ATTENDEE, item.number);
  } else if (s.kind == Kind::Special) {
    entry = album::specialAt(index);
  } else {
    entry = album::teamAt(s.team, index);
  }
  if (entry != nullptr) {
    item.number = entry->card.badgeNo;
    item.card = &entry->card;
  }
  return item;
}

// Estado de las tres pantallas. La sección elegida y el hueco se conservan al
// regresar, como en el menú.
size_t selectedSection = 0;
size_t indexTop = 0; // Primer renglón visible de la portada
Section section = {Kind::All, 0};
size_t cursor = 0;    // Hueco elegido en la sección
size_t pressedAt = 0; // cursor al presionar izquierda/derecha
// Cuadrícula del último dibujo (las flechas la necesitan).
size_t perPage = 1;
int16_t pageCols = 1;

// --- Portada -----------------------------------------------------------------
// "Última: <nick>" o la sección con su número de estampas a la derecha.
const char *sectionLabel(size_t i, char *right) {
  const Section s = sectionAt(i);
  if (s.kind == Kind::Last) {
    static char text[sizeof("Última: ") + card::NICK_BYTES] = "Última: ";
    nickname(last()->card, text + strlen("Última: "),
             sizeof(text) - strlen("Última: "));
    return text;
  }
  if (s.kind == Kind::Villas) {
    snprintf(right, theme::LIST_RIGHT, "%u/%u", villa_tour::visitedCount(),
             card::TEAM_COUNT);
  } else if (s.kind != Kind::All) {
    snprintf(right, theme::LIST_RIGHT, "%u",
             static_cast<unsigned>(itemCount(s)));
  }
  return sectionName(s);
}

void drawIndex(gfx::Framebuffer &fb, const Area &area) {
  char title[24];
  snprintf(title, sizeof(title), "Álbum %u/%u", album::collected(),
           cfg::album::ATTENDEES);
  Area body = theme::drawTitle(fb, area, title);
  body = theme::drawSoftkeys(fb, body, "Abrir", "Atrás");

  const size_t count = sectionCount();
  selectedSection = min(selectedSection, count - 1);
  theme::drawList(fb, body, count, selectedSection, indexTop, sectionLabel);
}

extern const app_manager::App PAGE;
extern const app_manager::App DETAIL;
extern const app_manager::App VILLAS;

// "Última" abre su estampa en la página de su villa (vale para cualquier
// dorsal, también uno fuera de Todas).
void openLast() {
  const album::Entry *entry = last();
  const uint8_t team = card::teamName(entry->card.team) != nullptr
                           ? entry->card.team
                           : card::NONE;
  section = {Kind::Team, team};
  for (cursor = 0; cursor + 1 < album::teamCount(team) &&
                   album::teamAt(team, cursor) != entry;
       ++cursor) {
  }
  app_manager::push(DETAIL);
}

bool onIndexEvent(const Event &event) {
  if (theme::listEvent(event, sectionCount(), selectedSection)) {
    return true;
  }
  if (!isPress(event, Id::A)) {
    return false;
  }
  const Section next = sectionAt(selectedSection);
  if (next.kind == Kind::Last) {
    openLast();
    return true;
  }
  if (next.kind == Kind::Villas) {
    app_manager::push(VILLAS);
    return true;
  }
  if (next.kind != section.kind || next.team != section.team) {
    cursor = 0;
  }
  section = next;
  app_manager::push(PAGE);
  return true;
}

// --- Página ------------------------------------------------------------------
struct Grid {
  int16_t cols;
  int16_t rows;
  int16_t w; // Tamaño de cada hueco
  int16_t h;
  bool large;
};

Grid gridFor(const Area &body) {
  Grid g = {static_cast<int16_t>(body.w / LARGE_W),
            static_cast<int16_t>(body.h / LARGE_H), 0, 0, true};
  if (g.cols < 2 || g.rows < 2) {
    g = {max<int16_t>(body.w / SMALL_W, 1), max<int16_t>(body.h / SMALL_H, 1),
         0, 0, false};
  }
  g.w = body.w / g.cols;
  g.h = body.h / g.rows;
  return g;
}

void drawDottedRect(gfx::Framebuffer &fb, const Area &box) {
  for (int16_t i = 0; i < box.w; i += 2) {
    fb.setPixel(box.x + i, box.y, Color::Black);
    fb.setPixel(box.x + i, box.y + box.h - 1, Color::Black);
  }
  for (int16_t i = 0; i < box.h; i += 2) {
    fb.setPixel(box.x, box.y + i, Color::Black);
    fb.setPixel(box.x + box.w - 1, box.y + i, Color::Black);
  }
}

// Hueco con 1 px de aire alrededor. Lleno: borde completo y el número con la
// fuente del tema (más el nickname si el hueco es grande). Vacío: borde
// punteado y el número chico. Elegido: en negativo.
void drawSlot(gfx::Framebuffer &fb, int16_t x, int16_t y, const Grid &g,
              const Item &item, bool selected) {
  const Area box = {static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1),
                    static_cast<int16_t>(g.w - 2),
                    static_cast<int16_t>(g.h - 2)};
  Color ink = Color::Black;
  if (selected) {
    fb.fillRect(box.x, box.y, box.w, box.h, Color::Black);
    ink = Color::White;
  } else if (item.card != nullptr) {
    fb.drawRect(box.x, box.y, box.w, box.h, Color::Black);
  } else {
    drawDottedRect(fb, box);
  }

  char label[8];
  snprintf(label, sizeof(label), "%u", item.number);
  const char *text = item.mine ? "Tú" : label;
  const gfx::Font &font = item.card != nullptr ? theme::FONT : gfx::FONT_5X8;
  if (!g.large || item.card == nullptr) {
    theme::drawCentered(fb, box, box.y + (box.h - font.lineHeight) / 2, text,
                        ink, font);
    return;
  }
  const gfx::Font &small = gfx::FONT_5X8;
  const int16_t top = box.y + (box.h - font.lineHeight - small.lineHeight) / 2;
  theme::drawCentered(fb, box, top, text, ink, font);
  char nick[card::NICK_BYTES + 1];
  nickname(*item.card, nick, sizeof(nick));
  theme::clip(nick, sizeof(nick), box.w - 4, small);
  theme::drawCentered(fb, box, top + font.lineHeight, nick, ink, small);
}

// Pantalla completa: el título con la sección y la página ocupa el lugar de
// la barra de estado (como en el menú).
void drawPage(gfx::Framebuffer &fb, const Area &area) {
  const size_t count = itemCount(section);
  // Las páginas de una villa llevan su escudo en el título, que crece para
  // que quepa; la cuadrícula toma lo que queda.
  const theme::Sprite *shield = section.kind == Kind::Team
                                    ? theme::teamLogo(section.team, true)
                                    : nullptr;
  const int16_t bar = theme::titleHeight(shield);
  const Area below = {area.x, static_cast<int16_t>(area.y + bar), area.w,
                      static_cast<int16_t>(area.h - bar)};
  // A abre un hueco con estampa; en una sección vacía, el intercambio.
  const char *keyA = count == 0 ? "Intercambiar" : nullptr;
  if (count > 0 && itemAt(section, min(cursor, count - 1)).card != nullptr) {
    keyA = "Ver";
  }
  const Area grid = theme::drawSoftkeys(fb, below, keyA, "Atrás");
  const Grid g = gridFor(grid);
  pageCols = g.cols;
  perPage = g.cols * g.rows;
  const size_t pages = max<size_t>((count + perPage - 1) / perPage, 1);
  cursor = count > 0 ? min(cursor, count - 1) : 0;
  const size_t page = cursor / perPage;

  char title[32];
  snprintf(title, sizeof(title), "%s %u/%u", sectionName(section),
           static_cast<unsigned>(page + 1), static_cast<unsigned>(pages));
  theme::drawTitle(fb, area, title, shield);
  if (count == 0) {
    const int16_t line = theme::FONT.lineHeight;
    const int16_t y = grid.y + (grid.h - 2 * line) / 2;
    theme::drawCentered(fb, grid, y, "Sin estampas");
    theme::drawCentered(fb, grid, y + line, "Intercambia con otro badge");
    return;
  }
  const int16_t left = grid.x + (grid.w - g.w * g.cols) / 2;
  const int16_t top = grid.y + (grid.h - g.h * g.rows) / 2;
  for (size_t k = 0; k < perPage && page * perPage + k < count; ++k) {
    const size_t i = page * perPage + k;
    drawSlot(fb, left + (k % g.cols) * g.w, top + (k / g.cols) * g.h, g,
             itemAt(section, i), i == cursor);
  }
}

void moveTo(long target) {
  const long count = itemCount(section);
  if (count == 0) {
    return;
  }
  cursor = constrain(target, 0L, count - 1);
  app_manager::invalidate();
}

// Izquierda/derecha avanzan en orden y arriba/abajo por renglón; en las
// orillas siguen en la página de al lado. Izquierda/derecha sostenidas pasan
// una página completa desde donde se presionaron.
bool onPageEvent(const Event &event) {
  const bool left = isPress(event, Id::Left);
  const bool longLeft = isLongPress(event, Id::Left);
  if (left || isPress(event, Id::Right)) {
    pressedAt = cursor;
    moveTo(static_cast<long>(cursor) + (left ? -1 : 1));
  } else if (longLeft || isLongPress(event, Id::Right)) {
    const long step = static_cast<long>(perPage);
    moveTo(static_cast<long>(pressedAt) + (longLeft ? -step : step));
  } else if (isPress(event, Id::Up) || isPress(event, Id::Down)) {
    moveTo(static_cast<long>(cursor) +
           (isPress(event, Id::Up) ? -pageCols : pageCols));
  } else if (isPress(event, Id::A)) {
    if (itemCount(section) == 0) {
      return card_app::exchange(ir_share::SEND); // Como A+B en el gafete
    }
    if (itemAt(section, cursor).card != nullptr) {
      app_manager::push(DETAIL);
    }
  } else {
    return false;
  }
  return true;
}

// --- Estampa -----------------------------------------------------------------
// Título con el número (y la villa) y la cara de la estampa (ui/card_face):
// nickname grande, posición con la rareza y estadísticas.
void drawDetail(gfx::Framebuffer &fb, const Area &area) {
  const Item item = itemAt(section, cursor);
  if (item.card == nullptr) {
    return; // El hueco se vació (álbum borrado desde la consola)
  }
  const card::Card &c = *item.card;
  char title[40];
  const char *team = card::teamName(c.team);
  if (c.type != card::ATTENDEE) {
    snprintf(title, sizeof(title), "%s #%u",
             c.type == card::CHALLENGE ? "Reto" : "Especial", item.number);
  } else if (item.mine) {
    snprintf(title, sizeof(title), "#%u · Tú", item.number);
  } else if (team != nullptr) {
    snprintf(title, sizeof(title), "#%u · %s", item.number, team);
  } else {
    snprintf(title, sizeof(title), "#%u", item.number);
  }
  // El avatar que recibí por IR de esa persona, si lo tengo (12 ms, una vez
  // por cuadro).
  uint8_t avatar[album_avatars::BYTES];
  const bool hasAvatar = c.type == card::ATTENDEE && !item.mine &&
                         album_avatars::get(c.badgeNo, avatar);
  card_face::draw(fb,
                  theme::drawSoftkeys(fb, theme::drawTitle(fb, area, title),
                                      nullptr, "Atrás"),
                  c, hasAvatar ? avatar : nullptr, theme::FONT,
                  cfg::ir::AVATAR_SIDE);
}

// Izquierda/derecha: la anterior/siguiente estampa que tengo en la sección.
bool onDetailEvent(const Event &event) {
  const bool left = isPress(event, Id::Left);
  if (!left && !isPress(event, Id::Right)) {
    return false;
  }
  const long count = itemCount(section);
  for (long i = static_cast<long>(cursor) + (left ? -1 : 1);
       i >= 0 && i < count; i += left ? -1 : 1) {
    if (itemAt(section, i).card != nullptr) {
      cursor = i;
      app_manager::invalidate();
      break;
    }
  }
  return true;
}

// --- Aviso de estampa especial
// ----------------------------------------- Aparece sobre cualquier pantalla,
// con el gol en los LEDs (tras el aviso que ya esté arriba: notify()). Si
// llegan varias seguidas (p. ej. dos hitos), salen de una en una en orden;
// si se juntan más de NOTICE_MAX, las nuevas solo quedan en Especiales.
constexpr uint8_t NOTICE_MAX = 4;
struct Notice {
  uint8_t type;
  uint16_t number;
};
Notice notices[NOTICE_MAX] = {};
uint8_t noticeCount = 0; // notices[0] es la que se ve
// A se presionó con el aviso arriba (no venía sostenida de la pantalla de
// abajo).
bool noticeA = false;

void drawNotice(gfx::Framebuffer &fb, const Area &area) {
  const Notice &n = notices[0];
  const album::Entry *entry = album::find(n.type, n.number);
  Area body = theme::drawTitle(
      fb, area,
      n.type == card::CHALLENGE ? "¡Reto superado!" : "¡Estampa especial!");
  body = theme::drawSoftkeys(fb, body, "OK", "Atrás");
  if (entry != nullptr) {
    card_face::draw(fb, body, entry->card);
  }
}

// Cierra la de enfrente; si quedan, sigue la siguiente en la misma pantalla.
void closeNotice() {
  const specials::Def &debut = specials::def(specials::Id::Debut);
  const bool wasDebut =
      notices[0].type == debut.type && notices[0].number == debut.number;
  if (noticeCount > 1) {
    --noticeCount;
    memmove(notices, notices + 1, noticeCount * sizeof(*notices));
    app_manager::invalidate();
  } else {
    app_manager::pop(); // onNoticeExit vacía la cola
  }
  if (wasDebut) {
    card_app::invite();
  }
}

// También al regresar a la raíz (B sostenido, 60 s sin botones).
void onNoticeExit() { noticeCount = 0; }

// A (al soltarla) o B cierran la de enfrente. Tras Debut (el primer botón)
// sigue la invitación a personalizar la estampa; B sostenido la salta (regresa
// al gafete). A sostenida no llega a la pantalla de abajo: sobre el teclado
// borraría todo el texto.
bool onNoticeEvent(const Event &event) {
  const bool isA = event.source == static_cast<uint8_t>(Id::A);
  if (isPress(event, Id::A)) {
    noticeA = true;
  } else if (event.type == EventType::ButtonReleased && isA) {
    if (noticeA) {
      noticeA = false;
      closeNotice();
    }
  } else if (isLongPress(event, Id::A)) {
    // Sin efecto: el aviso se cierra al soltarla.
  } else if (isPress(event, Id::B)) {
    closeNotice();
  } else {
    return false;
  }
  return true;
}

const app_manager::App NOTICE = {
    "special", true, nullptr, onNoticeExit, onNoticeEvent, drawNotice, nullptr};

void onSpecialAwarded(const Event &event, void *) {
  if (app_manager::paused()) {
    return; // La consola está probando; sin LEDs ni pantallas
  }
  led_fx::play(led_fx::Effect::Goal);
  if (noticeCount >= NOTICE_MAX) {
    return; // Ya está en Especiales
  }
  notices[noticeCount++] = {static_cast<uint8_t>(event.source),
                            static_cast<uint16_t>(event.value)};
  if (app_manager::at(app_manager::depth() - 1) != &NOTICE) {
    noticeA = false;
  }
  // Siempre: si la cola de avisos se descartó (regreso a la raíz), lo reabre.
  if (!app_manager::notify(NOTICE)) {
    noticeCount = 0; // Sin lugar: ya están en Especiales
  }
  app_manager::invalidate();
}

// --- Villas ------------------------------------------------------------------
size_t villaSelected = 0;
size_t villaTop = 0;

const char *villaLabel(size_t i, char *right) {
  strlcpy(right, villa_tour::visited(i) ? "Sí" : "-", theme::LIST_RIGHT);
  return card::teamName(i);
}

void drawVillas(gfx::Framebuffer &fb, const Area &area) {
  char title[24];
  snprintf(title, sizeof(title), "Villas %u/%u", villa_tour::visitedCount(),
           card::TEAM_COUNT);
  Area body = theme::drawTitle(fb, area, title);
  body = theme::drawSoftkeys(
      fb, body, villa_tour::visited(villaSelected) ? "Ver" : nullptr, "Atrás");
  theme::drawList(fb, body, card::TEAM_COUNT, villaSelected, villaTop,
                  villaLabel);
}

extern const app_manager::App PIECE;

bool onVillasEvent(const Event &event) {
  if (theme::listEvent(event, card::TEAM_COUNT, villaSelected)) {
    return true;
  }
  if (!isPress(event, Id::A)) {
    return false;
  }
  if (villa_tour::visited(villaSelected)) {
    app_manager::push(PIECE);
  }
  return true;
}

// Pedazo del reto de villas: el handle del maestro (20 hex), en grupos de 4
// y en dos renglones si así cabe más grande ("9c0e 77d1 a3f4" / "5b66 20cd").
void drawPiece(gfx::Framebuffer &fb, const Area &area) {
  const album::Entry *entry =
      album::find(card::ATTENDEE, cfg::villa::MASTER_FIRST + villaSelected);
  if (entry == nullptr) {
    return; // El álbum se borró desde la consola
  }
  Area body = theme::drawTitle(fb, area, card::teamName(villaSelected),
                               theme::teamLogo(villaSelected, true));
  body = theme::drawSoftkeys(fb, body, nullptr, "Atrás");

  char line[16];
  snprintf(line, sizeof(line), "Pedazo %u/%u", villaSelected + 1,
           card::TEAM_COUNT);
  const int16_t h = theme::FONT.lineHeight;
  theme::drawCentered(fb, body, body.y + h / 2, line);

  const char *handle = entry->card.handle;
  const size_t length = strnlen(handle, card::HANDLE_BYTES);
  char groups[card::HANDLE_BYTES + card::HANDLE_BYTES / 4 + 1];
  size_t n = 0;
  for (size_t i = 0; i < length; ++i) {
    if (i > 0 && i % 4 == 0) {
      groups[n++] = ' ';
    }
    groups[n++] = handle[i];
  }
  groups[n] = '\0';
  const Area box = {body.x, static_cast<int16_t>(body.y + 2 * h), body.w,
                    static_cast<int16_t>(body.h - 2 * h)};
  theme::drawBigText(fb, box, n > 0 ? groups : "Sin pedazo");
}

const app_manager::App VILLAS = {"albumvil",    true,       nullptr, nullptr,
                                 onVillasEvent, drawVillas, nullptr};
const app_manager::App PIECE = {"albumpza", true,      nullptr, nullptr,
                                nullptr,    drawPiece, nullptr};

const app_manager::App PAGE = {"albumpag",  true,     nullptr, nullptr,
                               onPageEvent, drawPage, nullptr};
const app_manager::App DETAIL = {"albumest",    true,       nullptr, nullptr,
                                 onDetailEvent, drawDetail, nullptr};

} // namespace

bool init() {
  return event_bus::subscribe(EventType::SpecialAwarded, onSpecialAwarded);
}

const app_manager::App APP = {"album",      true,      nullptr, nullptr,
                              onIndexEvent, drawIndex, nullptr};

} // namespace album_app
