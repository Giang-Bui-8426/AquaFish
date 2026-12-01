import argparse
import json
import socket
import os
import time
import uuid
import math
import hmac
from pathlib import Path
import threading
from collections import deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit
from dotenv import load_dotenv
from AI import AI, ROOT
from database import init_db, save_meal, get_meals

SETTINGS_FILE = Path(__file__).with_name("settings.json")
load_dotenv(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".env"))
# Gioi han trung voi firmware va slider HTML.
LIMITS = {"DirtyThreshold": (1, 100), "WeakSeconds": (1, 30),
          "MaxFoodDropPct": (1, 50), "ManualPWM": (0, 100),
          "WATER_LOW_PCT": (0, 100), "WATER_HIGH_PCT": (0, 100),
          "FOOD_LOW_PCT": (0, 100), "FOOD_HIGH_PCT": (0, 100)}

# Giá trị khởi tạo đồng bộ với cấu hình firmware hiện tại.
DEFAULT_SETTINGS = {
    "DirtyThreshold": 70,
    "WeakSeconds": 6,
    "MaxFoodDropPct": 30,
    "ManualPWM": 65,
    "WATER_LOW_PCT": 20,
    "WATER_HIGH_PCT": 80,
    "FOOD_LOW_PCT": 10,
    "FOOD_HIGH_PCT": 80,
}


def valid_settings(cfg):
    return (isinstance(cfg, dict) and cfg.keys() == LIMITS.keys()
            and all(type(cfg[k]) is int and lo <= cfg[k] <= hi
                    for k, (lo, hi) in LIMITS.items())
            and cfg["WATER_LOW_PCT"] < cfg["WATER_HIGH_PCT"]
            and cfg["FOOD_LOW_PCT"] < cfg["FOOD_HIGH_PCT"])
def load_settings():
    if SETTINGS_FILE.exists():
        cfg = json.loads(
            SETTINGS_FILE.read_text(encoding="utf-8")
        )

        if valid_settings(cfg):
            return cfg

        raise ValueError("Invalid settings.json")

    cfg = DEFAULT_SETTINGS.copy()
    save_settings(cfg)
    return cfg


def save_settings(cfg):
    SETTINGS_FILE.write_text(
        json.dumps(cfg, indent=4),
        encoding="utf-8"
    )

class Server(ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, address, ai, key):
        self.ai = ai
        self.key = key
        self.lock = threading.Lock()
        self.snapshot = None
        self.last_seen = 0.0

        self.pending = deque()
        self.sent_id = None # id vừa gữi , chờ xác nhận ack
        self.settings = load_settings()
        super().__init__(address, Handler)

    def online(self):
        return self.snapshot is not None and time.monotonic() - self.last_seen < 12

    def expire_actions(self):
        now = time.monotonic()

        while self.pending and self.pending[0][0] <= now:
            _, action = self.pending.popleft()

            if action["id"] == self.sent_id:
                self.sent_id = None

    
    def device(self, data):
        state = {}

        # Chuyen enum so tu ESP32 thanh chuoi cho Dashboard.
        for k, labels in {
            "feed": ("IDLE", "AUTO", "MANUAL"),
            "water": ("IDLE", "DRAIN", "PAUSE", "FILL", "RELIEF"),
            "ai": ("NONE", "WEAK", "MEDIUM", "STRONG"),
            "fault": ("NONE", "FOOD_SENSOR", "WATER_SENSOR", "BAD_START",
                    "DRAIN_TIMEOUT", "FILL_TIMEOUT", "AI_TIMEOUT")
        }.items():
            n = data[k]
            if type(n) is not int or not 0 <= n < len(labels):
                raise ValueError(k)
            state[k] = labels[n]

        # Du lieu cam bien.
        for k in ("foodPct", "waterPct", "dirtyPct"):
            n = data[k]
            if n is not None and (
                type(n) not in (int, float) or not 0 <= n <= 100
            ):
                raise ValueError(k)
            state[k] = n

        # Trang thai he thong.
        for k, maximum in (
            ("servoPct", 100), ("confidence", 100),
            ("feedCount", 65535), ("waterCount", 65535),
            ("aiSession", 0xffffffff)
        ):
            n = data[k]
            if type(n) is not int or not 0 <= n <= maximum:
                raise ValueError(k)
            state[k] = n

        # Lich su bua an.
        meal = data["meal"]

        if meal is not None and (
            type(meal) not in (int, float)
            or not math.isfinite(meal)
            or meal < 0
        ):
            raise ValueError("meal")

        # ACK tu ESP32.
        ack, ok = data["ack"], data["ackOk"]
        if not isinstance(ack, str) or type(ok) is not bool:
            raise ValueError("ack")

        if meal is not None:
            save_meal(meal)
        with self.lock:
            if not self.online():
                self.pending.clear()
                self.sent_id = None

                if self.settings is not None:
                    action = {
                        "id": uuid.uuid4().hex,
                        "settings": self.settings.copy()}
                    self.pending.append(
                        (time.monotonic() + 10, action))
            self.expire_actions()

            # Dashboard luôn cần đủ 8 tham số ngay từ lần kết nối đầu tiên.
            state["settings"] = self.settings.copy()
            state["meals"] = get_meals()
            
            self.snapshot = state
            self.last_seen = time.monotonic()

            # Xac nhan Action da duoc ESP32 xu ly.
            if (self.pending and self.sent_id == self.pending[0][1]["id"]
                    and ack == self.sent_id):
                self.pending.popleft()
                self.sent_id = None

            # Gui lai Action dang cho hoac lay Action tiep theo.
            if self.pending:
                self.sent_id = self.pending[0][1]["id"]
                return {"action": self.pending[0][1]}

            self.sent_id = None
            return {"action": None}


    
    def enqueue(self, path, data):
        with self.lock:
            if not self.online():
                return {"error": "ESP32 mat ket noi"}, 503

            self.expire_actions()
            action = {}
            cmd_data = None

            # Dashboard gui lenh theo API cu.
            if path == "/api/cmd":
                cmd_data = {"name": data.get("cmd")}

                if cmd_data["name"] in ("MANUAL_FEED", "WATER"):
                    cmd_data["on"] = data.get("on")

            # Dashboard gửi từng setting (một slider mỗi lần).
            # Server ghép patch thành đủ 8 giá trị để firmware ApplySettings().
            elif path == "/api/settings":
                if (not isinstance(data, dict) or not data
                        or not data.keys() <= LIMITS.keys()):
                    raise ValueError("settings")

                cfg = self.settings.copy()
                cfg.update(data)

                if not valid_settings(cfg):
                    raise ValueError("settings")

                action["settings"] = cfg

            # Dashboard gui ca cmd va settings.
            else:
                if "settings" in data:
                    if not valid_settings(data["settings"]):
                        raise ValueError("settings")

                    action["settings"] = dict(data["settings"])

                if "cmd" in data:
                    cmd_data = data["cmd"]

            # Chuan hoa cmd theo format ESP32.
            if cmd_data is not None:
                if not isinstance(cmd_data, dict):
                    raise ValueError("cmd")

                name = cmd_data.get("name")

                if name not in (
                    "MANUAL_FEED", "WATER", "AUTO", "AUTO_STOP", "STOP"
                ):
                    raise ValueError("cmd")

                cmd = {"name": name}

                if name in ("MANUAL_FEED", "WATER"):
                    if type(cmd_data.get("on")) is not bool:
                        raise ValueError("on")

                    cmd["on"] = cmd_data["on"]

                action["cmd"] = cmd

            if not action:
                raise ValueError("Empty action")

            # STOP huy cac command chua gui, nhung giu lai settings.
            name = action.get("cmd", {}).get("name")

            if name == "STOP":
                kept = deque()

                for expires, queued in self.pending:
                    if queued["id"] == self.sent_id:
                        kept.append((expires, queued))
                    else:
                        queued.pop("cmd", None)

                        if "settings" in queued:
                            kept.append((expires, queued))

                self.pending = kept

            elif name == "AUTO_STOP":
                kept = deque()

                for expires, queued in self.pending:
                    if (queued["id"] != self.sent_id
                            and queued.get("cmd", {}).get("name")
                            in ("AUTO", "AUTO_STOP")):
                        queued.pop("cmd", None)

                        if "settings" not in queued:
                            continue

                    kept.append((expires, queued))

                self.pending = kept

            # Tim Action cuoi cung chua duoc gui de ghep.
            target = None

            if self.pending:
                last = self.pending[-1][1]

                if last["id"] != self.sent_id:
                    target = last

            # Ghep Settings va Command vao cung mot Action.
            if target is not None and not (
                "cmd" in action and "cmd" in target
            ):
                if "settings" in action:
                    target["settings"] = action["settings"]
                    self.settings = action["settings"].copy()
                    save_settings(self.settings)

                if "cmd" in action:
                    target["cmd"] = action["cmd"]

                return {"queued": True, "id": target["id"]}, 202

            if len(self.pending) >= 16:
                return {"error": "Hang doi day"}, 503

            action["id"] = uuid.uuid4().hex
            self.pending.append((time.monotonic() + 10, action))

            if "settings" in action:
                self.settings = action["settings"].copy()
                save_settings(self.settings)

            return {"queued": True, "id": action["id"]}, 202


class Handler(BaseHTTPRequestHandler):
    def setup(self):
        super().setup()
        self.connection.settimeout(10)

    def send_bytes(self, raw, content_type, code=200):
        self.send_response(code)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(raw)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        try:
            self.wfile.write(raw)
        except (BrokenPipeError, ConnectionResetError, TimeoutError):
            pass

    def respond(self, data, code=200):
        self.send_bytes(json.dumps(data, ensure_ascii=False, allow_nan=False).encode("utf-8"),
                        "application/json; charset=utf-8", code)

    def read_json(self):
        if self.headers.get_content_type() != "application/json":
            raise ValueError("Can Content-Type application/json")
        length = int(self.headers.get("Content-Length", "0"))
        if not 0 < length <= 8192:
            raise ValueError("Content-Length khong hop le")
        data = json.loads(self.rfile.read(length))
        if not isinstance(data, dict):
            raise ValueError("Can JSON object")
        return data

    def authorized(self, device=False):
        if not device:
            return True
        good = hmac.compare_digest(self.headers.get("X-API-Key", ""),self.server.key)

        if not good:
            self.respond({"error": "Invalid API key"}, 401)
        return good

    @staticmethod
    def query_int(query, name, low, high, default=None):
        values = query.get(name)
        if values is None and default is not None:
            return default
        if not values or len(values) != 1:
            raise ValueError(name)
        value = int(values[0])
        if not low <= value <= high:
            raise ValueError(name)
        return value

    def send_video(self, buoi):
        file = self.server.ai.media_file(buoi)
        size = file.stat().st_size
        start, end = 0, size - 1
        range_header = self.headers.get("Range", "")
        partial = bool(range_header)
        if partial:
            try:
                if not range_header.startswith("bytes=") or "," in range_header:
                    raise ValueError()
                a, b = range_header[6:].split("-", 1)
                if a:
                    start = int(a)
                    if b:
                        end = min(end, int(b))
                elif b and int(b) > 0:
                    start = max(0, size - int(b))
                else:
                    raise ValueError()
                if not 0 <= start <= end < size:
                    raise ValueError()
            except ValueError:
                self.send_response(416)
                self.send_header("Content-Range", f"bytes */{size}")
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
        self.send_response(206 if partial else 200)
        self.send_header("Content-Type", "video/mp4")
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Length", str(end - start + 1))
        if partial:
            self.send_header("Content-Range", f"bytes {start}-{end}/{size}")
        self.end_headers()
        try:
            with file.open("rb") as stream:
                stream.seek(start)
                remaining = end - start + 1
                while remaining:
                    chunk = stream.read(min(65536, remaining))
                    if not chunk:
                        break
                    self.wfile.write(chunk)
                    remaining -= len(chunk)
        except (BrokenPipeError, ConnectionResetError, TimeoutError):
            pass

    def do_GET(self):
        url = urlsplit(self.path)
        path, query = url.path, parse_qs(url.query)
        if not self.authorized(device=path == "/api/feeding"):
            return
        ai = self.server.ai
        try:
            if path == "/":
                return self.send_bytes((ROOT / "dashboard.html").read_bytes(), "text/html; charset=utf-8")
            if path == "/api/status":
                with self.server.lock:
                    online = self.server.online()
                    state = self.server.snapshot
                return self.respond(state if online else {"error": "ESP32 mat ket noi"}, 200 if online else 503)
            if path == "/status":
                return self.respond(ai.status())
            if path == "/media":
                return self.send_video(self.query_int(query, "buoi", 1, 2))
            if path == "/api/feeding":
                session = self.query_int(query, "session", 1, 0xFFFFFFFF)
                boot = self.query_int(query, "boot", 0, 0xFFFFFFFF, default=0)
                result = ai.feeding(session, boot)
                if result is None:
                    return self.respond({"error": "Khong co du lieu AI moi / phien da het han"}, 503)
                return self.respond(result)
        except ValueError:
            return self.respond({"error": "Tham so khong hop le"}, 400)
        except FileNotFoundError:
            return self.respond({"error": "Khong tim thay file"}, 404)
        return self.respond({"error": "Khong co API nay"}, 404)

    def do_POST(self):
        path = urlsplit(self.path).path
        ai = self.server.ai
        if not self.authorized(device=path == "/api/device"):
            return
        if path not in ("/api/device", "/api/cmd", "/api/settings","/api/action", "/choose", "/playback"):
            return self.respond({"error": "Khong co API nay"}, 404)
        try:
            data = self.read_json()
            if path == "/api/device":
                return self.respond(self.server.device(data))
            if path in ("/api/cmd", "/api/settings", "/api/action"):
                result, code = self.server.enqueue(path, data)
                return self.respond(result, code)
            if path == "/choose":
                buoi = data["buoi"]
                if type(buoi) is not int or buoi not in (1, 2):
                    raise ValueError()
                if not ai.choose(buoi):
                    return self.respond({"error": "Dang AUTO, hay tat AUTO truoc"}, 409)
                return self.respond({"buoi": buoi, "total": len(ai.playlists[buoi])})
            session, run_id, position = data["session"], data["run_id"], data["time"]
            if type(session) is not int or not isinstance(run_id, str) or type(position) not in (int, float):
                raise ValueError()
            if not ai.playback(session, run_id, position):
                return self.respond({"error": "Session hoac thoi gian khong hop le"}, 409)
            return self.respond({"ok": True})
        except (ValueError, KeyError, TypeError, OverflowError, socket.timeout):
            return self.respond({"error": "JSON khong hop le"}, 400)

    def log_message(self, fmt, *args):
        if urlsplit(self.path).path not in ("/status", "/api/status", "/playback", "/api/device"):
            super().log_message(fmt, *args)

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--checkpoint", default="best.pt")
    parser.add_argument("--session-timeout", type=float, default=10.0)
    parser.add_argument("--port", type=int, default=8000)
    args = parser.parse_args()
    key = os.getenv("FISHFEED_API_KEY", "")

    if not key:
        parser.error("Dat FISHFEED_API_KEY truoc khi chay")
    init_db()
    ai = AI(args.checkpoint, args.session_timeout)
    try:
        with Server(("0.0.0.0", args.port), ai, key) as server:
            print(f"Dashboard: http://localhost:{args.port}", flush=True)
            server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        ai.close()
