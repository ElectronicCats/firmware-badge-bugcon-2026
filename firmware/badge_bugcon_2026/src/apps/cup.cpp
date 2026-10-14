/**
 * @file cup.cpp
 * @brief Pantallas y botones de la Copa BugCon contra la CPU.
 *
 * Por turnos: un refresco parcial por pantalla (plantilla, táctica, jugada,
 * final), sin animación; lo rápido (gol a favor o en contra) va en los LEDs.
 */
#include "cup.h"

#include <Arduino.h>
#include <algorithm>
#include <string.h>

#include "../config/badge_config.h"
#include "../games/cup.h"
#include "../peripherals/buttons.h"
#include "../services/album.h"
#include "../services/card.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "../utils/log.h"

namespace cup_app {
namespace {

constexpr const char *TAG = "copa";
constexpr uint16_t ME = 0xFFFF;   // Candidato: mi estampa
constexpr int16_t BENCH = -1;     // Lugar sin estampa: un suplente
constexpr size_t MAX_CANDIDATES = cfg::album::CAPACITY + 1;
constexpr size_t NAME_BYTES = card::NICK_BYTES + 1;

// Nombres de la plantilla de la CPU (se eligen 5 con la semilla).
const char *const RIVALS[] = {"Root",     "Null Byte", "Buffer", "Rootkit",
                              "Fuzzer",   "Shellcode", "Kernel", "Exploit",
                              "Sniffer",  "Payload",   "Botnet", "Cookie"};
constexpr uint8_t RIVAL_COUNT = sizeof(RIVALS) / sizeof(RIVALS[0]);
static_assert(RIVAL_COUNT >= cup::SQUAD, "faltan nombres de la CPU");

struct TacticInfo {
  const char *name;
  const char *hint; // Dos renglones
};
const TacticInfo TACTICS[cup::TACTIC_COUNT] = {
    {"Atacar", "Todos al frente.\nRompe el Parche."},
    {"Presionar", "Robar el balón arriba.\nAhoga el Contragolpe."},
    {"Contragolpe", "Esperar y salir rápido.\nCastiga al que Ataca."},
    {"Parche de seguridad", "Cerrar huecos con HAX.\nFrena la Presión."},
};

using app_manager::Area;
using buttons::Id;
using gfx::Color;

enum class Phase : uint8_t { Squad, Pick, Shown, Final };

game::State<Phase> phase;
game::Timer resultTimer;
cup::Match match;
cup::Play last = {};
uint32_t nextSeed = 0;
uint32_t startMs = 0; // Inicio del partido: dur= en el log (F7.7)

// Candidatos: mi estampa y las de asistente del álbum (índice de album::at),
// de más a menos estadísticas. slot[] apunta a candidates[] o es BENCH.
uint16_t candidates[MAX_CANDIDATES];
size_t candidateCount = 0;
int16_t slot[cup::SQUAD];
uint8_t selectedSlot = 0;
uint8_t tactic = cup::ATTACK;
char names[2][cup::SQUAD][NAME_BYTES];

const card::Card *cardOf(uint16_t id) {
  if (id == ME) {
    return &card::get();
  }
  const album::Entry *e = album::at(id);
  return e != nullptr ? &e->card : nullptr;
}

const card::Card *slotCard(uint8_t i) {
  return slot[i] == BENCH ? nullptr : cardOf(candidates[slot[i]]);
}

uint16_t total(const card::Card &c) {
  uint16_t sum = 0;
  for (uint8_t s : c.stats) {
    sum += s;
  }
  return sum;
}

void copyName(char *out, const card::Card &c) {
  const size_t n = strnlen(c.nickname, card::NICK_BYTES);
  memcpy(out, c.nickname, n);
  out[n] = '\0';
}

void slotName(uint8_t i, char *out) {
  const card::Card *c = slotCard(i);
  if (c != nullptr) {
    copyName(out, *c);
  } else {
    snprintf(out, NAME_BYTES, "Suplente %u", i + 1);
  }
}

cup::Player slotPlayer(uint8_t i) {
  cup::Player p = {{0, 0, 0, 0}, card::NONE};
  if (const card::Card *c = slotCard(i)) {
    memcpy(p.stats, c->stats, sizeof(p.stats));
    p.position = c->position;
  }
  return p;
}

cup::Squad mySquad() {
  cup::Squad s;
  for (uint8_t i = 0; i < cup::SQUAD; ++i) {
    s.players[i] = slotPlayer(i);
  }
  return s;
}

void buildCandidates() {
  candidateCount = 0;
  candidates[candidateCount++] = ME;
  for (size_t i = 0; i < album::count() && candidateCount < MAX_CANDIDATES;
       ++i) {
    const album::Entry *e = album::at(i);
    if (e != nullptr && e->card.type == card::ATTENDEE) {
      candidates[candidateCount++] = i;
    }
  }
  // Estable: con las mismas estadísticas, mi estampa y luego por llegada.
  std::stable_sort(candidates, candidates + candidateCount,
                   [](uint16_t a, uint16_t b) {
                     return total(*cardOf(a)) > total(*cardOf(b));
                   });
}

// El Portero con más DEF y luego los de más estadísticas; suplentes si faltan.
void autoSquad() {
  int16_t keeper = BENCH;
  for (size_t i = 0; i < candidateCount; ++i) {
    const card::Card &c = *cardOf(candidates[i]);
    if (c.position == cup::KEEPER &&
        (keeper == BENCH ||
         c.stats[card::DEF] > cardOf(candidates[keeper])->stats[card::DEF])) {
      keeper = i;
    }
  }
  uint8_t next = 0;
  if (keeper != BENCH) {
    slot[next++] = keeper;
  }
  for (size_t i = 0; i < candidateCount && next < cup::SQUAD; ++i) {
    if (static_cast<int16_t>(i) != keeper) {
      slot[next++] = i;
    }
  }
  while (next < cup::SQUAD) {
    slot[next++] = BENCH;
  }
}

bool used(int16_t candidate, uint8_t except) {
  for (uint8_t i = 0; i < cup::SQUAD; ++i) {
    if (i != except && slot[i] == candidate) {
      return true;
    }
  }
  return false;
}

// Siguiente candidato libre en el orden (BENCH entre el último y el primero).
void cycleSlot(int step) {
  const int span = static_cast<int>(candidateCount) + 1; // + BENCH
  int pos = slot[selectedSlot] + 1;                      // BENCH = 0
  for (int n = 0; n < span; ++n) {
    pos = (pos + step + span) % span;
    const int16_t candidate = pos - 1;
    if (candidate == BENCH || !used(candidate, selectedSlot)) {
      slot[selectedSlot] = candidate;
      return;
    }
  }
}

void enter(Phase next) {
  phase.set(next, millis());
  app_manager::invalidate();
}

void logSquad(uint8_t side) {
  for (uint8_t i = 0; i < cup::SQUAD; ++i) {
    const cup::Player &p = match.squad[side].players[i];
    LOG_I(TAG, "plantilla %u %u pos=%u stats=%u,%u,%u,%u %s", side, i,
          p.position, p.stats[0], p.stats[1], p.stats[2], p.stats[3],
          names[side][i]);
  }
}

void startMatch() {
  const uint32_t seed = nextSeed != 0 ? nextSeed : esp_random();
  nextSeed = 0;
  startMs = millis();
  for (uint8_t i = 0; i < cup::SQUAD; ++i) {
    slotName(i, names[0][i]);
  }
  // 5 nombres distintos de RIVALS (Fisher-Yates parcial).
  uint8_t order[RIVAL_COUNT];
  for (uint8_t i = 0; i < RIVAL_COUNT; ++i) {
    order[i] = i;
  }
  game::Rng rng(seed, cup::STREAM_RIVAL + 1);
  for (uint8_t i = 0; i < cup::SQUAD; ++i) {
    std::swap(order[i], order[i + rng.below(RIVAL_COUNT - i)]);
    strlcpy(names[1][i], RIVALS[order[i]], NAME_BYTES);
  }
  match.start(mySquad(), cup::rivalSquad(seed), seed);
  tactic = cup::ATTACK;
  LOG_I(TAG, "partido semilla=%lu", static_cast<unsigned long>(seed));
  logSquad(0);
  logSquad(1);
  enter(Phase::Pick);
}

const char *outcomeName(cup::Outcome o) {
  switch (o) {
  case cup::Outcome::Goal:
    return "gol";
  case cup::Outcome::Saved:
    return "atajada";
  case cup::Outcome::Blocked:
    return "cortada";
  default:
    return "parche";
  }
}

void playTurn() {
  const cup::Tactic cpu = match.cpuTactic();
  last = match.play(static_cast<cup::Tactic>(tactic), cpu);
  LOG_I(TAG, "jugada %u tu=%u cpu=%u balon=%u %s actor=%u rival=%u "
             "marcador=%u-%u",
        last.number + 1, last.tactic[0], last.tactic[1], last.ball,
        outcomeName(last.outcome), last.actor, last.rival,
        match.stats.goals[0], match.stats.goals[1]);
  if (last.outcome == cup::Outcome::Goal) {
    led_fx::play(last.ball == 0 ? led_fx::Effect::Goal
                                : led_fx::Effect::Error);
  }
  resultTimer.start(millis(), cfg::game::CUP_RESULT_MS);
  enter(Phase::Shown);
}

void finish() {
  const cup::Stats &s = match.stats;
  const int w = match.winner();
  LOG_I(TAG, "fin %s %u-%u dur=%lus semilla=%lu posesion=%u-%u tiros=%u-%u "
             "atajadas=%u-%u cortadas=%u-%u",
        w == 0 ? "ganado" : w == 1 ? "perdido" : "empate", s.goals[0],
        s.goals[1], static_cast<unsigned long>((millis() - startMs) / 1000),
        static_cast<unsigned long>(match.seed()), s.ball[0],
        s.ball[1], s.shots[0], s.shots[1], s.saves[0], s.saves[1],
        s.blocks[0], s.blocks[1]);
  if (w != 1) {
    led_fx::play(led_fx::Effect::Goal);
  }
  enter(Phase::Final);
}

void afterShown() {
  resultTimer.stop();
  if (match.over()) {
    finish();
  } else {
    enter(Phase::Pick);
  }
}

void onEnter() {
  buildCandidates();
  autoSquad();
  selectedSlot = 0;
  enter(Phase::Squad);
}

bool onEvent(const Event &event) {
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  const auto id = static_cast<Id>(event.source);
  const bool vertical = id == Id::Up || id == Id::Down;
  switch (phase.get()) {
  case Phase::Squad:
    if (vertical) {
      selectedSlot =
          (selectedSlot + (id == Id::Up ? cup::SQUAD - 1 : 1)) % cup::SQUAD;
    } else if (id == Id::Left || id == Id::Right) {
      cycleSlot(id == Id::Left ? -1 : 1);
    } else if (id == Id::A) {
      startMatch();
      return true;
    } else {
      return false;
    }
    app_manager::invalidate();
    return true;
  case Phase::Pick:
    if (vertical) {
      tactic = (tactic + (id == Id::Up ? cup::TACTIC_COUNT - 1 : 1)) %
               cup::TACTIC_COUNT;
      app_manager::invalidate();
      return true;
    }
    if (id == Id::A) {
      playTurn();
      return true;
    }
    return false; // B abandona el partido
  case Phase::Shown:
    if (id == Id::A) {
      afterShown();
      return true;
    }
    return false;
  case Phase::Final:
    if (id == Id::A) {
      enter(Phase::Squad);
      return true;
    }
    return false;
  }
  return false;
}

void tick() {
  if (phase.is(Phase::Shown) && resultTimer.fired(millis())) {
    afterShown();
  }
}

// --- Dibujo ------------------------------------------------------------------
void drawRight(gfx::Framebuffer &fb, int16_t right, int16_t y,
               const char *text, Color ink = Color::Black) {
  fb.drawText(right - gfx::Framebuffer::textWidth(text, theme::FONT), y, text,
              theme::FONT, ink);
}

// Renglón de una lista con la selección en negativo.
Color listRow(gfx::Framebuffer &fb, const Area &body, int16_t y,
              bool selected) {
  if (!selected) {
    return Color::Black;
  }
  fb.fillRect(body.x, y, body.w, theme::FONT.lineHeight, Color::Black);
  return Color::White;
}

Area scoreTitle(gfx::Framebuffer &fb, const Area &area) {
  char title[24];
  snprintf(title, sizeof(title), "Tú %u - %u CPU", match.stats.goals[0],
           match.stats.goals[1]);
  return theme::drawTitle(fb, area, title);
}

void drawSquad(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Copa: plantilla");
  body = theme::drawSoftkeys(fb, body, "Jugar", "Atrás");
  const int16_t row = theme::FONT.lineHeight;
  const int16_t right = body.x + body.w - 2;
  char text[40];
  int16_t y = body.y;
  for (uint8_t i = 0; i < cup::SQUAD; ++i, y += row) {
    const Color ink = listRow(fb, body, y, i == selectedSlot);
    slotName(i, text);
    fb.drawText(body.x + 2, y, text, theme::FONT, ink);
    const card::Card *c = slotCard(i);
    const char *pos = c != nullptr ? card::positionName(c->position) : nullptr;
    drawRight(fb, right, y, pos != nullptr ? pos : "-", ink);
  }

  y += row / 2;
  const cup::Player p = slotPlayer(selectedSlot);
  snprintf(text, sizeof(text), "ATK %u DEF %u HAX %u SUE %u", p.stats[0],
           p.stats[1], p.stats[2], p.stats[3]);
  theme::drawCentered(fb, body, y, text);
  y += row * 3 / 2;
  const cup::Squad s = mySquad();
  snprintf(text, sizeof(text), "Equipo: ATK %lu DEF %lu HAX %lu",
           static_cast<unsigned long>(cup::strength(s, cup::ATK) / cup::SQUAD),
           static_cast<unsigned long>(cup::strength(s, cup::DEF) / cup::SQUAD),
           static_cast<unsigned long>(cup::strength(s, cup::HAX) / cup::SQUAD));
  theme::drawCentered(fb, body, y, text);
  y += row;
  const uint8_t k = cup::keeper(s);
  char name[NAME_BYTES];
  slotName(k, name);
  snprintf(text, sizeof(text), "%s %s",
           s.players[k].position == cup::KEEPER ? "Ataja" : "Sin portero:",
           name);
  theme::drawCentered(fb, body, y, text);

  const int16_t bottom = body.y + body.h;
  snprintf(text, sizeof(text), "Álbum: %u estampas",
           static_cast<unsigned>(candidateCount - 1));
  theme::drawCentered(fb, body, bottom - 2 * row, text);
  theme::drawCentered(fb, body, bottom - row, "Izq/Der cambia al jugador");
}

// Cancha al pie (yo ataco a la derecha) con el balón donde terminó la última
// jugada: en la red tras un gol, con el portero si atajó, en el campo rival si
// lo cortaron, en el propio con Parche; al centro antes de la primera.
void drawField(gfx::Framebuffer &fb, const Area &body) {
  const theme::Sprite &pitch = theme::SPRITE_PITCH;
  const int16_t cx = body.x + body.w / 2;
  const int16_t cy = body.y + body.h - pitch.h / 2 - 4;
  theme::drawSprite(fb, cx, cy, pitch);
  const int16_t left = cx - pitch.w / 2;
  const int16_t labelY = cy - theme::FONT.lineHeight / 2;
  drawRight(fb, left - 5, labelY, "Tú");
  fb.drawText(left + pitch.w + 5, labelY, "CPU", theme::FONT, Color::Black);
  // Distancia desde el centro hacia la portería del que no tiene el balón.
  int16_t toward = 0;
  if (match.played > 0) {
    switch (last.outcome) {
    case cup::Outcome::Goal:
      toward = pitch.w / 2 - 2;
      break;
    case cup::Outcome::Saved:
      toward = pitch.w / 2 - 10;
      break;
    case cup::Outcome::Blocked:
      toward = pitch.w / 4;
      break;
    default:
      toward = -pitch.w / 6;
      break;
    }
  }
  theme::drawSprite(fb, cx + (last.ball == 0 ? toward : -toward), cy,
                    theme::SPRITE_BALL_FAR);
}

void drawPick(gfx::Framebuffer &fb, const Area &area) {
  Area body = scoreTitle(fb, area);
  body = theme::drawSoftkeys(fb, body, "Jugar", "Salir");
  const int16_t row = theme::FONT.lineHeight;
  char text[40];
  snprintf(text, sizeof(text), "%s tiempo · jugada %u de %u",
           match.half() == 0 ? "1er" : "2º",
           match.played % cup::HALF_PLAYS + 1, cup::HALF_PLAYS);
  theme::drawCentered(fb, body, body.y + 2, text);
  int16_t y = body.y + 2 * row;
  for (uint8_t t = 0; t < cup::TACTIC_COUNT; ++t, y += row) {
    const Color ink = listRow(fb, body, y, t == tactic);
    fb.drawText(body.x + 2, y, TACTICS[t].name, theme::FONT, ink);
  }
  fb.drawText(body.x + 2, y + row / 2, TACTICS[tactic].hint, theme::FONT,
              Color::Black);
  drawField(fb, body);
}

void drawShown(gfx::Framebuffer &fb, const Area &area) {
  Area body = scoreTitle(fb, area);
  body = theme::drawSoftkeys(fb, body, "Seguir", nullptr);
  const int16_t row = theme::FONT.lineHeight;
  const uint8_t a = last.ball;
  const char *actor = names[a][last.actor];
  const char *rival = names[1 - a][last.rival];
  char line1[48], line2[48];
  const char *big;
  switch (last.outcome) {
  case cup::Outcome::Goal:
    big = "¡GOOOL!";
    snprintf(line1, sizeof(line1), "de %s", actor);
    strlcpy(line2, a == 0 ? "(tu equipo)" : "(la CPU)", sizeof(line2));
    break;
  case cup::Outcome::Saved:
    big = "¡ATAJADA!";
    snprintf(line1, sizeof(line1), "%s ataja", rival);
    snprintf(line2, sizeof(line2), "el tiro de %s", actor);
    break;
  case cup::Outcome::Blocked:
    big = "¡CORTADA!";
    snprintf(line1, sizeof(line1), "%s corta", rival);
    snprintf(line2, sizeof(line2), "el ataque de %s", actor);
    break;
  default:
    big = "Parche";
    snprintf(line1, sizeof(line1), "%s guarda", actor);
    strlcpy(line2, "el balón", sizeof(line2));
    break;
  }
  char text[40];
  snprintf(text, sizeof(text), "Minuto %u'", cup::Match::minute(last.number));
  int16_t y = body.y + 2;
  theme::drawCentered(fb, body, y, text);
  y += row + 6;
  const gfx::Font &font = gfx::FONT_12X24B;
  theme::drawCentered(fb, body, y, big, Color::Black, font);
  y += font.lineHeight + 4;
  theme::drawCentered(fb, body, y, line1);
  theme::drawCentered(fb, body, y + row, line2);
  y += 3 * row;
  snprintf(text, sizeof(text), "Tú: %s", TACTICS[last.tactic[0]].name);
  theme::drawCentered(fb, body, y, text);
  snprintf(text, sizeof(text), "CPU: %s", TACTICS[last.tactic[1]].name);
  theme::drawCentered(fb, body, y + row, text);
  if (last.number + 1 == cup::HALF_PLAYS) {
    theme::drawCentered(fb, body, body.y + body.h - row, "Fin del 1er tiempo");
  } else if (match.over()) {
    theme::drawCentered(fb, body, body.y + body.h - row, "Fin del partido");
  }
}

// Una estadística: nombre a la izquierda, mía y del rival en dos columnas.
void statRow(gfx::Framebuffer &fb, const Area &body, int16_t y,
             const char *label, unsigned mine, unsigned rival,
             const char *unit = "") {
  char text[12];
  fb.drawText(body.x + 4, y, label, theme::FONT, Color::Black);
  snprintf(text, sizeof(text), "%u%s", mine, unit);
  drawRight(fb, body.x + body.w * 3 / 4 - 8, y, text);
  snprintf(text, sizeof(text), "%u%s", rival, unit);
  drawRight(fb, body.x + body.w - 4, y, text);
}

void drawFinal(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Final");
  body = theme::drawSoftkeys(fb, body, "Otra", "Salir");
  const cup::Stats &s = match.stats;
  const gfx::Font &big = gfx::FONT_12X24B;
  const int16_t row = theme::FONT.lineHeight;
  const int w = match.winner();
  char text[48];
  int16_t y = body.y + 2;
  snprintf(text, sizeof(text), "%s %u-%u",
           w == 0   ? "¡GANASTE!"
           : w == 1 ? "PERDISTE"
                    : "EMPATE",
           s.goals[0], s.goals[1]);
  theme::drawCentered(fb, body, y, text, Color::Black, big);
  y += big.lineHeight + 4;

  drawRight(fb, body.x + body.w * 3 / 4 - 8, y, "Tú");
  drawRight(fb, body.x + body.w - 4, y, "CPU");
  y += row;
  const unsigned plays = s.ball[0] + s.ball[1];
  const unsigned mine = plays != 0 ? (s.ball[0] * 100 + plays / 2) / plays : 0;
  statRow(fb, body, y, "Posesión", mine, plays != 0 ? 100 - mine : 0, "%");
  statRow(fb, body, y += row, "Tiros", s.shots[0], s.shots[1]);
  statRow(fb, body, y += row, "Atajadas", s.saves[0], s.saves[1]);
  statRow(fb, body, y += row, "Cortadas", s.blocks[0], s.blocks[1]);
  y += row + 4;

  // Mis goleadores, mientras quepan en dos renglones.
  if (s.goals[0] == 0) {
    return;
  }
  fb.drawText(body.x + 4, y, "Goles:", theme::FONT, Color::Black);
  int16_t x = body.x + 4 + gfx::Framebuffer::textWidth("Goles: ", theme::FONT);
  const int16_t right = body.x + body.w - 4;
  for (uint8_t i = 0; i < cup::SQUAD; ++i) {
    const uint8_t n = s.scored[0][i];
    if (n == 0) {
      continue;
    }
    snprintf(text, sizeof(text), n > 1 ? "%s (%u)" : "%s", names[0][i], n);
    const int16_t width = gfx::Framebuffer::textWidth(text, theme::FONT);
    if (x + width > right) {
      if (y > body.y + body.h - 2 * row) {
        break;
      }
      x = body.x + 4;
      y += row;
    }
    x = fb.drawText(x, y, text, theme::FONT, Color::Black) + 6;
  }
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  switch (phase.get()) {
  case Phase::Squad:
    drawSquad(fb, area);
    break;
  case Phase::Pick:
    drawPick(fb, area);
    break;
  case Phase::Shown:
    drawShown(fb, area);
    break;
  case Phase::Final:
    drawFinal(fb, area);
    break;
  }
}

} // namespace

void setSeed(uint32_t value) { nextSeed = value; }

const app_manager::App APP = {"copa",  false, onEnter, nullptr,
                              onEvent, draw,  tick};

} // namespace cup_app
