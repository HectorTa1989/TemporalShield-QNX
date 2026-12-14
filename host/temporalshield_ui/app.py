"""Loopback dashboard and TCP adapter for a QNX guest stream."""

import argparse
from collections import deque
from html import escape
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import math
from pathlib import Path
import platform
import queue
import secrets
import select
import socket
import threading
import time

from .protocol import MAX_LINE, UINT32_MAX, decode, encode_command

STATIC = Path(__file__).with_name("static")
WINDOW = 4096


def distribution(values):
    values = sorted(values)
    if not values:
        return {"n": 0, "p50": None, "p95": None, "p99": None, "max": None}
    return {
        "n": len(values),
        **{name: values[math.ceil(len(values) * pct) - 1]
           for name, pct in (("p50", .50), ("p95", .95), ("p99", .99))},
        "max": values[-1],
    }


def summarize(ticks):
    observations = {key: [] for key in ("end_to_end", "sensor", "planner", "guardian", "ipc", "jitter")}
    last_plan = 0
    for r in ticks:
        sensor, start, finish, _, tick, decision, actuator, capture = r["t"]
        if r["sensor"][0]:
            observations["sensor"].append(tick - sensor)
        if r["plan"][0] > last_plan:
            last_plan = r["plan"][0]
            observations["planner"].append(finish - start)
        if r["accepted"]:
            observations["end_to_end"].append(actuator - capture)
        observations["guardian"].append(decision - tick)
        observations["jitter"].append(r["jitter_us"])
        if r["ipc_us"]:
            observations["ipc"].append(r["ipc_us"])
    return {key: distribution(values) for key, values in observations.items()}


class RunStore:
    def __init__(self, environment):
        self.lock = threading.Lock()
        self.environment = environment
        self.hello = None
        self.ticks = deque(maxlen=WINDOW)
        self.events = deque(maxlen=192)
        self.connected = False
        self.error = "Waiting for a QNX guest"
        self.updated = 0
        self.gaps = 0

    def open(self, hello):
        with self.lock:
            if self.hello != hello:
                self.ticks.clear()
                self.events.clear()
                self.gaps = 0
            self.hello = hello
            self.connected = True
            self.updated = 0
            self.error = "Waiting for control ticks"

    def disconnect(self, message):
        with self.lock:
            self.connected = False
            self.error = message

    def add(self, tick):
        with self.lock:
            if not self.connected or not self.hello:
                raise ValueError("Tick before handshake")
            last = self.ticks[-1] if self.ticks else None
            if last:
                if tick["seq"] <= last["seq"] or tick["t"][4] <= last["t"][4] or any(
                    new < old for new, old in zip(tick["counts"], last["counts"])
                ):
                    raise ValueError("Regressed telemetry sequence or counters")
                self.gaps += tick["seq"] - last["seq"] - 1
            self.ticks.append(tick)
            self.updated = time.monotonic()
            self.error = ""
            changed = any(last[k] != tick[k] for k in ("state", "reason", "ack", "scenario")) if last else True
            if tick["transition"] or changed or (last and tick["counts"][1] > last["counts"][1]):
                self.events.append(tick)

    def live(self):
        with self.lock:
            return self.connected and time.monotonic() - self.updated < 2

    def snapshot(self, export=False):
        with self.lock:
            ticks = list(self.ticks)
            report = {
                "guest": self.hello, "environment": self.environment,
                "connected": self.connected and time.monotonic() - self.updated < 2,
                "connection": self.error or "Guest telemetry timed out",
                "latest": ticks[-1] if ticks else None, "gaps": self.gaps,
                "events": list(self.events) if export else list(self.events)[-16:],
                "window": len(ticks),
            }
        report["stats_us"] = summarize(ticks)
        if export:
            report["ticks"] = ticks
        else:
            report["history"] = [[r["t"][4], r["plant"][1], r["plant"][2], r["state"]] for r in ticks[-150:]]
        return report


class TcpBridge(threading.Thread):
    def __init__(self, address, store):
        super().__init__(daemon=True)
        self.address, self.store = address, store
        self.commands = queue.Queue(maxsize=1)
        self.closed = threading.Event()

    def request(self, serial, scenario, duration):
        command = encode_command(serial, scenario, duration)
        if not self.store.live():
            raise ConnectionError("Connect the QNX guest before injecting a fault")
        self.commands.put_nowait(command)

    def run(self):
        while not self.closed.is_set():
            try:
                with socket.create_connection(self.address, timeout=2) as sock:
                    self.consume(sock)
            except (OSError, ValueError) as exc:
                self.store.disconnect(f"Guest stream unavailable · {exc}")
            try:
                self.commands.get_nowait()
            except queue.Empty:
                pass
            self.closed.wait(.8)

    def consume(self, sock):
        pending = bytearray()
        greeted = False
        last_record = time.monotonic()
        while not self.closed.is_set():
            if greeted:
                try:
                    command = self.commands.get_nowait()
                except queue.Empty:
                    pass
                else:
                    sock.sendall(command)
            readable, _, _ = select.select([sock], [], [], .1)
            if not readable:
                if time.monotonic() - last_record >= 2:
                    raise ConnectionError("Guest telemetry timed out")
                continue
            chunk = sock.recv(4096)
            if not chunk:
                raise ConnectionError("Guest closed the stream")
            pending.extend(chunk)
            while (newline := pending.find(b"\n")) >= 0:
                record = decode(bytes(pending[:newline + 1]))
                del pending[:newline + 1]
                if not greeted and record["type"] == "hello":
                    self.store.open(record)
                    greeted = True
                elif greeted and record["type"] == "tick":
                    self.store.add(record)
                else:
                    raise ValueError("Unexpected handshake order")
                last_record = time.monotonic()
            if len(pending) >= MAX_LINE:
                raise ValueError("Oversized telemetry record")


def html_report(report):
    payload = escape(json.dumps({"guest": report["guest"], "environment": report["environment"]}, indent=2))
    rows = []
    for stage, stat in report["stats_us"].items():
        cells = (stage.replace("_", " "), *(stat[key] for key in ("n", "p50", "p95", "p99", "max")))
        rows.append("<tr>" + "".join(f"<td>{escape(str(v)) if v is not None else '—'}</td>" for v in cells) + "</tr>")
    timeline = "".join(
        f"<tr><td>{e['seq']}</td><td>{escape(e['scenario'])}</td><td>{escape(e['state'])}</td>"
        f"<td>{escape(e['reason'])}</td><td>{e['plant'][2]:.3f}</td></tr>" for e in report["events"]
    )
    counts = report["latest"]["counts"] if report["latest"] else (0, 0, 0, 0)
    return f"""<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1"><title>TemporalShield run report</title>
<style>body{{font:16px system-ui;max-width:60rem;margin:3rem auto;padding:0 1rem;color:#192327}}
table{{border-collapse:collapse;width:100%;margin:1rem 0}}th,td{{border-bottom:1px solid #bbb;text-align:left;padding:.5rem}}
pre{{overflow:auto;background:#eee;padding:1rem}}</style>
<h1>TemporalShield run report</h1><p>Virtual workcell research demonstrator.</p>
<p>Guest observations use its monotonic clock. Emulator identity comes from the recorded host environment.</p>
<pre>{payload}</pre><h2>Timing distributions (µs)</h2><p>{report['window']} retained ticks · {report['gaps']} receive gaps</p>
<p>{counts[0]} missed-budget ticks · {counts[1]} stale-plan rejections · {counts[2]} state changes · {counts[3]} ring drops</p>
<table><thead><tr><th>Stage</th><th>Samples</th><th>P50</th><th>P95</th><th>P99</th><th>Max</th></tr></thead>
<tbody>{''.join(rows)}</tbody></table><h2>Decision history</h2>
<table><thead><tr><th>Sequence</th><th>Scenario</th><th>State</th><th>Reason</th><th>Target m/s</th></tr></thead>
<tbody>{timeline}</tbody></table></html>"""


def handler_for(store, bridge):
    class Handler(BaseHTTPRequestHandler):
        def allowed_host(self):
            host = self.headers.get("Host", "")
            return host in (f"127.0.0.1:{self.server.server_port}", f"localhost:{self.server.server_port}")

        def send_body(self, body, mime, status=200, download=None):
            if isinstance(body, str):
                body = body.encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", mime)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Content-Security-Policy", "default-src 'self'; object-src 'none'; frame-ancestors 'none'; style-src 'self' 'unsafe-inline'")
            if download:
                self.send_header("Content-Disposition", f'attachment; filename="{download}"')
            self.end_headers()
            self.wfile.write(body)

        def send_json(self, value, status=200, download=None):
            self.send_body(json.dumps(value, allow_nan=False), "application/json", status, download)

        def do_GET(self):
            if not self.allowed_host():
                self.send_error(403)
                return
            if self.path == "/api/state":
                self.send_json(store.snapshot())
            elif self.path == "/export.json":
                self.send_json(store.snapshot(export=True), download="temporalshield-run.json")
            elif self.path == "/export.html":
                self.send_body(html_report(store.snapshot(export=True)), "text/html; charset=utf-8",
                               download="temporalshield-run.html")
            else:
                asset = {"/": ("index.html", "text/html"), "/console.js": ("console.js", "text/javascript"),
                         "/console.css": ("console.css", "text/css")}.get(self.path)
                if asset:
                    self.send_body((STATIC / asset[0]).read_bytes(), f"{asset[1]}; charset=utf-8")
                else:
                    self.send_error(404)

        def do_POST(self):
            if self.path != "/api/scenario":
                self.send_error(404)
                return
            if not self.allowed_host() or self.headers.get("Origin") not in (None, f"http://{self.headers.get('Host')}"):
                self.send_error(403)
                return
            try:
                length = int(self.headers.get("Content-Length", "0"))
                if not 0 < length <= 256 or self.headers.get_content_type() != "application/json":
                    raise ValueError("Expected a bounded JSON request")
                self.connection.settimeout(2)
                body = json.loads(self.rfile.read(length))
                if not isinstance(body, dict):
                    raise ValueError("Expected a scenario object")
                serial = secrets.randbelow(UINT32_MAX) + 1
                bridge.request(serial, body.get("scenario"), body.get("duration_ms"))
            except (ValueError, TimeoutError) as exc:
                self.send_json({"error": str(exc)}, 400)
            except (ConnectionError, queue.Full):
                self.send_json({"error": "Guest unavailable or a command is already queued"}, 503)
            else:
                self.send_json({"id": serial}, 202)

        def log_message(self, *_):
            pass

    return Handler


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--guest", default="127.0.0.1")
    parser.add_argument("--guest-port", type=int, default=7761)
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--environment", type=Path, help="Host/QEMU metadata JSON from record_environment.py")
    args = parser.parse_args()
    environment = {"dashboard_host_os": platform.platform()}
    if args.environment:
        with args.environment.open(encoding="utf-8") as file:
            environment.update(json.load(file))
    store = RunStore(environment)
    bridge = TcpBridge((args.guest, args.guest_port), store)
    with ThreadingHTTPServer(("127.0.0.1", args.port), handler_for(store, bridge)) as server:
        bridge.start()
        print(f"TemporalShield console · http://127.0.0.1:{server.server_port}", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            bridge.closed.set()
            bridge.join(timeout=3)


if __name__ == "__main__":
    main()
