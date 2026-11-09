#!/usr/bin/env python3
"""
test_villa_logos.py — Pruebas en la PC de tools/villa_logos.py: el filtro Up
rápido de img2bitmap.decode_png, la reducción por promedio de área y que los
PNG de firmware/art/villas/ se lean como sprites.

Uso (solo biblioteca estándar):
  python3 -m unittest tools/test_villa_logos.py -v
"""
import os
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import img2bitmap  # noqa: E402
import villa_logos as m  # noqa: E402


def write_up_png(path, rows):
    """Gris de 8 bits con el filtro Up en cada fila (con acarreo de 8 bits)."""
    raw, prev = b"", bytes(len(rows[0]))
    for row in rows:
        line = bytes(row)
        raw += b"\x02" + bytes((a - b) & 0xFF for a, b in zip(line, prev))
        prev = line

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF))

    header = struct.pack(">IIBBBBB", len(rows[0]), len(rows), 8, 0, 0, 0, 0)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
                           chunk(b"IDAT", zlib.compress(raw)) +
                           chunk(b"IEND", b""))


class VillaLogosTest(unittest.TestCase):

    def test_up_filter(self):
        rows = [[0, 255, 128, 7], [255, 0, 129, 250], [1, 254, 3, 128]]
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "up.png"
            write_up_png(path, rows)
            _, _, _, lines = img2bitmap.decode_png(path)
        self.assertEqual([list(line) for line in lines], rows)

    def test_reduce_averages_area(self):
        # 4×4 → 2×2: arriba a la izquierda 3 de 4 con tinta, abajo a la
        # derecha 1 de 4.
        src = [bytes(r) for r in ([255, 255, 0, 0], [255, 0, 0, 0],
                                  [0, 0, 0, 0], [0, 0, 0, 255])]
        self.assertEqual(m.reduce(src, 2, 0.5), [[True, False],
                                                 [False, False]])
        self.assertEqual(m.reduce(src, 2, 0.25), [[True, False],
                                                  [False, True]])

    def test_derived_logos_fit(self):
        for villa, recipes in m.RECIPES.items():
            for side in recipes:
                rows = img2bitmap.read_image(m.OUT_DIR / f"{villa}_{side}.png")
                self.assertEqual(max(len(rows), len(rows[0])), side, villa)


if __name__ == "__main__":
    unittest.main()
