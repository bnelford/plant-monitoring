# Plant Monitoring System — Agent Guide

## Project structure

```
plant-monitoring.ino    Main ESP8266 firmware (Arduino)
platformio.ini          PlatformIO build config
secrets.h               Wi-Fi creds (gitignored, copy from secrets.h.example)
build-and-deploy.sh     Build + OTA flash all controllers

admin-ui/               Docker admin UI (Flask + zeroconf)
  app.py                Flask app, mDNS discovery, proxy routes
  static/index.html     SPA frontend (vanilla JS, no build step)
  Dockerfile            python:3.12-slim
  docker-compose.yml    host networking, port 8088

grafana/                Dashboard provisioning
mobile/                 iOS SwiftUI app (Bonjour discovery)

src/                    Symlink to repo root (PlatformIO needs it, gitignored)
.pio/                   PlatformIO build cache (gitignored)
```

## Build & deploy

```bash
# Build firmware (runs locally)
pio run

# OTA flash all controllers
./build-and-deploy.sh

# Flash a single controller
python3 ~/.platformio/packages/framework-arduinoespressif8266/tools/espota.py \
  -i <IP> -f .pio/build/d1_mini/firmware.bin -r
```

## Admin UI

```bash
# Deploy to beelink
./deploy-admin.sh

# Or manually:
scp admin-ui/static/index.html beelink-minipc-linux.local:~/plant-admin/static/
ssh beelink-minipc-linux.local "cd ~/plant-admin && docker compose build --no-cache && docker compose up -d"
```

## Key commands to run after changes

- **Firmware changes**: `pio run` to verify it compiles
- **Admin UI changes**: deploy to beelink (above), no build step
- **Mobile app changes**: `./deploy-mobile.sh` (requires iPhone connected via USB with Developer Mode enabled in Settings > Privacy & Security)
- **No linter or tests** are set up for the firmware or admin UI

## Architecture

### Firmware (ESP8266)

- Runs a web server on port 80 with two endpoints: `/metrics` (Prometheus) and `/api/*` (JSON)
- mDNS advertises `_plantmon._tcp` for zero-config discovery
- OTA via ArduinoOTA on UDP 4210 / TCP 8266
- EEPROM-persisted settings (threshold, duration, calibration, names)
- Non-blocking loop: LEDs update every 200ms, sensor/pump every 1s

### LED states (getLedState)

| State | Condition | LED |
|-------|-----------|-----|
| 1 | `greenLo <= m <= greenHi` | Solid green |
| 2 | `greenHi < m <= overHi` | Solid yellow |
| 3 | `m > overHi` | Solid red |
| 4 | `threshold <= m < greenLo` | Blink yellow 1Hz |
| 5 | `m < threshold` | Blink red 1Hz |
| 6 | fault | Blink yellow+red 2Hz |

Bands: `greenLo = threshold + tolerance`, `greenHi = threshold + bandwidth + tolerance`, `overHi = greenHi + tolerance`

### Admin UI

- Flask backend proxies all controller calls (works behind reverse proxy)
- Frontend is a single `index.html` with vanilla JS, no framework
- Auto-discovers controllers via mDNS, polls status every 5s
- Color bar shows moisture bands with caret for current reading

### Controllers on the network

| Name | IP | mDNS |
|------|----|------|
| Money Tree | 192.168.1.248 | eva |
| Elephant Foot Palm | 192.168.0.206 | wall_e |
| Areca Palm | 192.168.0.209 | moe |
| Ficus Fatteus | 192.168.0.114 | wall_a |
| Sago Palm | 192.168.0.57 | spr_a |
| Auto | 192.168.1.97 | auto (different firmware) |

## Conventions

- Firmware: Arduino-style C++, no external libraries beyond ESP8266 core
- Admin UI: vanilla JS in a single file, no npm/build tools
- Git tags: `v{major}.{minor}` (currently v6.1)
- Secrets: `secrets.h` is gitignored, never commit credentials
