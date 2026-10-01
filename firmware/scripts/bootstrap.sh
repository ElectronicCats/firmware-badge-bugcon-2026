#!/usr/bin/env bash
# Prepara el entorno para compilar el firmware del Badge BugCon 2026.
#
#   ./scripts/bootstrap.sh
#
# - Instala arduino-cli en ~/.local/bin si no está disponible.
# - Agrega el índice de placas de Espressif a la configuración de arduino-cli.
# - Instala el core esp32:esp32 en la versión fijada en sketch.yaml.
# - En Linux, avisa si el usuario no tiene permiso sobre los puertos serie.
#
# Es idempotente: se puede ejecutar varias veces sin efectos secundarios.

set -euo pipefail

FIRMWARE_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SKETCH_DIR="$FIRMWARE_DIR/badge_bugcon_2026"
ESP32_INDEX_URL="https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json"
INSTALL_DIR="${ARDUINO_CLI_INSTALL_DIR:-$HOME/.local/bin}"

info() { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m[!]\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31m[x]\033[0m %s\n' "$*" >&2; exit 1; }

# La versión del core sale de sketch.yaml para no duplicarla aquí.
CORE_VERSION="$(sed -n 's/.*platform: esp32:esp32 (\(.*\)).*/\1/p' "$SKETCH_DIR/sketch.yaml")"
[ -n "$CORE_VERSION" ] || die "No se encontró la versión de esp32:esp32 en sketch.yaml"

# --- arduino-cli -------------------------------------------------------------
if command -v arduino-cli >/dev/null 2>&1; then
    info "arduino-cli ya instalado: $(arduino-cli version)"
else
    command -v curl >/dev/null 2>&1 || die "Se necesita curl para instalar arduino-cli"
    info "Instalando arduino-cli en $INSTALL_DIR"
    mkdir -p "$INSTALL_DIR"
    curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh \
        | BINDIR="$INSTALL_DIR" sh
    case ":$PATH:" in *":$INSTALL_DIR:"*) ;; *)
        warn "$INSTALL_DIR no está en tu PATH. Agrega a tu ~/.bashrc o ~/.zshrc:"
        warn "  export PATH=\"$INSTALL_DIR:\$PATH\""
        export PATH="$INSTALL_DIR:$PATH" ;;
    esac
fi

# --- Configuración e índice de Espressif ------------------------------------
arduino-cli config init >/dev/null 2>&1 || true   # falla si ya existe; está bien

if arduino-cli config dump | grep -qF "$ESP32_INDEX_URL"; then
    info "Índice de Espressif ya configurado"
else
    info "Agregando índice de Espressif"
    arduino-cli config add board_manager.additional_urls "$ESP32_INDEX_URL"
fi

info "Actualizando índice de cores"
arduino-cli core update-index

# --- Core esp32:esp32 --------------------------------------------------------
installed="$(arduino-cli core list | awk '$1 == "esp32:esp32" { print $2 }')"
if [ "$installed" = "$CORE_VERSION" ]; then
    info "esp32:esp32@$CORE_VERSION ya instalado"
else
    [ -n "$installed" ] && info "esp32:esp32 instalado en $installed, se cambia a $CORE_VERSION"
    info "Instalando esp32:esp32@$CORE_VERSION (puede tardar varios minutos)"
    arduino-cli core install "esp32:esp32@$CORE_VERSION"
fi

# --- Permisos del puerto serie (Linux) ---------------------------------------
if [ "$(uname -s)" = "Linux" ]; then
    serial_group=""
    for g in dialout uucp; do
        getent group "$g" >/dev/null 2>&1 && { serial_group="$g"; break; }
    done
    if [ -n "$serial_group" ] && ! id -nG | tr ' ' '\n' | grep -qx "$serial_group"; then
        warn "Tu usuario no pertenece al grupo '$serial_group'; no podrás cargar firmware."
        warn "  sudo usermod -aG $serial_group \"\$USER\"   # y vuelve a iniciar sesión"
    fi
fi

info "Listo. Desde $FIRMWARE_DIR:"
cat <<EOF
    arduino-cli compile --profile badge badge_bugcon_2026
    arduino-cli upload  -p /dev/ttyACM0 badge_bugcon_2026
EOF
