#!/usr/bin/env bash
# builds & flashes the GPS device w/ plain ESP-IDF (no Arduino)
#
#   ./build_and_flash.sh                       build + flash
#   ./build_and_flash.sh --build-only          build only
#   ./build_and_flash.sh --monitor             build + flash + serial monitor
#   ./build_and_flash.sh --port /dev/ttyUSB0   explicit port
#
# 1st run is slow, it installs python 3.11 (pyenv, no root) & ESP-IDF (~1 GB). Wiring: see README.md
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ESP_IDF_DIR="${ESP_IDF_DIR:-$HOME/esp-idf}"
PYENV_ROOT="${PYENV_ROOT:-$HOME/.pyenv}"
PYTHON_VERSION="3.11.9"
IDF_BRANCH="v5.4"
export IDF_TARGET="esp32"

BUILD_ONLY=0
MONITOR=0
PORT=""

log() { printf '\033[36m[%s]\033[0m %s\n' "$(date +%H:%M:%S)" "$*"; }
die() { printf '\033[31m[ERROR]\033[0m %s\n' "$1" >&2; exit 1; }

while [[ $# -gt 0 ]]; do
  case "$1" in
    --build-only) BUILD_ONLY=1; shift ;;
    --monitor)    MONITOR=1; shift ;;
    --port)       PORT="${2:?--port needs a value, e.g. /dev/ttyUSB0}"; shift 2 ;;
    -h|--help)
      echo "Usage: $0 [--build-only] [--monitor] [--port /dev/ttyUSB0]"
      exit 0 ;;
    *) die "unknown option: $1" ;;
  esac
done

# ESP-IDF needs python 3.8-3.12, otherwise 3.11.9 is installed via pyenv
ensure_python_build_deps() {
  # only build-essential & libssl-dev r required
  local required=(build-essential libssl-dev)
  local optional=(libreadline-dev liblzma-dev libbz2-dev libncurses5-dev)
  local missing_req=() missing_opt=()
  for p in "${required[@]}"; do
    dpkg -s "$p" >/dev/null 2>&1 || missing_req+=("$p")
  done
  for p in "${optional[@]}"; do
    dpkg -s "$p" >/dev/null 2>&1 || missing_opt+=("$p")
  done

  if [[ ${#missing_req[@]} -gt 0 ]]; then
    log "Installing required python deps via apt: ${missing_req[*]} (will ask for sudo)..."
    sudo apt-get update
    sudo apt-get install -y "${missing_req[@]}"
  else
    log "Required python deps (build-essential, libssl-dev) already present."
  fi

  if [[ ${#missing_opt[@]} -gt 0 ]]; then
    log "Optional python deps missing (${missing_opt[*]}) - skipping; not needed for ESP-IDF."
  fi
}

ensure_python() {
  # prefer an installed 3.8-3.12
  local p ver
  for p in python3.12 python3.11 python3.10 python3.9 python3.8 python3; do
    command -v "$p" >/dev/null 2>&1 || continue
    ver=$("$p" -c 'import sys;print(sys.version_info.minor)' 2>/dev/null || true)
    if [[ "$ver" =~ [0-9]$ ]] && (( ver >= 8 && ver <= 12 )); then
      log "Using existing $p ($("$p" --version 2>&1))"
      export PATH="$(dirname "$(command -v "$p")"):$PATH"
      return 0
    fi
  done

  log "No python 3.8-3.12 found. Installing python $PYTHON_VERSION via pyenv (no root)..."
  ensure_python_build_deps
  if ! command -v pyenv >/dev/null 2>&1 && [[ ! -x "$PYENV_ROOT/bin/pyenv" ]]; then
    log "Installing pyenv..."
    curl -fsSL https://pyenv.run | bash
  fi
  export PATH="$PYENV_ROOT/bin:$PYENV_ROOT/shims:$PATH"
  hash -r
  if ! pyenv versions | grep -q "$PYTHON_VERSION"; then
    log "Installing python $PYTHON_VERSION (downloads ~40 MB, builds ~1 min)..."
    pyenv install "$PYTHON_VERSION"
  fi
  export PYENV_VERSION="$PYTHON_VERSION"
  export PATH="$PYENV_ROOT/bin:$PYENV_ROOT/shims:$PATH"
  hash -r
  log "Python ready: $(python3 --version)"
}

ensure_esp_idf() {
  if [[ ! -d "$ESP_IDF_DIR" ]]; then
    log "Cloning ESP-IDF $IDF_BRANCH into $ESP_IDF_DIR ..."
    git clone -b "$IDF_BRANCH" https://github.com/espressif/esp-idf.git "$ESP_IDF_DIR"
  fi

  # install.sh creates the SDK & venv in tools/python_env
  if [[ ! -d "$ESP_IDF_DIR/tools/python_env" ]]; then
    log "Installing ESP-IDF SDK + toolchain (first run, ~1 GB) ..."
    cd "$ESP_IDF_DIR"
    ./install.sh
    cd "$PROJECT_DIR"
  else
    log "ESP-IDF already installed at $ESP_IDF_DIR"
  fi
  source "$ESP_IDF_DIR/export.sh"
  log "idf.py ready: $(idf.py --version 2>/dev/null || echo n/a)"
}

detect_port() {
  for p in /dev/ttyUSB* /dev/ttyACM* /dev/ttyCH340*; do
    [[ -e "$p" ]] && { echo "$p"; return 0; }
  done
  return 1
}

ensure_python
ensure_esp_idf

if [[ -z "$PORT" ]]; then
  PORT="$(detect_port || true)"
  [[ -n "$PORT" ]] || die "No serial port found. Plug in the ESP32 or pass --port /dev/ttyUSB0"
fi
log "Serial port: $PORT"

cd "$PROJECT_DIR"

log "Building..."
idf.py build

if [[ $BUILD_ONLY -eq 0 ]]; then
  log "Flashing to $PORT ..."
  idf.py flash -p "$PORT"
  if [[ $MONITOR -eq 1 ]]; then
    log "Opening serial monitor (115200, Ctrl+C to quit)..."
    idf.py monitor -p "$PORT"
  fi
  log "Done."
fi
