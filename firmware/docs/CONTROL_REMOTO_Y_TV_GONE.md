# Control remoto y TV-Gone: guía de uso diario

Tu badge tiene un LED infrarrojo y un receptor como los de una TV. Con ellos
hace dos cosas útiles después del evento:

- **Control remoto**: copia hasta 8 botones de tus controles (TV, barra de
  sonido, proyector, ventilador…) y los repite.
- **TV-Gone**: manda los códigos de apagado de las marcas de TV más comunes,
  uno tras otro.

Las dos están en **Menú › Infrarrojo** (cuarta y quinta opción). Botones: las
flechas eligen, **A** acepta y **B** regresa.

> **El alcance es corto.** El LED del badge va a poca corriente (~6 mA, la
> placa no tiene un transmisor de potencia), así que apunta **de cerca** y
> directo al frente de la TV o del aparato. La distancia real con TVs todavía
> se está midiendo; empieza a menos de 1 m y aléjate hasta donde funcione.

## Control remoto

### Copiar un botón

1. Abre **Menú › Infrarrojo › Control remoto**. Verás 8 renglones numerados;
   los vacíos dicen `(vacío)`.
2. Elige un número con ↑/↓ y presiona **A**. Si el número ya tiene un código,
   **mantén A presionado** (~1 s) para copiar uno nuevo encima.
3. En la pantalla "Aprender botón n", pon tu control **pegado al badge**
   (a unos centímetros, apuntando al receptor) y presiona **una vez** el botón
   que quieres copiar. Tienes 15 s; **B** cancela.
4. El badge dice "Aprendido n: \<protocolo\>" (NEC, Samsung, Sony, Panasonic,
   RC5, RC6, Sharp, RCA u "Otro") y los LEDs festejan. Desde ahí, ese renglón
   muestra el protocolo.

Si dice "No llegó ningún código", acerca más el control o revisa sus pilas.
"Código muy largo" sale con algunos controles de aire acondicionado, que
mandan todo su estado en cada botón: ese no cabe.

Copiar encima no borra nada hasta que llega el código nuevo: si cancelas,
el botón conserva el que tenía.

### Usarlo

- Elige el número con ↑/↓ y presiona **A**: lo envía ("Enviado n: …"). Para
  subir el volumen varias veces, presiona A varias veces.
- **No mantengas A presionado para repetir**: eso copia un código nuevo. Si
  te pasa, presiona B y el botón se queda como estaba.
- El control remoto **se queda abierto** hasta que presiones B; no regresa
  solo al gafete. Así lo dejas en la mesa y lo usas cuando quieras.
- La pantalla solo muestra el número y el protocolo, no el nombre del botón.
  Te sugerimos un orden fijo, por ejemplo:

  | # | Botón |
  |---|---|
  | 1 | Encender/apagar TV |
  | 2 | Subir volumen |
  | 3 | Bajar volumen |
  | 4 | Silencio |
  | 5 | Canal + |
  | 6 | Canal − |
  | 7 | Entrada (HDMI) |
  | 8 | Encender/apagar otro aparato |

Si sale "IR ocupado", el badge está intercambiando una estampa por
infrarrojo; espera un momento y presiona A otra vez.

### Si el aparato no responde

- Acércate y apunta directo. Lo más común es la distancia.
- Copia el botón otra vez, con el control más cerca del badge y presionando
  el botón **una sola vez, corto**.
- Las TVs Philips (RC5/RC6) distinguen una pulsación nueva de un botón
  sostenido; el badge siempre manda la misma copia, así que dos "encender"
  seguidos pueden tomarse como uno. Si te pasa, copia el mismo botón del
  control en dos números y altérnalos. (Sin probar todavía con una TV
  Philips.)
- Los controles de 56 kHz (algunos RCA) y los que salen como "Otro" se
  copian con menos precisión: el receptor del badge es de 36 kHz y "Otro"
  se repite a 38 kHz.

### Borrar

No hay borrado por botón: copia otro código encima. **Ajustes › Borrar
datos** borra los 8 botones, pero también tu estampa, tu avatar y tu álbum.

## TV-Gone

1. Abre **Menú › Infrarrojo › TV-Gone**. La primera vez sale el aviso de
   **uso responsable**: úsalo solo con TVs tuyas o con permiso de su dueño,
   nunca con pantallas de un evento, una tienda o un lugar público. A =
   "Acepto" (no vuelve a salir).
2. Con ←/→ elige la región: **América** (10 códigos, la de fábrica),
   **Europa** (9) o **Todas** (11). Se queda guardada.
3. Apunta de cerca a la TV y presiona **A**. El badge manda un código tras
   otro (~4 s con América); la pantalla dice cuál va y los LEDs llenan una
   barra. No muevas el badge hasta que diga **Listo**. **B** cancela.
4. ¿Sigue prendida? Acércate y presiona A para repetir.

Marcas, en el orden en que salen: Samsung, LG/Vizio, Roku TV (TCL, Hisense,
Sharp y Onn con Roku), Sony, Hisense (VIDAA), Toshiba, Panasonic, Philips,
Sharp, RCA y Philips viejas (RC5, solo en Europa). Hisense, Sharp y RCA
todavía no se han probado con una TV real.

Ten en cuenta que:

- Son los códigos del botón de **encender/apagar**: si la TV ya estaba
  apagada, se **prende**. Si eso pasa, repite.
- Si tu TV no está en la lista, copia su botón de encender en el **Control
  remoto** (arriba): eso funciona con cualquier marca.

## Pilas

Con pilas, el badge duerme entre pulsaciones y el primer botón lo despierta
sin que se note. Aun así, los 6 LEDs gastan algo aunque estén apagados:
calcula **alrededor de una semana** con 3 AAA alcalinas nuevas (estimado,
falta medirlo en la placa final). Si el badge vive en tu mesa como control,
conéctalo a un cargador USB; si no lo vas a usar, apágalo con el interruptor
(la pantalla de tinta electrónica se queda con la última imagen sin gastar
nada) y saca las pilas si lo vas a guardar.

## Para desarrolladores

Los detalles (formato de `remote<n>.bin`, protocolos reconocidos, cómo
agregar una marca a TV-Gone con `tools/ir_codes.py`) están en el
[README del firmware](../README.md#enlace-infrarrojo-bugbeam-f3). Desde la
consola USB: `ir remote` lista los 8 botones, `ir remote <i>` da los tiempos
capturados y `ir replay <i>` envía uno sin tocar el badge.
