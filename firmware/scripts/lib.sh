# shellcheck shell=bash
#
# lib.sh — Funciones comunes de compile.sh y flash.sh (no se ejecuta solo).
#
# Define rutas, logging, verificación de la toolchain y la compilación del
# sketch con el perfil 'badge' de sketch.yaml.

# --------------------------------------------------------------------------- #
# Rutas y configuración
# --------------------------------------------------------------------------- #
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
FIRMWARE_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
SKETCH_NAME="badge_bugcon_2026"
SKETCH_DIR="$FIRMWARE_DIR/$SKETCH_NAME"
BUILD_DIR="$FIRMWARE_DIR/build"
PROFILE="badge"

# La versión del core y la velocidad del puerto serie salen de sus archivos
# de origen para no duplicarlas aquí.
CORE_VERSION="$(sed -n 's/.*platform: esp32:esp32 (\(.*\)).*/\1/p' "$SKETCH_DIR/sketch.yaml")"
SERIAL_BAUD="$(sed -n 's/.*SERIAL_BAUD *= *\([0-9]*\).*/\1/p' \
                 "$SKETCH_DIR/src/config/badge_config.h")"
SERIAL_BAUD="${SERIAL_BAUD:-115200}"

# --------------------------------------------------------------------------- #
# Colores / logging
# --------------------------------------------------------------------------- #
if [[ -t 1 ]]; then
  C_RED=$'\033[31m'; C_GRN=$'\033[32m'; C_YEL=$'\033[33m'
  C_BLU=$'\033[34m'; C_MAG=$'\033[35m'; C_CYN=$'\033[36m'
  C_BLD=$'\033[1m';  C_DIM=$'\033[2m';  C_RST=$'\033[0m'
else
  C_RED=""; C_GRN=""; C_YEL=""; C_BLU=""; C_MAG=""; C_CYN=""
  C_BLD=""; C_DIM=""; C_RST=""
fi

# Glifos Unicode si el locale es UTF-8; si no, equivalentes ASCII.
if [[ "${LC_ALL:-${LC_CTYPE:-${LANG:-}}}" == *[Uu][Tt][Ff]* ]]; then
  G_INFO="•"; G_OK="✓"; G_WARN="▲"; G_ERR="✗"; G_ARROW="➜"
  BX_H="─"; BX_TL="╭"; BX_TR="╮"; BX_BL="╰"; BX_BR="╯"; BX_V="│"
else
  G_INFO="*"; G_OK="+"; G_WARN="!"; G_ERR="x"; G_ARROW=">"
  BX_H="-"; BX_TL="+"; BX_TR="+"; BX_BL="+"; BX_BR="+"; BX_V="|"
fi

info()  { printf '%s%s%s %s\n' "$C_BLU" "$G_INFO" "$C_RST" "$*"; }
ok()    { printf '%s%s%s %s\n' "$C_GRN" "$G_OK"   "$C_RST" "$*"; }
warn()  { printf '%s%s%s %s\n' "$C_YEL" "$G_WARN" "$C_RST" "$*" >&2; }
err()   { printf '%s%s%s %s\n' "$C_RED" "$G_ERR"  "$C_RST" "$*" >&2; }
die()   { err "$*"; exit 1; }
have()  { command -v "$1" >/dev/null 2>&1; }

# Ancho útil de la terminal (acotado para que las cajas no queden enormes).
term_width() {
  local w="${COLUMNS:-0}"
  [[ "$w" -gt 0 ]] 2>/dev/null || w="$(tput cols 2>/dev/null || echo 80)"
  (( w > 72 )) && w=72
  (( w < 40 )) && w=40
  echo "$w"
}

# Repite una cadena (segura para glifos multibyte, a diferencia de `tr`).
repeat_str() {
  local n="$1" s="$2" out=""
  while (( n-- > 0 )); do out+="$s"; done
  printf '%s' "$out"
}

# Cabecera de sección: [n/N] Título.
STEP_CUR=0
STEP_TOTAL=0
step() {
  STEP_CUR=$((STEP_CUR + 1))
  printf '\n%s%s[%d/%d]%s %s%s%s\n' \
    "$C_BLD" "$C_CYN" "$STEP_CUR" "$STEP_TOTAL" "$C_RST" \
    "$C_BLD" "$*" "$C_RST"
}

# Banner en una caja: banner "<título>" "<subtítulo>"
banner() {
  local title="$1" sub="$2" inner line text style pad
  inner=$(( $(term_width) - 2 ))
  line="$(repeat_str "$inner" "$BX_H")"
  printf '%s%s%s%s%s\n' "$C_MAG" "$BX_TL" "$line" "$BX_TR" "$C_RST"
  for text in "$title" "$sub"; do
    [[ "$text" == "$title" ]] && style="$C_BLD" || style="$C_DIM"
    pad=$(( (inner - ${#text}) / 2 ))
    printf '%s%s%s%*s%s%s%s%*s%s%s%s\n' \
      "$C_MAG" "$BX_V" "$C_RST" "$pad" "" "$style" "$text" "$C_RST" \
      "$(( inner - ${#text} - pad ))" "" "$C_MAG" "$BX_V" "$C_RST"
  done
  printf '%s%s%s%s%s\n' "$C_MAG" "$BX_BL" "$line" "$BX_BR" "$C_RST"
}

ASSUME_YES=0
confirm() {
  [[ $ASSUME_YES -eq 1 ]] && return 0
  local reply
  printf '%s%s%s %s %s[s/N]%s ' \
    "$C_YEL" "$G_ARROW" "$C_RST" "$1" "$C_DIM" "$C_RST" >&2
  read -r reply
  [[ "$reply" =~ ^([sS]|[yY])$ ]]
}

# Muestra la cabecera de comentarios del script que llama como ayuda.
usage() { awk 'NR>1 && /^#/ {sub(/^# ?/, ""); print; next} NR>1 {exit}' "$0"; }

# --------------------------------------------------------------------------- #
# Toolchain
# --------------------------------------------------------------------------- #
# Verifica arduino-cli y el core esp32:esp32 en la versión de sketch.yaml.
# Si falta algo, delega en bootstrap.sh (idempotente).
ensure_toolchain() {
  [[ -n "$CORE_VERSION" ]] || die "No se encontró la versión de esp32:esp32 en sketch.yaml"
  export PATH="$HOME/.local/bin:$PATH"
  local installed=""
  if have arduino-cli; then
    installed="$(arduino-cli core list 2>/dev/null | awk '$1 == "esp32:esp32" { print $2 }')"
  fi
  if [[ "$installed" == "$CORE_VERSION" ]]; then
    ok "arduino-cli $(arduino-cli version | awk '{print $3}') · esp32:esp32@$CORE_VERSION"
    return
  fi
  if ! have arduino-cli; then
    warn "arduino-cli no está instalado."
  else
    warn "Falta esp32:esp32@$CORE_VERSION (instalado: ${installed:-ninguno})."
  fi
  confirm "¿Ejecutar scripts/bootstrap.sh para preparar la toolchain?" \
    || die "Toolchain incompleta. Ejecuta ./scripts/bootstrap.sh"
  "$SCRIPT_DIR/bootstrap.sh"
}

# --------------------------------------------------------------------------- #
# Compilación
# --------------------------------------------------------------------------- #
# compile_firmware <log_level|""> <clean 0|1> <verbose 0|1> [sdr 0|1]
# Deja los binarios (.bin, .merged.bin, .elf, …) en $BUILD_DIR.
compile_firmware() {
  local log_level="$1" clean="$2" verbose="$3" sdr="${4:-0}"
  local args=(--profile "$PROFILE" --output-dir "$BUILD_DIR") defines=""
  # build.defines (vacío en el core) en lugar de build.extra_flags: sobrescribir
  # este último borraría los flags de USB CDC que pone el core para el ESP32-S3.
  [[ -n "$log_level" ]] && defines+=" -DBADGE_LOG_LEVEL=$log_level"
  [[ "$sdr" -eq 1 ]] && defines+=" -DBADGE_SDR=1"
  [[ -n "$defines" ]] && args+=(--build-property "build.defines=${defines# }")
  [[ "$clean" -eq 1 ]] && args+=(--clean)
  [[ "$verbose" -eq 1 ]] && args+=(--verbose)

  info "Perfil: $C_DIM$PROFILE$C_RST · log: $C_DIM${log_level:-por defecto}$C_RST$([[ "$sdr" -eq 1 ]] && echo " · SDR")"
  mkdir -p "$BUILD_DIR"
  arduino-cli compile "${args[@]}" "$SKETCH_DIR" || die "Falló la compilación."
  ok "Compilación correcta → $C_DIM$BUILD_DIR$C_RST"
}

# Valida el nivel de log (0 = nada … 4 = debug).
check_log_level() {
  [[ -z "$1" || "$1" =~ ^[0-4]$ ]] || die "Nivel de log inválido: '$1' (usa 0-4)."
}
