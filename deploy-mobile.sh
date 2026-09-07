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

# Count devices
DEVICE_COUNT=$(echo "$DEVICES" | wc -l | tr -d ' ')

if [ "$DEVICE_COUNT" -eq 1 ]; then
  # Only one device — use it automatically
  DEVICE_ID=$(echo "$DEVICES" | awk '{print $3}')
  DEVICE_NAME=$(echo "$DEVICES" | awk '{print $1}')
  echo "Using: $DEVICE_NAME ($DEVICE_ID)"
elif [ -n "${1:-}" ]; then
  # Device ID passed as argument
  DEVICE_ID="$1"
  DEVICE_NAME=$(echo "$DEVICES" | grep "$DEVICE_ID" | awk '{print $1}' || echo "Unknown")
  echo "Using: $DEVICE_NAME ($DEVICE_ID)"
else
  # Multiple devices — let user choose
  echo "Connected devices:"
  echo "$DEVICES" | awk '{print NR". "$1" ("$3")"}'
  echo ""
  read -p "Choose device (1-$DEVICE_COUNT): " CHOICE
  DEVICE_ID=$(echo "$DEVICES" | sed -n "${CHOICE}p" | awk '{print $3}')
  DEVICE_NAME=$(echo "$DEVICES" | sed -n "${CHOICE}p" | awk '{print $1}')
  if [ -z "$DEVICE_ID" ]; then
    echo "Invalid choice"
    exit 1
  fi
  echo "Using: $DEVICE_NAME ($DEVICE_ID)"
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
  build 2>&1 | tail -3

APP=$(find build/Build/Products/Debug-iphoneos -name "*.app" -maxdepth 1 | head -1)
if [ -z "$APP" ]; then
  echo "ERROR: Build failed — no .app found"
  exit 1
fi
echo "Build complete: $APP"
echo ""

# ─── Install ────────────────────────────────────────────────────
echo "Installing on $DEVICE_NAME..."
devicectl device install app --device "$DEVICE_ID" "$APP"
echo ""
echo "Done. Open PlantMonitor on your $DEVICE_NAME."
