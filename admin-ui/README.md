# Plant Monitor — Admin UI (Docker)

A small, multi-arch web app that **discovers all plant-monitor controllers on your LAN**
via mDNS and gives you one dashboard to view and control them. It does **not** run on the
controllers — the ESP8266 firmware only exposes `/metrics` and a JSON API.

## How discovery works

Each controller advertises a DNS-SD service `_plantmon._tcp.local` (with the plant name,
MAC and firmware version in TXT records). This app browses that service with
[zeroconf](https://pypi.org/project/zeroconf/) and lists every device it sees. The
browser then talks to each controller **directly** (the firmware sends CORS headers), so
no traffic is proxied.

## Run it

```bash
cd admin-ui
docker compose up -d --build
```

Then open **http://&lt;this-host&gt;:8088** (the container listens on `PORT`, default 8080;
the compose file overrides it to `8088` since `network_mode: host` binds the port
directly on the host).

To use a different port, set it in `docker-compose.yml`:

```yaml
environment:
  - PORT=9000
```

> **Networking note:** mDNS uses multicast, which does not cross Docker's default bridge
> network. The compose file uses `network_mode: host` so the container shares the host's
> network and can see LAN mDNS announcements. Run the container on a **Linux host** (or
> use `macvlan`) — Docker Desktop on macOS/Windows has limited host networking.

## API reference (controller side)

| Endpoint | Method | Purpose |
|----------|--------|---------|
| `/api/status` | GET | Full status snapshot (JSON) |
| `/api/config` | GET | Current configuration (JSON) |
| `/api/config` | POST | Update config (JSON body) |
| `/api/action` | POST | `{ "action": "triggerPump" \| "togglePumpEnable" \| "toggleLedEnable" \| "resetCounter" \| "testLeds" }` |
| `/metrics` | GET | Prometheus metrics |
| `/` | GET | JSON info + endpoint list |

All responses include `Access-Control-Allow-Origin: *`.

## Files

- `app.py` — Flask server: serves the SPA and `/api/discover` (mDNS browse results).
- `static/index.html` — the single-page admin UI (vanilla JS, no build step).
- `Dockerfile` — minimal `python:3.12-slim` image (multi-arch: x86_64, arm64, arm/v7).
- `docker-compose.yml` — builds and runs with host networking.
- `requirements.txt` — `flask`, `zeroconf`.
