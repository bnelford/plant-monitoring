from flask import Flask, send_from_directory, jsonify, request
from flask_swagger_ui import get_swaggerui_blueprint
import json
import os
import threading
import time
from zeroconf import Zeroconf, ServiceBrowser, ServiceListener

app = Flask(__name__, static_folder="static")
# Config posts are tiny JSON objects. Reject larger bodies before they are proxied
# to a memory-constrained controller.
app.config["MAX_CONTENT_LENGTH"] = 16 * 1024

SERVICE_TYPE = "_plantmon._tcp.local."
STALE_SECONDS = 300
# DEMO=1 skips mDNS and loads static/demo.js, which simulates controllers in the
# browser (the same script powers the GitHub Pages demo).
DEMO = os.environ.get("DEMO") == "1"

# --- OpenAPI / Swagger UI (bundled, no CDN) ---
HERE = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(HERE, "openapi.json")) as _f:
    OPENAPI_SPEC = json.load(_f)

@app.route("/spec.json")
def spec():
    return jsonify(OPENAPI_SPEC)

SWAGGER_URL = "/docs"
API_URL = "/spec.json"
swaggerui_blueprint = get_swaggerui_blueprint(
    SWAGGER_URL, API_URL, config={"app_name": "Plant Monitor API"}
)
app.register_blueprint(swaggerui_blueprint, url_prefix=SWAGGER_URL)

# Registry of discovered controllers, keyed by mDNS service name.
devices = {}
registry_lock = threading.Lock()
_last_discovery_time = time.time()
_browser_lock = threading.Lock()


class Listener(ServiceListener):
    def add_service(self, zc, type_, name):
        global _last_discovery_time
        _last_discovery_time = time.time()
        self._register(zc, type_, name)

    def update_service(self, zc, type_, name):
        global _last_discovery_time
        _last_discovery_time = time.time()
        self._register(zc, type_, name)

    def remove_service(self, zc, type_, name):
        with registry_lock:
            devices.pop(name, None)

    def _register(self, zc, type_, name):
        info = zc.get_service_info(type_, name)
        if not info:
            return
        # Prefer an IPv4 address for the LAN.
        ip = next((a for a in info.parsed_addresses() if ":" not in a), None)
        txt = {}
        if info.properties:
            for k, v in info.properties.items():
                try:
                    txt[k.decode()] = v.decode()
                except Exception:
                    txt[k.decode()] = str(v)
        with registry_lock:
            devices[name] = {
                "name": name,
                "ip": ip,
                "port": info.port,
                "host": f"http://{ip}:{info.port}" if ip else None,
                "txt": txt,
                "lastSeen": time.time(),
            }


_zeroconf = None if DEMO else Zeroconf()
_service_browser = None


def _start_browser():
    global _service_browser
    with _browser_lock:
        _service_browser = ServiceBrowser(_zeroconf, SERVICE_TYPE, Listener())
        print("[mDNS] ServiceBrowser started", flush=True)


def _watchdog():
    """Restart the ServiceBrowser if no callbacks arrive for 60 seconds."""
    while True:
        time.sleep(30)
        elapsed = time.time() - _last_discovery_time
        if elapsed > 60:
            print(f"[mDNS] No callbacks for {elapsed:.0f}s — restarting browser", flush=True)
            try:
                with _browser_lock:
                    old = _service_browser
                if old:
                    old.cancel()
            except Exception:
                pass
            _start_browser()


if not DEMO:
    _start_browser()
    threading.Thread(target=_watchdog, daemon=True).start()


@app.route("/")
def index():
    if DEMO:
        with open(os.path.join(HERE, "static", "index.html")) as f:
            page = f.read()
        return page.replace("<script>", '<script src="static/demo.js"></script>\n<script>', 1)
    return send_from_directory("static", "index.html")


@app.route("/api/discover")
def discover():
    with registry_lock:
        now = time.time()
        fresh = [d for d in devices.values() if now - d["lastSeen"] < STALE_SECONDS]
        return jsonify(fresh)


# --- Prometheus file_sd target generation ---
# When TARGETS_FILE is set (e.g. /etc/prometheus/plant-targets.json), the app
# periodically writes a file_sd-compatible JSON list of all fresh controllers so
# Prometheus can scrape them without static IP configuration. Each target gets a
# `plant` label (from the mDNS TXT name) so Grafana can filter by plant name.
TARGETS_FILE = os.environ.get("TARGETS_FILE")
TARGETS_WRITE_INTERVAL = int(os.environ.get("TARGETS_WRITE_INTERVAL", "30"))


def build_targets():
    # Each controller is labeled with `controller` (= its mDNS/hostname, e.g. "eva"),
    # which Prometheus relabels to `job`, and `plant_name` (the human-readable name
    # from the mDNS TXT `name` field) so Grafana can show plant names instead of
    # hostnames. Both labels survive relabeling (only `controller` is dropped), so
    # the new series keep the same `job`+`instance` identity as historical data
    # while gaining `plant_name` for display.
    out = []
    with registry_lock:
        now = time.time()
        for d in devices.values():
            if now - d.get("lastSeen", 0) >= STALE_SECONDS:
                continue
            ip, port = d.get("ip"), d.get("port")
            if not ip or not port:
                continue
            svc = d.get("name", "")
            job = svc.split("._plantmon")[0].replace("_", "-") if "._plantmon" in svc else svc
            # TXT `name` is the configured plant name; fall back to the hostname if
            # a controller hasn't been named yet.
            plant = (d.get("txt") or {}).get("name") or job
            labels = {"controller": job, "plant_name": plant} if job else {}
            out.append({"targets": [f"{ip}:{port}"], "labels": labels})
    return out


@app.route("/api/targets")
def targets():
    return jsonify(build_targets())


def _targets_writer():
    # Poll quickly until the first discovery, then settle into the configured cadence.
    # Avoids writing an empty [] on boot that would briefly drop all targets.
    interval = 5
    while True:
        try:
            if TARGETS_FILE:
                data = build_targets()
                if data:
                    directory = os.path.dirname(TARGETS_FILE)
                    if directory:
                        os.makedirs(directory, exist_ok=True)
                    tmp = TARGETS_FILE + ".tmp"
                    with open(tmp, "w") as f:
                        json.dump(data, f, indent=2)
                    os.replace(tmp, TARGETS_FILE)
                    interval = TARGETS_WRITE_INTERVAL
                else:
                    interval = 5
        except Exception as e:
            print("targets writer error:", e, flush=True)
        time.sleep(interval)


# --- Controller proxy -------------------------------------------------------
# The browser must NOT talk to controllers directly: their private LAN IPs are
# unreachable (or mixed-content-blocked) when the UI is served through a reverse
# proxy / remotely. Instead the frontend calls these same-origin endpoints and the
# Flask server (which is on the controllers' subnet) forwards to them.
# Targets must be a literal private, loopback, or link-local address. Redirects
# are not followed (they would bypass that check), environment proxies are
# ignored, and well-known cloud metadata addresses are rejected.
import ipaddress
import urllib.request
import urllib.error

_MAX_PROXY_BODY = 8192
_MAX_PROXY_RESPONSE = 65536
# Link-local / ULA addresses that are cloud instance metadata, not plants.
_METADATA_IPS = frozenset({
    ipaddress.ip_address("169.254.169.254"),
    ipaddress.ip_address("169.254.169.253"),
    ipaddress.ip_address("169.254.170.2"),
    ipaddress.ip_address("fd00:ec2::254"),
})


class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        raise urllib.error.HTTPError(req.full_url, code, "redirect blocked", headers, fp)


_PROXY_OPENER = urllib.request.build_opener(
    urllib.request.ProxyHandler({}),
    _NoRedirect,
)


def _normalize_ip(ip):
    try:
        addr = ipaddress.ip_address(ip)
    except ValueError:
        return None
    if isinstance(addr, ipaddress.IPv6Address) and addr.ipv4_mapped is not None:
        return addr.ipv4_mapped
    return addr


def _ip_allowed(addr):
    if addr in _METADATA_IPS or addr.is_unspecified or addr.is_multicast:
        return False
    # ::1 is both loopback and "reserved" on this Python; keep loopback.
    if addr.is_reserved and not addr.is_loopback:
        return False
    return bool(addr.is_private or addr.is_loopback or addr.is_link_local)


def _proxy_fetch(ip, port, path, method="GET", body=None):
    addr = _normalize_ip(ip)
    if addr is None:
        return 400, '{"error":"invalid ip"}'
    if not _ip_allowed(addr):
        return 403, '{"error":"ip not allowed"}'
    if not isinstance(port, int) or port < 1 or port > 65535:
        return 400, '{"error":"invalid port"}'
    if isinstance(body, str) and len(body) > _MAX_PROXY_BODY:
        return 413, '{"error":"body too large"}'
    host = f"[{addr.compressed}]" if isinstance(addr, ipaddress.IPv6Address) else addr.compressed
    url = f"http://{host}:{port}{path}"
    data = body.encode("utf-8") if isinstance(body, str) else body
    req = urllib.request.Request(url, data=data, method=method)
    if method == "POST":
        req.add_header("Content-Type", "application/json")
    else:
        req.add_header("Accept", "application/json")
    # ESP8266 WebServer hangs on HTTP/1.1 keep-alive; force close.
    req.add_header("Connection", "close")
    try:
        with _PROXY_OPENER.open(req, timeout=10) as resp:
            raw = resp.read(_MAX_PROXY_RESPONSE + 1)
            if len(raw) > _MAX_PROXY_RESPONSE:
                return 502, '{"error":"upstream response too large"}'
            return resp.status, raw.decode("utf-8", "replace")
    except urllib.error.HTTPError as e:
        raw = e.read(_MAX_PROXY_RESPONSE + 1)
        if len(raw) > _MAX_PROXY_RESPONSE:
            return 502, '{"error":"upstream response too large"}'
        return e.code, raw.decode("utf-8", "replace")
    except Exception as e:
        return 502, json.dumps({"error": str(e)})


def _proxy_args():
    ip = request.args.get("ip")
    try:
        port = int(request.args.get("port", "80"))
    except (TypeError, ValueError):
        port = None
    return ip, port


@app.after_request
def _security_headers(resp):
    # The dashboard is same-origin and is not meant to be framed. nosniff keeps
    # a proxied controller body from being reinterpreted as HTML.
    resp.headers["X-Content-Type-Options"] = "nosniff"
    resp.headers["X-Frame-Options"] = "DENY"
    resp.headers["Referrer-Policy"] = "no-referrer"
    return resp


@app.route("/api/proxy/status")
def proxy_status():
    ip, port = _proxy_args()
    if not ip or not port:
        return jsonify(error="missing ip/port"), 400
    code, payload = _proxy_fetch(ip, port, "/api/status", "GET")
    return payload, code, {"Content-Type": "application/json"}


@app.route("/api/proxy/action", methods=["POST"])
def proxy_action():
    ip, port = _proxy_args()
    if not ip or not port:
        return jsonify(error="missing ip/port"), 400
    body = request.get_data(as_text=True)
    if len(body) > _MAX_PROXY_BODY:
        return jsonify(error="body too large"), 413
    code, payload = _proxy_fetch(ip, port, "/api/action", "POST", body)
    return payload, code, {"Content-Type": "application/json"}


@app.route("/api/proxy/config", methods=["POST"])
def proxy_config():
    ip, port = _proxy_args()
    if not ip or not port:
        return jsonify(error="missing ip/port"), 400
    body = request.get_data(as_text=True)
    if len(body) > _MAX_PROXY_BODY:
        return jsonify(error="body too large"), 413
    code, payload = _proxy_fetch(ip, port, "/api/config", "POST", body)
    return payload, code, {"Content-Type": "application/json"}


if __name__ == "__main__":
    # Override with the PORT environment variable (useful when 8080 is taken or
    # when running several services on a host-networked container).
    port = int(os.environ.get("PORT", "8080"))
    if TARGETS_FILE:
        threading.Thread(target=_targets_writer, daemon=True).start()
    app.run(host="0.0.0.0", port=port)
