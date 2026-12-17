# 🌱 Plant Monitoring & Automated Watering System

[![CI](https://github.com/bnelford/plant-monitoring/actions/workflows/ci.yml/badge.svg)](https://github.com/bnelford/plant-monitoring/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/github/license/bnelford/plant-monitoring)](LICENSE)
[![Latest tag](https://img.shields.io/github/v/tag/bnelford/plant-monitoring?sort=semver)](https://github.com/bnelford/plant-monitoring/tags)
![ESP8266](https://img.shields.io/badge/ESP8266-Arduino-00979D?logo=arduino&logoColor=white)
![PlatformIO](https://img.shields.io/badge/build-PlatformIO-F5822A?logo=platformio&logoColor=white)
![iOS](https://img.shields.io/badge/iOS-SwiftUI-0D96F6?logo=swift&logoColor=white)

**[Try the admin UI demo →](https://bnelford.github.io/plant-monitoring/)** (simulated controllers, runs in your browser)

A closed-loop plant monitor built on the **ESP8266 / ESP8266MOD**. It reads a
soil-moisture sensor, drives a relay + pump to water automatically, exposes
[Prometheus](https://prometheus.io/) metrics and a web admin UI, supports
**remote firmware flashing over the air (OTA)**, and — since **v4.0** — shows
real-time moisture on an **on-board 3-LED status indicator** (red / yellow /
green) so you can check a plant at a glance without opening Grafana.

## Quick start

| I want to… | Do this |
|---|---|
| See the admin UI without hardware | Open the [live demo](https://bnelford.github.io/plant-monitoring/), or run `DEMO=1 python3 app.py` in `admin-ui/` |
| Build and flash a controller | Wire it up ([Wiring](#wiring)), copy `secrets.h.example` → `secrets.h`, then `pio run -t upload` ([Flashing](#flashing)) |
| Manage every controller on the LAN | `docker compose up -d` in `admin-ui/` on a Linux host ([admin-ui/README.md](admin-ui/README.md)) |
| Use the iOS app | Copy `mobile/Config/Local.xcconfig.example` → `Local.xcconfig` with your Team ID, then open `mobile/PlantMonitor.xcodeproj` |
| Graph history | Scrape `/metrics` with Prometheus; a Grafana dashboard is in [`grafana/`](grafana/) |

## Features

- **Soil moisture monitoring** via analog sensor (A0), mapped to 0–100%.
- **Automatic watering** through a relay + pump, with a 30s cooldown between cycles.
- **Pump safety watchdog** — hard 10s timeout that force-shuts the relay and
  disables the pump if something misbehaves (v3.1+).
- **Enable/disable toggle** for pump control, persisted to EEPROM (v3.1+).
- **On-board status LEDs** — solid green = ideal target band; solid yellow/red =
  mildly/severely over-watered; blinking yellow/red (1 Hz) = mildly/severely
  under-watered; yellow+red blink (2 Hz) on a pump fault (v4.0+).
- **Admin UI** (Docker app in `admin-ui/`) — configure plant name, hostname,
  threshold, watering duration; trigger pump; toggle pump/LED, for every controller
  on the LAN. (Before v5.0 this was an on-device `/admin` page.)
- **Prometheus metrics** (`/metrics`) — moisture, raw sensor ADC, sensor-fault flag,
  pump state, thresholds, counters, LED state.
- **Remote OTA firmware flash** with a per-device hostname (v3+).
- **EEPROM-persisted settings** (threshold, duration, names, sensor calibration) (v3+).
- **Wi-Fi auto-reconnect** — if the link drops, the device forces the pump OFF and
  automatically reconnects (no reboot needed).
- **Per-device sensor calibration** — dry/wet ADC reference values stored in EEPROM
  and adjustable from the admin UI, so swapping sensors needs no reflash.
- **Sensor wiring self-test** — detects an open (disconnected, raw≈1023) or shorted
  (raw≈0) moisture sensor; while faulted, automatic watering is suppressed and the
  fault LED blinks. Surfaced in the admin "Sensor Diagnostics" card, a **Test LEDs**
  button, and the `sensor_raw` / `sensor_fault` metrics.
- **JSON API + mDNS discovery (v5.0)** — controllers expose only `/metrics` and a JSON
  API (`/api/status`, `/api/config`, `/api/action`); they advertise via mDNS
  (`_plantmon._tcp.local`). A separate Docker admin UI discovers and manages all
  controllers on the LAN (multi-arch x86/ARM).
- **Native iOS app (v6.0)** — `mobile/` is a SwiftUI app that discovers controllers on
  the LAN via Bonjour (`_plantmon._tcp`) and talks to their JSON API directly for live
  status, configuration, and pump/LED actions.
- **Plant food tracking** — record feedings from the admin UI or iOS app; each plant
  has its own feeding interval and shows when it is next due or overdue.
- **Grafana dashboard** — provisioned dashboard in `grafana/` with fleet, moisture,
  pump and health panels.

## Versions

| Tag | Description |
|-----|-------------|
| [`v2.1`](../../releases/tag/v2.1) | Basic moisture reading, pump control, and web admin. |
| [`test1`](../../releases/tag/test1) | Experimental branch (removed pump cooldown). |
| [`v3`](../../releases/tag/v3) | Added OTA flashing + EEPROM settings + custom hostname. |
| [`v3.1`](../../releases/tag/v3.1) | Pump safety watchdog, enable/disable toggle, redesigned UI. |
| [`v4.0`](../../releases/tag/v4.0) | On-board 3-LED status indicator (red / yellow / green). |
| [`v4.1`](../../releases/tag/v4.1) | Expanded 6-state LED (solid over/under, 1 Hz under-blink, 2 Hz fault), Wi-Fi auto-reconnect, EEPROM calibration, animated admin LED. |
| [`v4.2`](../../releases/tag/v4.2) | Sensor wiring self-test (open/short → suppress auto-water + fault LED), `sensor_raw`/`sensor_fault` metrics, admin Sensor Diagnostics + Test LEDs, full MAC on admin, hostname tooltip. |
| [`v5.0`](../../releases/tag/v5.0) | Controllers now serve only `/metrics` + a JSON API; HTML admin removed. mDNS advertising (`_plantmon._tcp.local`) + CORS for direct browser access. Separate Docker admin UI (Flask + zeroconf) discovers and manages all controllers (multi-arch). |
| [`v6.0`](../../releases/tag/v6.0) | Native iOS app (`mobile/`), Prometheus `file_sd` target generation, Grafana dashboard, admin UI proxies controller calls through the backend. |
| [`v6.1`](../../releases/tag/v6.1) | Bug fixes, moisture color bar UI, OTA deploy script. |
| `main` | Tracks latest development (after v6.1). |

## Wiring

| Component | Connection to MCU |
|-----------|-------------------|
| Soil moisture sensor (YL-69 + LM393) | `A0` (analog), VCC 3.3V, GND |
| Relay module (1-channel) | `D0` (signal IN), VCC 5V, GND |
| Water pump | Switched by relay (own supply) |
| 🔴 Red LED | `D5` → 220Ω → GND *(v4.0+)* |
| 🟡 Yellow LED | `D6` → 220Ω → GND *(v4.0+)* |
| 🟢 Green LED | `D7` → 220Ω → GND *(v4.0+)* |
| ESP8266 / ESP8266MOD | USB or 3.3V regulator |

> Pin labels `D0`–`D8` follow the NodeMCU / Wemos D1 Mini convention
> (D0 = GPIO16, D5 = GPIO14, D6 = GPIO12, D7 = GPIO13). The bare ESP8266MOD
> (ESP-12) uses the same GPIO numbers — map them to your breakout's silkscreen.

```mermaid
graph LR
  subgraph ESP["ESP8266 / ESP8266MOD"]
    direction TB
    A0["A0 · ADC"]
    D0["D0 · GPIO16"]
    D5["D5 · GPIO14"]
    D6["D6 · GPIO12"]
    D7["D7 · GPIO13"]
    VCC["3.3V"]
    GND["GND"]
  end

  MOIST["Soil Moisture Sensor<br/>YL-69 + LM393"]
  RELAY["Relay Module"]
  SUPPLY["Pump Supply<br/>5V / 12V"]
  PUMP["Water Pump"]
  RED["Red LED"]
  YEL["Yellow LED"]
  GRN["Green LED"]

  MOIST -->|A0| A0
  MOIST -->|3.3V| VCC
  MOIST -->|GND| GND

  D0 -->|IN| RELAY
  RELAY -->|NO| PUMP
  SUPPLY -->|COM| RELAY
  PUMP -->|GND| GND

  D5 -->|220Ω| RED --> GND
  D6 -->|220Ω| YEL --> GND
  D7 -->|220Ω| GRN --> GND
```

### LED meaning (v4.0+)

| LED | Meaning | Trigger |
|-----|---------|---------|
| 🟢 Green (solid) | Within target band — ideal | `greenLo ≤ m ≤ greenHi` |
| 🟡 Yellow (solid) | Mildly over-watered | `greenHi < m ≤ overHi` |
| 🔴 Red (solid) | Severely over-watered | `m > overHi` |
| 🟡 Yellow (blinking, 1 Hz) | Mildly under-watered | `threshold ≤ m < greenLo` |
| 🔴 Red (blinking, 1 Hz) | Severely under-watered (pump runs) | `m < threshold` |
| 🔴+🟡 (blinking, 2 Hz) | Pump safety fault | `pumpSafetyError == true` |

Solid = no watering action needed; blinking = under-watered and action is (or should
be) happening. Bands: `greenLo = threshold + tolerance`,
`greenHi = threshold + ledBandWidth + tolerance`, `overHi = greenHi + tolerance`
(defaults with `ledBandWidth = 20`, `targetTolerance = 10`: good `threshold+10…threshold+30`,
mild-over `threshold+30…threshold+40`, severe-over `> threshold+40`).

In the **admin UI** the status dot mirrors the real LED: solid states show a steady
dot, under-watered blink states animate at 1 Hz (yellow then red), and a pump-safety
fault blinks both yellow and red at 2 Hz. The label text always states the exact
state (e.g. "Mildly under (yellow blinking)").

LEDs are enabled by default and can be toggled from the admin UI or iOS app. The same state is
exposed to Prometheus as `status_led` (0=off, 1=green solid, 2=yellow solid,
3=red solid, 4=yellow blink, 5=red blink, 6=fault) and `led_enabled`.

### Sensor diagnostics & self-tests

The analog moisture sensor can fail silently — a disconnected probe reads ~1023 on the
ADC, which `map()` clamps to **0% (bone dry)**, so the device would happily over-water
(or just blink red) on a lie. The firmware guards against this:

- **Open / short detection** — `raw ≤ 5` (shorted to ground) or `raw ≥ 1018`
  (disconnected) is flagged as `sensorFault`. While set, **automatic watering is
  suppressed** and the status LED shows the fault pattern (yellow+red, 2 Hz).
- **Fault reason** — `/api/status` reports *why* (`OPEN …` or `SHORT …`) in
  `sensorFaultReason`, shown in the admin UI and iOS app.
- **Stability check** — the last 5 raw readings are reported as `rawMin` / `rawMax` /
  `rawSpread`; the admin UI's **Diagnostics** panel shows them, and the iOS app warns
  when the spread suggests a flaky connection.
- **Test LEDs** button (in the admin UI) cycles Red → Yellow → Green so you can confirm
  each LED and its GPIO wiring at a glance.
- **Metrics**: `sensor_raw` (gauge, 0–1023) and `sensor_fault` (gauge, 0/1) for
  Grafana alerting.

## Hardware

Bill of materials used by this project:

| Part | Qty | Notes |
|------|-----|-------|
| ESP8266 / ESP8266MOD dev board (NodeMCU or Wemos D1 Mini) | 1 | 3.3V logic; pins labelled D0–D8 |
| Soil moisture sensor (YL-69 probe + LM393 comparator) | 1 | Analog out → `A0` |
| 1-channel 5V relay module | 1 | `D0` drives the IN pin |
| 5V or 12V water pump | 1 | Voltage must match its supply |
| Status LEDs — red, yellow, green | 3 | v4.0+; each with a 220Ω resistor |
| 220Ω resistors | 3 | Current limit for the LEDs |
| External 5V/12V supply for the pump | 1 | Separate from the ESP; share GND only |
| USB cable / 3.3V regulator | 1 | To power the ESP |

## Web interface

As of **v5.0** the controller firmware serves **only** the Prometheus `/metrics`
endpoint and a small JSON API — it no longer hosts an HTML admin page.

- **`/metrics`** — Prometheus scrape endpoint (moisture, raw sensor ADC, sensor-fault
  flag, pump state, thresholds, counters, LED state).
- **`/api/status`** (GET) — current status as JSON.
- **`/api/config`** (GET/POST) — read or update settings (JSON body).
- **`/api/action`** (POST) — `triggerPump`, `togglePumpEnable`, `toggleLedEnable`,
  `testLeds`, `markFood`, sent as JSON `{ "action": "..." }`.
- **`/`** — tiny JSON info + endpoint list.

All responses include CORS headers, so the iOS app (or any client on the LAN) can call
a controller directly.

### Architecture

```
┌──────────────┐  mDNS (_plantmon._tcp)   ┌──────────────────────┐        ┌─────────┐
│ Controllers  │ ── advertise service ──▶ │ Docker admin UI      │ ◀───── │ Browser │
│ (ESP8266)    │                          │ (Flask + zeroconf)   │  HTTP  └─────────┘
│  /metrics    │ ◀── /api/* (proxied) ─── │ - discovers devices  │
│  /api/*      │                          │ - proxies API calls  │
└──────┬───────┘                          └──────────────────────┘
       │ Bonjour + /api/* direct
       ▼
  iOS app (mobile/)
```

- Controllers are headless: they expose data/control via the API and advertise
  themselves on the LAN with mDNS so they need **zero pre-configured IPs**.
- The admin UI runs in a container (`admin-ui/`) on any x86/ARM machine on the same
  network and discovers every controller automatically. The browser only talks to
  the admin server, which proxies controller calls (restricted to private LAN
  addresses), so the UI also works behind a reverse proxy.
- Build/run instructions: see [`admin-ui/README.md`](admin-ui/README.md). The container
  listens on `PORT` (default 8080; the compose file uses `8088`).

### Admin UI (separate Docker app)

A standalone admin UI (`admin-ui/`) discovers all controllers via mDNS and provides
the multi-device dashboard: live status, configuration forms, and action buttons.

### Mobile app (iOS, v6.0)

`mobile/` is a native **SwiftUI** app for iPhone/iPad. It discovers plant monitors on
the LAN via Bonjour (`_plantmon._tcp`) using `NetServiceBrowser`, resolves each
service to its IPv4 address + TXT record (plant name), and talks to the controllers'
JSON API directly over HTTP:

- **`DiscoveryService`** — Bonjour/`NetService` browser that resolves controllers and
  publishes them as a `@Published` list for SwiftUI.
- **`APIClient`** — thin REST client hitting each controller's `/api/status`,
  `/api/config`, and `/api/action` (lenient JSON decoding for firmware quirks).
- **`ContentView` / `ControllerDetailView` / `Models`** — list of discovered
  controllers, per-controller status/config, and pump/LED action buttons.

Open `mobile/PlantMonitor.xcodeproj` in Xcode and run on a simulator or device. Like
the admin UI, it needs no pre-configured IPs — discovery is zero-config over mDNS.

## Screenshots

The Docker admin UI renders one card per discovered controller, sorted so faults and
dry plants come first (captured in demo mode — `DEMO=1`, see
[`admin-ui/README.md`](admin-ui/README.md#try-it-without-hardware-demo-mode)):

![Admin UI](docs/screenshots/admin-ui.png)

A controller's Prometheus `/metrics` endpoint:

![Metrics endpoint](docs/screenshots/metrics.svg)

## Flashing

**Arduino IDE:** open `plant-monitoring.ino`, select your board
(`Tools ▸ Board ▸ ESP8266 Boards ▸ "LOLIN(WEMOS) D1 R2 & mini"` or `"NodeMCU 1.0"`),
set the port, and upload over USB.

**PlatformIO:** a `platformio.ini` is included — `pio run -t upload` flashes,
`pio device monitor` opens the serial console. Change the `board` key for your
module (`d1_mini`, `nodemcuv2`, or `esp12e`).

**Wi-Fi credentials:** copy `secrets.h.example` to `secrets.h` and fill in your
real SSID/password (the file is gitignored so it never gets committed).

### OTA deploy to all controllers

`./build-and-deploy.sh` builds the firmware once with PlatformIO, then flashes
every controller over Wi-Fi via OTA — no USB cable needed.

```bash
./build-and-deploy.sh
```

The script runs `espota.py` (bundled with the ESP8266 Arduino core) against
each controller IP. List your controllers in `controllers.txt` (gitignored) —
copy `controllers.txt.example` and add one `Name|IP` per line.

On **v3+** the device also supports **OTA**: after the first USB flash,
subsequent uploads can be pushed over Wi-Fi to the device's OTA hostname
(`<plantName|hostname>-<MAC>`).

## Power notes

- ESP8266 logic is **3.3V** — power the board via USB or a clean 3.3V regulator.
- Relay VCC: use 5V if the module requires it; many 3.3V-capable modules work
  from the board's 3V3. Check your module's jumper.
- **Never power the pump from the ESP's regulator** — use a separate 5V/12V
  supply and share only the GND so the control signal has a reference.
- Moisture sensor VCC can be 3.3V (recommended) to stay within ADC range.

## Contributing

Issues and pull requests are welcome. CI builds the firmware, the admin UI image and
the iOS app on every pull request; please make sure it passes. There are no automated
tests yet. Firmware changes should at least compile with `pio run`.

---

A standalone, styled version of the wiring diagram is also available in
[`wiring.html`](wiring.html).
