#!/usr/bin/env python3
"""
villa_logos.py — Pasa los logos de las villas (PNG a color del evento) al
arte de 1 bpp del badge.

Por villa hay una receta: qué recorte del original se usa, qué píxel cuenta
como tinta y el umbral. Cada tamaño se reduce por promedio de área (no vecino
más cercano): un píxel de salida es tinta si la fracción de tinta que cubre
llega al umbral. Sale un PNG gris con alfa (negro = tinta, transparente =
nada) en firmware/art/villas/<villa>_<lado>.png, que tools/img2bitmap.py lee
como cualquier otro sprite. Se puede retocar a mano después.

Los originales no están en el repositorio (pesan hasta 2.3 MB): se pasan con
--src (por omisión firmware/art/sprites/, donde los dejó el evento).

Solo usa la biblioteca estándar.

Uso:
  ./tools/villa_logos.py [--src DIR]               # regenera los PNG
  ./tools/villa_logos.py [--src DIR] --preview X.png  # además, hoja ×4
"""
import struct
import sys
import zlib
from pathlib import Path

from img2bitmap import ART_DIR, decode_png

OUT_DIR = ART_DIR / "villas"
SIZES = (96, 24)  # Grande (Luces, selector) y escudo (estampa, álbum)


def lum(r, g, b):
    return (r * 299 + g * 587 + b * 114) // 1000


def dark(r, g, b, a):
    return a if lum(r, g, b) < 128 else 0


def opaque(r, g, b, a):
    return a


def bright(r, g, b, a):
    return a if lum(r, g, b) >= 128 else 0


def neon(r, g, b, a):
    return a if g - max(r, b) > 60 else 0


def cat_green(r, g, b, a):
    """El verde del gato (0, 134, 94), no el del anillo (0, 115, 68)."""
    return a if g - r > 60 and b > 85 else 0


def dark_or_vivid(r, g, b, a):
    return a if lum(r, g, b) < 150 or max(r, g, b) - min(r, g, b) > 80 else 0


# Por villa (en el orden de card::TEAMS), una receta por lado: (original,
# recorte (x0, y0, x1, y1) en píxeles del original o None = todo, tinta,
# umbral 0..1). El recorte se ajusta luego a la caja de la tinta, así que
# puede ser holgado. A 24 px solo queda el símbolo, sin texto ni detalle.
HARDWARE = ("logo_hardware.png", (950, 1300, 3220, 2700),
            cat_green, 0.5)
RF = "logo_rf.png"
ROOKIE = ("logo_rookie.png", (310, 190, 965, 790), opaque, 0.5)
PAY = "logo_payments.png"
BB = "logo_bugbounty.png"
WOSEC = ("logo_wosec.png", (0, 0, 205, 241), opaque, 0.5)
APT = ("logo_apt.png", None, dark, 0.5)
OT = "logo_ot_Monocromo.png"
NH = "logo_nacionhacker_Monocromo.png"
LH = "logo_livehacking_Monocromo.png"
RECIPES = {
    "hardware": {96: HARDWARE, 24: HARDWARE},
    "rf": {96: (RF, (240, 45, 670, 665), dark_or_vivid, 0.5),
           24: (RF, (240, 45, 670, 290), dark_or_vivid, 0.4)},
    "rookie": {96: ROOKIE, 24: ROOKIE},
    # OT, Nación Hacker y Live Hacking salen de la versión monocroma. OT:
    # a 96 px la cabeza, a 24 px solo el casco y los goggles.
    "ot": {96: (OT, (360, 40, 910, 760), dark, 0.5),
           24: (OT, (360, 40, 910, 500), dark, 0.75)},
    "payments": {96: (PAY, (220, 90, 1430, 640), bright, 0.4),
                 24: (PAY, (250, 220, 480, 630), bright, 0.4)},
    # A 96 px, el contorno del neón; a 24 px solo se reconoce la versión
    # monocroma del evento. Sin la placa de texto.
    "bugbounty": {96: (BB, (170, 150, 1370, 800), neon, 0.3),
                  24: ("logo_bugbounty_monocromatic.png", (130, 170, 1370, 800),
                       dark, 0.5)},
    "wosec": {96: WOSEC, 24: WOSEC},
    "apt": {96: APT, 24: APT},
    # A 24 px, la "N" y la "H" de la orilla izquierda, una sobre otra.
    "nacionhacker": {96: (NH, None, bright, 0.5),
                     24: (NH, (60, 240, 385, 1150), bright, 0.5)},
    # A 24 px, solo la máscara.
    "livehacking": {96: (LH, None, dark, 0.5),
                    24: (LH, (290, 300, 880, 940), dark, 0.5)},
}


def ink_map(path, box, ink):
    """Tinta 0..255 del recorte, ajustado a la caja de lo que tiene tinta."""
    width, height, channels, lines = decode_png(path)
    x0, y0, x1, y1 = box or (0, 0, width, height)
    rows = []
    for line in lines[y0:y1]:
        px = line[x0 * channels:x1 * channels]
        if channels == 4:
            rows.append(bytes(ink(*px[i:i + 4]) for i in range(0, len(px), 4)))
        else:
            rows.append(bytes(ink(*px[i:i + 3], 255)
                              for i in range(0, len(px), 3)))
    on = [y for y, row in enumerate(rows) if any(v >= 128 for v in row)]
    cols = [x for x in range(len(rows[0]))
            if any(rows[y][x] >= 128 for y in on)]
    return [row[cols[0]:cols[-1] + 1] for row in rows[on[0]:on[-1] + 1]]


def reduce(src, side, threshold):
    """Cabe en side×side sin deformar; cada píxel = promedio del área."""
    h, w = len(src), len(src[0])
    scale = max(w, h) / side
    ow, oh = max(1, round(w / scale)), max(1, round(h / scale))
    total = [[0] * ow for _ in range(oh)]
    count = [[0] * ow for _ in range(oh)]
    xmap = [x * ow // w for x in range(w)]
    for y, row in enumerate(src):
        oy = y * oh // h
        t, c = total[oy], count[oy]
        for x, v in enumerate(row):
            t[xmap[x]] += v
            c[xmap[x]] += 1
    limit = threshold * 255
    return [[total[y][x] >= limit * count[y][x] for x in range(ow)]
            for y in range(oh)]


def write_png(path, bits, scale=1):
    """Gris + alfa: tinta negra opaca, lo demás blanco transparente."""
    raw = b""
    for row in bits:
        line = b"".join(b"\x00\xff" if v else b"\xff\x00"
                        for v in row for _ in range(scale))
        raw += (b"\x00" + line) * scale

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF))

    header = struct.pack(">IIBBBBB", len(bits[0]) * scale, len(bits) * scale,
                         8, 4, 0, 0, 0)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
                           chunk(b"IDAT", zlib.compress(raw, 9)) +
                           chunk(b"IEND", b""))


def sheet(logos, gap=8):
    """Una fila por villa con todos sus tamaños, sobre blanco."""
    width = gap + sum(side + gap for side in SIZES)
    rows = []
    for sizes in logos:
        height = max(len(b) for b in sizes if b)
        band = [[False] * width for _ in range(height)]
        x = gap
        for side, bits in zip(SIZES, sizes):
            for y, row in enumerate(bits or []):
                band[y][x:x + len(row)] = row
            x += side + gap
        rows += [[False] * width for _ in range(gap)] + band
    return rows


def main(argv):
    src = ART_DIR / "sprites"
    preview = None
    while argv:
        flag, value, argv = argv[0], argv[1], argv[2:]
        if flag == "--src":
            src = Path(value)
        elif flag == "--preview":
            preview = Path(value)
        else:
            print(__doc__, file=sys.stderr)
            return 2
    OUT_DIR.mkdir(exist_ok=True)
    logos = []
    cache = {}
    for villa, recipes in RECIPES.items():
        sizes = []
        for side in SIZES:
            if side not in recipes:
                sizes.append(None)
                continue
            name, box, ink, threshold = recipes[side]
            key = (name, box, ink)
            if key not in cache:
                cache[key] = ink_map(src / name, box, ink)
            bits = reduce(cache[key], side, threshold)
            write_png(OUT_DIR / f"{villa}_{side}.png", bits)
            sizes.append(bits)
            print(f"{villa}_{side}: {len(bits[0])}×{len(bits)}")
        logos.append(sizes)
    if preview:
        write_png(preview, sheet(logos), 3)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
