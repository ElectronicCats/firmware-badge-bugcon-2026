#!/usr/bin/env python3
"""
agenda.py — Programa del evento para la app agenda del badge.

Lee firmware/agenda.csv (UTF-8, lo llenan los organizadores) con las
columnas:
  dia      AAAA-MM-DD (del 2026-11-24 al 2026-11-27); vacío = por confirmar
  inicio   HH:MM en hora local (la de `TIME`); vacío = por confirmar
  fin      HH:MM, después de inicio; vacío = por confirmar
  sala     texto corto; vacío = "Sala por confirmar"
  ponente  obligatorio
  titulo   vacío = "Título por confirmar"
Una charla sin día, inicio o fin se muestra, pero nunca es la próxima.

Genera firmware/badge_bugcon_2026/src/services/agenda.cpp con las charlas
ordenadas por día y hora y los textos ya cortados para la pantalla de
200 px (fuente de 6 px: 32 caracteres por renglón). Solo usa la biblioteca
estándar; el .cpp generado se guarda en el repositorio.

Uso:
  ./tools/agenda.py --all     # regenera agenda.cpp
  ./tools/agenda.py --check   # falla si agenda.cpp no está al día
  ./tools/agenda.py           # lista el programa
"""
import csv
import datetime
import sys
import textwrap
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CSV = ROOT / "firmware/agenda.csv"
OUTPUT = ROOT / "firmware/badge_bugcon_2026/src/services/agenda.cpp"
COLUMNS = ["dia", "inicio", "fin", "sala", "ponente", "titulo"]
LINE = 32      # Caracteres por renglón del detalle (200 px / 6 px, con margen)
ROW = 30       # Renglón de la lista: la app pone "> " a la izquierda
DETAIL_LINES = 12  # Lo que cabe entre el título y las teclas
DAYS = ["Lun", "Mar", "Mié", "Jue", "Vie", "Sáb", "Dom"]
MONTHS = ["ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sep",
          "oct", "nov", "dic"]


def minutes(text, where):
    try:
        t = datetime.datetime.strptime(text, "%H:%M")
    except ValueError:
        raise SystemExit(f"{where}: hora inválida {text!r} (HH:MM)")
    return t.hour * 60 + t.minute


def read(path=CSV):
    """Charlas del CSV, ordenadas: las fijas por día y hora, luego el resto."""
    with open(path, encoding="utf-8", newline="") as f:
        reader = csv.DictReader(f)
        if reader.fieldnames != COLUMNS:
            raise SystemExit(f"{path.name}: columnas {reader.fieldnames}, "
                             f"se esperan {COLUMNS}")
        talks = []
        for n, r in enumerate(reader, start=2):
            where = f"{path.name}:{n}"
            r = {k: " ".join((v or "").split()) for k, v in r.items()}
            for k, v in r.items():
                try:
                    v.encode("latin-1")  # Lo que trae la fuente del badge
                except UnicodeEncodeError:
                    raise SystemExit(f"{where}: {k} con un carácter que la "
                                     f"fuente no tiene: {v!r}")
            if not r["ponente"]:
                raise SystemExit(f"{where}: falta el ponente")
            day = None
            if r["dia"]:
                try:
                    day = datetime.date.fromisoformat(r["dia"])
                except ValueError:
                    raise SystemExit(f"{where}: día inválido {r['dia']!r} "
                                     "(AAAA-MM-DD)")
            start = minutes(r["inicio"], where) if r["inicio"] else None
            end = minutes(r["fin"], where) if r["fin"] else None
            if start is not None and end is not None and end <= start:
                raise SystemExit(f"{where}: fin {r['fin']} no es después de "
                                 f"inicio {r['inicio']}")
            talks.append(dict(r, day=day, start=start, end=end))
    if not talks:
        raise SystemExit(f"{path.name}: sin charlas")
    fixed = [t for t in talks if scheduled(t)]
    rest = [t for t in talks if not scheduled(t)]
    return sorted(fixed, key=lambda t: (t["day"], t["start"])) + rest


def scheduled(t):
    return None not in (t["day"], t["start"], t["end"])


def hhmm(m):
    return f"{m // 60:02}:{m % 60:02}"


def row(t):
    day = DAYS[t["day"].weekday()] if t["day"] else "---"
    start = hhmm(t["start"]) if t["start"] is not None else "--:--"
    return f"{day} {start} {t['titulo'] or 'Título por confirmar'}"[:ROW]


def when(t):
    if not t["day"]:
        return "Día y hora por confirmar"
    day = f"{DAYS[t['day'].weekday()]} {t['day'].day} {MONTHS[t['day'].month - 1]}"
    if t["start"] is None or t["end"] is None:
        return f"{day}, hora por confirmar"
    return f"{day} {hhmm(t['start'])}-{hhmm(t['end'])}"


def detail(t):
    lines = ([when(t), t["sala"] or "Sala por confirmar", ""] +
             textwrap.wrap(t["ponente"], LINE) + [""] +
             textwrap.wrap(t["titulo"] or "Título por confirmar", LINE))
    if len(lines) > DETAIL_LINES:
        raise SystemExit(f"{t['ponente']}: el título no cabe en la "
                         f"pantalla ({len(lines)} > {DETAIL_LINES} renglones)")
    return "\n".join(lines)


def c_string(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"').replace(
        "\n", "\\n") + '"'


def generate(talks):
    out = [
        "/**\n"
        " * @file agenda.cpp\n"
        " * @brief Programa del evento.\n"
        " *\n"
        " * GENERADO por tools/agenda.py desde firmware/agenda.csv: no editar\n"
        " * a mano. Se cambia el CSV y se corre `./tools/agenda.py --all`.\n"
        " */\n"
        '#include "agenda.h"\n\n'
        "namespace agenda {\n\n"
        "// clang-format off\n"
        "const Talk TALKS[] = {\n"
    ]
    for t in talks:
        date = t["day"].year * 10000 + t["day"].month * 100 + t["day"].day \
            if scheduled(t) else 0
        start, end = (t["start"], t["end"]) if scheduled(t) else (0, 0)
        out.append(f"    {{{date}, {start}, {end}, {c_string(row(t))},\n"
                   f"     {c_string(detail(t))}}},\n")
    out.append("};\n"
               "// clang-format on\n"
               "const size_t COUNT = sizeof(TALKS) / sizeof(TALKS[0]);\n\n"
               "} // namespace agenda\n")
    return "".join(out)


def main(argv):
    talks = read()
    if argv == ["--all"]:
        OUTPUT.write_text(generate(talks), encoding="utf-8")
        print(f"{OUTPUT.relative_to(ROOT)}: {len(talks)} charlas")
    elif argv == ["--check"]:
        if OUTPUT.read_text(encoding="utf-8") != generate(talks):
            print(f"{OUTPUT.relative_to(ROOT)} no está al día: corre "
                  "./tools/agenda.py --all", file=sys.stderr)
            return 1
    elif not argv:
        for t in talks:
            print(f"{when(t):28} {t['sala'] or '?':12} {t['ponente']}: "
                  f"{t['titulo'] or '?'}")
    else:
        print(__doc__, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
