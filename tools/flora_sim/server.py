"""Standalone HTTP test double for Flora32. No hardware or broker access."""
import argparse
import json
import math
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Lock


class Garden:
    def __init__(self, clock=time.monotonic):
        self.clock = clock
        self.last = clock()
        self.moisture = [34., 46., 58., 27.]
        self.level = 80.
        self.active = None
        self.deadline = 0
        self.event = "Стенд готов"

    def stop(self, reason):
        self.active = None
        self.event = reason

    def update(self):
        now = self.clock()
        elapsed = now - self.last
        if self.active:
            seconds = min(now, self.deadline) - self.last
            seconds = min(seconds, (self.level - 10) / 0.5)
            self.level -= seconds * 0.5
            idx = self.active - 1
            self.moisture[idx] = min(100, self.moisture[idx] + seconds * 1.48) + seconds * 0.02
            if self.level <= 10:
                self.stop("Полив остановлен — мало воды")
            elif now >= self.deadline:
                self.stop("Полив завершён по таймеру")
        self.moisture = [max(0, min(100, m - elapsed * 0.02)) for m in self.moisture]
        self.last = now

    def command(self, data):
        self.update()
        cmd = data.get("command")
        if cmd == "STOP":
            self.stop("Остановлено вручную")
        elif cmd == "EMPTY":
            self.level = 5
            self.stop("Мало воды — полив заблокирован")
        elif cmd == "REFILL":
            self.level = 100
            self.event = "Бочка заполнена"
        elif cmd == "WATER_FOR":
            zone, duration = data.get("zone"), data.get("duration_sec")
            if type(zone) is not int or not 1 <= zone <= len(self.moisture):
                return "INVALID_ZONE"
            if type(duration) is not int or not 1 <= duration <= 120:
                return "INVALID_DURATION"
            if self.level <= 10:
                return "SAFETY_LOCK"
            self.active = zone
            self.deadline = self.last + duration
            self.event = f"Полив грядки {zone}"
        else:
            return "INVALID_COMMAND"

    def state(self):
        self.update()
        return {
            "simulated": True,
            "climate": {"temperature_c": round(23 + math.sin(self.last / 15), 1),
                        "humidity_percent": round(62 + 4 * math.cos(self.last / 20), 1),
                        "valid": True},
            "water": {"level_percent": round(self.level, 1), "valid": True,
                      "status": "LOW" if self.level <= 10 else "OK"},
            "pump": {"running": bool(self.active), "active_zone": self.active,
                     "current_ma": 850 if self.active else 0,
                     "remaining_sec": math.ceil(self.deadline - self.last) if self.active else 0},
            "zones": [{"zone": i, "moisture": round(m, 1), "sensor_valid": True,
                       "valve": i == self.active} for i, m in enumerate(self.moisture, 1)],
            "event": self.event,
        }


class Handler(BaseHTTPRequestHandler):
    garden = Garden()
    lock = Lock()

    def reply(self, data, code=200):
        html = isinstance(data, bytes)
        body = data if html else json.dumps(data, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header("Content-Type", ("text/html" if html else "application/json") + "; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == "/":
            return self.reply(Path(__file__).with_name("index.html").read_bytes())
        if self.path != "/state":
            return self.send_error(404)
        with self.lock:
            state = self.garden.state()
        self.reply(state)

    def do_POST(self):
        if self.path != "/command":
            return self.send_error(404)
        try:
            size = int(self.headers.get("Content-Length", "0"))
            if not 0 < size <= 2048 or self.headers.get_content_type() != "application/json":
                raise ValueError
            data = json.loads(self.rfile.read(size))
            if not isinstance(data, dict):
                raise ValueError
        except ValueError:
            return self.reply({"error": "INVALID_JSON"}, 400)
        with self.lock:
            error = self.garden.command(data)
            state = self.garden.state()
        if error:
            return self.reply({"error": error}, 409 if error == "SAFETY_LOCK" else 400)
        self.reply(state)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8081)
    args = parser.parse_args()
    with ThreadingHTTPServer((args.host, args.port), Handler) as server:
        print(f"Flora32 simulator http://{args.host}:{args.port}/  Ctrl+C to stop")
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
