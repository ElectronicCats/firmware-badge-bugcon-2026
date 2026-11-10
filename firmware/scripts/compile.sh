#!/usr/bin/env bash
#
# compile.sh — Compila el firmware del Badge BugCon 2026 (ESP32-S3)
#
# Usa el perfil 'badge' de sketch.yaml (versión del core fijada) y deja los
# binarios en firmware/build/. flash.sh reutiliza esa compilación.
#
# Uso:
#   ./scripts/compile.sh                 # compila
#   ./scripts/compile.sh -L 4            # compila con logs de depuración
#   ./scripts/compile.sh --clean         # recompila desde cero
#   ./scripts/compile.sh --sdr           # variante con el receptor SDR
#   ./scripts/compile.sh -o ~/builds     # además copia los .bin a ~/builds
#
# Opciones:
#   -L, --log-level <0-4>    Nivel de log (0 = nada … 4 = debug). Por defecto, el de log.h
#   -o, --output <dir>       Copia la imagen completa (<sketch>.merged.bin, se graba
#                            en 0x0) y la de la aplicación (<sketch>.bin) a <dir>
#       --clean              Descarta la caché de compilación
#       --sdr                Incluye el receptor SDR (-DBADGE_SDR=1); no es el
#                            binario del evento
#   -v, --verbose            Salida detallada del compilador
#   -y, --yes                No pide confirmación
#   -h, --help               Muestra esta ayuda

set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

# --------------------------------------------------------------------------- #
# Opciones
# --------------------------------------------------------------------------- #
LOG_LEVEL=""
OUTPUT_DIR=""
CLEAN=0
VERBOSE=0
SDR=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    -L|--log-level) LOG_LEVEL="${2:-}"; shift 2 ;;
    -o|--output)    OUTPUT_DIR="${2:-}"
                    [[ -n "$OUTPUT_DIR" ]] || die "-o/--output necesita un directorio."
                    shift 2 ;;
    --clean)        CLEAN=1; shift ;;
    --sdr)          SDR=1; shift ;;
    -v|--verbose)   VERBOSE=1; shift ;;
    -y|--yes)       ASSUME_YES=1; shift ;;
    -h|--help)      usage; exit 0 ;;
    *) die "Opción desconocida: $1 (usa -h para ayuda)" ;;
  esac
done
check_log_level "$LOG_LEVEL"

# --------------------------------------------------------------------------- #
# Flujo principal
# --------------------------------------------------------------------------- #
banner "Badge BugCon 2026 · Compilar" "ESP32-S3 · arduino-cli"

STEP_TOTAL=2
[[ -n "$OUTPUT_DIR" ]] && STEP_TOTAL=3

step "Comprobando la toolchain"; ensure_toolchain
step "Compilando '$SKETCH_NAME'"; compile_firmware "$LOG_LEVEL" "$CLEAN" "$VERBOSE" "$SDR"

if [[ -n "$OUTPUT_DIR" ]]; then
  step "Exportando binarios"
  mkdir -p "$OUTPUT_DIR" || die "No se pudo crear $OUTPUT_DIR"
  for f in "$SKETCH_NAME.ino.merged.bin" "$SKETCH_NAME.ino.bin"; do
    [[ -f "$BUILD_DIR/$f" ]] || die "No se encontró $BUILD_DIR/$f"
    cp "$BUILD_DIR/$f" "$OUTPUT_DIR/"
    ok "$OUTPUT_DIR/$f"
  done
  info "Para grabar la imagen completa a mano (p. ej. con esptool o ESP Web Tools):"
  printf '      esptool --chip esp32s3 write-flash 0x0 %s\n' \
    "$OUTPUT_DIR/$SKETCH_NAME.ino.merged.bin"
fi
