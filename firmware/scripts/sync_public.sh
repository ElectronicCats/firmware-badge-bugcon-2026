#!/usr/bin/env bash
# Genera la rama pública: el historial de main sin firmware/, backend/ ni los
# archivos de tools/ que dependen del firmware. No hace push.
#
# Uso: firmware/scripts/sync_public.sh [directorio_de_trabajo]
# Variables: PRIV (origen, por defecto el repo privado), PUBLIC (destino sugerido).
set -euo pipefail

PRIV=${PRIV:-git@github.com:ElectronicCats/firmware-badge-bugcon-2026.git}
PUBLIC=${PUBLIC:-git@github.com:ElectronicCats/badge-bugcon-2026.git}
BASE=e946800c62b6d6ee79299bff182df93f6c2e7114   # main público al separar
OUT=${1:-$(mktemp -d)}

# Rutas que no se publican. Los archivos de tools/ son los que necesitan el firmware.
EXCLUDE=(
  firmware backend
  tools/agenda.py tools/fontgen.py tools/img2bitmap.py tools/ir_codes.py
  tools/villa_logos.py tools/sdr/Makefile tools/sdr/test_esdr_burst_proto.c
  tools/sdr/test_esdr_spectrum.c tools/sdr/test_osmosdr_port.c
  tools/test_agenda.py tools/test_battery.py tools/test_captive_dns.py
  tools/test_cup_link.py tools/test_game_engine.py tools/test_home_slots.py
  tools/test_img2bitmap.py tools/test_ir_codes.py tools/test_ir_import.py
  tools/test_ir_avatar.py tools/test_ir_remote.py tools/test_provision.py tools/test_theme_list.py
  tools/test_token_store.py tools/test_villa_logos.py tools/test_villa_tour.py
)
PATHS=(); for p in "${EXCLUDE[@]}"; do PATHS+=(--path "$p"); done

git clone -q "$PRIV" "$OUT/proj"
cd "$OUT/proj"
git branch -q base "$BASE"
git branch -q -f proj origin/main

# hardware/ y .github/ se editan en el público; el privado los borró después de
# SPLIT. La proyección ignora esos borrados para que el público los conserve.
SPLIT=3ba988bd59d664764edc2fd36f4ce2efe24a0ff9
KEEP=$(git ls-tree -r --name-only "$SPLIT" -- hardware .github | sed 's/.*/b"&",/' | tr -d '\n')
TREES=$(git rev-parse "$SPLIT:hardware" "$SPLIT:.github")

git filter-repo --force --quiet --refs base..proj "${PATHS[@]}" --invert-paths \
  --commit-callback "keep = {$KEEP}
commit.file_changes = [c for c in commit.file_changes if not (c.type == b'D' and c.filename in keep)]"

# Gate: nada excluido ni secretos en contenido, rutas o mensajes.
leak=$({
  git log proj -p -i -E -G'konami|golazo|morse' --format=%H
  git log proj -i -E --grep='konami|golazo|morse' --format=%H
  git log proj --name-only --format= | grep -E '^(firmware|backend)/' || true
  git log proj --name-only --format= | grep -x -F "$(printf '%s\n' "${EXCLUDE[@]}")" || true
})
[ -z "$leak" ] || { echo "ABORTA: la proyección filtra firmware o secretos" >&2; exit 1; }
git merge-base --is-ancestor "$BASE" proj || { echo "ABORTA: la proyección no parte de $BASE" >&2; exit 1; }
[ "$(git rev-parse proj:hardware proj:.github)" = "$TREES" ] ||
  { echo "ABORTA: la proyección cambia hardware/ o .github/ (se editan en el público)" >&2; exit 1; }

echo "Proyección: $(git rev-list --count base..proj) commits, tip $(git rev-parse proj)"
echo "Revisa y publica con:"
echo "  git -C $OUT/proj push $PUBLIC proj:refs/heads/feature/web-tools"
