#!/usr/bin/env bash
set -euo pipefail

# ─── Configuration ──────────────────────────────────────────────
# Controllers to flash. Format: "Name|IP"
CONTROLLERS=(
  "Money Tree|192.168.1.248"
  "Elephant Foot Palm|192.168.0.206"
  "Areca Palm|192.168.0.209"
  "Ficus Fatteus|192.168.0.114"
  "Sago Palm|192.168.0.57"
  "Monstera Thai Constellation|192.168.0.126"
)

ESPOTA="$HOME/.platformio/packages/framework-arduinoespressif8266/tools/espota.py"
FIRMWARE=".pio/build/d1_mini/firmware.bin"

# ─── Build ──────────────────────────────────────────────────────
echo "Building firmware..."
pio run 2>&1 | tail -3
if [ ! -f "$FIRMWARE" ]; then
  echo "ERROR: Build failed — no firmware binary found"
  exit 1
fi
echo "Build complete: $FIRMWARE ($(wc -c < "$FIRMWARE") bytes)"
echo ""

# ─── Deploy ─────────────────────────────────────────────────────
FAIL=0
for entry in "${CONTROLLERS[@]}"; do
  IFS='|' read -r name ip <<< "$entry"
  echo -n "  $name ($ip)... "
  if python3 "$ESPOTA" -i "$ip" -f "$FIRMWARE" -r 2>&1 | tr -d '\r' | grep -q "Done"; then
    echo "OK"
  else
    echo "FAILED"
    FAIL=$((FAIL + 1))
  fi
done

echo ""
if [ "$FAIL" -eq 0 ]; then
  echo "All ${#CONTROLLERS[@]} controllers flashed successfully."
else
  echo "WARNING: $FAIL of ${#CONTROLLERS[@]} controllers failed."
  exit 1
fi
