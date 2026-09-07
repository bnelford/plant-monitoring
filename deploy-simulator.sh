#!/usr/bin/env bash
set -euo pipefail

# ─── Configuration ──────────────────────────────────────────────
PROJECT="mobile/PlantMonitor.xcodeproj"
SCHEME="PlantMonitor"

# List available iOS simulators
SIMS=$(xcrun simctl list devices available | grep -E "iPhone|iPad" || true)

if [ -z "$SIMS" ]; then
  echo "No iOS simulators found. Install them via Xcode > Settings > Platforms."
  exit 1
fi

SIM_COUNT=$(echo "$SIMS" | wc -l | tr -d '[:space:]')

if [ "$SIM_COUNT" -eq 1 ]; then
  SIM_ID=$(echo "$SIMS" | grep -oE '[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}')
  SIM_NAME=$(echo "$SIMS" | sed 's/(.*//' | xargs)
  echo "Using: $SIM_NAME ($SIM_ID)"
elif [ -n "${1:-}" ]; then
  SIM_ID="$1"
  SIM_NAME=$(echo "$SIMS" | grep "$SIM_ID" | sed 's/(.*//' | xargs || echo "Unknown")
  echo "Using: $SIM_NAME ($SIM_ID)"
else
  echo "Available simulators:"
  i=1
  while IFS= read -r line; do
    uuid=$(echo "$line" | grep -oE '[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}')
    name=$(echo "$line" | sed 's/(.*//' | xargs)
    echo "  $i. $name ($uuid)"
    i=$((i + 1))
  done <<< "$SIMS"
  echo ""
  read -p "Choose simulator (1-$SIM_COUNT): " CHOICE
  SIM_ID=$(echo "$SIMS" | sed -n "${CHOICE}p" | grep -oE '[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}')
  SIM_NAME=$(echo "$SIMS" | sed -n "${CHOICE}p" | sed 's/(.*//' | xargs)
  if [ -z "$SIM_ID" ]; then
    echo "Invalid choice"
    exit 1
  fi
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
  -quiet \
  build 2>&1 | tail -3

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

BUNDLE_ID=$(defaults read "$APP/Info.plist" CFBundleIdentifier 2>/dev/null || echo "com.Nelford.PlantMonitor")
echo "Launching..."
xcrun simctl launch "$SIM_ID" "$BUNDLE_ID"

echo ""
echo "Done. PlantMonitor is running on $SIM_NAME."
