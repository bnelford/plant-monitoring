#!/usr/bin/env python3
"""Generate the Plant Monitors Grafana dashboard JSON.

Metrics are keyed by `plant_name` (the human-readable plant name from the
controller's mDNS TXT), which the admin UI adds to each scrape target. The
underlying `job` label (controller hostname) remains as the stable identity,
but all display/legends/filters use `plant_name`.
"""
import json
import os

DS = "Prometheus"
OUT = os.path.join(os.path.dirname(__file__), "plant-monitor-dashboard.json")

TS_CUSTOM = {
    "drawStyle": "line",
    "lineInterpolation": "smooth",
    "lineWidth": 2,
    "fillOpacity": 8,
    "showPoints": "never",
    "spanNulls": True,
    "axisCenteredZero": False,
    "axisColorMode": "text",
    "axisLabel": "",
    "scaleDistribution": {"type": "linear"},
    "tooltipInterpolation": "linear",
}

METRIC_THRESHOLDS = {
    "mode": "absolute",
    "steps": [{"color": "green", "value": None}],
}

STATUS_MAPPINGS = [
    {"options": {"0": {"text": "Off (disabled)", "color": "gray"}}, "type": "value"},
    {"options": {"1": {"text": "OK (green)", "color": "green"}}, "type": "value"},
    {"options": {"2": {"text": "Mild over", "color": "yellow"}}, "type": "value"},
    {"options": {"3": {"text": "Severe over", "color": "red"}}, "type": "value"},
    {"options": {"4": {"text": "Mild under", "color": "yellow"}}, "type": "value"},
    {"options": {"5": {"text": "Severe under", "color": "red"}}, "type": "value"},
    {"options": {"6": {"text": "Fault", "color": "red"}}, "type": "value"},
]

panels = []
pid = [0]


def nid():
    pid[0] += 1
    return pid[0]


def target(expr, ref_id, legend):
    return {"datasource": DS, "expr": expr, "refId": ref_id, "legendFormat": legend}


def ts_panel(title, x, y, w, h, targets, unit="short", mappings=None, thresholds=None, decimals=2):
    fc = {
        "defaults": {
            "unit": unit,
            "custom": TS_CUSTOM,
            "decimals": decimals,
            "mappings": mappings or [],
            "thresholds": thresholds or METRIC_THRESHOLDS,
        },
        "overrides": [],
    }
    return {
        "id": nid(),
        "type": "timeseries",
        "title": title,
        "datasource": DS,
        "gridPos": {"h": h, "w": w, "x": x, "y": y},
        "fieldConfig": fc,
        "options": {
            "legend": {"displayMode": "list", "placement": "bottom", "calcs": ["lastNotNull"]},
            "tooltip": {"mode": "multi", "sort": "desc"},
        },
        "targets": targets,
    }


def stat_panel(title, x, y, w, h, expr, unit="short", mappings=None, thresholds=None, color_mode="value", decimals=2):
    fc = {
        "defaults": {
            "unit": unit,
            "decimals": decimals,
            "mappings": mappings or [],
            "thresholds": thresholds or METRIC_THRESHOLDS,
        },
        "overrides": [],
    }
    return {
        "id": nid(),
        "type": "stat",
        "title": title,
        "datasource": DS,
        "gridPos": {"h": h, "w": w, "x": x, "y": y},
        "fieldConfig": fc,
        "options": {
            "reduceOptions": {"calcs": ["lastNotNull"]},
            "colorMode": color_mode,
            "graphMode": "area",
            "justifyMode": "auto",
        },
        "targets": [target(expr, "A", "{{plant_name}}")],
    }


def gauge_panel(title, x, y, w, h, expr, unit="short", thresholds=None):
    fc = {
        "defaults": {
            "unit": unit,
            "mappings": [],
            "thresholds": thresholds or METRIC_THRESHOLDS,
        },
        "overrides": [],
    }
    return {
        "id": nid(),
        "type": "gauge",
        "title": title,
        "datasource": DS,
        "gridPos": {"h": h, "w": w, "x": x, "y": y},
        "fieldConfig": fc,
        "options": {
            "reduceOptions": {"calcs": ["lastNotNull"]},
            "orientation": "auto",
            "showUnfilled": True,
        },
        "targets": [target(expr, "A", "{{plant_name}}")],
    }


def table_panel(title, x, y, w, h, expr, unit="short", thresholds=None, mappings=None):
    fc = {
        "defaults": {
            "unit": unit,
            "mappings": mappings or [],
            "thresholds": thresholds or METRIC_THRESHOLDS,
        },
        "overrides": [],
    }
    return {
        "id": nid(),
        "type": "table",
        "title": title,
        "datasource": DS,
        "gridPos": {"h": h, "w": w, "x": x, "y": y},
        "fieldConfig": fc,
        "options": {
            "cellDisplayMode": "auto",
            "footer": {"show": False},
            "sortBy": [{"displayName": "plant_name", "desc": False}],
        },
        "targets": [target(expr, "A", "{{plant_name}}")],
    }


def text_panel(title, x, y, w, h, content):
    return {
        "id": nid(),
        "type": "text",
        "title": title,
        "gridPos": {"h": h, "w": w, "x": x, "y": y},
        "options": {"mode": "markdown", "content": content},
    }


def row(title, y):
    return {
        "id": nid(),
        "type": "row",
        "title": title,
        "collapsed": False,
        "gridPos": {"h": 1, "w": 24, "x": 0, "y": y},
        "panels": [],
    }


# ---- Overview ----
panels.append(row("Fleet overview", 0))
panels.append(stat_panel("Plants monitored", 0, 1, 4, 4, 'count(soil_moisture_percentage{plant_name=~"$plant_name"})', "short"))
panels.append(stat_panel("Need water (status 4/5)", 4, 1, 4, 4, 'count(status_led{plant_name=~"$plant_name"} >= 4 < 6)', "short",
                         thresholds={"mode": "absolute", "steps": [{"color": "green", "value": None}, {"color": "orange", "value": 1}]}))
panels.append(stat_panel("Faults", 8, 1, 4, 4,
                         'count(status_led{plant_name=~"$plant_name"} == 6 or sensor_fault{plant_name=~"$plant_name"} == 1 or pumpSafetyError{plant_name=~"$plant_name"} == 1)',
                         "short",
                         thresholds={"mode": "absolute", "steps": [{"color": "green", "value": None}, {"color": "red", "value": 1}]}))
panels.append(stat_panel("Offline (unreachable)", 12, 1, 4, 4, 'count(up{job="plant-monitors"} == 0)', "short",
                         thresholds={"mode": "absolute", "steps": [{"color": "green", "value": None}, {"color": "red", "value": 1}]}))
panels.append(stat_panel("Pumps disabled", 16, 1, 4, 4, 'count(pump_enabled{plant_name=~"$plant_name"} == 0)', "short",
                         thresholds={"mode": "absolute", "steps": [{"color": "green", "value": None}, {"color": "orange", "value": 1}]}))

# ---- Soil moisture ----
panels.append(row("Soil moisture", 5))
panels.append(ts_panel("Soil moisture (%) with watering threshold", 0, 6, 16, 9,
                       [target('soil_moisture_percentage{plant_name=~"$plant_name"}', "A", "{{plant_name}} moisture"),
                        target('current_threshold_percentage{plant_name=~"$plant_name"}', "B", "{{plant_name}} threshold")],
                       unit="percent", decimals=1,
                       thresholds={"mode": "absolute", "steps": [{"color": "red", "value": None}, {"color": "yellow", "value": 20}, {"color": "green", "value": 40}]}))
panels.append(gauge_panel("Average moisture now", 16, 6, 8, 9, 'avg(soil_moisture_percentage{plant_name=~"$plant_name"})', "percent",
                          thresholds={"mode": "absolute", "steps": [{"color": "red", "value": None}, {"color": "yellow", "value": 20}, {"color": "green", "value": 40}]}))
panels.append(table_panel("Per-plant moisture", 0, 15, 24, 8, 'soil_moisture_percentage{plant_name=~"$plant_name"}', "percent",
                          thresholds={"mode": "absolute", "steps": [{"color": "red", "value": None}, {"color": "yellow", "value": 20}, {"color": "green", "value": 40}]}))

# ---- Pump & watering ----
panels.append(row("Pump & watering", 23))
panels.append(ts_panel("Pump state (0=off, 1=on)", 0, 24, 8, 8,
                       [target('pump_state{plant_name=~"$plant_name"}', "A", "{{plant_name}}")], unit="short", decimals=0))
panels.append(ts_panel("Pump activations / hour", 8, 24, 8, 8,
                       [target('sum by (plant_name)(increase(pump_activations_total{plant_name=~"$plant_name"}[1h]))', "A", "{{plant_name}}")], unit="short", decimals=1))
panels.append(ts_panel("Pump active time (last 1h, sec)", 16, 24, 8, 8,
                       [target('sum by (plant_name)(increase(pump_active_seconds_total{plant_name=~"$plant_name"}[1h]))', "A", "{{plant_name}}")], unit="s", decimals=1))
panels.append(stat_panel("Total pump activations (90d)", 0, 32, 8, 4,
                         'sum(increase(pump_activations_total{plant_name=~"$plant_name"}[90d]))', "short", decimals=0))
panels.append(stat_panel("Pumps disabled", 8, 32, 8, 4, 'count(pump_enabled{plant_name=~"$plant_name"} == 0)', "short",
                         thresholds={"mode": "absolute", "steps": [{"color": "green", "value": None}, {"color": "orange", "value": 1}]}))

# ---- Water consumption (from moisture drop) ----
panels.append(row("Water consumption (from moisture drop)", 36))
panels.append(ts_panel("Water-use rate (%/hour, +drying)", 0, 37, 16, 8,
                       [target('-deriv(soil_moisture_percentage{plant_name=~"$plant_name"}[1h]) * 3600', "A", "{{plant_name}}")],
                       unit="short", decimals=2))
panels.append(ts_panel("Water-use rate (est. ml/hour)", 16, 37, 8, 8,
                       [target('-deriv(soil_moisture_percentage{plant_name=~"$plant_name"}[1h]) * 3600 * $pot_ml_per_percent', "A", "{{plant_name}}")],
                       unit="short", decimals=2))
panels.append(stat_panel("Avg water-use last 24h (est. ml/hour)", 0, 45, 8, 4,
                         'avg_over_time((-deriv(soil_moisture_percentage{plant_name=~"$plant_name"}[1h]) * 3600 * $pot_ml_per_percent)[24h:1h])', "short", decimals=2))
panels.append(stat_panel("Waterings / day", 8, 45, 8, 4,
                         'sum by (plant_name)(increase(pump_activations_total{plant_name=~"$plant_name"}[24h]))', "short", decimals=1))
panels.append(text_panel("About", 16, 45, 8, 4,
                         "**Derived from the soil-moisture decline** between waterings (the plant's actual water use: uptake + evaporation). "
                         "No pump calibration needed. `pot_ml_per_percent` converts % to ml for your pot size. "
                         "Positive = drying (consumption); negative = a watering event added water."))

# ---- Health & signal ----
panels.append(row("Health & signal", 49))
panels.append(ts_panel("Wi-Fi RSSI (dBm)", 0, 50, 12, 8,
                       [target('wifiRssi{plant_name=~"$plant_name"}', "A", "{{plant_name}}")], unit="dBm", decimals=0,
                       thresholds={"mode": "absolute", "steps": [{"color": "red", "value": None}, {"color": "yellow", "value": -80}, {"color": "green", "value": -67}]}))
panels.append(ts_panel("Sensor raw ADC vs calibration bounds", 12, 50, 12, 8,
                       [target('sensor_raw{plant_name=~"$plant_name"}', "A", "{{plant_name}} raw"),
                        target('dryValue{plant_name=~"$plant_name"}', "B", "{{plant_name}} dryValue"),
                        target('wetValue{plant_name=~"$plant_name"}', "C", "{{plant_name}} wetValue")],
                       unit="short", decimals=0))
panels.append(ts_panel("Status LED state", 0, 58, 12, 8,
                       [target('status_led{plant_name=~"$plant_name"}', "A", "{{plant_name}}")], unit="short", decimals=0,
                       mappings=STATUS_MAPPINGS,
                       thresholds={"mode": "absolute", "steps": [{"color": "gray", "value": None}]}))
panels.append(stat_panel("Sensor faults", 12, 58, 6, 8, 'count(sensor_fault{plant_name=~"$plant_name"} == 1)', "short",
                         thresholds={"mode": "absolute", "steps": [{"color": "green", "value": None}, {"color": "red", "value": 1}]}))
panels.append(stat_panel("Pump safety errors", 18, 58, 6, 8, 'count(pumpSafetyError{plant_name=~"$plant_name"} == 1)', "short",
                         thresholds={"mode": "absolute", "steps": [{"color": "green", "value": None}, {"color": "red", "value": 1}]}))

dashboard = {
    "annotations": {"list": [{"builtIn": 1, "datasource": DS, "enable": True, "hide": True, "iconColor": "rgba(0, 211, 255, 1)", "name": "Annotations & Alerts", "type": "dashboard"}]},
    "editable": True,
    "fiscalYearStartMonth": 0,
    "graphTooltip": 1,
    "id": None,
    "links": [],
    "liveNow": False,
    "panels": panels,
    "refresh": "30s",
    "schemaVersion": 39,
    "style": "dark",
    "tags": ["plant-monitoring"],
    "templating": {
        "list": [
            {
                "name": "plant_name",
                "type": "query",
                "datasource": DS,
                "query": "label_values(soil_moisture_percentage, plant_name)",
                "refresh": 2,
                "multi": True,
                "includeAll": True,
                "allValue": ".*",
                "current": {},
                "label": "Plant",
                "regex": "",
                "sort": 1,
                "hide": 0,
            },
            {
                "name": "pot_ml_per_percent",
                "type": "constant",
                "label": "Pot ml per 1% moisture",
                "query": "12",
                "current": {"text": "12", "value": "12"},
                "hide": 0,
            },
        ]
    },
    "time": {"from": "now-24h", "to": "now"},
    "timepicker": {},
    "timezone": "",
    "title": "Plant Monitors",
    "uid": "plant-monitors",
    "version": 1,
}

with open(OUT, "w") as f:
    json.dump(dashboard, f, indent=2)
print("wrote", OUT, "with", len(panels), "panels")
