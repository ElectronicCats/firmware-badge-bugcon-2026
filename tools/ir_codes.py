#!/usr/bin/env python3
"""
ir_codes.py — Base de códigos de apagado de TV del badge (TV-Gone).

La base es propia: una lista de (marca, protocolo, datos) con los
valores públicos de cada fabricante, sin copiar tablas de otros proyectos. Los
protocolos se codifican aquí, en la PC, y el firmware recibe solo los tiempos
listos para el RMT de ir_transmitter (marca, espacio, …, en µs, empezando y
terminando con marca) y la portadora de cada código. Así TV-Gone no depende
de bibliotecas (IRremoteESP8266 no hizo falta); los codificadores del control
remoto (services/ir_protocol, encode()) usan los mismos tiempos y
tools/test_ir_codes.py revisa que coincidan.

Formato de CODES:
  - marca: texto corto para la pantalla (ASCII).
  - protocolo: llave de PROTOCOLS (portadora, bits y forma de la trama).
  - datos: los bits en el orden en que salen, el primero en el bit más alto
    (la notación "0x20DF10EF" de LG en NEC, incluidos los bytes invertidos).
    Excepciones: rc5 = 11 bits (dirección 5 + comando 6; la consola pone los
    bits de inicio y el toggle en 0), rc6 = 16 bits (dirección 8 + comando 8,
    modo 0, toggle 0), sharp = la primera trama de 15 bits (la segunda,
    invertida, la arma el script).
  - regiones: dónde se venden esas TVs, A = América, E = Europa (la app
    tvgone envía solo los de la región elegida). Es lo que se sabe de
    cada marca, sin medir: se corrige al probar con TVs reales.
  El orden de la lista es el de envío, por probabilidad de éxito: lo
  que más se vende en México primero (el evento es ahí y el usuario apunta
  mejor al principio); a venta parecida, los códigos ya probados antes que los
  VERIFICAR; al final los de una sola región. Se reordena con lo medido.
  Se usan los códigos de encendido/apagado (toggle) más conocidos de cada
  marca; los marcados VERIFICAR no se han probado con una TV.

Repeticiones: cada código sale como una pulsación corta del control,
la trama y REPEATS repeticiones de su protocolo con su periodo: la TV las toma
como el mismo botón sostenido (el toggle de RC5/RC6 no cambia, NEC manda su
código de repetición), así una trama perdida a distancia no deja la TV
prendida y tampoco la apaga y la vuelve a prender. En NEC la repetición no es
la trama completa: no da otra oportunidad si se pierde la primera.

Genera firmware/badge_bugcon_2026/src/services/ir_codes.cpp. Solo usa la
biblioteca estándar; el .cpp generado se guarda en el repositorio.

Uso:
  ./tools/ir_codes.py --all     # regenera ir_codes.cpp
  ./tools/ir_codes.py --check   # falla si ir_codes.cpp no está al día
  ./tools/ir_codes.py           # lista los códigos con su duración
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "firmware/badge_bugcon_2026/src/services/ir_codes.cpp"
FRAME_GAP_US = 10000  # cfg::ir::FRAME_GAP_US: el RX parte las tramas aquí

CODES = [
    ("Samsung", "samsung32", 0xE0E040BF, "AE"),
    ("LG/Vizio", "nec", 0x20DF10EF, "AE"),
    ("Roku TV", "nec", 0x57E3E817, "A"),  # TCL, Hisense, Sharp, Onn con Roku
    ("Sony", "sirc12", 0xA90, "AE"),
    ("Hisense", "nec", 0x00FDB04F, "AE"),  # VIDAA. VERIFICAR
    ("Toshiba", "nec", 0x02FD48B7, "AE"),
    ("Panasonic", "kaseikyo", 0x40040100BCBD, "AE"),
    ("Philips", "rc6", 0x000C, "AE"),
    ("Sharp", "sharp", 0x41A2, "AE"),  # VERIFICAR
    ("RCA", "rca", 0xF540AB, "A"),  # 56 kHz. VERIFICAR
    ("Philips RC5", "rc5", 0x00C, "E"),  # Modelos viejos, sobre todo Europa
]
REGIONS = {"A": 1, "E": 2}  # ir_codes::AMERICA, ir_codes::EUROPE
# Repeticiones tras la trama de cada código: 2 = una pulsación de
# ~0.3 s. VERIFICAR con TVs reales: más alarga la secuencia (≤ 70 s).
REPEATS = 2
MAX_SILENCE_US = 0xFFFF  # Los tiempos son uint16_t: el periodo se recorta


def pulse_distance(data, bits, header, mark, zero, one):
    out = list(header)
    for i in reversed(range(bits)):
        out += [mark, one if data >> i & 1 else zero]
    return out + [mark]


def sony(data, bits):
    out = [2400, 600]
    for i in reversed(range(bits)):
        out += [1200 if data >> i & 1 else 600, 600]
    return out[:-1]


def biphase(halves, t):
    """(nivel, medios bits) → tiempos que empiezan y terminan con marca."""
    out, level = [], 1
    for on, n in halves:
        if out and on == level:
            out[-1] += n
        elif out or on:
            out.append(n)
            level = on
    if level == 0:
        out.pop()
    return [round(n * t) for n in out]


def rc5(data):
    bits = [1, 1, 0] + [data >> i & 1 for i in reversed(range(11))]
    halves = []
    for b in bits:  # 1 = espacio y marca; 0 = marca y espacio
        halves += [(0, 1), (1, 1)] if b else [(1, 1), (0, 1)]
    return biphase(halves, 889)


def rc6(data):
    def bit(b, n=1):  # 1 = marca y espacio; 0 = espacio y marca
        return [(1, n), (0, n)] if b else [(0, n), (1, n)]
    halves = [(1, 6), (0, 2)] + bit(1) + bit(0) * 3 + bit(0, 2)
    for i in reversed(range(16)):
        halves += bit(data >> i & 1)
    return biphase(halves, 444.44)


def complement_ok(data, field_bits, fields):
    """Cada par (campo, campo invertido), del bit más alto al más bajo."""
    mask = (1 << field_bits) - 1
    values = [data >> (field_bits * i) & mask for i in range(fields * 2)]
    return all(values[i] == values[i + 1] ^ mask
               for i in range(0, len(values), 2))


def nec_ok(data):  # El comando y su inverso (la dirección puede ser de 16)
    return (data & 0xFF) == (data >> 8 & 0xFF) ^ 0xFF


def kaseikyo_ok(data):  # Último byte = XOR de los tres anteriores
    b = data.to_bytes(6, "big")
    return b[5] == b[2] ^ b[3] ^ b[4]


def same(frames):
    """La repetición es la pulsación otra vez (trama completa, mismo toggle)."""
    return lambda d: (frames(d), frames(d))


# protocolo: (portadora Hz, bits de datos,
#             tramas(datos) -> ([tramas de la pulsación], [tramas por
#             repetición]), periodo entre inicios de trama o None, silencio
#             entre tramas, validación de los datos)
NEC = (9000, 4500), 560, 560, 1690
NEC_REPEAT = [9000, 2250, 560]
PROTOCOLS = {
    "nec": (38000, 32,
            lambda d: ([pulse_distance(d, 32, *NEC)], [NEC_REPEAT]), 108000,
            0, nec_ok),
    "samsung32": (38000, 32,
                  same(lambda d: [pulse_distance(d, 32, (4500, 4500), 560,
                                                 560, 1690)]), 108000, 0,
                  nec_ok),
    # Sony pide tres tramas por pulsación; cada repetición es una más.
    "sirc12": (40000, 12, lambda d: ([sony(d, 12)] * 3, [sony(d, 12)]), 45000,
               0, None),
    "kaseikyo": (37000, 48,
                 same(lambda d: [pulse_distance(d, 48, (3456, 1728), 432, 432,
                                                1296)]), 130000, 0,
                 kaseikyo_ok),
    "rc5": (36000, 11, same(lambda d: [rc5(d)]), 113778, 0, None),
    "rc6": (36000, 16, same(lambda d: [rc6(d)]), 107000, 0, None),
    "sharp": (38000, 15,
              same(lambda d: [pulse_distance(x, 15, (), 320, 680, 1680)
                              for x in (d, d ^ 0x3FF)]), None, 40000, None),
    "rca": (56000, 24,
            same(lambda d: [pulse_distance(d, 24, (4000, 4000), 500, 1000,
                                           2000)]), 64000, 0,  # VERIFICAR
            lambda d: complement_ok(d, 12, 1)),
}


def encode(protocol, data):
    """Tiempos de un código: tramas unidas por su silencio, sin el final."""
    _, bits, frames, period, gap, check = PROTOCOLS[protocol]
    if data >> bits or (check and not check(data)):
        raise ValueError(f"{protocol} 0x{data:X}: datos no válidos")
    press, repeat = frames(data)
    out = []
    for frame in press + repeat * REPEATS:
        if out:
            # ponytail: silencio recortado a 65.5 ms (uint16_t); NEC, RC5,
            # RC6 y Kaseikyo repiten un poco antes que su periodo, que la TV
            # toma igual como botón sostenido. Si con TVs reales no: partir el
            # silencio con una marca de 0 µs (ir_transmitter no la emite;
            # irtv y test_ir_codes tendrían que saltarla).
            out.append(min(period - sum(previous) if period else gap,
                           MAX_SILENCE_US))
        out += frame
        previous = frame
    return out


def hex_data(protocol, data):
    return f"0x{data:0{(PROTOCOLS[protocol][1] + 3) // 4}X}"


def region_mask(regions):
    return sum(REGIONS[r] for r in set(regions))


def generate():
    lines = [
        "/**\n"
        " * @file ir_codes.cpp\n"
        " * @brief Base de códigos de apagado de TV.\n"
        " *\n"
        " * GENERADO por tools/ir_codes.py: no editar a mano. Se cambia la\n"
        " * lista CODES del script y se corre `./tools/ir_codes.py --all`.\n"
        " */\n"
        '#include "ir_codes.h"\n\n'
        "namespace ir_codes {\n"
        "namespace {\n\n"
        "// clang-format off\n"
    ]
    entries = []
    for i, (brand, protocol, data, regions) in enumerate(CODES):
        durations = encode(protocol, data)
        lines.append(f"\n// {brand}: {protocol} {hex_data(protocol, data)}\n"
                     f"const uint16_t CODE_{i}[] = {{\n")
        for j in range(0, len(durations), 12):
            row = ", ".join(str(d) for d in durations[j:j + 12])
            lines.append(f"    {row},\n")
        lines.append("};\n")
        entries.append(f'    {{"{brand}", "{protocol}", '
                       f"{PROTOCOLS[protocol][0]}, CODE_{i}, "
                       f"{len(durations)}, {region_mask(regions)}}},\n")
    lines.append("\n// clang-format on\n\n} // namespace\n\n"
                 "const Code CODES[] = {\n")
    lines += entries
    lines.append("};\n"
                 "const size_t COUNT = sizeof(CODES) / sizeof(CODES[0]);\n\n"
                 "} // namespace ir_codes\n")
    return "".join(lines)


def main(argv):
    if argv == ["--all"]:
        OUTPUT.write_text(generate(), encoding="utf-8")
        print(f"{OUTPUT.relative_to(ROOT)}: {len(CODES)} códigos")
    elif argv == ["--check"]:
        if OUTPUT.read_text(encoding="utf-8") != generate():
            print(f"{OUTPUT.relative_to(ROOT)} no está al día: corre "
                  "./tools/ir_codes.py --all", file=sys.stderr)
            return 1
    elif not argv:
        total = 0
        for i, (brand, protocol, data, regions) in enumerate(CODES):
            d = encode(protocol, data)
            total += sum(d)
            print(f"{i:2} {brand:12} {protocol:10} {hex_data(protocol, data)} "
                  f"{PROTOCOLS[protocol][0] // 1000} kHz {regions:2} "
                  f"n={len(d)} {sum(d) / 1000:.1f} ms")
        print(f"total {total / 1000:.1f} ms en el aire")
    else:
        print(__doc__, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
