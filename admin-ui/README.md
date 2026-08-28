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

### Linux (recommended — full mDNS discovery)

```bash
cd admin-ui
docker compose up -d --build
```

Then open **http://&lt;this-host&gt;:8088** (the container listens on `PORT`, default 8080;
the compose file overrides it to `8088` since `network_mode: host` binds the port
directly on the host). To change it:

```yaml
environment:
  - PORT=9000
```

> **Networking note:** mDNS uses multicast, which does not cross Docker's default bridge
> network. The compose file uses `network_mode: host` so the container shares the host's
> network and can see LAN mDNS announcements. This works on **Linux**. Docker Desktop on
> macOS/Windows ignores `network_mode: host`, so the container is not attached to your
> host network and won't be reachable or see mDNS — see below.

### macOS / Windows (Docker Desktop) — run natively instead

On Docker Desktop, `network_mode: host` is silently ignored, so the container is isolated
on the bridge network and the UI is unreachable (`connection refused`/`timed out`). The
app is just Python, so run it directly on the host where mDNS works:

```bash
cd admin-ui
python3 -m venv .venv && source .venv/bin/activate
pip install -r requirements.txt
PORT=8088 python3 app.py
```

Open **http://127.0.0.1:8088**. Discovery works because it's on your machine's network.

If you still want Docker on macOS, you can switch to bridge networking and **publish** the
port so the UI at least loads — but the container then can't see LAN mDNS, so use the
UI's **"Add device IP"** box to register each controller manually:

```yaml
# docker-compose.yml (macOS bridge fallback — no host networking)
services:
  plant-admin:
    build: .
    ports:
      - "8088:8088"
    environment:
      - PORT=8088
    restart: unless-stopped
```

With this fallback, type a controller's IP in the **Add device IP** field; the browser
talks to that controller directly (the firmware sends CORS headers), so it works without
container-side mDNS.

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

## API documentation (Swagger UI)

This app serves an interactive OpenAPI page — no internet required (Swagger UI assets
are bundled into the image):

- **Swagger UI:** <http://&lt;this-host&gt;:8088/docs>
- **Raw OpenAPI spec:** <http://&lt;this-host&gt;:8088/spec.json> (import into Postman/Insomnia)

The spec documents both the admin `/api/discover` endpoint and every controller endpoint
(`/`, `/metrics`, `/api/status`, `/api/config`, `/api/action`). In Swagger UI, switch the
server dropdown to a controller's IP (default port 80) to try the controller calls.

## Files

- `app.py` — Flask server: serves the SPA, `/api/discover` (mDNS browse results), and the Swagger UI at `/docs`.
- `static/index.html` — the single-page admin UI (vanilla JS, no build step).
- `openapi.json` — OpenAPI 3.0 spec for both the admin and controller APIs.
- `Dockerfile` — minimal `python:3.12-slim` image (multi-arch: x86_64, arm64, arm/v7).
- `docker-compose.yml` — builds and runs with host networking.
- `requirements.txt` — `flask`, `zeroconf`, `flask-swagger-ui`.
