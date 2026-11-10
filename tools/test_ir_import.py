#!/usr/bin/env python3
"""
test_ir_import.py — Prueba en la PC de tools/ir_import.py: lectura de un
`.ir` de Flipper Zero, mapa de nombres de botón y las órdenes `ir import` que
manda al badge (sin puerto serie).

  python3 -m unittest tools/test_ir_import.py -v
"""
import re
import unittest
from pathlib import Path

import ir_import as ii

SRC = Path(__file__).resolve().parent.parent / "firmware/badge_bugcon_2026/src"

FILE = """Filetype: IR signals file
Version: 1
#
name: Power
type: parsed
protocol: NECext
address: 34 12 00 00
command: CD AB 00 00
#
name: Vol_up
type: raw
frequency: 36000
duty_cycle: 0.330000
data: 9000 4500 560 560 560 1690 560 20000
#
name: Netflix
type: parsed
protocol: NEC
address: 04 00 00 00
command: 08 00 00 00
#
name: mute
type: parsed
protocol: Nope
address: 04 00 00 00
command: 08 00 00 00
#
name: VOL-
type: raw
frequency: 5000
duty_cycle: 0.5
data: 100 100 100
#
name: Up
type: raw
frequency: 38000
duty_cycle: 0.5
data: 100 0 100
#
name: Ok
type: raw
frequency: 38000
duty_cycle: 0.5
data: 70000 100 100
"""


class IrImportTest(unittest.TestCase):
    def test_parse_rejects_other_files(self):
        with self.assertRaises(ii.IrError):
            ii.parse_ir("Filetype: IR library file\nVersion: 1\n")
        with self.assertRaises(ii.IrError):
            ii.parse_ir("Filetype: IR signals file\nVersion: 2\n")
        with self.assertRaises(ii.IrError):
            ii.parse_ir("")

    def test_plan(self):
        commands, skipped, notes = ii.plan(ii.parse_ir(FILE))
        got = {name: (k, cmd) for name, k, cmd in commands}
        self.assertEqual(set(got), {"Power", "Vol_up", "mute"})  # El protocolo lo valida el badge
        # Bytes menos significativo primero
        self.assertEqual(got["Power"], (0, [
            f"ir import parsed {{b}} 0 NECext {0x1234} {0xABCD}"]))
        # Un espacio final se descarta (el badge pide marca al final)
        self.assertEqual(got["Vol_up"][1], [
            "ir import raw {b} 1 36000",
            "ir import data 9000 4500 560 560 560 1690 560",
            "ir import end"])
        why = dict(skipped)
        self.assertEqual(set(why), {"Netflix", "VOL-", "Up", "Ok"})
        self.assertIn("botón", why["Netflix"])
        self.assertIn("portadora", why["VOL-"])
        self.assertIn("tiempos", why["Up"])
        self.assertIn("tiempos", why["Ok"])
        self.assertEqual(len(notes), 1)
        self.assertIn("36000", notes[0])

    def test_names_and_duplicates(self):
        names = {"Power": 0, "VOL+": 1, "Vol_dn": 2, "Mute": 3, "Ch_next": 4,
                 "ch_prev": 5, "Input": 6, "Menu": 7, "Up": 8, "Down": 9,
                 "Left": 10, "Right": 11, "Ok": 12, "Back": 13, "Home": 14,
                 "Play": 15, "Pause": 15, "Vol up": 1}
        for name, k in names.items():
            self.assertEqual(ii.button_of(name), k, name)
        self.assertIsNone(ii.button_of("Netflix"))
        sig = lambda n: {"name": n, "type": "parsed", "protocol": "NEC",
                         "address": "01 00 00 00", "command": "02 00 00 00"}
        commands, skipped, _ = ii.plan([sig("Play"), sig("Pause")])
        self.assertEqual([c[0] for c in commands], ["Play"])
        self.assertIn("Play", skipped[0][1])

    def test_chunks_fit_the_console_line(self):
        n = 1023
        data = " ".join(["560"] * n)
        sig = {"name": "Power", "type": "raw", "frequency": "38000",
               "data": data}
        commands, skipped, _ = ii.plan([sig])
        self.assertFalse(skipped)
        for line in commands[0][2]:
            self.assertLess(len(line) + 1, 320)  # cfg::usb::MAX_LINE
        sig["data"] += " 560 560"
        self.assertIn("1025", ii.plan([sig])[1][0][1])

    def test_buttons_match_firmware(self):
        """Los nombres del badge y el límite de tiempos son los del firmware."""
        remote = (SRC / "services/ir_remote.cpp").read_text()
        block = re.search(r"BUTTON_NAMES\[BUTTONS\] = \{(.*?)\};", remote, re.S)
        self.assertEqual(re.findall(r'"([^"]+)"', block.group(1)), ii.BUTTONS)
        flipper = re.search(r"FLIPPER_NAMES\[BUTTONS\] = \{(.*?)\};", remote, re.S)
        for k, name in enumerate(re.findall(r'"([^"]+)"', flipper.group(1))):
            self.assertEqual(ii.button_of(name), k, name)
        config = (SRC / "config/badge_config.h").read_text()
        self.assertIn(f"MAX_DURATIONS = {ii.MAX_DURATIONS}", config)


if __name__ == "__main__":
    unittest.main()
