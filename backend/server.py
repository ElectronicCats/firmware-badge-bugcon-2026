#!/usr/bin/env python3
"""
server.py — Backend mínimo de la Copa BugCon 2026 (F6.4, §3.6 del plan).
Biblioteca estándar (WSGI + sqlite3, D-08); verifica con tools/identity.py y
tools/verify_album.py, las mismas cuentas que el firmware.

API (JSON; los errores, {"error": "<motivo>"}):
  POST /api/album        .json de la sync (F6.2, formato bb26-album) y, si la
                         persona lo publica, "avatar": base64 de 1152 B (96x96,
                         1 bpp, formato de AVTR). Verifica mi estampa y cada
                         token con K_master; guarda la sync y los intercambios
                         verificados. -> {"verified": n, "count": m}
  GET  /api/album/<dorsal>/<bitmap>/<tag>
                         la ruta del QR (F5.6): 200 con el último .json + los
                         "avatars" de ese badge y de los de su álbum; 403 tag
                         inválido; 404 nunca sincronizó (F6.3).
  GET  /api/ranking      Bota de Oro (intercambios verificados), retos
                         (flags) y premios del staff (el más reciente
                         primero); top 50 de cada lista.
  POST /api/flag         {"badge_no": n, "flag": "..."} -> {"challenge",
                         "name", "new"}; 400 si no es una flag.
  /api/staff/...         con "Authorization: Bearer <BB26_STAFF_TOKEN>":
    GET  badges          progreso de todos los badges
    GET  badge/<n>       detalle: cada estampa con su estado, premios, flags
    POST grant|revoke    {"badge_no", "award"}: otorgar o quitar un premio
    POST void|restore    {"badge_no", "from"}: anular (o devolver) un
                         intercambio en el ranking
    POST drop-avatar     {"badge_no"}: quitar su avatar
    POST reset           {"badge_no"}: borrar su sync e intercambios
También sirve las páginas: / (configurador), /album/ y /A/... (álbum, la URL
del QR), /staff (panel de staff) y /leaderboard (pantallas del venue, F6.5).

Reglas:
- Solo cuenta "albm": el resumen del .json debe coincidir (load_export()).
- Mi estampa debe tener firma válida. Sin --dev, el badge debe estar
  provisionado y su MAC ser la de la provisión (--macs).
- El álbum del badge solo crece: una sync que no incluye todos los
  intercambios verificados de la anterior se rechaza (409). Así una
  exportación vieja, o una fabricada con la estampa de otro (la recibe
  cualquiera por IR), no borra un álbum. Si se borró el badge, el staff
  hace "reset".
- El avatar se registra con la sync (opt-in en el configurador); si la sync
  no trae avatar, se queda el anterior.
- El ranking cuenta un intercambio por par emisor -> receptor (el badge ya
  deduplica) con firma y token válidos, menos los anulados por el staff.

Configuración (los secretos por entorno, no en la línea de comandos):
  BB26_MASTER        K_master en hex (sin ella solo sirve --dev)
  BB26_STAFF_TOKEN   token del panel de staff (sin él, staff deshabilitado)
  --macs CSV         no,mac de la provisión (F12.4)
  --flags JSON       {"<id>": {"name": "...", "sha256": "<hex de la flag>",
                     "points": n}}; la flag en claro nunca entra al repo
  --dev              acepta badges sin provisionar (DEV_MASTER) y deriva la
                     clave de los dorsales sin MAC con la del que exporta (Eco
                     y estampas de prueba del DevKit, como --self-mac)

Uso:
  BB26_STAFF_TOKEN=xyz ./backend/server.py --dev --db /tmp/bb26.sqlite
  BB26_MASTER=... BB26_STAFF_TOKEN=... ./backend/server.py \\
      --macs provision.csv --flags flags.json --port 8000
  Detrás de un proxy con HTTPS (F6.9): las páginas solo hablan con /api del
  mismo origen en https; en http local, ?api=http://localhost:8000/api/album
"""
import argparse
import base64
import binascii
import hashlib
import hmac
import json
import os
import re
import sqlite3
import sys
from contextlib import closing
from datetime import datetime, timezone
from pathlib import Path
from socketserver import ThreadingMixIn
from wsgiref.simple_server import WSGIServer, make_server

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import identity  # noqa: E402
import verify_album as va  # noqa: E402

MAX_BODY = 256 * 1024  # como el configurador; el álbum lleno ≈ 52 KB
AVATAR_BYTES = 96 * 96 // 8  # cfg::card::AVATAR_BYTES
AWARD_RE = re.compile(r"[\w .:#-]{1,32}")
PAGES = {"/": "web/configurator/index.html",
         "/configurator/": "web/configurator/index.html",
         "/configurator/index.html": "web/configurator/index.html",
         "/album/": "web/album/index.html",
         "/album/index.html": "web/album/index.html",
         "/staff": "backend/staff.html",
         "/leaderboard": "backend/leaderboard.html"}
QR_PATH = re.compile(r"/api/album/(\d{1,5})/([A-Za-z2-7]{80})/([A-Za-z2-7]{13})")

SCHEMA = """
CREATE TABLE IF NOT EXISTS badges (
  no INTEGER PRIMARY KEY, mac TEXT NOT NULL, provisioned INTEGER NOT NULL,
  nickname TEXT NOT NULL, sync TEXT NOT NULL, count INTEGER NOT NULL,
  synced_at TEXT NOT NULL, avatar BLOB);
CREATE TABLE IF NOT EXISTS exchanges (
  receiver INTEGER NOT NULL, sender INTEGER NOT NULL,
  voided INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (receiver, sender));
CREATE TABLE IF NOT EXISTS awards (
  no INTEGER NOT NULL, award TEXT NOT NULL, at TEXT NOT NULL,
  PRIMARY KEY (no, award));
CREATE TABLE IF NOT EXISTS solves (
  no INTEGER NOT NULL, challenge TEXT NOT NULL, points INTEGER NOT NULL,
  at TEXT NOT NULL, PRIMARY KEY (no, challenge));
"""


class HttpError(Exception):
    def __init__(self, status, message):
        super().__init__(message)
        self.status = status


def now():
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def nickname(card):
    return card[4:20].split(b"\0")[0].decode(errors="replace")


def short_text(value):
    """fw y exported_at del .json: texto corto o nada."""
    return value[:40] if isinstance(value, str) else None


class Backend:
    def __init__(self, db, master=None, macs=None, flags=None, staff_token=None,
                 dev=False):
        self.db_path = db
        self.master = master
        self.macs = macs or {}
        self.flags = flags or {}
        self.staff_token = staff_token
        self.dev = dev
        with closing(self.db()) as db:
            db.execute("PRAGMA journal_mode=WAL")
            db.executescript(SCHEMA)

    # ponytail: una conexión por petición; SQLite serializa las escrituras,
    # basta para 400 badges (medir en F6.8 antes de cambiar de base).
    def db(self):
        db = sqlite3.connect(self.db_path, timeout=10, isolation_level=None)
        db.row_factory = sqlite3.Row
        return db

    def write(self, fn):
        """Corre fn(db) en una transacción que bloquea desde el inicio."""
        with closing(self.db()) as db:
            db.execute("BEGIN IMMEDIATE")
            try:
                result = fn(db)
            except BaseException:
                db.execute("ROLLBACK")
                raise
            db.execute("COMMIT")
            return result

    def master_for(self, provisioned):
        if provisioned:
            if self.master is None:
                raise HttpError(503, "el servidor no tiene la clave maestra")
            return self.master
        if not self.dev:
            raise HttpError(400, "badge sin provisionar")
        return identity.DEV_MASTER

    def check(self, raw):
        """Exportación ALBM -> (cabecera, entradas con status/ok)."""
        header, entries = va.parse_album(raw)
        master = self.master_for(header["provisioned"])
        no = header["no"]
        if not self.dev and self.macs.get(no) != header["mac"]:
            raise HttpError(400, f"la MAC no corresponde al dorsal #{no}")
        macs = dict(self.macs)
        macs[no] = header["mac"]
        mine = va.verify(header, entries, master, macs,
                         header["mac"] if self.dev else None)
        if mine != "OK":
            raise HttpError(400, "tu estampa no tiene una firma válida")
        return header, entries

    # ---------------- API pública ----------------

    def post_album(self, body):
        if not body.lstrip().startswith(b"{"):
            raise HttpError(400, "se esperaba el .json de la sincronización")
        try:
            raw = va.load_export(body)
            doc = json.loads(body)
            avatar = doc.get("avatar")
            if avatar is not None:
                avatar = base64.b64decode(avatar, validate=True)
                if len(avatar) != AVATAR_BYTES:
                    raise ValueError(f"el avatar mide {AVATAR_BYTES} B")
        except (ValueError, TypeError, binascii.Error) as e:
            raise HttpError(400, str(e)) from None
        header, entries = self.check(raw)
        no = header["no"]
        # Las especiales (F5.5) no son intercambios: no van al ranking.
        verified = {e["no"] for e in entries
                    if e["ok"] and e["type"] == va.ATTENDEE}
        sync = va.to_json(raw, short_text(doc.get("fw")),
                          short_text(doc.get("exported_at")))

        def save(db):
            old = {r[0] for r in db.execute(
                "SELECT sender FROM exchanges WHERE receiver = ?", (no,))}
            if not old <= verified:
                raise HttpError(409, f"al álbum le faltan {len(old - verified)} "
                                "estampas de tu sincronización anterior; "
                                "pide ayuda al staff")
            db.execute(
                "INSERT INTO badges VALUES (?, ?, ?, ?, ?, ?, ?, ?) "
                "ON CONFLICT (no) DO UPDATE SET mac = excluded.mac, "
                "provisioned = excluded.provisioned, nickname = excluded.nickname, "
                "sync = excluded.sync, count = excluded.count, "
                "synced_at = excluded.synced_at, "
                "avatar = COALESCE(excluded.avatar, avatar)",
                (no, header["mac"].hex(":").upper(), header["provisioned"],
                 nickname(header["card"]), sync, len(entries), now(), avatar))
            db.executemany("INSERT OR IGNORE INTO exchanges (receiver, sender) "
                           "VALUES (?, ?)", [(no, s) for s in verified])

        self.write(save)
        return {"verified": len(verified), "count": len(entries)}

    def get_album(self, no, bits, tag):
        with closing(self.db()) as db:
            row = db.execute("SELECT * FROM badges WHERE no = ?",
                             (no,)).fetchone()
            if row is None:
                raise HttpError(404, "este badge aún no sincroniza su álbum")
            mac = identity.parse_mac(row["mac"])
            text = f"/A/{no}/{bits.upper()}/{tag.upper()}"
            try:
                ok = va.verify_qr(text, self.master_for(row["provisioned"]),
                                  mac)[2]
            except ValueError:
                ok = False
            if not ok:
                raise HttpError(403, "el código QR no es válido")
            doc = json.loads(row["sync"])
            _, entries = va.parse_album(base64.b64decode(doc["albm"]))
            wanted = {no} | {e["no"] for e in entries if e["type"] == va.ATTENDEE}
            doc["avatars"] = {
                str(r["no"]): base64.b64encode(r["avatar"]).decode()
                for r in db.execute("SELECT no, avatar FROM badges "
                                    "WHERE avatar IS NOT NULL")
                if r["no"] in wanted}
        return doc

    def get_ranking(self, limit=50):
        with closing(self.db()) as db:
            def rows(sql):
                return [dict(r) for r in db.execute(sql, (limit,))]
            return {
                "exchanges": rows(
                    "SELECT receiver AS badge_no, nickname, COUNT(*) AS verified "
                    "FROM exchanges LEFT JOIN badges ON no = receiver "
                    "WHERE NOT voided GROUP BY receiver "
                    "ORDER BY verified DESC, receiver LIMIT ?"),
                "flags": rows(
                    "SELECT s.no AS badge_no, nickname, COUNT(*) AS solved, "
                    "SUM(points) AS points, MAX(at) AS last FROM solves s "
                    "LEFT JOIN badges b ON b.no = s.no GROUP BY s.no "
                    "ORDER BY points DESC, last, s.no LIMIT ?"),
                "awards": rows(
                    "SELECT a.no AS badge_no, nickname, award FROM awards a "
                    "LEFT JOIN badges b ON b.no = a.no ORDER BY at DESC, a.rowid DESC LIMIT ?"),
            }

    def post_flag(self, body):
        doc = self.json_body(body)
        no, flag = doc.get("badge_no"), doc.get("flag")
        if not isinstance(no, int) or not isinstance(flag, str):
            raise HttpError(400, "faltan badge_no o flag")
        digest = hashlib.sha256(flag.strip().encode()).hexdigest()
        match = [cid for cid, c in self.flags.items()
                 if hmac.compare_digest(digest, c["sha256"].lower())]
        if not match:
            raise HttpError(400, "flag incorrecta")
        cid = match[0]

        def save(db):
            if not db.execute("SELECT 1 FROM badges WHERE no = ?",
                              (no,)).fetchone():
                raise HttpError(404, "sincroniza tu álbum antes de mandar flags")
            return db.execute(
                "INSERT OR IGNORE INTO solves VALUES (?, ?, ?, ?)",
                (no, cid, self.flags[cid].get("points", 1), now())).rowcount

        new = self.write(save)
        return {"challenge": cid, "name": self.flags[cid].get("name", cid),
                "new": bool(new)}

    # ---------------- staff ----------------

    def staff_progress(self):
        with closing(self.db()) as db:
            return {"badges": [dict(r) for r in db.execute(
                "SELECT no AS badge_no, nickname, count, synced_at, "
                "avatar IS NOT NULL AS avatar, "
                "(SELECT COUNT(*) FROM exchanges WHERE receiver = no "
                " AND NOT voided) AS verified, "
                "(SELECT COUNT(*) FROM exchanges WHERE receiver = no "
                " AND voided) AS voided, "
                "(SELECT COUNT(*) FROM solves s WHERE s.no = b.no) AS flags, "
                "(SELECT group_concat(award, ', ') FROM awards a "
                " WHERE a.no = b.no) AS awards "
                "FROM badges b ORDER BY no")]}

    def staff_badge(self, no):
        with closing(self.db()) as db:
            row = db.execute("SELECT * FROM badges WHERE no = ?",
                             (no,)).fetchone()
            voided = {r[0] for r in db.execute(
                "SELECT sender FROM exchanges WHERE receiver = ? AND voided",
                (no,))}
            awards = [dict(r) for r in db.execute(
                "SELECT award, at FROM awards WHERE no = ? ORDER BY at", (no,))]
            solves = [dict(r) for r in db.execute(
                "SELECT challenge, points, at FROM solves WHERE no = ? "
                "ORDER BY at", (no,))]
        out = {"badge_no": no, "awards": awards, "flags": solves, "synced": False}
        if row is None:
            return out
        raw = base64.b64decode(json.loads(row["sync"])["albm"])
        try:
            _, entries = self.check(raw)
        except HttpError as e:  # p. ej. ya no está la clave maestra
            raise HttpError(500, f"no se pudo verificar la sync: {e}") from None
        out.update(synced=True, nickname=row["nickname"], mac=row["mac"],
                   provisioned=bool(row["provisioned"]),
                   synced_at=row["synced_at"], avatar=row["avatar"] is not None,
                   entries=[{"order": e["order"], "type": e["type"],
                             "from": e["no"], "nickname": e["nick"],
                             "status": e["status"], "ok": e["ok"],
                             "voided": e["ok"] and e["no"] in voided}
                            for e in entries])
        return out

    def staff_action(self, action, body):
        doc = self.json_body(body)
        no = doc.get("badge_no")
        if not isinstance(no, int):
            raise HttpError(400, "falta badge_no")
        award, sender = doc.get("award"), doc.get("from")
        if action in ("grant", "revoke") and not (
                isinstance(award, str) and AWARD_RE.fullmatch(award)):
            raise HttpError(400, "premio inválido (1–32 letras, números, "
                            "espacio o .:#-)")
        if action in ("void", "restore") and not isinstance(sender, int):
            raise HttpError(400, "falta from (dorsal del emisor)")
        sql = {
            "grant": [("INSERT OR IGNORE INTO awards VALUES (?, ?, ?)",
                       (no, award, now()))],
            "revoke": [("DELETE FROM awards WHERE no = ? AND award = ?",
                        (no, award))],
            "void": [("UPDATE exchanges SET voided = 1 "
                      "WHERE receiver = ? AND sender = ?", (no, sender))],
            "restore": [("UPDATE exchanges SET voided = 0 "
                         "WHERE receiver = ? AND sender = ?", (no, sender))],
            "drop-avatar": [("UPDATE badges SET avatar = NULL WHERE no = ?",
                             (no,))],
            "reset": [("DELETE FROM exchanges WHERE receiver = ?", (no,)),
                      ("DELETE FROM badges WHERE no = ?", (no,))],
        }.get(action)
        if sql is None:
            raise HttpError(404, "acción desconocida")
        changed = self.write(lambda db: sum(db.execute(q, p).rowcount
                                            for q, p in sql))
        return {"changed": changed}

    # ---------------- WSGI ----------------

    @staticmethod
    def json_body(body):
        try:
            doc = json.loads(body)
        except ValueError:
            raise HttpError(400, "JSON inválido") from None
        if not isinstance(doc, dict):
            raise HttpError(400, "se esperaba un objeto JSON")
        return doc

    def staff_ok(self, environ):
        auth = environ.get("HTTP_AUTHORIZATION", "")
        return bool(self.staff_token) and hmac.compare_digest(
            auth.encode(), f"Bearer {self.staff_token}".encode())

    def route(self, method, path, environ, body):
        if path == "/api/album" and method == "POST":
            return self.post_album(body)
        m = QR_PATH.fullmatch(path)
        if m and method == "GET":
            return self.get_album(int(m[1]), m[2], m[3])
        if path == "/api/ranking" and method == "GET":
            return self.get_ranking()
        if path == "/api/flag" and method == "POST":
            return self.post_flag(body)
        if path.startswith("/api/staff/"):
            if not self.staff_ok(environ):
                raise HttpError(401, "token de staff inválido")
            sub = path[len("/api/staff/"):]
            if sub == "badges" and method == "GET":
                return self.staff_progress()
            m = re.fullmatch(r"badge/(\d{1,5})", sub)
            if m and method == "GET":
                return self.staff_badge(int(m[1]))
            if method == "POST":
                return self.staff_action(sub, body)
        raise HttpError(404, "no existe")

    def __call__(self, environ, start_response):
        method = environ["REQUEST_METHOD"]
        path = environ.get("PATH_INFO", "/")
        page = PAGES.get(path) or ("web/album/index.html"
                                   if path.startswith("/A/") else None)
        if page and method == "GET":
            data = (ROOT / page).read_bytes()
            start_response("200 OK", [("Content-Type", "text/html; charset=utf-8"),
                                      ("Content-Length", str(len(data)))])
            return [data]
        try:
            size = int(environ.get("CONTENT_LENGTH") or 0)
            if size > MAX_BODY:
                raise HttpError(413, "demasiado grande")
            body = environ["wsgi.input"].read(size) if size else b""
            status, reply = 200, self.route(method, path, environ, body)
        except HttpError as e:
            status, reply = e.status, {"error": str(e)}
        except ValueError as e:  # exportación mal formada
            status, reply = 400, {"error": str(e)}
        data = json.dumps(reply, ensure_ascii=False).encode()
        start_response(f"{status} {_REASONS.get(status, 'Error')}", [
            ("Content-Type", "application/json; charset=utf-8"),
            ("Content-Length", str(len(data))),
            ("Cache-Control", "no-store"),
            ("X-Content-Type-Options", "nosniff")])
        return [data]


_REASONS = {200: "OK", 400: "Bad Request", 401: "Unauthorized",
            403: "Forbidden", 404: "Not Found", 409: "Conflict",
            413: "Payload Too Large", 500: "Internal Server Error",
            503: "Service Unavailable"}


class ThreadingServer(ThreadingMixIn, WSGIServer):
    daemon_threads = True


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[1])
    parser.add_argument("--db", default="bb26.sqlite")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8000)
    parser.add_argument("--macs", help="CSV no,mac de la provisión")
    parser.add_argument("--flags", help="JSON de los retos (sha256 de cada flag)")
    parser.add_argument("--dev", action="store_true",
                        help="aceptar badges sin provisionar (DEV_MASTER)")
    args = parser.parse_args()
    master = os.environ.get("BB26_MASTER")
    if not master and not args.dev:
        parser.error("falta BB26_MASTER (o usa --dev)")
    macs = va.read_macs(argparse.Namespace(macs=args.macs, mac=[]))
    flags = json.loads(Path(args.flags).read_text()) if args.flags else {}
    app = Backend(args.db, bytes.fromhex(master) if master else None, macs,
                  flags, os.environ.get("BB26_STAFF_TOKEN"), args.dev)
    print(f"http://{args.host}:{args.port}/ ({len(macs)} MAC, {len(flags)} "
          f"flags{', dev' if args.dev else ''})", file=sys.stderr)
    make_server(args.host, args.port, app,
                server_class=ThreadingServer).serve_forever()


if __name__ == "__main__":
    sys.exit(main())
