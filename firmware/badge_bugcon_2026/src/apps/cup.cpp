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
#include "../core/event_bus.h"
#include "../games/cup.h"
#include "../peripherals/buttons.h"
#include "../services/album.h"
#include "../services/card.h"
#include "../services/identity.h"
#include "../services/ir_link.h"
#include "../services/storage.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "../utils/log.h"

namespace cup_app {
namespace {

constexpr const char *TAG = "copa";
constexpr uint16_t ME = 0xFFFF; // Candidato: mi estampa
constexpr int16_t BENCH = -1;   // Lugar sin estampa: un suplente
constexpr size_t MAX_CANDIDATES = cfg::album::CAPACITY + 1;
constexpr size_t NAME_BYTES = card::NICK_BYTES + 1;

// Nombres de la plantilla de la CPU (se eligen 5 con la semilla).
const char *const RIVALS[] = {"Root",    "Null Byte", "Buffer", "Rootkit",
                              "Fuzzer",  "Shellcode", "Kernel", "Exploit",
                              "Sniffer", "Payload",   "Botnet", "Cookie"};
constexpr uint8_t RIVAL_COUNT = sizeof(RIVALS) / sizeof(RIVALS[0]);
static_assert(RIVAL_COUNT >= cup::SQUAD, "faltan nombres de la CPU");

struct TacticInfo {
  const char *name;
  const char *hint; // Dos renglones
};
const TacticInfo TACTICS[cup::TACTIC_COUNT] = {
    {"Atacar", "Todos al frente.\nRompe el Parche."},
    {"Presionar", "Roba el balón arriba.\nAhoga el Contragolpe."},
    {"Contragolpe", "Espera y sal rápido.\nCastiga al que Ataca."},
    {"Parche de seguridad", "Cierra huecos con HAX.\nFrena al que Presiona."},
};

// Tutorial: sale solo mientras no exista este archivo (se crea al terminarlo
// o saltarlo) y se repite desde el renglón TUTORIAL_ROW de la plantilla, que
// se dibuja arriba hasta el primer partido. El archivo guarda un byte: SEEN o
// PLAYED.
constexpr const char *FILE_NAME = "cup.bin";
constexpr uint16_t FILE_VERSION = 1;
constexpr uint8_t SEEN = 1;
constexpr uint8_t PLAYED = 2;
constexpr uint8_t TUTORIAL_ROW = cup::SQUAD;
constexpr uint8_t IR_ROW = cup::SQUAD + 1; // "Copa con otro badge"

enum class Kind : uint8_t { Text, Cycle, Quiz };
struct Lesson {
  Kind kind;
  const char *title;
  const char *text; // Renglones de 32 caracteres como máximo
};
const Lesson LESSONS[] = {
    {Kind::Text, "Bienvenida",
     "¡Te damos la bienvenida a la\nCopa BugCon!\n\nTu equipo de 5 estampas "
     "contra\nla "
     "CPU: 2 tiempos de 6 jugadas.\n\nAprende en un minuto o salta\ncon B "
     "cuando quieras."},
    {Kind::Text, "Tu plantilla",
     "Juegan tu estampa y las de tu\nálbum. ¡Cada estampa que\nintercambias es "
     "un "
     "fichaje!\n\nCada lugar es una posición.\nArriba/Abajo: elige un lugar."
     "\nIzq/Der: cambia quién juega.\nSi faltan, entra un Suplente."},
    {Kind::Text, "Estadísticas",
     "ATK  tira y mete goles\nDEF  corta ataques y ataja\nHAX  gana y guarda "
     "el balón\nSUE  ayuda en cada tiro\n\nLa posición pesa: el Delantero\n"
     "pega más fuerte y el Portero\nataja el doble. ¡Acomódalos!"},
    {Kind::Text, "Cada jugada",
     "Tú y la CPU eligen táctica a\nla vez, sin verse:\n\n1. HAX: quién se "
     "lleva el balón\n2. ATK contra DEF: ¿pasa?\n3. Tiro contra el portero\n\n"
     "...y sale ¡GOOOL!, ¡ATAJADA!\no ¡CORTADA!"},
    {Kind::Cycle, "Las tácticas", nullptr},
    {Kind::Quiz, "¡Pruébalo! 1 de 2", nullptr},
    {Kind::Quiz, "¡Pruébalo! 2 de 2", nullptr},
    {Kind::Text, "La CPU te estudia",
     "Si repites táctica, la CPU\naprende y te la contesta.\n¡Cambia y "
     "sorpréndela!\n\nParche no ataca: guarda el\nbalón y cierra huecos con "
     "HAX.\nÚsalo para cuidar la ventaja."},
    {Kind::Text, "¡A la cancha!",
     "Arma tu plantilla y presiona A\npara jugar.\n\n¿Quieres repasar? El "
     "tutorial\nsigue en la plantilla:\n\"¿Cómo se juega?\""},
};
constexpr uint8_t LESSON_COUNT = sizeof(LESSONS) / sizeof(LESSONS[0]);

using app_manager::Area;
using buttons::Id;
using gfx::Color;

enum class Phase : uint8_t {
  Tutorial,
  Squad,
  IrMenu,
  IrConnect,
  Pick,
  Shown,
  Final
};
enum class Verdict : uint8_t { None, Wrong, Right };

game::State<Phase> phase;
game::Timer resultTimer;
cup::Match match;
cup::Play last = {};
uint32_t nextSeed = 0;
uint32_t startMs = 0; // Inicio del partido: dur= en el log

// Copa por IR: el partido en curso es contra otro badge, no la CPU.
// mySide = cup_link::Session::mySide() (0 o 1, por dorsal) mientras dura;
// 0 fijo en un partido contra la CPU (mi plantilla siempre en squad[0]).
bool irMatch = false;
uint8_t mySide = 0;
uint8_t irChoice = 0; // IrMenu: 0 = Buscar, 1 = Esperar

// Candidatos: mi estampa y las de asistente del álbum (índice de album::at),
// de más a menos estadísticas. slot[] apunta a candidates[] o es BENCH.
uint16_t candidates[MAX_CANDIDATES];
size_t candidateCount = 0;
int16_t slot[cup::SQUAD];
uint8_t selectedSlot = 0;
uint8_t tactic = cup::ATTACK;
char names[2][cup::SQUAD][NAME_BYTES];
uint8_t lesson = 0;
uint8_t quizCpu[2];   // Táctica de la CPU en cada reto del tutorial
uint8_t quizPick = 0; // Respuesta seleccionada
Verdict verdict = Verdict::None;
bool played = false; // Ya jugó la Copa alguna vez (cup.bin = PLAYED)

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

// Formación fija: el lugar i juega la posición i (como la CPU), no la de la
// estampa; así se elige la posición acomodando al jugador.
cup::Player slotPlayer(uint8_t i) {
  static_assert(cup::SQUAD == cup::POSITION_COUNT, "un lugar por posición");
  cup::Player p = {{0, 0, 0, 0}, i};
  if (const card::Card *c = slotCard(i)) {
    memcpy(p.stats, c->stats, sizeof(p.stats));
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

// En la portería (lugar 0) el de más DEF y luego los de más estadísticas;
// suplentes si faltan.
void autoSquad() {
  int16_t keeper = 0;
  for (size_t i = 1; i < candidateCount; ++i) {
    if (cardOf(candidates[i])->stats[card::DEF] >
        cardOf(candidates[keeper])->stats[card::DEF]) {
      keeper = i;
    }
  }
  uint8_t next = 0;
  slot[next++] = keeper;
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

void markPlayed() {
  if (!played) {
    played = true;
    if (!storage::save(FILE_NAME, FILE_VERSION, &PLAYED, sizeof(PLAYED))) {
      LOG_W(TAG, "no se guardó %s", FILE_NAME);
    }
  }
}

void startMatch() {
  irMatch = false;
  mySide = 0; // Contra la CPU mi plantilla siempre es el lado 0
  const uint32_t seed = nextSeed != 0 ? nextSeed : esp_random();
  nextSeed = 0;
  startMs = millis();
  markPlayed();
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

// Copa por IR: mi plantilla y nombres para cup_link::Session::begin().
// Deben vivir mientras dure la búsqueda o el intercambio (se copian al
// resolver el lado): estado del módulo, no locales de la función.
cup::Squad irMySquad = {};
cup_link::Session::Names irMyNames = {};

void beginIrSession() {
  irMySquad = mySquad();
  for (uint8_t i = 0; i < cup::SQUAD; ++i) {
    char buf[NAME_BYTES]; // Con NUL (cup_app::NAME_BYTES, no cup_link::)
    slotName(i, buf);
    const size_t n = strnlen(buf, cup_link::NAME_BYTES);
    memcpy(irMyNames[i], buf, n);
    memset(irMyNames[i] + n, 0, cup_link::NAME_BYTES - n);
  }
  ir_link::cupBegin(identity::badgeNo(), irMySquad, irMyNames);
}

// Idle tras un error (no encontrado, conexión perdida): A = "Reintentar".
bool irFailed(const cup_link::Session &link) {
  return link.state() == cup_link::State::Idle &&
         link.result() != cup_link::Result::None &&
         link.result() != cup_link::Result::Ok;
}

// Buscar o Esperar según irChoice (menú o Reintentar).
void startIrConnect() {
  beginIrSession();
  if (irChoice == 0) {
    ir_link::cupSearch();
  } else {
    ir_link::cupSetListening(true);
  }
  enter(Phase::IrConnect);
}

void startIrMatch() {
  cup_link::Session &link = ir_link::cupSession();
  led_fx::stop(); // El radar de la búsqueda
  irMatch = true;
  mySide = link.mySide();
  startMs = millis();
  markPlayed();
  for (uint8_t side = 0; side < 2; ++side) {
    for (uint8_t i = 0; i < cup::SQUAD; ++i) {
      strlcpy(names[side][i], link.nameOf(side, i), NAME_BYTES);
    }
  }
  match.start(link.squadOf(0), link.squadOf(1), link.seed());
  tactic = cup::ATTACK;
  LOG_I(TAG, "partido por ir semilla=%lu lado=%u rival=%u",
        static_cast<unsigned long>(link.seed()), mySide, link.peerBadgeNo());
  logSquad(0);
  logSquad(1);
  enter(Phase::Pick);
}

const char *opponentLabel() { return irMatch ? "Rival" : "CPU"; }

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

// t0/t1 = táctica del lado 0 y del lado 1 (como match.squad[]): el que las
// llama ya las puso en ese orden, sea la CPU (playTurn) o cup_link
// (tick(), tras takePlay()).
void resolvePlay(cup::Tactic t0, cup::Tactic t1) {
  last = match.play(t0, t1);
  LOG_I(TAG,
        "jugada %u tu=%u cpu=%u balon=%u %s actor=%u rival=%u "
        "marcador=%u-%u",
        last.number + 1, last.tactic[0], last.tactic[1], last.ball,
        outcomeName(last.outcome), last.actor, last.rival, match.stats.goals[0],
        match.stats.goals[1]);
  if (last.outcome == cup::Outcome::Goal) {
    led_fx::play(last.ball == mySide ? led_fx::Effect::Goal
                                     : led_fx::Effect::Error);
  }
  resultTimer.start(millis(), cfg::game::CUP_RESULT_MS);
  enter(Phase::Shown);
}

void playTurn() { // Contra la CPU
  resolvePlay(static_cast<cup::Tactic>(tactic), match.cpuTactic());
}

void submitIrTactic() {
  ir_link::cupSession().submitTactic(static_cast<cup::Tactic>(tactic),
                                     millis());
  app_manager::invalidate(); // "Esperando al rival..." en drawPick()
}

void finish() {
  const cup::Stats &s = match.stats;
  const int w = match.winner();
  const uint8_t rivalSide = 1 - mySide;
  LOG_I(TAG,
        "fin %s %u-%u dur=%lus semilla=%lu posesion=%u-%u tiros=%u-%u "
        "atajadas=%u-%u cortadas=%u-%u",
        w == static_cast<int>(mySide)      ? "ganado"
        : w == static_cast<int>(rivalSide) ? "perdido"
                                           : "empate",
        s.goals[0], s.goals[1],
        static_cast<unsigned long>((millis() - startMs) / 1000),
        static_cast<unsigned long>(match.seed()), s.ball[0], s.ball[1],
        s.shots[0], s.shots[1], s.saves[0], s.saves[1], s.blocks[0],
        s.blocks[1]);
  if (w != static_cast<int>(rivalSide)) {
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

// --- Tutorial ----------------------------------------------------------------
uint8_t quizIndex() {
  uint8_t n = 0;
  for (uint8_t i = 0; i < lesson; ++i) {
    n += LESSONS[i].kind == Kind::Quiz;
  }
  return n;
}

cup::Tactic quizTactic() {
  return static_cast<cup::Tactic>(quizCpu[quizIndex()]);
}

void showLesson(uint8_t n) {
  lesson = n;
  verdict = Verdict::None;
  if (LESSONS[n].kind == Kind::Quiz) {
    quizPick = quizTactic(); // Empieza en el empate: hay que moverse
  }
  enter(Phase::Tutorial);
}

// Dos retos distintos en cada vuelta, para que repetirlo no sea memorizar.
void startTutorial() {
  quizCpu[0] = esp_random() % cup::TACTIC_COUNT;
  quizCpu[1] = (quizCpu[0] + 1 + esp_random() % (cup::TACTIC_COUNT - 1)) %
               cup::TACTIC_COUNT;
  LOG_I(TAG, "tutorial");
  showLesson(0);
}

void endTutorial(bool done) {
  LOG_I(TAG, "tutorial %s en %u de %u", done ? "terminado" : "saltado",
        lesson + 1, LESSON_COUNT);
  if (!storage::exists(FILE_NAME) &&
      !storage::save(FILE_NAME, FILE_VERSION, &SEEN, sizeof(SEEN))) {
    LOG_W(TAG, "no se guardó %s", FILE_NAME);
  }
  selectedSlot = 0;
  enter(Phase::Squad);
}

void judgeQuiz() {
  const cup::Tactic cpu = quizTactic();
  const int e = cup::edge(static_cast<cup::Tactic>(quizPick), cpu);
  verdict = e > 0 ? Verdict::Right : Verdict::Wrong;
  led_fx::play(e > 0 ? led_fx::Effect::Goal : led_fx::Effect::Error);
  LOG_I(TAG, "reto %u cpu=%u tu=%u %s", quizIndex() + 1, cpu, quizPick,
        e > 0 ? "bien" : "mal");
  app_manager::invalidate();
}

// B salta, Izq regresa; en un reto A responde hasta acertar.
bool onTutorialEvent(Id id) {
  if (id == Id::B) {
    endTutorial(false);
    return true;
  }
  if (id == Id::Left) {
    if (lesson > 0) {
      showLesson(lesson - 1);
    }
    return true;
  }
  if (LESSONS[lesson].kind == Kind::Quiz && verdict != Verdict::Right) {
    if (id == Id::Up || id == Id::Down) {
      quizPick = (quizPick + (id == Id::Up ? cup::TACTIC_COUNT - 1 : 1)) %
                 cup::TACTIC_COUNT;
      verdict = Verdict::None;
      app_manager::invalidate();
    } else if (id == Id::A) {
      judgeQuiz();
    }
    return true;
  }
  if (id == Id::A || id == Id::Right) {
    if (lesson + 1 < LESSON_COUNT) {
      showLesson(lesson + 1);
    } else {
      endTutorial(true);
    }
  }
  return true;
}

void onEnter() {
  irMatch = false;
  buildCandidates();
  autoSquad();
  selectedSlot = 0;
  uint16_t version = 0;
  uint8_t progress = 0;
  played = storage::load(FILE_NAME, version, &progress, sizeof(progress)) ==
               sizeof(progress) &&
           progress == PLAYED;
  if (storage::exists(FILE_NAME)) {
    enter(Phase::Squad);
  } else {
    startTutorial();
  }
}

// Renglón en pantalla de cada opción de la plantilla: sin partidos,
// "¿Cómo se juega?" va arriba de los jugadores (drawSquad).
uint8_t shownRow(uint8_t slot) {
  if (played || slot == IR_ROW) {
    return slot;
  }
  return slot == TUTORIAL_ROW ? 0 : slot + 1;
}

uint8_t slotAtRow(uint8_t row) {
  if (played || row == IR_ROW) {
    return row;
  }
  return row == 0 ? TUTORIAL_ROW : row - 1;
}

bool onEvent(const Event &event) {
  if (event.type != EventType::ButtonPressed) {
    return false;
  }
  const auto id = static_cast<Id>(event.source);
  const bool vertical = id == Id::Up || id == Id::Down;
  switch (phase.get()) {
  case Phase::Tutorial:
    return onTutorialEvent(id);
  case Phase::Squad:
    if (vertical) {
      constexpr uint8_t ROWS = IR_ROW + 1;
      const uint8_t row =
          (shownRow(selectedSlot) + (id == Id::Up ? ROWS - 1 : 1)) % ROWS;
      selectedSlot = slotAtRow(row);
    } else if (id == Id::Left || id == Id::Right) {
      if (selectedSlot == TUTORIAL_ROW || selectedSlot == IR_ROW) {
        return true;
      }
      cycleSlot(id == Id::Left ? -1 : 1);
    } else if (id == Id::A) {
      if (selectedSlot == TUTORIAL_ROW) {
        startTutorial();
      } else if (selectedSlot == IR_ROW) {
        irChoice = 0;
        enter(Phase::IrMenu);
      } else {
        startMatch();
      }
      return true;
    } else {
      return false;
    }
    app_manager::invalidate();
    return true;
  case Phase::IrMenu:
    if (vertical) {
      irChoice = 1 - irChoice; // Solo hay 2: Buscar / Esperar
      app_manager::invalidate();
      return true;
    }
    if (id == Id::A) {
      startIrConnect();
      return true;
    }
    if (id == Id::B) {
      enter(Phase::Squad); // No llegó a buscar/escuchar: nada que cancelar
      return true;
    }
    return false;
  case Phase::IrConnect:
    if (id == Id::B) {
      ir_link::cupCancel();
      ir_link::cupSetListening(false);
      enter(Phase::Squad);
    } else if (id == Id::A && irFailed(ir_link::cupSession())) {
      startIrConnect(); // Reintentar con la misma opción (Buscar/Esperar)
    }
    return true; // Ignora los demás botones mientras busca o intercambia
  case Phase::Pick:
    if (vertical) {
      if (irMatch && !ir_link::cupSession().needTactic()) {
        return true; // Ya sometí la mía: no se puede cambiar
      }
      tactic = (tactic + (id == Id::Up ? cup::TACTIC_COUNT - 1 : 1)) %
               cup::TACTIC_COUNT;
      app_manager::invalidate();
      return true;
    }
    if (id == Id::A) {
      if (irMatch) {
        if (ir_link::cupSession().needTactic()) {
          submitIrTactic();
        }
      } else {
        playTurn();
      }
      return true;
    }
    if (irMatch && id == Id::B) {
      ir_link::cupCancel();
      irMatch = false;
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
      if (irMatch) {
        irMatch = false;
        enter(Phase::Squad); // La revancha por IR se vuelve a buscar
      } else {
        startMatch();
      }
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
  const cup_link::Session &link = ir_link::cupSession();
  if (irMatch && link.state() != cup_link::State::Exchanging &&
      link.result() != cup_link::Result::Ok) {
    // El rival se fue o cerró la Copa a media partida (Timeout/Cancelled):
    // IrConnect muestra por qué y B regresa a la plantilla.
    LOG_I(TAG, "partido por ir cortado (%s) en la jugada %u",
          ir_session::resultName(link.result()), match.played);
    irMatch = false;
    led_fx::play(led_fx::Effect::Error);
    enter(Phase::IrConnect);
    return;
  }
  if (irMatch && phase.is(Phase::Pick)) {
    // Esperando al rival, sin botones: que no se regrese sola al gafete
    // (cfg::ui::IDLE_ROOT_MS), como wifi_setup mientras dura la búsqueda.
    if (!link.needTactic()) {
      app_manager::holdOpen();
    }
    cup::Tactic side0, side1;
    if (ir_link::cupSession().takePlay(side0, side1, millis())) {
      resolvePlay(side0, side1);
    }
  } else if (phase.is(Phase::IrConnect)) {
    // Buscando/escuchando/intercambiando; con el resultado (no se encontró,
    // se perdió) regresa sola al gafete como cualquier pantalla.
    if (link.state() != cup_link::State::Idle) {
      app_manager::holdOpen();
    }
    // Plantillas y semilla listas: no hay evento propio (el intercambio
    // termina con Result::Ok hasta la última jugada), así que se sondea.
    if (link.state() == cup_link::State::Exchanging && link.ready()) {
      startIrMatch();
    }
  }
}

// --- Dibujo ------------------------------------------------------------------
void drawRight(gfx::Framebuffer &fb, int16_t right, int16_t y, const char *text,
               Color ink = Color::Black) {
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
  snprintf(title, sizeof(title), "Tú %u - %u %s", match.stats.goals[mySide],
           match.stats.goals[1 - mySide], opponentLabel());
  return theme::drawTitle(fb, area, title);
}

void drawSquad(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Copa: plantilla");
  const bool help = selectedSlot == TUTORIAL_ROW;
  const bool ir = selectedSlot == IR_ROW;
  body = theme::drawSoftkeys(fb, body, help || ir ? "Ver" : "Jugar", "Atrás");
  const int16_t row = theme::FONT.lineHeight;
  const int16_t right = body.x + body.w - 2;
  char text[40];
  int16_t y = body.y;
  // Sin partidos, arriba (shownRow).
  const auto helpRow = [&] {
    fb.drawText(body.x + 2, y, "¿Cómo se juega?", theme::FONT,
                listRow(fb, body, y, help));
    y += row;
  };
  if (!played) {
    helpRow();
  }
  for (uint8_t i = 0; i < cup::SQUAD; ++i, y += row) {
    const Color ink = listRow(fb, body, y, i == selectedSlot);
    slotName(i, text);
    fb.drawText(body.x + 2, y, text, theme::FONT, ink);
    drawRight(fb, right, y, card::positionName(slotPlayer(i).position), ink);
  }
  if (played) {
    helpRow();
  }
  fb.drawText(body.x + 2, y, "Copa con otro badge", theme::FONT,
              listRow(fb, body, y, ir));
  y += row;

  y += row / 2;
  if (help) {
    theme::drawCentered(fb, body, y + row / 2, "Tutorial con retos");
  } else if (ir) {
    theme::drawCentered(fb, body, y + row / 2, "Partido contra otro badge");
  } else {
    const cup::Player p = slotPlayer(selectedSlot);
    snprintf(text, sizeof(text), "Posición: %s",
             card::positionName(p.position));
    theme::drawCentered(fb, body, y, text);
    snprintf(text, sizeof(text), "ATK %u DEF %u HAX %u SUE %u", p.stats[0],
             p.stats[1], p.stats[2], p.stats[3]);
    theme::drawCentered(fb, body, y + row, text);
  }
  y += row * 5 / 2;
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
  snprintf(
      text, sizeof(text), "%s %s",
      s.players[k].position == cup::KEEPER ? "Ataja" : "Sin portero:", name);
  theme::drawCentered(fb, body, y, text);

  const int16_t bottom = body.y + body.h;
  snprintf(text, sizeof(text), "Álbum: %u estampas",
           static_cast<unsigned>(candidateCount - 1));
  theme::drawCentered(fb, body, bottom - 2 * row, text);
  if (!help && !ir) {
    theme::drawCentered(fb, body, bottom - row, "Izq/Der cambia al jugador");
  }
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
  fb.drawText(left + pitch.w + 5, labelY, opponentLabel(), theme::FONT,
              Color::Black);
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
  theme::drawSprite(fb, cx + (last.ball == mySide ? toward : -toward), cy,
                    theme::SPRITE_BALL_FAR);
}

void drawPick(gfx::Framebuffer &fb, const Area &area) {
  const bool waiting = irMatch && !ir_link::cupSession().needTactic();
  Area body = scoreTitle(fb, area);
  body = theme::drawSoftkeys(fb, body, waiting ? nullptr : "Jugar", "Salir");
  const int16_t row = theme::FONT.lineHeight;
  char text[40];
  snprintf(text, sizeof(text), "%s tiempo · jugada %u de %u",
           match.half() == 0 ? "1er" : "2º", match.played % cup::HALF_PLAYS + 1,
           cup::HALF_PLAYS);
  theme::drawCentered(fb, body, body.y + 2, text);
  int16_t y = body.y + 2 * row;
  for (uint8_t t = 0; t < cup::TACTIC_COUNT; ++t, y += row) {
    const Color ink = listRow(fb, body, y, t == tactic);
    fb.drawText(body.x + 2, y, TACTICS[t].name, theme::FONT, ink);
  }
  if (waiting) {
    theme::drawCentered(fb, body, y + row / 2, "Esperando al rival...");
  } else {
    fb.drawText(body.x + 2, y + row / 2, TACTICS[tactic].hint, theme::FONT,
                Color::Black);
  }
  drawField(fb, body);
}

void drawShown(gfx::Framebuffer &fb, const Area &area) {
  Area body = scoreTitle(fb, area);
  body = theme::drawSoftkeys(fb, body, "Seguir", "Salir");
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
    strlcpy(line2,
            a == mySide ? "(tu equipo)"
            : irMatch   ? "(el rival)"
                        : "(la CPU)",
            sizeof(line2));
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
  snprintf(text, sizeof(text), "Tú: %s", TACTICS[last.tactic[mySide]].name);
  theme::drawCentered(fb, body, y, text);
  snprintf(text, sizeof(text), "%s: %s", opponentLabel(),
           TACTICS[last.tactic[1 - mySide]].name);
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
  body =
      theme::drawSoftkeys(fb, body, irMatch ? "Seguir" : "Otra vez", "Salir");
  const cup::Stats &s = match.stats;
  const gfx::Font &big = gfx::FONT_12X24B;
  const int16_t row = theme::FONT.lineHeight;
  const int w = match.winner();
  const uint8_t rivalSide = 1 - mySide;
  char text[48];
  int16_t y = body.y + 2;
  snprintf(text, sizeof(text), "%s %u-%u",
           w == static_cast<int>(mySide)      ? "¡GANASTE!"
           : w == static_cast<int>(rivalSide) ? "PERDISTE"
                                              : "EMPATE",
           s.goals[mySide], s.goals[rivalSide]);
  theme::drawCentered(fb, body, y, text, Color::Black, big);
  y += big.lineHeight + 4;

  drawRight(fb, body.x + body.w * 3 / 4 - 8, y, "Tú");
  drawRight(fb, body.x + body.w - 4, y, opponentLabel());
  y += row;
  const unsigned plays = s.ball[0] + s.ball[1];
  const unsigned mine =
      plays != 0 ? (s.ball[mySide] * 100 + plays / 2) / plays : 0;
  statRow(fb, body, y, "Posesión", mine, plays != 0 ? 100 - mine : 0, "%");
  statRow(fb, body, y += row, "Tiros", s.shots[mySide], s.shots[rivalSide]);
  statRow(fb, body, y += row, "Atajadas", s.saves[mySide], s.saves[rivalSide]);
  statRow(fb, body, y += row, "Cortadas", s.blocks[mySide],
          s.blocks[rivalSide]);
  y += row + 4;

  // Mis goleadores, mientras quepan en dos renglones.
  if (s.goals[mySide] == 0) {
    return;
  }
  fb.drawText(body.x + 4, y, "Goles:", theme::FONT, Color::Black);
  int16_t x = body.x + 4 + gfx::Framebuffer::textWidth("Goles: ", theme::FONT);
  const int16_t right = body.x + body.w - 4;
  for (uint8_t i = 0; i < cup::SQUAD; ++i) {
    const uint8_t n = s.scored[mySide][i];
    if (n == 0) {
      continue;
    }
    snprintf(text, sizeof(text), n > 1 ? "%s (%u)" : "%s", names[mySide][i], n);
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

// Reto: la CPU enseña su táctica y hay que elegir la que le gana.
void drawQuiz(gfx::Framebuffer &fb, const Area &body) {
  const int16_t row = theme::FONT.lineHeight;
  const cup::Tactic cpu = quizTactic();
  int16_t y = body.y + 2;
  theme::drawCentered(fb, body, y, "La CPU va a jugar:");
  y += row + 2;
  const char *cpuName = TACTICS[cpu].name;
  const gfx::Font &big = theme::fitFont(cpuName, body.w - 8, 24);
  theme::drawCentered(fb, body, y, cpuName, Color::Black, big);
  y += big.lineHeight + 2;
  theme::drawCentered(fb, body, y, "¿Qué táctica le gana?");
  y += row + 2;
  for (uint8_t t = 0; t < cup::TACTIC_COUNT; ++t, y += row) {
    fb.drawText(body.x + 2, y, TACTICS[t].name, theme::FONT,
                listRow(fb, body, y, t == quizPick));
  }
  y += 4;
  char line[40];
  switch (verdict) {
  case Verdict::None:
    fb.drawText(body.x + 2, y, TACTICS[quizPick].hint, theme::FONT,
                Color::Black);
    break;
  case Verdict::Wrong:
    theme::drawCentered(fb, body, y,
                        cup::edge(static_cast<cup::Tactic>(quizPick), cpu) < 0
                            ? "¡CORTADA! Esa pierde."
                            : "Empate: ninguna gana.");
    theme::drawCentered(fb, body, y + row, "Lee la pista y prueba otra.");
    break;
  case Verdict::Right:
    snprintf(line, sizeof(line), "¡GOOOL! %s", TACTICS[quizPick].name);
    theme::drawCentered(fb, body, y, line);
    snprintf(line, sizeof(line), "le gana a %s.", cpuName);
    theme::drawCentered(fb, body, y + row, line);
    break;
  }
}

// El ciclo sale de cup::beats(): Atacar > Parche > Presionar > ... > Atacar.
void drawCycle(gfx::Framebuffer &fb, const Area &body) {
  const int16_t row = theme::FONT.lineHeight;
  char line[48];
  int16_t y = body.y + 4;
  theme::drawCentered(fb, body, y, "Como piedra, papel o tijera:");
  y += row + 6;
  cup::Tactic t = cup::ATTACK;
  for (uint8_t i = 0; i < cup::TACTIC_COUNT; ++i, y += row) {
    snprintf(line, sizeof(line), "%s > %s", TACTICS[t].name,
             TACTICS[cup::beats(t)].name);
    theme::drawCentered(fb, body, y, line);
    t = cup::beats(t);
  }
  y += 6;
  snprintf(line, sizeof(line), "La que gana suma +%u %% a su",
           cup::EDGE_PERCENT);
  theme::drawCentered(fb, body, y, line);
  theme::drawCentered(fb, body, y += row, "control y a su ataque.");
  theme::drawCentered(fb, body, y += row + 6, "En el partido, la pista de");
  theme::drawCentered(fb, body, y += row, "cada táctica te lo recuerda.");
}

void drawTutorial(gfx::Framebuffer &fb, const Area &area) {
  const Lesson &l = LESSONS[lesson];
  const bool asking = l.kind == Kind::Quiz && verdict != Verdict::Right;
  char title[32];
  snprintf(title, sizeof(title), "%u/%u %s", lesson + 1, LESSON_COUNT, l.title);
  Area body = theme::drawTitle(fb, area, title);
  body = theme::drawSoftkeys(fb, body, asking ? "Elegir" : "Seguir", "Saltar");
  switch (l.kind) {
  case Kind::Quiz:
    drawQuiz(fb, body);
    return; // Izq/Der no se anuncian: arriba/abajo eligen
  case Kind::Cycle:
    drawCycle(fb, body);
    break;
  case Kind::Text: {
    int16_t y = body.y + 4;
    if (lesson == 0) {
      constexpr int16_t SCALE = 2;
      theme::drawIcon(fb, body.x + (body.w - theme::ICON_SIZE * SCALE) / 2, y,
                      theme::ICON_TROPHY, SCALE, Color::Black);
      y += theme::ICON_SIZE * SCALE + 6;
    }
    fb.drawText(body.x + 4, y, l.text, theme::FONT, Color::Black);
    break;
  }
  }
  theme::drawCentered(fb, body, body.y + body.h - theme::FONT.lineHeight,
                      lesson > 0 ? "Izq: atrás · Der: sigue" : "Der: sigue");
}

// Qué pasa y, abajo, qué hacer: el rival elige la otra opción del menú.
void irStatusLines(cup_link::State state, cup_link::Result result,
                   const char *&line1, const char *&line2) {
  const char *other = irChoice == 0 ? "Que tu rival elija Esperar"
                                    : "Que tu rival elija Buscar";
  line2 = "";
  switch (state) {
  case cup_link::State::Searching:
    line1 = "Buscando...";
    line2 = other;
    return;
  case cup_link::State::Listening:
    line1 = "Esperando...";
    line2 = other;
    return;
  case cup_link::State::Exchanging:
    line1 = "Intercambiando plantillas...";
    return;
  default:
    break;
  }
  switch (result) {
  case cup_link::Result::NotFound:
    line1 = "No se encontró otro badge";
    line2 = other;
    return;
  case cup_link::Result::Timeout:
    line1 = "Se perdió la conexión";
    line2 = "Junta más las puntas";
    return;
  case cup_link::Result::Rejected:
    line1 = "Datos del rival no válidos";
    line2 = "Junta más las puntas";
    return;
  case cup_link::Result::Cancelled:
    line1 = "Cancelado";
    return;
  default:
    line1 = "";
    return;
  }
}

const char *irOptionLabel(size_t i, char *) {
  return i == 0 ? "Buscar otro badge" : "Esperar a otro badge";
}

void drawIrMenu(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Copa con otro badge");
  body = theme::drawSoftkeys(fb, body, "Elegir", "Atrás");
  const int16_t row = theme::FONT.lineHeight;
  size_t top = 0; // Caben las 2
  const int16_t y = theme::drawList(fb,
                                    {body.x, static_cast<int16_t>(body.y + row),
                                     body.w, 2 * cfg::ui::LIST_ROW_H},
                                    2, irChoice, top, irOptionLabel)
                        .y;
  theme::drawCentered(fb, body, y + row, "Uno elige Buscar y el otro");
  theme::drawCentered(fb, body, y + 2 * row, "Esperar. Junten las puntas");
  theme::drawCentered(fb, body, y + 3 * row, "de arriba de los badges.");
}

void drawIrConnect(gfx::Framebuffer &fb, const Area &area) {
  const cup_link::Session &link = ir_link::cupSession();
  Area body = theme::drawTitle(fb, area, "Copa con otro badge");
  body = theme::drawSoftkeys(
      fb, body, irFailed(link) ? "Reintentar" : nullptr,
      link.state() == cup_link::State::Idle ? "Atrás" : "Cancelar");
  const char *line1;
  const char *line2;
  irStatusLines(link.state(), link.result(), line1, line2);
  const int16_t row = theme::FONT.lineHeight;
  const int16_t y = body.y + (body.h - 2 * row) / 2;
  theme::drawCentered(fb, body, y, line1);
  theme::drawCentered(fb, body, y + row, line2);
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  switch (phase.get()) {
  case Phase::Tutorial:
    drawTutorial(fb, area);
    break;
  case Phase::Squad:
    drawSquad(fb, area);
    break;
  case Phase::IrMenu:
    drawIrMenu(fb, area);
    break;
  case Phase::IrConnect:
    drawIrConnect(fb, area);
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

// Independiente de qué app está arriba (como ir_share::onLinkChanged): solo
// actúa mientras la Copa está abierta y en Phase::IrConnect (LEDs y texto;
// el partido lo arranca tick() en cuanto la sesión está ready()).
void onCupLinkChanged(const Event &event, void *) {
  if (app_manager::at(app_manager::depth() - 1) != &APP ||
      !phase.is(Phase::IrConnect)) {
    return;
  }
  const auto state = static_cast<cup_link::State>(event.source);
  const auto result = static_cast<cup_link::Result>(event.value);
  if (state == cup_link::State::Searching ||
      state == cup_link::State::Exchanging) {
    if (led_fx::current() != led_fx::Effect::Radar) {
      led_fx::play(led_fx::Effect::Radar);
    }
  } else if (result != cup_link::Result::None) {
    led_fx::play(led_fx::Effect::Error);
  } else if (led_fx::current() == led_fx::Effect::Radar) {
    led_fx::stop();
  }
  app_manager::invalidate();
}

} // namespace

void setSeed(uint32_t value) { nextSeed = value; }

bool resetTutorial() {
  return !storage::exists(FILE_NAME) || storage::remove(FILE_NAME);
}

bool init() {
  return event_bus::subscribe(EventType::CupLinkChanged, onCupLinkChanged);
}

namespace {
// B en el resultado/final, IDLE_ROOT_MS o "Borrar datos": sin esto la sesión
// seguiría en Exchanging (y con power::Hold::Ir) sin nadie que juegue.
void onExit() {
  ir_link::cupCancel();
  ir_link::cupSetListening(false);
  irMatch = false;
  if (led_fx::current() == led_fx::Effect::Radar) {
    led_fx::stop();
  }
}
} // namespace

const app_manager::App APP = {"copa",  false, onEnter, onExit,
                              onEvent, draw,  tick};

} // namespace cup_app
