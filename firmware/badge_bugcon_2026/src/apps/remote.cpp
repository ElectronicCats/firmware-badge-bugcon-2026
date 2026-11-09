/**
 * @file remote.cpp
 * @brief Marcas, botones, captura y repetición del control remoto universal.
 */
#include "remote.h"

#include <Arduino.h>
#include <string.h>

#include "../config/badge_config.h"
#include "../peripherals/ir_receiver.h"
#include "../services/ir_link.h"
#include "../services/ir_protocol.h"
#include "../services/ir_remote.h"
#include "../ui/keyboard.h"
#include "../ui/led_fx.h"
#include "../ui/theme.h"
#include "../utils/log.h"

namespace remote {
namespace {

constexpr const char *TAG = "remote";

using app_manager::Area;
using buttons::Id;
using gfx::Color;

constexpr uint8_t BRANDS = ir_remote::BRANDS;
constexpr uint8_t BUTTONS = ir_remote::BUTTONS;
constexpr uint8_t ADD_ROW = 0xFF; // Renglón "+ Agregar marca"
static_assert(ir_remote::NAME_BYTES == keyboard::MAX_BYTES,
              "el nombre de la marca se escribe con el teclado");

// Learn → Result ("Código leído") → Discard ("¿Descartar este código?"):
// la captura vive en `durations` hasta Guardar o Descartar.
// Options: las de un botón (desde Buttons) o de una marca propia (Brands).
enum class Screen : uint8_t {
  Brands,
  Buttons,
  Learn,
  Result,
  Discard,
  Delete,
  Options
};
const char *const BUTTON_OPTIONS[] = {"Aprender de nuevo", "Borrar botón"};
const char *const BRAND_OPTIONS[] = {"Renombrar", "Borrar marca"};
constexpr uint8_t OPTIONS = 2;
constexpr leds::Color READ_TAP = {0, 255, 255}; // Cian por trama, como Flipper
constexpr leds::Color DONE_TAP = {0, 255, 0};   // Verde: ya se leyó
constexpr uint32_t TAP_GAP_MS = 80;             // Entre destellos
constexpr leds::Color SEND_FILL = {48, 0, 48};  // Magenta tenue al enviar

// Un solo búfer para aprender y para repetir: ir_transmitter::send() copia
// los tiempos al RMT, así que queda libre en cuanto sendCode() regresa.
uint16_t durations[cfg::remote::MAX_DURATIONS];
// Lo que se repite al sostener un botón reconocido (en crudo: `durations`,
// así que nada lo toca mientras ir_link::heldActive()).
uint16_t repeatDurations[ir_protocol::MAX_ENCODED];
bool sending = false;  // LEDs de envío encendidos
uint32_t sentAtMs = 0; // Inicio del envío, para el log
size_t length = 0;     // Tiempos capturados
uint8_t frames = 0;    // Tramas capturadas
uint32_t lastUs = 0;
uint32_t lastMs = 0;
uint32_t learnAt = 0;
uint32_t tapMs = 0;
ir_protocol::Message code = {}; // De la captura (pantalla Result)
// Toggle de RC5/RC6: cambia en cada pulsación nueva, como el encoder de
// Flipper (uno para todos los botones). La TV no toma dos seguidas como una.
bool toggle = false;

Screen screen = Screen::Brands;
uint8_t rows[BRANDS + 1]; // Marcas existentes y, si cabe otra, ADD_ROW
uint8_t rowCount = 0;
uint16_t masks[BRANDS] = {};         // Botones aprendidos por marca
const char *protocols[BUTTONS] = {}; // De la marca abierta; nullptr = vacío
uint8_t brandRow = 0;
uint8_t brand = 0; // La marca abierta
uint8_t button = 0;
uint8_t option = 0;        // Renglón de Options
bool brandOptions = false; // Options de la marca (si no, del botón)
size_t brandTop = 0;       // Primer renglón visible de cada lista
size_t buttonTop = 0;
bool aDown = false;    // A se presionó en esta pantalla (no al abrirla)
char message[64] = ""; // Un '\n' pone la 2.ª parte en el renglón de abajo
ir_link::Observer previous = nullptr; // La QA (y detrás, la consola)

bool learning() { return screen == Screen::Learn; }

// `durations` tiene una captura sin guardar: no se puede cargar otro botón.
bool holding() {
  return (learning() && frames > 0) || screen == Screen::Result ||
         screen == Screen::Discard;
}

bool isPress(const Event &event, Id id) {
  return event.type == EventType::ButtonPressed &&
         event.source == static_cast<uint8_t>(id);
}

bool is(const Event &event, EventType type, Id id) {
  return event.type == type && event.source == static_cast<uint8_t>(id);
}

uint8_t countBits(uint16_t mask) {
  uint8_t n = 0;
  for (; mask != 0; mask &= mask - 1) {
    ++n;
  }
  return n;
}

void say(const char *text) {
  snprintf(message, sizeof(message), "%s: %s", text,
           ir_remote::buttonName(button));
  app_manager::invalidate();
}

// Marcas fijas, luego las propias en su hueco y "+ Agregar marca" si queda.
void loadBrands() {
  ir_remote::learned(masks);
  rowCount = 0;
  bool room = false;
  for (uint8_t b = 0; b < BRANDS; ++b) {
    if (ir_remote::brandName(b) != nullptr) {
      rows[rowCount++] = b;
    } else {
      room = true;
    }
  }
  if (room) {
    rows[rowCount++] = ADD_ROW;
  }
  brandRow = min<uint8_t>(brandRow, rowCount - 1);
}

void openBrand(uint8_t b) {
  brand = b;
  button = 0;
  buttonTop = 0;
  for (uint8_t i = 0; i < BUTTONS; ++i) {
    const size_t n = (masks[b] >> i) & 1 ? ir_remote::load(b, i, durations) : 0;
    protocols[i] =
        n > 0 ? ir_protocol::decode(durations, n).variant->name : nullptr;
  }
  screen = Screen::Buttons;
  message[0] = '\0';
  app_manager::invalidate();
}

// El motivo de un ir_remote::NameError, encima de las teclas.
const char *nameError(int error) {
  switch (error) {
  case ir_remote::NAME_EMPTY:
    return "Escribe un nombre";
  case ir_remote::NAME_TAKEN:
    return "Ese nombre ya existe";
  case ir_remote::NAME_FULL:
    static_assert(cfg::remote::USER_BRANDS == 8, "cambia el texto");
    return "Ya hay 8 marcas tuyas";
  default:
    return "No se pudo guardar";
  }
}

// "Aparato N" con el primer N que no tenga otra marca.
void suggestName(char *out, size_t size) {
  for (unsigned n = 1;; ++n) {
    snprintf(out, size, "Aparato %u", n);
    bool taken = false;
    for (uint8_t b = 0; b < BRANDS && !taken; ++b) {
      const char *other = ir_remote::brandName(b);
      taken = other != nullptr && strcmp(other, out) == 0;
    }
    if (!taken) {
      return;
    }
  }
}

const char *addBrand(const char *name) {
  const int b = ir_remote::addBrand(name);
  if (b < 0) {
    return nameError(b);
  }
  LOG_I(TAG, "marca nueva %d %s", b, ir_remote::brandName(b));
  loadBrands();
  for (uint8_t i = 0; i < rowCount; ++i) {
    brandRow = rows[i] == b ? i : brandRow;
  }
  openBrand(b); // Lista para grabar sus botones
  return nullptr;
}

const char *renameBrand(const char *name) {
  const int b = ir_remote::renameBrand(brand, name);
  if (b < 0) {
    return nameError(b);
  }
  LOG_I(TAG, "marca renombrada %d %s", b, ir_remote::brandName(b));
  screen = Screen::Brands; // brandRow no cambia: el número es el mismo
  strlcpy(message, "Marca renombrada", sizeof(message));
  app_manager::invalidate();
  return nullptr;
}

void openOptions(bool ofBrand) {
  screen = Screen::Options;
  brandOptions = ofBrand;
  option = 0;
  aDown = false;
  message[0] = '\0';
  app_manager::invalidate();
}

void startLearning() {
  if (!ir_remote::hasRoom()) {
    strlcpy(message, "Memoria llena\nBorra una marca tuya", sizeof(message));
    led_fx::play(led_fx::Effect::Error);
    app_manager::invalidate();
    return;
  }
  screen = Screen::Learn;
  length = 0;
  frames = 0;
  learnAt = millis();
  LOG_I(TAG, "aprender %u %u", brand, button);
  led_fx::play(led_fx::Effect::Radar);
  app_manager::invalidate();
}

void stopLearning(const char *text, led_fx::Effect effect) {
  screen = Screen::Buttons;
  strlcpy(message, text, sizeof(message));
  if (effect == led_fx::Effect::None) {
    led_fx::stop();
  } else {
    led_fx::play(effect);
  }
  app_manager::invalidate();
}

// Nada se escribe hasta "Guardar": "Otra vez" o salir dejan el botón como
// estaba.
void finishLearning() {
  code = ir_protocol::decode(durations, length);
  LOG_I(TAG, "leido %u %u %s A=0x%lX C=0x%lX n=%u tramas=%u", brand, button,
        code.variant->name, static_cast<unsigned long>(code.address),
        static_cast<unsigned long>(code.command), static_cast<unsigned>(length),
        frames);
  screen = Screen::Result;
  message[0] = '\0';
  led_fx::tap(0, DONE_TAP);
  app_manager::invalidate();
}

void saveCode() {
  if (!ir_remote::save(brand, button, durations, length)) {
    LOG_W(TAG, "no se guardó %u %u", brand, button);
    strlcpy(message, "No se pudo guardar", sizeof(message));
    led_fx::play(led_fx::Effect::Error);
    app_manager::invalidate();
    return; // Sigue en Result: A lo intenta otra vez
  }
  masks[brand] |= 1u << button;
  protocols[button] = code.variant->name;
  LOG_I(TAG, "guardado %u %u %s", brand, button, protocols[button]);
  stopLearning("", led_fx::Effect::Goal);
  say("Guardado");
}

// "Probar": sale lo que se guardaría (como Send en Flipper): un código
// reconocido, con los tiempos limpios de su protocolo (reemplazan la captura:
// Guardar los reconoce igual); "Otro", la captura tal cual.
void tryCode() {
  const size_t n = ir_protocol::encode(code, toggle, durations);
  length = n > 0 ? n : length;
  if (ir_link::sendCode(durations, length, code.variant->carrierHz)) {
    toggle = !toggle;
    LOG_I(TAG, "probar %u %u %s", brand, button, code.variant->name);
    say("Enviado");
  } else {
    strlcpy(message, "Espera un momento", sizeof(message));
    app_manager::invalidate();
  }
}

// Llega en el despacho de eventos (ir_link), antes que tick().
void onIrFrame(const uint16_t *d, size_t n, ir_frame::Status status,
               const ir_frame::Frame &frame) {
  if (previous != nullptr) {
    previous(d, n, status, frame);
  }
  // Una trama BugBeam íntegra es de otro badge. Las de Panasonic y RC6 tienen
  // la forma de BugBeam con el CRC o el largo mal: esas sí se aprenden.
  if (!learning() || status == ir_frame::Status::Ok ||
      status == ir_frame::Status::BadVersion ||
      frames >= cfg::remote::MAX_FRAMES) {
    return;
  }
  n -= n % 2 == 0; // Termina en marca (un desborde del RX la puede cortar)
  if (frames == 0 && n < cfg::remote::MIN_DURATIONS) {
    return;
  }
  const uint32_t endUs = ir_receiver::lastFrameEndUs();
  uint32_t airUs = 0;
  for (size_t i = 0; i < n; ++i) {
    airUs += d[i];
  }
  if (length + (frames > 0) + n > cfg::remote::MAX_DURATIONS) {
    // Como el OVERRUN de Flipper: se descarta la captura entera, nunca una
    // pulsación recortada que la TV no reconocería.
    LOG_I(TAG, "muy largo %u %u", brand, button);
    stopLearning("Código muy largo", led_fx::Effect::Error);
    return;
  }
  if (frames > 0) {
    // Del fin de la trama anterior al inicio de esta. Se recorta a 65.5 ms
    // (uint16_t) como en services/ir_codes: la TV lo toma igual como botón
    // sostenido.
    const int32_t gapUs = static_cast<int32_t>(endUs - lastUs - airUs);
    durations[length++] = static_cast<uint16_t>(
        constrain(gapUs, static_cast<int32_t>(cfg::ir::FRAME_GAP_US), 0xFFFF));
  }
  for (size_t i = 0; i < n; ++i) {
    const int32_t trim =
        i % 2 == 0 ? -cfg::remote::MARK_TRIM_US : cfg::remote::MARK_TRIM_US;
    durations[length++] =
        static_cast<uint16_t>(constrain(d[i] + trim, 1, 0xFFFF));
  }
  ++frames;
  lastUs = endUs;
  lastMs = millis();
  if (frames == 1 || lastMs - tapMs >= TAP_GAP_MS) {
    tapMs = lastMs;
    led_fx::tap(frames - 1, READ_TAP);
  }
}

void tick() {
  // Uso diario: como un control de verdad, se queda abierto hasta B;
  // con la app arriba no hay deep sleep, solo light sleep.
  app_manager::holdOpen();
  if (sending && !ir_link::heldActive()) {
    sending = false;
    led_fx::stop();
    LOG_I(TAG, "fin %u %u %lums", brand, button,
          static_cast<unsigned long>(millis() - sentAtMs));
  }
  if (!learning()) {
    return;
  }
  const uint32_t now = millis();
  if (frames > 0 && (frames >= cfg::remote::MAX_FRAMES ||
                     now - lastMs >= cfg::remote::END_MS)) {
    finishLearning();
  } else if (frames == 0 && now - learnAt >= cfg::remote::LEARN_MS) {
    LOG_I(TAG, "sin código %u %u", brand, button);
    stopLearning("No llegó ningún código\nAcerca el control y repite",
                 led_fx::Effect::Error);
  }
}

void onEnter() {
  screen = Screen::Brands;
  message[0] = '\0';
  aDown = false;
  loadBrands();
}

// B sostenido (al gafete) también sale de Result sin preguntar: el botón
// conserva su código anterior.
void onExit() {
  // Nada se queda transmitiendo ni encendido sin la app (tick() ya no corre).
  ir_link::stopHeld();
  if (sending) {
    sending = false;
    led_fx::stop();
    LOG_I(TAG, "fin %u %u salir", brand, button);
  }
  if (learning() || holding()) {
    screen = Screen::Buttons;
    led_fx::stop();
  }
}

// ↑/↓ con vuelta; false si no era una flecha vertical.
bool move(const Event &event, uint8_t count, uint8_t &selected) {
  if (!isPress(event, Id::Up) && !isPress(event, Id::Down)) {
    return false;
  }
  selected = (selected + (isPress(event, Id::Up) ? count - 1 : 1)) % count;
  message[0] = '\0';
  app_manager::invalidate();
  return true;
}

bool onBrandsEvent(const Event &event) {
  const uint8_t row = rows[brandRow];
  if (move(event, rowCount, brandRow)) {
  } else if (isPress(event, Id::Right)) {
    if (row != ADD_ROW && ir_remote::isUserBrand(row)) {
      brand = row;
      openOptions(true);
    }
  } else if (isPress(event, Id::A)) {
    aDown = true;
  } else if (is(event, EventType::ButtonLongPress, Id::A) && aDown) {
    // En una marca fija o en "Agregar" no hay nada que borrar: al soltar A se
    // abre como con un toque.
    if (row != ADD_ROW && ir_remote::isUserBrand(row)) {
      aDown = false;
      brand = row;
      screen = Screen::Delete;
      app_manager::invalidate();
    }
  } else if (is(event, EventType::ButtonReleased, Id::A) && aDown) {
    aDown = false;
    if (row == ADD_ROW) {
      char name[ir_remote::NAME_BYTES + 1];
      suggestName(name, sizeof(name));
      keyboard::open(name, addBrand);
    } else {
      openBrand(row);
    }
  } else {
    return event.source == static_cast<uint8_t>(Id::A); // B: sale de la app
  }
  return true;
}

// A presionado empieza a enviar (sostenido repite) y soltarlo para, como un
// control. Un A antes de cfg::ir::CODE_GAP_MS desde el anterior se ignora
// sin mensaje, como en Flipper.
void pressButton() {
  if (send(brand, button, true)) {
    sending = true;
    sentAtMs = millis();
    led_fx::fill(SEND_FILL);
    say("Enviado");
  } else if (ir_link::state() == ir_session::State::Searching ||
             ir_link::state() == ir_session::State::Exchanging) {
    strlcpy(message, "IR ocupado", sizeof(message));
    app_manager::invalidate();
  }
}

bool onButtonsEvent(const Event &event) {
  if (move(event, BUTTONS, button)) {
  } else if (isPress(event, Id::B)) {
    ir_link::stopHeld();
    screen = Screen::Brands; // Las cuentas de la lista ya van al día
    message[0] = '\0';
    app_manager::invalidate();
  } else if (isPress(event, Id::Right)) {
    if (protocols[button] != nullptr && !ir_link::heldActive()) {
      openOptions(false);
    }
  } else if (isPress(event, Id::A)) {
    aDown = true;
    if (protocols[button] != nullptr) {
      pressButton();
    }
  } else if (is(event, EventType::ButtonReleased, Id::A) && aDown) {
    aDown = false;
    if (protocols[button] == nullptr) {
      startLearning();
    } else {
      ir_link::stopHeld();
    }
  } else {
    return event.source == static_cast<uint8_t>(Id::A);
  }
  return true;
}

bool onResultEvent(const Event &event) {
  if (isPress(event, Id::A)) {
    saveCode();
  } else if (isPress(event, Id::Right)) {
    tryCode();
  } else if (isPress(event, Id::B)) {
    screen = Screen::Discard;
    app_manager::invalidate();
  } else {
    return event.source == static_cast<uint8_t>(Id::A);
  }
  return true;
}

bool onDiscardEvent(const Event &event) {
  if (isPress(event, Id::A)) {
    LOG_I(TAG, "descartado %u %u", brand, button);
    startLearning();
  } else if (isPress(event, Id::B)) {
    screen = Screen::Result;
    app_manager::invalidate();
  } else {
    return event.source == static_cast<uint8_t>(Id::A);
  }
  return true;
}

void eraseButton() {
  const bool ok = ir_remote::erase(brand, button);
  LOG_I(TAG, "botón borrado %u %u %s", brand, button, ok ? "ok" : "error");
  if (!ok) {
    strlcpy(message, "No se pudo borrar", sizeof(message));
    led_fx::play(led_fx::Effect::Error);
    app_manager::invalidate();
    return;
  }
  masks[brand] &= ~(1u << button);
  protocols[button] = nullptr;
  screen = Screen::Buttons;
  led_fx::play(led_fx::Effect::Tap);
  say("Borrado");
}

// Un botón: Aprender de nuevo (A) · Borrar botón (A sostenido, como en
// Ajustes: un toque no borra). Una marca propia: Renombrar (teclado con su
// nombre) · Borrar marca (la confirmación de siempre). B regresa.
bool onOptionsEvent(const Event &event) {
  const bool erasing = !brandOptions && option == 1;
  if (move(event, OPTIONS, option)) {
  } else if (isPress(event, Id::B)) {
    screen = brandOptions ? Screen::Brands : Screen::Buttons;
    message[0] = '\0';
    app_manager::invalidate();
  } else if (isPress(event, Id::A)) {
    aDown = true;
  } else if (is(event, EventType::ButtonLongPress, Id::A) && aDown && erasing) {
    aDown = false;
    eraseButton();
  } else if (is(event, EventType::ButtonReleased, Id::A) && aDown) {
    aDown = false;
    if (erasing) {
      // Un toque no borra: la pista de abajo ya dice que hay que sostenerla.
    } else if (!brandOptions) {
      startLearning(); // Con la memoria llena se queda aquí con el aviso
    } else if (option == 0) {
      keyboard::open(ir_remote::brandName(brand), renameBrand);
    } else {
      screen = Screen::Delete;
      app_manager::invalidate();
    }
  } else {
    return event.source == static_cast<uint8_t>(Id::A);
  }
  return true;
}

bool onDeleteEvent(const Event &event) {
  if (isPress(event, Id::A)) {
    const bool ok = ir_remote::removeBrand(brand);
    LOG_I(TAG, "marca borrada %u %s", brand, ok ? "ok" : "error");
    loadBrands();
    screen = Screen::Brands;
    strlcpy(message, ok ? "Marca borrada" : "No se pudo borrar",
            sizeof(message));
    led_fx::play(ok ? led_fx::Effect::Tap : led_fx::Effect::Error);
  } else if (isPress(event, Id::B)) {
    screen = Screen::Brands;
  } else {
    return event.source == static_cast<uint8_t>(Id::A);
  }
  aDown = false;
  app_manager::invalidate();
  return true;
}

bool onEvent(const Event &event) {
  switch (screen) {
  case Screen::Learn:
    if (!isPress(event, Id::B)) {
      return event.source == static_cast<uint8_t>(Id::A);
    }
    LOG_I(TAG, "cancelado %u %u", brand, button);
    stopLearning("Cancelado", led_fx::Effect::None);
    return true;
  case Screen::Result:
    return onResultEvent(event);
  case Screen::Discard:
    return onDiscardEvent(event);
  case Screen::Delete:
    return onDeleteEvent(event);
  case Screen::Options:
    return onOptionsEvent(event);
  case Screen::Buttons:
    return onButtonsEvent(event);
  default:
    return onBrandsEvent(event);
  }
}

// Lista con desplazamiento: `label(i, right)` da el texto de la izquierda y
// llena `right` (alineado a la derecha). Debajo, el mensaje y `hint`.
void drawRows(gfx::Framebuffer &fb, const Area &body, size_t count,
              size_t selected, size_t &top,
              const char *(*label)(size_t i, char *right), const char *hint) {
  const int16_t line = theme::FONT.lineHeight;
  const int16_t row = line + 3;
  const size_t visible = max<int16_t>((body.h - 2 * line) / row, 1);
  if (selected < top) {
    top = selected;
  } else if (selected >= top + visible) {
    top = selected - visible + 1;
  }
  char right[24];
  for (size_t i = top; i < count && i < top + visible; ++i) {
    const int16_t y = body.y + (i - top) * row;
    Color ink = Color::Black;
    if (i == selected) {
      fb.fillRect(body.x, y, body.w, row, Color::Black);
      ink = Color::White;
    }
    right[0] = '\0';
    const int16_t textY = y + (row - line) / 2;
    fb.drawText(body.x + 4, textY, label(i, right), theme::FONT, ink);
    const int16_t w = gfx::Framebuffer::textWidth(right, theme::FONT);
    fb.drawText(body.x + body.w - w - 4, textY, right, theme::FONT, ink);
  }
  const int16_t y = body.y + visible * row + line / 4;
  char first[sizeof(message)];
  strlcpy(first, message, sizeof(first));
  char *second = strchr(first, '\n');
  if (second != nullptr) {
    *second++ = '\0';
    hint = second; // El qué hacer del mensaje va antes que la pista
  }
  theme::drawCentered(fb, body, y, first);
  theme::drawCentered(fb, body, y + line, hint);
}

const char *brandLabel(size_t i, char *right) {
  if (rows[i] == ADD_ROW) {
    return "+ Agregar marca";
  }
  if (masks[rows[i]] != 0) {
    sprintf(right, "%u bot.", countBits(masks[rows[i]]));
  }
  return ir_remote::brandName(rows[i]);
}

const char *buttonLabel(size_t i, char *right) {
  strcpy(right, protocols[i] ? "Guardado" : "Vacío");
  return ir_remote::buttonName(i);
}

void drawBrands(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Control remoto");
  const uint8_t row = rows[brandRow];
  body = theme::drawSoftkeys(fb, body, row == ADD_ROW ? "Agregar" : "Abrir",
                             "Atrás");
  drawRows(fb, body, rowCount, brandRow, brandTop, brandLabel,
           row != ADD_ROW && ir_remote::isUserBrand(row) ? "Derecha: opciones"
                                                         : "");
}

const char *optionLabel(size_t i, char *) {
  return (brandOptions ? BRAND_OPTIONS : BUTTON_OPTIONS)[i];
}

void drawOptions(gfx::Framebuffer &fb, const Area &area) {
  char title[40];
  if (brandOptions) {
    strlcpy(title, ir_remote::brandName(brand), sizeof(title));
  } else {
    snprintf(title, sizeof(title), "%s: %s", ir_remote::brandName(brand),
             ir_remote::buttonName(button));
  }
  Area body = theme::drawTitle(fb, area, title);
  const bool erasing = !brandOptions && option == 1;
  body = theme::drawSoftkeys(fb, body, erasing ? "Mantén: borrar" : "Elegir",
                             "Atrás");
  size_t top = 0;
  drawRows(fb, body, OPTIONS, option, top, optionLabel,
           erasing ? "Mantén A para borrar" : "");
}

void drawButtons(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, ir_remote::brandName(brand));
  body = theme::drawSoftkeys(
      fb, body, protocols[button] ? "Enviar" : "Aprender", "Atrás");
  drawRows(fb, body, BUTTONS, button, buttonTop, buttonLabel,
           protocols[button] ? "Derecha: opciones" : "");
}

void drawLearn(gfx::Framebuffer &fb, const Area &area) {
  char title[40];
  snprintf(title, sizeof(title), "Aprender %s", ir_remote::buttonName(button));
  Area body = theme::drawTitle(fb, area, title);
  body = theme::drawSoftkeys(fb, body, nullptr, "Cancelar");
  const int16_t line = theme::FONT.lineHeight;
  theme::drawCentered(fb, body, body.y + line / 2, ir_remote::brandName(brand));
  fb.drawText(body.x + 2, body.y + 2 * line,
              "Apunta tu control a la punta\nde arriba del badge, de\ncerca, y "
              "presiona el botón\nque quieres copiar.",
              theme::FONT, Color::Black);
}

// Como learn_success de Flipper: protocolo y "A: 0x… C: 0x…" con un dígito
// hexadecimal por cada 4 bits de la variante, u "Otro" y cuántos tiempos.
void drawResult(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Código leído");
  body = theme::drawSoftkeys(fb, body, "Guardar", "Otra vez");
  const int16_t line = theme::FONT.lineHeight;
  char text[48];
  snprintf(text, sizeof(text), "%s: %s", ir_remote::brandName(brand),
           ir_remote::buttonName(button));
  theme::drawCentered(fb, body, body.y + line / 2, text);
  const ir_protocol::Variant &v = *code.variant;
  theme::drawCentered(fb, body, body.y + 2 * line, v.name, Color::Black,
                      gfx::FONT_10X20B);
  if (&v == &ir_protocol::UNKNOWN) {
    snprintf(text, sizeof(text), "%u tiempos", static_cast<unsigned>(length));
  } else {
    snprintf(text, sizeof(text), "A: 0x%0*lX   C: 0x%0*lX",
             (v.addressBits + 3) / 4, static_cast<unsigned long>(code.address),
             (v.commandBits + 3) / 4, static_cast<unsigned long>(code.command));
  }
  theme::drawCentered(fb, body, body.y + 4 * line, text);
  const int16_t y = body.y + body.h - 2 * line;
  theme::drawCentered(fb, body, y, message);
  theme::drawCentered(fb, body, y + line, "Derecha: probar");
}

void drawDiscard(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Otra vez");
  body = theme::drawSoftkeys(fb, body, "Descartar", "Regresar");
  const int16_t line = theme::FONT.lineHeight;
  theme::drawCentered(fb, body, body.y + line, "¿Descartar este código?");
  theme::drawCentered(fb, body, body.y + 2 * line, "Lo vas a leer de nuevo.");
}

void drawDelete(gfx::Framebuffer &fb, const Area &area) {
  Area body = theme::drawTitle(fb, area, "Borrar marca");
  body = theme::drawSoftkeys(fb, body, "Borrar", "Cancelar");
  const int16_t line = theme::FONT.lineHeight;
  char text[32];
  theme::drawCentered(fb, body, body.y + line, ir_remote::brandName(brand));
  const unsigned n = countBits(masks[brand]);
  snprintf(text, sizeof(text),
           n == 0   ? "sin botones"
           : n == 1 ? "y su botón"
                    : "y sus %u botones",
           n);
  theme::drawCentered(fb, body, body.y + 2 * line, text);
  theme::drawCentered(fb, body, body.y + 4 * line, "No se puede deshacer.");
}

void draw(gfx::Framebuffer &fb, const Area &area) {
  switch (screen) {
  case Screen::Learn:
    drawLearn(fb, area);
    break;
  case Screen::Result:
    drawResult(fb, area);
    break;
  case Screen::Discard:
    drawDiscard(fb, area);
    break;
  case Screen::Delete:
    drawDelete(fb, area);
    break;
  case Screen::Options:
    drawOptions(fb, area);
    break;
  case Screen::Buttons:
    drawButtons(fb, area);
    break;
  default:
    drawBrands(fb, area);
    break;
  }
}

} // namespace

const app_manager::App APP = {"remote", false, onEnter, onExit,
                              onEvent,  draw,  tick};

void init() {
  previous = ir_link::observer();
  ir_link::setObserver(onIrFrame);
}

bool send(uint8_t b, uint8_t k, bool hold) {
  if (holding() || ir_link::heldActive()) {
    return false; // El búfer tiene una captura sin guardar o está saliendo
  }
  bool parsed = false;
  const size_t n = ir_remote::load(b, k, durations, toggle, &parsed);
  if (n == 0) {
    return false;
  }
  const ir_protocol::Message m = ir_protocol::decode(durations, n);
  const ir_protocol::Variant &protocol = *m.variant;
  const uint16_t *repeat = durations; // En crudo: la captura otra vez
  ir_protocol::Repeat timing = {n, cfg::remote::RAW_REPEAT_GAP_US,
                                cfg::remote::RAW_REPEAT_GAP_US};
  if (parsed) {
    timing =
        ir_protocol::encodeRepeat(m, toggle, durations, n, repeatDurations);
    repeat = repeatDurations;
  }
  if (!ir_link::startHeld(durations, n, repeat, timing, protocol.carrierHz)) {
    return false;
  }
  if (!hold) {
    ir_link::stopHeld(); // Un toque: la pulsación con su mínimo
  }
  toggle = !toggle;
  LOG_I(TAG, "enviar %u %u %s %luHz n=%u %s", b, k, protocol.name,
        static_cast<unsigned long>(protocol.carrierHz),
        static_cast<unsigned>(n), parsed ? "parsed" : "raw");
  return true;
}

} // namespace remote
