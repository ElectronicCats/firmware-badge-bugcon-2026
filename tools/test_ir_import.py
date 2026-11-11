#!/usr/bin/env python3
"""
test_ir_import.py — Prueba en la PC de tools/ir_import.py: lectura de un
`.ir` de Flipper Zero, mapa de nombres de botón y las órdenes `ir import` que
manda al badge (sin puerto serie).

  python3 -m unittest tools/test_ir_import.py -v
"""
import contextlib
import io
import re
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import badge_link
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
        self.assertIn(f"USER_BRANDS = {ii.USER_BRANDS}", config)


def rich_console():
    from rich.console import Console
    out = io.StringIO()
    return Console(file=out, width=120), out


class FakeConsole:
    """ir_import.Console sin puerto: responde con `replies` en orden."""

    def __init__(self, replies):
        self.replies, self.sent, self.closed = list(replies), [], False

    def run(self, line, **_):
        self.sent.append(line)
        return self.replies.pop(0)

    def close(self):
        self.closed = True


def run_import(path, replies, **opts):
    args = mock.Mock(file=str(path), brand=None, dry_run=False, port=None)
    args.configure_mock(**opts)
    console, out = rich_console()
    con = FakeConsole(replies)
    with mock.patch.object(ii, "Console", return_value=con):
        ii.do_import(args, console)
    return con, out.getvalue()


class Files(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.dir = Path(self.tmp.name)
        self.ir = self.dir / "Cámara.ir"
        self.ir.write_bytes(FILE.replace("Netflix", "Ñandú").encode("utf-8"))

    def test_reads_and_writes_utf8(self):
        # El valor por omisión de Windows (cp1252) rompe los acentos
        real = Path.read_text
        seen = []

        def spy(self, encoding=None, **kw):
            seen.append(encoding)
            return real(self, encoding="utf-8-sig", **kw)

        with mock.patch.object(Path, "read_text", spy):
            _, out = run_import(self.ir, [], dry_run=True, brand="Cam")
        self.assertEqual(seen, ["utf-8-sig"])
        self.assertIn("Ñandú", out)
        out_file = self.dir / "mi.ir"
        args = mock.Mock(brand=3, output=str(out_file), port=None)
        con = FakeConsole([["Filetype: IR signals file", "Version: 1", "#",
                            "name: Menú", "OK"]])
        with mock.patch.object(ii, "Console", return_value=con), \
                mock.patch.object(Path, "write_text", autospec=True,
                                  side_effect=lambda p, t, encoding=None:
                                  p.write_bytes(t.encode(encoding))) as w:
            ii.do_export(args, None)
        self.assertEqual(w.call_args.kwargs["encoding"], "utf-8")
        self.assertIn("name: Menú", out_file.read_text(encoding="utf-8"))
        self.assertTrue(con.closed)

    def test_bom_is_ignored(self):
        self.ir.write_bytes(b"\xef\xbb\xbf" + FILE.encode())
        _, out = run_import(self.ir, [], dry_run=True, brand="Cam")
        self.assertIn("Power", out)

    def test_missing_brand_line(self):
        with self.assertRaisesRegex(ii.IrError, "número"):
            run_import(self.ir, [["OK"]], brand="Cam")  # Sin BRAND n

    def test_brand_add_refused(self):
        with self.assertRaisesRegex(ii.IrError, "8 marcas propias"):
            run_import(self.ir, [["ERR vacío, repetido, sin lugar"]],
                       brand="Cam")

    def test_import_table(self):
        replies = [["BRAND 12 Cam", "OK"]] + [["OK"]] * 6
        con, out = run_import(self.ir, replies, brand="Cam")
        self.assertEqual(con.sent[0], "ir brand add Cam")
        self.assertIn("Marca 'Cam' = 12", out)
        self.assertIn("cargado", out)
        self.assertIn("omitido", out)
        self.assertTrue(con.closed)

    def test_dead_badge_stops_the_import(self):
        # Un silencio no es un botón omitido: sin respuesta se aborta
        con = FakeConsole([["BRAND 1 Cam", "OK"]])
        con.run = lambda line, **_: (_ for _ in ()).throw(TimeoutError("x")) \
            if "brand" not in line else ["BRAND 1 Cam", "OK"]
        args = mock.Mock(file=str(self.ir), brand="Cam", dry_run=False,
                         port=None)
        with mock.patch.object(ii, "Console", return_value=con):
            with self.assertRaises(TimeoutError):
                ii.do_import(args, rich_console()[0])


class BrandName(unittest.TestCase):
    def test_limits(self):
        self.assertEqual(ii.brand_name("ñ" * 8), "ñ" * 8)  # 16 B
        with self.assertRaisesRegex(ii.IrError, r"sobran 2"):
            ii.brand_name("ñ" * 9)
        for bad in ("", "  ", "a\nir export 1", "a\x00b"):
            with self.assertRaises(ii.IrError, msg=repr(bad)):
                ii.brand_name(bad)


class Main(unittest.TestCase):
    def run_main(self, *argv):
        err = io.StringIO()
        with mock.patch.object(sys, "argv", ["ir_import.py", *argv]), \
                contextlib.redirect_stderr(err):
            return ii.main(), err.getvalue()

    def test_no_badge_is_exit_3_without_traceback(self):
        with mock.patch.object(badge_link, "connect", side_effect=
                               badge_link.BadgeConnectionError("No hay")):
            code, err = self.run_main("export", "1")
        self.assertEqual(code, badge_link.EXIT_CONNECTION)
        self.assertIn("error: No hay", err)

    def test_bad_files_are_exit_2(self):
        code, err = self.run_main("import", "/no/existe.ir", "--dry-run")
        self.assertEqual(code, badge_link.EXIT_USAGE)
        with tempfile.NamedTemporaryFile(suffix=".ir") as f:
            f.write(b"\xff\xfe\x00")
            f.flush()
            code, err = self.run_main("import", f.name, "--dry-run")
        self.assertEqual(code, badge_link.EXIT_USAGE)
        self.assertNotIn("Traceback", err)


if __name__ == "__main__":
    unittest.main()
