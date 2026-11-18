# Firmware — Badge BugCon 2026

Arquitectura base del firmware para el badge basado en **ESP32-S3-MINI-1-N8**.
Se compila con `arduino-cli` y no usa bibliotecas de terceros: solo el core
oficial `esp32:esp32` (Wire, SPI, RMT, LEDC, FreeRTOS y, para el Wi-Fi de
configuración, `esp_wifi` y `esp_http_server` de ESP-IDF).

La referencia de hardware es [Badge_Bugcon_2026_conexiones.md](Badge_Bugcon_2026_conexiones.md).

## Estructura

```
firmware/
├── Badge_Bugcon_2026_conexiones.md   Conexiones del esquema (fuente de los pines)
├── agenda.csv                        Programa del evento (../tools/agenda.py → src/services/agenda.cpp)
├── art/                              Iconos y sprites fuente (../tools/img2bitmap.py → src/ui/icons.cpp)
├── docs/
│   └── CONTROL_REMOTO_Y_TV_GONE.md   Guía de uso del control remoto universal y TV-Gone
├── scripts/
│   ├── bootstrap.sh                  Instala arduino-cli y el core esp32:esp32
│   ├── compile.sh                    Compila con el perfil 'badge' → build/
│   ├── flash.sh                      Compila, detecta el puerto, carga y monitorea
│   └── lib.sh                        Funciones comunes (no se ejecuta solo)
├── build/                            Binarios generados (ignorado por git)
└── badge_bugcon_2026/                Sketch (la carpeta y el .ino deben llamarse igual)
    ├── badge_bugcon_2026.ino         setup()/loop(): arranque e integración
    ├── sketch.yaml                   FQBN por defecto y perfil reproducible
    ├── partitions.csv                Tabla de particiones (el core la usa en lugar de PartitionScheme)
    └── src/                          arduino-cli compila src/ de forma recursiva
        ├── apps/
        │   ├── bringup.h/.cpp        Consola serie de bring-up por bloques (base de la app qa)
        │   ├── challenges.h/.cpp     App "Retos": etapas de N3 y reto de villas, su estado y la pista de la elegida
        │   ├── qa.h/.cpp             QA de producción guiada (A+B sostenidos 2 s al encender, o `QA`) y badge dorado (`QA GOLD`)
        │   ├── boot.h/.cpp           Pantalla de arranque (copa fija + ola de LEDs)
        │   ├── home.h/.cpp           App raíz: el gafete (villa, mi estampa completa con el nickname grande y dorsal) o, si se eligió, una imagen de inicio a pantalla completa; tras el cierre, la estampa de campeón
        │   ├── games.h/.cpp          Lista "Juegos": Penales, Copa BugCon y Futbolito
        │   ├── penalty.h/.cpp        Penales contra la CPU (tanda de 5 y muerte súbita, Guante de Oro)
        │   ├── cup.h/.cpp            Copa BugCon: partido por tácticas con la plantilla del álbum
        │   ├── futbolito.h/.cpp      Futbolito de mesa: el badge acostado, inclinar = barras, golpe = patear
        │   ├── lights.h/.cpp         Luces de N1: "Presiona cualquier botón", colores por villa, ola, apagar y porra
        │   ├── menu.h/.cpp           Menú principal en cuadrícula 3×3 con iconos
        │   ├── settings.h/.cpp       Ajustes: pilas nuevas, brillo de LEDs, pantalla de inicio, cómo usar, y borrar el progreso o todos los datos, con confirmación
        │   ├── card.h/.cpp           Mi Estampa: vista con avatar, nickname con el teclado, catálogo y reparto de stats
        │   ├── album.h/.cpp          Álbum: portada x/N, páginas con huecos numerados, detalle, aviso de especial y Villas con el pedazo de cada una
        │   ├── ir_share.h/.cpp       Menú Infrarrojo, búsqueda, puerto activo y resultado del intercambio
        │   ├── tvgone.h/.cpp         TV-Gone: aviso de uso responsable, región y secuencia de códigos de apagado
        │   ├── remote.h/.cpp         Control remoto universal por marcas: aprende cada botón (Encender, Vol+…) de otros controles y lo repite
        │   ├── frame.h/.cpp          Marco: imagen de un slot a pantalla completa (UPLD/SHOW/CLR por USB)
        │   ├── agenda.h/.cpp         Agenda: programa del evento, charla en curso o próxima según el reloj
        │   ├── desk.h/.cpp           Modo Escritorio (Herramientas): reloj, marco con los slots, temporizador y luz
        │   ├── wifi_setup.h/.cpp     Editar desde el teléfono: Wi-Fi del badge, QR de la red/página y tiempo restante
        │   └── about.h/.cpp          "Acerca de": nombre, versión, MAC, licencia y URL
        ├── config/
        │   └── badge_config.h        Pines, direcciones I²C, tiempos y constantes
        ├── core/
        │   ├── events.h              Catálogo de eventos
        │   ├── event_bus.h/.cpp      Publicar/suscribir sobre una cola de FreeRTOS
        │   └── scheduler.h/.cpp      Planificador cooperativo de tareas periódicas
        ├── drivers/
        │   └── shared_bus.h/.cpp     Árbitro del bus compartido I²C / SPI
        ├── games/                    Reglas de los juegos, header-only y sin Arduino (se prueban en la PC)
        │   ├── engine.h              Motor: estados, RNG PCG32 con semilla, temporizadores; todo recibe `now`
        │   ├── penalty.h             Penales: zonas, potencia, portero de la CPU
        │   ├── cup.h                 Copa: ciclo de tácticas y rivales
        │   └── futbolito.h           Futbolito: cancha de 5 × 7 por ticks y la CPU
        ├── gfx/
        │   ├── framebuffer.h/.cpp    Framebuffer 1 bpp: rotación, inversión, primitivas y texto UTF-8
        │   ├── font.h                Formato de las fuentes bitmap (Latin-1)
        │   ├── qr.h/.cpp             Códigos QR (versión ≤ 10, ECC L/M) con el qrcodegen del core y su dibujo
        │   └── fonts/                Fuentes generadas por ../tools/fontgen.py (no editar) y su licencia OFL
        ├── sensors/
        │   └── accelerometer.h/.cpp  LIS2DH (I²C + INT1): movimiento a 10 Hz y modo juego con click/golpe
        ├── services/
        │   ├── power.h/.cpp          Energía: ACTIVO/REPOSO/SUEÑO/USB, light y deep sleep, holds y contadores de PWR
        │   ├── wifi_config.h/.cpp    AP + servidor HTTP bajo demanda para editar la estampa desde el teléfono
        │   ├── wifi_page.h           Página del teléfono en gzip (../tools/embed_page.py desde ../web/phone/; no editar)
        │   ├── captive_dns.h         DNS del portal cautivo: todo nombre → la IP del AP (sin Arduino)
        │   ├── storage.h/.cpp        LittleFS (registros atómicos con versión y CRC) y NVS
        │   ├── identity.h/.cpp       Dorsal y K_dev (NVS), firma de la estampa y tokens HMAC-SHA256
        │   ├── card.h/.cpp           Mi estampa (card.bin) y catálogo provisional de villas y posiciones
        │   ├── ir_frame.h/.cpp       Tramas BugBeam: tiempos IR <-> bytes, CRC-16 (lógica pura)
        │   ├── ir_session.h/.cpp     Sesión de intercambio HELLO → CARD ↔ CARD → ACK (lógica pura)
        │   ├── cup_link.h/.cpp       Copa por IR: plantillas, semilla por commit-reveal y tácticas (lógica pura)
        │   ├── ir_link.h/.cpp        Enlace IR: dueño del TX/RX, sin eco propio, escucha antes de hablar
        │   ├── agenda.h/.cpp         Programa del evento, generado por ../tools/agenda.py (no editar el .cpp); next() sin Arduino
        │   ├── ir_codes.h/.cpp       Códigos de apagado de TV, generados por ../tools/ir_codes.py (no editar el .cpp)
        │   ├── ir_protocol.{h,cpp}   Protocolo, dirección y comando de un código capturado, como Flipper Zero (control remoto; lógica pura)
        │   ├── ir_remote.h/.cpp      Marcas (fijas y propias) y botones aprendidos del control remoto, un archivo por botón
        │   ├── album.h/.cpp          Álbum (album.bin): alta deduplicada con token, índices y estadísticas
        │   ├── specials.h/.cpp       Estampas especiales: catálogo, hitos de colección, firma con mi clave
        │   ├── challenge_engine.h/.cpp Retos de N3: etapas, estados, datos del vestidor (pistas, hashes de las flags, texto cifrado) y tiros recibidos por IR
        │   ├── champion.h/.cpp       Estampa de campeón: foto de las estadísticas al cierre (campeon.bin)
        │   ├── secrets.h/.cpp        Secretos de N2: código Konami, comando oculto y Morse de cabeza
        │   ├── slots.h/.cpp          4 imágenes del gafete/marco (slotN.bin) en el formato del keychain
        │   ├── token_store.h        Páginas de tokens de IA: el análisis de la línea `TOKENS` (sin Arduino, se prueba en la PC)
        │   └── usb_protocol.h/.cpp   Protocolo USB (INFO, UPLD, DEL..., NICK, CARD, AVTR, AVRD, ALBM, PWR, QA, FLAG, GOLAZO, SHARES, TIME, LED, TOKENS) y entrada serie de la consola
        ├── ui/
        │   ├── app_manager.h/.cpp    Pila de apps, tabla APPS[], ruteo de botones y barra de estado
        │   ├── theme.h/.cpp          Tema "SE-retro": fuente, barras de título y de teclas, dibujo de iconos y sprites
        │   ├── card_face.h/.cpp      Cara de una estampa (nickname, avatar, posición, rareza, stats): álbum y Mi Estampa
        │   ├── keyboard.h/.cpp       Teclado en pantalla con el D-pad (nickname de Mi Estampa, nombre de una marca del control remoto)
        │   ├── icons.cpp             Iconos de 16×16 y sprites, generados por ../tools/img2bitmap.py desde ../art/ (no editar)
        │   └── led_fx.h/.cpp         Animaciones no bloqueantes de los LEDs con límite de brillo y corriente
        ├── peripherals/
        │   ├── buttons.h/.cpp        6 botones con antirrebote y pulsación larga
        │   ├── leds.h/.cpp           6 × WS2812E-1313 vía RMT
        │   ├── epaper.h/.cpp         E-paper 1.54" 200×200 (SSD1681) por SPI: init, refresco completo y parcial sin bloquear, deep sleep tras cada refresco, duraciones
        │   ├── ir_receiver.h/.cpp    TSOP34436, captura de tiempos por ISR con filtro de glitches
        │   └── ir_transmitter.h/.cpp LED IR por RMT: portadora por hardware (36 kHz o la que se pida), no bloquea
        └── utils/
            └── log.h                 Macros LOG_E/W/I/D con nivel en compilación
```

## Capas y reglas de dependencia

Cada capa incluye solo las de abajo (las flechas de la derecha son eventos,
no `#include`):

```
  .ino         MODULES[] (orden de init), APPS[], scheduler::add(), loop() y sueño
    │
  apps/        Pantallas: una app_manager::App por archivo; se suscriben en su init()
    │  ├──────────────► games/   reglas puras (header-only, sin Arduino)
    ▼  ▼
  ui/          app_manager (pila, botones, cuadros), theme, card_face, keyboard, led_fx
    │  ├──────────────► gfx/     framebuffer, fuentes, QR (sin Arduino)
    ▼
  services/    Estado y lógica: storage, card, album, ir_link, power, usb_protocol…
    │                                       ▲ suscriben
    ▼                                       │
  peripherals/, sensors/  ───publican──►  core/event_bus   core/scheduler
    │
    ▼
  drivers/shared_bus        config/badge_config.h y utils/log.h: todos los leen
```

Excepciones hacia arriba, a propósito: `services/power` y `services/secrets`
usan `ui/led_fx` (destello al despertar, Morse), `services/usb_protocol` usa
`ui/app_manager` (`QA` abre la app qa, `PWR` lee el tiempo por app) y
`ui/card_face` dibuja un `card::Card`. Ningún archivo fuera del `.ino`
incluye `apps/` (salvo apps entre sí: Ajustes borra los récords de los
juegos; y `services/champion`, que congela los récords de `apps/penalty` en
la estampa de campeón).

1. **Los módulos de hardware no se incluyen entre sí.** Se comunican publicando
   eventos; los servicios y las apps deciden qué hacer con ellos.
2. **Las ISRs solo publican** (`event_bus::publishFromISR`). Ningún acceso a I²C,
   SPI o Serial dentro de una interrupción.
3. **Nadie usa `Wire` o `SPI` directamente**: siempre `shared_bus::acquire()` /
   `release()`.
4. **Los `update()` no bloquean.** Las operaciones largas (refresco de la e-paper)
   se inician y su fin llega como evento (`DisplayRefreshDone`).
5. **Ningún número de hardware fuera de `badge_config.h`.**

### Interfaz de cada módulo

Cada módulo es un `namespace` con funciones libres (el hardware es único, no hace
falta instanciar objetos):

| Función    | Propósito                                                       |
|------------|-----------------------------------------------------------------|
| `init()`   | Configura el periférico; devuelve `false` si falla              |
| `update()` | Trabajo periódico no bloqueante (solo si el módulo lo necesita) |
| resto      | Operaciones de lectura/escritura propias del dispositivo        |

### Eventos

`core/events.h` es el catálogo. `event_bus::dispatch()` corre en `loop()`,
fuera de las ISRs, así que los suscriptores pueden usar I²C, SPI y el flash.

| Evento               | Origen            | `source`       | `value`                   | Suscriptores |
|----------------------|-------------------|----------------|---------------------------|--------------|
| `ButtonPressed`      | buttons           | `buttons::Id`  | 0                         | app_manager, power, specials (Debut), secrets (Konami), bringup |
| `ButtonReleased`     | buttons           | `buttons::Id`  | ms presionado             | app_manager, power |
| `ButtonLongPress`    | buttons           | `buttons::Id`  | ms presionado             | app_manager |
| `MotionDetected`     | accelerometer ISR | 0              | 0                         | app_manager, power, bringup |
| `Tap`                | `accelerometer::readClick()` (modo juego) | 0 | `CLICK_SRC` | app_manager, power |
| `IrFrameReceived`    | ir_receiver       | 0              | duraciones capturadas     | ir_link, power |
| `IrTxDone`           | ir_transmitter    | 0              | ms en el aire             | ir_link |
| `IrLinkChanged`      | ir_link           | `ir_session::State` | `ir_session::Result` si terminó un intercambio, 0 si no | album, challenge_engine, apps/ir_share |
| `IrAvatarChanged`    | ir_link (fase del avatar) | 1 mientras dura, 0 al terminar | trozos que mandé \| los que tengo `<< 8`, o `ir_avatar::Result` al terminar | apps/ir_share |
| `CupLinkChanged`     | ir_link (sesión de la Copa) | `cup_link::State` | `cup_link::Result` si terminó, 0 si no | apps/cup |
| `DisplayRefreshDone` | epaper            | 0              | ms que tardó el refresco  | bringup, apps/qa |
| `ImageShowRequested` | usb_protocol      | slot, o `slots::NONE` (CLR) | 0            | apps/frame |
| `CardChanged`        | card (consola, `NICK`/`CARD`/`AVTR`, Mi Estampa, teléfono) | 0 | 0 | app_manager (redibuja), specials, apps/card (avatar) |
| `AlbumChanged`       | album (alta, actualización, carga en lote) | 0 | estampas en el álbum | specials (hitos de colección) |
| `SpecialAwarded`     | specials          | `card::SPECIAL` o `card::CHALLENGE` | número de la especial | apps/album (aviso) |

`app_manager` pasa a la app de arriba los botones, `MotionDetected` y `Tap`
por su `onEvent`; los demás eventos los atiende quien se suscribe.

**Agregar un evento:**

1. Un valor en `EventType` de `core/events.h`, antes de `Count`, con el
   significado de `source` y `value` en su comentario (y una fila aquí).
2. Publicarlo con `event_bus::publish(tipo, source, value)` o, desde una
   ISR, `publishFromISR()`. Un evento lleva solo dos números: el dato grande
   se lee del módulo que lo publicó (p. ej. `ir_receiver` guarda la trama).
3. Suscribirse con `event_bus::subscribe(tipo, manejador)` (firma
   `void (const Event &, void *contexto)`) en el `init()` del servicio o de
   la app. La tabla es una sola para todos los eventos:
   `cfg::sys::MAX_SUBSCRIBERS` = 32 y hoy se usan 28. Si se llena,
   `subscribe()` devuelve `false` y el `init()` lo reporta en el arranque;
   súbela en `badge_config.h`.

## Compilar y cargar

Todo se hace con los scripts de [scripts/](scripts/), desde `firmware/`. Usan el
perfil `badge` de `sketch.yaml`, así que la versión del core es siempre la fijada
ahí.

### 1. Preparar el entorno (una sola vez)

```bash
./scripts/bootstrap.sh
```

Instala `arduino-cli` en `~/.local/bin` si falta, agrega el índice de placas de
Espressif e instala `esp32:esp32` en la versión de `sketch.yaml`. En Linux avisa
si tu usuario no está en el grupo `dialout`/`uucp`. Es idempotente; además,
`compile.sh` y `flash.sh` lo ofrecen automáticamente si detectan que falta algo.

### 2. Compilar

```bash
./scripts/compile.sh                 # compila → build/
./scripts/compile.sh -L 4            # con logs de depuración
./scripts/compile.sh --clean         # recompila desde cero
./scripts/compile.sh -o ~/builds     # además copia los .bin a ~/builds
```

| Opción                  | Efecto                                                          |
|-------------------------|-----------------------------------------------------------------|
| `-L, --log-level <0-4>` | Nivel de log (0 = nada … 4 = debug); por defecto, el de `log.h` |
| `-o, --output <dir>`    | Copia `<sketch>.ino.merged.bin` (se graba en `0x0`) y `<sketch>.ino.bin` |
| `--clean`               | Descarta la caché de compilación                                |
| `-v, --verbose`         | Salida detallada del compilador                                 |
| `-y, --yes`             | No pide confirmación                                            |

La imagen completa exportada con `-o` se puede grabar sin `arduino-cli`:

```bash
esptool --chip esp32s3 write-flash 0x0 ~/builds/badge_bugcon_2026.ino.merged.bin
```

> `merged.bin` está rellenado con `0xFF` hasta 8 MB: grabarlo **borra
> `littlefs` (el álbum) y `vestidor`**. Para actualizar un badge con datos, graba
> solo la app (`<sketch>.ino.bin` en `0x10000`) o usa `flash.sh`.

### 3. Cargar y monitorear

```bash
./scripts/flash.sh                   # compila, autodetecta el puerto y carga
./scripts/flash.sh -m                # carga y abre el monitor serie
./scripts/flash.sh -n                # carga el último build sin recompilar
./scripts/flash.sh -p /dev/ttyACM1   # fuerza un puerto
./scripts/flash.sh -L 4 -m           # logs de depuración + monitor
```

| Opción                  | Efecto                                                     |
|-------------------------|------------------------------------------------------------|
| `-p, --port <puerto>`   | Puerto serie del badge (autodetectado si se omite)         |
| `-m, --monitor`         | Abre el monitor serie tras cargar (baudios de `badge_config.h`) |
| `-n, --no-build`        | Usa los binarios de `build/` (incompatible con `-L` y `--clean`) |
| `-L, --log-level <0-4>` | Nivel de log al compilar                                   |
| `--clean`               | Recompila desde cero                                       |
| `-v, --verbose`         | Salida detallada de compilación y carga                    |
| `-y, --yes`             | No pide confirmación                                       |

Cualquier script muestra su ayuda con `-h`.

El badge usa el USB nativo del ESP32-S3 (Hardware CDC). Si la carga falla,
mantener **BOOT** (SW2), pulsar y soltar **RESET** (SW3), soltar BOOT y volver a
ejecutar `flash.sh`; después de cargar en modo bootloader, pulsar **RESET** para
arrancar el firmware.

> El nivel de log se pasa con `build.defines`, no con `build.extra_flags`:
> sobrescribir este último borra los flags de USB CDC que el core pone para el
> ESP32-S3. Si compilas a mano con `arduino-cli`, usa
> `--build-property "build.defines=-DBADGE_LOG_LEVEL=4"`.

## App qa de producción

Se abre con **A+B sostenidos 2 s al encender** (`cfg::qa::BOOT_HOLD_MS`; si se
sueltan antes el badge arranca normal) o con el comando USB `QA`. Su primera
línea dice cómo salir: "Salir: apaga y enciende" (B solo sale al terminar).

`src/apps/qa` guía al operador por cinco bloques, en la e-paper y por serie
(una línea `RESULT` por bloque y una final):

| Bloque | Prueba | Operador |
|---|---|---|
| `btn` | Los 7 botones presionados **y soltados** en 30 s (uno en corto nunca se suelta) | Presiona cada botón |
| `led` | Rojo, verde y azul en los 6 LEDs, en ciclo | A = se ven bien, B = no |
| `acc` | `WHO_AM_I` y configuración del LIS2DH | — |
| `epd` | Reset del panel y tablero en un refresco completo cronometrado (300–4000 ms; fuera de rango = BUSY/RST defectuoso) | A = tablero completo, B = no |
| `ir` | PINGs al badge dorado, que los devuelve: 3 ecos en ≤ 6 envíos | Apunta el badge al dorado |

En la pantalla final A repite y B sale; B no sale a media prueba. No hay
prueba de batería: el badge no mide VBAT.

El **badge dorado** es un badge bueno con este mismo firmware y `QA GOLD`
abierto (pantalla "Badge dorado" con los ecos devueltos; B sale). En el DevKit,
con el puente IO18 → IO17 y `ir carrier 0`, un solo badge es el probado y el
dorado: `QA GOLD` y luego `QA`.

Los botones de la QA no dan la especial "Debut" (primer botón del asistente).

### Línea de provisión

`tools/provision.py` hace todo con un badge conectado: lee la MAC (esptool),
asigna el dorsal (el que ya tenga esa MAC en el CSV o el menor libre de
1..400), graba el `merged.bin` de `firmware/build/` hasta el final de la app y
borra `littlefs` (~23 s; los 8 MB completos tardan ~90 s), escribe
`K_dev = HMAC-SHA256(K_master, MAC || dorsal)` en NVS con `id prov`, lo
confirma con `id`, corre `QA` y anota el resultado en `provision.csv`
(`no,mac,fecha,puerto,resultado,segundos,detalle`, que también lee
`verify_album.py --macs`). Con PASS reinicia el badge; con FAIL deja el FAIL
en pantalla. Con `--vestidor DIR` graba en la misma pasada
`DIR/vestidor-NNN.bin` (NNN = el dorsal) en la partición `vestidor`: los datos
del reto N3 y el tiro de ese badge, que genera `tools/challenges/` (privado,
fuera de este repositorio hasta el evento).

Los badges maestros de villa se provisionan con `--villa V` (0..9, el orden
del catálogo de villas): dorsal `901 + V` y, con PASS, `CARD` deja en su
estampa la villa `V`, su nombre de nickname ("Live Hacking" para la 9: el
nickname mide 16 B) y de handle el pedazo `V` del reto de villas
(`villa_shares` de `DIR/secrets.json`, 20 hex: `--villa` exige `--vestidor` y
sin `secrets.json` no graba nada). Se provisiona un solo maestro por villa (sin repuestos).

```bash
./tools/provision.py -p /dev/ttyACM0 --master <K_master hex> --vestidor <DIR>
./tools/provision.py -p /dev/ttyACM0 --master <K_master hex> --vestidor <DIR> --villa 3
# Varios puertos: una instancia por puerto con el mismo CSV
# --no 17 fija el dorsal · --no-flash solo provisiona y corre la QA (y graba
# el vestidor si se pasa --vestidor)
# DevKit: --before "ir carrier 0" --before "QA GOLD"
```

## Consola de bring-up

La consola de bring-up por bloques (`src/apps/bringup`) corre en paralelo con
la UI y la pone en pausa mientras dura una prueba (y tras `gfx`, `qr` o
`led R G B`, hasta el siguiente comando). Abre el monitor
(`./scripts/flash.sh -m`) y escribe `help`. Al abrir el puerto saluda con un
banner (ninguna línea empieza con `OK`/`ERR`, así que los clientes del
protocolo lo saltan como un log). Hay un comando que no sale en `help` (N2,
ver [Secretos](#secretos-de-n2-srcservicessecrets)).

| Comando | Prueba |
|---|---|
| `info` / `sum` / `stop` | Chip, MAC, motivo del reinicio e `init()` de cada módulo / resumen / cancelar |
| `btn` | Presionar los 7 botones en 30 s |
| `led` · `led R G B [brillo]` · `led off` | Secuencia visual · color fijo para medir consumo (sin los límites de `led_fx`) |
| `fx` · `fx <efecto> [brillo]` · `fx off` · `fx stat` | Demo de `led_fx` con confirmación visual · efecto en segundo plano (`wave`, `radar`, `goal`, `error`, `load`, `fill`) · apagar · brillo, mA estimados, peor `update()` y color del LED 0 (`led0=rrggbb`, antes del brillo) |
| `acc` | WHO_AM_I, \|g\| en reposo e INT1 al sacudir |
| `acc sim <x> <y> <z>` · `acc sim` | Lectura simulada en mg para quien lee el acelerómetro (`accelerometer::read()`; el DevKit no tiene LIS2DH) · volver al sensor |
| `acc game [s] [n] [mg]` | Modo juego del futbolito (100 Hz + *click* en Z por INT1) durante `s` segundos (30), leyendo golpe y X/Y/Z como la app; imprime cada golpe. PASS si hubo `n` golpes (0 = prueba de golpes falsos) y regresó a 10 Hz con INT1 de movimiento. `mg` = umbral (`cfg::futbolito::CLICK_THS_MG`) |
| `acc tap` · `acc tap st` | Golpe simulado (lo entrega el siguiente `readClick()`, también durante `acc game`) · golpe eléctrico con el autotest del sensor (~380 mg en Z en el LIS3DH del DevKit: usar `mg` ≤ 368) |
| `i2c [addr]` | Escaneo del bus I²C; PASS si responde `addr` (sin `addr`, el LIS2DH) |
| `gfx [rot] [inv]` | Escena de prueba del framebuffer en la e-paper (rotación 0/90/180/270, inversión 0/1); responde `OK` con el tiempo de dibujo. No es un bloque de QA |
| `qr <L\|M> <texto>` · `qr shot` | Código QR de `gfx/qr` en la e-paper (el texto admite espacios y UTF-8, hasta 271 B con L y 213 B con M); responde `QR <módulos> v<versión> ecc=<L\|M\|Q\|H> escala=<px> codificar=<µs> dibujar=<µs>`, la matriz en hex (una fila por línea, 1 = oscuro) y `OK` · captura de la e-paper en el formato de `ui shot` |
| `bus [n] [addr]` | Estrés I²C/SPI alternado (10 000 ciclos); con `addr`, verifica por ACK de otro dispositivo I²C |
| `epd [n]` | BUSY/RST, tablero y duración del refresco completo (300–4000 ms). Con `n`, además n cuadros por `epaper::show()` como la UI (parcial, y completo cada `PARTIALS_PER_FULL`) y al final uno casi en blanco que se queda en pantalla para revisar fantasmas: `RESULT epd PASS parcial=<min>/<prom>/<max> ms … completo_max=<ms> … timeouts=<n>`; PASS si ningún parcial pasa de `EPD_PARTIAL_MAX_MS` (1000) ni hay timeouts. `epd 1022` = prueba de resistencia del panel (~1000 cuadros; el cuadro en blanco cae en el 30.º parcial, el peor caso); `epd 30` = solo ese peor caso |
| `irrx [s]` · `sniff [s]` · `irtx [n] [B]` | Recepción IR: tramas BugBeam (CRC, pérdidas por `seq`), glitches y otros controles (`CODE <protocolo> A=0x… C=0x…`, como Flipper Zero) · igual con el volcado crudo en µs · n tramas PING de B bytes para `irrx` en otro badge |
| `irloop [n] [B]` · `irx [n]` · `ircar [hz]` · `irtv` | Lazo TX→RX (contenido y error de tiempos) · intercambios completos contra el par virtual "Eco" alternando quién busca (meta < 3 s; `tiros=<x de Eco>/<x mío>` = el tiro que recibió cada lado; después de cada uno, la fase del avatar de los dos lados en `IRAV`/`IRAVECO`) · portadora medida con el PCNT en el pin del LED y su ciclo de trabajo (`ciclo=33%`) · cada código de TV de `services/ir_codes` por el lazo, tramo por tramo contra la base (`RESULT irtv PASS ok=11/11 err_marca=… err_espacio=…`). En el DevKit: puente IO18–IO17 e `ir carrier 0` para `irloop`/`irx`/`irtv` |
| `ir` · `ir port <0\|1>` · `ir send` · `ir cancel` · `ir loop <0\|1>` · `ir echo` · `ir cupecho` · `ir carrier <hz>` · `ir timing [lm ls m s0 s1]` · `ir tv [i]` · `ir remote [b [k]]` · `ir replay <b> <k>` · `ir press <b> <k>` · `ir release` · `ir export <b>` · `ir import …` · `ir put <b> <k> <ver> <bytes>` · `ir brand add <nombre>` · `ir brand rm <b>` | Estado y contadores del enlace, más la línea `IRAV estado=<activa\|libre> tx=<n>/<N> rx=<n>/<N> ms= loop=<peor vuelta del loop> fin=<motivo> completo= intacto= guardado=` de la última fase del avatar (y `IRAVECO` con el lazo) y la línea `IRCOPA estado= ultimo= escucha= lista= lado= rival= semilla= jugada= eco=<estado>/<jugada>` de la Copa por IR · puerto activo 10 min · buscar e intercambiar · cancelar · lazo con "Eco" (y "Eco Copa") para probar la UI con un badge · Eco busca · el Eco de la Copa busca (probar *Copa por IR › Esperar*) · portadora (0 = envolvente) · tiempos de símbolo en µs (sin números, los de `badge_config.h`) · lista los códigos de TV (`TV <i> <marca> <protocolo> <Hz> n=<tiempos> aire=<ms>`) / envía el `i` con su portadora y mide el ciclo de trabajo en su primera marca (`TV ciclo=50%`; 100 % sin portadora) (apuntar a una TV) · marcas del control remoto (`BRAND <b> botones=<aprendidos> propia=<0\|1> <nombre>`) / botones de la marca `b` (`REMOTE <b> <k> <botón> <protocolo> <Hz> n=<tiempos> [A=0x… C=0x…] parsed|raw`, `-` = vacío; `parsed` = guardado como protocolo, dirección y comando) / con `k`, solo ése y los tiempos que envía (`RAW n …`) · envía el botón `k` de la marca `b` como un toque de A en la app (solo la pulsación; `ERR` si el anterior sigue en el aire) · mantiene el botón `k` de `b` como A sostenida en la app (la trama y sus repeticiones) hasta `ir release` (que sin botón sostenido no hace nada; el tope de 30 s también lo suelta) · imprime la marca `b` en formato `.ir` de Flipper Zero (`EXPORT <b> <nombre>` y el archivo; los botones vacíos o dañados no salen; un código reconocido sale `parsed`, "Otro" y Sharp en `raw` a su portadora) · carga un botón desde un `.ir` (`parsed <b> <k> <protocolo> <A> <C>`, o `raw <b> <k> <Hz>`, `data <t> …` por partes de una línea y `end`; `ERR protocol`, `ERR carrier` o `ERR valor` y el botón no cambia; lo usa `tools/ir_import.py`) · agrega una marca propia (`BRAND <b> <nombre>`; admite espacios) / borra la propia `b` con sus botones · escribe el botón `k` de `b` con esa versión y esos bytes de relleno, sin validar (para probar un botón dañado) |
| `part` | Tabla de particiones grabada contra `partitions.csv`, uso de NVS y de LittleFS |
| `fs` · `fs test [n]` | Archivos de LittleFS · n ciclos (100) de guardar/leer/verificar 2 KB + ida y vuelta de un blob en NVS |
| `fs stress` · `fs check` · `fs clean` · `fs rm <archivo>` | Guarda sin parar hasta `stop` o un corte · verifica lo que quedó tras el corte · borra el archivo de prueba · borra un archivo de LittleFS (`fs rm tvgone.bin` vuelve a mostrar el aviso de TV-Gone) |
| `ui` · `ui bat <0-100\|-1>` · `ui ir <0\|1>` · `ui time <h> <m>` · `ui shot` | Pila de apps, pantalla, `hora=`, cuadros y tiempos (`led` = del evento al LED) · batería e IR de la barra de estado; hora del reloj conservando la fecha (sin fecha: el día E, 2026-11-24) · captura del último cuadro en hex (`tools/ui_shot.py` la guarda como PNG) |
| `key <botón> [ms]` | Simula `up`, `down`, `left`, `right`, `a`, `b` o `boot` por el mismo camino que un botón real; `ms` ≥ 800 = pulsación larga; `key a+b` = A y B juntos |
| `card` · `card nick <texto>` · `card team\|pos <n>` · `card no <n>` · `card avatar` · `card reset` | Estampa del gafete (con stats, handle, flags y su firma) y catálogo · nickname (admite espacios y UTF-8, hasta 16 B) · villa o posición (-1 = ninguna) · dorsal de desarrollo (0 = sin dorsal; `ERR` si el badge está provisionado) · el avatar que subió `AVTR`, en hex · borrar `card.bin` y `avatar.bin`. El configurador usa `NICK`/`CARD`/`AVTR` y en el badge se edita con la app Mi Estampa; la consola queda para pruebas |
| `album` · `album list` · `album add <no> [team] [rar]` · `album special <id> [rar]` · `album award [i]` · `album forge <no>` · `album fill <n> [s]` · `album clear` · `album qr` | Contador x/N, estampas por tipo, rareza y villa, duración del guardado · una línea por estampa (orden, dorsal, tipo, villa, rareza, token y el nonce que lo cubre) · estampa de asistente de prueba, firmada con la clave de desarrollo de ese dorsal y la MAC de este badge, con su token hacia mí (nonce al azar; `team` -1 = sin villa; un 901..910 lleva un pedazo de prueba de 20 hex en el handle) · estampa especial de prueba, firmada con mi clave · catálogo de especiales con las que tengo; con `i`, gana la i-ésima (`specials::award`) · estampa con firma inválida (rareza cambiada tras firmar; el badge la guarda y `verify_album.py` la rechaza) · dorsales 1..n y especiales 1..s de prueba con un solo guardado (nonce fijo por dorsal). `special`, `award` y `fill` con especiales dan `ERR badge provisionado` en un badge provisionado: ahí las especiales solo se ganan · borrar `album.bin` · `OK <texto del QR del álbum> v<versión> ecc=<L\|M\|Q\|H> x/400` |
| `album stress` · `album check` | Agrega las estampas de `fill` una a una (cada una reescribe `album.bin`) e imprime `saved=<n>` tras cada guardado, hasta `stop`, el álbum lleno o un corte · tras el corte, verifica que `album.bin` cargó y que cada entrada es la de `fill`/`stress`, en orden y sin repetidas (`RESULT album PASS count= cap= …`) |
| `album av [no]` · `album avadd <no> [g]` · `album avfill [g]` · `album avstress` · `album avcheck` | Avatares recibidos (`album_avatars`): lista con dorsal, CRC, cubeta y lugar, o la imagen de un dorsal en hex y el tiempo de lectura · guarda un avatar de prueba (patrón `g`; el mismo, `ya lo tenía`) · uno por cada asistente que no tenga · guarda sin parar hasta `stop` o un corte · verifica que cada avatar del índice se lee y es el de su dorsal (`RESULT album PASS avatares= verificados= tmp=`). `album` imprime también `AV avatars= buckets= init= save=` |
| `chal` · `chal clear` · `chal add <x> <y>` | Retos: `CHAL 1=<estado> 2=<estado> 3=<estado> 4=<estado> vestidor=<0\|1> villas=<0\|1> tiros=<n>` con `bloqueada`, `abierta` o `superada` (4 = reto de villas); `vestidor`/`villas` = el vestidor trae los datos de N3 / el bloque del reto de villas; `tiros` cuenta el mío y los recibidos. La flag se prueba con `FLAG <texto>` (protocolo) · borra los tiros recibidos (`chal.bin`) · guarda un tiro (`y` en 32 hex) como si llegara por IR: `TIRO nuevo\|repetido\|falso\|lleno\|flash` |
| `id` · `id test` · `id token <no> <nonce>` · `id prov <no> <K_dev hex>` · `id clear` | Identidad: `ID prov=<0\|1> no=<dorsal> key=<id de la clave> mac=<MAC> card=<estampa firmada en hex>` · autoprueba (RFC 4231, firma y token; `token=<µs>`) · mi token hacia un dorsal con su nonce (u32, decimal o 0x) · provisión de desarrollo (64 hex a NVS) · borrar la identidad de NVS. Se verifican en la PC con `tools/identity.py` |
| `pwr bat [mAh]` | Pilas consumidas (µAh) y nivel del indicador; con mAh las fija (prueba de los iconos) |
| `pwr low` | Aviso "Cambia las pilas" y deep sleep, como tras un brownout (el puerto desaparece; un botón despierta) |
| `pwr cpu 80\|160\|240` · `pwr light\|deep <s>` | Frecuencia de CPU · sueño para medir consumo (antes de dormir deja el gafete en pantalla) |

Cada prueba termina con `RESULT <bloque> PASS|FAIL <detalle>`.

La consola acepta la tecla de borrar e ignora las flechas, rechaza argumentos
que no sean números completos (`ERR argumento inválido`) y líneas de más de
319 caracteres (`cfg::usb::MAX_LINE`), y descarta lo que
llegue en los primeros 200 ms tras abrir el puerto (el eco que Linux devuelve del
log de arranque). Un script que abra el puerto debe esperar ≥ 0.3 s antes de
escribir. Las líneas las lee `services/usb_protocol`: las que empiezan con una
palabra en MAYÚSCULAS son del [protocolo USB](#protocolo-usb) y las
demás llegan a la consola.

## Protocolo USB

`src/services/usb_protocol` porta los comandos del e-ink-Keychain con su mismo
contrato: líneas ASCII terminadas en `\n` (se acepta `\r\n` y se responde
`\r\n`), **una respuesta por comando** (`OK …` o `ERR <motivo>`), payloads
binarios de longitud fija justo después de la línea. El host ignora las líneas
que no empiezan con `OK`/`ERR` (logs del firmware) y no manda otro comando
hasta tener la respuesta.

| Comando | Respuesta | Acción |
|---|---|---|
| `INFO` | `OK BB26 <fw> no=<dorsal> panel=<W>x<H> album=<k>/<N> slots=4 current=<slot\|-1> used=<bits> home=<slot\|-1>` | Estado; `used` = un `0`/`1` por slot, el 0 primero; `home` = la imagen de inicio (`-1` = el gafete) |
| `UPLD <n>` + B bytes | `OK` · `OK slow=<ms>` | Guarda el slot n (0–3) y lo muestra; el payload debe llegar completo en 3 s |
| `SHOW <n>` | `OK` · `OK slow=<ms>` | Muestra el slot n |
| `READ <n>` | `OK <B>` + B bytes | Devuelve el slot n tal como se guardó |
| `CLR` | `OK` · `OK slow=<ms>` | Pantalla en blanco; los slots no cambian |
| `DEL <n>` | `OK` · `OK slow=<ms>` · `ERR badslot` · `ERR flash` | Deja el slot n vacío (borra su imagen; un slot ya vacío también da `OK`). Si era la imagen de inicio, vuelve al gafete; si estaba en pantalla, la deja en blanco |
| `HOME <n>` · `HOME OFF` | `OK` · `ERR badslot` · `ERR empty` | El slot n (con imagen) reemplaza al gafete en reposo, con la franja de la selección y el pie encima; `OFF` vuelve al gafete. Se guarda en `home.bin` y sobrevive a un reinicio; la estampa de campeón la reemplaza |
| `DBG` | `OK busy=<0\|1> float=<0\|1> postrst=<0\|1> panel=<0\|1>` | BUSY en reposo, BUSY flotante (sin panel), BUSY tras un reset y si la e-paper volvió a iniciar |
| `NICK <texto>` | `OK` | Nickname de mi estampa (UTF-8; quita los espacios de los extremos y recorta a 16 B sin partir un carácter) |
| `CARD` + 48 B | `OK` | Campos editables de mi estampa; el badge la firma |
| `AVTR` + 1152 B | `OK` | Avatar de 96×96 en el formato de las imágenes |
| `AVRD` | `OK <A>` + A bytes · `ERR empty` | Devuelve el avatar que guardó `AVTR` (`empty` si no hay); el configurador lo dibuja en la plantilla del gafete |
| `ALBM` | `OK <bytes>` + bytes | Mi estampa y el álbum con tokens, para exportar y verificar |
| `ALAV` | `OK <bytes>` + bytes · `ERR badcmd` (firmware sin avatares) | Los avatares recibidos por IR (`"ALAV"`, formato 1, `count` u16 y `count` × dorsal u16, crc u16, imagen de 512 B de 64×64). El configurador y `badge_usb.py album -o x.json` lo piden tras `ALBM` y guardan el `.json` v2; con `badcmd` guardan el v1 |
| `PWR` | `OK estado=<e> ACTIVO=<ms> REPOSO=<ms> SUENO=<ms> USB=<ms> ligero=<n> dormido=<ms> profundo=<n> completos=<n> parciales=<n> completo_ms=<ms> completo_max_ms=<ms> parcial_ms=<ms> parcial_max_ms=<ms> epd_timeouts=<n> ir=<n> apps=<app>:<ms>,…` | Energía: tiempo en cada estado, sueños, refrescos de la e-paper con la duración del último y la más larga de cada tipo (salud del panel: ~1.5 s completo y ~0.64 s parcial en el DevKit), transmisiones IR y ms con cada app arriba, desde el encendido (sobreviven al deep sleep, que cuenta como SUENO) |
| `QA` | `OK`, luego `RESULT qa_<bloque> PASS\|FAIL <detalle>` por bloque y `RESULT qa PASS\|FAIL btn=… led=… acc=… epd=… ir=…` | Abre (o reinicia) la QA de producción; también con A+B presionados al encender. Ver [App qa](#app-qa-de-producción) |
| `QA GOLD` | `OK` | Abre el badge dorado: devuelve los PING de la QA de otros badges |
| `FLAG <texto>` | `OK <etapa>` · `ERR wrong` · `ERR locked` · `ERR flash` | Flag de un reto de N3, verificada por hash en el badge: pega la estampa de la etapa (también en un badge provisionado). `locked` = es la flag de una etapa cuya anterior falta. Sin vestidor, todas son `wrong`. Ver [Retos](#retos-de-n3-srcserviceschallenge_engine) |
| `SHARES` | `OK <n> <x>:<y>,<x>:<y>,…` · `ERR locked` | Tiros de N3: el mío primero y los recibidos por IR; `x` en decimal, `y` en hex. `locked` mientras la etapa 3 esté bloqueada |
| `GOLAZO` | `OK` · `ERR flash` | Comando oculto de N2, igual que `golazo` en la consola; no sale en `help`. Ver [Secretos](#secretos-de-n2-srcservicessecrets) |
| `TIME <s>` | `OK` · `ERR badtime` | Fija el reloj: segundos desde 1970 **en hora local** (no hay zona horaria; `tools/badge_usb.py time` los calcula con la de la PC). `badtime` si no es un número o es anterior a 2025 |
| `LED <rrggbb>` | `OK` · `ERR badcolor` | Notificador: los 6 LEDs de ese color, con los límites de `led_fx`; `000000` los apaga. Se apagan solos al quitar el USB (`power` deja el estado USB) o si otro efecto los reemplaza |
| `TOKENS <entrada> <salida> <caché_lect> <caché_escr> <total_7d> <meta> [<nombre>]` | `OK` · `ERR badtokens` · `ERR full` | Tokens de IA para la vista Tokens del modo Escritorio: los de hoy (día local de la PC) y el total de 7 días, enteros decimales u64 con un espacio entre ellos; `meta` = presupuesto diario (0 = sin meta). `nombre` (herramienta o modelo, 1–`cfg::desk::TOKENS_NAME_MAX` = 27 B de UTF-8, sin espacios en las orillas; `Total` si falta) elige la página: uno nuevo la agrega al final, hasta `TOKENS_PAGES` = 8 (`full`). Todo lo que sigue al 6.º número es el nombre (con espacios: "Claude Code"), así que un 7.º campo no es un error. Solo RAM, con la hora de llegada; no abre la app. `badtokens` si falta un campo, un número no es un entero decimal, se desborda o el nombre es inválido (`tools/badge_usb.py tokens <6 números> [--nombre N]`) |
| `CAMPEON` | `OK album=<k>/<N> especiales=<k>/<N> retos=<k>/<N> penales=<ganados>/<jugados> atajadas=<n> racha=<n> pantalla=<0\|1>` · `ERR flash` | Estampa de campeón (mesa de soporte): toma la foto de las estadísticas y deja el gafete en la e-paper con refresco completo **antes** de responder (~1.7 s), así ya se puede desconectar; `pantalla=0` si no se pudo dibujar. Repetirlo vuelve a tomar la foto (`tools/badge_usb.py campeon`). Ver [Estampa de campeón](#estampa-de-campeón-srcserviceschampion) |

Errores: `ERR badcmd` (comando desconocido o argumento de más), `badslot`,
`empty`, `timeout` (payload incompleto en 3 s) y `flash`; `NICK` y `CARD`
agregan `badnick` (vacío, caracteres de control o UTF-8 mal formado),
`badver`, `badteam`, `badpos`, `badstats` y `badhandle`. Con un error la
estampa no cambia.

- **Imagen:** B = `cfg::slots::BYTES` (200×200 → 5000 B, como el keychain):
  1 bpp, filas completas, MSB primero, 1 = blanco, del tamaño `panel` de
  `INFO`, que es la pantalla tal como la ve la UI. Se guarda tal cual en
  `slotN.bin` (registro atómico de `services/storage`) y la app `frame` la
  dibuja 1:1. B = atrás.
- **Sin bloquear:** el payload se lee por partes en cada vuelta del loop y la
  imagen se muestra con el evento `ImageShowRequested`; el `OK` no espera al
  refresco. Como el keychain, `UPLD`, `SHOW` y `CLR` responden `OK slow=<ms>`
  si el **último** refresco de la e-paper pasó de `EPD_REFRESH_MAX_MS`
  (4000 ms) o llegó al timeout: con BUSY o RES# mal todos tardan, así que el
  configurador lo avisa desde la primera imagen. La cola RX del USB (`cfg::sys::SERIAL_RX_BUFFER`) cabe un
  payload completo: el HWCDC descarta lo que no cabe.
- **Mi estampa:** `CARD` lleva los bytes 0–47 de la estampa v1
  (`card::Card`) con los textos rellenos de NUL. Se toman
  `nickname` (no vacío), `team` y `position` (índice del catálogo o `0xFF` =
  ninguna), `stats` (cada una ≤ `cfg::card::STAT_MAX` = 99 y la suma ≤
  `STAT_BUDGET` = 200, los mismos que aplica la app Mi Estampa; el reparto
  final está por definir) y `handle` (puede ir
  vacío); `version` debe ser 1, y `type`, `badge_no`, `rarity` y `flags` los
  pone el badge (`flags`: 0x01 hay avatar, 0x02 hay handle; de lo que llega solo se
  toma 0x04 = el avatar no sale por IR, la casilla "Compartir mi avatar"). Cada cambio se
  firma (`identity::signCard`), se guarda en `card.bin` y publica
  `CardChanged`, que redibuja el gafete. El avatar va en `avatar.bin`; la
  estampa mide 64 B y el avatar (64×64) sale aparte, después de la estampa
  (ver Enlace infrarrojo BugBeam).
- **`ALBM`:** cabecera de 80 B (`"ALBM"`, formato 1, `provisioned`, MAC base,
  `count` u16, 2 B reservados, mi estampa firmada) y `count` entradas de 80 B
  tal como están en `album.bin` (estampa, token, orden, nonce; ver
  `album::Entry`), en orden de llegada y en little endian. Con la MAC y el
  dorsal de cada badge, `tools/verify_album.py` (fuera de línea) re-deriva
  `K_dev` y verifica firmas y tokens. Se envía de una vez (≈ 40 ms con el
  álbum lleno, 32 KB) para que ningún log se meta entre los bytes; si el host
  deja de leer, el badge corta la respuesta tras `cfg::usb::SEND_STALL_MS`
  (250 ms) sin lugar en la cola TX, en vez de esperar los 2 s por escritura
  del HWCDC.
- **Mayúsculas = protocolo:** una línea cuya primera palabra va toda en
  mayúsculas es del protocolo (`INFO`); las demás son de la consola (`info`).
  Agregar un comando (`TIME`, `FLAG`) es una línea en `COMMANDS[]`.
- **Al abrir el puerto** el host espera ≥ 0.3 s (lo que llega antes se
  descarta, como en la consola) y deja **DTR en alto**: DTR bajo con RTS alto,
  aunque sea un instante, es la señal con la que esptool reinicia el ESP32-S3.
  pyserial y Web Serial abren con DTR y RTS en alto; abrir con
  `dtr=False, rts=False` en pyserial reinicia el badge.

**Modo USB:** para el evento se queda el **Hardware CDC** del
ESP32-S3 (USB Serial/JTAG, `303A:1001`, sin controlador en Windows 10+, macOS ni
Linux; `USBMode=hwcdc,CDCOnBoot=cdc` en `sketch.yaml`, y `usb_protocol.cpp` no
compila con otro modo). El configurador
([`web/configurator/index.html`](../web/configurator/index.html): un solo HTML
sin dependencias, se abre desde `file://` y no hace peticiones de red)
usa Web Serial: imagen a slot o avatar con la vista previa exacta, estampa
(`CARD`), plantilla "Copa BugCon" y "Guardar .json": lee `ALBM` y guarda
`album_<dorsal>.json` en la computadora (formato `bb26-album`).
El `.json` lleva la exportación completa en base64 (`albm`) y un resumen
(dorsal, MAC, `provisioned`, `count`, `fw`, fecha); quien lo lee
(`web/album`, `tools/verify_album.py`) solo confía en `albm` y rechaza un
resumen que no coincida. Su catálogo y sus límites son los del firmware:
`python3 -m unittest tools/test_configurator.py` lo revisa (también los del
álbum web).

**Navegadores:** bajo el título, una línea dice qué usar ("Abre este archivo
en Chrome, Edge o Brave de una computadora y conecta el badge con un cable USB
de datos"). Web Serial solo existe en Chrome, Edge y Brave de
escritorio (Brave lo trae activado, sin flags), y solo en contexto seguro:
`file://`, `localhost` o `https://`. Por `http://` desde una IP de la red el
navegador lo esconde. Sin Web Serial, el configurador explica el motivo y
deshabilita Conectar: si es una página insegura, pide abrir el archivo
descargado (`file://`); en un teléfono, usar una computadora o el Wi-Fi del
badge; en Firefox o Safari, recomienda Chrome, Edge o Brave. El
selector solo lista el badge
(`usbVendorId` `0x303A`). Si falla, el mensaje dice qué hacer: si no se eligió
ningún puerto, revisar el cable de datos o el permiso "Puertos serie"
(`brave://`, `chrome://` o `edge://settings/content/serialPorts`); si el puerto
está ocupado o no hay permiso, cerrar el otro programa y, en Linux, entrar al
grupo `dialout` (`sudo usermod -aG dialout $USER` y volver a iniciar sesión).
Windows 10+ y macOS no piden controlador ni permisos.

**Linux: VMIN=0 rompe Web Serial.** Chrome y Brave no fijan VMIN al abrir el
tty. Si un programa con pyserial (esptool, `badge_usb.py`, las pruebas) lo
dejó en 0, el `read()` del navegador vuelve vacío y Chromium lo toma por
"device has been lost": el configurador escribe (el badge ejecuta los
comandos), pero nunca recibe la respuesta. El kernel guarda ese valor para
cada `ttyACMn` aunque se desconecte el cable. El configurador lo detecta en
cuanto abre y dice qué hacer: `stty -F /dev/ttyACM0 min 1`. `badge_usb.py`
(también desde `verify_album.py`) y `ui_shot.py` dejan VMIN=1 al cerrar.

El álbum web ([`web/album/index.html`](../web/album/index.html), un solo
HTML sin dependencias, desde `file://` y sin red) muestra el álbum como la app
del badge: "Todas" con un hueco por dorsal, una página por villa, "Sin
villa" y Especiales, con el detalle de cada estampa (la inicial: `ALBM` no
trae avatares) y la descarga de los contactos que compartieron su handle como
`.vcf` (vCard 3.0). Los maestros de villa (901..910) no son contactos: su
handle es el pedazo del reto de villas y el detalle lo muestra como "Pedazo". Lee el `.json` de "Guardar .json" o el `.bin` de `ALBM`
("Abrir .json" o arrastrar). Con `index.html#/A/<dorsal>/<bitmap>/<tag>` (la
ruta del QR del badge) muestra solo los dorsales del bitmap; el destino del QR
está pendiente. No verifica firmas ni tokens: eso lo hace
`tools/verify_album.py` con `K_master`.

**Aviso de privacidad:** el configurador, la página del teléfono, el
álbum web y el `LEEME.txt` tienen una sección "Privacidad" (`id="privacy"` en
las páginas): no hay servidor ni almacenamiento central; la estampa (nickname,
villa, posición, stats y dorsal) viaja por IR y se queda en el álbum del
otro badge; el handle solo va si se marca la casilla; el avatar sale por IR (64×64)
salvo que se desmarque "Compartir mi avatar" y el gafete no sale del badge; el `.json` (y los `.vcf`) traen nicknames y handles de otros;
y se borra con Ajustes > "Borrar datos". `tools/test_configurator.py` revisa
que el aviso siga en las cuatro.

**Distribución:** los asistentes descargan
`bugcon26-configurador.zip` (el configurador, el álbum web y un `LEEME.txt`
con las instrucciones de [`web/LEEME.txt`](../web/LEEME.txt)), lo
descomprimen y abren `configurator/index.html`; no hay servidor. Al publicar
un release en GitHub, `.github/workflows/web_configurator.yml` corre las
pruebas de la PC y adjunta el `.zip`; el enlace fijo a la última versión es
`https://github.com/ElectronicCats/badge-bugcon-2026/releases/latest/download/bugcon26-configurador.zip`.
Para armarlo a mano: `./tools/package_web.py dist/bugcon26-configurador.zip v1.0.0`
(reproducible: los mismos archivos y la misma versión dan el mismo `.zip`).
Las páginas conservan su carpeta para que "Ver el álbum" (`../album/index.html`)
funcione; `tools/test_configurator.py` revisa que los enlaces del `.zip`
existan y que no haya URLs externas.

`usb_protocol::hostConnected()` dice si hay un host con el puerto abierto
(la base del estado USB de `power`: no hay VBUS en un GPIO). TinyUSB CDC + MSC con la
unidad `BUGCON26` (configurador embebido, patrón `html_data.h` del keychain)
queda para la actualización post-evento.

`tools/badge_usb.py` (pyserial) es un cliente del protocolo: `info`,
`upload <n> <imagen.pbm|.bin>`, `show <n>`, `read <n> -o <archivo>`, `clr`,
`dbg`, `nick "<texto>"`, `card [--nick --team --pos --stats a,b,c,d
--handle]` (cambia solo los campos indicados), `avatar <96x96.pbm|.bin>`,
`album -o <archivo>` (`.json` = el de "Guardar .json"), `pwr` y `raw "<línea>"`. Las imágenes PBM (P4) deben medir lo
que dice `panel`. `tools/verify_album.py` verifica una exportación
(`album.bin`, el `.json` de "Guardar .json" o `-p <puerto>`) con `K_master` (`--master`; sin él,
`DEV_MASTER` si el badge no está provisionado) y la MAC de cada dorsal
(`--mac NO=MAC` o `--macs` con el CSV de la provisión; `--self-mac` usa la del
badge que exporta para los dorsales sin MAC: Eco y las estampas de prueba del
DevKit). Una estampa repetida en la exportación (mismo tipo y número) o la del
propio badge no cuentan. Las especiales y de reto se verifican con la
clave del que exporta (`especial, firma OK`) y no llevan token: no son
intercambios. La línea `villas: n/10 verificadas` cuenta las estampas de los
maestros (901..910) con firma y token válidos, y la especial "Gira de villas"
solo vale con las 10: si no, queda `sin respaldo (n/10)` y no cuenta (el
badge la pega con solo ver los dorsales). Sale con 0 solo si todo se verificó. Con
`--qr "<texto>" --mac NO=MAC` verifica el texto del QR del álbum: el
tag y las estampas del bitmap.
`tools/test_verify_album.py` (`python3 -m unittest tools/test_verify_album.py`)
prueba esos rechazos sin badge: firma alterada o de otro badge, token
falsificado, de otro receptor o con otro nonce, repetidas, la propia, otra
`K_master`, exportaciones truncadas, el álbum lleno, la gira de villas
(10/10, un maestro falsificado, el repuesto con otra MAC) y el QR del álbum
(bitmap o dorsal alterados, otra maestra o MAC, texto mal formado), y el
`.json` `bb26-album` (ida y vuelta, resumen que no coincide, mal
formado).

## Particiones (`partitions.csv`)

| Partición | Tipo / subtipo | Offset | Tamaño | Uso |
|---|---|---|---|---|
| `nvs` | data / nvs | `0x9000` | 20 KB | Identidad provisionada y ajustes |
| `otadata` | data / ota | `0xE000` | 8 KB | App activa (OTA post-evento) |
| `app0`, `app1` | app / ota_0, ota_1 | `0x10000`, `0x340000` | 3264 KB c/u | Firmware |
| `littlefs` | data / littlefs (`0x83`) | `0x670000` | 1472 KB | Estampa, álbum, partidas, retos, slots |
| `vestidor` | data / `0x40` | `0x7E0000` | 64 KB | Reto N3: la cabecera de 1 KB la lee `challenge_engine` al arrancar; la graba `provision.py --vestidor`. No es un sistema de archivos |
| `coredump` | data / coredump | `0x7F0000` | 64 KB | Volcado de fallas (el core lo graba en flash) |

- El core usa `partitions.csv` porque está en la raíz del sketch. `sketch.yaml`
  conserva `PartitionScheme=default_8MB` solo porque fija el tamaño máximo del
  binario, igual al de `app0`/`app1`: si cambian aquí, ese límite deja de valer.
- `otadata` tiene que quedar en `0xE000` (ahí graba `boot_app0.bin` el upload
  del core); por eso `nvs` mide 20 KB.
- Las etiquetas `littlefs` y `vestidor` se repiten en `cfg::storage`.
- **No usar `LittleFS.begin()` del core:** monta con `grow_on_mount = true` y,
  si en la partición queda un LittleFS más grande (el de `default_8MB` mide
  1536 KB), littlefs aborta con un assert y el badge se reinicia. Sin grow,
  littlefs monta ese sistema con el tamaño de su superbloque y escribiría fuera
  de la partición. `storage::init()` monta con `esp_vfs_littlefs_register()` y
  `grow_on_mount = false`, y formatea si `esp_littlefs_info()` no da el tamaño
  de la partición.

## Almacenamiento (`src/services/storage`)

Primer módulo de `MODULES[]`. Monta LittleFS en `/fs` (lo formatea si no tiene
formato o es de otro tamaño; `storage::formattedOnBoot()` lo indica) y abre el
namespace `badge` de NVS.

- **Registros** (`save` / `load`): cada archivo se guarda completo con una
  cabecera `BB26` + versión + longitud + CRC-32. `save` escribe `<nombre>.tmp`
  y lo renombra (atómico en littlefs): un corte deja la versión anterior o la
  nueva. `load` devuelve -1 si el archivo no existe, no cabe en el búfer o el
  CRC no coincide.
- **Migración:** `load` entrega la versión guardada; si es menor que la actual,
  quien usa el registro (álbum, estampa…) lo convierte y lo vuelve a guardar.
  El servicio no conoce el contenido.
- **NVS** (`getBlob` / `setBlob` / `eraseKey`): **solo datos que se escriben
  una vez** (identidad de la provisión). En la prueba de reinicios a media
  escritura, NVS perdió por completo un blob que se reescribía sin parar;
  LittleFS no perdió ningún registro. Ajustes y nickname van en un registro de
  LittleFS. `getBlob` falla si la clave no mide exactamente lo
  pedido.
- Se usa stdio (`fopen`, `rename`) sobre el VFS de ESP-IDF, sin el wrapper
  `LittleFS`/`FS` del core.
- Costo medido en DevKit: guardar 2 KB + leer + NVS ≈ 86 ms (peor `save`
  ≈ 230 ms). Bloquea el loop: guardar al terminar una acción (intercambio,
  partida), no en cada cuadro.

Prueba de cortes durante escrituras (`tools/fs_powercut.py`, en la raíz del
repo; requiere pyserial): reinicia el badge por RTS en momentos aleatorios de
`fs stress` y corre `fs check` después de cada reinicio.

```bash
./tools/fs_powercut.py -n 200 -p /dev/ttyACM0
./tools/fs_powercut.py --album -n 200   # cortes durante el alta del álbum
```

Con `--album` corta durante `album stress` (álbum de 300–475 estampas, cada
alta reescribe 24–38 KB en 0.5–0.8 s) y tras cada reinicio exige
`album check` PASS y que sigan todas las estampas del último `saved=` que llegó
al host: un alta confirmada no se pierde.

Con `--avatars` corta durante `album avstress` (400 estampas, un avatar de
64×64 por asistente; cada guardado reescribe una cubeta de 12 KB en 0.2–0.4 s)
y tras cada reinicio exige `album check` con las mismas estampas y
`album avcheck` PASS (cada avatar del índice se lee y es el de su dorsal, sin
cubetas mezcladas) con al menos los del último `saved=`.

### Identidad (`src/services/identity`)

Va en `MODULES[]` entre `storage` y `card`. Implementa la identidad con el
HMAC-SHA256 del mbedTLS del core (94 µs por firma o token en el S3):

| Valor | Cálculo (u16/u32 en little endian) |
|---|---|
| `K_dev` | `HMAC(K_master, MAC(6) ‖ badge_no)` — lo calcula la provisión; `K_master` no entra al firmware |
| Firma de la estampa (`sig`) | `HMAC(K_dev, estampa[0..47])[0..15]` |
| Token de A hacia B | `HMAC(K_A, "XCHG" ‖ A.no ‖ B.no ‖ nonce_B)[0..7]`; `nonce_B` es el del HELLO de B |

- **Provisión:** blob `identity` (36 B: versión 1, reservado, dorsal u16,
  `K_dev`) en el namespace `badge` de NVS, que solo se escribe ahí.
  `tools/identity.py` da `nvs_record()` para generar la imagen NVS; en
  desarrollo, `id prov <no> <hex>` escribe lo mismo por la consola.
- **Sin provisionar (desarrollo):** la clave se deriva igual con la maestra
  pública `identity::DEV_MASTER` y el dorsal de `card no`. Todo funciona y se
  verifica en la PC; con la `K_master` real, `verify_album.py` lo rechaza.
- **Verificación:** las claves son simétricas y por badge, así que un badge
  **no puede** verificar la firma ni el token de otro. `ir_session` pone mi
  token en cada CARD y guarda en `Peer::localNonce` el nonce que cubre el
  token recibido; el álbum guarda ambos para `verify_album.py`. En el badge solo se
  verifica lo hecho con una clave conocida: la propia (`id test`) y la del par
  virtual "Eco" (`irx` comprueba firma y token en los dos sentidos).
- `tools/identity.py` (raíz del repo) es la referencia de las mismas cuentas
  para `provision.py` y `verify_album.py`:

```bash
./tools/identity.py key --mac F4:12:FA:52:03:F8 --no 7 --master <K_master hex>
./tools/identity.py card <128 hex de 'id'> --mac F4:12:FA:52:03:F8   # DEV_MASTER
./tools/identity.py token --from 7 --to 999 --nonce 0x1234ABCD --tok <16 hex> --mac ...
```

### Mi estampa (`src/services/card`)

La estampa v1 (64 B, igual en flash y por IR) en el registro
`card.bin`. Va en `MODULES[]` después de `identity`. Sin archivo queda la
estampa por omisión: nickname "Jugador XXXX" (fin de la MAC), sin villa,
posición ni dorsal.

- `setNickname()` quita los espacios de los extremos y recorta a 16 B sin
  partir un carácter UTF-8; rechaza texto vacío o con caracteres de control.
- `setTeam()` / `setPosition()` aceptan un índice del catálogo o `card::NONE`.
  El catálogo es **provisional** hasta confirmarlo: el índice viaja en la estampa, así
  que una vez repartidos los badges solo se agrega al final.
- `setFields()` (comando USB `CARD`) toma de los bytes 0–47 de una
  estampa el nickname, la villa, la posición, las stats (presupuesto
  `cfg::card::STAT_*`) y el handle; responde un `card::Edit` con el campo que
  no es válido y en ese caso no cambia nada.
- **Avatar** (`AVTR`): `setAvatar()` guarda 96×96 1 bpp
  (`cfg::card::AVATAR_*`) en `avatar.bin` y marca `FLAG_AVATAR`; `avatar()`
  lo lee. Al arrancar, la marca se alinea con la existencia del archivo (un
  corte entre los dos guardados no la deja desfasada). `FLAG_HANDLE` se pone
  solo según el handle. Lo dibujan la app Mi Estampa y el gafete.
- Cada cambio se guarda de inmediato (atómico), solo se aplica si se guardó y
  publica `CardChanged`; `app_manager` redibuja (el servicio no conoce la UI).
- **Firma y dorsal**: cada guardado firma la estampa con
  `identity::signCard()` (`sig`), y al arrancar (`syncIdentity()`) se re-firma
  y toma el dorsal de la provisión. Sin provisionar, el dorsal lo fija
  `card no` (se guarda aquí) y de él sale la clave de desarrollo; provisionado,
  `setBadgeNo()` falla.
- En el badge la edita la app Mi Estampa con estas mismas funciones:
  las reglas (texto, catálogo, presupuesto) son las mismas por USB y en el
  badge.
- `rarityName()` y `statName()` dan los nombres de la rareza (Común, Plata,
  Oro) y de las estadísticas (ATK, DEF, HAX, SUE).

### Álbum (`src/services/album`)

Las estampas recibidas en el registro `album.bin`: entradas de 80 B (la
estampa de 64 B tal como llegó, con su firma; el token de 8 B; el orden de
llegada; mi nonce del intercambio, que cubre el token, y 2 B reservados en
ceros), todas en RAM (`cfg::album::CAPACITY` = 480 → 38 KB).
Va en `MODULES[]` después de `ir_link`.

- **Alta** (`add`): una estampa se identifica por (tipo, número): el dorsal en
  las de asistente y el id en las especiales y de reto. Se rechaza
  (`Invalid`) la de otra versión, tipo o rareza, sin número (0, sin
  provisionar), sin nickname o con mi dorsal. Si ya estaba: `Updated` si cambió
  algo (el otro editó su nickname) conservando el **primer token**, o
  `Duplicate` sin escribir el flash. `Full` al llegar a la capacidad.
- **Intercambio IR:** se suscribe a `IrLinkChanged` y guarda `ir_link::peer()`
  cuando termina en `Ok`, solo si es de asistente (una especial no se recibe
  de otro badge: la genera cada uno). Se suscribe antes que `apps/ir_share`, así la
  pantalla de resultado ya conoce `lastResult()` ("¡Nueva!" o "Ya la tenías") y el
  contador.
- **Persistencia atómica:** cada cambio reescribe `album.bin` completo con
  `storage::save()`; el cambio solo se aplica en RAM si se guardó. Cada
  guardado publica `AlbumChanged` (value = estampas).
- **Índices** en RAM, rehechos al consultar tras un cambio: por número
  (`find`, `specialAt`) y por villa (`teamCount`/`teamAt`; una villa
  fuera del catálogo cuenta como "sin villa"). `collected()` es la "x" de
  "x/400": asistentes con dorsal de 1 a `cfg::album::ATTENDEES` más la mía, que
  no se guarda (ya viene pegada en su hueco).
- **Costo medido en DevKit:** guardar 1–4 estampas, 11–150 ms; el álbum lleno
  (400 + 20 especiales, 33.6 KB), 536–800 ms, que bloquean el loop al terminar
  un intercambio; a la capacidad (399 + 81 especiales, 38.4 KB), 679–774 ms.
  Abrir y dibujar cualquier pantalla del álbum lleno, ≤ 1.3 ms.
- **Álbum lleno:** una estampa nueva da `Full` (no se escribe); una
  repetida sigue dando `Duplicate`/`Updated`. La pantalla del intercambio dice
  "Álbum lleno" (o "No se guardó" si fue inválida o falló el flash).
- **Firma y token:** se guardan tal como llegan, con el nonce. El badge no los
  puede verificar (son de la clave del otro): los verifica
  `tools/verify_album.py` sobre la exportación (`ALBM`). Por lo mismo, una repetida con firma inválida
  (alterada o de otro badge que dice ser ese dorsal) reemplaza los datos de la
  buena en el álbum, aunque conserva su primer token: `verify_album.py` la
  rechaza. Las entradas guardadas
  por versiones anteriores del firmware tienen el nonce en ceros (eran bytes reservados); un
  intercambio repetido completa el token y el nonce si estaban en ceros.
- **QR del álbum:** `qrText()` arma la URL de la vista rápida
  web: `cfg::album::QR_URL` + `<dorsal>/<bitmap>/<tag>`. El bitmap
  (`bitmap()`, 50 B) son los huecos de `collected()` (el dorsal n en el bit
  n − 1, MSB primero, con la mía) y el tag es
  `HMAC-SHA256(K_dev, "ALBQ" || dorsal u16 LE || bitmap)[0..7]`
  (`identity::albumTag()`), ambos en base32 de RFC 4648 sin relleno. Todo en
  mayúsculas para que el QR use el modo alfanumérico: 116–120 caracteres =
  **versión 5 con corrección M** (45 módulos con el margen), también con el
  álbum lleno. El tag solo dice que el bitmap salió de ese badge (lo verifica
  `tools/verify_album.py --qr` re-derivando `K_dev`); no lleva tokens. Las
  especiales no van: el QR es la vista rápida de los dorsales y así su versión
  no cambia; se ven con la exportación (`ALBM`). El dominio de
  `cfg::album::QR_URL` era del hosting retirado: destino pendiente.

### Estampas especiales (`src/services/specials`)

Las genera el propio badge (no hay roles ni estaciones) y las pega en su
álbum. Va en `MODULES[]` después de `album`.

- **Catálogo** (`DEFS[]`, PROVISIONAL hasta confirmar el catálogo): una línea por `specials::Id`
  con tipo, número, rareza, nombre (campo nickname, ≤ 16 B) y descripción
  (campo handle, ≤ 20 B). (tipo, número) identifica la estampa en el álbum,
  `ALBM` y la web: no se renumera. Tipo 2 (especial): 1 Debut,
  2 Primer pase, 3 Convocado (10/400), 4 Titular (50), 5 Capitán (100),
  10 Guante de Oro, 20 Código Konami, 21 Consola oculta, 22 Mensaje Morse,
  30 Gira de villas (los 10 badges maestros, dorsales 901..910).
  La descripción dice cómo se ganó, sin jerga ("Secreto con flechas",
  "Etapa 1 de Retos"): es la línea de abajo del aviso y del detalle.
  Tipo 1 (reto): 1 La Previa, 2 El Vestidor, 3 Tanda final, 4 Reto de villas.
- **Quién las da:** los hitos de colección (`Def::earned`) los revisa el
  servicio al arrancar y con cada `AlbumChanged` (Primer pase = la primera
  estampa de asistente; 10/50/100 = el contador x/400, que incluye la mía);
  Debut, con el primer `ButtonPressed` (N1). Las demás las da quien detecta el
  logro con `specials::award(Id)`: Guante de Oro, los secretos de N2
  y los retos de N3 (`challenge_engine`).
- **Firma:** `identity::signCard` con mi clave, sin token (no hay
  intercambio): `verify_album.py` la verifica con la clave del
  que exporta, así que copiada al álbum de otro badge no verifica. Si cambia
  mi clave (provisión, `card no`), las especiales que ya no verifican se
  firman de nuevo (al arrancar y con `CardChanged`; `card::syncIdentity()`
  lo publica si cambió la firma).
- **Aviso:** cada estampa nueva publica `SpecialAwarded` (source = tipo,
  value = número) y `apps/album` muestra sobre cualquier pantalla
  "¡Estampa especial!" (o "¡Reto superado!") con su cara y el gol en los LEDs;
  A ("OK", al soltarla) o B ("Atrás") lo cierran. Si llegan varias seguidas
  (hasta 4), salen de una en una en orden; más allá solo quedan en Especiales.
- **Producción:** el QA de fábrica presiona botones (Debut): la
  provisión debe dejar el álbum vacío (`album clear`).
  `web/album` acepta la ruta en mayúsculas (o minúsculas); el tag lo
  verifica `tools/verify_album.py --qr`.

### Retos de N3 (`src/services/challenge_engine`)

- **Etapas** (`STAGES[]`, en el orden de la cadena): cada una da su estampa
  de reto (La Previa, El Vestidor, Tanda final). Después de la cadena va el
  **reto de villas** (`VILLA_STAGE`, etapa 4 del hash): no depende de N3, se
  abre con la especial "Gira de villas" y da su estampa (Reto de villas).
- **Datos en el vestidor, no en el código:** el código es público (GPL-3.0),
  así que nada de N3 vive en el firmware. La partición `vestidor` empieza con
  una cabecera de 1 KB (`struct Vestidor`, magic `BB26VST2`): los 3 hashes de
  las flags, el tiro de este badge, cuántos tiros hay en la tabla, el texto
  cifrado de la etapa 1 (lo muestra "Acerca de", `FONT_5X8`, ≤ 10 renglones
  de ≤ 40) y las 3 pistas (≤ 3 renglones de ≤ 32). En `0x2000` va la tabla
  de tiros: 8 B por dorsal, `SHA-256("BB26TIRO" || tiro)[:8]`, que no revela
  ningún tiro. El blob de la etapa 2 (`0x1000`) el firmware no lo lee. En
  `0x3000`, aparte de la cabecera, va el bloque del reto de villas
  (`struct Villa`, magic `BB26VLA1`: hash de su flag y pista); sin él el reto
  de villas no está disponible y N3 sigue igual, y un vestidor con solo ese
  bloque (el de los maestros de villa) no trae N3.
  La genera `tools/challenges/` (privado hasta el evento: textos, claves y
  soluciones) y la graba `provision.py --vestidor`; un `arduino-cli upload`
  no la toca. Sin cabecera válida (`chal` → `vestidor=0`), no hay pistas ni
  texto cifrado y ninguna flag de N3 es correcta; sin el bloque de villas
  (`villas=0`), tampoco la del reto de villas.
- **Verificación:** solo hashes,
  `SHA-256("BB26FLAG" || etapa (u8, desde 1) || flag UTF-8)`
  (`./tools/identity.py flag <etapa> '<flag>'`); los espacios de los extremos
  no cuentan y sí las mayúsculas. El flash se lee, así que el hash se ataca
  fuera de línea: cada flag lleva ≥ 64 bits al azar.
- **Estados:** `bloqueada` (falta la anterior; en el reto de villas, la
  "Gira de villas"), `abierta` o `superada`;
  superada = la estampa de la etapa está en el álbum, sin archivo propio. Una
  flag correcta de una etapa bloqueada da `ERR locked` y no cuenta.
- **Pistas:** la app "Retos" (menú) dice arriba "Retos para hackers:
  empieza en Acerca de." (quien entra sin buscarlos sabe que no son para
  todos) y muestra las etapas con su estado y la
  pista de la elegida (arriba/abajo); una etapa bloqueada no muestra la suya.
  En la etapa 3 muestra además "Tiros reunidos: n". El reto de villas
  bloqueado dice "Visita las 10 villas para abrirlo: n/10". Una etapa sin sus
  datos en el vestidor muestra "-" en lugar del estado y "Este badge no trae
  este reto." en lugar de la pista.
- **Tiros:** mi tiro (x u16 + y de 16 B) viaja al final de mi CARD en cada
  intercambio IR (76 → 94 B; una CARD sin tiro sigue valiendo). Los que
  llegan se guardan en `chal.bin` (hasta `cfg::challenges::MAX_SHARES` = 16,
  uno por x, sin el mío) **solo si coinciden con la tabla del vestidor**: un
  tiro inventado por IR (el de "Eco", x = 999, es falso a propósito) no ocupa
  lugar ni la x de un badge real. Se leen con `SHARES`; el badge no los
  combina. `chal add <x> <y>` prueba un tiro por el mismo camino. "Borrar
  progreso" (Ajustes) también los borra.
- **Modelo de amenazas:** el flash se lee y se escribe, así que
  quien quiera se da las estampas de reto en su propio badge (reescribiendo
  `album.bin`, el vestidor o el firmware). Esas estampas no prueban nada:
  el premio de N3 se valida en persona con la flag. Romper un reto no da
  ninguna clave de identidad (el vestidor no lleva `K_dev` ni `K_master`) ni
  estampas en el álbum de otro (por IR solo entran estampas de asistente).

### N1, luces (`src/apps/lights`)

Para quien nunca ha visto el badge: "Presiona cualquier botón" y cada botón
enciende los LEDs (meta: ≤ 30 s sin instrucciones).

| Entrada | LEDs |
|---|---|
| D-pad | Los 6 del color de una villa (→/↓ la siguiente, ←/↑ la anterior) y su nombre en la pantalla; el primer toque enciende la de mi estampa (o Hardware) |
| A | Ola de estadio (`Wave`) |
| B | Apagar; B sostenido regresa al gafete, como en todas las apps |
| Sacudir | Porra: el gol de `led_fx` (`Goal`) con `SHAKE_HITS` (3) lecturas seguidas de \|a\| > `cfg::lights::SHAKE_MG` (1500 mg, leído cada 100 ms), a ≤ `SHAKE_GAP_MS` (500 ms) una de otra; otra tras 500 ms sin lecturas sobre el umbral |

Un gol (la porra, o el aviso de "Debut" que sale con el primer botón) tapa el
color o la ola; al terminar, Luces vuelve a encender lo que había.
Al cerrar el aviso de "Debut" sale una vez la invitación a personalizar la
estampa (Mi Estampa, abajo).

- **Dónde:** en el primer arranque queda debajo de la bienvenida mientras el
  badge no tenga "Debut" (el primer botón, `services/specials`), así que el
  asistente la ve al sacar el badge de la caja (la QA de la provisión no da
  Debut). Después, ↑/↓ desde el gafete la abren.
- **Pilas:** al salir apaga sus LEDs (`Fill`/`Wave`) y tras `IDLE_ROOT_MS`
  (60 s) sin botones la UI regresa al gafete, así que no quedan encendidos.
- **Colores** (orden de `card::teamName()`): Hardware verde, RF amarillo,
  Rookie cian, OT naranja, Payments azul, BugBounty rojo, WoSec morado, APT
  blanco, Nación Hacker lima, Live Hacking magenta.
- **Por qué 3 lecturas:** con el LIS3DH del DevKit, una sacudida suave da
  3-5 lecturas de 1.6-1.9 g en ~1 s (una fuerte, hasta 2.9 g), pero levantar
  el badge da un pico solo de ~2 g, que con una lectura bastaba para una
  porra falsa; dejarlo en la mesa llega a ~1.3 g.
- **Prueba sin sensor:** `acc sim 0 1200 1000` (|a| ≈ 1560 mg) sostenido
  ≥ 300 ms es una sacudida y `acc sim 0 0 1000`, reposo. `SHAKE_MG`,
  `SHAKE_HITS` y `SHAKE_GAP_MS` son **VERIFICAR** en la PCB: caminar con el
  badge colgado no debe llegar, una sacudida sí.

### Futbolito de mesa (`src/apps/futbolito`)

Vista cenital de un futbolín con el badge **acostado sobre la mesa**; reglas
en `games/futbolito.h` (cancha de 5 × 7, 3 goles o 170 ticks). En
"Juegos" y con `game fut [semilla]` (sin premio: también en un badge
provisionado).

| Pantalla | Qué pasa |
|---|---|
| "Pon el badge sobre la mesa" | Con \|z\| ≥ `FLAT_MG` (850 mg) durante `FLAT_MS` (1 s) toma el cero de la inclinación (promedio de ese segundo) y empieza en modo mesa. A = modo botones (en el cordón, sin sensor) |
| Partido | Un tick por cuadro de la e-paper (`app_manager::idle()`, al menos `TICK_MS` = 800 ms). Inclinar (eje `TILT_AXIS`, signo `TILT_SIGN`) da el shift −2…+2 con `futbolito::tiltShift()`: ±1 a `TILT_DEADBAND_MG` (80), ±2 a + `TILT_STEP_MG` (120), se suelta `TILT_HYST_MG` (30) abajo; se toma al empezar cada tick e ignora `TAP_BLANK_MS` (150 ms) tras un golpe. Golpe (click del acelerómetro) o A = patada en el tick siguiente. En modo botones Izq/Der mueven las barras un paso |
| Pausa | Levantado (\|z\| < `LIFT_MG`, 580 mg ≈ 55°; inclinar fuerte para jugar no basta) durante `LIFT_MS` (500 ms), solo en modo mesa: suelta `power::Hold::Game` y apaga los LEDs; de vuelta en la mesa 1 s, sigue con un cero nuevo (o A, con botones) |
| Final | Ganaste/perdiste/empate, marcador, duración y golpes. A = "Otra" (vuelve a "Pon el badge sobre la mesa") |
| Tutorial | Sale solo mientras no exista `futbolito.bin` (se crea al terminarlo o saltarlo; "Borrar datos" lo borra) y con Arriba en "Pon el badge sobre la mesa". 5 pantallas de reglas y 3 retos sobre la cancha con la CPU quieta: atrapar el balón 3 veces (Izq/Der; con el badge plano en la mesa 1 s, la inclinación como en el partido y Izq/Der ya no, hasta levantarlo como en la pausa), cruzar el tiro para vencer al portero que tapa el centro (A o golpe) y atajar un tiro que puede rebotar en la banda. B lo salta, Izq regresa en las pantallas de texto, A repite un reto fallido (con la pista en el título). Logs `tutorial`, `reto <n> balon=`, `reto en la mesa cero=`, `reto con botones`, `reto <n> bien\|mal`, `tutorial terminado\|saltado en <n> de 8` |

- **Dibujo:** columnas de 40 px y filas de 24 px; porterías punteadas, tus
  muñecos en negro y los de la CPU en blanco (`SPRITE_DOLL`/`_CPU`,
  `firmware/art/sprites/doll*.txt`). Una flecha va del balón a la celda a la
  que llegará (con el rebote en la banda); un recuadro marca el balón frenado
  (es el momento de patear). El cuadro de cada gol ("¡GOL!" / "Gol de la
  CPU") pide refresco completo (`app_manager::invalidate(true)`), el resto son
  parciales.
- **LEDs:** `Rods` sigue a la inclinación cada `POLL_MS` (20 ms), `Goal` o
  `Error` en cada gol y al final. El LED 0 es el de la izquierda
  (**VERIFICAR** en la PCB, como los umbrales). El eje es Y con signo −1: en la
  PCB acostada, bajar el borde derecho baja Y y las barras van a la derecha.
- **Energía:** el acelerómetro va en modo juego (100 Hz + click) mientras la
  app está abierta; `onExit` lo regresa a 10 Hz con INT1 (B, `IDLE_ROOT_MS`).
  `Hold::Game` y `holdOpen()` solo mientras se juega sin pausa: en la pausa,
  a los 60 s sin botones regresa al gafete.
- **Logs** (`[futbolito]`): `partido semilla= modo=`, una línea por tick
  (`t= in=<shift>,<patada> ev= lado= balon=<fila>,<col>,<dir>,<deriva> cpu=`),
  `barras <n>`, `gol`, `pausa`/`sigue`, `fin <resultado> a-b dur= ticks=
  golpes= semilla=` y `abandonado`. Con la semilla y las entradas se repite
  el partido en la PC tick por tick.
- **Prueba sin sensor:** `acc sim 0 0 1000` es la mesa (empieza al segundo),
  `acc sim 0 -260 1000` inclina a +2, `acc sim 0 0 300` lo levanta y
  `acc tap` es un golpe. `acc sim` responde `t=<millis>` para medir cuánto
  tardan los LEDs en seguirla.

### Ajustes (`src/apps/settings`)

**Pilas nuevas** no borra nada: A pregunta "¿Pilas nuevas?" (A = Sí, B = No, un
toque basta) y vuelve el indicador de pilas a lleno (ver abajo).

**Brillo de LEDs**: Izq/Der eligen entre 5 niveles (8, 16, 32 de fábrica, 48 y
64 = `cfg::leds::MAX_BRIGHTNESS`) con los 6 LEDs en blanco como vista previa; B
guarda en `settings.bin` (1 byte, LittleFS) y `settings::init()` lo aplica al
arrancar. "Borrar datos" lo regresa al de fábrica. **Pantalla de inicio**: lista con
"Plantilla" y los slots llenos como "Slot n" (la activa dice "activa"); A elige y
guarda en `home.bin` (1 byte, LittleFS; "Borrar datos" lo regresa al gafete).
**Cómo usar**: tres pantallas
(menú, intercambio por IR, apagado) con A = Siguiente. Las otras dos:

| Opción | Borra | Se queda |
|---|---|---|
| Borrar progreso | `games.bin` (récords de los penales), `album.bin` (todas las estampas, especiales y de retos incluidas), `chal.bin` (tiros de N3 recibidos) y `campeon.bin` (la estampa de campeón; si el reloj ya pasó el cierre, se vuelve a tomar con lo que quede) | Mi estampa, identidad, slots, vestidor |
| Borrar datos | Lo anterior y mi estampa con `card::reset()`: `card.bin` y `avatar.bin` (nickname, villa, posición, stats, handle y avatar). La estampa vuelve a "Jugador XXXX" y se guarda con el dorsal de la provisión. También los tutoriales vistos (`cup.bin`, `futbolito.bin`) y `tvgone.bin` (el aviso vuelve a salir), y el control remoto: las marcas propias (`remote.bin`) y los botones aprendidos (`ir<marca>_<botón>.bin`, y los `remote0.bin` … `remote7.bin` de la versión de 8 botones) | Identidad (dorsal y `K_dev` en NVS), slots |

- **Confirmación:** A en la lista abre "¿Borrar …?" con lo que se borra y los
  LEDs parpadeando en rojo (`Error` en bucle) y A = "Mantén: borrar". Solo
  borra **A sostenida**
  (`ButtonLongPress`) presionada ya en esa pantalla: una A sostenida desde la
  lista no cuenta. B, B sostenido o los 60 s sin botones cancelan sin tocar
  nada. El resultado sale al pie de la lista (`theme::drawFooter`) hasta la
  siguiente tecla, y en el log (`[ajustes] Borrar progreso: ok`).
- **Después de borrar:** como un badge nuevo, el siguiente botón vuelve a dar
  "Debut" y, tras reiniciar, se abren las luces de N1.

### Indicador de pilas (`src/services/battery`)

El hardware no mide la batería: `battery::update()` (cada 60 s) suma, por cada
estado de `power`, el tiempo × la corriente estimada de
`cfg::battery::STATE_UA` (ACTIVO 30 mA, REPOSO 5, SUEÑO 4.5, USB 0) y lo resta
de `cfg::battery::CAPACITY_UAH` (750 mAh). Lo consumido está en `battery.bin`
(LittleFS, cada ~1.5 mAh); el tiempo de SUEÑO en deep sleep también cuenta
(`counted[]` en la memoria RTC). El badge no distingue un cambio de pilas de un
apagado con SW1: se reinicia con *Ajustes › Pilas nuevas*.

La barra de estado (`app_manager::setBattery`) dibuja una pila de 5 niveles
(lo que queda: > 75 %, > 50 %, > 25 %, > 10 % y vacía), **sin porcentaje**:
es una estimación. Las corrientes salen del presupuesto de energía y se deben
ajustar con el perfilador; `STATE_UA` y `CAPACITY_UAH` son la perilla.
Consola: `pwr bat` lee `consumido_uah` y `nivel`; `pwr bat <mAh>` los fija (para
ver cada icono). `tools/test_battery.py` revisa los límites de los niveles.

**Brownout.** Si el arranque es `ESP_RST_BROWNOUT`, `setup()` no enciende LEDs
ni radio: `lowbattery::sleepNow()` dibuja "Cambia las pilas" sobre el gafete,
espera a que termine el refresco y entra en deep sleep; cualquier botón lo
despierta con un arranque normal (si las pilas siguen bajas, vuelve a avisar).
Con USB no avisa ni duerme: lo alimenta el host (Q1 deja fuera las pilas) y
conectar el cable es como se rescata. La placa no lleva VBUS a un GPIO, así
que `power::usbPresent()` espera hasta `cfg::power::USB_BOOT_WAIT_MS` al
primer SOF del host (~50 ms tras enumerar). `pwr low` ejecuta el mismo camino
sin brownout y sin revisar el USB.

### Estampa de campeón (`src/services/champion`)

Al cerrar el evento, el badge congela sus estadísticas en `campeon.bin`
(`champion::Stats`, 14 B) y el gafete (`apps/home`, la raíz) pasa a
mostrarlas: la copa y "Campeón" arriba, el nickname, y al pie Álbum (huecos
llenos / 400), Especiales (de logro, sin las de reto), Retos (etapas de N3
superadas), Penales (ganados de jugados) y Atajadas (récord en una tanda); la
villa y el dorsal, como siempre. Como es la raíz, es lo que queda en la
e-paper al dormir (deep sleep) o al apagar con SW1.

| Disparo | Cuándo |
|---|---|
| `CAMPEON` por USB | En la mesa de soporte (`tools/badge_usb.py campeon`): toma la foto (o la vuelve a tomar), regresa a la raíz y la dibuja con refresco completo antes del `OK` |
| Fecha | `champion::update()` (cada `cfg::champion::POLL_PERIOD_MS`) al pasar `cfg::champion::CLOSE_LOCAL` (vie 2026-11-27 18:00, hora local; VERIFICAR con los organizadores), solo si aún no hay foto y **el reloj está fijado** (`TIME`). SW1 borra el reloj, así que en la práctica la vía segura es el USB. Si hay otra app arriba no la cierra: la estampa sale al regresar al gafete. En deep sleep no despierta para esto: dispara con el siguiente botón |

- La foto no cambia sola (es "final"); *Ajustes › Borrar progreso* la borra.
- Las cifras las escribe el propio badge: no sirven como prueba para premios.
- Logs `[campeon] cierre del evento por fecha` y `foto album=… especiales=…
  retos=… penales=<ganados>/<jugados>`. Para probar en el DevKit:
  `TIME <cierre − 5>` (hora local) y esperar, o `CAMPEON`; `fs rm campeon.bin`
  y un reset la quitan.

### Secretos de N2 (`src/services/secrets`)

Tres secretos para curiosos; cada uno pega su estampa especial
(`specials::award()`, aviso "¡Estampa especial!") y funciona en un badge
provisionado. Están en el código público (GPL-3.0): leer el fuente también
es descubrirlos.

| Secreto | Cómo | Estampa |
|---|---|---|
| Código Konami | ↑↑↓↓←→←→BA en cualquier pantalla (los botones siguen haciendo lo suyo en la app de arriba; un ↑ de más no rompe la secuencia) | Especial 20 "Código Konami" |
| Comando oculto | `golazo` en la consola (sin importar mayúsculas) o `GOLAZO` del protocolo; responde `GOLAZO nueva\|repetida\|…` (consola) u `OK` | Especial 21 "Consola oculta" |
| Morse de cabeza | Badge de cabeza ≥ `UPSIDE_CONFIRM_MS` (1 s): los LEDs dicen `GOLAZO` en Morse (11.1 s, punto = `cfg::leds::MORSE_UNIT_MS` = 150 ms), que es el comando oculto. Verlo completo da la estampa; al enderezarlo se apaga y no se repite solo hasta otro volteo (un badge que queda de cabeza no gasta las pilas) | Especial 22 "Mensaje Morse" |

- **De cabeza** = la gravedad en `cfg::secrets::UPSIDE_AXIS` por `UPSIDE_SIGN`
  baja de −`UPSIDE_MG` (700 mg) y se endereza al subir de −350 mg
  (histéresis); se lee cada `POLL_PERIOD_MS` = 200 ms. El eje y el signo
  son X, + (el borde de arriba; Y es el de los laterales). No es el
  "boca abajo" (eje Z) reservado para SUEÑO.
- **Prueba sin sensor:** `acc sim -1000 0 0` lo voltea, `acc sim 1000 0 0`
  lo endereza, `acc sim` vuelve al sensor.

## Animaciones de LEDs (`src/ui/led_fx`)

Las apps piden un efecto con `led_fx::play()` y siguen; `led_fx::update()`
(en el scheduler, cada `FX_FRAME_MS` = 20 ms) dibuja el cuadro que toca según
el tiempo transcurrido, así que un loop lento no cambia la velocidad. Solo
envía a la cadena los cuadros que cambian.

| Efecto | Tipo | Uso previsto |
|---|---|---|
| `Wave` | bucle | Ola de estadio verde, blanca y roja (arranque, festejos) |
| `Radar` | bucle | Punto que va y viene mientras se busca otro badge por IR |
| `Goal` | una vez (2.4 s) | Destellos de la bandera en espejo (rojo, blanco, verde, verde, blanco, rojo) y desvanecido en verde |
| `Error` | una vez (0.9 s) | Tres parpadeos rojos |
| `Loading` | bucle | Los LEDs se encienden uno por uno en azul |
| `Tap` | una vez (0.2 s) | Un LED se enciende y se desvanece: respuesta a un botón (`led_fx::tap(led, color)`) |
| `Morse` | una vez | Un texto en Morse con los 6 LEDs en blanco (`led_fx::morse(texto)`, devuelve la duración; secreto de N2) |
| `Fill` | fijo hasta `stop()` | Los 6 LEDs de un color (`led_fx::fill(color)`; luces de N1) |
| `Rods` | fijo hasta `stop()` | Dos LEDs verdes adyacentes = posición de las barras del futbolito (`led_fx::rods(posición, patada)`; blanco 120 ms al patear). Como `meter()`, el cuadro sale antes de regresar si cambió |

- **Brillo:** `setBrightness()` no pasa de `MAX_BRIGHTNESS` (64).
- **Corriente:** si la estimación del cuadro (`CHANNEL_MA` por canal a 255)
  rebasa `MAX_CURRENT_MA` (15 mA), el cuadro se dibuja con menos brillo. Los
  colores no cambian, solo se ven más tenues. `CHANNEL_MA` es una estimación
  hasta medirla en la PCB (con `led 255 0 0 255` y `led off`).
- Los efectos de una vez terminan solos y apagan los LEDs; `stop()` también.
  Fuera de uso los LEDs quedan en (0,0,0), lo único que reduce su consumo
  porque no tienen gating.
- Las apps usan `led_fx`, no `leds::` directamente. La consola de bring-up sí
  usa `leds::` (`led R G B br`, sin límites, para medir) y detiene antes el
  efecto en curso.
- Costo medido en DevKit: peor `update()` ≈ 0.5 ms (incluye `leds::show()`).

## UI (`src/ui/app_manager`)

Una app es una tabla de funciones (`app_manager::App`), igual que `MODULES[]`.
`APPS[]` en el `.ino` es la tabla; `APPS[0]` es la raíz y nunca se cierra.

| Campo | Para qué |
|---|---|
| `name` | Nombre corto: `app_manager::open("menu")`, consola (`ui`) y logs |
| `statusBar` | `true` en toda pantalla con título; `false` = pantalla completa (gafete, juegos, Luces, Herramientas, QA, teclado) |
| `onEnter` / `onExit` | Al abrir y al cerrar la app (tapada por otra no recibe nada) |
| `onEvent` | Botones, `MotionDetected` y `Tap`, solo la app de arriba; `true` = atendido |
| `draw(fb, area)` | Dibuja en `area` (sin la barra de estado), tinta negra sobre blanco |
| `tick` | Cada `cfg::ui::POLL_PERIOD_MS` (5 ms) mientras está arriba (tiempos, animaciones, juegos) |

Todas las funciones son opcionales.

- **Respuesta inmediata:** al presionar un botón, `app_manager` enciende su
  LED con `led_fx::tap()` (D-pad en blanco, A en verde, B en rojo, BOOT en
  azul) antes de pasarle el evento a la app y de dibujar. No interrumpe un
  efecto en curso (radar, gol): la app que lo puso ya responde. Medido en
  DevKit: < 1 ms del evento al LED, ≤ 30 ms desde el contacto contando el
  antirrebote (25 ms) y el sondeo (5 ms).
- **B** (si la app no lo atiende) cierra la app de arriba; **B sostenido**
  regresa a la raíz.
- **Softkeys:** toda pantalla con teclas dibuja al pie lo que hacen A y B
  (`theme::drawSoftkeys`); una softkey vacía es una tecla que no hace nada.
  B dice "Atrás" cuando solo regresa, "Cancelar" cuando descarta algo a
  medias (teclado, Wi-Fi, una búsqueda IR, borrar) y "Salir" cuando abandona
  una partida o un modo (juegos, Escritorio, QA). Los avisos que salen sobre
  cualquier pantalla ("¡Estampa especial!", "Estampa recibida") dicen
  A = "OK" y B = "Atrás" y se cierran con A **al soltarla**: una A que venía
  sostenida de la pantalla de abajo no los cierra, y su pulsación larga no
  llega a esa pantalla (en el teclado borraría todo).
- **Avisos en cola:** esos avisos y la invitación a personalizar la estampa
  se abren con `app_manager::notify()` en lugar de `push()`: si arriba ya hay
  otro aviso, el nuevo espera (`cfg::ui::NOTICE_QUEUE` = 4) y sale al
  cerrarse aquel, en el orden en que llegaron ("Estampa recibida" y después
  "¡Estampa especial!" del primer intercambio). Un aviso que ya está arriba o
  esperando no se repite; regresar al gafete descarta los que esperan.
- **Reposo:** tras `cfg::ui::IDLE_ROOT_MS` (60 s) sin botones se regresa a la
  raíz, el gafete, para que la e-paper se quede con él si se apaga con SW1.
  El tiempo cuenta desde el último botón o desde la última app abierta: una
  app que abre un evento (el marco por `SHOW`/`UPLD`, el resultado IR) tiene
  sus 60 s aunque nadie haya tocado un botón.
  Solo con la raíz arriba y nada pendiente `loop()` deja que `services/power`
  entre en deep sleep (SUEÑO), así el gafete es lo que se queda en la
  e-paper. Una app que no debe regresar al gafete sin botones (Wi-Fi, QA,
  futbolito en la mesa) llama a `app_manager::holdOpen()` mientras tanto. `app_manager::showRoot()` regresa a
  la raíz y espera a que llegue a la pantalla (`pwr light|deep`).
- **Dibujo:** las apps llaman a `invalidate()` cuando cambia su estado y
  `update()` dibuja (≤ 1.1 ms) y envía el cuadro a la e-paper sin bloquear:
  parcial dentro de las apps, completo al llegar al gafete o con
  `invalidate(true)`. Mientras la pantalla refresca, `idle()` es falso y el
  siguiente cuadro espera.
- **Barra de estado:** hora (`--:--` hasta fijarla), "IR" con el puerto activo
  (lo pone `apps/ir_share`) y pila con la batería estimada (sin icono si se
  desconoce). Para pruebas, la batería y la hora
  se fijan con `ui bat|time`.
- **Pantalla:** la e-paper SSD1681 de 200×200 (`peripherals/epaper`, el módulo
  WeAct en el DevKit con los pines de J4). Medido en el DevKit: completo
  1.52 s, parcial 0.64 s (≈ 96 ms de encendido + 457 ms de forma de onda
  + 141 ms de apagado según GxEPD2), + ~26 ms de despertar el panel (duerme
  tras cada refresco). En la PCB: completo 1.02 s, parcial 0.72 s. Al abrir
  o cerrar una pantalla con `cfg::ui::FULL_AT_SCREEN_CHANGE` (15) parciales
  o más, el cuadro sale completo, donde la persona ya espera que cambie
  todo; el driver además fuerza uno tras `cfg::epaper::PARTIALS_PER_FULL`
  (30) parciales seguidos (`epd 30` en la PCB, sin fantasmas). Si no hay
  panel, la UI sigue sin pantalla (botones y LEDs).
- **Gafete** (`apps/home`, la raíz): pantalla completa sin barra de estado
  (no muestra nada que caduque, como la hora). Franja negra con la villa
  (o "Copa BugCon 2026"), mi estampa completa (`ui/card_face`, como en Mi
  Estampa: avatar, nickname, posición · rareza y estadísticas) y al pie
  "A: menú" (siempre) y el dorsal. El nickname usa la fuente más grande que
  quepa (`theme::fitFont`; en dos renglones si así cabe una mayor) y no baja
  de 24 px: si no cabe junto al avatar, el avatar se achica o se omite. Todo sale del área (probado en la PC también
  a 250×122 y 122×250, por si cambia el panel). A abre el menú **al soltarlo**, para que A+B (en
  cualquier orden) sea el modo rápido de intercambio IR sin pasar por el menú.
  `app_manager::isHeld()` dice qué botones están presionados. ↑/↓ abren
  las luces de N1 (ver [N1](#n1-luces-srcappslights)). ←/→ pasan entre la
  plantilla y los slots llenos (`slots::next`, los de `used` en `INFO`), con
  vuelta y refresco completo, y dejan lo elegido como inicio (`home.bin`, el
  mismo de `HOME`). Si hay algún slot lleno, el pie dice a la izquierda qué se
  ve: `<Plantilla>` o `<Slot n>` (el número del configurador); sin ninguno,
  ←/→ no hacen nada y el gafete no cambia. Un inicio cuyo slot ya no está
  lleno se dibuja como la plantilla (`slots::active`). Con la estampa de
  campeón ←/→ abren las luces como ↑/↓.
- **Álbum** (`apps/album`, "Álbum" en el menú):
  - *Portada:* "Álbum x/400" y una lista con Todas, cada villa con cuántas
    tengo, "Sin villa" (solo si hay) y Especiales (arriba desde la primera
    fila da la vuelta hasta la última). Si ya hay estampas de asistente, la
    primera fila es "Última: <nickname>": la que llegó al final (mayor
    `order`); A abre su estampa, dentro de la página de su villa (así sirve
    para cualquier dorsal) y B regresa a la portada.
  - *Página:* cuadrícula debajo de la barra de estado, con el título "<sección>
    página/total". En Todas hay un hueco por dorsal: los vacíos llevan su
    número chico con borde punteado; los llenos, el número con borde completo
    (en huecos grandes, también el nickname); el mío dice "Tú". En una
    villa o en Especiales solo están las que tengo. Las flechas avanzan
    (izquierda/derecha en orden, arriba/abajo por renglón) y siguen en la
    página de al lado; izquierda/derecha sostenidas pasan una página. A
    ("Ver", solo sobre un hueco lleno) abre la estampa; B = "Atrás". Una
    sección vacía dice "Sin estampas / Intercambia con otro badge" y A =
    "Intercambiar" abre el intercambio por IR, como A+B en el gafete.
  - *Estampa:* número y villa en el título, el nickname con
    `theme::drawBigText`, la posición con la rareza y las estadísticas en el
    formato más grande en el que caben con dos cifras. Izquierda/derecha: la
    anterior/siguiente que tengo; B = "Atrás".
  - Huecos de 48×26 o más (número y nickname) si caben 2×2; si no, de 30×16
    (solo el número): 5×4 a 250×122, 2×9 a 122×250 (probado en la PC). El avatar de un asistente (el que llegó por IR) solo se dibuja en el detalle. La estampa se
    dibuja con `ui/card_face`, igual que en Mi Estampa.
  - El QR del álbum no tiene pantalla: su URL necesita un hosting que no
    hay. `album::qrText()` se queda para `album qr` y
    `tools/verify_album.py --qr`.
- **Mi Estampa** (`apps/card`, "Mi Estampa" en el menú):
  - *Vista:* título "#dorsal · villa", la cara de la estampa
    (`ui/card_face`, la misma del detalle del álbum) con el avatar de `AVTR` a
    la izquierda del nickname (1:1 si cabe, si no reducido; cede espacio para
    que el nickname quepa al menos con `theme::FONT`). A = Editar. El avatar
    se lee de `avatar.bin` (≈ 9 ms en LittleFS) al abrir la vista y con cada
    `CardChanged` (`card_app::init()` se suscribe), así un `AVTR` con la
    vista abierta se ve de inmediato sin leer el flash en cada dibujo.
  - *Invitación del primer uso:* al cerrar con A o B el aviso de "Debut"
    (`apps/album`), "¿Personalizas tu estampa?" con la estampa como la verán
    los demás; A = "Sí" abre Editar con la vista debajo, B = "Después"
    regresa a Luces. Solo si el nickname sigue siendo "Jugador XXXX"
    (`card::defaultNickname()`); B sostenido sobre el aviso la salta. Como
    Debut se gana una vez por álbum, no necesita un archivo propio: borrar el
    álbum la vuelve a ofrecer.
  - *Sin nombre no hay intercambio:* A+B en el gafete e Infrarrojo ›
    Enviar, Recibir o Activar puerto pasan por `card_app::exchange()`: con el
    nickname de omisión sale "Primero ponle tu nombre" con la misma estampa;
    A = "Editar" (como "Sí"), B = "Atrás" al soltarla y B sostenido regresa
    al gafete. Las pulsaciones largas del A+B que lo abrió no lo cierran.
    `ir_link` también lo hace cumplir: `startExchange()` devuelve false y
    `setPort(true)` no activa el puerto (los maestros de villa no se
    bloquean), así que tampoco sale por la consola USB.
  - *Editar:* Nickname, Villa, Posición, Estadísticas y "Desde el
    teléfono" (abre `apps/wifi_setup`, abajo). En todas, B regresa sin
    guardar y lo que no se puede lo dicen los LEDs (`led_fx` Error); en el
    teclado, también un renglón sobre las teclas con el motivo.
  - *Nickname:* teclado en pantalla con el D-pad; el texto va en el título
    con `_` de cursor. Con el nickname por omisión ("Jugador NNNN") abre
    vacío: se reemplaza, no se edita; uno propio se conserva para corregirlo.
    La softkey A dice qué hará con la tecla elegida: "Escribir", "Cambiar"
    (`Aa`, `123`), "Espacio", "Borrar" o "Guardar" (sobre `OK`). Tres renglones de 10 caracteres (`abc…ñ…z.-_` o
    `123…`, `áéíóúü¿?¡!`, `@#$%&*+=()`) y uno de acciones: `Aa`
    (mayúsculas, también de las vocales con acento y la ñ), `123`/`abc`
    (página), espacio, `«` (borrar; sostener A sobre ella borra todo) y `OK`
    (`card::setNickname()`). Las flechas dan la vuelta. No deja pasar de
    16 B de UTF-8 (cada acento cuenta 2): "Ya no caben más letras"; `OK`
    con el texto vacío se rechaza con "Escribe tu nickname". El motivo lo da
    quien abrió el teclado (`save()` devuelve el texto o `nullptr`) y se
    borra con el siguiente botón.
  - *Villa / Posición:* el catálogo y "Ninguna"; `*` marca la actual y A
    guarda (`setTeam()` / `setPosition()`).
  - *Estadísticas:* ATK, DEF, HAX y SUE con su barra y "Puntos libres" en el
    título. Arriba/abajo eligen; izquierda/derecha -/+1 y sostenidas -/+10.
    Cada una de 0 a `cfg::card::STAT_MAX` (99) y entre todas a lo más
    `STAT_BUDGET` (200): el mismo presupuesto que valida `CARD`. A guarda con
    `setFields()`.
  - Sin cambios, `OK`/Guardar no escriben el flash. Cada guardado firma la
    estampa (`services/card`).
  - Las teclas A/B al pie solo se dibujan si dejan lugar al contenido; en el
    panel de 200×200 siempre caben. Probado en la PC a 200×200 y
    250×122.
- **Desde el teléfono** (`apps/wifi_setup`; Mi Estampa > Editar):
  al abrirse enciende el AP de `services/wifi_config` y al cerrarse lo apaga.
  Título con el estado: "Escanea el QR" (sin teléfono), "Abre la página"
  (teléfono unido) y "¡Guardada!" (gol en los LEDs). QR:
  sin teléfono, `WIFI:T:WPA;S:<ssid>;P:<contraseña>;;` (lo leen las cámaras
  de Android e iOS); unido, `http://4.3.2.1/` de respaldo, porque el portal
  cautivo ya abre la página solo: `services/wifi_config` responde todo
  nombre DNS con la IP del AP (`services/captive_dns.h`) y redirige con 302
  las sondas de conectividad (`/generate_204`, `/hotspot-detect.html`…) a
  la página. La IP del AP es pública a propósito (`cfg::wifi::ADDRESS`):
  con una privada, Android marca "sin Internet" sin mandar la sonda. Probado
  con un Galaxy S24+ (con y sin datos móviles) y un iPhone: los dos abren la
  página solos al unirse y un segundo teléfono no entra (un cliente). Consola:
  `wifi dns <nombre> [tipo]` consulta ese DNS. A la derecha, SSID, contraseña y
  "Quedan m:ss" en pasos de 10 s (`cfg::wifi::COUNTDOWN_STEP_MS`: cada
  cambio es un refresco de la e-paper). Con el teléfono unido, al pie: "Abre
  4.3.2.1 en el navegador", para el que no abre la página solo. Mientras el AP está encendido no
  regresa al gafete por inactividad (`app_manager::holdOpen()`). Fin de la
  sesión: guardó → el gafete ya actualizado; tiempo límite → la pantalla
  anterior; B = "Cancelar" (o B sostenido) apaga el radio. Tras "¡Guardada!"
  B dice "Listo" y lleva al gafete actualizado sin esperar los 3 s. Si el AP no enciende: "No se
  pudo encender el Wi-Fi del badge" con A = "Reintentar". La página dice
  cada error con lo que hay que hacer (el contador de bytes sin "B", "Muy
  largo: borra N (á, ñ… cuentan 2)", "Toca «Guardar en el badge» otra
  vez", y sin conexión, cómo volver a abrir el QR). A 200×200 el QR va a 3 px por
  módulo con "Cancelar" al pie.
- **Arranque:** el `.ino` abre `boot` encima de la raíz: la copa y el nombre
  del evento, fijos, mientras los LEDs hacen la ola. Se cierra a los 2.4 s
  (`cfg::ui::BOOT_MS`) o con cualquier botón.

### Tema (`src/ui/theme`)

Estilo "SE-retro" de los teléfonos Sony Ericsson, pensado para la e-paper:

- **Tinta negra sobre blanco y sin animaciones en pantalla:** en la e-paper
  cada cuadro es un refresco parcial de cientos de ms. El movimiento lo ponen
  los LEDs. La selección es una celda en negativo del tamaño del icono, no
  zonas negras grandes que cambien (dejan fantasma).
- **Tamaños desde el área de la app:** nada supone 200×200; probado en la PC
  también a 250×122 y 122×250. Los iconos se dibujan a ×2 cuando la celda lo
  permite.
- `theme::FONT` (`FONT_6X12`, 12 px), `fitFont()` (la negrita más grande que
  cabe en un área, para el nickname y cifras grandes), `drawBigText()`
  (texto grande centrado, en dos renglones si así cabe una fuente mayor: el
  nickname del gafete y del álbum), `drawCentered()`,
  `drawTitle()` (título con línea, del alto de la barra de estado) y
  `drawSoftkeys()` (lo que hacen A y B, al pie, cada uno junto al glifo de
  su botón: la letra en negativo, de 9×11 px) y `drawHint()` (una flecha y
  el texto de lo que hace →, como "Opciones" en el Control remoto). Las tres
  barras miden `cfg::ui::BAR_HEIGHT` = 14 (12 px de texto + separador + aire).
- **Pie:** `drawFooter()` dibuja los dos renglones de arriba de las teclas:
  el resultado de la última acción ("Guardado: Vol+", "Progreso borrado") y
  abajo la pista (con flecha si es la de →). Un `\n` en el resultado pone
  su segunda parte, lo que hay que hacer, en lugar de la pista. Las apps
  borran el resultado con la siguiente tecla; sin popups que se cierran
  solos (cada uno costaría dos refrescos).
- **Listas:** `drawList()` dibuja todas las listas del badge igual: renglones
  de `cfg::ui::LIST_ROW_H` = 15 px, el elegido en negativo, una columna
  derecha opcional y el texto que no cabe recortado con "..." (`clip()`). Si
  no caben todos los renglones, una barra de desplazamiento de
  `cfg::ui::SCROLLBAR_W` = 4 px en el borde derecho (pista punteada y un
  bloque del tamaño de lo visible) avisa que hay más. `listEvent()`: ↑/↓
  mueven con vuelta; ↑/↓ sostenidos completan una página, sin vuelta
  (sostener hacia afuera en el primero o el último se queda ahí).
- **Iconos** de 16×16: un `uint16_t` por fila (bit 15 = izquierda, 1 =
  tinta). `drawIcon(fb, x, y, icono, escala, color)`.
- **Sprites** (`theme::Sprite`): tinta y máscara de papel en el formato de
  `drawBitmap`; `drawSprite(fb, cx, cy, sprite)` pinta el papel de blanco y
  luego la tinta, así el sprite tapa lo de abajo (la red, el portero) sin
  invertirlo. Balón cerca y lejos, portero de pie y lanzado (el mismo dibujo
  girado 90°) y la cancha vista desde arriba (penales y Copa).
- **El arte se dibuja en `firmware/art/`** (`icons/`, `sprites/`) y
  `tools/img2bitmap.py` (biblioteca estándar) genera `ui/icons.cpp`: en
  `.txt`, una fila por línea con `#` = tinta, `+` = papel y `.` =
  transparente; o en PNG de 8 bits (gris, RGB o RGBA, lo que exportan GIMP,
  Krita o Inkscape): oscuro = tinta, claro = papel, alfa < 128 =
  transparente. La lista `ART` del script dice qué fuente da qué nombre en C
  y si sale girada. Tras cambiar un dibujo: `./tools/img2bitmap.py --all`;
  `tools/test_img2bitmap.py` falla si `icons.cpp` no está al día.
- **Logos de las villas:** `tools/villa_logos.py` pasa los PNG a color (o
  monocromos) del evento a `firmware/art/villas/<villa>_{96,24}.png` con
  una receta por villa y tamaño (recorte, qué píxel es tinta y umbral, con
  reducción por promedio de área). Los originales no se versionan: se dejan
  en `firmware/art/sprites/` (o se pasan con `--src`) y `--preview` saca una
  hoja para revisarlos a ojo. `theme::teamLogo(team, shield)` da el de 96 px
  (Luces y el selector de villa) o el escudo de 24 px (`ui/card_face`: Mi
  Estampa, el gafete, el álbum y la estampa recibida); `nullptr` si la villa
  no tiene logo (hoy todas lo tienen) y la pantalla deja solo el nombre.
- **Menú:** cuadrícula 3×3 debajo de la barra de estado; el título es el
  nombre de la sección elegida.
  Izquierda/derecha avanzan en orden, arriba/abajo cambian de fila; todo da la
  vuelta. La selección se conserva al regresar.

Capturas: `ui shot` imprime el último cuadro **dibujado** (1 = tinta), que
puede ir adelante de lo que muestra la e-paper mientras refresca, y
`tools/ui_shot.py` (raíz del repo, pyserial) lo guarda como PNG, opcionalmente
tras presionar botones. Tras el último botón espera un refresco completo
(1.6 s): un cuadro nuevo no se dibuja hasta que termina el refresco anterior
(0.64 s parcial, 1.52 s completo).

```bash
./tools/ui_shot.py -o menu.png --keys "a right"
```

### Cómo agregar una app

`apps/games.cpp` es el ejemplo más corto (una lista que abre otras apps):

```cpp
// src/apps/trivia.h
#pragma once
#include "../ui/app_manager.h"
namespace trivia {                    // <nombre>_app si ya hay un servicio con ese nombre
extern const app_manager::App APP;    // "trivia"
}

// src/apps/trivia.cpp
#include "trivia.h"
#include "../ui/theme.h"
namespace trivia {
namespace {
void draw(gfx::Framebuffer &fb, const app_manager::Area &area) {
  app_manager::Area body = theme::drawTitle(fb, area, "Trivia");
  body = theme::drawSoftkeys(fb, body, "Responder", "Atrás");
  // ... dibuja solo a partir del estado, sin leer el flash
}
bool onEvent(const Event &event) {
  // ... cambia el estado y llama a app_manager::invalidate(); true = atendido
  return false;                       // false: B cierra la app
}
} // namespace
const app_manager::App APP = {"trivia", true, nullptr, nullptr, onEvent, draw, nullptr};
} // namespace trivia
```

1. **Registrarla:** `#include "src/apps/<app>.h"` y `&<app>::APP` en `APPS[]`
   del `.ino`; sube `cfg::ui::MAX_APPS` (el `static_assert` lo pide: es el
   tamaño de los contadores por app de `PWR`).
2. **Cómo se llega:** desde el menú, su `name` en `ENTRIES[]` de
   `apps/menu.cpp` (mientras no está en `APPS[]`, el menú muestra
   "Próximamente"; los iconos de las 9 secciones ya existen); un juego, en
   `ENTRIES[]` de `apps/games.cpp`; desde otra app o la consola,
   `app_manager::open("<name>")`.
3. **Dibujo en la e-paper:** cada `invalidate()` es un refresco parcial de
   ~0.64 s y los cuadros no se encolan (el siguiente sale cuando `idle()`).
   Pocos cuadros y poca tinta que cambie; el movimiento va en los LEDs con
   `led_fx`, no con `leds::`. `invalidate(true)` pide un completo (1.5 s, sin
   fantasmas) para cambios grandes, como un gol. Lo animado por tiempo va en
   `tick` con `games/engine.h` (`Timer`, `Frames`) y recibe `millis()`.
4. **Aspecto:** `theme::drawTitle()`, `theme::drawSoftkeys()`, `theme::FONT`
   y `theme::fitFont()` para texto grande. Arte nuevo en `firmware/art/` y
   `./tools/img2bitmap.py --all` (nunca editar `ui/icons.cpp`).
5. **Eventos con la app tapada:** `onEvent` solo llega a la app de arriba.
   Si necesita otros (p. ej. `CardChanged`), una función `init()` que se
   suscribe y su llamada en `setup()` del `.ino`, como `card_app::init()`.
6. **Energía:** sin botones, a los `IDLE_ROOT_MS` (60 s) regresa al gafete y
   el badge puede dormir. Si la app trabaja sin botones (sensor, radio),
   `app_manager::holdOpen()` mientras tanto y `power::holdAwake(Hold::<x>)`
   / `power::release()` en `onEnter`/`onExit` (un valor nuevo en
   `power::Hold`). `onExit` también corre al regresar por inactividad: ahí se
   apaga lo que la app encendió (ver el acelerómetro del futbolito).
7. **Datos:** un registro propio con `storage::save()`/`load()` (versión y
   CRC, escritura atómica). Si es progreso del usuario, bórralo también en
   `apps/settings.cpp` ("Borrar progreso" o "Borrar datos").
8. **Probarla sin tocar el badge:** `key <botón>` y `ui` en la consola (pila
   y cuadros), `ui shot`/`tools/ui_shot.py --keys` para la captura y
   `LOG_I(TAG, …)` para lo que un script deba esperar.

## Enlace infrarrojo BugBeam

Capas, de abajo arriba:

- **`peripherals/ir_transmitter`** — RMT con portadora por hardware: `send()`
  copia la secuencia y regresa (≤ 0.5 µs por duración; 486 µs la trama más
  larga, que dura 888 ms en el aire) y `IrTxDone` avisa al terminar. La
  portadora sale del reloj del grupo RMT (80 MHz): 36/38/40/56 kHz medidos con
  el PCNT con error < 0.1 %. `setCarrier(0)` saca la envolvente (puente del
  DevKit).
- **`peripherals/ir_receiver`** — ISR de GPIO (no RMT RX: un canal guarda 48
  símbolos y una trama con estampa lleva ~650) con búfer de 1632 duraciones,
  filtro de glitches (< 150 µs se funde con los vecinos) y `busy()` (hubo
  flancos en los últimos 10 ms).
- **`services/ir_frame`** — trama `[líder][ver|tipo][seq][len][payload ≤
  96][CRC-16/CCITT]`, distancia de pulso decidida por el periodo marca +
  espacio (tolera que el TSOP alargue la marca). Tiempos en
  `cfg::ir::BEAM_*` (valores iniciales: se fijan al caracterizar el TSOP en la PCB).
- **`services/ir_session`** — HELLO → CARD ↔ CARD → ACK. Solo quien busca
  reintenta (HELLO hasta 20 s, CARD 5 veces con backoff de 50–200 ms); quien
  contesta solo responde, así no reintentan a la vez. `sid`/`rid` identifican
  la sesión (varios puertos activos: sigue el primero que contesta); si los dos
  buscan (A+B en ambos), contesta el de `sid` mayor. Las esperas se alargan
  mientras llega una trama. Cada CARD lleva el token de intercambio
  (`services/identity`); la firma y el token del otro no se pueden verificar
  en el badge y se guardan para `verify_album.py`.
- **`services/ir_avatar`** — fase del avatar tras la estampa (spec en su
  cabecera; lógica pura, probada en la PC con `tools/test_ir_avatar.py`). Los
  dos anuncian la capacidad y el CRC de su avatar de 64×64 en el HELLO;
  si alguien tiene uno que el otro no, sigue una fase de tramas `AVDATA`
  (trozos con polaridad y máscara de confirmación) hasta `cfg::ir::POSTURE_MS`
  del HELLO contestado. Un maestro de villa solo transmite, y lo que manda
  no es `avatar.bin` sino el logo de 96 px de su villa (`theme::villaAvatar`)
  centrado sobre blanco, el mismo que se ve en su gafete (pantalla principal y
  Mi Estampa): viene en el firmware, no hay que subirlo (≈ 7–8 s la
  primera vez, medido entre dos PCB con 901 y 902).
  `cfg::ir::AVATAR_EXCHANGE = false` apaga la capacidad y el HELLO es el de
  siempre. Valores de la imagen: `AVATAR_EXCHANGE = true`, 64×64 (512 B, 6
  tramas de `AVATAR_CHUNK` = 89 B por sentido, con la polaridad que menos
  tiempo ocupa en el aire) y `POSTURE_MS` = 30 000 ms, que es el tope duro: al
  llegar, el avatar queda con lo que haya llegado (la estampa ya está
  guardada). Medido entre dos PCB fijas en la postura "puntas de arriba
  juntas" (50 intercambios completos): estampa 50/50 y avatar completo en los
  dos sentidos 50/50, fase de 11.1 s a 12.6 s (p95 11.6 s); con un solo
  sentido ≈ 8.5 s; con "ya tengo el tuyo" ≈ 0.4 s después de la estampa. Los
  avatares recibidos se guardan en cubetas `av<k>.bin` de 23 lugares
  (`services/album_avatars`), una por cada 23 estampas del álbum.
- **`services/ir_link`** — único dueño del IR: apaga el RX al transmitir (sin
  eco propio), no transmite con el canal ocupado (flancos en los últimos 10 ms
  o una trama capturada sin leer) ni antes de `cfg::ir::TX_GAP_MS` (20 ms)
  tras su última trama, para que el otro la cierre aparte, y publica
  `IrLinkChanged`. Tras una estampa recibida arranca la fase del avatar (la
  misma trama que cerró la estampa se le entrega a ella), el avatar completo
  se guarda en `album_avatars` al terminar y se publica `IrAvatarChanged`;
  mientras dura, el badge no duerme, no contesta HELLO ajenos (salvo quien
  contestó y aún no oyó nada del otro) y `apps/ir_share` no refresca la
  e-paper: muestra el resultado al final. Modo
  lazo con un par virtual "Eco" para probar con un solo badge.
  `sendCode()` manda un código de TV con su portadora, al 50 % de ciclo de
  trabajo (`cfg::ir::TV_CARRIER_DUTY`: la fundamental que filtra la TV es
  máxima ahí; el enlace sigue en 33 %), y regresa a la del enlace al terminar (con la del enlace en 0, el código también sale sin
  portadora: así pasa por el puente del DevKit). `startHeld()` /
  `stopHeld()` son el botón sostenido del control remoto: la pulsación y,
  hasta soltar, la repetición una y otra vez; cada envío lleva al final el
  silencio que falta para la siguiente (`ir_transmitter::send(…,
  trailingSpaceUs)`), así el periodo lo da el RMT y no el loop, y en
  `IrTxDone` sale la siguiente con la misma portadora. Soltar deja terminar la
  que está en el aire (con su silencio); se corta solo a
  `cfg::ir::HOLD_MAX_MS` = 30 s (log `botón sostenido: tope`, VERIFICAR) y
  mientras dura retiene `power::Hold::Ir` (sin sueño).
- **`services/ir_codes`** — base propia de códigos de apagado de TV para
  TV-Gone, en orden de envío por probabilidad de éxito (lo
  que más se vende en México primero, los VERIFICAR después): Samsung,
  LG/Vizio, Roku TV, Sony, Hisense, Toshiba, Panasonic, Philips RC6, Sharp,
  RCA y Philips RC5, de 36 a 56 kHz; 2.5 s en el aire todos juntos. `tools/ir_codes.py` (biblioteca estándar) tiene la lista
  (marca, protocolo, datos en el orden en que salen los bits y regiones
  `A`/`E` = América/Europa, para la app tvgone; formato en su docstring), codifica cada protocolo en la PC y genera `ir_codes.cpp` con los
  tiempos listos para el RMT, las repeticiones de cada protocolo incluidas
  (Sony ×3, la trama invertida de Sharp) y `REPEATS` = 2
  repeticiones con su periodo, como una pulsación corta del control (NEC con
  su código de repetición; los demás, la trama completa con el mismo toggle),
  con los silencios recortados a 65.5 ms (`uint16_t`). El badge no lleva codificadores ni
  bibliotecas. Para agregar una marca: editar `CODES` y correr
  `./tools/ir_codes.py --all`; `tools/test_ir_codes.py` decodifica cada código
  con un lector aparte y falla si el `.cpp` no está al día. También compila
  `services/ir_protocol.cpp` y revisa que cada código dé el protocolo, la
  dirección y el comando de Flipper, que 20 000 tramas al azar con la
  distorsión del TSOP (marca ±150 µs, jitter ±40 µs) den lo mismo que limpias,
  que Pioneer no salga como NEC y que ninguna de 20 000 tramas BugBeam salga
  como control. Contra los vectores de prueba del propio Flipper
  (`applications/debug/unit_tests/resources/unit_tests/infrared/*.irtest`)
  coinciden 49 de 51 entradas; las otras dos son tramas SIRC malformadas en
  las que Flipper se resincroniza a media trama. Los marcados
  VERIFICAR en el script no se han probado con una TV.
- **`apps/ir_share`** — menú *Infrarrojo* (Enviar mi estampa · Recibir ·
  Activar/Apagar recepción · TV-Gone · Control remoto), "Buscando…" con el radar de LEDs, "Recepción
  activa" (10 min, sigue en segundo plano con "IR" en la barra; en Recibir,
  A = "Desactivar"/"Activar" y la pantalla se queda) y "Estampa recibida"
  con el sobre, el nickname y la villa, más el gol en los LEDs.
  El título dice "¡Nueva! x/400" o "Ya la tenías" según `services/album`
  ("Álbum lleno" o "No se guardó" si no se pegó).
  Desde el gafete, A+B inicia la búsqueda. Si falla, la pantalla dice qué
  hacer: "No se encontró otro badge / Pídele que presione A+B" o "Se perdió
  la conexión / Junta más las puntas", con A = "Reintentar". "Buscando…"
  dice "Junta las puntas de arriba": el LED IR y el receptor están al centro
  del borde superior (puntas juntas: 100 % a 10 cm, 95 % a 20 cm; caras
  frente a frente solo a menos de ~5 cm).

La guía para quien usa el badge (copiar botones, TV-Gone, alcance y pilas)
está en [docs/CONTROL_REMOTO_Y_TV_GONE.md](docs/CONTROL_REMOTO_Y_TV_GONE.md).

- **`apps/tvgone`** — *Infrarrojo › TV-Gone*:

  | Pantalla | Qué hace |
  |---|---|
  | Uso responsable | Solo la primera vez: TVs propias o con permiso, nunca las pantallas del evento. A = "Acepto" (se guarda en `tvgone.bin`), B = atrás |
  | Inicio | "Apunta la punta de arriba a la TV, de cerca, y presiona A.", región con ←/→ (América 10 códigos, Europa 9, Todas 11; se guarda; el texto explica que es dónde se compró la TV y que sin saber se elige Todas) y A = iniciar |
  | Enviando | Cada código de la región con `ir_link::sendCode()` y `cfg::tvgone::CODE_GAP_MS` (200 ms) de silencio entre uno y otro; "Enviando n de m", la marca, una barra y el medidor de LEDs (`led_fx::meter`). B cancela: el código en el aire termina y no sale otro. Si un intercambio ocupa el IR, espera |
  | Listo | Tiempo total y gol en los LEDs; A repite (la región se cambia en Inicio, donde se ve) |

  ~4.2 s con América en el DevKit (2.5 s en el aire con las 11). No pide
  `power::holdAwake()`: cabe en los 30 s de ACTIVO tras el botón. Logs
  `[tvgone] inicio region=<r> n=<m>`, `<n>/<m> <marca>`, `fin <n>/<m> <ms> ms`
  y `cancelado <n>/<m>`. "Borrar datos" borra `tvgone.bin`.

- **`apps/remote`** — *Infrarrojo › Control remoto*, "Aprender y
  repetir" por marcas (`cfg::remote`, `services/ir_remote`):

  | Pantalla | Qué hace |
  |---|---|
  | Marcas | Las 12 fijas (Samsung, LG, Hisense, TCL, Sony, Roku, Sharp, Philips, Panasonic, Toshiba, RCA, Vizio) y las propias, con cuántos botones tiene aprendidos cada una, y "+ Agregar marca" mientras quepa otra (`cfg::remote::USER_BRANDS` = 8): abre el teclado en pantalla (`ui/keyboard`, el del nickname) con "Aparato N" (el primer N libre); nombre de 16 B, sin repetir: el motivo de `ir_remote::NameError` sale sobre las teclas ("Escribe un nombre", "Ese nombre ya existe", "Ya hay 8 marcas tuyas", "No se pudo guardar") y entra a la marca nueva. A abre la marca; → sobre una propia abre sus Opciones (pista: flecha + "Opciones"); Mantener A sobre una propia pide "Borrar marca" (A borra la marca y sus botones, B cancela); las fijas no se borran ni se renombran. B = atrás. No regresa al gafete tras `IDLE_ROOT_MS` (`holdOpen()`): se queda hasta B, así que con la app abierta solo hay light sleep, no deep sleep |
  | Botones | Los 16 botones de la marca (Encender, Vol+, Vol-, Silencio, Canal+, Canal-, Entrada, Menú, Arriba, Abajo, Izquierda, Derecha, OK, Atrás, Inicio, Play/Pausa) con "Guardado", "Vacío" o "(dañado)" (su archivo no pasa `ir_remote::load()`: otra versión o tamaño, protocolo desconocido, dirección o comando que no caben, un tiempo en 0; A dice "Código dañado · Apréndelo de nuevo" y → ofrece aprender de nuevo o borrar). ↑/↓ elige; presionar A empieza a enviar el botón y soltarlo para, como un control y como la app de Flipper Zero (sostenido, repite; si está vacío, al soltar lo aprende); los LEDs en magenta tenue (`led_fx::fill`) mientras sale; → sobre uno guardado o dañado abre sus Opciones (pista: flecha + "Opciones"); B ("Atrás") para el envío y regresa a las marcas. Un A antes de `cfg::ir::CODE_GAP_MS` (50 ms) desde el fin del anterior se ignora sin mensaje, como en Flipper; "IR ocupado" solo si hay un intercambio en curso. Salir de la app (B sostenido) corta el envío y apaga los LEDs |
  | Opciones | Como Edit de Flipper Zero, con → desde Botones o desde una marca propia. De un botón: "Aprender de nuevo" (va a Aprender) y "Borrar botón", que borra con A sostenida (softkey "Mantén: borrar"; un toque no hace nada) y deja el botón `Vacío` ("Borrado: <botón>"). De una marca propia: "Renombrar" (teclado con su nombre, `ir_remote::renameBrand()`: sus botones no cambian; "Marca renombrada") y "Borrar marca" (la confirmación de arriba). B regresa. Logs `botón borrado <b> <k> ok\|error` y `marca renombrada <b> <nombre>` |
  | Aprender | "Apunta tu control a la punta de arriba del badge, de cerca" con la marca y el botón, y el radar en los LEDs. La primera trama del sniffer (`ir_link::setObserver`) que no es BugBeam íntegro y tiene ≥ `MIN_DURATIONS` tiempos abre la captura; sus repeticiones entran hasta `MAX_FRAMES` = 4 tramas o `END_MS` = 150 ms sin otra, con el silencio entre ellas medido con `ir_receiver::lastFrameEndUs()` (recortado a 65.5 ms). Cada trama da un destello cian (`led_fx::tap`, ≥ 80 ms entre destellos). Si una trama ya no cabe en `MAX_DURATIONS`, se descarta la captura entera ("Código muy largo"). Sin código en `LEARN_MS` = 15 s: "No llegó ningún código / Acerca el control y repite"; B cancela |
  | Código leído | Como `learn_success` de Flipper: marca y botón, el protocolo de `ir_protocol::decode()` y "A: 0x… C: 0x…" con un dígito hexadecimal por cada 4 bits de la variante, u "Otro" y cuántos tiempos. A ("Guardar") lo escribe (reconocido: protocolo, dirección y comando; "Otro": en crudo) y regresa a los botones con "Guardado: <botón>" y gol en los LEDs; → lo envía sin guardar, tal como saldrá del botón ("Enviado: <botón>"); B ("Otra vez") pregunta "¿Descartar este código?" (A vuelve a Aprender, B regresa). Nada se escribe en LittleFS antes de "Guardar": B sostenido (al gafete) también lo descarta. Si LittleFS ya no tiene lugar fuera de la reserva, "Memoria llena" y "Borra una marca tuya" sin abrir la captura |

  **Archivos** (`services/ir_remote`): cada botón en `ir<marca>_<botón>.bin`,
  como Flipper Zero: versión 2 si `ir_protocol::decode()` lo reconoce (el
  nombre de Flipper del protocolo en 12 B, la dirección y el comando: 20 B) y
  versión 1 si no ("Otro": los tiempos tal cual, como los `remote<n>.bin` de
  antes; los botones aprendidos antes de la versión 2 se siguen leyendo así).
  Otra versión, otro tamaño o un protocolo desconocido no se cargan (el botón
  sale vacío). Se graba, repite y borra sin tocar los demás; los nombres de las marcas
  propias en `remote.bin`. El número de una marca es el nombre de sus archivos:
  las fijas solo se agregan al final de `PRESETS` y las propias ocupan un hueco
  que se libera al borrarlas (una marca nueva borra lo que hubiera quedado en
  su hueco). La lista cuenta los botones con una sola lectura del directorio
  (`storage::list()`). El control remoto nunca ocupa los últimos
  `cfg::remote::FS_RESERVE_BYTES` = 520 KB de LittleFS, para que el álbum, la
  estampa y los avatares recibidos (`services/album_avatars`) siempre se
  puedan guardar (un botón de más de ~500 B gasta un bloque de 4 KB: caben
  ~200). Los 8 botones sin marca de la versión anterior
  (`remote0.bin` … `remote7.bin`) ya no se leen; "Borrar datos" los borra.

  Al repetir, `services/ir_protocol` decodifica la primera trama con los
  nombres y números de la app Infrarrojo de Flipper Zero (NEC, NECext, NEC42,
  NEC42ext, Samsung32, RC6, RC5, RC5X, SIRC, SIRC15, SIRC20, Kaseikyo, RCA,
  Pioneer y, además, Sharp; si ninguno valida la trama, "Otro") y
  `ir_link::sendCode()` lo manda con la portadora de ese protocolo (38 kHz
  para "Otro"; Kaseikyo 37 kHz y RCA 56 kHz en lugar de los 38 de Flipper,
  VERIFICAR con TVs reales) al ciclo de los códigos de TV. Como en Flipper,
  los datos llegan LSB primero (RC5 y RC6, MSB) y cada protocolo arma su
  dirección y su comando igual (Samsung › Encender = Samsung32 A 0x07 C 0x02;
  RC5X conserva el comando de 6 bits). El bit se decide por el periodo marca
  + espacio, no por la marca, porque el TSOP la alarga; en RC5/RC6 se resta lo
  que alargó la primera marca. El encabezado más parecido decide el protocolo
  (Pioneer, 8500/4225, no sale como NEC) y un espacio que no es bit cierra la
  trama (RCA repite tras ~8 ms). `ir remote <b>` agrega `A=0x… C=0x…`.
  `ir_protocol::encode()` hace el camino de vuelta para un botón de versión 2:
  los tiempos limpios de una pulsación corta, con los de `tools/ir_codes.py`
  (Samsung32 a 560/1690 µs) y las repeticiones mínimas de Flipper (SIRC 3
  tramas cada 45 ms, Pioneer 2 tras 26 ms; Sharp, su trama invertida tras
  40 ms; los demás, una trama). El bit de toggle de RC5 y RC6 cambia en cada
  envío (uno para todos los botones, como el encoder de Flipper), así que la
  TV no toma dos pulsaciones seguidas como una sostenida; "Probar" ya manda lo
  codificado. Hasta `ir_protocol::MAX_ENCODED` = 139 tiempos (2 tramas de
  Pioneer). Sostenido, `ir_protocol::encodeRepeat()` da la repetición con el
  ritmo de TV-Gone: NEC, su código de repetición (9000/2250/560) cada 108 ms;
  SIRC y Pioneer, una trama (cada 45 ms / tras 26 ms); los demás, la trama
  completa con el mismo toggle (Samsung32 108 ms, RC6 107, RC5 113.8,
  Kaseikyo 130, RCA 64, Sharp su par tras 40 ms). Samsung32 repite la trama
  completa, como su control original y TV-Gone, en lugar del código de
  repetición de Flipper. Un botón en crudo repite la captura completa tras
  `cfg::remote::RAW_REPEAT_GAP_US` = 180 ms, como Flipper.
  Hasta `MAX_DURATIONS` = 1024
  tiempos por botón (un búfer de 2 KB para aprender y repetir, como
  Flipper Zero).
  `cfg::remote::MARK_TRIM_US` resta lo que el TSOP alarga las marcas (0 en el
  DevKit; VERIFICAR en la PCB). Logs `[remote] aprender <b> <k>`,
  `leido <b> <k> <protocolo> A=0x… C=0x… n=<tiempos> tramas=<t>`,
  `guardado <b> <k> <protocolo>`, `probar <b> <k> <protocolo>`,
  `descartado <b> <k>`, `muy largo <b> <k>`, `sin código <b> <k>`,
  `cancelado <b> <k>`, `enviar <b> <k> <protocolo> <Hz> n=<tiempos> parsed|raw`,
  `fin <b> <k> <ms>|salir` (al terminar de enviar un botón de la app),
  `marca nueva <b> <nombre>` y `marca borrada <b> ok|error`. Probar en el
  DevKit: `ir carrier 0`, `ir loop 1` y, con la app aprendiendo, `ir tv <i>`
  (o `ir replay <b> <k>` de otro botón). La prueba de PC
  `tools/test_ir_remote.py` compila `services/ir_remote.cpp` con un `storage`
  sobre archivos de la PC y revisa, en dos "arranques", varias lecturas por
  marca (fija y propia) con los códigos reales de TV-Gone, que cada botón se
  guarde reconocido y repita una pulsación limpia de su código con su
  portadora, que "Otro" y la versión 1 sigan en crudo, que una versión o un
  protocolo desconocidos no se carguen, el toggle de RC6, marcas
  repetidas/vacías/llenas, la reserva, borrar una marca y "Borrar datos",
  y que `saveParsed()` (importar un `.ir`) guarde lo mismo que aprender el
  código y rechace lo que `load()` no leería.
  **Archivos `.ir` de Flipper Zero:** `./tools/ir_import.py import TV.ir
  [--brand "Mi TV"] [--dry-run]` crea una marca propia y carga los botones
  cuyo nombre conoce (`Power` → Encender, `Vol_up`/`VOL+` → Vol+, `Mute` →
  Silencio, `Ch_next`, `Input`, `Menu`, `Up`…`Ok`, `Back`, `Home`, `Play`; el
  mapa está en el script); lista los que omite (nombre libre, protocolo
  desconocido, dirección o comando que no caben, portadora fuera de
  10 kHz–1 MHz, más de 1024 tiempos o un tiempo de marca de más de
  65 535 µs) y los demás sí se cargan. Un crudo se guarda como se aprende:
  si se reconoce, como protocolo, dirección y comando; si no, sale a 38 kHz
  aunque el archivo diga otra frecuencia (el script avisa).
  `./tools/ir_import.py export <b> -o TV.ir` guarda `ir export <b>`; la
  marca pasa de un badge a otro (o a un Flipper) por ese archivo.
  `tools/test_ir_import.py` revisa el mapa de nombres (contra los del
  firmware), los rechazos y que cada línea cabe en la consola.
  `tools/test_ir_codes.py` compara `encode()` con los códigos de TV-Gone (sin
  sus repeticiones extra) y la pulsación más dos repeticiones de
  `encodeRepeat()` con el código completo de TV-Gone, y revisa que `decode(encode(m))` dé `m` en las 15
  variantes, limpio y con la distorsión del TSOP.

- **`apps/agenda`** — *Agenda*, el programa del evento. Los
  organizadores llenan `firmware/agenda.csv` (UTF-8, columnas `dia`
  AAAA-MM-DD, `inicio` y `fin` HH:MM en hora local, `sala`, `ponente`,
  `titulo`; vacío = por confirmar, salvo el ponente) y
  `./tools/agenda.py --all` genera `services/agenda.cpp` con las charlas
  ordenadas por día y hora y los textos ya cortados a 32 caracteres
  (`--check` falla si no está al día; sin argumentos lista el programa).
  El script rechaza un día u hora inválidos, `fin` antes de `inicio`,
  caracteres fuera de Latin-1 (la fuente) y títulos que no caben en la
  pantalla. La lista marca con `>` la charla en curso o la próxima según
  `app_manager::localTime()` (el reloj de `TIME`; pie "> En curso",
  "> Próxima", "Terminó el programa"; sin hora dice "El badge no tiene la hora. Pídela en la mesa de soporte.") y la deja elegida
  al abrir; ↑/↓ recorren y A muestra día, hora, sala, ponente y título. La
  barra de estado redibuja cada minuto, así que `>` avanza sola. Las charlas
  sin día u hora van al final y nunca son la próxima.
  `tools/test_agenda.py` revisa el generador y compila `agenda::next()`.

- **`apps/desk`** — *Herramientas*, el modo Escritorio para el badge
  conectado por USB en la mesa de trabajo. ←/→ cambian de vista (con un
  refresco completo; el título dice "< Reloj 1/4 >"); B sale y apaga los LEDs:

  | Vista | Qué hace |
  |---|---|
  | Reloj | Hora en grande y fecha; se redibuja cada minuto. Se fija con `TIME` (`tools/badge_usb.py time`); hasta entonces dice que la pidas en la mesa de soporte o por USB |
  | Marco | Un slot a pantalla completa (`frame::show()`/`frame::draw()`); ↑/↓ pasan a la imagen anterior/siguiente que exista. Al entrar, "Luz"/"Salir" tapan el pie de la imagen hasta el siguiente botón (que también hace lo suyo). `UPLD`/`SHOW`/`CLR` con el escritorio abierto caen aquí, no en `apps/frame` |
  | Temporizador | `cfg::desk::TIMER_MIN` = 25 min (↑/↓ de 1 a `TIMER_MAX_MIN`), A inicia o para; los LEDs bajan como medidor y al terminar, "¡Tiempo!" (desde cualquier vista) con la ola hasta un botón: A = "OK" la calla y B = "Salir" sale |
  | Tokens de IA | Una página por nombre de `TOKENS` (solo RAM, `usb_protocol::tokenPages()`/`tokens(i)`), en orden de llegada; ↑/↓ las recorren (dan la vuelta) con un parcial y "Nombre (i/N)" arriba. De la página: el total de hoy en grande (`488k`, `1.2M`, hacia abajo) con "hoy, act. HH:MM", y entrada, salida, caché de lectura y de escritura y 7 días. Sin datos todavía: "Sin datos / Conecta la PC / ai_tokens.py" (también tras un reset). "Sin actualizar desde HH:MM" si pasan `cfg::desk::TOKENS_STALE_MIN` = 10 min del reloj del badge; solo con el reloj fijado (sin `TIME` no se puede saber si los datos son viejos y no se avisa). Lo primero se dibuja ya; después, un parcial como mucho cada `TOKENS_REDRAW_MS` = 60 s y solo si cambió algún número. Con meta, USB y el temporizador parado, los LEDs son el medidor hoy/meta de la página (los 6 en rojo al llegar); A lo prende y apaga; sin meta, apagados. Al cambiar a otra vista vuelve la luz ambiental |

  A en el reloj o el marco cicla la luz ambiental: apagada, cálida, blanca,
  ola. `LED <rrggbb>` deja que un script de la PC use los LEDs de notificador
  (`tools/badge_usb.py led ff0000`). Con USB o con el temporizador en marcha
  la app no regresa al gafete (`app_manager::holdOpen()`; con pilas el
  medidor de LEDs no deja dormir mientras corre); si no, al minuto vuelve al
  gafete. El reloj es la hora del
  sistema: sigue en light/deep sleep y tras un reset, no tras quitar la
  energía; la barra de estado usa el mismo. `services/power` mide el sueño con
  `esp_rtc_get_time_us()`, que no salta al fijar la hora. Logs `[desk] vista
  <v>`, `luz <l>`, `marco slot=<n|-1>`, `temporizador <n> min`, `fin del
  temporizador`, `alarma vista`, `medidor de tokens <-1|0-255|256>`, `medidor
  prendido|apagado`.

  Los números de la vista Tokens los manda `tools/ai_tokens.py`:
  suma por día local y por modelo las respuestas de cada fuente (en Claude
  Code, los transcripts `~/.claude/projects/**/*.jsonl`, una vez por
  `message.id` + `requestId`; solo lee `usage` y `model`) y manda una página
  por fuente ("Claude Code", "opencode", "API org") y, si usó más de un
  modelo en 7 días, una por modelo detrás ("Claude Code: opus-5-5"; solo el
  modelo si no cabe), hasta 8. Manda `TIME` al conectarse y cada página
  cada `--cada` 30 s si cambió, o todas cada 5 min aunque no cambien (para
  no caer en "Sin actualizar"); una página que ya no sale se queda en 0. Si
  el badge se reinicia (lo ve por el arranque `ESP-ROM:`, porque un reset no
  reenumera el USB) o se desconecta, le reenvía todo. `--meta 5M` (vale para
  cada página), `--una-vez`, `-p <puerto>` (sin él, en cada conexión busca
  el badge en `/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_*`,
  el primero si hay varios, y si no `/dev/ttyACM0`: si el badge se reconecta
  mientras el script aún tiene abierto el `ttyACM0` viejo, Linux le da
  `ttyACM1` y el enlace lo sigue; en Windows y macOS hay que pasarlo).
  `--fuente` acepta varias separadas por comas (sin ella, `claude-code` y
  `opencode`, las que existan en la PC; la que falla al leerse se omite):
  `claude-code`, `opencode` (su base
  `~/.local/share/opencode/opencode.db`, en solo lectura y solo la tabla de
  mensajes; cuenta cualquier modelo) y `api`, la API de uso de la
  organización con una clave de administrador que solo lee de la variable de
  entorno `ANTHROPIC_ADMIN_KEY` (nunca la imprime ni la manda al badge).
  Copilot y Antigravity no guardan tokens legibles en la PC. Mientras corre,
  el puerto está ocupado: `tools/badge_usb.py` abre el puerto en exclusiva
  (`flock`), así que `badge_usb.py`, `verify_album.py`, `provision.py` y
  `arduino-cli upload` (esptool) fallan con "Could not exclusively lock
  port" / "the port is busy" en vez de robarse las respuestas (el flash no
  se toca). No se comprobó si el configurador del navegador respeta el
  candado: detenga el script antes de abrirlo.

  Avisos que da el script: si el badge tiene ya 8 páginas de otra sesión
  (`ERR full`), avisa que hay que reiniciarlo (las páginas viven en RAM) o
  usar menos fuentes; si el badge no contesta (`timeout`), recuerda que un
  botón lo despierta si estaba dormido; si falta la base de opencode, lo dice
  con su ruta.

  El análisis de la línea `TOKENS` (los seis números, el nombre de la página
  y los errores `badtokens`/`full`) está en `src/services/token_store.h`,
  sin Arduino: la PC lo compila y lo prueba en
  `tools/test_token_store.py` (como `services/ir_protocol`), así que el
  contrato se revisa sin badge.

  Para dejarlo corriendo sin una terminal abierta (Linux), un servicio de
  usuario de systemd en `~/.config/systemd/user/ai-tokens.service` (ajuste
  las rutas del venv y del repositorio):

  ```ini
  [Unit]
  Description=Tokens de IA al badge BugCon 2026

  [Service]
  ExecStart=%h/Bugcon/bin/python %h/badge-bugcon-2026/tools/ai_tokens.py --meta 5M
  Environment=PYTHONUNBUFFERED=1
  # Con SIGINT cierra el puerto con VMIN=1 (el configurador lo necesita)
  KillSignal=SIGINT
  Restart=on-failure
  RestartSec=10

  [Install]
  WantedBy=default.target
  ```

  `systemctl --user daemon-reload && systemctl --user enable --now
  ai-tokens`; `journalctl --user -u ai-tokens -f` muestra lo que manda y
  `systemctl --user stop ai-tokens` libera el puerto. Sin el badge conectado
  sigue corriendo e intenta de nuevo cada `--cada` s.

- **`services/cup_link`** — *Copa BugCon › Copa por IR*: uno elige
  "Buscar otro badge" y el otro "Esperar a otro badge" (`cfg::cup_link::SEARCH_MS`
  = 30 s cada uno; esperar sirve para un solo partido). La pantalla dice qué
  debe elegir el rival ("Que tu rival elija Esperar/Buscar") y, si no se
  encontró o se perdió la conexión, A = "Reintentar" repite la misma opción.
  Tramas propias
  `CUPHELLO`/`CUPDATA`/`CUPACK` (tipos 9–11) con `sid`/`rid` como
  `ir_session`. Tras el saludo los dos lados son pares: cada paso es un
  `CUPDATA` que su dueño reenvía cada `RESEND_MS` hasta el `CUPACK` del otro, y
  solo se avanza con lo mío confirmado y lo del otro recibido (lo adelantado se
  ignora, lo viejo se vuelve a confirmar). Pasos: plantilla en 2 tramas (3 + 2
  jugadores: stats, posición y nickname), commit de mi mitad de la semilla,
  revelación (se rechaza si no cuadra con el commit) y una táctica por jugada.
  Semilla = mitad A ⊕ mitad B; lado 0 = el dorsal menor, así los dos arman
  `cup::Match` igual y juegan el mismo partido. El commit no es criptográfico
  (alcanza sin premio de por medio; la Copa no da estampas). Sin
  noticias del otro en `PLAY_TIMEOUT_MS` (75 s, más que `IDLE_ROOT_MS`) tras
  mandar mi táctica: "Se perdió la conexión". Salir de la Copa cancela la
  sesión. La prueba de PC `tools/test_cup_link.py` corre las dos sesiones en
  un canal con pérdidas (1000 partidos sin pérdidas + 100 con 20–35 %) y
  compara plantillas, semilla y cada jugada. En el DevKit: `ir carrier 0`,
  `ir loop 1` y *Copa por IR › Buscar* (juega contra el "Eco Copa", que elige
  al azar) o *Esperar* + `ir cupecho`.

`ir_frame` e `ir_session` no dependen de Arduino: se probaron en la PC con un
canal simulado (pérdidas, choques, varios pares). Medido en DevKit por el
puente IO18–IO17: 100/100 tramas con error de tiempo ≤ 4 µs; intercambio
completo 1.37–1.53 s (meta < 3 s). Pendiente en placa: caracterizar el
TSOP y medir alcance, ángulo, luz y 10 pares.

## Gráficos (`src/gfx`)

`gfx::Framebuffer` dibuja sobre un búfer de 1 bpp que le da quien lo crea
(filas completas, MSB primero, 1 = blanco: el formato del keychain y de la RAM
de la e-paper). El búfer siempre queda en la orientación física del panel; la
rotación y la inversión solo se aplican al dibujar, así que `data()` se envía
tal cual a la pantalla. A diferencia de los periféricos es una clase, porque
puede haber varios búferes. No depende de Arduino: se compila y prueba en la PC
con `g++ -std=c++17`.

- Primitivas: `fill`, `setPixel`/`getPixel`, líneas, rectángulos, `drawBitmap`
  (los bits en 1 se pintan, los 0 son transparentes) y `drawText`.
- Colores: `Black`, `White` e `Invert` (XOR; cada píxel se pinta una sola vez,
  también en las esquinas de los rectángulos y en las líneas).
- Texto en UTF-8; las fuentes cubren Latin-1 (acentos, ñ, ¿, ¡) y lo que no
  tengan se dibuja como `?`.

### Fuentes

| Fuente | Alto | Origen | Uso |
|---|---|---|---|
| `FONT_5X8` | 8 px | X11 misc-fixed (dominio público) | Texto denso (disponible) |
| `FONT_6X10` | 10 px | X11 misc-fixed (dominio público) | Escena `gfx` de la consola |
| `FONT_6X12` | 12 px | Terminus Font (SIL OFL 1.1) | `theme::FONT`: texto y barras |
| `FONT_8X16B` … `FONT_16X32B` | 16, 20, 24, 28, 32 px | Terminus Font Bold (SIL OFL 1.1) | `theme::fitFont()`: nickname del gafete, cifras grandes |

Todas cubren Latin-1 completo (191 glifos). Las que nadie usa no ocupan flash
(el enlazador las descarta); con las que usa la UI, la estampa y el gafete, la
app pasó de 423 KB a 460 KB (13 % de `app0`). La licencia OFL
y el aviso de Terminus Font están en `src/gfx/fonts/LICENSE-OFL.txt` (al ser un
subconjunto convertido, las fuentes no usan el nombre reservado "Terminus
Font"). Los avisos de todo el código de terceros del firmware están en
`THIRD_PARTY.md`, en la raíz del repositorio.

`tools/fontgen.py` (raíz del repositorio, solo biblioteca estándar de Python)
lee PCF de X11 y PSF1/PSF2 de la consola de Linux; de las PSF recorta cada
glifo a su tinta y toma la línea base de la 'H'. Las fuentes generadas se
guardan en el repositorio, así que compilar no necesita Python. Para
regenerarlas todas (lista `FONTS` del script; paquetes `xfonts-base` y
`console-setup-linux`):

```bash
./tools/fontgen.py --all
./tools/fontgen.py <fuente.pcf.gz|.psf.gz> FONT_NOMBRE salida.cpp   # una suelta
```

### Códigos QR (`src/gfx/qr`)

```cpp
gfx::qr::Code code;                                   // 409 B: hasta la versión 10
if (gfx::qr::encode(url, gfx::qr::Ecc::Medium, code)) {
  gfx::qr::draw(fb, code, x, y, w, h);                // centrado, con margen; devuelve px/módulo
}
```

- **Codificador:** qrcodegen de Project Nayuki (licencia MIT), que el core
  `esp32:esp32` 3.3.12 ya trae compilado y enlazado (componente
  `espressif__qrcode` 0.1.0, API `esp_qrcode`). No se vendoriza código,
  pero el binario lo incluye: al distribuir el firmware hay que
  acompañar el aviso MIT de qrcodegen (incluido en `THIRD_PARTY.md`). `qr.cpp` es una
  envoltura delgada: copia los módulos a `Code` y lee del formato la corrección
  que quedó.
- **Qué elige solo:** el modo (numérico, alfanumérico o bytes UTF-8), la
  versión más chica y la máscara. Si en esa versión cabe una corrección mayor
  que la pedida, la sube (`code.ecc` dice cuál quedó: `abc` con L sale en H).
- **Capacidad** en modo bytes hasta la v10: 271 B con L y 213 B con M. Una URL
  en mayúsculas (`HTTPS://BUGCON.MX/A/123`) usa el modo alfanumérico y cabe en
  menos módulos.
- **Tamaño:** con el margen de 4 módulos, la versión v mide 4v + 25 módulos por
  lado. `draw()` usa la escala entera más grande que cabe en el área (o
  devuelve 0 y no dibuja). En los 122 px de la e-paper caben a 2 px por módulo
  hasta la v9; entre las barras de título y de teclas (94 px), hasta la v5. En
  los 200 px del panel, la v10 (65 módulos con el margen) va a 3 px.
- **Costo:** codificar bloquea 12 ms (v1) a 96 ms (v10) a 240 MHz, casi todo
  en elegir la máscara; hacerlo al abrir la pantalla y guardar el `Code`.
  Dibujar tarda 1–3 ms. Flash: +9 KB.
- `draw()` pinta los módulos oscuros en `Black` y el margen en `White`: en la
  e-paper sale tinta sobre blanco. `qr shot` y `ui shot` dan la captura que
  se decodifica en la PC.

## Cómo agregar un módulo

1. Crear `src/<capa>/<modulo>.h/.cpp` con `init()` y, si hace falta, `update()`.
2. Agregar sus pines y constantes a `badge_config.h`.
3. Si genera eventos, añadirlos a `core/events.h`.
4. En el `.ino`: una línea en `MODULES[]`, su `scheduler::add()` y las suscripciones.

## Puntos de hardware a verificar

Afectan directamente al firmware (detalle en §12 del documento de conexiones):

- **Bus compartido:** IO15/IO16 son I²C (LIS2DH, SAO) y SPI de la e-paper a la vez.
  `shared_bus` alterna los periféricos; verificar con osciloscopio que el tráfico
  SPI no altere a los dispositivos I²C.
- **LIS2DH:** SDO/SA0 y CS están sin conectar. El driver detecta la dirección
  (0x19 o 0x18) en tiempo de ejecución; si CS queda flotando, el modo I²C puede
  no habilitarse.
- **E-paper:** SSD1681 de 200×200, validado en el DevKit con el módulo
  WeAct (mismo panel). En la PCB, `epd 30` y `epd 1022` sin fantasmas
  (parcial 721–723 ms, completo máx. 1022 ms, 0 timeouts).
- **Botones:** sin pull-up externo; `buttons::init()` habilita los internos.
- **IR TX:** ~6 mA por R12 = 330 Ω; alcance corto.
- **IR RX:** los tiempos de símbolo BugBeam (`cfg::ir::BEAM_*`) y el filtro de
  glitches son iniciales: el DevKit no tiene TSOP.
