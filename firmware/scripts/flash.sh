#!/usr/bin/env bash
#
# flash.sh — Compila y carga el firmware en el Badge BugCon 2026 (ESP32-S3)
#
# El badge se programa por el USB nativo del ESP32-S3 (Hardware CDC) con
# esptool, a través de arduino-cli. No hay convertidor USB-UART.
#
# Uso:
#   ./scripts/flash.sh                   # compila, autodetecta el puerto y carga
#   ./scripts/flash.sh -m                # carga y abre el monitor serie
#   ./scripts/flash.sh -n                # carga el último build sin recompilar
#   ./scripts/flash.sh -p /dev/ttyACM1   # fuerza un puerto
#   ./scripts/flash.sh -L 4 -m           # compila con logs de depuración y monitorea
#
# Opciones:
#   -p, --port <puerto>      Puerto serie del badge (autodetectado si se omite)
#   -m, --monitor            Abre el monitor serie tras cargar
#   -n, --no-build           No compila: usa los binarios de firmware/build/
#   -L, --log-level <0-4>    Nivel de log al compilar (0 = nada … 4 = debug)
#       --clean              Recompila desde cero
#   -v, --verbose            Salida detallada de compilación y carga
#   -y, --yes                No pide confirmación
#   -h, --help               Muestra esta ayuda
#
# Si la carga falla: mantén BOOT (SW2), pulsa RESET (SW3), suelta BOOT y
# vuelve a ejecutar el script.

set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

# --------------------------------------------------------------------------- #
# Opciones
# --------------------------------------------------------------------------- #
PORT=""
DO_MONITOR=0
NO_BUILD=0
LOG_LEVEL=""
CLEAN=0
VERBOSE=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    -p|--port)      PORT="${2:-}"
                    [[ -n "$PORT" ]] || die "-p/--port necesita un puerto."
                    shift 2 ;;
    -m|--monitor)   DO_MONITOR=1; shift ;;
    -n|--no-build)  NO_BUILD=1; shift ;;
    -L|--log-level) LOG_LEVEL="${2:-}"; shift 2 ;;
    --clean)        CLEAN=1; shift ;;
    -v|--verbose)   VERBOSE=1; shift ;;
    -y|--yes)       ASSUME_YES=1; shift ;;
    -h|--help)      usage; exit 0 ;;
    *) die "Opción desconocida: $1 (usa -h para ayuda)" ;;
  esac
done
check_log_level "$LOG_LEVEL"
if [[ $NO_BUILD -eq 1 && ( -n "$LOG_LEVEL" || $CLEAN -eq 1 ) ]]; then
  die "-n/--no-build es incompatible con -L/--log-level y --clean."
fi

# --------------------------------------------------------------------------- #
# Puerto serie
# --------------------------------------------------------------------------- #
# 1) Lo que arduino-cli reconozca como placa ESP32; 2) primer /dev/ttyACM*.
detect_port() {
  local p
  p="$(arduino-cli board list 2>/dev/null \
        | awk '$2 == "serial" && /esp32:esp32/ { print $1; exit }')"
  if [[ -n "$p" ]]; then echo "$p"; return; fi
  for p in /dev/ttyACM* /dev/ttyUSB* /dev/cu.usbmodem*; do
    [[ -e "$p" ]] && { echo "$p"; return; }
  done
  return 1
}

# En Linux, /dev/ttyACM* requiere pertenecer al grupo 'dialout' (o 'uucp').
ensure_serial_access() {
  local port="$1" grp
  [[ "$(uname -s)" == "Linux" && -e "$port" ]] || return 0
  [[ -r "$port" && -w "$port" ]] && return 0
  grp="$(stat -c '%G' "$port" 2>/dev/null || echo dialout)"
  warn "Sin permisos sobre $port (pertenece al grupo '$grp')."
  if ! id -nG | tr ' ' '\n' | grep -qx "$grp"; then
    warn "Tu usuario no está en el grupo '$grp'. Para arreglarlo:"
    printf '      sudo usermod -aG %s "$USER"   # luego cierra sesión y vuelve a entrar\n' "$grp" >&2
    if have sudo && confirm "¿Añadirte al grupo '$grp' ahora?"; then
      sudo usermod -aG "$grp" "$USER" \
        && warn "Hecho. CIERRA SESIÓN y vuelve a entrar para que aplique."
    fi
  fi
  die "No se puede acceder a $port."
}

bootloader_help() {
  printf '\n%s    Para entrar al bootloader del ESP32-S3:%s\n' "$C_BLD" "$C_RST" >&2
  printf '      1) Mantén pulsado BOOT (SW2)\n' >&2
  printf '      2) Pulsa y suelta RESET (SW3)\n' >&2
  printf '      3) Suelta BOOT y vuelve a ejecutar este script\n' >&2
  printf '    Tras cargar en modo bootloader, pulsa RESET para arrancar el firmware.\n\n' >&2
}

# --------------------------------------------------------------------------- #
# Flujo principal
# --------------------------------------------------------------------------- #
banner "Badge BugCon 2026 · Flasher" "ESP32-S3 · arduino-cli"

STEP_TOTAL=3
[[ $NO_BUILD -eq 0 ]] && STEP_TOTAL=$((STEP_TOTAL + 1))
[[ $DO_MONITOR -eq 1 ]] && STEP_TOTAL=$((STEP_TOTAL + 1))

step "Comprobando la toolchain"; ensure_toolchain

if [[ $NO_BUILD -eq 0 ]]; then
  step "Compilando '$SKETCH_NAME'"; compile_firmware "$LOG_LEVEL" "$CLEAN" "$VERBOSE"
else
  [[ -f "$BUILD_DIR/$SKETCH_NAME.ino.bin" ]] \
    || die "No hay build previo en $BUILD_DIR. Ejecuta sin -n o usa ./scripts/compile.sh"
  info "Usando build existente: $C_DIM$BUILD_DIR$C_RST"
fi

step "Detectando el badge"
if [[ -z "$PORT" ]]; then
  PORT="$(detect_port || true)"
  if [[ -z "$PORT" ]]; then
    err "No se detectó el badge. Conéctalo por USB o usa -p <puerto>."
    bootloader_help
    exit 1
  fi
fi
ok "Puerto: $PORT"
ensure_serial_access "$PORT"

step "Cargando el firmware"
confirm "¿Cargar '$SKETCH_NAME' en $PORT?" || die "Cancelado por el usuario."
UPLOAD_ARGS=(--profile "$PROFILE" -p "$PORT" --input-dir "$BUILD_DIR")
[[ $VERBOSE -eq 1 ]] && UPLOAD_ARGS+=(--verbose)
if ! arduino-cli upload "${UPLOAD_ARGS[@]}" "$SKETCH_DIR"; then
  err "Falló la carga en $PORT."
  bootloader_help
  exit 1
fi
ok "Firmware cargado en $PORT."

if [[ $DO_MONITOR -eq 1 ]]; then
  step "Monitor serie"
  # Tras el reset, el USB CDC se vuelve a enumerar: esperar a que reaparezca.
  for _ in 1 2 3 4 5 6 7 8 9 10; do
    [[ -e "$PORT" ]] && break
    sleep 0.5
  done
  [[ -e "$PORT" ]] || die "El puerto $PORT no reapareció. Abre el monitor a mano: arduino-cli monitor -p <puerto> -c baudrate=$SERIAL_BAUD"
  info "Abriendo $PORT a $SERIAL_BAUD baudios (Ctrl-C para salir)..."
  arduino-cli monitor -p "$PORT" -c "baudrate=$SERIAL_BAUD"
fi
