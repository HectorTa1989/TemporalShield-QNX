"""Generate timed English narration for the live QNX walkthrough."""

import asyncio
from pathlib import Path

import edge_tts


SEGMENTS = [
    (0, "This is TemporalShield, a native QNX eight safety supervisor running in the official QEMU quick start image. This console reads live guest telemetry through a local SSH tunnel."),
    (13, "Every twenty milliseconds, QNX checks planner proposals for freshness and safety. Green means the robot follows an accepted target."),
    (22, "I inject a two hundred millisecond planner stall. The guardian keeps running, rejects expired proposals, and limits the robot target to its degraded speed."),
    (45, "Now I freeze the sensor feed. The frame expires, TemporalShield enters Safe Stop, and the actuator target falls to zero."),
    (55, "When fresh frames return, the supervisor verifies them through a recovery dwell before allowing normal motion again."),
    (69, "The emergency stop latches immediately. The robot remains stopped until I explicitly reset the latch."),
    (87, "After the reset, fresh inputs are verified, and this same QNX run returns to Normal."),
    (111, "The evidence view shows the sensor capture, planner proposal, guardian decision, and virtual actuator on one timeline. I trigger another planner stall to reveal the cause."),
    (125, "QNX records planner work near two hundred milliseconds, beyond its seventy millisecond budget. The guardian continues rejecting stale plans and reducing speed, then recovers when valid proposals return."),
    (146, "Native QNX message passing, pulses, send timeout, and five policy cases passed in this guest. TemporalShield is a reproducible research demonstrator running on QEMU."),
]


async def main():
    out = Path("evidence/narration")
    out.mkdir(parents=True, exist_ok=True)
    for number, (start, text) in enumerate(SEGMENTS, 1):
        target = out / f"{number:02d}-{start:03d}s.mp3"
        await edge_tts.Communicate(text, "en-US-AriaNeural", rate="+4%").save(str(target))
        print(f"{start:3d}s {target}")


if __name__ == "__main__":
    asyncio.run(main())
