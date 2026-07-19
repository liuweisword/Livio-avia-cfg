#!/usr/bin/env python3
"""Local-only UI server for aviactl. No configuration is changed without a POST."""
import json, os, socket, subprocess
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

ROOT = Path(__file__).resolve().parent
BIN = ROOT / "build" / "aviactl"
ALLOWED = {"info": 0, "get-return": 0, "get-imu": 0, "get-fan": 0, "get-extrinsic": 0,
           "get-high": 0, "get-scan": 0, "get-slot": 0, "set-return": 1, "set-imu": 1,
           "set-high": 1, "set-scan": 1, "set-slot": 1, "set-fan": 1, "sampling": 1,
           "set-mode": 1, "set-extrinsic": 6, "get-ip": 0, "set-ip": 3, "set-dhcp": 0}

class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs): super().__init__(*args, directory=ROOT / "web", **kwargs)
    def do_GET(self):
        u = urlparse(self.path)
        if u.path != "/api/run": return super().do_GET()
        q = parse_qs(u.query); action = q.get("action", [""])[0]; values = q.get("v", [])
        self.reply(self.run(action, values));
    def do_POST(self):
        if self.path != "/api/run": self.send_error(404); return
        try:
            payload = json.loads(self.rfile.read(int(self.headers.get("Content-Length", "0"))))
            self.reply(self.run(payload.get("action", ""), payload.get("values", [])))
        except (ValueError, TypeError): self.reply({"ok": False, "error": "请求格式无效"}, 400)
    def run(self, action, values):
        if action not in ALLOWED or len(values) != ALLOWED[action]: return {"ok": False, "error": "操作或参数无效"}
        if not BIN.exists(): return {"ok": False, "error": "未构建 aviactl；请先执行 ./run.sh"}
        try:
            done = subprocess.run([str(BIN), action, *map(str, values)], text=True, capture_output=True, timeout=15)
            return json.loads(done.stdout.strip().splitlines()[-1])
        except subprocess.TimeoutExpired: return {"ok": False, "error": "SDK 命令超时"}
        except (IndexError, json.JSONDecodeError): return {"ok": False, "error": "工具输出异常"}
    def reply(self, body, code=200):
        data = json.dumps(body, ensure_ascii=False).encode(); self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8"); self.send_header("Content-Length", str(len(data))); self.end_headers(); self.wfile.write(data)

if __name__ == "__main__":
    # Avoid colliding with an older instance that may still be open in a terminal.
    for port in range(8765, 8786):
        try:
            httpd = ThreadingHTTPServer(("127.0.0.1", port), Handler)
            break
        except OSError as error:
            if error.errno != 48 or port == 8785:
                raise
    print(f"Livox Avia Config UI: http://127.0.0.1:{port}")
    httpd.serve_forever()
