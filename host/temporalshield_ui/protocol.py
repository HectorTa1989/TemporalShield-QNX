"""Validation for the guest's bounded version-1 telemetry stream."""

import json
import math
import re

MAX_LINE = 2048
MAX_COUNTER = 2**53 - 1
UINT32_MAX = 2**32 - 1
UNTIMED = {"baseline", "estop", "reset"}
SCENARIOS = UNTIMED | {
    "stall", "burst", "freeze", "delay", "drop", "reorder", "noise",
    "low-confidence", "crash", "obstacle",
}
STATES = {"NORMAL", "DEGRADED", "SAFE_STOP", "RECOVERING"}
REASONS = {
    "ACCEPTED", "STALE_SENSOR", "INVALID_SENSOR", "SENSOR_SEQUENCE", "SENSOR_QUALITY",
    "STALE_PLAN", "INVALID_PLAN", "LOW_CONFIDENCE", "OBSTACLE_ENVELOPE",
    "PLANNER_HEARTBEAT_LOST", "DEADLINE_BUDGET_EXCEEDED", "OPERATOR_ESTOP",
    "RECOVERY_DWELL", "PLAN_UNAVAILABLE",
}
BUDGETS = {"tick", "sensor", "plan_age", "planner", "guardian", "heartbeat", "recovery", "ipc"}
ENVELOPE = {"min_distance", "max_speed", "degraded_speed", "acceleration", "braking", "confidence"}


def integer(value, low=0, high=MAX_COUNTER):
    return type(value) is int and low <= value <= high


def number(value, low, high):
    return type(value) in (int, float) and low <= value <= high and math.isfinite(value)


def fields(record, key, size):
    value = record.get(key)
    if not isinstance(value, list) or len(value) != size:
        raise ValueError(f"Malformed {key}")
    return value


def member(value, options):
    return isinstance(value, str) and value in options


def decode(line):
    if not line.endswith(b"\n") or len(line) >= MAX_LINE:
        raise ValueError("Invalid telemetry line size")
    record = json.loads(line)
    if not isinstance(record, dict) or not integer(record.get("v"), 1, 1):
        raise ValueError("Unsupported protocol version")
    if record.get("type") == "hello":
        validate_hello(record)
    elif record.get("type") == "tick":
        validate_tick(record)
    else:
        raise ValueError("Unknown telemetry record")
    return record


def validate_hello(r):
    if r.get("source") != "qnx" or not re.fullmatch(r"\d{1,16}-\d{1,12}", str(r.get("run"))):
        raise ValueError("Missing QNX run identity")
    if not re.fullmatch(r"QNX(?: Neutrino)? 8\.0[\w.()-]{0,24}", str(r.get("os")), re.IGNORECASE):
        raise ValueError("Expected a QNX 8.0 guest")
    if not re.fullmatch(r"[\w-]{1,32}", str(r.get("arch"))) or not integer(r.get("cpus"), 1, 4096):
        raise ValueError("Invalid guest architecture or CPU count")
    if not integer(r.get("seed"), 0, UINT32_MAX) or not integer(r.get("planner_pid"), 1, UINT32_MAX):
        raise ValueError("Invalid seed or planner PID")
    budget, envelope, schedule = (r.get(key) for key in ("budget_us", "envelope", "scheduling"))
    if not isinstance(budget, dict) or not all(integer(budget.get(k), 1, 10_000_000) for k in BUDGETS):
        raise ValueError("Invalid timing budgets")
    if not isinstance(envelope, dict) or not all(number(envelope.get(k), 0, 20) for k in ENVELOPE):
        raise ValueError("Invalid envelope")
    if not isinstance(schedule, dict) or schedule.get("policy") != "SCHED_RR":
        raise ValueError("Invalid scheduling policy")
    low, high = fields(schedule, "range", 2)
    names = ("planner", "broker", "sensor", "guardian")
    if not integer(low, 0, 255) or not integer(high, low, 255):
        raise ValueError("Invalid priority range")
    if not all(integer(schedule.get(k), low, high) for k in names):
        raise ValueError("Invalid participant priority")
    if [schedule[k] for k in names] != sorted({schedule[k] for k in names}):
        raise ValueError("Expected distinct ascending priorities")


def validate_tick(r):
    if not integer(r.get("seq"), 1) or not integer(r.get("ack"), 0, UINT32_MAX):
        raise ValueError("Invalid sequence or acknowledgment")
    if not member(r.get("scenario"), SCENARIOS) or not member(r.get("state"), STATES) or not member(r.get("reason"), REASONS):
        raise ValueError("Invalid scenario, state or reason")
    if type(r.get("accepted")) is not bool or type(r.get("transition")) is not bool:
        raise ValueError("Missing decision flags")
    if r["accepted"] != (r["state"] == "NORMAL" and r["reason"] == "ACCEPTED"):
        raise ValueError("Inconsistent decision")
    if not all(integer(r.get(k)) for k in ("ipc_us", "jitter_us")):
        raise ValueError("Invalid timing measurement")
    clocks = fields(r, "t", 8)
    if not all(integer(v) for v in clocks):
        raise ValueError("Invalid guest timestamps")
    sensor, start, finish, receive, tick, decision, actuator, plan_capture = clocks
    if not (sensor <= tick <= decision <= actuator and plan_capture <= start <= finish <= receive <= tick):
        raise ValueError("Nonmonotonic stage timestamps")
    valid_seq, observed, distance, closing, quality, sx, sv = fields(r, "sensor", 7)
    if not integer(observed, 0, UINT32_MAX) or not integer(valid_seq, 0, observed):
        raise ValueError("Invalid sensor sequence")
    if not (number(distance, 0, 20) and number(closing, -5, 5) and number(quality, 0, 1) and
            number(sx, 0, 8) and number(sv, -2, 2)):
        raise ValueError("Invalid sensor sample")
    seq, proposed, confidence = fields(r, "plan", 3)
    if not integer(seq, 0, UINT32_MAX) or not number(proposed, -2, 2) or not number(confidence, 0, 1):
        raise ValueError("Invalid planner proposal")
    x, velocity, target, direction, clearance = fields(r, "plant", 5)
    if not (number(x, 0, 8) and number(velocity, -2, 2) and number(target, -2, 2) and
            type(direction) is int and direction in (-1, 1) and number(clearance, -20, 20)):
        raise ValueError("Invalid plant sample")
    if not all(integer(v, 0, r["seq"]) for v in fields(r, "counts", 4)):
        raise ValueError("Invalid decision counters")


def encode_command(serial, name, duration):
    if not integer(serial, 1, UINT32_MAX) or not member(name, SCENARIOS):
        raise ValueError("Invalid scenario")
    low, high = (0, 0) if name in UNTIMED else (250, 30_000)
    if not integer(duration, low, high):
        raise ValueError(f"Duration must be {low}–{high} ms for {name}")
    return f"TS1 {serial} {name} {duration}\n".encode("ascii")
