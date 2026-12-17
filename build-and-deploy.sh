#!/usr/bin/env bash
set -euo pipefail

# ─── Configuration ──────────────────────────────────────────────
# Controllers to flash are read from controllers.txt (gitignored), one per
# line as "Name|IP". Copy controllers.txt.example to get started.
CONTROLLERS_FILE="${CONTROLLERS_FILE:-controllers.txt}"
if [ ! -f "$CONTROLLERS_FILE" ]; then
  echo "ERROR: $CONTROLLERS_FILE not found — copy controllers.txt.example and list your controllers"
  exit 1
fi
CONTROLLERS=()
while IFS= read -r line; do
  [[ -z "$line" || "$line" == \#* ]] && continue
  CONTROLLERS+=("$line")
done < "$CONTROLLERS_FILE"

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
