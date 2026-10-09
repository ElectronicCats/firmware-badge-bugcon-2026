#!/usr/bin/env python3
"""
test_server.py — Pruebas del backend (F6.4) sin red ni badge: llama a la app
WSGI con exportaciones ALBM armadas con tools/identity.py. Cubre el criterio
de F6: tokens falsos o duplicados no cuentan, una sync alterada o fabricada
se rechaza, y el contrato de §3.6 que usan web/configurator y web/album.

Uso (biblioteca estándar): python3 -m unittest backend/test_server.py -v
"""
import base64
import hashlib
import io
import json
import os
import sys
import tempfile
import unittest
import wsgiref.util

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
import identity  # noqa: E402
import server  # noqa: E402
import test_verify_album as tva  # noqa: E402
import verify_album as va  # noqa: E402

MASTER = tva.MASTER
MACS = {n: tva.mac_of(n) for n in range(1, 401)}
STAFF = "s3cret"
FLAG = "BUGCON{prueba}"
FLAGS = {"n2-konami": {"name": "Konami", "points": 10,
                       "sha256": hashlib.sha256(FLAG.encode()).hexdigest()}}
AVATAR = bytes(range(256)) * 4 + bytes(128)  # 1152 B


def album(no, senders, master=MASTER, provisioned=True, mac=None, sender_mac=None):
    """ALBM de `no` con un intercambio legítimo de cada dorsal de `senders`."""
    mac = mac or tva.mac_of(no)
    mine = tva.card(no, identity.derive_key(master, mac, no))
    out = va.HEADER.pack(b"ALBM", va.FORMAT, provisioned, mac, len(senders),
                         b"\0\0", mine)
    for i, s in enumerate(senders, 1):
        key = identity.derive_key(master, sender_mac or tva.mac_of(s), s)
        nonce = s * 7919
        out += va.ENTRY.pack(tva.card(s, key), identity.token(key, s, no, nonce),
                             i, nonce, b"\0\0")
    return out


def sync_body(data, **extra):
    doc = json.loads(va.to_json(data, "0.1.0", "2026-11-20T18:00:00Z"))
    doc.update(extra)
    return json.dumps(doc).encode()


def qr_path(no, numbers, master=MASTER, mac=None):
    key = identity.derive_key(master, mac or tva.mac_of(no), no)
    return "/api" + tva.qr_text(no, numbers, key).split("BUGCON.MX")[1].replace(
        "/A/", "/album/", 1)


class Base(unittest.TestCase):
    dev = False

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.app = server.Backend(os.path.join(self.tmp.name, "t.sqlite"),
                                  MASTER, MACS, FLAGS, STAFF, self.dev)

    def tearDown(self):
        self.tmp.cleanup()

    def call(self, method, path, body=None, token=None):
        env = {}
        wsgiref.util.setup_testing_defaults(env)
        data = body if isinstance(body, bytes) else (
            json.dumps(body).encode() if body is not None else b"")
        env.update(REQUEST_METHOD=method, PATH_INFO=path,
                   CONTENT_LENGTH=str(len(data)))
        env["wsgi.input"] = io.BytesIO(data)
        if token:
            env["HTTP_AUTHORIZATION"] = "Bearer " + token
        out = {}

        def start(status, headers):
            out["status"], out["type"] = int(status.split()[0]), dict(headers)[
                "Content-Type"]
        payload = b"".join(self.app(env, start))
        if out["type"].startswith("application/json"):
            payload = json.loads(payload)
        return out["status"], payload

    def sync(self, data, **extra):
        return self.call("POST", "/api/album", sync_body(data, **extra))

    def staff(self, action, **body):
        return self.call("POST", "/api/staff/" + action, body, STAFF)

    def ranking(self, key="exchanges"):
        return {r["badge_no"]: r for r in self.call("GET", "/api/ranking")[1][key]}


class Sync(Base):
    def test_valid_sync_counts_for_ranking(self):
        self.assertEqual(self.sync(album(42, [7, 8])),
                         (200, {"verified": 2, "count": 2}))
        r = self.ranking()[42]
        self.assertEqual((r["verified"], r["nickname"]), (2, "Prueba 42"))

    def test_forged_and_duplicate_tokens_do_not_count(self):
        data = bytearray(album(42, [7, 8, 7, 9]))
        tok = va.HEADER.size + 1 * va.ENTRY.size + 64  # token de #8
        data[tok:tok + 8] = bytes(8)  # sin token
        data[va.HEADER.size + 3 * va.ENTRY.size + 64] ^= 1  # token de #9 alterado
        self.assertEqual(self.sync(bytes(data)), (200, {"verified": 1, "count": 4}))
        self.assertEqual(self.ranking()[42]["verified"], 1)

    def test_own_card_and_specials_do_not_count(self):
        self.assertEqual(self.sync(album(42, [42, 7]))[1]["verified"], 1)
        # Una especial firmada (F5.5) verifica, pero no es un intercambio.
        data = bytearray(album(42, [7, 9]))
        special = tva.card(9, identity.derive_key(MASTER, tva.mac_of(42), 42),
                           type_=tva.SPECIAL)
        at = va.HEADER.size + va.ENTRY.size  # La entrada de #9, sin token
        data[at:at + 72] = special + bytes(8)
        self.assertEqual(self.sync(bytes(data)), (200, {"verified": 1, "count": 2}))
        self.assertEqual(self.ranking()[42]["verified"], 1)

    def test_rejected_exports(self):
        good = album(42, [7])
        doc = json.loads(sync_body(good))
        doc["count"] = 5
        bad_mine = bytearray(good)
        bad_mine[16 + 26] = 2  # mi rareza, tras firmar
        cases = {
            "resumen alterado": json.dumps(doc).encode(),
            "no es .json": good,
            "JSON roto": b"{",
            "sin provisionar": sync_body(album(42, [7], provisioned=False)),
            "MAC de otro": sync_body(album(42, [7], mac=tva.mac_of(43))),
            "mi firma": sync_body(bytes(bad_mine)),
            "avatar corto": sync_body(good, avatar="AAAA"),
            "avatar no base64": sync_body(good, avatar="!!"),
        }
        for name, body in cases.items():
            with self.subTest(name):
                status, reply = self.call("POST", "/api/album", body)
                self.assertEqual(status, 400, reply)
                self.assertIn("error", reply)
        self.assertEqual(self.ranking(), {})

    def test_album_only_grows(self):
        self.assertEqual(self.sync(album(42, [7, 8]))[0], 200)
        # Exportación vieja o fabricada con mi estampa (la tiene cualquiera)
        for senders in ([7], []):
            status, reply = self.sync(album(42, senders))
            self.assertEqual(status, 409)
            self.assertIn("staff", reply["error"])
        self.assertEqual(self.sync(album(42, [7, 8]))[0], 200)  # la misma
        self.assertEqual(self.sync(album(42, [7, 8, 9]))[1]["verified"], 3)
        self.assertEqual(self.ranking()[42]["verified"], 3)

    def test_too_big(self):
        status, _ = self.call("POST", "/api/album",
                              b"{" + b" " * server.MAX_BODY + b"}")
        self.assertEqual(status, 413)


class Album(Base):
    def test_qr_lookup(self):
        self.sync(album(42, [7, 8]))
        status, doc = self.call("GET", qr_path(42, [42, 7, 8, 9]))
        self.assertEqual(status, 200)
        header, entries = va.parse_album(va.load_export(json.dumps(doc).encode()))
        self.assertEqual((header["no"], doc["badge_no"], len(entries)), (42, 42, 2))
        self.assertEqual((doc["fw"], doc["exported_at"]),
                         ("0.1.0", "2026-11-20T18:00:00Z"))
        self.assertEqual(doc["avatars"], {})
        self.assertEqual(self.call("GET", qr_path(42, [42]).lower())[0], 200)

    def test_bad_tag_and_unsynced(self):
        self.sync(album(42, [7]))
        path = qr_path(42, [42, 7])
        bad = path[:-1] + ("A" if path[-1] != "A" else "B")
        self.assertEqual(self.call("GET", bad)[0], 403)
        other = qr_path(42, [42, 7, 8])  # bitmap cambiado, tag viejo
        self.assertEqual(self.call("GET", other.rsplit("/", 1)[0] + "/" +
                                   path.rsplit("/", 1)[1])[0], 403)
        self.assertEqual(self.call("GET", qr_path(42, [42], master=b"x"))[0], 403)
        self.assertEqual(self.call("GET", qr_path(43, [43]))[0], 404)

    def test_avatars(self):
        a64 = base64.b64encode(AVATAR).decode()
        self.sync(album(7, [42]), avatar=a64)
        self.sync(album(42, [7, 8]), avatar=a64)
        self.sync(album(8, []))
        self.sync(album(9, []), avatar=a64)  # no está en el álbum de #42
        doc = self.call("GET", qr_path(42, [42]))[1]
        self.assertEqual(doc["avatars"], {"7": a64, "42": a64})
        self.sync(album(42, [7, 8]))  # sin avatar: se queda el anterior
        self.assertIn("42", self.call("GET", qr_path(42, [42]))[1]["avatars"])
        self.assertEqual(self.staff("drop-avatar", badge_no=42)[1], {"changed": 1})
        self.assertEqual(self.call("GET", qr_path(42, [42]))[1]["avatars"],
                         {"7": a64})

    def test_pages(self):
        for path, text in (("/", b"Configurador"), ("/album/", b"lbum"),
                           ("/A/42/X/Y", b"lbum"), ("/staff", b"staff"),
                           ("/leaderboard", b"/api/ranking")):
            status, html = self.call("GET", path)
            self.assertEqual(status, 200, path)
            self.assertIn(text, html)
        self.assertEqual(self.call("GET", "/../server.py")[0], 404)


class Flags(Base):
    def test_flag(self):
        self.assertEqual(self.call("POST", "/api/flag",
                                   {"badge_no": 42, "flag": "BUGCON{no}"})[0], 400)
        self.assertEqual(self.call("POST", "/api/flag",
                                   {"badge_no": 42, "flag": FLAG})[0], 404)
        self.sync(album(42, []))
        status, reply = self.call("POST", "/api/flag",
                                  {"badge_no": 42, "flag": f" {FLAG}\n"})
        self.assertEqual((status, reply["challenge"], reply["new"]),
                         (200, "n2-konami", True))
        self.assertFalse(self.call("POST", "/api/flag",
                                   {"badge_no": 42, "flag": FLAG})[1]["new"])
        r = self.ranking("flags")[42]
        self.assertEqual((r["solved"], r["points"]), (1, 10))
        for body in ({"flag": FLAG}, {"badge_no": "42", "flag": FLAG}, [1], "x"):
            self.assertEqual(self.call("POST", "/api/flag", body)[0], 400, body)


class Staff(Base):
    def test_auth(self):
        for token in (None, "nope", STAFF + "x"):
            self.assertEqual(self.call("GET", "/api/staff/badges",
                                       token=token)[0], 401)
        self.app.staff_token = None
        self.assertEqual(self.call("GET", "/api/staff/badges", token="")[0], 401)

    def test_progress_and_detail(self):
        self.sync(album(42, [7, 8, 7]))
        self.assertEqual(self.staff("void", badge_no=42, **{"from": 8})[1],
                         {"changed": 1})
        rows = self.call("GET", "/api/staff/badges", token=STAFF)[1]["badges"]
        self.assertEqual([(r["badge_no"], r["count"], r["verified"], r["voided"])
                          for r in rows], [(42, 3, 1, 1)])
        d = self.call("GET", "/api/staff/badge/42", token=STAFF)[1]
        self.assertEqual([(e["from"], e["ok"], e["voided"]) for e in d["entries"]],
                         [(7, True, False), (8, True, True), (7, False, False)])
        self.assertIn("repetida", d["entries"][2]["status"])
        self.assertFalse(self.call("GET", "/api/staff/badge/5",
                                   token=STAFF)[1]["synced"])

    def test_void_restore_and_reset(self):
        self.sync(album(42, [7, 8]))
        self.staff("void", badge_no=42, **{"from": 7})
        self.assertEqual(self.ranking()[42]["verified"], 1)
        # Lo anulado sigue contando para "el álbum solo crece"
        self.assertEqual(self.sync(album(42, [8]))[0], 409)
        self.staff("restore", badge_no=42, **{"from": 7})
        self.assertEqual(self.ranking()[42]["verified"], 2)
        self.assertEqual(self.staff("reset", badge_no=42)[1], {"changed": 3})
        self.assertEqual(self.ranking(), {})
        self.assertEqual(self.sync(album(42, [8]))[0], 200)

    def test_awards(self):
        self.sync(album(42, []))
        self.assertEqual(self.staff("grant", badge_no=42, award="Balón de Oro")[1],
                         {"changed": 1})
        self.assertEqual(self.ranking("awards")[42]["award"], "Balón de Oro")
        self.assertEqual(self.staff("revoke", badge_no=42, award="Balón de Oro")[1],
                         {"changed": 1})
        self.assertEqual(self.ranking("awards"), {})
        self.sync(album(7, []))
        for no, award in ((42, "Primero"), (7, "Segundo"), (42, "Tercero")):
            self.staff("grant", badge_no=no, award=award)
        rows = self.call("GET", "/api/ranking")[1]["awards"]  # leaderboard (F6.5)
        self.assertEqual([(r["award"], r["nickname"]) for r in rows],
                         [("Tercero", "Prueba 42"), ("Segundo", "Prueba 7"),
                          ("Primero", "Prueba 42")])
        for body in ({"badge_no": 42, "award": "<b>"}, {"badge_no": 42},
                     {"award": "x"}, {"badge_no": 42, "award": "x" * 33}):
            self.assertEqual(self.staff("grant", **body)[0], 400, body)
        self.assertEqual(self.staff("nuke", badge_no=42)[0], 404)


class Dev(Base):
    """DevKit sin provisionar: DEV_MASTER y Eco (#999) con la MAC propia."""
    dev = True

    def test_devkit_album(self):
        mac = bytes.fromhex("F412FA5203F8")
        data = album(42, [999], master=identity.DEV_MASTER, provisioned=False,
                     mac=mac, sender_mac=mac)
        self.assertEqual(self.sync(data), (200, {"verified": 1, "count": 1}))
        path = qr_path(42, [42, 999 % 400], master=identity.DEV_MASTER, mac=mac)
        self.assertEqual(self.call("GET", path)[0], 200)

    def test_production_still_rejects_devkit(self):
        self.app.dev = False
        data = album(42, [7], master=identity.DEV_MASTER, provisioned=False)
        self.assertEqual(self.sync(data)[1]["error"], "badge sin provisionar")


if __name__ == "__main__":
    unittest.main()
