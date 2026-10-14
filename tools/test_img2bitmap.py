#!/usr/bin/env python3
"""
test_img2bitmap.py — Pruebas en la PC de tools/img2bitmap.py (F7.6): que
src/ui/icons.cpp esté al día con firmware/art/, el lector de PNG (gris de
ui_shot.py y RGBA con transparencia), el empaquetado y el giro.

Uso (solo biblioteca estándar):
  python3 -m unittest tools/test_img2bitmap.py -v
"""
import os
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import img2bitmap as m  # noqa: E402


def write_rgba(path, rows):
    """PNG RGBA de 8 bits con el filtro Sub en cada fila (como GIMP)."""
    raw = b""
    for row in rows:
        line = bytes(c for px in row for c in px)
        sub = bytes((line[i] - (line[i - 4] if i >= 4 else 0)) & 0xFF
                    for i in range(len(line)))
        raw += b"\x01" + sub

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF))

    header = struct.pack(">IIBBBBB", len(rows[0]), len(rows), 8, 6, 0, 0, 0)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
                           chunk(b"IDAT", zlib.compress(raw)) +
                           chunk(b"IEND", b""))


class Img2BitmapTest(unittest.TestCase):

    def test_generated_file_is_current(self):
        self.assertEqual(m.OUTPUT.read_text(encoding="utf-8"), m.generate(),
                         "corre ./tools/img2bitmap.py --all")

    def test_icons_are_16x16(self):
        for source, name, kind, turn in m.ART:
            rows = m.rotate(m.read_image(m.ART_DIR / source), turn)
            if kind == "icon":
                self.assertEqual((len(rows), len(rows[0])), (16, 16), name)

    def test_gray_png_from_ui_shot(self):
        ink = [[1, 0, 0, 1, 1, 0, 0, 0, 1], [0, 1, 1, 0, 0, 1, 1, 1, 0]]
        from ui_shot import write_png  # Necesita pyserial (~/Bugcon)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "a.png"
            write_png(path, 9, 2, ink, 1)
            rows = m.read_image(path)
        self.assertEqual(rows, [["#" if v else "+" for v in r] for r in ink])
        self.assertEqual(m.pack(rows, "#"), bytes([0x98, 0x80, 0x67, 0x00]))

    def test_rgba_png_with_transparency(self):
        black, white, clear = (0, 0, 0, 255), (250, 250, 250, 255), (0, 0, 0, 0)
        red = (200, 0, 0, 255)  # Luminancia 59: oscuro = tinta
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "b.png"
            write_rgba(path, [[black, white, clear], [clear, red, white]])
            rows = m.read_image(path)
        self.assertEqual(rows, [["#", "+", "."], [".", "#", "+"]])

    def test_rotate(self):
        rows = [list("#+"), list("..")]  # Arriba: tinta y papel
        self.assertEqual(m.rotate(rows, "ccw"), [list("+."), list("#.")])
        self.assertEqual(m.rotate(rows, "cw"), [list(".#"), list(".+")])
        self.assertEqual(m.rotate(rows, None), rows)

    def test_sprite_code(self):
        code = m.sprite_code("X", [list("#+.")])
        self.assertIn("const uint8_t X_INK[] = {\n    0x80,\n};", code)
        self.assertIn("const uint8_t X_PAPER[] = {\n    0x40,\n};", code)
        self.assertIn("const Sprite X = {3, 1, X_INK, X_PAPER};", code)
        self.assertIn("nullptr", m.sprite_code("Y", [list("#.")]))


if __name__ == "__main__":
    unittest.main()
