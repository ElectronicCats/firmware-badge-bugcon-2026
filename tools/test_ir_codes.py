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


GAP_US = 5000  # Más que cualquier espacio dentro de una trama (4.5 ms)


def near(value, target):
    return abs(value - target) <= target * 0.1


def split(durations):
    """Tramas y los silencios entre ellas. Parte en GAP_US (no en el
    FRAME_GAP_US del RX) para separar también las repeticiones de RCA."""
    frames, silences, frame = [], [], []
    for i, d in enumerate(durations):
        if i % 2 and d >= GAP_US:
            frames.append(frame)
            silences.append(d)
            frame = []
        else:
            frame.append(d)
    return frames + [frame], silences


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
        _, _, _, period, gap, _ = m.PROTOCOLS[protocol]
        frames, silences = split(d)
        for frame, silence in zip(frames, silences):  # Periodo recortado
            self.assertEqual(silence, min(period - sum(frame) if period
                                          else gap, m.MAX_SILENCE_US))
        # Pulsación y repeticiones (F8.3): NEC con su código de repetición,
        # Sony con una trama más, los demás con la pulsación completa.
        press = {"sirc12": 3, "sharp": 2}.get(protocol, 1)
        unit = 1 if protocol == "sirc12" else press
        self.assertEqual(len(frames), press + unit * m.REPEATS)
        repeats, frames = frames[press:], frames[:press]
        self.assertEqual(repeats, ([m.NEC_REPEAT] if protocol == "nec"
                                   else frames[:unit]) * m.REPEATS)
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
