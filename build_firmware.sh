#!/bin/bash
# Build sketch va dong goi lai firmware vao firmware_windows/.
# Chay duoc tren macOS, Linux va Git Bash (Windows).
#   ./build_firmware.sh
# Tren Windows dung PowerShell thi chay build_firmware.ps1 (co them -Nap, -CaiDat).
set -e

cd "$(dirname "$0")"

if ! command -v arduino-cli >/dev/null 2>&1; then
  if [ -x "/c/Program Files/Arduino CLI/arduino-cli.exe" ]; then
    PATH="/c/Program Files/Arduino CLI:$PATH"
  else
    echo "Chua cai arduino-cli (macOS: brew install arduino-cli | Windows: winget install ArduinoSA.CLI)"
    exit 1
  fi
fi

# Thu muc du lieu cua arduino-cli: ~/Library/Arduino15 (Mac), ~/.arduino15 (Linux),
# %LOCALAPPDATA%\Arduino15 (Windows) - hoi thang arduino-cli cho chac
DATA_DIR="$(arduino-cli config get directories.data | tr -d '\r')"
if command -v cygpath >/dev/null 2>&1; then DATA_DIR="$(cygpath -u "$DATA_DIR")"; fi
ESP32_HW="$DATA_DIR/packages/esp32/hardware/esp32"
CORE_VER="$(ls "$ESP32_HW" 2>/dev/null | sort -V | tail -1)"
if [ -z "$CORE_VER" ]; then
  echo "Chua cai ESP32 core. Tren Windows chay: powershell -ExecutionPolicy Bypass -File .\\build_firmware.ps1 -CaiDat"
  exit 1
fi

echo "==> Dang build (ESP32 core $CORE_VER)..."
if [ ! -f ./sketch/secrets.h ]; then
  echo "LOI: chua co sketch/secrets.h (thong tin Firebase)."
  echo "     cp sketch/secrets.example.h sketch/secrets.h  roi dien host + secret."
  exit 1
fi
arduino-cli compile --fqbn esp32:esp32:esp32 --output-dir build ./sketch

echo "==> Dang dong goi vao firmware_windows/..."
mkdir -p firmware_windows
cp build/sketch.ino.merged.bin     firmware_windows/esp32_full_0x0.bin
cp build/sketch.ino.bootloader.bin firmware_windows/bootloader_0x1000.bin
cp build/sketch.ino.partitions.bin firmware_windows/partitions_0x8000.bin
cp build/sketch.ino.bin            firmware_windows/app_0x10000.bin
cp "$ESP32_HW/$CORE_VER/tools/partitions/boot_app0.bin" firmware_windows/boot_app0_0xe000.bin

echo ""
echo "XONG. Firmware moi trong firmware_windows/"
echo "  Cap nhat board (giu WiFi + the): nap app_0x10000.bin o dia chi 0x10000"
echo "  Nap board moi (xoa sach):        nap esp32_full_0x0.bin o dia chi 0x0"
