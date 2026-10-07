#!/usr/bin/env python3
"""
fontgen.py — Convierte fuentes bitmap en gfx::Font del firmware (F2.3).

Genera un .cpp con los glifos Latin-1 (U+0020–U+007E y U+00A0–U+00FF: acentos,
ñ, ¿ y ¡) en el formato de src/gfx/font.h: filas alineadas a byte, MSB primero,
1 = tinta. Solo usa la biblioteca estándar de Python.

Formatos de entrada:
  - PCF de X11 (.pcf/.pcf.gz): "misc-fixed", dominio público (xfonts-base).
  - PSF1/PSF2 de la consola de Linux (.psf/.psf.gz): Terminus Font, SIL OFL 1.1
    (console-setup-linux, /usr/share/consolefonts/Lat15-Terminus*). Las celdas
    se recortan a la tinta de cada glifo y la línea base sale de la 'H'.

Uso:
  ./tools/fontgen.py --all     # regenera todas las fuentes del firmware (FONTS)
  ./tools/fontgen.py <fuente> <NOMBRE> <salida.cpp> [origen]

Las fuentes generadas se guardan en el repositorio: compilar el firmware no
necesita Python ni las fuentes del sistema.
"""
import gzip
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FONTS_DIR = ROOT / "firmware/badge_bugcon_2026/src/gfx/fonts"
MISC = "/usr/share/fonts/X11/misc"
CONSOLE = "/usr/share/consolefonts"
MISC_ORIGIN = "X11 misc-fixed, dominio público"
TERMINUS_ORIGIN = (
    "derivada de Terminus Font (c) 2010 Dimitar Toshkov Zhekov, "
    "SIL Open Font License 1.1: ver LICENSE-OFL.txt"
)

# Fuentes del firmware: (archivo de origen, nombre en C, salida, origen).
# Los nombres son ancho x alto de la celda; B = negrita.
FONTS = [
    (f"{MISC}/5x8-ISO8859-1.pcf.gz", "FONT_5X8", "font_5x8.cpp", MISC_ORIGIN),
    (f"{MISC}/6x10-ISO8859-1.pcf.gz", "FONT_6X10", "font_6x10.cpp", MISC_ORIGIN),
    (f"{CONSOLE}/Lat15-Terminus12x6.psf.gz", "FONT_6X12", "font_6x12.cpp",
     TERMINUS_ORIGIN),
    (f"{CONSOLE}/Lat15-TerminusBold16.psf.gz", "FONT_8X16B", "font_8x16b.cpp",
     TERMINUS_ORIGIN),
    (f"{CONSOLE}/Lat15-TerminusBold20x10.psf.gz", "FONT_10X20B",
     "font_10x20b.cpp", TERMINUS_ORIGIN),
    (f"{CONSOLE}/Lat15-TerminusBold24x12.psf.gz", "FONT_12X24B",
     "font_12x24b.cpp", TERMINUS_ORIGIN),
    (f"{CONSOLE}/Lat15-TerminusBold28x14.psf.gz", "FONT_14X28B",
     "font_14x28b.cpp", TERMINUS_ORIGIN),
    (f"{CONSOLE}/Lat15-TerminusBold32x16.psf.gz", "FONT_16X32B",
     "font_16x32b.cpp", TERMINUS_ORIGIN),
]

# Tipos de tabla del formato PCF.
PCF_METRICS = 1 << 2
PCF_BITMAPS = 1 << 3
PCF_BDF_ENCODINGS = 1 << 5
PCF_BDF_ACCELERATORS = 1 << 8
PCF_ACCELERATORS = 1 << 1

# Bits del campo format de cada tabla.
PCF_GLYPH_PAD_MASK = 3
PCF_BYTE_MASK = 1 << 2  # Enteros big-endian
PCF_BIT_MASK = 1 << 3  # Bits MSB primero
PCF_SCAN_UNIT_MASK = 3 << 4
PCF_COMPRESSED_METRICS = 0x100

PSF1_MAGIC = b"\x36\x04"
PSF2_MAGIC = b"\x72\xb5\x4a\x86"

NO_GLYPH = 0xFFFF
CODEPOINTS = [*range(0x20, 0x7F), *range(0xA0, 0x100)]


class Glyph:
    """Bitmap recortado (filas de bytes) y métricas en el formato gfx::Glyph."""

    def __init__(self, rows, width, x_offset, y_offset, advance):
        self.rows = rows
        self.width = width
        self.x_offset = x_offset
        self.y_offset = y_offset  # De la línea base a la fila superior
        self.advance = advance


# --- PCF -----------------------------------------------------------------------
class Table:
    def __init__(self, data, offset):
        (self.format,) = struct.unpack_from("<I", data, offset)
        self.data = data
        self.pos = offset + 4
        self.endian = ">" if self.format & PCF_BYTE_MASK else "<"

    def read(self, fmt):
        values = struct.unpack_from(self.endian + fmt, self.data, self.pos)
        self.pos += struct.calcsize(self.endian + fmt)
        return values if len(values) > 1 else values[0]


def read_metrics(data, offset):
    t = Table(data, offset)
    metrics = []
    if t.format & PCF_COMPRESSED_METRICS:
        for _ in range(t.read("H")):
            lsb, rsb, width, ascent, descent = (
                v - 0x80 for v in struct.unpack_from("5B", data, t.pos)
            )
            t.pos += 5
            metrics.append((lsb, rsb, width, ascent, descent))
    else:
        for _ in range(t.read("I")):
            metrics.append(t.read("5h"))
            t.read("H")  # attributes
    return metrics


def read_bitmaps(data, offset, metrics):
    t = Table(data, offset)
    if not t.format & PCF_BIT_MASK or t.format & PCF_SCAN_UNIT_MASK:
        sys.exit("solo se soportan bitmaps MSB primero con unidad de 1 byte")
    pad = 1 << (t.format & PCF_GLYPH_PAD_MASK)
    count = t.read("I")
    offsets = [t.read("I") for _ in range(count)]
    t.read("4I")  # bitmapSizes
    base = t.pos
    glyphs = []
    for (lsb, rsb, _w, ascent, descent), start in zip(metrics, offsets):
        width, height = rsb - lsb, ascent + descent
        stride = ((width + 7) // 8 + pad - 1) // pad * pad
        rows = [
            data[base + start + r * stride : base + start + r * stride + (width + 7) // 8]
            for r in range(height)
        ]
        glyphs.append(rows)
    return glyphs


def read_encodings(data, offset):
    t = Table(data, offset)
    min2, max2, min1, max1, _default = t.read("5h")
    if min1 != 0 or max1 != 0:
        sys.exit("solo se soportan fuentes de un byte (ISO8859-1)")
    return {min2 + i: t.read("H") for i in range(max2 - min2 + 1)}


def read_ascent(data, tables):
    t = Table(data, tables.get(PCF_BDF_ACCELERATORS, tables[PCF_ACCELERATORS]))
    t.read("8B")  # banderas
    return t.read("2i")  # fontAscent, fontDescent


def load_pcf(data):
    """Devuelve ({punto de código: Glyph}, alto de línea, ascenso)."""
    (count,) = struct.unpack_from("<I", data, 4)
    tables = {}
    for i in range(count):
        kind, _fmt, _size, offset = struct.unpack_from("<4I", data, 8 + 16 * i)
        tables[kind] = offset
    metrics = read_metrics(data, tables[PCF_METRICS])
    bitmaps = read_bitmaps(data, tables[PCF_BITMAPS], metrics)
    encodings = read_encodings(data, tables[PCF_BDF_ENCODINGS])
    ascent, descent = read_ascent(data, tables)
    glyphs = {}
    for cp in CODEPOINTS:
        index = encodings.get(cp, NO_GLYPH)
        if index == NO_GLYPH:
            continue
        lsb, rsb, advance, g_ascent, _g_descent = metrics[index]
        glyphs[cp] = Glyph(bitmaps[index], rsb - lsb, lsb, -g_ascent, advance)
    return glyphs, ascent + descent, ascent


# --- PSF -----------------------------------------------------------------------
def psf_unicode_table(data, pos, count, wide):
    """Puntos de código de cada glifo (PSF1: u16; PSF2: UTF-8)."""
    mapping = {}
    for index in range(count):
        if wide:
            values = []
            while True:
                (v,) = struct.unpack_from("<H", data, pos)
                pos += 2
                if v == 0xFFFF:
                    break
                values.append(v)
            single = values[: values.index(0xFFFE)] if 0xFFFE in values else values
        else:
            end = data.index(b"\xff", pos)
            entry, pos = data[pos:end], end + 1
            single = [ord(c) for c in entry.split(b"\xfe")[0].decode("utf-8")]
        for cp in single:  # Lo que sigue a 0xFFFE/0xFE son secuencias: se ignoran
            mapping.setdefault(cp, index)
    return mapping


def ink_bounds(rows, width):
    """(izquierda, arriba, derecha, abajo) de la tinta, o None si no hay."""
    points = [
        (col, r)
        for r, row in enumerate(rows)
        for col in range(width)
        if row[col // 8] & (0x80 >> (col % 8))
    ]
    if not points:
        return None
    cols = [p[0] for p in points]
    lines = [p[1] for p in points]
    return min(cols), min(lines), max(cols), max(lines)


def crop(rows, left, top, right, bottom):
    out = []
    for row in rows[top : bottom + 1]:
        bits = int.from_bytes(row, "big")
        total = len(row) * 8
        packed = 0
        for col in range(left, right + 1):
            packed = (packed << 1) | ((bits >> (total - 1 - col)) & 1)
        width = right - left + 1
        nbytes = (width + 7) // 8
        out.append((packed << (nbytes * 8 - width)).to_bytes(nbytes, "big"))
    return out


def load_psf(data):
    """Devuelve ({punto de código: Glyph}, alto de línea, ascenso)."""
    if data[:2] == PSF1_MAGIC:
        mode, height = data[2], data[3]
        count, width, offset = (512 if mode & 1 else 256), 8, 4
        has_table, wide = mode & 6, True
    else:
        _magic, _ver, offset, flags, count, _size, height, width = struct.unpack_from(
            "<8I", data
        )
        has_table, wide = flags & 1, False
    if not has_table:
        sys.exit("la fuente PSF no tiene tabla Unicode")
    stride = (width + 7) // 8
    size = stride * height
    cells = [
        [data[offset + i * size + r * stride : offset + i * size + (r + 1) * stride]
         for r in range(height)]
        for i in range(count)
    ]
    mapping = psf_unicode_table(data, offset + count * size, count, wide)

    # Línea base: debajo de la última fila con tinta de la 'H'.
    baseline = ink_bounds(cells[mapping[ord("H")]], width)[3] + 1
    glyphs = {}
    for cp in CODEPOINTS:
        if cp not in mapping:
            continue
        rows = cells[mapping[cp]]
        bounds = ink_bounds(rows, width)
        if bounds is None:  # Espacio: solo avanza
            glyphs[cp] = Glyph([], 0, 0, 0, width)
            continue
        left, top, right, bottom = bounds
        glyphs[cp] = Glyph(
            crop(rows, left, top, right, bottom),
            right - left + 1,
            left,
            top - baseline,
            width,
        )
    return glyphs, height, baseline


# --- Salida ----------------------------------------------------------------------
def load(path):
    data = Path(path).read_bytes()
    if str(path).endswith(".gz"):
        data = gzip.decompress(data)
    if data[:4] == b"\x01fcp":
        return load_pcf(data)
    if data[:2] == PSF1_MAGIC or data[:4] == PSF2_MAGIC:
        return load_psf(data)
    sys.exit(f"{path}: no es una fuente PCF ni PSF")


def generate(src, name, out, origin):
    glyphs, line_height, ascent = load(src)
    blob, entries = [], []
    for cp in range(CODEPOINTS[0], CODEPOINTS[-1] + 1):
        glyph = glyphs.get(cp) if cp in CODEPOINTS else None
        if glyph is None:
            entries.append(f"    {{0, 0, 0, 0, 0, 0}}, // U+{cp:04X} sin glifo")
            continue
        # Un '\' al final de un comentario // continuaría en la línea siguiente.
        visible = chr(cp).isprintable() and not chr(cp).isspace() and cp != 0x5C
        label = f" {chr(cp)}" if visible and cp != 0xAD else ""
        entries.append(
            f"    {{{len(blob)}, {glyph.width}, {len(glyph.rows)}, "
            f"{glyph.x_offset}, {glyph.y_offset}, {glyph.advance}}}, "
            f"// U+{cp:04X}{label}"
        )
        for row in glyph.rows:
            blob.extend(row)
    if len(blob) > 0xFFFF:
        sys.exit(f"{name}: {len(blob)} B de bitmap no caben en Glyph::offset")

    lines = [f"0x{b:02X}," for b in blob]
    bitmap = "\n".join(
        "    " + " ".join(lines[i : i + 12]) for i in range(0, len(lines), 12)
    )
    Path(out).write_text(
        f"""/**
 * @file {Path(out).name}
 * @brief Fuente {name}: generada por tools/fontgen.py, no editar a mano.
 *
 * Origen: {Path(src).name} ({origin}).
 */
#include "../font.h"

namespace gfx {{
namespace {{

const uint8_t BITMAP[] = {{
{bitmap}
}};

// clang-format off
const Glyph GLYPHS[] = {{
{chr(10).join(entries)}
}};
// clang-format on

}} // namespace

const Font {name} = {{BITMAP, GLYPHS, 0x{CODEPOINTS[0]:02X}, 0x{CODEPOINTS[-1]:02X}, {line_height}, {ascent}}};

}} // namespace gfx
""",
        encoding="utf-8",
    )
    missing = [f"U+{cp:04X}" for cp in CODEPOINTS if cp not in glyphs]
    print(f"{Path(out).name}: {len(CODEPOINTS) - len(missing)} glifos, "
          f"{len(blob)} B de bitmap, alto {line_height} px, ascenso {ascent}"
          + (f", sin {' '.join(missing)}" if missing else ""))


def main():
    args = sys.argv[1:]
    if args == ["--all"]:
        for src, name, out, origin in FONTS:
            generate(src, name, FONTS_DIR / out, origin)
    elif len(args) in (3, 4):
        generate(args[0], args[1], args[2], args[3] if len(args) == 4 else "")
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
