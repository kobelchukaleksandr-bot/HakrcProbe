#!/usr/bin/env bash
set -euo pipefail

# HakrcProbe simulator install helper (Debian/Ubuntu).
# Usage:
#   bash tools/install_simulator.sh qemu
#   bash tools/install_simulator.sh renode

MODE="${1:-qemu}"

if [[ "${MODE}" == "qemu" ]]; then
  echo "[*] Installing QEMU ARM system emulator..."
  sudo apt update
  sudo apt install -y qemu-system-arm qemu-system-misc
  echo "[ok] $(qemu-system-arm --version | head -1)"
  echo
  echo "NOTE: STM32F405 USB OTG is not fully emulated in stock QEMU."
  echo "      Good for basic CPU/firmware boot tests, not full USB CDC."
elif [[ "${MODE}" == "renode" ]]; then
  echo "[*] Installing Renode (portable package)..."
  sudo apt update
  sudo apt install -y wget mono-complete policykit-1 screen uml-utilities gtk-sharp2 libc6-dev
  VER="1.15.3"
  DEB="renode_${VER}_amd64.deb"
  URL="https://github.com/renode/renode/releases/download/v${VER}/${DEB}"
  TMP="$(mktemp -d)"
  trap 'rm -rf "${TMP}"' EXIT
  wget -O "${TMP}/${DEB}" "${URL}"
  sudo apt install -y "${TMP}/${DEB}"
  echo "[ok] $(renode --version | head -1 || echo renode installed)"
  echo
  echo "NOTE: Renode is better for STM32F4 peripheral modeling; USB CDC still needs platform setup."
else
  echo "Usage: bash tools/install_simulator.sh [qemu|renode]" >&2
  exit 2
fi
