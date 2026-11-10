/**
 * @file power.cpp
 * @brief Implementación de la máquina de estados de energía.
 */
#include "power.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/ledc.h>
#include <driver/rtc_io.h>
#include <esp_rtc_time.h>
#include <esp_sleep.h>
#include <hal/gpio_ll.h>
#include <soc/gpio_struct.h>
#include <soc/rtc_io_reg.h>
#include <ulp.h>

#include "../config/badge_config.h"
#include "../core/event_bus.h"
#include "../peripherals/epaper.h"
#include "../peripherals/leds.h"
#include "../sensors/accelerometer.h"
#include "../ui/led_fx.h"
#include "../utils/log.h"
#include "usb_protocol.h"

namespace power {
namespace {

constexpr const char *TAG = "power";

constexpr const char *STATE_NAMES[] = {"ACTIVO", "REPOSO", "SUENO", "USB"};
static_assert(sizeof(STATE_NAMES) / sizeof(STATE_NAMES[0]) ==
                  static_cast<size_t>(State::Count),
              "un nombre por estado");
constexpr const char *HOLD_NAMES[] = {"wifi", "ir", "qa", "game",
#if BADGE_SDR
                                      "sdr",
#endif
};
static_assert(sizeof(HOLD_NAMES) / sizeof(HOLD_NAMES[0]) ==
                  static_cast<size_t>(Hold::Count),
              "un nombre por hold");

State current = State::Active;
uint8_t holdMask = 0;
uint32_t lastInputAt = 0;
uint32_t enteredAt = 0;
// En la memoria RTC, como los de abajo (desde el encendido, no desde el
// último deep sleep); el deep sleep cuenta como SUEÑO.
RTC_DATA_ATTR uint32_t timeIn[static_cast<size_t>(State::Count)] = {};
RTC_DATA_ATTR int64_t deepSleptAtUs = 0;

// Despiertan del light sleep al cambiar de nivel (botones a GND, TSOP activo
// en bajo, INT1 activo en alto; con el puente del DevKit IO17 reposa en bajo).
constexpr int8_t WAKE_PINS[] = {
    cfg::pins::BTN_UP,    cfg::pins::BTN_DOWN, cfg::pins::BTN_LEFT,
    cfg::pins::BTN_RIGHT, cfg::pins::BTN_A,    cfg::pins::BTN_B,
    cfg::pins::BTN_BOOT,  cfg::pins::IR_RX,    cfg::pins::ACCEL_INT1};
constexpr size_t WAKE_PIN_COUNT = sizeof(WAKE_PINS) / sizeof(WAKE_PINS[0]);

RTC_DATA_ATTR SleepStats sleepStats_ = {0, 0, 0, -1, 0, "-", -1};
uint32_t pinWokeAt = 0;
bool awaitingInput = false; // Despertó un pin y aún no llega la entrada

bool sleepOnUsb = false; // `pwr usb 1`: el DevKit siempre está en USB

int8_t testPin = -1;
bool testForced = false;
uint32_t testWokeAt = 0;

// Deep sleep. En la memoria RTC: sobreviven al deep sleep, no a un
// encendido ni a un reset.
RTC_DATA_ATTR uint32_t deepSleeps = 0;
RTC_DATA_ATTR int64_t plannedWakeUs = 0; // Despertar programado; 0 = ninguno
char wakeCause[12] = "-";
int32_t wakeMs = -1;

// Retenidos durante el deep sleep para que no floten: datos de los WS2812 en
// bajo (el reposo del RMT; con ruido se encenderían) y RES#/CS# de la e-paper
// en alto (un reset la sacaría de su sueño). leds/epaper los sueltan al
// iniciar.
constexpr int8_t HELD_PINS[] = {cfg::pins::LED_DATA, cfg::pins::EPD_RST,
                                cfg::pins::EPD_CS};

// Despiertan del deep sleep por ext1 (todos en bajo); el TSOP no.
bool isButton(int8_t pin) {
  return pin != cfg::pins::IR_RX && pin != cfg::pins::ACCEL_INT1;
}

// Hora del RTC: sigue corriendo en deep sleep. No es la del sistema, que
// salta al fijar el reloj (`TIME`).
int64_t rtcNowUs() { return static_cast<int64_t>(esp_rtc_get_time_us()); }

// `pwr wake <botón>` en deep sleep: el ULP sigue corriendo dormido; espera
// TEST_WAKE_DELAY_MS y baja el botón como salida RTC, como presionarlo.
constexpr uint32_t ULP_CLOCK_HZ = 17500000;   // RC_FAST nominal, sin calibrar
constexpr uint16_t ULP_DELAY_CYCLES = 0xFFFF; // Tope de I_DELAY: ~3.7 ms

bool armUlpPress(int8_t pin) {
  const int rtcIo = rtc_io_number_get(static_cast<gpio_num_t>(pin));
  if (rtcIo < 0) {
    return false;
  }
  const uint32_t outBit =
      RTC_GPIO_OUT_DATA_W1TC_S + static_cast<uint32_t>(rtcIo);
  const uint32_t enableBit =
      RTC_GPIO_ENABLE_W1TS_S + static_cast<uint32_t>(rtcIo);
  const uint16_t loops = static_cast<uint64_t>(cfg::power::TEST_WAKE_DELAY_MS) *
                         ULP_CLOCK_HZ / 1000 / ULP_DELAY_CYCLES;
  const ulp_insn_t program[] = {
      I_MOVI(R0, loops),
      M_LABEL(1),
      I_DELAY(ULP_DELAY_CYCLES),
      I_SUBI(R0, R0, 1),
      M_BG(1, 0),
      I_WR_REG_BIT(RTC_GPIO_OUT_W1TC_REG, outBit, 1),
      I_WR_REG_BIT(RTC_GPIO_ENABLE_W1TS_REG, enableBit, 1),
      I_END(), // Sin esto el timer del ULP lo vuelve a correr
      I_HALT(),
  };
  size_t size = sizeof(program) / sizeof(program[0]);
  return ulp_process_macros_and_load(0, program, &size) == ESP_OK &&
         ulp_set_wakeup_period(0, 1000) == ESP_OK && ulp_run(0) == ESP_OK;
}

// Arranque tras un deep sleep: causa, botones de vuelta al GPIO digital y un
// destello (la e-paper no cambia: ya tiene el gafete).
void onDeepSleepWake() {
  for (int8_t pin : WAKE_PINS) {
    if (isButton(pin)) {
      // ext1 los dejó como RTC IO; el ULP de `pwr wake`, como salida en bajo.
      rtc_gpio_set_direction(static_cast<gpio_num_t>(pin),
                             RTC_GPIO_MODE_INPUT_ONLY);
      rtc_gpio_deinit(static_cast<gpio_num_t>(pin));
    }
  }
  led_fx::play(led_fx::Effect::Tap);
  const int64_t now = rtcNowUs();
  timeIn[static_cast<size_t>(State::Sleep)] +=
      static_cast<uint32_t>((now - deepSleptAtUs) / 1000);
  if (plannedWakeUs != 0) {
    wakeMs = static_cast<int32_t>((now - plannedWakeUs) / 1000);
    plannedWakeUs = 0;
  }
  const uint32_t causes = esp_sleep_get_wakeup_causes();
  if (causes & BIT(ESP_SLEEP_WAKEUP_EXT1)) {
    const uint64_t status = esp_sleep_get_ext1_wakeup_status();
    snprintf(wakeCause, sizeof(wakeCause), "boton:%d",
             status ? __builtin_ctzll(status) : -1);
  } else if (causes & BIT(ESP_SLEEP_WAKEUP_EXT0)) {
    strcpy(wakeCause, "int1");
  } else if (causes & BIT(ESP_SLEEP_WAKEUP_TIMER)) {
    strcpy(wakeCause, "timer");
  } else {
    strcpy(wakeCause, "otra");
  }
  LOG_I(TAG, "despierta de deep sleep: %s", wakeCause);
}

void onInput(const Event &, void *) {
  lastInputAt = millis();
  if (awaitingInput) {
    awaitingInput = false;
    sleepStats_.responseMs = static_cast<int32_t>(lastInputAt - pinWokeAt);
  }
}

// `pwr wake`: un LEDC con RC_FAST (sigue corriendo en light sleep) maneja la
// línea: medio periodo en el nivel actual y luego en el de despertar, así el
// cambio llega ya dormido. IR_RX se maneja desde IO18 (puente del DevKit).
uint32_t testOutSel = 0;

void forceTestLevel(bool on) {
  const int8_t drive = testPin == cfg::pins::IR_RX ? cfg::pins::IR_TX : testPin;
  ledc_timer_config_t timer = {};
  timer.speed_mode = LEDC_LOW_SPEED_MODE;
  timer.duty_resolution = LEDC_TIMER_14_BIT;
  timer.timer_num = LEDC_TIMER_3;
  timer.freq_hz = 1000 / (2 * cfg::power::TEST_WAKE_DELAY_MS);
  timer.clk_cfg = LEDC_USE_RC_FAST_CLK;
  if (on) {
    testOutSel = GPIO.func_out_sel_cfg[drive].val;
    ledc_channel_config_t channel = {};
    channel.gpio_num = drive;
    channel.speed_mode = LEDC_LOW_SPEED_MODE;
    channel.channel = LEDC_CHANNEL_7;
    channel.timer_sel = LEDC_TIMER_3;
    channel.duty = 1u << 13; // Alto la segunda mitad del periodo
    channel.hpoint = 1u << 13;
    channel.sleep_mode = LEDC_SLEEP_MODE_KEEP_ALIVE;
    channel.flags.output_invert = digitalRead(testPin); // Botón: bajar
    ledc_timer_config(&timer);
    ledc_channel_config(&channel);
    gpio_input_enable(static_cast<gpio_num_t>(drive)); // El botón se lee
    return;
  }
  ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_7, 0);
  ledc_timer_pause(LEDC_LOW_SPEED_MODE, LEDC_TIMER_3);
  timer.deconfigure = true;
  ledc_timer_config(&timer);
  // IO18 regresa al RMT (también el control de su driver); un botón deja de
  // ser salida.
  GPIO.func_out_sel_cfg[drive].val = testOutSel;
  if (drive != cfg::pins::IR_TX) {
    gpio_ll_output_disable(&GPIO, drive);
  }
}

// Bus USB vivo: el host manda SOF cada 1 ms aunque el puerto esté cerrado. El
// monitor de IDF (Serial.isPlugged()) lo baja tras ~3 ms sin SOF y a veces
// parpadea con el enlace sano: cuenta como conectado hasta USB_UNPLUG_MS
// después del último SOF visto. Un cargador sin datos no manda SOF.
uint32_t lastPluggedAt = 0;

bool usbPlugged(uint32_t now) {
  if (Serial.isPlugged()) {
    lastPluggedAt = now;
  }
  return now - lastPluggedAt < cfg::power::USB_UNPLUG_MS;
}

// USB: el puerto abierto siempre (el host espera respuesta); el bus
// vivo salvo `pwr usb 1`. Lo alimenta el host, no las pilas, y el S3 no
// despierta por USB: sin sueño.
State decide(uint32_t now) {
  if (usb_protocol::hostConnected() || (usbPlugged(now) && !sleepOnUsb)) {
    return State::Usb;
  }
  const uint32_t idle = now - lastInputAt;
  if (idle < cfg::power::ACTIVE_MS) {
    return State::Active;
  }
  return idle < cfg::power::ACTIVE_MS + cfg::power::IDLE_TO_SLEEP_MS
             ? State::Idle
             : State::Sleep;
}

} // namespace

bool init() {
  lastInputAt = enteredAt = millis();
  lastPluggedAt = lastInputAt - cfg::power::USB_UNPLUG_MS; // Sin SOF aún
  // Solo el buffer de entrada de D+ (despertar del light sleep); el pad sigue
  // en manos del PHY USB.
  gpio_input_enable(static_cast<gpio_num_t>(cfg::pins::USB_DP));
  // Arranca a 240 MHz (los init() y el despertar del deep sleep, más
  // rápidos) y sigue a CPU_MHZ.
  if (!setCpuFrequencyMhz(cfg::power::CPU_MHZ)) {
    LOG_E(TAG, "no se pudo poner la CPU a %lu MHz",
          static_cast<unsigned long>(cfg::power::CPU_MHZ));
  }
  if (esp_reset_reason() == ESP_RST_DEEPSLEEP) {
    onDeepSleepWake();
  }
  // ButtonLongPress siempre llega después de su ButtonPressed.
  return event_bus::subscribe(EventType::ButtonPressed, onInput) &&
         event_bus::subscribe(EventType::ButtonReleased, onInput) &&
         event_bus::subscribe(EventType::MotionDetected, onInput) &&
         event_bus::subscribe(EventType::Tap, onInput) &&
         event_bus::subscribe(EventType::IrFrameReceived, onInput);
}

State state() { return current; }

const char *stateName(State state) {
  return state < State::Count ? STATE_NAMES[static_cast<size_t>(state)] : "?";
}

const char *holdName(Hold hold) {
  return hold < Hold::Count ? HOLD_NAMES[static_cast<size_t>(hold)] : "?";
}

void holdAwake(Hold who) { holdMask |= 1u << static_cast<uint8_t>(who); }

void release(Hold who) {
  const uint8_t bit = 1u << static_cast<uint8_t>(who);
  if (holdMask & bit) {
    holdMask &= ~bit;
    lastInputAt = millis(); // ACTIVE_MS cuenta desde que se suelta
  }
}

uint8_t holds() { return holdMask; }

bool usbPresent(uint32_t waitMs) {
  const uint32_t start = millis();
  while (decide(millis()) != State::Usb) {
    if (millis() - start >= waitMs) {
      return false;
    }
    delay(10);
  }
  return true;
}

uint32_t idleMs() { return millis() - lastInputAt; }

uint32_t timeInMs(State state) {
  if (state >= State::Count) {
    return 0;
  }
  const uint32_t extra = state == current ? millis() - enteredAt : 0;
  return timeIn[static_cast<size_t>(state)] + extra;
}

void update() {
  const uint32_t now = millis();
  if (testForced && testWokeAt != 0 &&
      now - testWokeAt >= cfg::power::TEST_WAKE_HOLD_MS) {
    forceTestLevel(false);
    testForced = false;
    testWokeAt = 0;
    testPin = -1;
  }
  // Con USB tampoco corre el tiempo: al desconectarse empieza en ACTIVO.
  if (holdMask || current == State::Usb) {
    lastInputAt = now;
  }
  const State next = decide(now);
  if (next == current) {
    return;
  }
  LOG_I(TAG, "%s -> %s", stateName(current), stateName(next));
  timeIn[static_cast<size_t>(current)] += now - enteredAt;
  enteredAt = now;
  current = next;
}

bool lightSleep() {
  const uint32_t now = millis();
  // No espera al siguiente update(); con USB da State::Usb y no duerme.
  const State next = decide(now);
  if (holdMask || (next != State::Idle && next != State::Sleep) ||
      (awaitingInput && now - pinWokeAt < cfg::power::WAKE_GRACE_MS)) {
    return false;
  }
  awaitingInput = false;

  // gpio_wakeup_enable() cambia el tipo de interrupción a nivel: se guarda el
  // registro de cada pin y la ISR (IR, INT1) se apaga mientras se duerme.
  uint32_t saved[WAKE_PIN_COUNT];
  for (size_t i = 0; i < WAKE_PIN_COUNT; ++i) {
    const int8_t pin = WAKE_PINS[i];
    saved[i] = GPIO.pin[pin].val;
    if (pin == cfg::pins::ACCEL_INT1 && !accelerometer::isPresent()) {
      continue; // Sin sensor, INT1 queda al aire
    }
    GPIO.pin[pin].int_ena = 0;
    gpio_wakeup_enable(static_cast<gpio_num_t>(pin),
                       digitalRead(pin) ? GPIO_INTR_LOW_LEVEL
                                        : GPIO_INTR_HIGH_LEVEL);
  }
  // Un host que llega mientras duerme reinicia el bus (SE0: D+ en bajo); si
  // nadie contesta en unos ms, deja de enumerarlo hasta que se reconecte el
  // cable. Sin SOF, D+ reposa en alto (pull-up del PHY). Con
  // `pwr usb 1` no: los SOF lo despertarían cada ms.
  const uint32_t savedDp = GPIO.pin[cfg::pins::USB_DP].val;
  if (!sleepOnUsb) {
    gpio_wakeup_enable(static_cast<gpio_num_t>(cfg::pins::USB_DP),
                       digitalRead(cfg::pins::USB_DP) ? GPIO_INTR_LOW_LEVEL
                                                      : GPIO_INTR_HIGH_LEVEL);
  }
  esp_sleep_enable_gpio_wakeup();
  esp_sleep_enable_timer_wakeup(cfg::power::LIGHT_SLEEP_MAX_MS * 1000ULL);
  if (testPin >= 0 && !testForced) {
    forceTestLevel(true);
    testForced = true;
  }

  // Rechazado = un pin ya estaba en su nivel de despertar al entrar.
  const bool rejected = esp_light_sleep_start() != ESP_OK;
  const uint32_t woke = millis();

  // Al restaurar, la ISR del pin que despertó corre una vez (su estado quedó
  // marcado): el flanco IR o el movimiento no se pierden.
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  for (size_t i = 0; i < WAKE_PIN_COUNT; ++i) {
    GPIO.pin[WAKE_PINS[i]].val = saved[i];
  }
  GPIO.pin[cfg::pins::USB_DP].val = savedDp;
  ++sleepStats_.sleeps;
  sleepStats_.sleptMs += woke - now;
  if (rejected || esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_GPIO)) {
    ++sleepStats_.pinWakes;
    pinWokeAt = woke;
    awaitingInput = true;
  }
  if (testForced && testWokeAt == 0) {
    testWokeAt = woke;
  }
  return true;
}

bool deepSleep() {
  if (holdMask || decide(millis()) != State::Sleep) {
    return false;
  }
  // Un botón presionado o INT1 activo lo despertarían de inmediato: mientras,
  // light sleep (arma el nivel contrario).
  for (int8_t pin : WAKE_PINS) {
    if (isButton(pin) && digitalRead(pin) == LOW) {
      return false;
    }
  }
  if (accelerometer::isPresent() && digitalRead(cfg::pins::ACCEL_INT1)) {
    return false;
  }
  deepSleepNow(0);
}

void deepSleepNow(uint32_t timerMs) {
  LOG_I(TAG, "deep sleep");
  if (accelerometer::gameMode()) {
    accelerometer::setGameMode(false); // 10 Hz y INT1 para despertar
  }
  leds::clear();
  leds::show();
  epaper::sleep();
  for (int8_t pin : HELD_PINS) {
    gpio_hold_en(static_cast<gpio_num_t>(pin));
  }

  // Los botones no tienen pull-up externo: el del dominio RTC, encendido.
  uint64_t buttons = 0;
  for (int8_t pin : WAKE_PINS) {
    if (isButton(pin)) {
      buttons |= BIT64(pin);
      rtc_gpio_pullup_en(static_cast<gpio_num_t>(pin));
      rtc_gpio_pulldown_dis(static_cast<gpio_num_t>(pin));
    }
  }
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
  esp_sleep_enable_ext1_wakeup_io(buttons, ESP_EXT1_WAKEUP_ANY_LOW);
  if (accelerometer::isPresent()) {
    esp_sleep_enable_ext0_wakeup(static_cast<gpio_num_t>(cfg::pins::ACCEL_INT1),
                                 1);
  }

  const int64_t now = rtcNowUs();
  timeIn[static_cast<size_t>(current)] += millis() - enteredAt;
  deepSleptAtUs = now;
  plannedWakeUs = 0;
  if (timerMs > 0) {
    esp_sleep_enable_timer_wakeup(timerMs * 1000ULL);
    plannedWakeUs = now + timerMs * 1000LL;
  }
  if (testPin >= 0 && isButton(testPin) && armUlpPress(testPin)) {
    esp_sleep_pd_config(ESP_PD_DOMAIN_RC_FAST, ESP_PD_OPTION_ON); // Reloj ULP
    plannedWakeUs = now + cfg::power::TEST_WAKE_DELAY_MS * 1000LL;
  }
  ++deepSleeps;
  esp_deep_sleep_start();
}

SleepStats sleepStats() {
  SleepStats stats = sleepStats_;
  stats.deepSleeps = deepSleeps;
  stats.wakeCause = wakeCause;
  stats.wakeMs = wakeMs;
  return stats;
}

void allowSleepOnUsb(bool allow) { sleepOnUsb = allow; }

bool testWake(int8_t pin) {
  for (int8_t wakePin : WAKE_PINS) {
    if (pin == wakePin && !testForced) {
      testPin = pin;
      return true;
    }
  }
  return false;
}

} // namespace power
