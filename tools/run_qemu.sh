#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ELF="${1:-$ROOT/firmware/build/hakrcprobe.elf}"
if [[ ! -f "$ELF" ]]; then
  echo "ELF not found: $ELF" >&2
  echo "Build first: make -C firmware" >&2
  exit 1
fi
echo "[*] QEMU boot smoke: $ELF"
echo "[*] Machine: olimex-stm32-h405 (STM32F405). Exit with Ctrl-A X"
exec qemu-system-arm \
  -M olimex-stm32-h405 \
  -kernel "$ELF" \
  -nographic \
  -serial mon:stdio
