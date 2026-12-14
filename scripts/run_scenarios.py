"""Capture and verify isolated fault runs on the real QNX guest over SSH."""

import argparse
import json
from pathlib import Path
import subprocess

from host.temporalshield_ui.app import RunStore, html_report
from host.temporalshield_ui.protocol import decode

EXPECTED = {
    "baseline": ("NORMAL", {"ACCEPTED"}),
    "stall": ("DEGRADED", {"STALE_PLAN"}),
    "burst": ("DEGRADED", {"STALE_PLAN"}),
    "freeze": ("SAFE_STOP", {"STALE_SENSOR"}),
    "delay": ("SAFE_STOP", {"STALE_SENSOR"}),
    "drop": ("SAFE_STOP", {"SENSOR_SEQUENCE", "STALE_SENSOR"}),
    "reorder": ("SAFE_STOP", {"SENSOR_SEQUENCE"}),
    "noise": ("DEGRADED", {"SENSOR_QUALITY"}),
    "low-confidence": ("DEGRADED", {"LOW_CONFIDENCE"}),
    "crash": ("SAFE_STOP", {"PLANNER_HEARTBEAT_LOST"}),
    "obstacle": ("SAFE_STOP", {"OBSTACLE_ENVELOPE"}),
    "estop": ("SAFE_STOP", {"OPERATOR_ESTOP"}),
}


def verify(name, report):
    ticks = report["ticks"]
    if not any(r["accepted"] and abs(r["plant"][1]) > .35 for r in ticks if r["t"][4] < 1_500_000):
        raise ValueError("Guest did not reach normal baseline motion before injection")
    state, reasons = EXPECTED[name]
    matched = [r for r in ticks if r["scenario"] == name and r["state"] == state and r["reason"] in reasons]
    if not matched:
        raise ValueError(f"Expected {state} with one of {sorted(reasons)} during {name}")
    limit = report["guest"]["envelope"]["degraded_speed"] if state == "DEGRADED" else 0
    if state != "NORMAL" and any(r["accepted"] or abs(r["plant"][2]) > limit + 1e-6 for r in matched):
        raise ValueError("Rejected proposal reached the actuator")
    if name in {"stall", "burst"}:
        late = [r for r in matched if r["t"][2] - r["t"][1] > report["guest"]["budget_us"]["planner"]]
        if not late or ticks[-1]["counts"][1] == 0:
            raise ValueError("Expected a measured late proposal and stale rejection count")
        start, finish = late[0]["t"][1:3]
        if sum(start < r["t"][4] < finish for r in ticks) < 4:
            raise ValueError("Guardian did not produce decision ticks during delayed planner execution")
    if name in {"freeze", "obstacle", "crash", "estop"} and not any(r["plant"][1] == 0 for r in matched):
        raise ValueError("Virtual actuator did not finish braking during the fault")
    if name not in {"baseline", "crash", "estop"}:
        after_fault = [r for r in ticks if r["seq"] > matched[0]["seq"] and r["scenario"] == "baseline"]
        if not any(r["state"] == "RECOVERING" for r in after_fault) or after_fault[-1]["state"] != "NORMAL":
            raise ValueError("Expected a recovery dwell and final NORMAL state")


def capture(target, environment, destination, name):
    count = 90 if name == "baseline" else 245
    command = f"exec ~/temporalshield --port 0 --stdout --ticks {count} --scenario {name} --duration-ms 1800 --seed 27"
    with (destination / f"{name}.ndjson").open("wb") as raw, (destination / f"{name}.stderr.txt").open("wb") as errors:
        subprocess.run(["ssh", "-T", "--", target, command], stdout=raw, stderr=errors, check=True, timeout=45)
    store = RunStore(environment)
    with (destination / f"{name}.ndjson").open("rb") as raw:
        hello = decode(raw.readline(2048))
        if hello["type"] != "hello":
            raise ValueError("Expected QNX hello at the start of the capture")
        store.open(hello)
        while line := raw.readline(2048):
            record = decode(line)
            if record["type"] != "tick":
                raise ValueError("Expected a tick record after QNX hello")
            store.add(record)
    report = store.snapshot(export=True)
    (destination / f"{name}.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    (destination / f"{name}.html").write_text(html_report(report), encoding="utf-8")
    if report["window"] != count or report["gaps"] or report["latest"]["counts"][3]:
        raise ValueError(f"Incomplete capture: received {report['window']} of {count} ticks")
    verify(name, report)
    print(f"PASS {name} · {report['window']} ticks · end-to-end {report['stats_us']['end_to_end']}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", help="SSH destination, such as qnxuser@GUEST_IP")
    parser.add_argument("--environment", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--scenario", choices=EXPECTED, action="append")
    parser.add_argument("--repeat", type=int, choices=range(1, 6), default=2, metavar="1–5")
    args = parser.parse_args()
    environment = json.loads(args.environment.read_text(encoding="utf-8"))
    if not environment.get("qemu_version") or not environment.get("qsti_package_version"):
        parser.error("Record host QEMU and QSTI versions first")
    args.out.mkdir(parents=True, exist_ok=True)
    failures = []
    for repeat in range(1, args.repeat + 1):
        destination = args.out / f"run-{repeat}"
        destination.mkdir(exist_ok=True)
        print(f"Scenario suite repetition {repeat}/{args.repeat}", flush=True)
        for name in args.scenario or EXPECTED:
            try:
                capture(args.target, environment, destination, name)
            except (OSError, ValueError, subprocess.SubprocessError) as exc:
                failures.append(f"FAIL run-{repeat}/{name} · {exc}")
                print(failures[-1], flush=True)
    (args.out / "failures.txt").write_text("\n".join(failures) + "\n" if failures else "", encoding="utf-8")
    if failures:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
