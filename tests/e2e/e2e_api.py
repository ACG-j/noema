#!/usr/bin/env python3
"""Zero-dependency API, WebSocket, backend proxy, logging, and diagnostics E2E suite for Noema."""

from __future__ import annotations

import argparse
import base64
import hashlib
import http.server
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

# Valid 1x1 PNG bytes
PNG_1X1 = base64.b64decode(
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
)


class MockOneBotState:
    def __init__(self, password: str) -> None:
        self.lock = threading.Lock()
        self.password = password
        self.cookie = "ds_e2e_session=ok"
        self.csrf = "ds_e2e_csrf"
        self.qq_online = False
        self.login_started = False


def start_mock_onebot(state: MockOneBotState) -> tuple[http.server.ThreadingHTTPServer, int]:
    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, format: str, *args: object) -> None:  # noqa: A002
            return

        def _send_json(self, code: int, payload: object, extra_headers: dict[str, str] | None = None) -> None:
            raw = json.dumps(payload).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(raw)))
            if extra_headers:
                for k, v in extra_headers.items():
                    self.send_header(k, v)
            self.end_headers()
            self.wfile.write(raw)

        def _is_authed(self) -> bool:
            return state.cookie in (self.headers.get("Cookie") or "")

        def do_POST(self) -> None:  # noqa: N802
            length = int(self.headers.get("Content-Length") or "0")
            body = self.rfile.read(length).decode("utf-8") if length else "{}"
            if self.path == "/api/login":
                data = json.loads(body)
                if data.get("password") != state.password:
                    self._send_json(401, {"authenticated": False, "error": "bad password"})
                    return
                self._send_json(
                    200,
                    {"authenticated": True, "csrf": state.csrf},
                    {"Set-Cookie": f"{state.cookie}; Path=/; HttpOnly"},
                )
                return
            if self.path == "/__mock/confirm-login":
                with state.lock:
                    state.qq_online = True
                self._send_json(200, {"ok": True})
                return
            if not self._is_authed():
                self._send_json(401, {"error": "unauthorized"})
                return
            if self.path == "/api/management/login/start":
                with state.lock:
                    state.login_started = True
                self._send_json(200, {"ok": True})
                return
            if self.path == "/api/management/logout":
                with state.lock:
                    state.qq_online = False
                    state.login_started = False
                self._send_json(200, {"ok": True})
                return
            if self.path == "/api/qsign/install":
                raw = b"\x1b[31mboom\x1b[0m control\x07byte"
                self.send_response(500)
                self.send_header("Content-Type", "text/plain")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
                return
            self._send_json(404, {"error": "not_found"})

        def do_GET(self) -> None:  # noqa: N802
            if not self._is_authed():
                self._send_json(401, {"error": "unauthorized"})
                return
            if self.path == "/api/status":
                with state.lock:
                    online = state.qq_online
                self._send_json(
                    200,
                    {
                        "qq": "online" if online else "offline",
                        "onebot": "available" if online else "stopped",
                        "qsign": "healthy",
                        "account": {"user_id": "3937735147", "nickname": "Seika"} if online else {},
                        "version": {"app_name": "DeepSuki-QQNT", "app_version": "0.4.2-mock"},
                    },
                )
                return
            if self.path == "/api/login/qr":
                self.send_response(200)
                self.send_header("Content-Type", "image/png")
                self.send_header("Content-Length", str(len(PNG_1X1)))
                self.end_headers()
                self.wfile.write(PNG_1X1)
                return
            if self.path == "/api/contacts":
                self._send_json(
                    200,
                    {
                        "friends": [{"user_id": 10001, "nickname": "Alice", "remark": "Alice"}],
                        "groups": [{"group_id": 20002, "group_name": "Noema Test Group", "member_count": 42}],
                    },
                )
                return
            if self.path == "/api/qsign/status":
                self._send_json(200, {"ok": True, "worker_count": 1, "runtime_ready": True})
                return
            if self.path == "/api/logs":
                self._send_json(200, {"lines": ["mock backend started", "mock heartbeat ok"]})
                return
            self._send_json(404, {"error": "not_found"})

    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    port = srv.server_address[1]
    t = threading.Thread(target=srv.serve_forever, daemon=True)
    t.start()
    return srv, port


def http_req(
    base_url: str,
    method: str,
    path: str,
    body: object | None = None,
    token: str | None = None,
) -> tuple[int, dict[str, str], bytes]:
    data = json.dumps(body).encode("utf-8") if body is not None else None
    headers = {}
    if data is not None:
        headers["Content-Type"] = "application/json"
    if token:
        headers["Authorization"] = f"Bearer {token}"
    req = urllib.request.Request(f"{base_url}{path}", data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=15) as resp:
            return resp.status, {k.lower(): v for k, v in resp.headers.items()}, resp.read()
    except urllib.error.HTTPError as err:
        return err.code, {k.lower(): v for k, v in err.headers.items()}, err.read()


def ws_connect_and_read_first(host: str, port: int, path: str) -> tuple[int, str]:
    key = base64.b64encode(os.urandom(16)).decode("ascii")
    expected_accept = base64.b64encode(
        hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode("ascii")).digest()
    ).decode("ascii")
    with socket.create_connection((host, port), timeout=10) as sock:
        req = (
            f"GET {path} HTTP/1.1\r\n"
            f"Host: {host}:{port}\r\n"
            f"Upgrade: websocket\r\n"
            f"Connection: Upgrade\r\n"
            f"Sec-WebSocket-Key: {key}\r\n"
            f"Sec-WebSocket-Version: 13\r\n\r\n"
        )
        sock.sendall(req.encode("ascii"))
        buf = b""
        while b"\r\n\r\n" not in buf:
            chunk = sock.recv(4096)
            if not chunk:
                break
            buf += chunk
        header_bytes, rest = buf.split(b"\r\n\r\n", 1)
        status_line = header_bytes.split(b"\r\n", 1)[0].decode("ascii", "replace")
        status_code = int(status_line.split(" ")[1])
        if status_code != 101:
            return status_code, ""
        assert expected_accept.encode("ascii") in header_bytes, "invalid Sec-WebSocket-Accept"

        def recv_exact(n: int) -> bytes:
            nonlocal rest
            while len(rest) < n:
                chunk = sock.recv(4096)
                if not chunk:
                    raise EOFError("ws closed early")
                rest += chunk
            out, rest = rest[:n], rest[n:]
            return out

        head = recv_exact(2)
        length = head[1] & 0x7F
        if length == 126:
            length = struct.unpack("!H", recv_exact(2))[0]
        elif length == 127:
            length = struct.unpack("!Q", recv_exact(8))[0]
        payload = recv_exact(length).decode("utf-8")
        return 101, payload


def spawn_noema(
    cmd_prefix: list[str],
    cfg_path: Path,
    env: dict[str, str],
) -> tuple[subprocess.Popen[str], str, int]:
    proc = subprocess.Popen(
        [*cmd_prefix, "serve", "-c", str(cfg_path)],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        env=env,
    )
    deadline = time.time() + 20
    lines: list[str] = []
    port = 0
    assert proc.stdout is not None
    while time.time() < deadline:
        line = proc.stdout.readline()
        if not line:
            if proc.poll() is not None:
                raise RuntimeError(f"noema exited early ({proc.returncode}): {''.join(lines)}")
            continue
        lines.append(line)
        m = re.search(r"listening on http://127\.0\.0\.1:(\d+)", line)
        if m:
            port = int(m.group(1))
            break
    if not port:
        proc.terminate()
        raise RuntimeError(f"timed out waiting for noema listen line: {''.join(lines)}")
    return proc, f"http://127.0.0.1:{port}", port


def stop_proc(proc: subprocess.Popen[str]) -> None:
    if proc.poll() is not None:
        return
    proc.terminate()
    try:
        proc.wait(timeout=5)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait(timeout=5)


def run_suite(args: argparse.Namespace) -> None:
    cmd_prefix = [args.okrun, args.okb] if args.okrun else [args.binary]
    web_dist = str(Path(args.web_dist).resolve())

    tmp_root = Path(tempfile.mkdtemp(prefix="noema-e2e-api-"))
    mock_state = MockOneBotState("e2e-webui-pw")
    mock_srv, mock_port = start_mock_onebot(mock_state)
    proc: subprocess.Popen[str] | None = None
    proc2: subprocess.Popen[str] | None = None
    try:
        env = os.environ.copy()
        fake_home = tmp_root / "home"
        fake_home.mkdir()
        env["HOME"] = str(fake_home)
        env["USERPROFILE"] = str(fake_home)
        env["XDG_CONFIG_HOME"] = str(tmp_root / "xdg-config")
        env["XDG_STATE_HOME"] = str(tmp_root / "xdg-state")
        env["XLINGS_HOME"] = str(tmp_root / "xlings")

        env_file = tmp_root / "mock.env"
        env_file.write_text("DEEPSUKI_WEBUI_PASSWORD=e2e-webui-pw\n", encoding="utf-8")
        log_file = tmp_root / "noema.log"
        cfg_file = tmp_root / "config.json"

        cfg = {
            "listen_host": "127.0.0.1",
            "listen_port": 0,
            "web_dist_dir": web_dist,
            "personas_dir": str(tmp_root / "personas"),
            "sessions_file": str(tmp_root / "sessions.json"),
            "log_file": str(log_file),
            "api_token": "e2e-secret-token",
            "cors_origins": ["https://console.example"],
            "channels": [
                {
                    "id": "ch_e2e",
                    "protocol": "onebot_v11",
                    "driver": "onebot",
                    "endpoint": "ws://127.0.0.1:39999",
                    "access_token": "e2e-channel-token",
                    "enabled": False,
                }
            ],
            "agents": [],
            "services": [],
        }
        cfg_file.write_text(json.dumps(cfg, indent=2), encoding="utf-8")

        proc, base, port = spawn_noema(cmd_prefix, cfg_file, env)
        tok = "e2e-secret-token"

        # 1. Static WebUI + public health
        st, hdrs, body = http_req(base, "GET", "/")
        assert st == 200 and b'id="app"' in body, f"web root failed: {st}"
        assert "text/html" in hdrs.get("content-type", "")

        st, _, body = http_req(base, "GET", "/api/v1/health")
        assert st == 200 and json.loads(body)["ok"] is True

        # 2. Auth enforcement & request_id
        st, hdrs, body = http_req(base, "GET", "/api/v1/status")
        assert st == 401, f"expected 401, got {st}"
        err_json = json.loads(body)
        assert err_json["error"] == "unauthorized"
        assert err_json.get("request_id", "").startswith("req-")
        assert hdrs.get("x-request-id") == err_json["request_id"]

        st, _, body = http_req(base, "GET", "/api/v1/status", token=tok)
        assert st == 200 and json.loads(body)["service"] == "noema"

        # 3. WS /api/v1/events auth & hello frame
        ws_code, _ = ws_connect_and_read_first("127.0.0.1", port, "/api/v1/events")
        assert ws_code == 401, f"expected WS 401, got {ws_code}"
        ws_code, hello = ws_connect_and_read_first("127.0.0.1", port, f"/api/v1/events?token={tok}")
        assert ws_code == 101 and '"type":"hello"' in hello, f"ws hello failed: {ws_code} {hello}"

        # 4. Probe must NOT hit OpenKAL [system:38] ENOSYS
        st, _, body = http_req(base, "GET", "/api/v1/setup/probe", token=tok)
        assert st == 200, f"setup/probe failed: {st} {body}"
        probe_text = body.decode("utf-8")
        assert "Function not implemented" not in probe_text and "system:38" not in probe_text
        probe = json.loads(probe_text)
        assert "subos_prereq" in probe and "miyu" in probe

        # 5. Attach mock OneBot backend & run full QR login -> online -> contacts -> logout flow
        st, _, body = http_req(
            base,
            "POST",
            "/api/v1/services",
            {
                "id": "qq_mock",
                "label": "Mock QQ",
                "mode": "attach",
                "backend_url": f"http://127.0.0.1:{mock_port}",
                "backend_env_file": str(env_file),
            },
            token=tok,
        )
        assert st == 201, f"attach failed: {st} {body}"

        st, _, body = http_req(base, "GET", "/api/v1/services/qq_mock/backend/status", token=tok)
        assert st == 200 and json.loads(body)["qq"] == "offline"

        st, _, body = http_req(base, "POST", "/api/v1/services/qq_mock/backend/login/start", {}, token=tok)
        assert st == 200

        st, hdrs, qr_bytes = http_req(base, "GET", "/api/v1/services/qq_mock/backend/qr", token=tok)
        assert st == 200 and qr_bytes.startswith(b"\x89PNG"), f"bad QR: {st} {hdrs}"

        # ANSI/control bytes in upstream error must still produce valid JSON
        st, _, body = http_req(base, "POST", "/api/v1/services/qq_mock/backend/qsign/install", {}, token=tok)
        assert st == 500, f"expected 500, got {st}"
        parsed_ansi_err = json.loads(body.decode("utf-8"))
        assert parsed_ansi_err["error"] == "backend_error"
        assert "\x1b" not in parsed_ansi_err.get("message", "")
        assert parsed_ansi_err.get("request_id", "").startswith("req-")

        # Confirm login on mock backend & verify online status + contacts + qsign
        st, _, _ = http_req(f"http://127.0.0.1:{mock_port}", "POST", "/__mock/confirm-login", {})
        assert st == 200
        st, _, body = http_req(base, "GET", "/api/v1/services/qq_mock/backend/status", token=tok)
        st_json = json.loads(body)
        assert st == 200 and st_json["qq"] == "online" and st_json["account"]["nickname"] == "Seika"

        st, _, body = http_req(base, "GET", "/api/v1/services/qq_mock/backend/contacts", token=tok)
        contacts = json.loads(body)
        assert st == 200 and len(contacts["friends"]) == 1 and len(contacts["groups"]) == 1

        st, _, body = http_req(base, "GET", "/api/v1/services/qq_mock/backend/qsign", token=tok)
        assert st == 200 and json.loads(body)["ok"] is True

        st, _, _ = http_req(base, "POST", "/api/v1/services/qq_mock/backend/logout", {}, token=tok)
        assert st == 200
        st, _, body = http_req(base, "GET", "/api/v1/services/qq_mock/backend/status", token=tok)
        assert st == 200 and json.loads(body)["qq"] == "offline"

        # 6. Logs filtering + diagnostics secret redaction
        st, _, body = http_req(base, "GET", "/api/v1/logs?level=error&source=http&q=backend_error", token=tok)
        assert st == 200
        err_logs = json.loads(body)
        assert len(err_logs) >= 1, f"expected logged 500 error, got: {err_logs}"

        st, _, body = http_req(base, "GET", "/api/v1/diagnostics", token=tok)
        assert st == 200
        diag_raw = body.decode("utf-8")
        diag = json.loads(diag_raw)
        assert diag["api_token_set"] is True
        assert diag["channels"][0]["access_token_set"] is True
        assert "e2e-secret-token" not in diag_raw
        assert "e2e-channel-token" not in diag_raw
        assert "e2e-webui-pw" not in diag_raw
        assert diag["log_file"] == str(log_file)

        # 7. Persistent log file exists on disk
        assert log_file.is_file() and log_file.read_text(encoding="utf-8").strip(), "log_file empty"

        # 8. Delete mock service and verify persistence across restart
        st, _, _ = http_req(base, "DELETE", "/api/v1/services/qq_mock", token=tok)
        assert st == 204
        stop_proc(proc)
        proc = None

        proc2, base2, _ = spawn_noema(cmd_prefix, cfg_file, env)
        st, _, body = http_req(base2, "GET", "/api/v1/services", token=tok)
        assert st == 200 and json.loads(body) == []
        print("E2E API suite: ALL PASSED")
    finally:
        if proc:
            stop_proc(proc)
        if proc2:
            stop_proc(proc2)
        mock_srv.shutdown()
        mock_srv.server_close()
        shutil.rmtree(tmp_root, ignore_errors=True)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", default="", help="Path to native noema binary")
    parser.add_argument("--okrun", default="", help="Path to okrun executable (for OpenKAL .okb testing)")
    parser.add_argument("--okb", default="", help="Path to noema-*.okb bundle")
    parser.add_argument("--web-dist", default="apps/web/dist", help="Path to built web dist directory")
    args = parser.parse_args()
    if not args.binary and not (args.okrun and args.okb):
        parser.error("provide either --binary or both --okrun and --okb")
    run_suite(args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
