/**
 * @file ir_link.h
 * @brief Enlace infrarrojo BugBeam: une el transmisor, el receptor,
 * las tramas (ir_frame) y la sesión de intercambio (ir_session).
 *
 * - Único dueño del IR: todo lo que se transmite pasa por aquí (también las
 *   pruebas de la consola y los códigos de TV).
 * - Sin eco propio: el RX se apaga mientras se transmite y vuelve con
 *   IrTxDone.
 * - Escucha antes de hablar: no transmite mientras llega una trama
 *   (ir_receiver::busy()); con el backoff al azar de ir_session reduce los
 *   choques cuando hay varios badges intercambiando en la misma mesa.
 * - Publica EventType::IrLinkChanged cuando cambia el estado (puerto,
 *   búsqueda, intercambio) o termina un intercambio. No conoce la UI: la app
 *   ir_share decide qué mostrar.
 *
 * Lazo (setLoopback): el RX sigue encendido mientras se transmite, así el
 * badge recibe lo que manda (puente IO18 -> IO17 en el DevKit, o el reflejo
 * del LED en la PCB). Con `echo`, un par virtual ("Eco") vive en el mismo
 * badge: escucha (contesta a mis búsquedas) o busca (echoSearch) y cada
 * trama que vuelve por el lazo le llega al que no la mandó. Sirve para medir
 * intercambios completos y probar la UI con un solo badge (consola `irx`,
 * `ir loop 1`). Eco firma su estampa y sus tokens con la clave de desarrollo
 * de ECHO_NO en este badge (identity::devKey), así la consola puede
 * verificarlos. Su tiro de N3 es falso (x = ECHO_NO, y en 0xEC).
 *
 * Energía: el TSOP siempre está alimentado (la PCB no tiene gating); escuchar
 * no cuesta más. Una búsqueda o un intercambio en curso impiden el sueño
 * (power::holdAwake(Hold::Ir)).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "album_avatars.h"
#include "cup_link.h"
#include "ir_avatar.h"
#include "ir_frame.h"
#include "ir_protocol.h"
#include "ir_session.h"

namespace ir_link {

constexpr uint16_t ECHO_NO = 999; // Dorsal del par virtual "Eco"

/** Prepara la sesión con mi estampa y se suscribe a los eventos IR. */
bool init();

/** Puerto, esperas y transmisión. Registrar en el scheduler. */
void update();

// --- Intercambio de estampas ------------------------------------------------
/** "Puerto IR activo" por cfg::ir::PORT_ACTIVE_MS (o lo apaga). Con el
 * nickname de omisión no lo activa (salvo en un maestro de villa). */
void setPort(bool active);
bool portActive();
uint32_t portRemainingMs();

/** Empieza a buscar otro badge ("Enviar mi estampa"); false si ya hay una
 * búsqueda o un intercambio en curso, o con el nickname de omisión. */
bool startExchange();
void cancel();

ir_session::State state();
ir_session::Result result();
/** La estampa (y el token) del otro en el último intercambio. */
const ir_session::Peer &peer();
uint32_t lastExchangeMs();

/** Tiro de N3 que va en mi CARD (services/challenge_engine; debe vivir). */
void setShare(const uint8_t *share);

// --- Avatar después de la estampa ------------------------------------------
/**
 * Tras una estampa recibida (Result::Ok), si los dos lo anunciaron y alguien
 * tiene un avatar que el otro no, la fase de services/ir_avatar sigue en el
 * mismo intercambio, dentro de cfg::ir::POSTURE_MS desde el HELLO contestado.
 * El avatar completo se guarda en services/album_avatars al terminar (la
 * estampa ya está en el álbum). Con cfg::ir::AVATAR_EXCHANGE en false no se
 * anuncia y el enlace es el de siempre. Mientras dura: el badge no duerme, no
 * contesta HELLO ajenos ni empieza otra búsqueda, y nadie debe refrescar la
 * e-paper (frena el lazo). Publica EventType::IrAvatarChanged.
 */
bool avatarActive();

struct AvatarStatus {
  bool active;   // En curso
  bool complete; // El avatar del otro llegó completo y con su CRC
  bool intact;   // ... y es idéntico al que ofrecía (solo el lazo)
  ir_avatar::Result result;
  album_avatars::Result saved; // NoStamp si no se guardó
  uint8_t sent;     // Trozos míos que el otro ya tiene, de ir_avatar::CHUNKS
  uint8_t received; // Trozos suyos que ya tengo
  uint32_t ms;      // Del HELLO contestado al final
  uint32_t loopMs;  // Peor tiempo entre dos update() durante la fase: lo que
                    // frena el enlace (e-paper, flash); meta ≤ REPLY_MS
};
/** La última fase (o la que va): la mía o, con el lazo, la de Eco. */
AvatarStatus avatarStatus(bool echoSide = false);

// --- Copa por IR ------------------------------------------------------
/**
 * Prepara la sesión de la Copa con mi plantilla y la de los otros 4; debe
 * vivir mientras dure la búsqueda o el intercambio (se copia al resolver el
 * lado, nada más empezar). Cancela cualquier otra sesión de la Copa en curso.
 */
void cupBegin(uint16_t myBadgeNo, const cup::Squad &mine,
              const cup_link::Session::Names &names);
bool cupSearch();
/** Espera a otro badge hasta cfg::cup_link::SEARCH_MS (un partido). */
void cupSetListening(bool on);
void cupCancel();
/** Estado, resultado, plantillas, semilla y tácticas del intercambio. Sus
 * tramas y turno de transmisión los administra este módulo. */
cup_link::Session &cupSession();
/**
 * Con el lazo: un segundo par virtual para la Copa ("Eco Copa"), con su
 * propia plantilla (nombres genéricos) y una táctica al azar en cada
 * jugada tras un retraso corto (simula al otro jugador pensando). Sirve
 * para probar el protocolo completo con un solo badge (`ir loop 1` y Copa
 * por IR > Buscar). Se activa y desactiva con setLoopback(on, echo).
 */
cup_link::Session &cupEchoSession();

// --- Diagnóstico (consola) --------------------------------------------------
/**
 * Recibe cada trama cruda con el resultado de decodificarla como BugBeam
 * (`frame` solo es válida con Status::Ok). Base del sniffer.
 */
using Observer = void (*)(const uint16_t *durations, size_t length,
                          ir_frame::Status status,
                          const ir_frame::Frame &frame);
void setObserver(Observer observer);
/** El observador actual, para encadenarse a él (app qa). */
Observer observer();

/** Transmite una trama suelta (PING); false si el IR está ocupado. */
bool sendFrame(const ir_frame::Frame &frame);
/** Transmite tiempos crudos (marca, espacio...); false si está ocupado. */
bool sendRaw(const uint16_t *durationsUs, size_t length);
/**
 * Transmite un código de TV (services/ir_codes) con su portadora al
 * ciclo de trabajo cfg::ir::TV_CARRIER_DUTY y, al terminar, regresa a
 * la del enlace. Si la del enlace es 0 (puente del
 * DevKit), el código también sale sin portadora. false si está ocupado.
 */
bool sendCode(const uint16_t *durationsUs, size_t length, uint32_t carrierHz);
/**
 * Un botón del control remoto sostenido, como la app de Flipper Zero
 * (presionar = empezar, soltar = parar): envía `press` como sendCode() y,
 * hasta stopHeld(), `repeat` una y otra vez con los silencios de `timing`
 * (el de cada una va al final de la anterior, en el RMT: el periodo no
 * depende del loop). Soltar deja terminar la que está en el aire; `press` ya
 * trae las repeticiones mínimas del protocolo. Se corta solo a
 * cfg::ir::HOLD_MAX_MS. Mientras dura, el badge no duerme.
 * `press` se copia; `repeat` debe vivir mientras heldActive(). false, sin
 * enviar nada, si el IR está ocupado o no han pasado cfg::ir::CODE_GAP_MS
 * desde el último botón.
 */
bool startHeld(const uint16_t *press, size_t pressLength,
               const uint16_t *repeat, const ir_protocol::Repeat &timing,
               uint32_t carrierHz);
void stopHeld();
/** Un botón sostenido sigue en el aire (aunque ya lo hayan soltado). */
bool heldActive();
/** Hay una transmisión en curso. */
bool transmitting();

void setLoopback(bool on, bool echo);
/** Dorsal del Eco (ECHO_NO por omisión): estampa, clave, firma y tiro. Con
 *  los de maestro de villa, un solo badge recorre las 10 villas. */
void setEchoNo(uint16_t badgeNo);
uint16_t echoNo();
bool loopback();
/** Con el lazo y el par virtual: "Eco" busca (yo debo tener el puerto
 * activo para contestar). */
bool echoSearch();
/** Lo que recibió Eco en el último intercambio: mi estampa y mi token. */
const ir_session::Peer &echoPeer();

/** Portadora en Hz (0 = envolvente, para el puente del DevKit). */
bool setCarrier(uint32_t hz);
uint32_t carrier();

/** Tiempos de los símbolos; false si no son coherentes. */
bool setTiming(const ir_frame::Timing &timing);
const ir_frame::Timing &timing();

struct Stats {
  uint32_t framesTx;
  uint32_t framesRx;  // Tramas crudas recibidas
  uint32_t framesOk;  // Decodificadas como BugBeam con CRC correcto
  uint32_t badCrc;    // Forma de BugBeam con bits corruptos
  uint32_t badLength; // Forma de BugBeam cortada
  uint32_t notBeam;   // Otros controles o ruido
  uint32_t sessionsOk;
  uint32_t sessionsFailed; // Sin contar las canceladas
  uint32_t maxSendUs;      // Peor tiempo de ir_transmitter::send()
  uint32_t lastAirtimeMs;  // De la última transmisión
};
Stats stats();

} // namespace ir_link
