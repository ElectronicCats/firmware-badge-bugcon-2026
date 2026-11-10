# Control remoto y TV-Gone: guía de uso diario

Tu badge tiene un LED infrarrojo y un receptor como los de una TV. Con ellos
hace dos cosas útiles después del evento:

- **Control remoto**: copia los botones de tus controles (TV, barra de
  sonido, proyector, ventilador…), ordenados por marca, y los repite.
- **TV-Gone**: manda los códigos de apagado de las marcas de TV más comunes,
  uno tras otro.

Las dos están en **Menú › Infrarrojo** (cuarta y quinta opción). Botones: las
flechas eligen, **A** acepta y **B** regresa.

> **El alcance es corto.** El LED del badge va a poca corriente (~6 mA, la
> placa no tiene un transmisor de potencia), así que apunta **de cerca** y
> directo a la TV o al aparato con la **punta de arriba del badge**: ahí están
> el LED y el receptor infrarrojo (no salen por la cara de la pantalla). La distancia real con TVs todavía
> se está midiendo; empieza a menos de 1 m y aléjate hasta donde funcione.

## Control remoto

Los botones se guardan por **marca**. Ya vienen 12 marcas de TV (Samsung, LG,
Hisense, TCL, Sony, Roku, Sharp, Philips, Panasonic, Toshiba, RCA y Vizio) y
puedes agregar hasta 8 tuyas (tu barra de sonido, el proyector, el
ventilador…). Cada marca tiene los mismos 16 botones: Encender, Vol+, Vol-,
Silencio, Canal+, Canal-, Entrada, Menú, Arriba, Abajo, Izquierda, Derecha,
OK, Atrás, Inicio y Play/Pausa. Cada uno guarda su propio código.

### Agregar una marca

1. Abre **Menú › Infrarrojo › Control remoto**. Baja hasta el último renglón,
   **+ Agregar marca**, y presiona **A**.
2. El teclado abre con un nombre propuesto, "Aparato 1" (o el primer número
   libre). Déjalo o cámbialo (flechas para moverte, **A** escribe la letra;
   `Aa` mayúsculas, `123` números, `«` borra, mantenerlo borra todo) y elige
   **OK**. Si algo falla lo dice encima de las teclas: "Escribe un nombre",
   "Ese nombre ya existe" o "Ya hay 8 marcas tuyas".
3. Entras directo a los botones de tu marca nueva, listos para copiarse.

### Copiar un botón

1. En la lista de marcas elige la de tu aparato con ↑/↓ y presiona **A**.
   Ves sus 16 botones; los vacíos dicen `Vacío` y los copiados `Guardado`.
2. Elige el botón con ↑/↓ y presiona **A**. Si ya tiene un código, presiona
   **→ (Derecha)** y elige **Aprender de nuevo** para copiar uno nuevo encima.
3. En la pantalla "Aprender \<botón\>", pon tu control **pegado al badge**
   (a unos centímetros, apuntando a la punta de arriba del badge, donde está el
   receptor) y presiona **una vez** ese
   botón del control. Tienes 15 s; **B** cancela.
   Un LED parpadea en cian con cada trama que llega.
4. Sale **"Código leído"**: el protocolo y su dirección y comando
   (p. ej. `NEC` · `A: 0x04  C: 0x08`, los mismos números que muestra
   Flipper Zero) u `Otro` y cuántos tiempos, si el badge no reconoce el
   protocolo (se copia igual, tal cual llegó). Como Flipper Zero, de un
   protocolo reconocido el badge guarda solo esos números y lo envía con los
   tiempos exactos del protocolo, más limpio que lo que captó. Ahí:
   - **→ (Derecha)** lo prueba: lo envía sin guardarlo, para ver si tu
     aparato responde.
   - **A** ("Guardar") lo guarda: el botón pasa a `Guardado`, dice
     "Guardado: \<botón\>" y los LEDs festejan.
   - **B** ("Otra vez") pregunta "¿Descartar este código?": **A** lo descarta
     y vuelve a esperar el código; **B** regresa sin perderlo.
   - **Mantén B** para salir al gafete sin guardar.

Repite con los demás botones que quieras; cada uno es independiente.

Si dice "No llegó ningún código", acerca más el control o revisa sus pilas.
"Código muy largo" sale con los pocos controles de aire acondicionado cuyo
botón manda más de ~1000 tiempos: ese no cabe. "Memoria llena" quiere
decir que ya no caben más botones (son unos 250): borra botones o una marca
tuya (ver abajo).

Copiar encima no borra nada hasta que eliges "Guardar": si cancelas,
descartas o sales, el botón conserva el que tenía.

### Usarlo

- Abre la marca, elige el botón con ↑/↓ y presiona **A**: lo envía
  ("Enviado: \<botón\>") y los LEDs se encienden en morado mientras sale.
  **Mantén A** para repetirlo, como en un control: el volumen sube mientras
  lo sostienes y para al soltarlo. Por seguridad se detiene solo a los 30 s.
  **B** regresa a la lista de marcas, que muestra cuántos botones tiene
  copiados cada una.
- El control remoto **se queda abierto** hasta que presiones B en la lista de
  marcas; no regresa solo al gafete. Así lo dejas en la mesa y lo usas cuando
  quieras.

Si sale "IR ocupado", el badge está intercambiando una estampa por
infrarrojo; espera un momento y presiona A otra vez.

### Opciones: aprender de nuevo, borrar, renombrar

Presiona **→ (Derecha)** sobre un botón `Guardado` o sobre una marca tuya
(abajo lo recuerda una flecha con "Opciones"). Elige con ↑/↓ y **A**; **B**
regresa.

- **En un botón:** **Aprender de nuevo** (copia otro código encima, igual que
  arriba) o **Borrar botón**: este se borra **manteniendo A** (un toque no
  hace nada) y el botón queda `Vacío`.
- **En una marca tuya:** **Renombrar** abre el teclado con su nombre (sus
  botones no cambian) y **Borrar marca** pregunta antes de borrarla con todos
  sus botones. Mantener **A** sobre una marca tuya en la lista también lleva
  a esa pregunta. Las 12 marcas que ya vienen no se renombran ni se borran.

### Un botón `(dañado)`

Si el archivo de un botón se cortó o es de otra versión, la lista lo marca
`(dañado)` en lugar de `Guardado` y la app sigue funcionando. **A** dice
"Código dañado · Apréndelo de nuevo" y no envía nada; con **→** eliges
**Aprender de nuevo** (o **Borrar botón**) y el botón queda como nuevo.

### Si el aparato no responde

- Acércate y apunta directo. Lo más común es la distancia.
- Copia el botón otra vez, con el control más cerca del badge y presionando
  el botón **una sola vez, corto**.
- Las TVs Philips (RC5/RC6) distinguen una pulsación nueva de un botón
  sostenido: el badge las marca distinto, como el control original, así que
  dos "encender" seguidos cuentan como dos. (Sin probar todavía con una TV
  Philips; si un botón copiado como "Otro" no lo hace, cópialo otra vez más
  cerca.)
- Los controles de 56 kHz (algunos RCA) y los que salen como "Otro" se
  copian con menos precisión: el receptor del badge es de 36 kHz y "Otro"
  se repite a 38 kHz.

### Borrar

- **Una marca tuya**: en la lista de marcas, elígela y **mantén A
  presionado**; confirma con **A** (B cancela). Se borra con todos sus
  botones. Las 12 marcas de fábrica no se borran.
- **Un botón**: copia otro código encima.
- **Todo**: **Ajustes › Borrar datos** borra marcas y botones, pero también
  tu estampa, tu avatar y tu álbum.

## TV-Gone

1. Abre **Menú › Infrarrojo › TV-Gone**. La primera vez sale el aviso de
   **uso responsable**: úsalo solo con TVs tuyas o con permiso de su dueño,
   nunca con pantallas de un evento, una tienda o un lugar público. A =
   "Acepto" (no vuelve a salir).
2. Con ←/→ elige la región: **América** (10 códigos, la de fábrica),
   **Europa** (9) o **Todas** (11). Se queda guardada.
3. Apunta de cerca a la TV con la punta de arriba del badge y presiona **A**. El badge manda un código tras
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

Los detalles (archivos `ir<marca>_<botón>.bin` y `remote.bin`, protocolos
reconocidos, cómo agregar una marca a TV-Gone con `tools/ir_codes.py`) están
en el [README del firmware](../README.md#enlace-infrarrojo-bugbeam-f3). Desde
la consola USB: `ir remote` lista las marcas, `ir remote <b>` los botones de
la marca `b` con el protocolo, la dirección y el comando que leería un
Flipper Zero (`A=0x… C=0x…`), `ir remote <b> <k>` los tiempos que envía
un botón, `irrx` muestra lo mismo (`CODE …`) para cada control que llega,
`ir replay <b> <k>` lo envía sin tocar el badge, `ir press <b> <k>` lo
mantiene (como sostener A) hasta `ir release`, `ir export <b>` imprime la marca
como un archivo `.ir` de Flipper Zero, `tools/ir_import.py` carga un `.ir` en
una marca propia (o exporta una marca a un archivo), `ir put <b> <k> <versión>
<bytes>` escribe un botón dañado para probar el aviso e `ir brand add <nombre>` /
`ir brand rm <b>` agregan o borran una marca propia.
