from flask import Flask, send_from_directory, jsonify
from flask_swagger_ui import get_swaggerui_blueprint
import json
import os
import threading
import time
from zeroconf import Zeroconf, ServiceBrowser, ServiceListener

app = Flask(__name__, static_folder="static")

SERVICE_TYPE = "_plantmon._tcp.local."
STALE_SECONDS = 300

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


class Listener(ServiceListener):
    def add_service(self, zc, type_, name):
        self._register(zc, type_, name)

    def update_service(self, zc, type_, name):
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


zeroconf = Zeroconf()
ServiceBrowser(zeroconf, SERVICE_TYPE, Listener())


@app.route("/")
def index():
    return send_from_directory("static", "index.html")


@app.route("/api/discover")
def discover():
    with registry_lock:
        now = time.time()
        fresh = [d for d in devices.values() if now - d["lastSeen"] < STALE_SECONDS]
        return jsonify(fresh)


if __name__ == "__main__":
    # Override with the PORT environment variable (useful when 8080 is taken or
    # when running several services on a host-networked container).
    port = int(os.environ.get("PORT", "8080"))
    app.run(host="0.0.0.0", port=port)
