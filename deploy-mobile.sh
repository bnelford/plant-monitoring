#!/usr/bin/env bash
set -euo pipefail

# ─── Configuration ──────────────────────────────────────────────
PROJECT="mobile/PlantMonitor.xcodeproj"
SCHEME="PlantMonitor"

# List all connected iOS devices (iPhone + iPad)
DEVICES=$(devicectl list devices 2>/dev/null | grep -iE "iphone|ipad" || true)

if [ -z "$DEVICES" ]; then
  echo "No iOS devices found. Plug one in via USB."
  exit 1
fi

# Extract UUIDs (format: 8-4-4-4-12 hex)
UUIDS=$(echo "$DEVICES" | grep -oE '[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}')

DEVICE_COUNT=$(echo "$UUIDS" | wc -l | tr -d ' ')

if [ "$DEVICE_COUNT" -eq 1 ]; then
  DEVICE_ID=$(echo "$UUIDS")
  echo "Using: $DEVICE_ID"
elif [ -n "${1:-}" ]; then
  DEVICE_ID="$1"
  echo "Using: $DEVICE_ID"
else
  echo "Connected devices:"
  i=1
  while IFS= read -r uuid; do
    # Get model name: text after last "paired)" or "DDI)"
    model=$(echo "$DEVICES" | grep "$uuid" | sed 's/.*paired) //' | sed 's/.*DDI) //' | xargs)
    [ -z "$model" ] && model="iOS Device"
    echo "  $i. $model ($uuid)"
    i=$((i + 1))
  done <<< "$UUIDS"
  echo ""
  read -p "Choose device (1-$DEVICE_COUNT): " CHOICE
  DEVICE_ID=$(echo "$UUIDS" | sed -n "${CHOICE}p")
  if [ -z "$DEVICE_ID" ]; then
    echo "Invalid choice"
    exit 1
  fi
  echo "Using: $DEVICE_ID"
fi
echo ""

# ─── Build ──────────────────────────────────────────────────────
echo "Building for device..."
xcodebuild \
  -project "$PROJECT" \
  -scheme "$SCHEME" \
  -destination "id=$DEVICE_ID" \
  -configuration Debug \
  -derivedDataPath build \
  -allowProvisioningUpdates \
  build 2>&1 | tail -5

APP=$(find build/Build/Products/Debug-iphoneos -name "*.app" -maxdepth 1 | head -1)
if [ -z "$APP" ]; then
  echo "ERROR: Build failed — no .app found"
  exit 1
fi
echo "Build complete: $APP"
echo ""

# ─── Install ────────────────────────────────────────────────────
echo "Installing..."
devicectl device install app --device "$DEVICE_ID" "$APP"
echo ""
echo "Done. Open PlantMonitor on your device."
