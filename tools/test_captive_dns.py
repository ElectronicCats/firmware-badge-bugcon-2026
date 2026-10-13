#!/usr/bin/env python3
"""
test_captive_dns.py — Pruebas en la PC de la respuesta DNS del portal cautivo
(firmware/badge_bugcon_2026/src/services/captive_dns.h): compila el header
con el compilador de C++ de la PC y le pasa consultas armadas aquí. El badge
da lo mismo por la consola (`wifi on` + `wifi dns <nombre> [tipo]`).

Uso (biblioteca estándar + un compilador de C++ en el PATH):
  python3 -m unittest tools/test_captive_dns.py -v
"""
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / "firmware/badge_bugcon_2026/src"
CXX = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
IP = bytes([4, 3, 2, 1])

# Lee "<tamaño del búfer> <hex>" por línea; imprime la respuesta en hex o "-".
PROGRAM = r"""
#include <stdio.h>
#include <string.h>
#include "services/captive_dns.h"

int main() {
  static const uint8_t ip[4] = {4, 3, 2, 1};
  unsigned size;
  char hex[2 * captive_dns::MAX_PACKET + 1];
  while (scanf("%u %1024s", &size, hex) == 2) {
    uint8_t packet[captive_dns::MAX_PACKET] = {};
    const size_t length = strcmp(hex, "-") == 0 ? 0 : strlen(hex) / 2;
    for (size_t i = 0; i < length; ++i) sscanf(hex + 2 * i, "%2hhx", &packet[i]);
    const size_t n = captive_dns::reply(packet, length, size, ip);
    if (n == 0) printf("-");
    for (size_t i = 0; i < n; ++i) printf("%02x", packet[i]);
    printf("\n");
  }
}
"""


def query(name, qtype=1, flags=0x0100, qdcount=1, extra=b""):
    labels = b"".join(bytes([len(p)]) + p.encode() for p in name.split("."))
    return (struct.pack(">HHHHHH", 0x4242, flags, qdcount, 0, 0,
                        1 if extra else 0)
            + labels + b"\0" + struct.pack(">HH", qtype, 1) + extra)


@unittest.skipIf(CXX is None, "sin compilador de C++")
class CaptiveDnsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        src = Path(cls.tmp.name) / "t.cpp"
        src.write_text(PROGRAM)
        cls.exe = Path(cls.tmp.name) / "t"
        subprocess.run([CXX, "-std=c++17", "-Wall", "-Werror", f"-I{SRC}",
                        str(src), "-o", str(cls.exe)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def reply(self, packet, size=512):
        out = subprocess.run([str(self.exe)], check=True, capture_output=True,
                             text=True,
                             input=f"{size} {packet.hex() or '-'}\n").stdout
        return None if out.strip() == "-" else bytes.fromhex(out.strip())

    def test_a_resolves_to_ap(self):
        q = query("connectivitycheck.gstatic.com")
        r = self.reply(q)
        self.assertEqual(r[:2], b"\x42\x42")  # Mismo id
        flags, qd, an, ns, ar = struct.unpack(">HHHHH", r[2:12])
        self.assertEqual(flags, 0x8580)  # QR, AA, RD, RA, NOERROR
        self.assertEqual((qd, an, ns, ar), (1, 1, 0, 0))
        self.assertEqual(r[12:len(q)], q[12:])  # Pregunta intacta
        self.assertEqual(r[len(q):], b"\xc0\x0c\x00\x01\x00\x01"
                         + struct.pack(">IH", 60, 4) + IP)

    def test_aaaa_answers_empty(self):
        q = query("captive.apple.com", qtype=28)
        r = self.reply(q)
        self.assertEqual(len(r), len(q))
        self.assertEqual(struct.unpack(">HHHHH", r[2:12]), (0x8580, 1, 0, 0, 0))

    def test_edns_dropped(self):
        opt = b"\x00\x00\x29\x05\xc0\x00\x00\x00\x00\x00\x00"  # OPT, sin datos
        q = query("www.msftconnecttest.com", extra=opt)
        r = self.reply(q)
        self.assertEqual(struct.unpack(">HH", r[8:12]), (0, 0))  # Sin ARCOUNT
        self.assertEqual(r[12:len(q) - len(opt)], q[12:len(q) - len(opt)])
        self.assertEqual(r[-4:], IP)

    def test_rd_off_kept_off(self):
        r = self.reply(query("a.b", flags=0x0000))
        self.assertEqual(struct.unpack(">H", r[2:4])[0], 0x8480)

    def test_ignored(self):
        cases = {
            "corto": b"\x42\x42\x01\x00",
            "vacío": b"",
            "respuesta": query("a.b", flags=0x8100),
            "opcode": query("a.b", flags=0x2100),  # UPDATE
            "dos preguntas": query("a.b", qdcount=2),
            "nombre truncado": query("example.com")[:-6],
            "sin tipo": query("example.com")[:-2],
            "compresión": query("a.b")[:12] + b"\xc0\x0c\x00\x01\x00\x01",
        }
        for name, packet in cases.items():
            with self.subTest(name):
                self.assertIsNone(self.reply(packet))

    def test_no_room_for_answer(self):
        q = query("example.com")
        self.assertIsNone(self.reply(q, size=len(q) + 15))
        self.assertIsNotNone(self.reply(q, size=len(q) + 16))
        # AAAA no agrega respuesta: cabe justo
        self.assertIsNotNone(self.reply(query("example.com", 28),
                                        size=len(q)))


if __name__ == "__main__":
    unittest.main()
