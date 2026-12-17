# Demo mode (DEMO=1): serves a handful of simulated controllers so the admin UI
# can be tried — and screenshotted — without hardware or mDNS. The fake devices
# mirror the firmware's /api/status, /api/config and /api/action responses.
import json
import time

_START = time.time()

# name, hostname, moisture, threshold, extra overrides
_PLANTS = [
    ("Monstera", "monstera", 52, 30, {}),
    ("Fiddle Leaf Fig", "fiddle", 65, 30, {}),
    ("Snake Plant", "snake", 38, 30, {"foodInterval": 0}),
    ("Pothos", "pothos", 18, 30, {}),
    ("Peace Lily", "lily", 0, 35, {"sensorFault": 1, "sensorFaultReason": "open", "raw": 1023}),
]


def _make(i, name, host, moisture, threshold, extra):
    raw = int(600 - moisture * 3)
    mac = "A4:CF:12:00:00:%02X" % (0x10 + i)
    d = {
        "plantName": name,
        "hostname": host,
        "mac": mac,
        "ip": "192.168.1.%d" % (50 + i),
        "version": "6.1",
        "moisture": moisture,
        "raw": raw,
        "sensorFault": 0,
        "sensorFaultReason": "",
        "threshold": threshold,
        "targetTolerance": 10,
        "ledBandWidth": 20,
        "ledEnabled": 1,
        "pumpEnabled": 1,
        "pumpState": 0,
        "pumpSafetyError": 0,
        "wifiConnected": 1,
        "wifiRssi": -48 - i * 5,
        "wateringDuration": 3000,
        "dryValue": 600,
        "wetValue": 300,
        "pumpActivations": 3 + i * 4,
        "pumpActiveSeconds": (3 + i * 4) * 3,
        "lastFoodDate": int(time.time()) - 86400 * (4 + i * 6),
        "foodInterval": 14,
    }
    d.update(extra)
    return d


_state = {d["ip"]: d for d in (_make(i, *p) for i, p in enumerate(_PLANTS))}


def _led_state(s):
    # Same rules as getLedState() in the firmware.
    if not s["ledEnabled"]:
        return 0
    if s["pumpSafetyError"] or s["sensorFault"]:
        return 6
    m, th, tol = s["moisture"], s["threshold"], s["targetTolerance"]
    green_lo = th + tol
    green_hi = th + s["ledBandWidth"] + tol
    if green_lo <= m <= green_hi:
        return 1
    if m > green_hi + tol:
        return 3
    if m > green_hi:
        return 2
    if m < th:
        return 5
    return 4


def _status(s):
    out = dict(s)
    out["rawMin"] = s["raw"] - 2
    out["rawMax"] = s["raw"] + 3
    out["rawSpread"] = 5
    out["greenLo"] = s["threshold"] + s["targetTolerance"]
    out["greenHi"] = s["threshold"] + s["ledBandWidth"] + s["targetTolerance"]
    out["ledState"] = _led_state(s)
    out["uptime"] = int(time.time() - _START) + 3 * 86400
    return out


def discovered():
    now = time.time()
    return [
        {
            "name": "%s._plantmon._tcp.local." % s["hostname"],
            "ip": ip,
            "port": 80,
            "host": "http://%s:80" % ip,
            "txt": {"name": s["plantName"], "mac": s["mac"], "version": s["version"]},
            "lastSeen": now,
        }
        for ip, s in _state.items()
    ]


def _action(s, body):
    action = body.get("action", "")
    if action == "triggerPump":
        if s["pumpSafetyError"]:
            return 400, "SAFETY ERROR"
        if not s["pumpEnabled"]:
            return 400, "Pump disabled"
        s["pumpActivations"] += 1
        s["pumpActiveSeconds"] += s["wateringDuration"] // 1000
        if not s["sensorFault"]:
            s["moisture"] = min(100, s["moisture"] + 15)
            s["raw"] = int(600 - s["moisture"] * 3)
        return 200, "Pump triggered"
    if action == "togglePumpEnable":
        s["pumpEnabled"] = 0 if s["pumpEnabled"] else 1
        return 200, "Pump " + ("enabled" if s["pumpEnabled"] else "disabled")
    if action == "toggleLedEnable":
        s["ledEnabled"] = 0 if s["ledEnabled"] else 1
        return 200, "LED " + ("enabled" if s["ledEnabled"] else "disabled")
    if action == "testLeds":
        return 200, "LED test complete"
    if action == "markFood":
        s["lastFoodDate"] = int(time.time())
        return 200, "Plant food recorded"
    return 400, "Unknown action"


_CONFIG_KEYS = {
    "plantName": "plantName", "hostname": "hostname", "moistureThreshold": "threshold",
    "wateringDuration": "wateringDuration", "dryValue": "dryValue", "wetValue": "wetValue",
    "targetTolerance": "targetTolerance", "ledBandWidth": "ledBandWidth",
    "lastFoodDate": "lastFoodDate", "foodInterval": "foodInterval",
}


def handle(ip, path, method, body):
    """Stand-in for _proxy_fetch: returns (status_code, json_text)."""
    s = _state.get(ip)
    if s is None:
        return 502, json.dumps({"error": "demo: no controller at %s" % ip})
    try:
        payload = json.loads(body) if body else {}
    except ValueError:
        payload = {}
    if path == "/api/status":
        return 200, json.dumps(_status(s))
    if path == "/api/action" and method == "POST":
        code, msg = _action(s, payload)
        return code, json.dumps({"action": payload.get("action", ""), "message": msg})
    if path == "/api/config" and method == "POST":
        updated = False
        for key, field in _CONFIG_KEYS.items():
            if key in payload and payload[key] not in ("", None):
                s[field] = payload[key] if isinstance(s[field], str) else int(payload[key])
                updated = True
        return (200 if updated else 400), json.dumps({"updated": int(updated), "message": "ok"})
    return 404, json.dumps({"error": "not found"})
