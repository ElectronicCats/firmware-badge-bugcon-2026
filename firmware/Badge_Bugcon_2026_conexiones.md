# Badge BugCon 2026: conexiones eléctricas del esquema

> Fuente única de verdad de las conexiones del circuito, generada a partir de `hardware/Badge_Bugcon_2026.kicad_sch`.

## 0. Metadatos y convenciones

| Campo | Valor |
|---|---|
| Archivo fuente | `hardware/Badge_Bugcon_2026.kicad_sch` (KiCad 10.0, una sola hoja, A3) |
| Método de extracción | Netlist exportada con `kicad-cli sch export netlist` (KiCad 10.0.6) + ERC (`kicad-cli sch erc`) |
| Fecha de extracción | 2026-10-01 (commit base `e946800`) |
| Componentes | 76 (sin contar símbolos de alimentación `#PWR`) |
| Redes | 83 en total: 54 con conexión + 29 pines marcados como no-connect |

**Convenciones usadas en todo el documento:**

- Un pin se escribe `REF.PIN` (por ejemplo `U4.19` = componente U4, pin 19). Si el pin tiene nombre, va entre paréntesis: `U4.19 (IO15)`.
- Los nombres de red son **exactamente** los que genera KiCad:
  - `GND`, `+3V3`, `VBUS`, `+BATT`: redes de alimentación globales (símbolos de power).
  - `/NOMBRE`: red con etiqueta local en la hoja raíz (por ejemplo `/SDA`). En el texto se puede abreviar como `SDA`.
  - `Net-(REF-PIN)`: red sin etiqueta; KiCad la nombra por uno de sus pines (por ejemplo `Net-(D1-K)`).
  - `unconnected-(…)`: pin con marca de no-connect (NC).
- La red `/D/C#` aparece en el archivo como `/D{slash}C#` (escape de KiCad de la barra `/`).
- La etiqueta `VSS` (en J4) está unida a `GND`; KiCad usa `GND` como nombre de la red.
- "Tipo eléctrico" es el tipo de pin del símbolo en KiCad (`passive`, `input`, `output`, `bidirectional`, `power_in`, `power_out`).
- Los voltajes marcados como *típico* no están escritos en el esquema; son inferencias a partir de los componentes y deben confirmarse con su datasheet.

**Índice:** §1 Resumen del sistema · §2 Conectores y puertos · §3 Rieles de alimentación · §4 Mapa de pines del ESP32-S3 (U4) · §5 Señales principales · §6 Bloques funcionales · §7 Conexiones punto a punto · §8 Conexiones por componente · §9 Listado de redes · §10 Pines NC · §11 BOM · §12 Observaciones

---

## 1. Resumen del sistema

Badge electrónico basado en un **ESP32-S3-MINI-1 (U4)** que se alimenta por **USB-C** o por **batería**. Incluye una pantalla **e-paper** (FPC de 24 pines), **6 LEDs RGB WS2812E** en cadena, un **acelerómetro LIS2DH** por I²C, un conector **SAO** (I²C), **transmisor y receptor infrarrojos** y **8 botones** (6 de usuario + BOOT + RESET).

Bloques funcionales, según los títulos de texto del esquema:

| Bloque (texto en el esquema) | Componentes | Función |
|---|---|---|
| `USB-C` | P1, F1, R3, R4 | Entrada de 5 V (VBUS) y datos USB 2.0 nativos del ESP32-S3 |
| `POWER-SUPPLY-SELECTOR` | J1, Q1, D1, R2, SW1, U2, C1, C2 | Selección USB/batería, interruptor de encendido y LDO de 3.3 V |
| `MCU` | U4, C32, SW2 (BOOT), SW3 (RESET), C6, C7, R6 | Microcontrolador |
| `ACCELEROMETER` | U10, R7, R10, C37 | Acelerómetro I²C y pull-ups del bus |
| `SAO` | J2 | Conector de expansión (alimentación + I²C) |
| `BUTTONS` | SW4–SW9, C11–C14, C22, C23 | Botones UP, DOWN, LEFT, RIGHT, A y B |
| `NEOPIXEL` | R11, D6–D11, C3–C5, C25–C27 | Cadena de 6 LEDs WS2812E |
| `E-PAPER-SCREEN` | J4, L1, Q2, R5, R8, D2–D4, C8–C10, C15–C21, JP1 | Conector de la pantalla y su circuito boost/bomba de carga |
| `INFRARED` (`TX`) | R1, R13, Q3, R12, D5 | Transmisor IR (LED conmutado por MOSFET) |
| `INFRARED` (`RX`) | U1, R9, C24 | Receptor IR de 36 kHz |

---

## 2. Conectores y puertos principales

### 2.1 P1 — USB-C (USB 2.0)

| Pin P1 | Nombre | Red | Destino / nota |
|---|---|---|---|
| A4, A9, B4, B9 | VBUS | `Net-(F1-Pad1)` | F1.1 → fusible 0.75 A → `VBUS` |
| A5 | CC | `Net-(P1-CC)` | R3 (5k1) → GND: pull-down Rd, el badge actúa como sink/UFP |
| B5 | VCONN | `Net-(P1-VCONN)` | R4 (5k1) → GND: pull-down Rd del segundo CC |
| A6 | D+ | `/D+` | U4.24 (USB_D+ / IO20) |
| A7 | D− | `/D-` | U4.23 (USB_D− / IO19) |
| A1, A12, B1, B12 | GND | `GND` | Tierra |
| S1 | SHIELD | `GND` | Blindaje a tierra |

### 2.2 J1 — Batería (portapilas `BAT-TH_BH-AAA-A1AJ024`)

| Pin J1 | Red | Destino / nota |
|---|---|---|
| 1 | `GND` | Negativo de la batería |
| 2 | `+BATT` | Q1.3 (Drain del P-MOSFET selector) |

### 2.3 J2 — SAO / Add-On (2×3, paso 2.54 mm)

| Pin J2 | Red | Destino / nota |
|---|---|---|
| 1 | `+3V3` | Alimentación 3.3 V |
| 2 | `GND` | Tierra |
| 3 | `/SDA` | Bus I²C: U4.19 (IO15), U10.2, J4.11, pull-up R10 |
| 4 | `/SCL` | Bus I²C: U4.20 (IO16), U10.1, J4.12, pull-up R7 |
| 5 | — | NC |
| 6 | — | NC |

### 2.4 J4 — Pantalla e-paper (FPC de 24 pines + pin de montaje)

La columna "Función típica" compara el orden de pines con el pinout estándar de las e-paper de 24 pines (controlador tipo SSD16xx, numeración invertida). **No está escrita en el esquema.**

| Pin J4 | Etiqueta en el esquema | Red | Conectado a | Función típica |
|---|---|---|---|---|
| 1 | VCOM | `/VCOM` | C21 (1 µF) → GND | VCOM |
| 2 | VGL | `/VGL` | C9 (1 µF) → GND, D3.2 (A) | PREVGL (salida negativa de la bomba de carga) |
| 3 | VSL | `/VSL` | C20 (1 µF) → GND | VSL |
| 4 | VGH | `/VGH` | C8 (1 µF) → GND, D4.1 (K) | PREVGH (salida del boost) |
| 5 | VSH | `/VSH` | C18 (1 µF) → GND | VSH |
| 6 | — | NC | — | VPP / NC |
| 7 | VDD | `/VDD` | C17 (1 µF) → GND | VDD (regulador interno del panel) |
| 8 | VSS | `GND` | GND | VSS |
| 9 | VCI | `/VCI` | JP1.2, L1.2, C15, C16 | VCI (alimentación del panel) |
| 10 | VCI | `/VCI` | igual que el pin 9 | VDDIO |
| 11 | SDA | `/SDA` | U4.19 (IO15), U10.2, J2.3, R10 | SDA/SDI (datos SPI) |
| 12 | SCL | `/SCL` | U4.20 (IO16), U10.1, J2.4, R7 | SCL/SCLK (reloj SPI) |
| 13 | CS# | `/CS#` | U4.5 (IO1) | Chip select (activo en bajo) |
| 14 | D/C# | `/D/C#` | U4.6 (IO2) | Datos/comando |
| 15 | RES# | `/RES#` | U4.17 (IO13) | Reset (activo en bajo) |
| 16 | BUSY | `/BUSY` | U4.8 (IO4) | Busy (salida del panel) |
| 17 | — | `GND` | GND | BS1 = 0 → SPI de 4 hilos |
| 18 | TSDA | `/TSDA` | **ningún otro pin** | SDA del sensor de temperatura (sin usar) |
| 19 | TSCL | `/TSCL` | **ningún otro pin** | SCL del sensor de temperatura (sin usar) |
| 20 | VHDR | `/VHDR` | C19 (1 µF) → GND | VSH2/VHDR |
| 21 | — | NC | — | NC |
| 22 | RESE | `/RESE` | Q2.2 (S), R5 (2.2 Ω) → GND | RESE (sensado de corriente del boost) |
| 23 | GDR | `/GDR` | Q2.1 (G), R8 (10 kΩ) → GND | GDR (gate del MOSFET del boost) |
| 24 | — | NC | — | NC |
| MP | MountPin | `GND` | GND | Pin de montaje |

### 2.5 Interfaces de usuario

| Elemento | Ref | Señal | GPIO de U4 | Polaridad |
|---|---|---|---|---|
| Interruptor de encendido | SW1 | VSYS → U2 VIN/EN | — | Mecánico |
| Botón BOOT | SW2 | `/BOOT` | IO0 (U4.4) | Activo en bajo (a GND) |
| Botón RESET | SW3 | `/EN` | EN (U4.45) | Activo en bajo (a GND) |
| Botón UP | SW4 | `/UP` | IO7 (U4.11) | Activo en bajo |
| Botón LEFT | SW5 | `/LEFT` | IO9 (U4.13) | Activo en bajo |
| Botón RIGHT | SW6 | `/RIGHT` | IO10 (U4.14) | Activo en bajo |
| Botón DOWN | SW7 | `/DOWN` | IO8 (U4.12) | Activo en bajo |
| Botón A | SW8 | `/A` | IO12 (U4.16) | Activo en bajo |
| Botón B | SW9 | `/B` | IO11 (U4.15) | Activo en bajo |
| LEDs RGB (×6) | D6–D11 | `/NEO` | IO21 (U4.25) | Datos WS2812 |
| LED IR (TX) | D5 | `/IR_OUT` | IO18 (U4.22) | Activo en alto (enciende Q3) |
| Receptor IR (RX) | U1 | `/IR_IN` | IO17 (U4.21) | Salida del TSOP, activa en bajo |

Los botones de usuario y BOOT **no tienen pull-up externo**: cada uno va a GND con un capacitor de 0.1 µF en paralelo. Hace falta habilitar el pull-up interno del GPIO. Solo EN tiene pull-up externo (R6, 10 kΩ).

---

## 3. Rieles de alimentación

| Red | Voltaje | Origen | Consumidores / nodos |
|---|---|---|---|
| `Net-(F1-Pad1)` | 5 V (típico USB) | P1 VBUS (A4, A9, B4, B9) | F1.1 |
| `VBUS` | 5 V (típico USB) | F1.2 (después del fusible) | D1.2 (A), Q1.1 (G), R2.1 |
| `+BATT` | Voltaje de la batería (no especificado en el esquema) | J1.2 | Q1.3 (D) |
| `Net-(D1-K)` (VSYS) | máx(VBUS − Vf(D1), BATT) | D1.1 (K) y Q1.2 (S) | SW1.2 (B) |
| `Net-(SW1-A)` (VIN del LDO) | VSYS con SW1 cerrado | SW1.3 (A) | U2.1 (VIN), U2.3 (EN), C1.1 |
| `+3V3` | 3.3 V | U2.5 (VOUT), LDO XC6220B331 | U4, U10, D6–D11, J2, JP1, pull-ups R6/R7/R10, R9 (IR RX), R12 (IR TX), capacitores de desacoplo |
| `/VCI` | 3.3 V (con JP1 en 1-2) o nivel de IO5 (con JP1 en 2-3) | JP1.2 (común) | J4.9, J4.10, L1.2, C15, C16 |
| `/VGH` | Positivo alto (típico ≈ +20 V) | Boost: L1 → D4 | J4.4, C8 |
| `/VGL` | Negativo alto (típico ≈ −20 V) | Bomba de carga C10 → D2/D3 | J4.2, C9 |
| `/VSH`, `/VSL`, `/VHDR`, `/VCOM`, `/VDD` | Generados por el controlador del panel | J4 (pines 5, 3, 20, 1, 7) | Solo un capacitor de 1 µF a GND cada uno |
| `GND` (alias `VSS`) | 0 V | — | 92 nodos (ver §9) |

### 3.1 Ruta de alimentación (selector USB/batería)

```
P1.VBUS ──► F1 (0.75 A) ──► VBUS ──► D1 (A→K, MBR120) ──┐
                              │                          ├──► VSYS = Net-(D1-K) ──► SW1 (B→A) ──► U2.VIN + U2.EN + C1 ──► U2 (LDO 3.3 V) ──► +3V3 (C2)
                              ├──► Q1.G (P-MOSFET)        │
                              └──► R2 100 kΩ ──► GND      │
J1.2 (+BATT) ──► Q1.D ──── Q1.S ─────────────────────────┘
```

- **Sin USB:** R2 lleva el gate de Q1 a GND, Q1 (PMOS) conduce y la batería alimenta VSYS.
- **Con USB:** VBUS pone el gate de Q1 en alto, Q1 se apaga y VSYS se alimenta por D1. El diodo de cuerpo de Q1 (D→S) queda en inversa, así que no se inyecta corriente a la batería.
- **No hay cargador de batería** en el esquema: el USB no recarga J1.
- SW1 corta la entrada del LDO y su pin EN (U2.1 y U2.3 están unidos).

---

## 4. Mapa de pines del ESP32-S3-MINI-1 (U4)

| Pin U4 | Nombre del pin | Red | Conectado a | Función |
|---|---|---|---|---|
| 1, 2, 42, 43, 46–65 | GND | `GND` | Tierra | GND / pad térmico |
| 3 | 3V3 | `+3V3` | U2.5 y riel de 3.3 V | Alimentación |
| 4 | IO0 | `/BOOT` | SW2.2, C6.2 | Botón BOOT (strapping) |
| 5 | IO1 | `/CS#` | J4.13 | E-paper chip select |
| 6 | IO2 | `/D/C#` | J4.14 | E-paper datos/comando |
| 7 | IO3 | NC | — | Sin usar (strapping) |
| 8 | IO4 | `/BUSY` | J4.16 | E-paper busy (entrada) |
| 9 | IO5 | `/ePaper_on` | JP1.3 | Alimentación alternativa de la e-paper (si JP1 está en 2-3) |
| 10 | IO6 | `/INT1` | U10.6 (INT1) | Interrupción del acelerómetro |
| 11 | IO7 | `/UP` | SW4.2, C11.2 | Botón UP |
| 12 | IO8 | `/DOWN` | SW7.2, C14.2 | Botón DOWN |
| 13 | IO9 | `/LEFT` | SW5.2, C12.2 | Botón LEFT |
| 14 | IO10 | `/RIGHT` | SW6.2, C13.2 | Botón RIGHT |
| 15 | IO11 | `/B` | SW9.2, C23.2 | Botón B |
| 16 | IO12 | `/A` | SW8.2, C22.2 | Botón A |
| 17 | IO13 | `/RES#` | J4.15 | Reset de la e-paper |
| 18 | IO14 | NC | — | Sin usar |
| 19 | IO15 | `/SDA` | U10.2, J2.3, J4.11, R10.2 | I²C SDA / datos SPI de la e-paper |
| 20 | IO16 | `/SCL` | U10.1, J2.4, J4.12, R7.2 | I²C SCL / reloj SPI de la e-paper |
| 21 | IO17 | `/IR_IN` | U1.1 (OUT) | Receptor IR |
| 22 | IO18 | `/IR_OUT` | R1.1 → gate de Q3 | Transmisor IR |
| 23 | USB_D− (IO19) | `/D-` | P1.A7 | USB D− |
| 24 | USB_D+ (IO20) | `/D+` | P1.A6 | USB D+ |
| 25 | IO21 | `/NEO` | R11.1 → D6.DIN | Datos de los WS2812 |
| 26 | IO26 | NC | — | Sin usar |
| 27 | IO47 | NC | — | Sin usar |
| 28 | IO33 | NC | — | Sin usar |
| 29 | IO34 | NC | — | Sin usar |
| 30 | IO48 | NC | — | Sin usar |
| 31 | IO35 | NC | — | Sin usar |
| 32 | IO36 | NC | — | Sin usar |
| 33 | IO37 | NC | — | Sin usar |
| 34 | IO38 | NC | — | Sin usar |
| 35 | IO39 | NC | — | Sin usar |
| 36 | IO40 | NC | — | Sin usar |
| 37 | IO41 | NC | — | Sin usar |
| 38 | IO42 | NC | — | Sin usar |
| 39 | TXD0 | NC | — | UART0 TX sin usar |
| 40 | RXD0 | NC | — | UART0 RX sin usar |
| 41 | IO45 | NC | — | Sin usar (strapping) |
| 44 | IO46 | NC | — | Sin usar (strapping) |
| 45 | EN | `/EN` | R6 (10 kΩ) → +3V3, C7 (0.1 µF) → GND, SW3.2 | Habilitación/reset del chip |

---

## 5. Señales principales (por red etiquetada)

| Red | Origen (driver) | Destino(s) | Componentes en la ruta / notas |
|---|---|---|---|
| `/SDA` | U4.19 (IO15) | U10.2 (SDA/SDI), J2.3, J4.11 | Pull-up R10 4.7 kΩ a +3V3. Bus compartido I²C + datos SPI de la e-paper |
| `/SCL` | U4.20 (IO16) | U10.1 (SCL/SPC), J2.4, J4.12 | Pull-up R7 4.7 kΩ a +3V3. Bus compartido I²C + reloj SPI de la e-paper |
| `/INT1` | U10.6 (INT1) | U4.10 (IO6) | Directo |
| `/CS#` | U4.5 (IO1) | J4.13 | Directo |
| `/D/C#` | U4.6 (IO2) | J4.14 | Directo |
| `/RES#` | U4.17 (IO13) | J4.15 | Directo |
| `/BUSY` | J4.16 | U4.8 (IO4) | Directo |
| `/ePaper_on` | U4.9 (IO5) | JP1.3 (B) | JP1 es DNP; por defecto 1-2 → VCI = +3V3 |
| `/GDR` | J4.23 | Q2.1 (G) | R8 10 kΩ a GND |
| `/RESE` | Q2.2 (S) | J4.22 | R5 2.2 Ω a GND (sensado de corriente) |
| `/NEO` | U4.25 (IO21) | R11.1 | R11 470 Ω en serie → `Net-(D6-DIN)` → D6.4 |
| `/IR_OUT` | U4.22 (IO18) | R1.1 | R1 22 Ω en serie → `Net-(Q3-G)` → Q3.2; R13 10 kΩ gate a GND |
| `/IR_IN` | U1.1 (OUT) | U4.21 (IO17) | Directo |
| `/D+` | P1.A6 | U4.24 | Directo, sin protección ESD |
| `/D-` | P1.A7 | U4.23 | Directo, sin protección ESD |
| `/BOOT` | SW2.2 | U4.4 (IO0) | C6 0.1 µF a GND |
| `/EN` | SW3.2 / R6 | U4.45 (EN) | R6 10 kΩ a +3V3, C7 0.1 µF a GND |
| `/UP` | SW4.2 | U4.11 (IO7) | C11 0.1 µF a GND |
| `/DOWN` | SW7.2 | U4.12 (IO8) | C14 0.1 µF a GND |
| `/LEFT` | SW5.2 | U4.13 (IO9) | C12 0.1 µF a GND |
| `/RIGHT` | SW6.2 | U4.14 (IO10) | C13 0.1 µF a GND |
| `/A` | SW8.2 | U4.16 (IO12) | C22 0.1 µF a GND |
| `/B` | SW9.2 | U4.15 (IO11) | C23 0.1 µF a GND |
| `/TSDA` | J4.18 | — | Etiqueta conectada a un solo pin (sin uso) |
| `/TSCL` | J4.19 | — | Etiqueta conectada a un solo pin (sin uso) |

---

## 6. Bloques funcionales (topología)

### 6.1 USB-C
- `P1.VBUS (A4/A9/B4/B9)` → `F1.1`; `F1.2` → red `VBUS`.
- `P1.A5 (CC)` → `R3.2`; `R3.1` → `GND`.
- `P1.B5 (VCONN)` → `R4.2`; `R4.1` → `GND`.
- `P1.A6 (D+)` → `U4.24`; `P1.A7 (D−)` → `U4.23`.
- `P1.A1/A12/B1/B12 (GND)`, `P1.S1 (SHIELD)` → `GND`.

### 6.2 Selector de alimentación y LDO
- `VBUS` → `D1.2 (A)`; `D1.1 (K)` → `Net-(D1-K)` (VSYS).
- `VBUS` → `Q1.1 (G)`; `R2.1` en `VBUS`, `R2.2` → `GND`.
- `J1.2` → `+BATT` → `Q1.3 (D)`; `Q1.2 (S)` → `Net-(D1-K)` (VSYS). `J1.1` → `GND`.
- `Net-(D1-K)` → `SW1.2 (B)`; `SW1.3 (A)` → `Net-(SW1-A)` → `U2.1 (VIN)`, `U2.3 (EN)`, `C1.1`; `C1.2` → `GND`.
- `U2.2 (GND)` → `GND`; `U2.4 (NC)` sin conexión; `U2.5 (VOUT)` → `+3V3`; `C2` entre `+3V3` y `GND`.

### 6.3 MCU (U4)
- Alimentación: `U4.3` → `+3V3`; GND en los pines 1, 2, 42, 43 y 46–65.
- Desacoplo: `C32` (0.1 µF, 0402) entre `+3V3` y `GND`.
- Reset: `R6` (`+3V3` → `/EN`), `C7` (`/EN` → `GND`), `SW3` (`/EN` → `GND`).
- Boot: `SW2` (`/BOOT` → `GND`), `C6` (`/BOOT` → `GND`).

### 6.4 Acelerómetro (U10, LIS2DH)
- `U10.1 (SCL/SPC)` → `/SCL`; `U10.2 (SDA/SDI)` → `/SDA`; `U10.6 (INT1)` → `/INT1` → `U4.10 (IO6)`.
- `U10.7 (Vdd_IO)`, `U10.8 (Vdd)` → `+3V3`; `U10.9–14 (GND)` → `GND`.
- `U10.3 (SDO)`, `U10.4 (~CS)`, `U10.5 (INT2)`: sin conexión (ver §12).
- Pull-ups del bus: `R7` 4.7 kΩ (`+3V3` → `/SCL`), `R10` 4.7 kΩ (`+3V3` → `/SDA`).
- Desacoplo cercano: `C37` 0.1 µF (`+3V3` → `GND`).

### 6.5 SAO (J2)
- `J2.1` → `+3V3`, `J2.2` → `GND`, `J2.3` → `/SDA`, `J2.4` → `/SCL`, `J2.5` y `J2.6` sin conexión.

### 6.6 Botones
Mismo patrón en todos: `SWn.1` → `GND`, `SWn.2` → señal, capacitor de 0.1 µF de la señal a `GND`, señal → GPIO de U4.

| Botón | SW | Señal | Capacitor | GPIO |
|---|---|---|---|---|
| UP | SW4 | `/UP` | C11 | U4.11 (IO7) |
| LEFT | SW5 | `/LEFT` | C12 | U4.13 (IO9) |
| RIGHT | SW6 | `/RIGHT` | C13 | U4.14 (IO10) |
| DOWN | SW7 | `/DOWN` | C14 | U4.12 (IO8) |
| A | SW8 | `/A` | C22 | U4.16 (IO12) |
| B | SW9 | `/B` | C23 | U4.15 (IO11) |
| BOOT | SW2 | `/BOOT` | C6 | U4.4 (IO0) |
| RESET | SW3 | `/EN` | C7 (+ R6 pull-up) | U4.45 (EN) |

### 6.7 NeoPixel (cadena WS2812E-1313)
Cadena de datos:

```
U4.25 (IO21) ─/NEO─► R11 (470 Ω) ─Net-(D6-DIN)─► D6.4 DIN
D6.2 DOUT ─Net-(D6-DOUT)─► D7.4 DIN
D7.2 DOUT ─Net-(D7-DOUT)─► D8.4 DIN
D8.2 DOUT ─Net-(D8-DOUT)─► D9.4 DIN
D9.2 DOUT ─Net-(D10-DIN)─► D10.4 DIN
D10.2 DOUT ─Net-(D10-DOUT)─► D11.4 DIN
D11.2 DOUT ─► NC (fin de la cadena)
```

- Alimentación: pin 1 (VDD) de D6–D11 → `+3V3`; pin 3 (VSS) → `GND`.
- Desacoplo 100 nF por LED, emparejados por ubicación en el esquema: C3→D6, C4→D7, C5→D8, C25→D9, C26→D10, C27→D11.

### 6.8 E-paper: boost (VGH) y bomba de carga negativa (VGL)

```
/VCI ──► L1 (47 µH) ──► nodo SW = Net-(D4-A) ──► D4 (A→K) ──► /VGH (C8 a GND, J4.4)
                          │
                          ├──► Q2.3 (D);  Q2.2 (S) = /RESE ──► R5 2.2 Ω ──► GND   (J4.22 sensa RESE)
                          │    Q2.1 (G) = /GDR ◄── J4.23;  R8 10 kΩ GDR→GND
                          │
                          └──► C10.2;  C10.1 = Net-(D2-A)
                                         ├──► D2 (A) ; D2 (K) → GND
                                         └──► D3 (K) ; D3 (A) → /VGL (C9 a GND, J4.2)
```

- Entrada: `/VCI` con C15 (10 µF) y C16 (1 µF) a GND.
- Selección de VCI con JP1 (DNP, footprint `Bridged12`): `JP1.1 (A)` = `+3V3`, `JP1.2 (C, común)` = `/VCI`, `JP1.3 (B)` = `/ePaper_on` (U4.9, IO5).
- Rieles con capacitor de 1 µF a GND: VCOM (C21), VSL (C20), VSH (C18), VHDR (C19), VDD (C17). Los capacitores de los rieles del panel son de 25 V.

### 6.9 Infrarrojo
**TX:**
- `U4.22 (IO18)` → `/IR_OUT` → `R1` (22 Ω) → `Net-(Q3-G)` → `Q3.2 (G)`; `R13` 10 kΩ de `Net-(Q3-G)` a `GND`.
- `+3V3` → `R12` (330 Ω) → `Net-(D5-A)` → `D5.2 (A)`; `D5.1 (K)` → `Net-(D5-K)` → `Q3.1 (D)`; `Q3.3 (S)` → `GND`.
- Corriente estimada del LED: (3.3 V − Vf ≈ 1.2–1.5 V) / 330 Ω ≈ 5.5–6.5 mA.

**RX:**
- `+3V3` → `R9` (100 Ω) → `Net-(U1-Vs)` → `U1.3 (Vs)`; `U1.2 (GND)` → `GND`; `U1.1 (OUT)` → `/IR_IN` → `U4.21 (IO17)`.
- `C24` (2.2 µF) está entre `+3V3` y `GND`, del lado de R9 que da a +3V3 (ver §12).

---

## 7. Conexiones punto a punto (origen → destino)

Todas las conexiones del esquema expresadas como pares. En cada red, el **origen** es el pin que maneja la red (salida, salida de alimentación o GPIO del MCU) o, si no hay uno, el primer pin de la topología. Las redes `GND` y `+3V3` se listan en §9 para no generar cientos de pares.

| # | Red | Origen | Destino | Nota |
|---|---|---|---|---|
| 1 | `+BATT` | J1.2 (Pin_2) | Q1.3 (D) | Batería al drain del P-MOSFET selector |
| 2 | `VBUS` | F1.2 | D1.2 (A) | 5 V después del fusible F1 |
| 3 | `VBUS` | F1.2 | Q1.1 (G) | 5 V después del fusible F1 |
| 4 | `VBUS` | F1.2 | R2.1 | 5 V después del fusible F1 |
| 5 | `/A` | U4.16 (IO12) | C22.2 | Botón A, activo en bajo; 0.1 µF a GND |
| 6 | `/A` | U4.16 (IO12) | SW8.2 (2) | Botón A, activo en bajo; 0.1 µF a GND |
| 7 | `/B` | U4.15 (IO11) | C23.2 | Botón B, activo en bajo; 0.1 µF a GND |
| 8 | `/B` | U4.15 (IO11) | SW9.2 (2) | Botón B, activo en bajo; 0.1 µF a GND |
| 9 | `/BOOT` | U4.4 (IO0) | C6.2 | Strapping IO0; 0.1 µF a GND |
| 10 | `/BOOT` | U4.4 (IO0) | SW2.2 (2) | Strapping IO0; 0.1 µF a GND |
| 11 | `/BUSY` | J4.16 (Pin_16) | U4.8 (IO4) | Busy de la e-paper (el panel lo maneja) |
| 12 | `/CS#` | U4.5 (IO1) | J4.13 (Pin_13) | Chip select de la e-paper |
| 13 | `/D+` | U4.24 (USB_D+) | P1.A6 (D+) | USB D+ nativo |
| 14 | `/D-` | U4.23 (USB_D-) | P1.A7 (D-) | USB D− nativo |
| 15 | `/DOWN` | U4.12 (IO8) | C14.2 | Botón DOWN, activo en bajo; 0.1 µF a GND |
| 16 | `/DOWN` | U4.12 (IO8) | SW7.2 (2) | Botón DOWN, activo en bajo; 0.1 µF a GND |
| 17 | `/D/C#` | U4.6 (IO2) | J4.14 (Pin_14) | Datos/comando de la e-paper |
| 18 | `/EN` | U4.45 (EN) | C7.2 | Reset; pull-up de 10 kΩ + 0.1 µF |
| 19 | `/EN` | U4.45 (EN) | R6.1 | Reset; pull-up de 10 kΩ + 0.1 µF |
| 20 | `/EN` | U4.45 (EN) | SW3.2 (2) | Reset; pull-up de 10 kΩ + 0.1 µF |
| 21 | `/GDR` | J4.23 (Pin_23) | Q2.1 (G) | Gate del MOSFET del boost; R8 pull-down |
| 22 | `/GDR` | J4.23 (Pin_23) | R8.2 | Gate del MOSFET del boost; R8 pull-down |
| 23 | `/INT1` | U10.6 (INT1) | U4.10 (IO6) | Interrupción del acelerómetro |
| 24 | `/IR_IN` | U1.1 (OUT) | U4.21 (IO17) | Salida del receptor IR (activa en bajo) |
| 25 | `/IR_OUT` | U4.22 (IO18) | R1.1 | Control del LED IR (22 Ω en serie) |
| 26 | `/LEFT` | U4.13 (IO9) | C12.2 | Botón LEFT, activo en bajo; 0.1 µF a GND |
| 27 | `/LEFT` | U4.13 (IO9) | SW5.2 (2) | Botón LEFT, activo en bajo; 0.1 µF a GND |
| 28 | `/NEO` | U4.25 (IO21) | R11.1 | Datos WS2812 (con 470 Ω en serie) |
| 29 | `/RES#` | U4.17 (IO13) | J4.15 (Pin_15) | Reset de la e-paper |
| 30 | `/RESE` | Q2.2 (S) | J4.22 (Pin_22) | Sensado de corriente del boost (R5 2.2 Ω) |
| 31 | `/RESE` | Q2.2 (S) | R5.2 | Sensado de corriente del boost (R5 2.2 Ω) |
| 32 | `/RIGHT` | U4.14 (IO10) | C13.2 | Botón RIGHT, activo en bajo; 0.1 µF a GND |
| 33 | `/RIGHT` | U4.14 (IO10) | SW6.2 (2) | Botón RIGHT, activo en bajo; 0.1 µF a GND |
| 34 | `/SCL` | U4.20 (IO16) | J2.4 (Pin_4) | I²C SCL + SCLK de la e-paper; pull-up R7 4.7 kΩ |
| 35 | `/SCL` | U4.20 (IO16) | J4.12 (Pin_12) | I²C SCL + SCLK de la e-paper; pull-up R7 4.7 kΩ |
| 36 | `/SCL` | U4.20 (IO16) | R7.2 | I²C SCL + SCLK de la e-paper; pull-up R7 4.7 kΩ |
| 37 | `/SCL` | U4.20 (IO16) | U10.1 (SCL/SPC) | I²C SCL + SCLK de la e-paper; pull-up R7 4.7 kΩ |
| 38 | `/SDA` | U4.19 (IO15) | J2.3 (Pin_3) | I²C SDA + SDI de la e-paper; pull-up R10 4.7 kΩ |
| 39 | `/SDA` | U4.19 (IO15) | J4.11 (Pin_11) | I²C SDA + SDI de la e-paper; pull-up R10 4.7 kΩ |
| 40 | `/SDA` | U4.19 (IO15) | R10.2 | I²C SDA + SDI de la e-paper; pull-up R10 4.7 kΩ |
| 41 | `/SDA` | U4.19 (IO15) | U10.2 (SDA/SDI) | I²C SDA + SDI de la e-paper; pull-up R10 4.7 kΩ |
| 42 | `/TSCL` | J4.19 (Pin_19) | — | Sin otro nodo |
| 43 | `/TSDA` | J4.18 (Pin_18) | — | Sin otro nodo |
| 44 | `/UP` | U4.11 (IO7) | C11.2 | Botón UP, activo en bajo; 0.1 µF a GND |
| 45 | `/UP` | U4.11 (IO7) | SW4.2 (2) | Botón UP, activo en bajo; 0.1 µF a GND |
| 46 | `/VCI` | JP1.2 (C) | C15.1 | Alimentación de la e-paper (por defecto +3V3 vía JP1 1-2) |
| 47 | `/VCI` | JP1.2 (C) | C16.2 | Alimentación de la e-paper (por defecto +3V3 vía JP1 1-2) |
| 48 | `/VCI` | JP1.2 (C) | J4.9 (Pin_9) | Alimentación de la e-paper (por defecto +3V3 vía JP1 1-2) |
| 49 | `/VCI` | JP1.2 (C) | J4.10 (Pin_10) | Alimentación de la e-paper (por defecto +3V3 vía JP1 1-2) |
| 50 | `/VCI` | JP1.2 (C) | L1.2 (2) | Alimentación de la e-paper (por defecto +3V3 vía JP1 1-2) |
| 51 | `/VCOM` | J4.1 (Pin_1) | C21.2 | Capacitor del riel del panel |
| 52 | `/VDD` | J4.7 (Pin_7) | C17.2 | Capacitor del riel del panel |
| 53 | `/VGH` | D4.1 (K) | C8.2 | Riel positivo alto de la e-paper |
| 54 | `/VGH` | D4.1 (K) | J4.4 (Pin_4) | Riel positivo alto de la e-paper |
| 55 | `/VGL` | D3.2 (A) | C9.1 | Riel negativo de la e-paper |
| 56 | `/VGL` | D3.2 (A) | J4.2 (Pin_2) | Riel negativo de la e-paper |
| 57 | `/VHDR` | J4.20 (Pin_20) | C19.2 | Capacitor del riel del panel |
| 58 | `/VSH` | J4.5 (Pin_5) | C18.2 | Capacitor del riel del panel |
| 59 | `/VSL` | J4.3 (Pin_3) | C20.2 | Capacitor del riel del panel |
| 60 | `/ePaper_on` | U4.9 (IO5) | JP1.3 (B) | Alimentación opcional de VCI desde GPIO (JP1 2-3) |
| 61 | `Net-(D1-K)` | D1.1 (K) | Q1.2 (S) | VSYS (salida del selector USB/batería) |
| 62 | `Net-(D1-K)` | D1.1 (K) | SW1.2 (B) | VSYS (salida del selector USB/batería) |
| 63 | `Net-(D2-A)` | C10.1 | D2.2 (A) | Nodo de la bomba de carga negativa |
| 64 | `Net-(D2-A)` | C10.1 | D3.1 (K) | Nodo de la bomba de carga negativa |
| 65 | `Net-(D4-A)` | L1.1 (1) | C10.2 | Nodo de conmutación del boost |
| 66 | `Net-(D4-A)` | L1.1 (1) | D4.2 (A) | Nodo de conmutación del boost |
| 67 | `Net-(D4-A)` | L1.1 (1) | Q2.3 (D) | Nodo de conmutación del boost |
| 68 | `Net-(D5-A)` | R12.2 | D5.2 (A) | LED IR con 330 Ω desde +3V3 |
| 69 | `Net-(D5-K)` | Q3.1 (D) | D5.1 (K) | LED IR conmutado en low-side |
| 70 | `Net-(D6-DIN)` | D6.4 (DIN) | R11.2 | Entrada de datos del primer LED |
| 71 | `Net-(D6-DOUT)` | D6.2 (DOUT) | D7.4 (DIN) | Cadena WS2812 D6→D7 |
| 72 | `Net-(D7-DOUT)` | D7.2 (DOUT) | D8.4 (DIN) | Cadena WS2812 D7→D8 |
| 73 | `Net-(D8-DOUT)` | D8.2 (DOUT) | D9.4 (DIN) | Cadena WS2812 D8→D9 |
| 74 | `Net-(D10-DIN)` | D9.2 (DOUT) | D10.4 (DIN) | Cadena WS2812 D9→D10 |
| 75 | `Net-(D10-DOUT)` | D10.2 (DOUT) | D11.4 (DIN) | Cadena WS2812 D10→D11 |
| 76 | `Net-(F1-Pad1)` | P1.A4 (VBUS) | F1.1 | VBUS crudo del conector (antes del fusible) |
| 77 | `Net-(F1-Pad1)` | P1.A4 (VBUS) | P1.A9 (VBUS) | VBUS crudo del conector (antes del fusible) |
| 78 | `Net-(F1-Pad1)` | P1.A4 (VBUS) | P1.B4 (VBUS) | VBUS crudo del conector (antes del fusible) |
| 79 | `Net-(F1-Pad1)` | P1.A4 (VBUS) | P1.B9 (VBUS) | VBUS crudo del conector (antes del fusible) |
| 80 | `Net-(P1-CC)` | P1.A5 (CC) | R3.2 | CC1 con pull-down de 5k1 |
| 81 | `Net-(P1-VCONN)` | P1.B5 (VCONN) | R4.2 | CC2 con pull-down de 5k1 |
| 82 | `Net-(Q3-G)` | Q3.2 (G) | R1.2 | Gate de Q3 con pull-down de 10 kΩ |
| 83 | `Net-(Q3-G)` | Q3.2 (G) | R13.2 | Gate de Q3 con pull-down de 10 kΩ |
| 84 | `Net-(SW1-A)` | SW1.3 (A) | C1.1 | Entrada del LDO, conmutada por SW1 |
| 85 | `Net-(SW1-A)` | SW1.3 (A) | U2.1 (VIN) | Entrada del LDO, conmutada por SW1 |
| 86 | `Net-(SW1-A)` | SW1.3 (A) | U2.3 (EN) | Entrada del LDO, conmutada por SW1 |
| 87 | `Net-(U1-Vs)` | R9.2 | U1.3 (Vs) | Alimentación del TSOP a través de 100 Ω |
| 88 | `+3V3` | U2.5 (VOUT) | 26 nodos, ver §9 | Red de alimentación |
| 89 | `GND` | — | 92 nodos, ver §9 | Red de alimentación |

---

## 8. Conexiones por componente (pin a pin)

Para cada pin: red a la que pertenece y todos los demás pines de esa red. En las redes `GND` y `+3V3` (muchos nodos) se remite a la §9 para no repetir la lista completa.

### C1 — 10uF

- **Función:** Capacitor de entrada del LDO U2 (VIN, después de SW1).
- **Bloque:** POWER-SUPPLY-SELECTOR
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC#: C7393892

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `Net-(SW1-A)` | SW1.3 (A), U2.1 (VIN), U2.3 (EN) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### C2 — 10uF

- **Función:** Capacitor de salida del LDO U2 (+3V3).
- **Bloque:** POWER-SUPPLY-SELECTOR
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC#: C7393892

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### C3 — 100nF

- **Función:** Desacoplo de D6 (por ubicación en el esquema).
- **Bloque:** NEOPIXEL
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC: C338117, LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### C4 — 100nF

- **Función:** Desacoplo de D7 (por ubicación).
- **Bloque:** NEOPIXEL
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC: C338117, LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### C5 — 100nF

- **Función:** Desacoplo de D8 (por ubicación).
- **Bloque:** NEOPIXEL
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC: C338117, LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### C6 — 0.1uF

- **Función:** Antirrebote/filtro del botón BOOT (IO0).
- **Bloque:** MCU
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/BOOT` | SW2.2 (2), U4.4 (IO0) |

### C7 — 0.1uF

- **Función:** Retardo RC de EN junto con R6 (reset al encender).
- **Bloque:** MCU
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/EN` | R6.1, SW3.2 (2), U4.45 (EN) |

### C8 — 1uF

- **Función:** Capacitor del riel VGH de la e-paper (25 V).
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C` · Voltage: 25v, LCSC#: C5199872

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/VGH` | D4.1 (K), J4.4 (Pin_4) |

### C9 — 1uF

- **Función:** Capacitor del riel VGL de la e-paper (25 V).
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C` · Voltage: 25v, LCSC#: C5199872

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `/VGL` | D3.2 (A), J4.2 (Pin_2) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### C10 — 1uF

- **Función:** Capacitor volante de la bomba de carga negativa (VGL) de la e-paper.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C` · Voltage: 25v, LCSC#: C5199872

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `Net-(D2-A)` | D2.2 (A), D3.1 (K) |
| 2 | — | passive | `Net-(D4-A)` | D4.2 (A), L1.1 (1), Q2.3 (D) |

### C11 — 0.1uF

- **Función:** Antirrebote del botón UP.
- **Bloque:** BUTTONS
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/UP` | SW4.2 (2), U4.11 (IO7) |

### C12 — 0.1uF

- **Función:** Antirrebote del botón LEFT.
- **Bloque:** BUTTONS
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/LEFT` | SW5.2 (2), U4.13 (IO9) |

### C13 — 0.1uF

- **Función:** Antirrebote del botón RIGHT.
- **Bloque:** BUTTONS
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/RIGHT` | SW6.2 (2), U4.14 (IO10) |

### C14 — 0.1uF

- **Función:** Antirrebote del botón DOWN.
- **Bloque:** BUTTONS
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/DOWN` | SW7.2 (2), U4.12 (IO8) |

### C15 — 10uF

- **Función:** Capacitor de entrada (bulk) del boost de la e-paper, en VCI.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C` · Voltage: 25v, LCSC#: C7393892

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `/VCI` | C16.2, J4.9 (Pin_9), J4.10 (Pin_10), JP1.2 (C), L1.2 (2) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### C16 — 1uF

- **Función:** Desacoplo de VCI de la e-paper.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C` · Voltage: 25v, LCSC#: C5199872

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/VCI` | C15.1, J4.9 (Pin_9), J4.10 (Pin_10), JP1.2 (C), L1.2 (2) |

### C17 — 1uF

- **Función:** Desacoplo del riel VDD (regulador interno) de la e-paper.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C` · Voltage: 25v, LCSC#: C5199872

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/VDD` | J4.7 (Pin_7) |

### C18 — 1uF

- **Función:** Capacitor del riel VSH de la e-paper.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C` · Voltage: 25v, LCSC#: C5199872

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/VSH` | J4.5 (Pin_5) |

### C19 — 1uF

- **Función:** Capacitor del riel VHDR de la e-paper.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C` · Voltage: 25v, LCSC#: C5199872

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/VHDR` | J4.20 (Pin_20) |

### C20 — 1uF

- **Función:** Capacitor del riel VSL de la e-paper.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C` · Voltage: 25v, LCSC#: C5199872

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/VSL` | J4.3 (Pin_3) |

### C21 — 1uF

- **Función:** Capacitor del riel VCOM de la e-paper.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C` · Voltage: 25v, LCSC#: C5199872

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/VCOM` | J4.1 (Pin_1) |

### C22 — 0.1uF

- **Función:** Antirrebote del botón A.
- **Bloque:** BUTTONS
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/A` | SW8.2 (2), U4.16 (IO12) |

### C23 — 0.1uF

- **Función:** Antirrebote del botón B.
- **Bloque:** BUTTONS
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/B` | SW9.2 (2), U4.15 (IO11) |

### C24 — 2.2uF

- **Función:** Capacitor en +3V3 ubicado en el bloque INFRARED (junto a R9/U1). Ver observaciones.
- **Bloque:** INFRARED (RX)
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small_1` · LCSC#: C23630

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### C25 — 100nF

- **Función:** Desacoplo de D9 (por ubicación).
- **Bloque:** NEOPIXEL
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC: C338117, LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### C26 — 100nF

- **Función:** Desacoplo de D10 (por ubicación).
- **Bloque:** NEOPIXEL
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC: C338117, LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### C27 — 100nF

- **Función:** Desacoplo de D11 (por ubicación).
- **Bloque:** NEOPIXEL
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC: C338117, LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### C32 — 0.1uF

- **Función:** Desacoplo de U4 (ESP32-S3), por ubicación.
- **Bloque:** MCU
- **Footprint:** `Capacitor_SMD:C_0402_1005Metric` · **Símbolo:** `C_Small-Device-CatStick-rescue-CatSniffer-rescue` · LCSC#: C2167824

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |

### C37 — 0.1uF

- **Función:** Desacoplo de U10 (acelerómetro), por ubicación.
- **Bloque:** ACCELEROMETER
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `C_Small` · LCSC#: C30926

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### D1 — MBR120

- **Función:** Diodo Schottky VBUS → VSYS (selector de alimentación).
- **Bloque:** POWER-SUPPLY-SELECTOR
- **Footprint:** `Diode_SMD:D_SOD-123F` · **Símbolo:** `MBR340` · LCSC#: C896755

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | K | passive | `Net-(D1-K)` | Q1.2 (S), SW1.2 (B) |
| 2 | A | passive | `VBUS` | F1.2, Q1.1 (G), R2.1 |

### D2 — MBR0530

- **Función:** Bomba de carga negativa VGL de la e-paper.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Diode_SMD:D_SOD-123` · **Símbolo:** `MBR0530` · manf#: MBR0530-TP, LCSC#: C82046

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | K | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | A | passive | `Net-(D2-A)` | C10.1, D3.1 (K) |

### D3 — MBR0530

- **Función:** Bomba de carga negativa VGL de la e-paper.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Diode_SMD:D_SOD-123` · **Símbolo:** `MBR0530` · manf#: MBR0530-TP, LCSC#: C82046

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | K | passive | `Net-(D2-A)` | C10.1, D2.2 (A) |
| 2 | A | passive | `/VGL` | C9.1, J4.2 (Pin_2) |

### D4 — MBR0530

- **Función:** Rectificador del boost VGH de la e-paper.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Diode_SMD:D_SOD-123` · **Símbolo:** `MBR0530` · manf#: MBR0530-TP, LCSC#: C82046

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | K | passive | `/VGH` | C8.2, J4.4 (Pin_4) |
| 2 | A | passive | `Net-(D4-A)` | C10.2, L1.1 (1), Q2.3 (D) |

### D5 — IR_LED

- **Función:** LED infrarrojo transmisor (TX).
- **Bloque:** INFRARED (TX)
- **Footprint:** `LED_THT:LED_D3.0mm_Horizontal_O1.27mm_Z10.0mm` · **Símbolo:** `LED_Small` · LCSC#: C7470718

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | K | passive | `Net-(D5-K)` | Q3.1 (D) |
| 2 | A | passive | `Net-(D5-A)` | R12.2 |

### D6 — WS2812E-1313

- **Función:** LED RGB direccionable #1 de la cadena (entrada de datos desde U4 vía R11).
- **Bloque:** NEOPIXEL
- **Footprint:** `FootprintsBUG:WS2812E-1313` · **Símbolo:** `WS2812B` · LCSC: C5446700

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | VDD | power_in | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | DOUT | output | `Net-(D6-DOUT)` | D7.4 (DIN) |
| 3 | VSS | power_in | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 4 | DIN | input | `Net-(D6-DIN)` | R11.2 |

### D7 — WS2812E-1313

- **Función:** LED RGB direccionable #2.
- **Bloque:** NEOPIXEL
- **Footprint:** `FootprintsBUG:WS2812E-1313` · **Símbolo:** `WS2812B` · LCSC: C5446700

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | VDD | power_in | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | DOUT | output | `Net-(D7-DOUT)` | D8.4 (DIN) |
| 3 | VSS | power_in | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 4 | DIN | input | `Net-(D6-DOUT)` | D6.2 (DOUT) |

### D8 — WS2812E-1313

- **Función:** LED RGB direccionable #3.
- **Bloque:** NEOPIXEL
- **Footprint:** `FootprintsBUG:WS2812E-1313` · **Símbolo:** `WS2812B` · LCSC: C5446700

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | VDD | power_in | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | DOUT | output | `Net-(D8-DOUT)` | D9.4 (DIN) |
| 3 | VSS | power_in | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 4 | DIN | input | `Net-(D7-DOUT)` | D7.2 (DOUT) |

### D9 — WS2812E-1313

- **Función:** LED RGB direccionable #4.
- **Bloque:** NEOPIXEL
- **Footprint:** `FootprintsBUG:WS2812E-1313` · **Símbolo:** `WS2812B` · LCSC: C5446700

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | VDD | power_in | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | DOUT | output | `Net-(D10-DIN)` | D10.4 (DIN) |
| 3 | VSS | power_in | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 4 | DIN | input | `Net-(D8-DOUT)` | D8.2 (DOUT) |

### D10 — WS2812E-1313

- **Función:** LED RGB direccionable #5.
- **Bloque:** NEOPIXEL
- **Footprint:** `FootprintsBUG:WS2812E-1313` · **Símbolo:** `WS2812B` · #LCSC: C5446700

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | VDD | power_in | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | DOUT | output | `Net-(D10-DOUT)` | D11.4 (DIN) |
| 3 | VSS | power_in | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 4 | DIN | input | `Net-(D10-DIN)` | D9.2 (DOUT) |

### D11 — WS2812E-1313

- **Función:** LED RGB direccionable #6 (último; DOUT sin conectar).
- **Bloque:** NEOPIXEL
- **Footprint:** `FootprintsBUG:WS2812E-1313` · **Símbolo:** `WS2812B` · LCSC: C5446700

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | VDD | power_in | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | DOUT | output (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 3 | VSS | power_in | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 4 | DIN | input | `Net-(D10-DOUT)` | D10.2 (DOUT) |

### F1 — 0.75A

- **Función:** Fusible de 0.75 A en VBUS del USB-C.
- **Bloque:** USB-C
- **Footprint:** `Fuse:Fuse_0603_1608Metric` · **Símbolo:** `Fuse_Small` · LCSC#: C182438

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `Net-(F1-Pad1)` | P1.A4 (VBUS), P1.A9 (VBUS), P1.B4 (VBUS), P1.B9 (VBUS) |
| 2 | — | passive | `VBUS` | D1.2 (A), Q1.1 (G), R2.1 |

### J1 — Battery

- **Función:** Portapilas (batería); pin 1 = GND, pin 2 = +BATT.
- **Bloque:** POWER-SUPPLY-SELECTOR
- **Footprint:** `FootprintsBUG:BAT-TH_BH-AAA-A1AJ024` · **Símbolo:** `Screw_Terminal_01x02` · LCSC#: C5290193

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | Pin_1 | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | Pin_2 | passive | `+BATT` | Q1.3 (D) |

### J2 — Add_On

- **Función:** Conector SAO (Shitty Add-On) 2×3: alimentación + I²C.
- **Bloque:** SAO
- **Footprint:** `Connector_PinSocket_2.54mm:PinSocket_2x03_P2.54mm_Vertical` · **Símbolo:** `Conn_02x03_Odd_Even` · LCSC#: C5116527

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | Pin_1 | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | Pin_2 | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 3 | Pin_3 | passive | `/SDA` | J4.11 (Pin_11), R10.2, U4.19 (IO15), U10.2 (SDA/SDI) |
| 4 | Pin_4 | passive | `/SCL` | J4.12 (Pin_12), R7.2, U4.20 (IO16), U10.1 (SCL/SPC) |
| 5 | Pin_5 | passive (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 6 | Pin_6 | passive (NC) | — (NC) | Sin conexión (marcado no-connect) |

### J4 — e-paper

- **Función:** Conector FPC de 24 pines para la pantalla e-paper.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `FootprintsBUG:FPC-Epaper` · **Símbolo:** `Conn_01x24_MountingPin` · manf#: 2-1734839-4, LCSC#: C19273954

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | Pin_1 | passive | `/VCOM` | C21.2 |
| 2 | Pin_2 | passive | `/VGL` | C9.1, D3.2 (A) |
| 3 | Pin_3 | passive | `/VSL` | C20.2 |
| 4 | Pin_4 | passive | `/VGH` | C8.2, D4.1 (K) |
| 5 | Pin_5 | passive | `/VSH` | C18.2 |
| 6 | Pin_6 | passive (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 7 | Pin_7 | passive | `/VDD` | C17.2 |
| 8 | Pin_8 | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 9 | Pin_9 | passive | `/VCI` | C15.1, C16.2, J4.10 (Pin_10), JP1.2 (C), L1.2 (2) |
| 10 | Pin_10 | passive | `/VCI` | C15.1, C16.2, J4.9 (Pin_9), JP1.2 (C), L1.2 (2) |
| 11 | Pin_11 | passive | `/SDA` | J2.3 (Pin_3), R10.2, U4.19 (IO15), U10.2 (SDA/SDI) |
| 12 | Pin_12 | passive | `/SCL` | J2.4 (Pin_4), R7.2, U4.20 (IO16), U10.1 (SCL/SPC) |
| 13 | Pin_13 | passive | `/CS#` | U4.5 (IO1) |
| 14 | Pin_14 | passive | `/D/C#` | U4.6 (IO2) |
| 15 | Pin_15 | passive | `/RES#` | U4.17 (IO13) |
| 16 | Pin_16 | passive | `/BUSY` | U4.8 (IO4) |
| 17 | Pin_17 | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 18 | Pin_18 | passive | `/TSDA` | Ningún otro pin (red de un solo nodo) |
| 19 | Pin_19 | passive | `/TSCL` | Ningún otro pin (red de un solo nodo) |
| 20 | Pin_20 | passive | `/VHDR` | C19.2 |
| 21 | Pin_21 | passive (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 22 | Pin_22 | passive | `/RESE` | Q2.2 (S), R5.2 |
| 23 | Pin_23 | passive | `/GDR` | Q2.1 (G), R8.2 |
| 24 | Pin_24 | passive (NC) | — (NC) | Sin conexión (marcado no-connect) |
| MP | MountPin | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### JP1 — Jumper_3_Open

- **Función:** Puente de soldadura de 3 vías (DNP; footprint con 1-2 puenteado de fábrica): alimentación de VCI desde +3V3 o desde IO5.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Jumper:SolderJumper-3_P1.3mm_Bridged12_Pad1.0x1.5mm` · **Símbolo:** `Jumper_3_Open`

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | A | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | C | passive | `/VCI` | C15.1, C16.2, J4.9 (Pin_9), J4.10 (Pin_10), L1.2 (2) |
| 3 | B | passive | `/ePaper_on` | U4.9 (IO5) |

### L1 — 47uH

- **Función:** Inductor del convertidor boost de la e-paper.
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Inductor_SMD:L_Taiyo-Yuden_MD-4040` · **Símbolo:** `L` · manf#: CDRH2D18/LDNP-470NC , LCSC#: C7588678

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | 1 | passive | `Net-(D4-A)` | C10.2, D4.2 (A), Q2.3 (D) |
| 2 | 2 | passive | `/VCI` | C15.1, C16.2, J4.9 (Pin_9), J4.10 (Pin_10), JP1.2 (C) |

### P1 — USB_C_Plug_USB2.0

- **Función:** Conector USB-C (USB 2.0): VBUS + datos USB nativos del ESP32-S3.
- **Bloque:** USB-C
- **Footprint:** `FootprintsBUG:C393939` · **Símbolo:** `USB_C_Plug_USB2.0-Connector` · manf#: TYPE-C-31-M-31, LCSC#: C393939

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| A1 | GND | power_in | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| A4 | VBUS | power_in | `Net-(F1-Pad1)` | F1.1, P1.A9 (VBUS), P1.B4 (VBUS), P1.B9 (VBUS) |
| A5 | CC | bidirectional | `Net-(P1-CC)` | R3.2 |
| A6 | D+ | bidirectional | `/D+` | U4.24 (USB_D+) |
| A7 | D- | bidirectional | `/D-` | U4.23 (USB_D-) |
| A9 | VBUS | passive | `Net-(F1-Pad1)` | F1.1, P1.A4 (VBUS), P1.B4 (VBUS), P1.B9 (VBUS) |
| A12 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| B1 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| B4 | VBUS | passive | `Net-(F1-Pad1)` | F1.1, P1.A4 (VBUS), P1.A9 (VBUS), P1.B9 (VBUS) |
| B5 | VCONN | bidirectional | `Net-(P1-VCONN)` | R4.2 |
| B9 | VBUS | passive | `Net-(F1-Pad1)` | F1.1, P1.A4 (VBUS), P1.A9 (VBUS), P1.B4 (VBUS) |
| B12 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| S1 | SHIELD | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### Q1 — DMG3415U-7

- **Función:** P-MOSFET del selector de alimentación batería/USB.
- **Bloque:** POWER-SUPPLY-SELECTOR
- **Footprint:** `Package_TO_SOT_SMD:SOT-23` · **Símbolo:** `Q_PMOS_GSD` · LCSC#: C96616

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | G | input | `VBUS` | D1.2 (A), F1.2, R2.1 |
| 2 | S | passive | `Net-(D1-K)` | D1.1 (K), SW1.2 (B) |
| 3 | D | passive | `+BATT` | J1.2 (Pin_2) |

### Q2 — NX3008NBK

- **Función:** N-MOSFET interruptor del boost de la e-paper (gate = GDR).
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Package_TO_SOT_SMD:SOT-23` · **Símbolo:** `Q_NMOS_GSD` · manf#: NX3008NBK,215, LCSC#: C179399

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | G | input | `/GDR` | J4.23 (Pin_23), R8.2 |
| 2 | S | passive | `/RESE` | J4.22 (Pin_22), R5.2 |
| 3 | D | passive | `Net-(D4-A)` | C10.2, D4.2 (A), L1.1 (1) |

### Q3 — AO3402

- **Función:** N-MOSFET low-side que conmuta el LED IR D5.
- **Bloque:** INFRARED (TX)
- **Footprint:** `Package_TO_SOT_SMD:SOT-23` · **Símbolo:** `NMOS` · LCSC#: C2874692

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | D | passive | `Net-(D5-K)` | D5.1 (K) |
| 2 | G | input | `Net-(Q3-G)` | R1.2, R13.2 |
| 3 | S | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### R1 — 22R

- **Función:** Resistencia serie de gate de Q3.
- **Bloque:** INFRARED (TX)
- **Footprint:** `Resistor_SMD:R_0603_1608Metric` · **Símbolo:** `R_Small_1` · LCSC#: C313710

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `/IR_OUT` | U4.22 (IO18) |
| 2 | — | passive | `Net-(Q3-G)` | Q3.2 (G), R13.2 |

### R2 — 100K

- **Función:** Pull-down del gate de Q1 (enciende Q1 si no hay VBUS).
- **Bloque:** POWER-SUPPLY-SELECTOR
- **Footprint:** `Resistor_SMD:R_0603_1608Metric` · **Símbolo:** `R_Small` · LCSC#: C25803

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `VBUS` | D1.2 (A), F1.2, Q1.1 (G) |
| 2 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### R3 — 5k1

- **Función:** Pull-down CC (5k1) → dispositivo sink/UFP.
- **Bloque:** USB-C
- **Footprint:** `Resistor_SMD:R_0603_1608Metric` · **Símbolo:** `R_Small` · manf#: AC0603DR-075K1L, LCSC#: C113390

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `Net-(P1-CC)` | P1.A5 (CC) |

### R4 — 5k1

- **Función:** Pull-down del segundo CC (pin VCONN del símbolo de plug) → sink/UFP.
- **Bloque:** USB-C
- **Footprint:** `Resistor_SMD:R_0603_1608Metric` · **Símbolo:** `R_Small` · manf#: AC0603DR-075K1L, LCSC#: C113390

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `Net-(P1-VCONN)` | P1.B5 (VCONN) |

### R5 — 2.2R

- **Función:** Resistencia de sensado de corriente del boost de la e-paper (RESE).
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Resistor_SMD:R_0603_1608Metric` · **Símbolo:** `R` · LCSC#: C2086340

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/RESE` | J4.22 (Pin_22), Q2.2 (S) |

### R6 — 10K

- **Función:** Pull-up de EN de U4.
- **Bloque:** MCU
- **Footprint:** `Resistor_SMD:R_0603_1608Metric` · **Símbolo:** `R_Small` · LCSC#: C2930027

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `/EN` | C7.2, SW3.2 (2), U4.45 (EN) |
| 2 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |

### R7 — 4.7K

- **Función:** Pull-up I²C de SCL.
- **Bloque:** ACCELEROMETER
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `R` · LCSC#: C2907166

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `/SCL` | J2.4 (Pin_4), J4.12 (Pin_12), U4.20 (IO16), U10.1 (SCL/SPC) |

### R8 — 10K

- **Función:** Pull-down del gate de Q2 (GDR).
- **Bloque:** E-PAPER-SCREEN
- **Footprint:** `Resistor_SMD:R_0603_1608Metric` · **Símbolo:** `R` · LCSC#: C2930027

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `/GDR` | J4.23 (Pin_23), Q2.1 (G) |

### R9 — 100R

- **Función:** Resistencia serie de alimentación del receptor IR U1.
- **Bloque:** INFRARED (RX)
- **Footprint:** `Resistor_SMD:R_0603_1608Metric` · **Símbolo:** `R_Small` · LCSC#: C122970

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `Net-(U1-Vs)` | U1.3 (Vs) |

### R10 — 4.7K

- **Función:** Pull-up I²C de SDA.
- **Bloque:** ACCELEROMETER
- **Footprint:** `Capacitor_SMD:C_0603_1608Metric` · **Símbolo:** `R` · LCSC#: C2907166

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `/SDA` | J2.3 (Pin_3), J4.11 (Pin_11), U4.19 (IO15), U10.2 (SDA/SDI) |

### R11 — 470R

- **Función:** Resistencia serie de datos hacia la cadena WS2812.
- **Bloque:** NEOPIXEL
- **Footprint:** `Resistor_SMD:R_0603_1608Metric` · **Símbolo:** `R_Small_1` · #LCSC: C23179

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `/NEO` | U4.25 (IO21) |
| 2 | — | passive | `Net-(D6-DIN)` | D6.4 (DIN) |

### R12 — 330R

- **Función:** Limitadora de corriente del LED IR D5.
- **Bloque:** INFRARED (TX)
- **Footprint:** `Resistor_SMD:R_0603_1608Metric` · **Símbolo:** `R_Small_2` · LCSC#: C705847

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 2 | — | passive | `Net-(D5-A)` | D5.2 (A) |

### R13 — 10K

- **Función:** Pull-down del gate de Q3.
- **Bloque:** INFRARED (TX)
- **Footprint:** `Resistor_SMD:R_0603_1608Metric` · **Símbolo:** `R_Small` · LCSC#: C2930027

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | — | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | — | passive | `Net-(Q3-G)` | Q3.2 (G), R1.2 |

### SW1 — ON

- **Función:** Interruptor de encendido: VSYS → entrada/EN del LDO U2.
- **Bloque:** POWER-SUPPLY-SELECTOR
- **Footprint:** `FootprintsBUG:MSK12C02` · **Símbolo:** `SW_SPST` · LCSC#: C431540

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 2 | B | passive | `Net-(D1-K)` | D1.1 (K), Q1.2 (S) |
| 3 | A | passive | `Net-(SW1-A)` | C1.1, U2.1 (VIN), U2.3 (EN) |

### SW2 — ~

- **Función:** Botón BOOT (IO0 a GND).
- **Bloque:** MCU
- **Footprint:** `Button_Switch_SMD:SW_SPST_TL3342` · **Símbolo:** `SW_Push` · manf#: TL3342F160QG, LCSC#: C318889

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | 1 | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | 2 | passive | `/BOOT` | C6.2, U4.4 (IO0) |

### SW3 — ~

- **Función:** Botón RESET (EN a GND).
- **Bloque:** MCU
- **Footprint:** `Button_Switch_SMD:SW_SPST_TL3342` · **Símbolo:** `SW_Push` · manf#: TL3342F160QG, LCSC#: C318889

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | 1 | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | 2 | passive | `/EN` | C7.2, R6.1, U4.45 (EN) |

### SW4 — ~

- **Función:** Botón UP.
- **Bloque:** BUTTONS
- **Footprint:** `Button_Switch_SMD:SW_SPST_TL3342` · **Símbolo:** `SW_Push` · manf#: TL3342F160QG, LCSC#: C318889

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | 1 | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | 2 | passive | `/UP` | C11.2, U4.11 (IO7) |

### SW5 — ~

- **Función:** Botón LEFT.
- **Bloque:** BUTTONS
- **Footprint:** `Button_Switch_SMD:SW_SPST_TL3342` · **Símbolo:** `SW_Push` · manf#: TL3342F160QG, LCSC#: C318889

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | 1 | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | 2 | passive | `/LEFT` | C12.2, U4.13 (IO9) |

### SW6 — ~

- **Función:** Botón RIGHT.
- **Bloque:** BUTTONS
- **Footprint:** `Button_Switch_SMD:SW_SPST_TL3342` · **Símbolo:** `SW_Push` · manf#: TL3342F160QG, LCSC#: C318889

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | 1 | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | 2 | passive | `/RIGHT` | C13.2, U4.14 (IO10) |

### SW7 — ~

- **Función:** Botón DOWN.
- **Bloque:** BUTTONS
- **Footprint:** `Button_Switch_SMD:SW_SPST_TL3342` · **Símbolo:** `SW_Push` · manf#: TL3342F160QG, LCSC#: C318889

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | 1 | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | 2 | passive | `/DOWN` | C14.2, U4.12 (IO8) |

### SW8 — ~

- **Función:** Botón A.
- **Bloque:** BUTTONS
- **Footprint:** `Button_Switch_SMD:SW_SPST_TL3342` · **Símbolo:** `SW_Push` · manf#: TL3342F160QG, LCSC#: C318889

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | 1 | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | 2 | passive | `/A` | C22.2, U4.16 (IO12) |

### SW9 — ~

- **Función:** Botón B.
- **Bloque:** BUTTONS
- **Footprint:** `Button_Switch_SMD:SW_SPST_TL3342` · **Símbolo:** `SW_Push` · manf#: TL3342F160QG, LCSC#: C318889

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | 1 | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | 2 | passive | `/B` | C23.2, U4.15 (IO11) |

### U1 — TSOP34436

- **Función:** Receptor IR TSOP34436 (36 kHz), salida a IO17.
- **Bloque:** INFRARED (RX)
- **Footprint:** `OptoDevice:Vishay_MINICAST-3Pin` · **Símbolo:** `TSOP584xx` · LCSC#: C6561171

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | OUT | output | `/IR_IN` | U4.21 (IO17) |
| 2 | GND | power_in | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 3 | Vs | power_in | `Net-(U1-Vs)` | R9.2 |

### U2 — XC6220B331MR-G

- **Función:** Regulador LDO 3.3 V (XC6220B331MR-G).
- **Bloque:** POWER-SUPPLY-SELECTOR
- **Footprint:** `Package_TO_SOT_SMD:SOT-23-5` · **Símbolo:** `AP2112K-3.3-Regulator_Linear` · LCSC#: C86534

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | VIN | power_in | `Net-(SW1-A)` | C1.1, SW1.3 (A), U2.3 (EN) |
| 2 | GND | power_in | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 3 | EN | input | `Net-(SW1-A)` | C1.1, SW1.3 (A), U2.1 (VIN) |
| 4 | NC | no_connect | — (NC) | Sin conexión (marcado no-connect) |
| 5 | VOUT | power_out | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |

### U4 — ESP32-S3-MINI-1

- **Función:** Microcontrolador ESP32-S3-MINI-1 (Wi-Fi/BLE).
- **Bloque:** MCU
- **Footprint:** `RF_Module:ESP32-S2-MINI-1` · **Símbolo:** `ESP32-S3-MINI-1` · LCSC#: C2913206

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | GND | power_in | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 2 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 3 | 3V3 | power_in | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 4 | IO0 | bidirectional | `/BOOT` | C6.2, SW2.2 (2) |
| 5 | IO1 | bidirectional | `/CS#` | J4.13 (Pin_13) |
| 6 | IO2 | bidirectional | `/D/C#` | J4.14 (Pin_14) |
| 7 | IO3 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 8 | IO4 | bidirectional | `/BUSY` | J4.16 (Pin_16) |
| 9 | IO5 | bidirectional | `/ePaper_on` | JP1.3 (B) |
| 10 | IO6 | bidirectional | `/INT1` | U10.6 (INT1) |
| 11 | IO7 | bidirectional | `/UP` | C11.2, SW4.2 (2) |
| 12 | IO8 | bidirectional | `/DOWN` | C14.2, SW7.2 (2) |
| 13 | IO9 | bidirectional | `/LEFT` | C12.2, SW5.2 (2) |
| 14 | IO10 | bidirectional | `/RIGHT` | C13.2, SW6.2 (2) |
| 15 | IO11 | bidirectional | `/B` | C23.2, SW9.2 (2) |
| 16 | IO12 | bidirectional | `/A` | C22.2, SW8.2 (2) |
| 17 | IO13 | bidirectional | `/RES#` | J4.15 (Pin_15) |
| 18 | IO14 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 19 | IO15 | bidirectional | `/SDA` | J2.3 (Pin_3), J4.11 (Pin_11), R10.2, U10.2 (SDA/SDI) |
| 20 | IO16 | bidirectional | `/SCL` | J2.4 (Pin_4), J4.12 (Pin_12), R7.2, U10.1 (SCL/SPC) |
| 21 | IO17 | bidirectional | `/IR_IN` | U1.1 (OUT) |
| 22 | IO18 | bidirectional | `/IR_OUT` | R1.1 |
| 23 | USB_D- | bidirectional | `/D-` | P1.A7 (D-) |
| 24 | USB_D+ | bidirectional | `/D+` | P1.A6 (D+) |
| 25 | IO21 | bidirectional | `/NEO` | R11.1 |
| 26 | IO26 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 27 | IO47 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 28 | IO33 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 29 | IO34 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 30 | IO48 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 31 | IO35 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 32 | IO36 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 33 | IO37 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 34 | IO38 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 35 | IO39 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 36 | IO40 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 37 | IO41 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 38 | IO42 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 39 | TXD0 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 40 | RXD0 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 41 | IO45 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 42 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 43 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 44 | IO46 | bidirectional (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 45 | EN | input | `/EN` | C7.2, R6.1, SW3.2 (2) |
| 46 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 47 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 48 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 49 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 50 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 51 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 52 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 53 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 54 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 55 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 56 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 57 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 58 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 59 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 60 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 61 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 62 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 63 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 64 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 65 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

### U10 — LIS2DH

- **Función:** Acelerómetro de 3 ejes LIS2DH en I²C.
- **Bloque:** ACCELEROMETER
- **Footprint:** `Package_LGA:LGA-14_2x2mm_P0.35mm_LayoutBorder3x4y` · **Símbolo:** `LIS2DH` · LCSC#: C155670

| Pin | Nombre del pin | Tipo eléctrico | Red | Conectado a |
|---|---|---|---|---|
| 1 | SCL/SPC | input | `/SCL` | J2.4 (Pin_4), J4.12 (Pin_12), R7.2, U4.20 (IO16) |
| 2 | SDA/SDI | bidirectional | `/SDA` | J2.3 (Pin_3), J4.11 (Pin_11), R10.2, U4.19 (IO15) |
| 3 | SDO | output (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 4 | ~{CS} | input (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 5 | INT2 | output (NC) | — (NC) | Sin conexión (marcado no-connect) |
| 6 | INT1 | output | `/INT1` | U4.10 (IO6) |
| 7 | Vdd_IO | power_in | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 8 | Vdd | power_in | `+3V3` | Red de alimentación `+3V3` (26 nodos más, ver §9) |
| 9 | GND | power_in | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 10 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 11 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 12 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 13 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |
| 14 | GND | passive | `GND` | Red de alimentación `GND` (91 nodos más, ver §9) |

## 9. Listado completo de redes (netlist)

Cada red con todos sus nodos (`REF.PIN`). Las redes `unconnected-(…)` de un solo pin están en la §10.

### `+3V3` (27 nodos)

- **C2** (10uF): C2.1
- **C3** (100nF): C3.1
- **C4** (100nF): C4.1
- **C5** (100nF): C5.1
- **C24** (2.2uF): C24.1
- **C25** (100nF): C25.1
- **C26** (100nF): C26.1
- **C27** (100nF): C27.1
- **C32** (0.1uF): C32.2
- **C37** (0.1uF): C37.1
- **D6** (WS2812E-1313): D6.1 (VDD)
- **D7** (WS2812E-1313): D7.1 (VDD)
- **D8** (WS2812E-1313): D8.1 (VDD)
- **D9** (WS2812E-1313): D9.1 (VDD)
- **D10** (WS2812E-1313): D10.1 (VDD)
- **D11** (WS2812E-1313): D11.1 (VDD)
- **J2** (Add_On): J2.1 (Pin_1)
- **JP1** (Jumper_3_Open): JP1.1 (A)
- **R6** (10K): R6.2
- **R7** (4.7K): R7.1
- **R9** (100R): R9.1
- **R10** (4.7K): R10.1
- **R12** (330R): R12.1
- **U2** (XC6220B331MR-G): U2.5 (VOUT)
- **U4** (ESP32-S3-MINI-1): U4.3 (3V3)
- **U10** (LIS2DH): U10.7 (Vdd_IO), U10.8 (Vdd)

### `+BATT` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| J1 (Battery) | 2 | Pin_2 | passive |
| Q1 (DMG3415U-7) | 3 | D | passive |

### `GND` (92 nodos)

- **C1** (10uF): C1.2
- **C2** (10uF): C2.2
- **C3** (100nF): C3.2
- **C4** (100nF): C4.2
- **C5** (100nF): C5.2
- **C6** (0.1uF): C6.1
- **C7** (0.1uF): C7.1
- **C8** (1uF): C8.1
- **C9** (1uF): C9.2
- **C11** (0.1uF): C11.1
- **C12** (0.1uF): C12.1
- **C13** (0.1uF): C13.1
- **C14** (0.1uF): C14.1
- **C15** (10uF): C15.2
- **C16** (1uF): C16.1
- **C17** (1uF): C17.1
- **C18** (1uF): C18.1
- **C19** (1uF): C19.1
- **C20** (1uF): C20.1
- **C21** (1uF): C21.1
- **C22** (0.1uF): C22.1
- **C23** (0.1uF): C23.1
- **C24** (2.2uF): C24.2
- **C25** (100nF): C25.2
- **C26** (100nF): C26.2
- **C27** (100nF): C27.2
- **C32** (0.1uF): C32.1
- **C37** (0.1uF): C37.2
- **D2** (MBR0530): D2.1 (K)
- **D6** (WS2812E-1313): D6.3 (VSS)
- **D7** (WS2812E-1313): D7.3 (VSS)
- **D8** (WS2812E-1313): D8.3 (VSS)
- **D9** (WS2812E-1313): D9.3 (VSS)
- **D10** (WS2812E-1313): D10.3 (VSS)
- **D11** (WS2812E-1313): D11.3 (VSS)
- **J1** (Battery): J1.1 (Pin_1)
- **J2** (Add_On): J2.2 (Pin_2)
- **J4** (e-paper): J4.8 (Pin_8), J4.17 (Pin_17), J4.MP (MountPin)
- **P1** (USB_C_Plug_USB2.0): P1.A1 (GND), P1.A12 (GND), P1.B1 (GND), P1.B12 (GND), P1.S1 (SHIELD)
- **Q3** (AO3402): Q3.3 (S)
- **R2** (100K): R2.2
- **R3** (5k1): R3.1
- **R4** (5k1): R4.1
- **R5** (2.2R): R5.1
- **R8** (10K): R8.1
- **R13** (10K): R13.1
- **SW2** (~): SW2.1 (1)
- **SW3** (~): SW3.1 (1)
- **SW4** (~): SW4.1 (1)
- **SW5** (~): SW5.1 (1)
- **SW6** (~): SW6.1 (1)
- **SW7** (~): SW7.1 (1)
- **SW8** (~): SW8.1 (1)
- **SW9** (~): SW9.1 (1)
- **U1** (TSOP34436): U1.2 (GND)
- **U2** (XC6220B331MR-G): U2.2 (GND)
- **U4** (ESP32-S3-MINI-1): U4.1 (GND), U4.2 (GND), U4.42 (GND), U4.43 (GND), U4.46 (GND), U4.47 (GND), U4.48 (GND), U4.49 (GND), U4.50 (GND), U4.51 (GND), U4.52 (GND), U4.53 (GND), U4.54 (GND), U4.55 (GND), U4.56 (GND), U4.57 (GND), U4.58 (GND), U4.59 (GND), U4.60 (GND), U4.61 (GND), U4.62 (GND), U4.63 (GND), U4.64 (GND), U4.65 (GND)
- **U10** (LIS2DH): U10.9 (GND), U10.10 (GND), U10.11 (GND), U10.12 (GND), U10.13 (GND), U10.14 (GND)

### `VBUS` (4 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| D1 (MBR120) | 2 | A | passive |
| F1 (0.75A) | 2 | — | passive |
| Q1 (DMG3415U-7) | 1 | G | input |
| R2 (100K) | 1 | — | passive |

### `/A` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C22 (0.1uF) | 2 | — | passive |
| SW8 (~) | 2 | 2 | passive |
| U4 (ESP32-S3-MINI-1) | 16 | IO12 | bidirectional |

### `/B` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C23 (0.1uF) | 2 | — | passive |
| SW9 (~) | 2 | 2 | passive |
| U4 (ESP32-S3-MINI-1) | 15 | IO11 | bidirectional |

### `/BOOT` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C6 (0.1uF) | 2 | — | passive |
| SW2 (~) | 2 | 2 | passive |
| U4 (ESP32-S3-MINI-1) | 4 | IO0 | bidirectional |

### `/BUSY` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| J4 (e-paper) | 16 | Pin_16 | passive |
| U4 (ESP32-S3-MINI-1) | 8 | IO4 | bidirectional |

### `/CS#` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| J4 (e-paper) | 13 | Pin_13 | passive |
| U4 (ESP32-S3-MINI-1) | 5 | IO1 | bidirectional |

### `/D+` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| P1 (USB_C_Plug_USB2.0) | A6 | D+ | bidirectional |
| U4 (ESP32-S3-MINI-1) | 24 | USB_D+ | bidirectional |

### `/D-` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| P1 (USB_C_Plug_USB2.0) | A7 | D- | bidirectional |
| U4 (ESP32-S3-MINI-1) | 23 | USB_D- | bidirectional |

### `/DOWN` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C14 (0.1uF) | 2 | — | passive |
| SW7 (~) | 2 | 2 | passive |
| U4 (ESP32-S3-MINI-1) | 12 | IO8 | bidirectional |

### `/D/C#` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| J4 (e-paper) | 14 | Pin_14 | passive |
| U4 (ESP32-S3-MINI-1) | 6 | IO2 | bidirectional |

### `/EN` (4 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C7 (0.1uF) | 2 | — | passive |
| R6 (10K) | 1 | — | passive |
| SW3 (~) | 2 | 2 | passive |
| U4 (ESP32-S3-MINI-1) | 45 | EN | input |

### `/GDR` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| J4 (e-paper) | 23 | Pin_23 | passive |
| Q2 (NX3008NBK) | 1 | G | input |
| R8 (10K) | 2 | — | passive |

### `/INT1` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| U4 (ESP32-S3-MINI-1) | 10 | IO6 | bidirectional |
| U10 (LIS2DH) | 6 | INT1 | output |

### `/IR_IN` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| U1 (TSOP34436) | 1 | OUT | output |
| U4 (ESP32-S3-MINI-1) | 21 | IO17 | bidirectional |

### `/IR_OUT` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| R1 (22R) | 1 | — | passive |
| U4 (ESP32-S3-MINI-1) | 22 | IO18 | bidirectional |

### `/LEFT` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C12 (0.1uF) | 2 | — | passive |
| SW5 (~) | 2 | 2 | passive |
| U4 (ESP32-S3-MINI-1) | 13 | IO9 | bidirectional |

### `/NEO` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| R11 (470R) | 1 | — | passive |
| U4 (ESP32-S3-MINI-1) | 25 | IO21 | bidirectional |

### `/RES#` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| J4 (e-paper) | 15 | Pin_15 | passive |
| U4 (ESP32-S3-MINI-1) | 17 | IO13 | bidirectional |

### `/RESE` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| J4 (e-paper) | 22 | Pin_22 | passive |
| Q2 (NX3008NBK) | 2 | S | passive |
| R5 (2.2R) | 2 | — | passive |

### `/RIGHT` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C13 (0.1uF) | 2 | — | passive |
| SW6 (~) | 2 | 2 | passive |
| U4 (ESP32-S3-MINI-1) | 14 | IO10 | bidirectional |

### `/SCL` (5 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| J2 (Add_On) | 4 | Pin_4 | passive |
| J4 (e-paper) | 12 | Pin_12 | passive |
| R7 (4.7K) | 2 | — | passive |
| U4 (ESP32-S3-MINI-1) | 20 | IO16 | bidirectional |
| U10 (LIS2DH) | 1 | SCL/SPC | input |

### `/SDA` (5 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| J2 (Add_On) | 3 | Pin_3 | passive |
| J4 (e-paper) | 11 | Pin_11 | passive |
| R10 (4.7K) | 2 | — | passive |
| U4 (ESP32-S3-MINI-1) | 19 | IO15 | bidirectional |
| U10 (LIS2DH) | 2 | SDA/SDI | bidirectional |

### `/TSCL` (1 nodo)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| J4 (e-paper) | 19 | Pin_19 | passive |

### `/TSDA` (1 nodo)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| J4 (e-paper) | 18 | Pin_18 | passive |

### `/UP` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C11 (0.1uF) | 2 | — | passive |
| SW4 (~) | 2 | 2 | passive |
| U4 (ESP32-S3-MINI-1) | 11 | IO7 | bidirectional |

### `/VCI` (6 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C15 (10uF) | 1 | — | passive |
| C16 (1uF) | 2 | — | passive |
| J4 (e-paper) | 9 | Pin_9 | passive |
| J4 (e-paper) | 10 | Pin_10 | passive |
| JP1 (Jumper_3_Open) | 2 | C | passive |
| L1 (47uH) | 2 | 2 | passive |

### `/VCOM` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C21 (1uF) | 2 | — | passive |
| J4 (e-paper) | 1 | Pin_1 | passive |

### `/VDD` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C17 (1uF) | 2 | — | passive |
| J4 (e-paper) | 7 | Pin_7 | passive |

### `/VGH` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C8 (1uF) | 2 | — | passive |
| D4 (MBR0530) | 1 | K | passive |
| J4 (e-paper) | 4 | Pin_4 | passive |

### `/VGL` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C9 (1uF) | 1 | — | passive |
| D3 (MBR0530) | 2 | A | passive |
| J4 (e-paper) | 2 | Pin_2 | passive |

### `/VHDR` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C19 (1uF) | 2 | — | passive |
| J4 (e-paper) | 20 | Pin_20 | passive |

### `/VSH` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C18 (1uF) | 2 | — | passive |
| J4 (e-paper) | 5 | Pin_5 | passive |

### `/VSL` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C20 (1uF) | 2 | — | passive |
| J4 (e-paper) | 3 | Pin_3 | passive |

### `/ePaper_on` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| JP1 (Jumper_3_Open) | 3 | B | passive |
| U4 (ESP32-S3-MINI-1) | 9 | IO5 | bidirectional |

### `Net-(D1-K)` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| D1 (MBR120) | 1 | K | passive |
| Q1 (DMG3415U-7) | 2 | S | passive |
| SW1 (ON) | 2 | B | passive |

### `Net-(D2-A)` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C10 (1uF) | 1 | — | passive |
| D2 (MBR0530) | 2 | A | passive |
| D3 (MBR0530) | 1 | K | passive |

### `Net-(D4-A)` (4 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C10 (1uF) | 2 | — | passive |
| D4 (MBR0530) | 2 | A | passive |
| L1 (47uH) | 1 | 1 | passive |
| Q2 (NX3008NBK) | 3 | D | passive |

### `Net-(D5-A)` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| D5 (IR_LED) | 2 | A | passive |
| R12 (330R) | 2 | — | passive |

### `Net-(D5-K)` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| D5 (IR_LED) | 1 | K | passive |
| Q3 (AO3402) | 1 | D | passive |

### `Net-(D6-DIN)` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| D6 (WS2812E-1313) | 4 | DIN | input |
| R11 (470R) | 2 | — | passive |

### `Net-(D6-DOUT)` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| D6 (WS2812E-1313) | 2 | DOUT | output |
| D7 (WS2812E-1313) | 4 | DIN | input |

### `Net-(D7-DOUT)` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| D7 (WS2812E-1313) | 2 | DOUT | output |
| D8 (WS2812E-1313) | 4 | DIN | input |

### `Net-(D8-DOUT)` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| D8 (WS2812E-1313) | 2 | DOUT | output |
| D9 (WS2812E-1313) | 4 | DIN | input |

### `Net-(D10-DIN)` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| D9 (WS2812E-1313) | 2 | DOUT | output |
| D10 (WS2812E-1313) | 4 | DIN | input |

### `Net-(D10-DOUT)` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| D10 (WS2812E-1313) | 2 | DOUT | output |
| D11 (WS2812E-1313) | 4 | DIN | input |

### `Net-(F1-Pad1)` (5 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| F1 (0.75A) | 1 | — | passive |
| P1 (USB_C_Plug_USB2.0) | A4 | VBUS | power_in |
| P1 (USB_C_Plug_USB2.0) | A9 | VBUS | passive |
| P1 (USB_C_Plug_USB2.0) | B4 | VBUS | passive |
| P1 (USB_C_Plug_USB2.0) | B9 | VBUS | passive |

### `Net-(P1-CC)` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| P1 (USB_C_Plug_USB2.0) | A5 | CC | bidirectional |
| R3 (5k1) | 2 | — | passive |

### `Net-(P1-VCONN)` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| P1 (USB_C_Plug_USB2.0) | B5 | VCONN | bidirectional |
| R4 (5k1) | 2 | — | passive |

### `Net-(Q3-G)` (3 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| Q3 (AO3402) | 2 | G | input |
| R1 (22R) | 2 | — | passive |
| R13 (10K) | 2 | — | passive |

### `Net-(SW1-A)` (4 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| C1 (10uF) | 1 | — | passive |
| SW1 (ON) | 3 | A | passive |
| U2 (XC6220B331MR-G) | 1 | VIN | power_in |
| U2 (XC6220B331MR-G) | 3 | EN | input |

### `Net-(U1-Vs)` (2 nodos)

| Componente | Pin | Nombre del pin | Tipo eléctrico |
|---|---|---|---|
| R9 (100R) | 2 | — | passive |
| U1 (TSOP34436) | 3 | Vs | power_in |

## 10. Pines sin conexión (no-connect)

| Componente | Pin | Nombre del pin | Nombre de red asignado por KiCad |
|---|---|---|---|
| D11 | 2 | DOUT | `unconnected-(D11-DOUT-Pad2)` |
| J2 | 5 | Pin_5 | `unconnected-(J2-Pin_5-Pad5)` |
| J2 | 6 | Pin_6 | `unconnected-(J2-Pin_6-Pad6)` |
| J4 | 6 | Pin_6 | `unconnected-(J4-Pin_6-Pad6)` |
| J4 | 21 | Pin_21 | `unconnected-(J4-Pin_21-Pad21)` |
| J4 | 24 | Pin_24 | `unconnected-(J4-Pin_24-Pad24)` |
| U2 | 4 | NC | `unconnected-(U2-NC-Pad4)` |
| U4 | 7 | IO3 | `unconnected-(U4-IO3-Pad7)` |
| U4 | 18 | IO14 | `unconnected-(U4-IO14-Pad18)` |
| U4 | 26 | IO26 | `unconnected-(U4-IO26-Pad26)` |
| U4 | 27 | IO47 | `unconnected-(U4-IO47-Pad27)` |
| U4 | 28 | IO33 | `unconnected-(U4-IO33-Pad28)` |
| U4 | 29 | IO34 | `unconnected-(U4-IO34-Pad29)` |
| U4 | 30 | IO48 | `unconnected-(U4-IO48-Pad30)` |
| U4 | 31 | IO35 | `unconnected-(U4-IO35-Pad31)` |
| U4 | 32 | IO36 | `unconnected-(U4-IO36-Pad32)` |
| U4 | 33 | IO37 | `unconnected-(U4-IO37-Pad33)` |
| U4 | 34 | IO38 | `unconnected-(U4-IO38-Pad34)` |
| U4 | 35 | IO39 | `unconnected-(U4-IO39-Pad35)` |
| U4 | 36 | IO40 | `unconnected-(U4-IO40-Pad36)` |
| U4 | 37 | IO41 | `unconnected-(U4-IO41-Pad37)` |
| U4 | 38 | IO42 | `unconnected-(U4-IO42-Pad38)` |
| U4 | 39 | TXD0 | `unconnected-(U4-TXD0-Pad39)` |
| U4 | 40 | RXD0 | `unconnected-(U4-RXD0-Pad40)` |
| U4 | 41 | IO45 | `unconnected-(U4-IO45-Pad41)` |
| U4 | 44 | IO46 | `unconnected-(U4-IO46-Pad44)` |
| U10 | 3 | SDO | `unconnected-(U10-SDO-Pad3)` |
| U10 | 4 | ~{CS} | `unconnected-(U10-~{CS}-Pad4)` |
| U10 | 5 | INT2 | `unconnected-(U10-INT2-Pad5)` |

## 11. Lista de materiales (BOM resumida)

| Ref | Valor | Footprint | LCSC / Fabricante | Bloque |
|---|---|---|---|---|
| C1 | 10uF | `Capacitor_SMD:C_0603_1608Metric` | C7393892 | POWER-SUPPLY-SELECTOR |
| C2 | 10uF | `Capacitor_SMD:C_0603_1608Metric` | C7393892 | POWER-SUPPLY-SELECTOR |
| C3 | 100nF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | NEOPIXEL |
| C4 | 100nF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | NEOPIXEL |
| C5 | 100nF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | NEOPIXEL |
| C6 | 0.1uF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | MCU |
| C7 | 0.1uF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | MCU |
| C8 | 1uF | `Capacitor_SMD:C_0603_1608Metric` | C5199872 | E-PAPER-SCREEN |
| C9 | 1uF | `Capacitor_SMD:C_0603_1608Metric` | C5199872 | E-PAPER-SCREEN |
| C10 | 1uF | `Capacitor_SMD:C_0603_1608Metric` | C5199872 | E-PAPER-SCREEN |
| C11 | 0.1uF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | BUTTONS |
| C12 | 0.1uF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | BUTTONS |
| C13 | 0.1uF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | BUTTONS |
| C14 | 0.1uF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | BUTTONS |
| C15 | 10uF | `Capacitor_SMD:C_0603_1608Metric` | C7393892 | E-PAPER-SCREEN |
| C16 | 1uF | `Capacitor_SMD:C_0603_1608Metric` | C5199872 | E-PAPER-SCREEN |
| C17 | 1uF | `Capacitor_SMD:C_0603_1608Metric` | C5199872 | E-PAPER-SCREEN |
| C18 | 1uF | `Capacitor_SMD:C_0603_1608Metric` | C5199872 | E-PAPER-SCREEN |
| C19 | 1uF | `Capacitor_SMD:C_0603_1608Metric` | C5199872 | E-PAPER-SCREEN |
| C20 | 1uF | `Capacitor_SMD:C_0603_1608Metric` | C5199872 | E-PAPER-SCREEN |
| C21 | 1uF | `Capacitor_SMD:C_0603_1608Metric` | C5199872 | E-PAPER-SCREEN |
| C22 | 0.1uF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | BUTTONS |
| C23 | 0.1uF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | BUTTONS |
| C24 | 2.2uF | `Capacitor_SMD:C_0603_1608Metric` | C23630 | INFRARED (RX) |
| C25 | 100nF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | NEOPIXEL |
| C26 | 100nF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | NEOPIXEL |
| C27 | 100nF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | NEOPIXEL |
| C32 | 0.1uF | `Capacitor_SMD:C_0402_1005Metric` | C2167824 | MCU |
| C37 | 0.1uF | `Capacitor_SMD:C_0603_1608Metric` | C30926 | ACCELEROMETER |
| D1 | MBR120 | `Diode_SMD:D_SOD-123F` | C896755 | POWER-SUPPLY-SELECTOR |
| D2 | MBR0530 | `Diode_SMD:D_SOD-123` | C82046 / MBR0530-TP | E-PAPER-SCREEN |
| D3 | MBR0530 | `Diode_SMD:D_SOD-123` | C82046 / MBR0530-TP | E-PAPER-SCREEN |
| D4 | MBR0530 | `Diode_SMD:D_SOD-123` | C82046 / MBR0530-TP | E-PAPER-SCREEN |
| D5 | IR_LED | `LED_THT:LED_D3.0mm_Horizontal_O1.27mm_Z10.0mm` | C7470718 | INFRARED (TX) |
| D6 | WS2812E-1313 | `FootprintsBUG:WS2812E-1313` | C5446700 | NEOPIXEL |
| D7 | WS2812E-1313 | `FootprintsBUG:WS2812E-1313` | C5446700 | NEOPIXEL |
| D8 | WS2812E-1313 | `FootprintsBUG:WS2812E-1313` | C5446700 | NEOPIXEL |
| D9 | WS2812E-1313 | `FootprintsBUG:WS2812E-1313` | C5446700 | NEOPIXEL |
| D10 | WS2812E-1313 | `FootprintsBUG:WS2812E-1313` | C5446700 | NEOPIXEL |
| D11 | WS2812E-1313 | `FootprintsBUG:WS2812E-1313` | C5446700 | NEOPIXEL |
| F1 | 0.75A | `Fuse:Fuse_0603_1608Metric` | C182438 | USB-C |
| J1 | Battery | `FootprintsBUG:BAT-TH_BH-AAA-A1AJ024` | C5290193 | POWER-SUPPLY-SELECTOR |
| J2 | Add_On | `Connector_PinSocket_2.54mm:PinSocket_2x03_P2.54mm_Vertical` | C5116527 | SAO |
| J4 | e-paper | `FootprintsBUG:FPC-Epaper` | C19273954 / 2-1734839-4 | E-PAPER-SCREEN |
| JP1 | Jumper_3_Open | `Jumper:SolderJumper-3_P1.3mm_Bridged12_Pad1.0x1.5mm` |  | E-PAPER-SCREEN |
| L1 | 47uH | `Inductor_SMD:L_Taiyo-Yuden_MD-4040` | C7588678 / CDRH2D18/LDNP-470NC | E-PAPER-SCREEN |
| P1 | USB_C_Plug_USB2.0 | `FootprintsBUG:C393939` | C393939 / TYPE-C-31-M-31 | USB-C |
| Q1 | DMG3415U-7 | `Package_TO_SOT_SMD:SOT-23` | C96616 | POWER-SUPPLY-SELECTOR |
| Q2 | NX3008NBK | `Package_TO_SOT_SMD:SOT-23` | C179399 / NX3008NBK,215 | E-PAPER-SCREEN |
| Q3 | AO3402 | `Package_TO_SOT_SMD:SOT-23` | C2874692 | INFRARED (TX) |
| R1 | 22R | `Resistor_SMD:R_0603_1608Metric` | C313710 | INFRARED (TX) |
| R2 | 100K | `Resistor_SMD:R_0603_1608Metric` | C25803 | POWER-SUPPLY-SELECTOR |
| R3 | 5k1 | `Resistor_SMD:R_0603_1608Metric` | C113390 / AC0603DR-075K1L | USB-C |
| R4 | 5k1 | `Resistor_SMD:R_0603_1608Metric` | C113390 / AC0603DR-075K1L | USB-C |
| R5 | 2.2R | `Resistor_SMD:R_0603_1608Metric` | C2086340 | E-PAPER-SCREEN |
| R6 | 10K | `Resistor_SMD:R_0603_1608Metric` | C2930027 | MCU |
| R7 | 4.7K | `Capacitor_SMD:C_0603_1608Metric` | C2907166 | ACCELEROMETER |
| R8 | 10K | `Resistor_SMD:R_0603_1608Metric` | C2930027 | E-PAPER-SCREEN |
| R9 | 100R | `Resistor_SMD:R_0603_1608Metric` | C122970 | INFRARED (RX) |
| R10 | 4.7K | `Capacitor_SMD:C_0603_1608Metric` | C2907166 | ACCELEROMETER |
| R11 | 470R | `Resistor_SMD:R_0603_1608Metric` | C23179 | NEOPIXEL |
| R12 | 330R | `Resistor_SMD:R_0603_1608Metric` | C705847 | INFRARED (TX) |
| R13 | 10K | `Resistor_SMD:R_0603_1608Metric` | C2930027 | INFRARED (TX) |
| SW1 | ON | `FootprintsBUG:MSK12C02` | C431540 | POWER-SUPPLY-SELECTOR |
| SW2 | ~ | `Button_Switch_SMD:SW_SPST_TL3342` | C318889 / TL3342F160QG | MCU |
| SW3 | ~ | `Button_Switch_SMD:SW_SPST_TL3342` | C318889 / TL3342F160QG | MCU |
| SW4 | ~ | `Button_Switch_SMD:SW_SPST_TL3342` | C318889 / TL3342F160QG | BUTTONS |
| SW5 | ~ | `Button_Switch_SMD:SW_SPST_TL3342` | C318889 / TL3342F160QG | BUTTONS |
| SW6 | ~ | `Button_Switch_SMD:SW_SPST_TL3342` | C318889 / TL3342F160QG | BUTTONS |
| SW7 | ~ | `Button_Switch_SMD:SW_SPST_TL3342` | C318889 / TL3342F160QG | BUTTONS |
| SW8 | ~ | `Button_Switch_SMD:SW_SPST_TL3342` | C318889 / TL3342F160QG | BUTTONS |
| SW9 | ~ | `Button_Switch_SMD:SW_SPST_TL3342` | C318889 / TL3342F160QG | BUTTONS |
| U1 | TSOP34436 | `OptoDevice:Vishay_MINICAST-3Pin` | C6561171 | INFRARED (RX) |
| U2 | XC6220B331MR-G | `Package_TO_SOT_SMD:SOT-23-5` | C86534 | POWER-SUPPLY-SELECTOR |
| U4 | ESP32-S3-MINI-1 | `RF_Module:ESP32-S2-MINI-1` | C2913206 | MCU |
| U10 | LIS2DH | `Package_LGA:LGA-14_2x2mm_P0.35mm_LayoutBorder3x4y` | C155670 | ACCELEROMETER |

---

## 12. Observaciones y puntos a verificar

Hallazgos que salen directamente de la netlist o del ERC. Son puntos a revisar en el diseño, no correcciones aplicadas.

| # | Severidad | Elemento | Observación |
|---|---|---|---|
| 1 | Media | U1, R9, C24 | `Net-(U1-Vs)` solo contiene R9.2 y U1.3: **no hay capacitor en el pin Vs del TSOP**. C24 (2.2 µF) está en `+3V3`, del otro lado de R9, así que el filtro RC de alimentación que recomienda Vishay (R en serie + C en Vs) no se forma. Verificar si C24 debía ir en `Net-(U1-Vs)`. |
| 2 | Media | U10.4 (~CS), U10.3 (SDO/SA0) | Ambos están marcados NC. En el LIS2DH, el modo I²C se selecciona con CS en alto y SA0 define la dirección I²C. Revisar en el datasheet si existen pull-ups internos; si no, conectar CS a `+3V3` y fijar SA0. |
| 3 | Media | `/SDA`, `/SCL` | El mismo par de líneas funciona como bus I²C (U10, J2) y como SPI de la e-paper (J4.11 SDI, J4.12 SCLK). Los pull-ups de 4.7 kΩ (R7, R10) limitan la velocidad de flanco del SPI, y los dispositivos I²C ven el tráfico SPI. Verificar con firmware y osciloscopio. |
| 4 | Baja | J4.18 `/TSDA`, J4.19 `/TSCL` | Etiquetas conectadas a un solo pin (ERC `isolated_pin_label`); en la práctica son pines sin conexión. |
| 5 | Baja | R7, R10 (4.7 kΩ) | Usan footprint `Capacitor_SMD:C_0603_1608Metric` en lugar de `Resistor_SMD:R_0603_1608Metric`. Los pads son compatibles, pero conviene corregirlo para la BOM y el ensamblaje. |
| 6 | Baja | D1 | Valor `MBR120` con footprint SOD-123F, pero el símbolo base es `MBR340` (descripción "40V 3A … DO-201AD"). La descripción no coincide con la pieza. |
| 7 | Baja | U4 | ESP32-S3-MINI-1 con footprint `RF_Module:ESP32-S2-MINI-1`. Verificar compatibilidad de pads y keep-out de antena. |
| 8 | Info | JP1 | Marcado DNP; el footprint `SolderJumper-3_…_Bridged12` viene puenteado 1-2, así que por defecto `/VCI` = `+3V3`. Puenteando 2-3, la e-paper se alimenta desde IO5 (`/ePaper_on`); revisar que la corriente del panel no exceda la capacidad del GPIO. |
| 9 | Info | `GND` / `VSS` | La etiqueta `VSS` (J4) y `GND` son la misma red (ERC `multiple_net_names`); KiCad usa `GND`. |
| 10 | Info | ERC | 269 violaciones: 209 `endpoint_off_grid`, 32 `lib_symbol_mismatch`, 10 `footprint_link_issues`, 9 `lib_symbol_issues`, 6 `power_pin_not_driven` (falta `PWR_FLAG` en VBUS, +BATT, VIN de U2 y Vs de U1), 2 `isolated_pin_label`, 1 `multiple_net_names`. Ninguna es un cortocircuito ni una red abierta entre componentes. |
| 11 | Info | D5 / R12 | Corriente del LED IR ≈ 6 mA (330 Ω a 3.3 V). Es poco para un transmisor IR (normalmente se usan decenas de mA o más), así que el alcance será corto. |
| 12 | Info | P1 / USB | No hay protección ESD en D+/D−/VBUS. El símbolo es de plug (solo A6/A7 para D+/D−); en el PCB el footprint `C393939` repite los pads A6/A7 (ambas orientaciones conectadas). En el PCB, el pad A8 también lleva `Net-(P1-VCONN)` y B8 lleva `GND`; verificar contra el datasheet del conector. |
| 13 | Info | D6–D11 | WS2812E-1313 alimentados a 3.3 V. Verificar en el datasheet el voltaje mínimo de VDD y el umbral VIH de DIN. |
| 14 | Info | Batería | No hay circuito de carga: Q1 + D1 solo seleccionan la fuente. El USB no recarga J1. |
| 15 | Info | Botones | Sin pull-ups externos (solo EN tiene R6). El firmware debe habilitar los pull-ups internos de IO0, IO7–IO12. |
