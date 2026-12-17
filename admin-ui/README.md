# Plant Monitor — Admin UI (Docker)

A small, multi-arch web app that **discovers all plant-monitor controllers on your LAN**
via mDNS and gives you one dashboard to view and control them. It does **not** run on the
controllers — the ESP8266 firmware only exposes `/metrics` and a JSON API.

## How discovery works

Each controller advertises a DNS-SD service `_plantmon._tcp.local` (with the plant name,
MAC and firmware version in TXT records). This app browses that service with
[zeroconf](https://pypi.org/project/zeroconf/) and lists every device it sees. The
**browser never talks to the controllers directly** — all controller calls (status,
config, actions) go through same-origin proxy endpoints (`/api/proxy/*`) on this server,
which forwards to each controller's LAN IP. This keeps everything on one origin, so the UI
works correctly behind a reverse proxy (e.g. Nginx Proxy Manager) or when accessed
remotely, with no CORS/mixed-content/subnet-reachability issues. The proxy only
dials a literal private, loopback, or link-local address, does not follow
redirects, and rejects cloud metadata addresses.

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

With this fallback, type a controller's IP in the **Add device IP** field; the server
proxies to that controller, so it works without container-side mDNS.

## Try it without hardware (demo mode)

**Online:** <https://bnelford.github.io/plant-monitoring/> runs the admin UI against
five simulated controllers, entirely in your browser.

**Locally:** set `DEMO=1` to skip mDNS and load the same simulation
(`static/demo.js`). Every card, button and settings form works against in-memory
state (pumping raises moisture, config saves stick until you reload):

```bash
pip install -r requirements.txt
DEMO=1 PORT=8088 python3 app.py   # then open http://localhost:8088
```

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

## Prometheus service discovery (file_sd)

Instead of maintaining a static list of controller IPs in Prometheus, the app can
act as a target generator. Set `TARGETS_FILE` to a path and it writes a
`file_sd`-compatible JSON list of every freshly discovered controller. Each target is
labeled only with `controller` (the device hostname, e.g. `eva`, `wall-e`); Prometheus
relabels that to the `job` label.

No extra labels are added on purpose: the new series then have the **exact same label
set** (`job` + `instance`) as your historical per-device series, so Prometheus merges
them into one **continuous** series — no duplicated/orphaned data when you switch from
static per-plant jobs to this dynamic setup. Plant names are still available in the
admin UI and `/api/discover`.

`prometheus.yml`:

```yaml
scrape_configs:
  - job_name: 'plant-monitors'
    scrape_interval: 15s
    file_sd_configs:
      - files: ['/etc/prometheus/plant-targets.json']
        refresh_interval: 30s
    # Re-label each target so its "job" is the controller hostname, matching the
    # historical per-device series so old data keeps flowing.
    relabel_configs:
      - source_labels: [controller]
        target_label: job
      - regex: controller
        action: labeldrop
```

Run with:

```bash
TARGETS_FILE=/etc/prometheus/plant-targets.json PORT=8088 python3 app.py
```

Or in Docker, bind-mount the Prometheus config dir and point at it:

```yaml
environment:
  - TARGETS_FILE=/prom-cfg/plant-targets.json
volumes:
  - /path/to/prometheus:/prom-cfg
```

The file updates within ~30s as controllers join/leave — no Prometheus reload needed.
A generated entry looks like:

```json
[{"targets":["192.168.1.50:80"],"labels":{"controller":"eva"}}]
```

> **Grafana note:** your existing dashboards that query by `job="eva"` (etc.) keep
> working — the new data is written under the same `job` label, so history is
> continuous and there are no duplicate series. If you want a friendly plant name in
> Grafana, add a dashboard variable/template that maps the `job` (hostname) to its
> plant name.

## Files

- `app.py` — Flask server: serves the SPA, `/api/discover` (mDNS browse results), `/api/targets` (Prometheus `file_sd` JSON), the Swagger UI at `/docs`, and (when `TARGETS_FILE` is set) writes that targets file in the background.
- `static/demo.js` — simulated controllers, loaded when `DEMO=1` and by the GitHub Pages demo.
- `static/index.html` — the single-page admin UI (vanilla JS, no build step).
- `openapi.json` — OpenAPI 3.0 spec for both the admin and controller APIs.
- `Dockerfile` — minimal `python:3.12-slim` image (multi-arch: x86_64, arm64, arm/v7).
- `docker-compose.yml` — builds and runs with host networking.
- `requirements.txt` — pinned `flask`, `zeroconf`, `flask-swagger-ui` and their dependencies.
