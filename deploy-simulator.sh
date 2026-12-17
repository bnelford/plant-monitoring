#!/usr/bin/env bash
set -euo pipefail

# ─── Configuration ──────────────────────────────────────────────
PROJECT="mobile/PlantMonitor.xcodeproj"
SCHEME="PlantMonitor"

# List all available iOS simulators
SIMS=$(xcrun simctl list devices available -j 2>/dev/null | python3 -c "
import json, sys
data = json.load(sys.stdin)
for runtime, devices in data.get('devices', {}).items():
    if 'iOS' in runtime:
        for dev in devices:
            if dev.get('isAvailable'):
                print(f\"{dev['udid']}|{dev['name']}\")
" 2>/dev/null || true)

if [ -z "$SIMS" ]; then
  echo "No iOS simulators found. Install them via Xcode > Settings > Platforms."
  exit 1
fi

# Build arrays of UUIDs and names
UUIDS=()
NAMES=()
while IFS='|' read -r uuid name; do
  [ -n "$uuid" ] && UUIDS+=("$uuid") && NAMES+=("$name")
done <<< "$SIMS"

SIM_COUNT=${#UUIDS[@]}

if [ "$SIM_COUNT" -eq 1 ]; then
  SIM_ID="${UUIDS[0]}"
  SIM_NAME="${NAMES[0]}"
  echo "Using: $SIM_NAME ($SIM_ID)"
elif [ -n "${1:-}" ]; then
  SIM_ID="$1"
  SIM_NAME="Unknown"
  for i in "${!UUIDS[@]}"; do
    [ "${UUIDS[$i]}" = "$SIM_ID" ] && SIM_NAME="${NAMES[$i]}" && break
  done
  echo "Using: $SIM_NAME ($SIM_ID)"
else
  echo "Available simulators:"
  for i in "${!UUIDS[@]}"; do
    echo "  $((i+1)). ${NAMES[$i]} (${UUIDS[$i]})"
  done
  echo ""
  read -p "Choose simulator (1-$SIM_COUNT): " CHOICE
  CHOICE=$((CHOICE - 1))
  if [ "$CHOICE" -lt 0 ] || [ "$CHOICE" -ge "$SIM_COUNT" ]; then
    echo "Invalid choice"
    exit 1
  fi
  SIM_ID="${UUIDS[$CHOICE]}"
  SIM_NAME="${NAMES[$CHOICE]}"
  echo "Using: $SIM_NAME ($SIM_ID)"
fi
echo ""

# ─── Boot simulator if needed ──────────────────────────────────
STATE=$(xcrun simctl list devices | grep "$SIM_ID" | grep -oE '\(booted\)|\(shutdown\)' || echo "(shutdown)")
if echo "$STATE" | grep -q "shutdown"; then
  echo "Booting simulator..."
  xcrun simctl boot "$SIM_ID" 2>/dev/null || true
  open -a Simulator
  sleep 3
fi

# ─── Build ──────────────────────────────────────────────────────
echo "Building for simulator..."
xcodebuild \
  -project "$PROJECT" \
  -scheme "$SCHEME" \
  -destination "platform=iOS Simulator,id=$SIM_ID" \
  -configuration Debug \
  -derivedDataPath build \
  -sdk iphonesimulator \
  build 2>&1 | tail -5

APP=$(find build/Build/Products/Debug-iphonesimulator -name "*.app" -maxdepth 1 | head -1)
if [ -z "$APP" ]; then
  echo "ERROR: Build failed — no .app found"
  exit 1
fi
echo "Build complete: $APP"
echo ""

# ─── Install & Launch ──────────────────────────────────────────
echo "Installing on $SIM_NAME..."
xcrun simctl install "$SIM_ID" "$APP"

BUNDLE_ID=$(defaults read "$APP/Info.plist" CFBundleIdentifier 2>/dev/null || echo "com.example.PlantMonitor")
echo "Launching..."
xcrun simctl launch "$SIM_ID" "$BUNDLE_ID"

echo ""
echo "Done. PlantMonitor is running on $SIM_NAME."
