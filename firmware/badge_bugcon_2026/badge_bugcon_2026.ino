/**
 * @file badge_bugcon_2026.ino
 * @brief Punto de entrada del firmware del Badge BugCon 2026 (ESP32-S3).
 *
 * Patrón de integración:
 *   1. Infraestructura: bus de eventos y árbitro del bus I²C/SPI.
 *   2. Módulos de hardware: cada uno con su init(); un fallo se registra
 *      pero no detiene el arranque (el badge sigue con lo que funcione).
 *   3. Suscripciones: la aplicación decide qué hacer con cada evento.
 *      Los módulos nunca se llaman entre sí.
 *   4. Scheduler: los update() periódicos de cada módulo.
 *   5. loop(): ejecuta el scheduler, despacha eventos y, si no hay nada en
 *      curso, deja dormir a services/power.
 *
 * Aplicaciones:
 *  - La UI (ui/app_manager; tema ui/theme): pila de apps de
 *    APPS[] en la e-paper de 200×200. Arranca con la pantalla de bienvenida
 *    encima de la raíz. Agregar una app = agregar una línea.
 *  - El enlace IR BugBeam (services/ir_link) corre en segundo plano; las
 *    apps de apps/ir_share muestran el intercambio de estampas y
 *    services/album guarda las recibidas. La app apps/album es
 *    el álbum y apps/card, Mi Estampa: verla y editarla en el badge.
 *    services/specials pega las estampas especiales que gana el badge
 *    y apps/album las anuncia.
 *  - Retos de N3: services/challenge_engine verifica por hash la flag
 *    de `FLAG` (USB) y pega la estampa de la etapa; apps/challenges ("Retos"
 *    en el menú) muestra las etapas y sus pistas. Sus datos (hashes, pistas,
 *    texto cifrado, mi tiro) vienen de la partición vestidor y los
 *    tiros de otros badges llegan en la CARD de cada intercambio IR.
 *  - N1: apps/lights, "Presiona cualquier botón" en el primer arranque
 *    y con el D-pad desde el gafete: colores, ola, apagar y porra.
 *  - Secretos de N2: services/secrets pega su estampa especial con el
 *    código Konami, el comando oculto de la consola o el Morse de cabeza.
 *  - Juegos: apps/games es la lista; apps/penalty, penales contra la CPU,
 *    y apps/cup, Copa BugCon con la plantilla del álbum, sobre
 *    el motor y las reglas de src/games/.
 *  - TV-Gone (apps/tvgone): Infrarrojo > TV-Gone manda los códigos de
 *    apagado de services/ir_codes de la región elegida, con aviso de uso
 *    responsable la primera vez.
 *  - Control remoto universal (apps/remote): Infrarrojo > Control
 *    remoto aprende hasta 8 botones de otros controles y los repite.
 *  - Modo Escritorio (apps/desk): Herramientas abre el reloj, el
 *    marco con los slots y el temporizador; con USB no regresa al gafete.
 *  - Agenda (apps/agenda): el programa del evento (services/agenda,
 *    generado por tools/agenda.py desde firmware/agenda.csv) con la charla
 *    en curso o la próxima según el reloj.
 *  - Estampa de campeón (services/champion): al cierre (`CAMPEON` por
 *    USB o la fecha con el reloj fijado) el gafete pasa a mostrar las
 *    estadísticas congeladas, lo que queda en la e-paper sin energía.
 *  - Ajustes (apps/settings): pilas nuevas, brillo de LEDs, cómo usar y
 *    borrar el progreso (récords y álbum) o todos los datos (además, mi
 *    estampa), con confirmación.
 *  - QA de producción (apps/qa): A+B sostenidos 2 s al encender o el
 *    comando USB `QA`; `QA GOLD` abre el badge dorado que devuelve los PING.
 *  - El puerto USB (services/usb_protocol; Hardware CDC) atiende
 *    los comandos del protocolo del keychain (en MAYÚSCULAS: INFO, UPLD...);
 *    las imágenes que llegan las muestra apps/frame. Las demás líneas van a
 *    la consola de bring-up por bloques (apps/bringup): escribir
 *    `help`. La consola pausa la UI mientras corre una prueba.
 *  - El Wi-Fi de configuración (services/wifi_config): AP propio
 *    y servidor HTTP para editar la estampa desde el teléfono, solo bajo
 *    demanda: lo abre apps/wifi_setup (Mi Estampa > Editar > "Desde
 *    el teléfono") o `wifi on` en la consola.
 *  - Energía (services/power): estado ACTIVO/REPOSO/SUEÑO/USB según
 *    la entrada, el host USB y los holdAwake() del Wi-Fi y del IR. En
 *    REPOSO, loop() hace light sleep entre vueltas; en SUEÑO, deep
 *    sleep con el gafete en pantalla, del que se despierta con un
 *    reinicio sin pantalla de bienvenida ni refresco de la e-paper.
 */
#include "src/apps/about.h"
#include "src/apps/agenda.h"
#include "src/apps/album.h"
#include "src/apps/boot.h"
#include "src/apps/bringup.h"
#include "src/apps/card.h"
#include "src/apps/challenges.h"
#include "src/apps/cup.h"
#include "src/apps/desk.h"
#include "src/apps/frame.h"
#include "src/apps/futbolito.h"
#include "src/apps/games.h"
#include "src/apps/home.h"
#include "src/apps/ir_share.h"
#include "src/apps/lights.h"
#include "src/apps/lowbattery.h"
#include "src/apps/menu.h"
#include "src/apps/penalty.h"
#include "src/apps/qa.h"
#include "src/apps/remote.h"
#include "src/apps/sdr.h"
#include "src/apps/settings.h"
#include "src/apps/tvgone.h"
#include "src/apps/wifi_setup.h"
#include "src/config/badge_config.h"
#include "src/core/event_bus.h"
#include "src/core/scheduler.h"
#include "src/drivers/shared_bus.h"
#include "src/peripherals/buttons.h"
#include "src/peripherals/epaper.h"
#include "src/peripherals/ir_receiver.h"
#include "src/peripherals/ir_transmitter.h"
#include "src/peripherals/leds.h"
#include "src/sensors/accelerometer.h"
#include "src/services/album.h"
#include "src/services/battery.h"
#include "src/services/card.h"
#include "src/services/challenge_engine.h"
#include "src/services/champion.h"
#include "src/services/identity.h"
#include "src/services/ir_link.h"
#include "src/services/power.h"
#include "src/services/sdr/sdr_rx.h"
#include "src/services/secrets.h"
#include "src/services/specials.h"
#include "src/services/storage.h"
#include "src/services/usb_protocol.h"
#include "src/services/wifi_config.h"
#include "src/ui/app_manager.h"
#include "src/ui/led_fx.h"
#include "src/utils/log.h"

namespace {

constexpr const char *TAG = "main";

struct Module {
  const char *name;
  bool (*init)();
};

// Orden de arranque. Agregar un módulo nuevo = agregar una línea aquí.
const Module MODULES[] = {
    {"storage", storage::init},
    {"identity", identity::init}, // Dorsal y K_dev (NVS); necesita storage
    {"card", card::init}, // Mi estampa (card.bin), firmada; necesita identity
    {"leds", leds::init},
    {"buttons", buttons::init},
    {"accelerometer", accelerometer::init},
    {"epaper", epaper::init},
    {"ir_receiver", ir_receiver::init},
    {"ir_transmitter", ir_transmitter::init},
    {"ir_link", ir_link::init}, // BugBeam; necesita card
    // Guarda lo que llega por IR; antes de que ir_share se suscriba.
    {"album", album::init},
    // Retos de N3: vestidor, mi tiro en la CARD y los tiros que llegan.
    {"challenge_engine", challenge_engine::init},
    // Especiales: hitos con el álbum ya cargado.
    {"specials", specials::init},
    // Secretos de N2: Konami, comando oculto y Morse de cabeza.
    {"secrets", secrets::init},
    // Estampa de campeón: la foto del cierre, si ya se tomó.
    {"champion", champion::init},
    // AP + HTTP de configuración: solo bajo demanda; el radio sigue
    // apagado.
    {"wifi_config", wifi_config::init},
    // Estados de energía: se suscribe a la entrada; tras un deep sleep,
    // destello en los LEDs.
    {"power", power::init},
    // Indicador de pilas: lee lo consumido; después de power (tiempos) y de
    // storage. La barra de estado lo dibuja app_manager.
    {"battery", battery::init},
    // Brillo de LEDs elegido en Ajustes; necesita storage.
    {"settings", settings::init},
};

// Apps de la UI. La primera es la raíz: el gafete (pantalla de reposo).
const app_manager::App *const APPS[] = {
    &home::APP,      &menu::APP,       &card_app::APP,      &album_app::APP,
    &ir_share::MENU, &ir_share::SEND,  &ir_share::RECEIVE,  &about::APP,
    &frame::APP,     &wifi_setup::APP, &penalty_app::APP,   &qa::APP,
    &qa::GOLDEN,     &challenges::APP, &lights::APP,        &settings::APP,
    &games::APP,     &cup_app::APP,    &futbolito_app::APP, &tvgone::APP,
    &remote::APP,    &desk::APP,       &agenda_app::APP,
#if BADGE_SDR
    &sdr_app::APP,
#endif
};
static_assert(sizeof(APPS) / sizeof(APPS[0]) <= cfg::ui::MAX_APPS,
              "subir cfg::ui::MAX_APPS (tiempo por app)");

} // namespace

void setup() {
  // Guarda el log de arranque hasta que el monitor se conecte (el USB CDC
  // descarta lo que no cabe en su búfer de 256 B mientras no hay host).
  Serial.setTxBufferSize(cfg::sys::SERIAL_TX_BUFFER);
  Serial.setRxBufferSize(cfg::sys::SERIAL_RX_BUFFER);
  Serial.begin(cfg::sys::SERIAL_BAUD);
  LOG_I(TAG, "%s v%s", cfg::fw::NAME, cfg::fw::VERSION);

  // 1. Infraestructura: sin esto ningún módulo puede operar.
  if (!event_bus::init() || !shared_bus::init()) {
    LOG_E(TAG, "no se pudo crear la infraestructura de FreeRTOS");
    return;
  }

  // 2. Módulos de hardware.
  for (const Module &module : MODULES) {
    const bool ok = module.init();
    LOG_I(TAG, "init %-15s %s", module.name, ok ? "OK" : "FALLÓ");
    bringup::recordModule(module.name, ok);
  }

  // 3. Suscripciones de la aplicación.
  if (!bringup::init()) {
    LOG_E(TAG, "no se pudo suscribir la consola de bring-up");
  }
  if (!app_manager::init(APPS, sizeof(APPS) / sizeof(APPS[0]))) {
    LOG_E(TAG, "no se pudo suscribir la UI");
  }
  // Pilas casi agotadas: aviso y deep sleep, sin LEDs ni radio. Con USB no:
  // lo alimenta el host (Q1 deja fuera las pilas) y es como se rescata.
  if (esp_reset_reason() == ESP_RST_BROWNOUT &&
      !power::usbPresent(cfg::power::USB_BOOT_WAIT_MS)) {
    lowbattery::sleepNow();
  }
  if (!ir_share::init()) {
    LOG_E(TAG, "no se pudo suscribir la app de intercambio IR");
  }
  if (!frame::init()) {
    LOG_E(TAG, "no se pudo suscribir el marco");
  }
  if (!desk::init()) {
    LOG_E(TAG, "no se pudo suscribir el modo Escritorio");
  }
  if (!card_app::init()) {
    LOG_E(TAG, "no se pudo suscribir Mi Estampa");
  }
  if (!album_app::init()) {
    LOG_E(TAG, "no se pudo suscribir el aviso de especiales");
  }
  if (!cup_app::init()) {
    LOG_E(TAG, "no se pudo suscribir la Copa por IR");
  }
  if (!qa::init()) { // Después de bringup: se encadena a su observador IR
    LOG_E(TAG, "no se pudo suscribir la app qa");
  }
  remote::init(); // Después de qa: se encadena a su observador IR
  // Se cierra sola y deja la raíz. Tras un deep sleep, el gafete ya está en
  // la e-paper. A+B al encender: QA de producción. Hasta el
  // primer botón (Debut), debajo queda "Presiona cualquier botón" (N1).
  if (esp_reset_reason() != ESP_RST_DEEPSLEEP) {
    if (qa::bootCombo()) {
      app_manager::open("qa");
    } else {
      if (!specials::owned(specials::Id::Debut)) {
        app_manager::open("luces");
      }
      app_manager::push(boot::APP);
    }
  }

  // 4. Tareas periódicas (no bloqueantes).
  scheduler::add("buttons", buttons::update, cfg::buttons::POLL_PERIOD_MS);
  scheduler::add("ir_rx", ir_receiver::update, cfg::ir::POLL_PERIOD_MS);
  scheduler::add("ir_tx", ir_transmitter::update, cfg::ir::POLL_PERIOD_MS);
  scheduler::add("ir_link", ir_link::update, cfg::ir::POLL_PERIOD_MS);
  scheduler::add("epaper", epaper::update, cfg::epaper::POLL_PERIOD_MS);
  scheduler::add("led_fx", led_fx::update, cfg::leds::FX_FRAME_MS);
  scheduler::add("ui", app_manager::update, cfg::ui::POLL_PERIOD_MS);
  scheduler::add("usb", usb_protocol::update, cfg::usb::POLL_PERIOD_MS);
  scheduler::add("wifi", wifi_config::update, cfg::wifi::POLL_PERIOD_MS);
  scheduler::add("power", power::update, cfg::power::POLL_PERIOD_MS);
  scheduler::add("battery", battery::update, cfg::battery::POLL_PERIOD_MS);
  scheduler::add("bringup", bringup::update, cfg::bringup::POLL_PERIOD_MS);
  scheduler::add("qa", qa::update, cfg::qa::POLL_PERIOD_MS);
  scheduler::add("secrets", secrets::update, cfg::secrets::POLL_PERIOD_MS);
  scheduler::add("champion", champion::update, cfg::champion::POLL_PERIOD_MS);
#if BADGE_SDR
  scheduler::add("sdr", sdr_rx::update, cfg::sdr::POLL_PERIOD_MS);
#endif

  accelerometer::enableMotionInterrupt(cfg::accel::MOTION_THRESHOLD_MG);
  LOG_I(TAG, "consola de bring-up lista: escribe 'help'");
}

void loop() {
  scheduler::run();
  const bool dispatched = event_bus::dispatch(cfg::sys::EVENTS_PER_LOOP) > 0;
  // Light sleep en REPOSO solo si el sueño no corta nada: eventos por
  // atender, un cuadro o refresco de la e-paper, una animación de LEDs (el
  // RMT se detiene) o una trama IR en camino.
  const bool quiet = !dispatched && app_manager::idle() && !epaper::busy() &&
                     led_fx::current() == led_fx::Effect::None &&
                     !ir_transmitter::busy() && !ir_receiver::busy();
  // SUEÑO: deep sleep con el gafete en pantalla. Si duerme no regresa;
  // si no puede, light sleep.
  if (quiet && app_manager::depth() == 1) {
    power::deepSleep();
  }
  if (!quiet || !power::lightSleep()) {
    delay(1); // Cede la CPU a otras tareas de FreeRTOS
  }
}
