#!/usr/bin/env bash
set -euo pipefail

# ─── Configuration ──────────────────────────────────────────────
PROJECT="mobile/PlantMonitor.xcodeproj"
SCHEME="PlantMonitor"

# Auto-detect connected iPhone, or override with first argument
if [ -n "${1:-}" ]; then
  DEVICE_ID="$1"
else
  DEVICE_ID=$(devicectl list devices 2>/dev/null \
    | grep -i "iphone" \
    | awk '{print $3}' \
    | head -1)
  if [ -z "$DEVICE_ID" ]; then
    echo "No iPhone found. Plug one in or pass the device ID:"
    echo "  $0 <device-uuid>"
    exit 1
  fi
  echo "Detected iPhone: $DEVICE_ID"
fi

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
echo "Installing on device..."
devicectl device install app --device "$DEVICE_ID" "$APP"
echo ""
echo "Done. Open PlantMonitor on your iPhone."
