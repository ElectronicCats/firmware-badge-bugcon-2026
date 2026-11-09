#!/usr/bin/env python3
"""
img2bitmap.py — Convierte el arte de 1 bpp del badge en código C++.

Las fuentes están en firmware/art/ y se pueden dibujar de dos formas:
  - Texto (.txt), una fila por línea: '#' = tinta, '+' = papel (blanco opaco,
    tapa lo que hay debajo), cualquier otro carácter = transparente.
  - PNG (.png) de 8 bits en gris, gris + alfa, RGB o RGBA, sin entrelazar
    (lo que exporta GIMP, Krita o Inkscape): oscuro (< 128) = tinta, claro =
    papel y alfa < 128 = transparente.

Genera src/ui/icons.cpp con dos tipos de arte:
  - Iconos (theme::Icon) de 16×16, una fila por uint16_t en binario para que
    el dibujo se lea en el código (el papel no cuenta).
  - Sprites (theme::Sprite): tinta y, si hay, máscara de papel en el formato
    de gfx::Framebuffer::drawBitmap (filas alineadas a byte, MSB primero,
    1 = pintar). Un sprite puede salir girado 90° de la misma fuente.

Solo usa la biblioteca estándar de Python. El .cpp generado se guarda en el
repositorio: compilar el firmware no necesita Python.

Uso:
  ./tools/img2bitmap.py --all     # regenera src/ui/icons.cpp (ART)
  ./tools/img2bitmap.py --check   # falla si icons.cpp no está al día
  ./tools/img2bitmap.py <imagen> <NOMBRE>  # imprime un sprite suelto
"""
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ART_DIR = ROOT / "firmware/art"
OUTPUT = ROOT / "firmware/badge_bugcon_2026/src/ui/icons.cpp"
ICON_SIZE = 16

INK, PAPER, CLEAR = "#", "+", "."

# Arte del firmware: (fuente en ART_DIR, nombre en C, tipo, giro): giro None,
# "ccw" (90° a la izquierda: lo de arriba queda a la izquierda) o "cw".
ART = [
    ("icons/card.txt", "ICON_CARD", "icon", None),
    ("icons/album.txt", "ICON_ALBUM", "icon", None),
    ("icons/ir.txt", "ICON_IR", "icon", None),
    ("icons/games.txt", "ICON_GAMES", "icon", None),
    ("icons/tools.txt", "ICON_TOOLS", "icon", None),
    ("icons/challenges.txt", "ICON_CHALLENGES", "icon", None),
    ("icons/settings.txt", "ICON_SETTINGS", "icon", None),
    ("icons/agenda.txt", "ICON_AGENDA", "icon", None),
    ("icons/about.txt", "ICON_ABOUT", "icon", None),
    ("icons/trophy.txt", "ICON_TROPHY", "icon", None),
    ("icons/envelope.txt", "ICON_ENVELOPE", "icon", None),
    ("sprites/ball.txt", "SPRITE_BALL", "sprite", None),
    ("sprites/ball_far.txt", "SPRITE_BALL_FAR", "sprite", None),
    ("sprites/keeper.txt", "SPRITE_KEEPER", "sprite", None),
    ("sprites/keeper.txt", "SPRITE_KEEPER_DIVE_LEFT", "sprite", "ccw"),
    ("sprites/keeper.txt", "SPRITE_KEEPER_DIVE_RIGHT", "sprite", "cw"),
    ("sprites/pitch.txt", "SPRITE_PITCH", "sprite", None),
    ("sprites/doll.txt", "SPRITE_DOLL", "sprite", None),
    ("sprites/doll_cpu.txt", "SPRITE_DOLL_CPU", "sprite", None),
    ("sprites/logo.png", "SPRITE_LOGO", "sprite", None),
] + [
    # Logos de las villas, de tools/villa_logos.py.
    (f"villas/{villa}_{side}.png", f"SPRITE_VILLA_{villa.upper()}_{side}",
     "sprite", None)
    for villa, side in [
        ("hardware", 96), ("hardware", 24), ("rf", 96), ("rf", 24),
        ("rookie", 96), ("rookie", 24), ("ot", 96), ("ot", 24),
        ("payments", 96), ("payments", 24), ("bugbounty", 96),
        ("bugbounty", 24), ("wosec", 96), ("wosec", 24), ("apt", 96),
        ("apt", 24), ("nacionhacker", 96), ("nacionhacker", 24),
        ("livehacking", 96), ("livehacking", 24)]
]


def read_txt(path):
    lines = path.read_text(encoding="utf-8").rstrip("\n").split("\n")
    width = max(len(line) for line in lines)
    return [
        [c if c in (INK, PAPER) else CLEAR for c in line.ljust(width)]
        for line in lines
    ]


def decode_png(path):
    """(ancho, alto, canales, filas): cada fila son los bytes sin filtro."""
    data = Path(path).read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: no es un PNG")
    pos, idat, header = 8, b"", None
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", chunk)
        elif kind == b"IDAT":
            idat += chunk
    width, height, depth, color, _, _, interlace = header
    channels = {0: 1, 4: 2, 2: 3, 6: 4}.get(color)
    if depth != 8 or channels is None or interlace:
        raise ValueError(
            f"{path}: exporta en gris, RGB o RGBA de 8 bits sin entrelazar")
    raw = zlib.decompress(idat)
    stride = width * channels
    # Up suma byte a byte sin acarreo: en un entero largo, rápido aun en los
    # logos de 4 000 px.
    low = int.from_bytes(b"\x7f" * stride, "big")
    high = int.from_bytes(b"\x80" * stride, "big")
    lines, prev = [], bytes(stride)
    for y in range(height):
        start = y * (stride + 1)
        kind, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        if kind == 0:
            prev = bytes(line)
            lines.append(prev)
            continue
        if kind == 2:
            a, b = int.from_bytes(line, "big"), int.from_bytes(prev, "big")
            prev = (((a & low) + (b & low)) ^ ((a ^ b) & high)).to_bytes(
                stride, "big")
            lines.append(prev)
            continue
        for i in range(stride):
            left = line[i - channels] if i >= channels else 0
            up = prev[i]
            corner = prev[i - channels] if i >= channels else 0
            if kind == 1:
                line[i] = (line[i] + left) & 0xFF
            elif kind == 3:
                line[i] = (line[i] + (left + up) // 2) & 0xFF
            elif kind == 4:
                p = left + up - corner
                pa, pb, pc = abs(p - left), abs(p - up), abs(p - corner)
                pred = left if pa <= pb and pa <= pc else (
                    up if pb <= pc else corner)
                line[i] = (line[i] + pred) & 0xFF
        prev = bytes(line)
        lines.append(prev)
    return width, height, channels, lines


def read_png(path):
    width, _, channels, lines = decode_png(path)
    rows = []
    for line in lines:
        row = []
        for x in range(width):
            px = line[x * channels:(x + 1) * channels]
            alpha = px[-1] if channels in (2, 4) else 255
            gray = px[0] if channels <= 2 else (
                px[0] * 299 + px[1] * 587 + px[2] * 114) // 1000
            row.append(CLEAR if alpha < 128 else INK if gray < 128 else PAPER)
        rows.append(row)
    return rows


def read_image(path):
    return read_png(path) if path.suffix.lower() == ".png" else read_txt(path)


def rotate(rows, turn):
    """Gira 90°: "ccw" lleva la fila de arriba a la izquierda, "cw" a la
    derecha."""
    if turn == "ccw":
        return [list(col) for col in zip(*rows)][::-1]
    if turn == "cw":
        return [list(col) for col in zip(*rows[::-1])]
    return rows


def pack(rows, value):
    """Filas alineadas a byte, MSB primero, 1 donde el píxel es `value`."""
    out = bytearray()
    for row in rows:
        for x in range(0, len(row), 8):
            byte = 0
            for bit, c in enumerate(row[x:x + 8]):
                byte |= (c == value) << (7 - bit)
            out.append(byte)
    return bytes(out)


def c_bytes(data, per_line):
    """Una fila del dibujo por línea."""
    return "\n".join(
        "    " + ", ".join(f"0x{b:02X}" for b in data[i:i + per_line]) + ","
        for i in range(0, len(data), per_line))


def icon_code(name, rows):
    if len(rows) != ICON_SIZE or len(rows[0]) != ICON_SIZE:
        raise ValueError(f"{name}: un icono mide {ICON_SIZE}×{ICON_SIZE}")
    body = "\n".join("    0b" + "".join("1" if c == INK else "0" for c in row)
                     + "," for row in rows)
    return f"const Icon {name} = {{{{\n{body}\n}}}};\n"


def sprite_code(name, rows):
    width, height = len(rows[0]), len(rows)
    per_line = (width + 7) // 8
    ink = pack(rows, INK)
    has_paper = any(PAPER in row for row in rows)
    code = f"const uint8_t {name}_INK[] = {{\n{c_bytes(ink, per_line)}\n}};\n"
    paper = "nullptr"
    if has_paper:
        code += (f"const uint8_t {name}_PAPER[] = {{\n"
                 f"{c_bytes(pack(rows, PAPER), per_line)}\n}};\n")
        paper = f"{name}_PAPER"
    code += f"const Sprite {name} = {{{width}, {height}, {name}_INK, {paper}}};\n"
    return code


def generate():
    parts = [
        "/**\n"
        " * @file icons.cpp\n"
        " * @brief Arte del tema: iconos de 16×16 y sprites de 1 bpp.\n"
        " *\n"
        " * GENERADO por tools/img2bitmap.py desde firmware/art/: no editar a\n"
        " * mano. Se cambia el dibujo de la fuente y se corre\n"
        " * `./tools/img2bitmap.py --all`.\n"
        " */\n"
        '#include "theme.h"\n\n'
        "namespace theme {\n"
        "\n"
        "// clang-format off\n"
    ]
    for source, name, kind, turn in ART:
        rows = rotate(read_image(ART_DIR / source), turn)
        note = f"// {source}" + (f" (girado {turn})" if turn else "")
        code = icon_code(name, rows) if kind == "icon" else sprite_code(
            name, rows)
        parts.append(f"\n{note}\n{code}")
    parts.append("\n// clang-format on\n\n} // namespace theme\n")
    return "".join(parts)


def main(argv):
    if argv == ["--all"]:
        OUTPUT.write_text(generate(), encoding="utf-8")
        print(f"{OUTPUT.relative_to(ROOT)}: {len(ART)} piezas")
    elif argv == ["--check"]:
        if OUTPUT.read_text(encoding="utf-8") != generate():
            print(f"{OUTPUT.relative_to(ROOT)} no está al día: corre "
                  "./tools/img2bitmap.py --all", file=sys.stderr)
            return 1
    elif len(argv) == 2:
        print(sprite_code(argv[1], read_image(Path(argv[0]))), end="")
    else:
        print(__doc__, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
