#!/usr/bin/env python3
"""
test_provision.py — Pruebas de tools/provision.py sin badge: asignación de
dorsales en el CSV, que verify_album.py lo lea, y la imagen que se graba.

Uso (requiere pyserial, que badge_usb.py importa):
  python3 -m unittest tools/test_provision.py -v
"""
import csv
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import provision  # noqa: E402

A, B, C = "F4:12:FA:52:03:F8", "F4:12:FA:52:03:F9", "F4:12:FA:52:03:FA"


def rows(*pairs):
    return [{"no": str(no), "mac": mac} for no, mac in pairs]


class Assign(unittest.TestCase):
    def test_lowest_free(self):
        self.assertEqual(provision.assign([], A), 1)
        self.assertEqual(provision.assign(rows((1, A), (3, B)), C), 2)

    def test_same_mac_keeps_its_number(self):
        self.assertEqual(provision.assign(rows((1, A), (2, B)), A), 1)
        self.assertEqual(provision.assign(rows((1, A), (5, A)), A), 5)

    def test_forced(self):
        self.assertEqual(provision.assign(rows((1, A)), B, 17), 17)
        self.assertEqual(provision.assign(rows((1, A)), A, 17), 17)
        with self.assertRaises(provision.Failure):
            provision.assign(rows((1, A)), B, 1)
        with self.assertRaises(provision.Failure):
            provision.assign([], A, 70000)

    def test_master_number_is_shared_with_its_spare(self):
        self.assertEqual(provision.assign(rows((901, A)), B, 901), 901)
        with self.assertRaises(provision.Failure):  # Asistente: no
            provision.assign(rows((400, A)), B, 400)

    def test_villa_nicks_fit(self):
        self.assertEqual(len(provision.VILLA_NICKS), 10)
        for nick in provision.VILLA_NICKS:
            self.assertLessEqual(len(nick.encode()), 16, nick)

    def test_villa_option(self):
        import subprocess
        script = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                              "provision.py")
        for extra in (["--villa", "10"], ["--villa", "-1"],
                      ["--villa", "1", "--no", "5"]):
            run = subprocess.run([sys.executable, script, "--master", "00",
                                  "--esptool", "false", *extra],
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 2, run.stderr)

    def test_villa_needs_secrets(self):
        import subprocess
        script = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                              "provision.py")
        with tempfile.TemporaryDirectory() as folder:
            for extra in ([], ["--vestidor", folder]):  # Sin DIR / sin json
                run = subprocess.run([sys.executable, script, "--master", "00",
                                      "--esptool", "false", "--villa", "3",
                                      *extra], capture_output=True, text=True)
                self.assertEqual(run.returncode, 2, run.stderr)
                self.assertIn("secrets.json", run.stderr)  # Antes de grabar

    def test_master_and_spare_get_the_same_handle(self):
        import json
        import badge_usb
        shares = [f"{v:020x}" for v in range(10)]
        shares[3] = "9c0e77d1a3f45b6620cd"

        class Badge:  # Lo que set_villa usa del badge
            def __init__(self):
                self.sent = None

            def my_card(self):
                return bytes(64)

            def expect_ok(self, line, payload):
                self.sent = payload

        with tempfile.TemporaryDirectory() as folder:
            with open(os.path.join(folder, "secrets.json"), "w") as f:
                json.dump({"villa_shares": shares}, f)
            handles = []
            for _ in ("maestro", "repuesto"):
                badge = Badge()
                provision.set_villa(badge, 3,
                                    provision.villa_share(folder, 3))
                fields = badge_usb.CARD_FIELDS.unpack(badge.sent)
                self.assertEqual(fields[4], 3)  # team
                handles.append(fields[9])
            self.assertEqual(handles, [b"9c0e77d1a3f45b6620cd"] * 2)
            with open(os.path.join(folder, "secrets.json"), "w") as f:
                json.dump({"villa_shares": ["xyz"] * 10}, f)
            with self.assertRaises(provision.Failure):
                provision.villa_share(folder, 3)

    def test_full(self):
        full = rows(*((n, f"MAC{n}") for n in range(1, 401)))
        with self.assertRaises(provision.Failure):
            provision.assign(full, A)

    def test_error_rows_without_number(self):
        self.assertEqual(provision.assign([{"no": "", "mac": B}], A), 1)


class Log(unittest.TestCase):
    def test_reserve_then_result_and_verify_album_reads_it(self):
        import verify_album
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "provision.csv")
            for mac in (A, B, A):
                row = {"no": "", "mac": mac, "resultado": "ASIGNADO"}
                no = provision.log(path, row,
                                   lambda r, mac=mac: provision.assign(r, mac))
                provision.log(path, dict(row, no=no, resultado="PASS"))
            with open(path) as f:
                got = [(r["no"], r["mac"], r["resultado"])
                       for r in csv.DictReader(f)]
            self.assertEqual([g[0] for g in got], ["1", "1", "2", "2", "1", "1"])
            self.assertEqual(got[3], ("2", B, "PASS"))

            class Args:
                macs, mac = path, []
            macs = verify_album.read_macs(Args)
            self.assertEqual(sorted(macs), [1, 2])
            self.assertEqual(macs[2][0].hex(":").upper(), B)


class Connect(unittest.TestCase):
    def test_asks_for_rst_and_waits_without_timeout(self):
        from unittest import mock
        state = {"tries": 0, "sent": b""}

        class Port:
            def write(self, data):
                state["sent"] += data

        class Badge:  # Lo que connect() usa del badge
            def __init__(self, port):
                self.port = Port()

            def read_reply(self, timeout):
                state["tries"] += 1  # "Presiona RST" tras el intento 50
                return "OK BB26" if state["tries"] > 50 else ""

            def close(self):
                pass

        clock = iter(range(0, 1000, 3))  # Cada llamada a time() avanza 3 s
        with mock.patch.object(provision.badge_usb, "Badge", Badge), \
                mock.patch.object(provision.time, "time", lambda: next(clock)), \
                mock.patch("builtins.print") as shown:
            provision.connect("/dev/null")  # > 100 s: sin Failure
        self.assertEqual(shown.call_count, 1)
        self.assertIn("presiona RST", shown.call_args[0][0])
        self.assertTrue(state["sent"].startswith(b"\r\nINFO\n"))


class Image(unittest.TestCase):
    def test_trim(self):
        self.assertEqual(provision.trim(b"\x01" + b"\xff" * 9000),
                         b"\x01" + b"\xff" * 4095)
        self.assertEqual(len(provision.trim(b"\x01" * 4096 + b"\xff")), 4096)

    def test_partition(self):
        image = bytearray(b"\xff" * 0x9000)
        struct.pack_into("<HBBII16s", image, 0x8000, 0x50AA, 1, 2, 0x9000,
                         0x5000, b"nvs")
        struct.pack_into("<HBBII16s", image, 0x8020, 0x50AA, 1, 0x83,
                         0x670000, 0x170000, b"littlefs")
        self.assertEqual(provision.partition(image, "littlefs"),
                         (0x670000, 0x170000))
        with self.assertRaises(provision.Failure):
            provision.partition(image, "vestidor")

    def test_vestidor(self):
        image = bytearray(b"\xff" * 0x9000)
        struct.pack_into("<HBBII16s", image, 0x8000, 0x50AA, 1, 0x40,
                         0x7E0000, 0x10000, b"vestidor")
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "vestidor-007.bin")
            with self.assertRaises(provision.Failure):  # No existe
                provision.vestidor(folder, 7, image)
            with open(path, "wb") as f:
                f.write(b"\0" * 0x2000)
            self.assertEqual(provision.vestidor(folder, 7, image),
                             (0x7E0000, path))
            with open(path, "wb") as f:
                f.write(b"\0" * 0x10001)
            with self.assertRaises(provision.Failure):  # No cabe
                provision.vestidor(folder, 7, image)

    @unittest.skipUnless(os.path.exists(provision.DEFAULT_BIN),
                         "sin firmware/build (compila con scripts/compile.sh)")
    def test_build_matches_partitions_csv(self):
        with open(provision.DEFAULT_BIN, "rb") as f:
            image = f.read()
        self.assertEqual(provision.partition(image, "littlefs"),
                         (0x670000, 0x170000))
        self.assertLess(len(provision.trim(image)), 0x340000)  # Fin de app0


if __name__ == "__main__":
    unittest.main()
