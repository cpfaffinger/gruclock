#!/usr/bin/env python3
"""GruClock mock device: serves open-firmware/data/web and emulates the GruClock API (stdlib only).

Usage (from the repository root): python tools/mock_device.py [port]   -> http://localhost:8765/
Used to test the web UI in a browser before anything is flashed.
"""
import json
import os
import sys
import time
from datetime import datetime, timedelta
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

WEB = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "web")
STATE = {
    "cfg": {"tz_name": "Europe/Vienna", "timezone": "CET-1CEST,M3.5.0,M10.5.0/3", "ntp_server": "at.pool.ntp.org",
            "ntp_server2": "pool.ntp.org", "page_seconds": 10, "pages": 7, "countdown_target": "",
            "countdown_title": "Neue Lage", "page_durations": [10, 10, 10], "clock_show_seconds": True,
            "clock_blink_colon": False, "clock_seconds_bar": True, "color_rotate_seconds": 60,
            "colors": [{"mode": 0, "color": "#FFFFFF"}, {"mode": 1, "color": "#FFFFFF"}, {"mode": 2, "color": "#FFFFFF"}]},
    "wifi": [{"ssid": "MyHomeWiFi", "password": "secret123"}],
    "auth": False, "token": "test-token-123", "page": 0, "log": [],
}
TYPES = {".html": "text/html", ".js": "application/javascript", ".css": "text/css", ".gif": "image/gif"}


def workdays(today, target_day):
    n, d = 0, today
    while d < target_day:
        d += timedelta(days=1)
        if d.weekday() < 5:
            n += 1
    return n


def rgb565(rgb):
    r, g, b = (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def mock_frame():
    """Clock page as the firmware draws it (same geometry as ClockPages::drawClockPage)."""
    now = datetime.now()
    cfg = STATE["cfg"]
    color = rgb565(int(cfg["colors"][0]["color"][1:], 16))
    show = cfg["clock_show_seconds"]
    y = 34 if show else 72
    els = []
    colon_on = not cfg["clock_blink_colon"] or now.second % 2 == 0
    els.append(["r", 115, y + 26, 10, 10, 3, color if colon_on else 0])
    els.append(["r", 115, y + 60, 10, 10, 3, color if colon_on else 0])
    for x, d in zip((6, 62, 130, 186), (now.hour // 10, now.hour % 10, now.minute // 10, now.minute % 10)):
        els.append(["d", x, y, 48, 96, 10, d, color])
    if not show and cfg.get("clock_seconds_bar", True):
        length = int(960 * (now.second * 1000 + now.microsecond // 1000) / 60000)
        segs = [(0, 120), (120, 360), (360, 600), (600, 840), (840, 960)]
        for i, (a, b) in enumerate(segs):
            lo, hi = max(0, a), min(length, b)
            if lo >= hi:
                continue
            o, ln = lo - a, hi - lo
            r = [(120 + o, 0, ln, 4), (236, o, 4, ln), (240 - o - ln, 236, ln, 4), (0, 240 - o - ln, 4, ln), (o, 0, ln, 4)][i]
            els.append(["r", *r, 0, color])
    if show:
        els.append(["d", 91, 152, 26, 50, 6, now.second // 10, color])
        els.append(["d", 123, 152, 26, 50, 6, now.second % 10, color])
    text = [ord(c) for c in "Mrz"]  # cp437 umlaut check in the mirror font
    els.append(["t", 84, 214, 2, 0xFFFF, text])
    return {"screen": "page", "page": 0, "party": False, "els": els}


class H(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        STATE["log"].append(fmt % args)

    def send_json(self, code, obj):
        body = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def authed(self):
        if not STATE["auth"]:
            return True
        ok = self.headers.get("Authorization", "") == "Bearer " + STATE["token"]
        if not ok:
            self.send_json(401, {"status": "error", "message": "Invalid or missing token"})
        return ok

    def body(self):
        n = int(self.headers.get("Content-Length", 0) or 0)
        try:
            return json.loads(self.rfile.read(n) or b"{}")
        except ValueError:
            return None

    def do_GET(self):
        path = self.path.split("?")[0]
        if path.startswith("/api/"):
            return self.api_get(path)
        if path == "/":
            path = "/index.html"
        f = os.path.normpath(os.path.join(WEB, path.lstrip("/")))
        if not f.startswith(os.path.normpath(WEB)) or not os.path.isfile(f):
            self.send_response(404)
            self.end_headers()
            return
        data = open(f, "rb").read()
        self.send_response(200)
        self.send_header("Content-Type", TYPES.get(os.path.splitext(f)[1], "application/octet-stream"))
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def api_get(self, path):
        if path == "/api/v1/auth":
            return self.send_json(200, {"enabled": STATE["auth"], "token_set": True})
        if not self.authed():
            return
        if path == "/api/v1/token/check":
            ok = (not STATE["auth"]) or self.headers.get("Authorization") == "Bearer " + STATE["token"]
            return self.send_json(200 if ok else 401, {"status": "ok" if ok else "error"})
        if path == "/api/v1/clock/config":
            return self.send_json(200, STATE["cfg"])
        if path == "/api/v1/clock/state":
            now = datetime.now()
            cd = {"configured": False, "target": STATE["cfg"]["countdown_target"], "reached": False,
                  "total_seconds": 0, "days": 0, "workdays": 0, "hours": 0, "minutes": 0, "hms": "0:00:00"}
            t = STATE["cfg"]["countdown_target"]
            if t:
                tgt = datetime.strptime(t[:16], "%Y-%m-%dT%H:%M")
                rem = int((tgt - now).total_seconds())
                cd["configured"] = True
                if rem <= 0:
                    cd["reached"] = True
                else:
                    cd.update(total_seconds=rem, days=rem // 86400, hours=rem // 3600, minutes=rem // 60,
                              workdays=workdays(now.date(), tgt.date()),
                              hms=f"{rem // 3600}:{rem % 3600 // 60:02d}:{rem % 60:02d}")
            return self.send_json(200, {"time_valid": True, "local_time": now.strftime("%Y-%m-%d %H:%M:%S"),
                                        "tz_name": STATE["cfg"]["tz_name"], "dst": False, "page": STATE["page"],
                                        "countdown": cd})
        if path == "/api/v1/display/frame":
            return self.send_json(200, mock_frame())
        if path == "/api/v1/wifi/networks":
            return self.send_json(200, {"networks": [{"ssid": n["ssid"], "has_password": bool(n["password"])}
                                                     for n in STATE["wifi"]], "max": 5, "connected": True,
                                        "connected_ssid": "MyHomeWiFi"})
        if path == "/api/v1/wifi/status":
            return self.send_json(200, {"connected": True, "ssid": "MyHomeWiFi", "ip": "127.0.0.1"})
        if path == "/api/v1/wifi/scan":
            return self.send_json(200, [{"ssid": "MyHomeWiFi", "rssi": -55, "enc": 4},
                                        {"ssid": "Neighbour", "rssi": -80, "enc": 4}])
        self.send_json(404, {"status": "error", "message": "not mocked"})

    def do_POST(self):
        path = self.path.split("?")[0]
        if not self.authed():
            return
        b = self.body()
        if b is None:
            return self.send_json(400, {"status": "error", "message": "Invalid JSON"})
        if path == "/api/v1/clock/config":
            t = b.get("countdown_target", STATE["cfg"]["countdown_target"])
            if t:
                try:
                    datetime.strptime(t[:16], "%Y-%m-%dT%H:%M")
                except ValueError:
                    return self.send_json(400, {"status": "error", "message": "countdown_target: invalid"})
            if "pages" in b and not 1 <= b["pages"] <= 7:
                return self.send_json(400, {"status": "error", "message": "pages: 1..7"})
            if "page_seconds" in b and not 3 <= b["page_seconds"] <= 3600:
                return self.send_json(400, {"status": "error", "message": "page_seconds: 3..3600"})
            STATE["cfg"].update({k: v for k, v in b.items() if k in STATE["cfg"]})
            return self.send_json(200, {"status": "ok", **STATE["cfg"]})
        if path == "/api/v1/clock/page":
            STATE["page"] = b.get("page", 0)
            return self.send_json(200, {"status": "ok", "page": STATE["page"]})
        if path == "/api/v1/wifi/networks":
            nets = b.get("networks", [])
            if len(nets) > 5:
                return self.send_json(400, {"status": "error", "message": "networks: at most 5 entries"})
            old = {n["ssid"]: n["password"] for n in STATE["wifi"]}
            new = []
            for n in nets:
                if not 1 <= len(n.get("ssid", "")) <= 32:
                    return self.send_json(400, {"status": "error", "message": "ssid: 1..32 characters"})
                pw = n["password"] if "password" in n else old.get(n["ssid"], "")
                if pw and not 8 <= len(pw) <= 63:
                    return self.send_json(400, {"status": "error", "message": "password: empty or 8..63"})
                new.append({"ssid": n["ssid"], "password": pw})
            STATE["wifi"] = new
            return self.send_json(200, {"networks": [{"ssid": n["ssid"], "has_password": bool(n["password"])}
                                                     for n in new], "max": 5, "connected": True,
                                        "connected_ssid": "MyHomeWiFi"})
        if path == "/api/v1/auth":
            en = b.get("enabled")
            if en and self.headers.get("Authorization") != "Bearer " + STATE["token"]:
                return self.send_json(400, {"status": "error", "message": "Send the current token"})
            STATE["auth"] = bool(en)
            return self.send_json(200, {"enabled": STATE["auth"], "token_set": True})
        self.send_json(404, {"status": "error", "message": "not mocked"})


if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
    print(f"mock device on http://localhost:{port}/", flush=True)
    ThreadingHTTPServer(("127.0.0.1", port), H).serve_forever()
