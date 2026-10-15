#!/usr/bin/env python3
"""
test_ir_codes.py — Pruebas en la PC de tools/ir_codes.py (F8.1): que
src/services/ir_codes.cpp esté al día y que cada código, decodificado con un
lector independiente de los codificadores, devuelva sus datos.

Uso (solo biblioteca estándar):
  python3 -m unittest tools/test_ir_codes.py -v
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ir_codes as m  # noqa: E402


def near(value, target):
    return abs(value - target) <= target * 0.1


def split(durations):
    """Tramas como las ve el RX: se parten en los silencios largos."""
    frames, frame = [], []
    for i, d in enumerate(durations):
        if i % 2 and d >= m.FRAME_GAP_US:
            frames.append(frame)
            frame = []
        else:
            frame.append(d)
    return frames + [frame]


def read_spaces(frame, header, zero, one):
    """Distancia de pulso: el bit va en el espacio que sigue a la marca."""
    if header:
        assert near(frame[0], header[0]) and near(frame[1], header[1])
        frame = frame[2:]
    value = 0
    for space in frame[1::2]:
        assert near(space, zero) or near(space, one), space
        value = value << 1 | near(space, one)
    return value, len(frame) // 2


def read_halves(frame, t, first_level=1):
    """Bifase: niveles por medio bit (1 = marca)."""
    levels, level = [], first_level
    for d in frame:
        n = round(d / t)
        assert near(d, n * t), d
        levels += [level] * n
        level ^= 1
    return levels


class IrCodesTest(unittest.TestCase):

    def test_generated_file_is_current(self):
        self.assertEqual(m.OUTPUT.read_text(encoding="utf-8"), m.generate(),
                         "corre ./tools/ir_codes.py --all")

    def test_codes_decode_back(self):
        for brand, protocol, data, regions in m.CODES:
            with self.subTest(brand=brand):
                d = m.encode(protocol, data)
                self.assertEqual(len(d) % 2, 1, "debe terminar en marca")
                self.assertTrue(all(0 < x <= 0xFFFF for x in d))
                self.assertEqual(self.decode(protocol, d), data)
                self.assertTrue(regions and set(regions) <= set(m.REGIONS))

    def decode(self, protocol, d):
        frames = split(d)
        if protocol in ("nec", "samsung32", "kaseikyo", "rca"):
            header = {"nec": (9000, 4500), "samsung32": (4500, 4500),
                      "kaseikyo": (3456, 1728), "rca": (4000, 4000)}[protocol]
            zero, one = {"kaseikyo": (432, 1296), "rca": (1000, 2000)}.get(
                protocol, (560, 1690))
            self.assertEqual(len(frames), 1)
            value, bits = read_spaces(frames[0], header, zero, one)
            self.assertEqual(bits, m.PROTOCOLS[protocol][1])
            return value
        if protocol == "sharp":
            first, second = (read_spaces(f, (), 680, 1680)[0] for f in frames)
            self.assertEqual(second, first ^ 0x3FF)  # Comando invertido
            return first
        if protocol == "sirc12":
            self.assertEqual(len(frames), 3)  # Sony pide tres
            self.assertEqual(sum(d[:len(frames[0]) + 1]), 45000)  # Periodo
            values = set()
            for f in frames:
                bits = [near(mark, 1200) for mark in f[2::2]]
                values.add(int("".join("01"[b] for b in bits), 2))
            self.assertEqual(len(values), 1)
            return values.pop()
        if protocol == "rc5":  # El espacio inicial del 1er bit no se manda
            levels = [0] + read_halves(frames[0], 889)
            levels += [0] * (len(levels) % 2)
            bits = [levels[i + 1] for i in range(0, len(levels), 2)]
            self.assertEqual(bits[:3], [1, 1, 0])  # Inicio y toggle
            return int("".join(map(str, bits[3:])), 2)
        if protocol == "rc6":
            levels = read_halves(frames[0], 444.44)
            self.assertEqual(levels[:8], [1] * 6 + [0] * 2)  # Líder
            levels = levels[8:] + [0] * (len(levels) % 2)
            bits = [levels[i] for i in range(0, 8, 2)]  # Inicio y modo 0
            self.assertEqual(bits, [1, 0, 0, 0])
            self.assertEqual(levels[8:12], [0, 0, 1, 1])  # Toggle doble
            data = levels[12:]
            return int("".join(str(data[i]) for i in range(0, 32, 2)), 2)
        self.fail(protocol)

    def test_bad_data_is_rejected(self):
        for protocol, data in [("nec", 0x20DF10EE), ("rca", 0xF540AA),
                               ("kaseikyo", 0x40040100BCBC),
                               ("sirc12", 0x1000)]:
            with self.assertRaises(ValueError):
                m.encode(protocol, data)


if __name__ == "__main__":
    unittest.main()
