import json
import socket
import threading
import time
import unittest
from urllib.error import HTTPError
from urllib.request import Request, urlopen

from host.temporalshield_ui.app import RunStore, TcpBridge, ThreadingHTTPServer, handler_for, summarize
from host.temporalshield_ui.protocol import decode, encode_command


# Test-only fixtures exercise parsing and display transport independently of the guest.
HELLO = {
    "v": 1, "type": "hello", "source": "qnx", "run": "27111-444",
    "os": "QNX 8.0.0", "arch": "x86_64", "cpus": 2, "seed": 27, "planner_pid": 445,
    "budget_us": dict(tick=20000, sensor=65000, planner=70000, plan_age=100000,
                      guardian=12000, heartbeat=350000, recovery=600000, ipc=8000),
    "envelope": dict(min_distance=.48, max_speed=.85, degraded_speed=.22,
                     acceleration=1.7, braking=2.5, confidence=.65),
    "scheduling": dict(policy="SCHED_RR", range=[1, 255], guardian=35, sensor=25, broker=12, planner=10),
}


def fixture_tick(seq, ack=0):
    base = 20000 * seq
    return {"v": 1, "type": "tick", "seq": seq, "scenario": "baseline", "ack": ack,
            "state": "NORMAL", "reason": "ACCEPTED", "accepted": True, "transition": False,
            "t": [base - 1000, base - 4800, base - 4700, base - 4600, base, base + 30, base + 40, base - 5000],
            "ipc_us": 15, "jitter_us": 40, "sensor": [seq, seq, 1.5, 0, 1.0, 2.0, .7],
            "plan": [seq, .72, .94], "plant": [2.0, .7, .72, 1, 1.2], "counts": [0, 0, 0, 0]}


def ndjson(record):
    return json.dumps(record).encode() + b"\n"


class ProtocolTests(unittest.TestCase):
    def test_validation(self):
        self.assertEqual(decode(ndjson(HELLO)), HELLO)
        self.assertEqual(decode(ndjson(fixture_tick(1)))["seq"], 1)
        for invalid in (dict(HELLO, v=True), dict(HELLO, os="Linux 8.0"),
                        dict(fixture_tick(1), seq=-1), dict(fixture_tick(1), scenario=[]),
                        dict(fixture_tick(1), jitter_us=float("inf")),
                        dict(fixture_tick(1), plant=[2.0, .7, .72, True, 1.2])):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                decode(ndjson(invalid))
        self.assertEqual(encode_command(7, "stall", 1800), b"TS1 7 stall 1800\n")
        for name, duration in (("estop", 250), ("freeze", 0), ("crash", 30001), ([], 0), ("reset", False)):
            with self.assertRaises(ValueError):
                encode_command(7, name, duration)

    def test_distributions_and_regression(self):
        first, second = fixture_tick(1), fixture_tick(4)
        first["t"][6] += 100
        dist = summarize([first, second])
        self.assertEqual(dist["end_to_end"], {"n": 2, "p50": 5040, "p95": 5140, "p99": 5140, "max": 5140})
        self.assertEqual(dist["planner"]["n"], 2)
        store = RunStore({})
        store.open(HELLO)
        store.add(first)
        store.add(second)
        self.assertEqual(store.snapshot()["gaps"], 2)
        with self.assertRaises(ValueError):
            store.add(first)
        store.open(dict(HELLO, run="555-444"))
        self.assertIsNone(store.snapshot()["latest"])


class DashboardRoundTrip(unittest.TestCase):
    def test_tcp_http_commands_and_exports(self):
        with socket.socket() as fixture:
            fixture.bind(("127.0.0.1", 0))
            fixture.listen(1)
            fixture.settimeout(3)
            store = RunStore({"qemu_version": "fixture only"})
            bridge = TcpBridge(fixture.getsockname(), store)
            bridge.start()
            self.addCleanup(bridge.join, 3)
            self.addCleanup(bridge.closed.set)
            with ThreadingHTTPServer(("127.0.0.1", 0), handler_for(store, bridge)) as server:
                thread = threading.Thread(target=server.serve_forever, daemon=True)
                thread.start()
                url = f"http://127.0.0.1:{server.server_port}"
                try:
                    mock_guest, _ = fixture.accept()
                    with mock_guest:
                        mock_guest.settimeout(3)
                        hello = ndjson(HELLO)
                        mock_guest.sendall(hello[:20])
                        mock_guest.sendall(hello[20:] + ndjson(fixture_tick(1)))
                        for _ in range(30):
                            if store.live():
                                break
                            time.sleep(.02)
                        self.assertTrue(store.live())
                        with urlopen(url + "/", timeout=3) as response:
                            self.assertIn(b"Safety supervision", response.read())
                        request = Request(url + "/api/scenario", b'{"scenario":"stall","duration_ms":1800}',
                                          {"Content-Type": "application/json", "Origin": url})
                        with urlopen(request, timeout=3) as response:
                            self.assertEqual(response.status, 202)
                            serial = json.load(response)["id"]
                        with mock_guest.makefile("rb") as stream:
                            self.assertEqual(stream.readline(96), encode_command(serial, "stall", 1800))
                        mock_guest.sendall(ndjson(fixture_tick(2, serial)))
                        for _ in range(30):
                            if store.snapshot()["latest"]["ack"] == serial:
                                break
                            time.sleep(.02)
                        with urlopen(url + "/export.json", timeout=3) as response:
                            report = json.load(response)
                            self.assertEqual(report["latest"]["ack"], serial)
                            self.assertEqual(len(report["ticks"]), 2)
                        with urlopen(url + "/export.html", timeout=3) as response:
                            self.assertIn(b"Timing distributions", response.read())
                        request.add_header("Origin", "http://example.com")
                        with self.assertRaises(HTTPError) as error:
                            urlopen(request, timeout=3)
                        self.assertEqual(error.exception.code, 403)
                finally:
                    server.shutdown()
                    thread.join(3)
