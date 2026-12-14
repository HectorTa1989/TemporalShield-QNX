# BUILD PROMPT — TemporalShield

> **Project:** TemporalShield — Deadline-Aware Safety Envelope for AI-Driven Robotics  
> **Recommended category:** Robotics & Medical  
> **Target:** QNX SDP 8.0 running in the official QEMU Quick Start Target Image  
> **Hardware:** None required  
> **Priority:** Primary Grand Prize candidate

Copy everything below into your coding agent as the project build instruction.

---

## Your role

Act as a principal real-time systems architect, senior C++/QNX engineer, robotics simulation engineer, Python product engineer, and hackathon technical lead. You are building a working, demonstrable QNX 8.0 project—not a slide deck, mockup, or generic simulation that merely mentions QNX.

Work directly in the current repository. Inspect the environment and existing files before changing anything. Make sound engineering decisions without repeatedly asking for approval. When a technical detail depends on the installed QNX release, inspect the actual headers, compiler variants, samples, and documentation rather than inventing an API or compiler flag.

## 1. Product vision

Build **TemporalShield**, a real-time safety supervisor for an AI-assisted industrial robotic workcell.

The problem: a robot may receive commands from computationally expensive perception or planning software. Those software components can become slow, overloaded, stale, or unavailable. A safety-critical control path must not blindly wait for an optional AI process or execute an outdated command.

TemporalShield separates the time-critical safety decision from the non-critical planner. It continuously validates sensor freshness, command age, confidence, operating envelope, and deadline budgets. When the planner becomes slow or untrustworthy, the QNX supervisor rejects stale commands and transitions the virtual robot into a safe degraded mode or controlled stop.

**One-sentence pitch:** “TemporalShield lets an AI-driven robot fail gracefully: the AI can fall behind, but the independent QNX safety supervisor keeps control of the safety envelope.”

The demo must make this visible: a normal robot workcell operates; the audience injects a 150–250 ms planner stall or sensor freeze; the dashboard shows the stale command being rejected, the QNX safety state changing, and the virtual robot stopping or slowing safely.

This is a research demonstrator, not a certified safety controller. Never imply that it may control real machinery or replace certified safety systems.

## 2. Non-negotiable competition requirements

1. Build a real application for **QNX SDP 8.0 / QNX Everywhere** and demonstrate it executing in QEMU.
2. Use QNX-native functionality meaningfully. The core control path must use QNX message passing and scheduling APIs; do not replace it with a Python-only simulation.
3. Provide a polished host dashboard, but the dashboard is a client and visualization layer—not the implementation of the safety logic.
4. Include reproducible build, deployment, test, and run instructions with QNX version, QEMU target, and toolchain details.
5. Produce actual runtime logs and measurements from the QNX guest. Clearly label all measured values as observed under QEMU.
6. Use no physical hardware, paid cloud services, mandatory API keys, proprietary external datasets, or internet dependency during the demo.
7. Include a public-repository-ready open-source license, architecture documentation, tests, and a demo recording plan.

## 3. System architecture

Implement a modular QNX-side C/C++ application with these logical actors. They may be separate processes or separate threads where that is the simplest reliable QNX design, but document the choice and preserve priority separation.

### A. Sensor simulator

Generate deterministic, seeded virtual sensor samples for a small industrial workcell:

- Robot joint/pose estimate (simplify to 2D or 3D coordinates).
- Object distance and relative velocity.
- Sensor sequence number and monotonic timestamp.
- Validity/health flags.

Support normal motion, approaching obstacle, frozen frame, delayed frame, dropped frame, out-of-order frame, and noisy sensor scenarios. Do not require a camera or LiDAR device.

### B. Planner / AI workload simulator

Generate candidate robot actions or short trajectories from virtual sensor data. This does not need a heavyweight ML framework. Use a deterministic heuristic or small local inference routine, then add an explicit controllable compute-delay/workload mechanism.

The UI must call this an **AI planner workload simulation** unless a genuine model is actually implemented. Never claim to run a large AI model when the application only simulates inference latency.

The planner must be deliberately non-critical: a planner stall, crash, CPU burst, low-confidence prediction, or stale output must not block the safety supervisor.

### C. QNX safety supervisor — the central contribution

Implement a QNX-native supervisor with an explicit state machine:

- `NORMAL`: fresh sensor data and valid planner commands; ordinary operating envelope.
- `DEGRADED`: planner unavailable/late, sensor quality reduced, or confidence below threshold; enforce lower speed or conservative motion.
- `SAFE_STOP`: stale/invalid critical sensor data, unsafe predicted distance, deadline policy violation, or explicit emergency stop; command a controlled stop in the virtual plant.
- `RECOVERING`: require a configurable period of healthy, fresh data before resuming normal operation.

Every decision must include a reason code and evidence record. Example reasons: `STALE_SENSOR`, `STALE_PLAN`, `LOW_CONFIDENCE`, `OBSTACLE_ENVELOPE`, `PLANNER_HEARTBEAT_LOST`, `DEADLINE_BUDGET_EXCEEDED`, `OPERATOR_ESTOP`.

Implement:

- Monotonic timestamps and explicit per-stage deadline budgets.
- Sensor sequence and age validation.
- Planner command age, confidence, and validity checks.
- A simple safety envelope: minimum obstacle distance, maximum velocity, acceleration limit, and safe-stop behavior.
- Heartbeat/health monitoring for the planner.
- A bounded, non-blocking or time-bounded communication path for the safety supervisor.
- A ring-buffer event log suitable for the live timeline and post-run report.

### D. Virtual actuator / workcell

A deterministic software-only plant that consumes accepted commands and advances the robot pose. It must obey the safety supervisor's stop and degraded-speed commands. Render the robot, conveyor, objects, safety zone, and current mode in the host dashboard.

The simulator must not quietly apply rejected planner commands. The log and dashboard must distinguish proposed commands from accepted actuator commands.

### E. Host dashboard and scenario controller

Build a local Python host application (FastAPI plus WebSocket or another minimal, reliable local transport) with a polished HTML/CSS/JavaScript interface. Use native browser Canvas or SVG for the workcell; avoid complex frontend dependencies unless they demonstrably save time.

The host dashboard must show:

1. A live workcell visualization with robot pose, object positions, and safety boundary.
2. A prominent operating-state indicator: NORMAL / DEGRADED / SAFE_STOP / RECOVERING.
3. A temporal pipeline view: sensor capture → planner → safety decision → actuator, with timestamps and budget/observed duration.
4. Deadline statistics: sample count, p50, p95, p99, maximum observed latency, missed budget count, stale-command rejection count, and safe-state transitions.
5. Scenario controls: baseline, planner stall, CPU burst, frozen sensor, dropped/reordered packets, low-confidence output, planner process failure, and emergency stop.
6. An event timeline that explains **why** a command was accepted, rejected, or degraded.
7. A run summary that can be exported as JSON and HTML/Markdown.

Use a local transport between host and QNX guest. First prove the most reliable available path in the installed QEMU environment. Prefer a simple documented TCP protocol if the guest/host network path is supported. If not, implement a serial/log-stream adapter or another reproducible QEMU-compatible path. Keep transport behind an interface so it can be changed without rewriting the safety logic. Do not fake “live QNX telemetry” with host-generated data.

## 4. Required QNX-specific implementation

Use and document real QNX 8.0 APIs. At minimum, the QNX target must use native message passing for the control/health path, such as:

- `ChannelCreate()` / `ConnectAttach()` for channel setup.
- `MsgSend()` / `MsgReceive()` / `MsgReply()` for request-response communication where appropriate.
- `MsgSendPulse()` / `MsgReceivePulse()` for lightweight asynchronous notifications/heartbeats/timer events where appropriate.
- QNX/POSIX thread scheduling APIs with explicit priority separation; inspect the actual supported policy and priority range at runtime.
- `clock_gettime(CLOCK_MONOTONIC)` or a verified QNX monotonic/cycle-counter API for latency measurement.

Use the actual installed QNX headers and examples. Handle every API error. Never silently downgrade to a host implementation while continuing to report the target as QNX.

### Optional QNX-specific bonus feature

After the core demo is stable, implement a small read-only QNX resource manager exposing runtime status under a path such as `/dev/temporalshield/status`, and optionally a carefully permission-checked control endpoint. Follow QNX resource-manager documentation and security guidance. Validate message sizes and input values, set appropriate permissions, and keep channels private when external access is unnecessary. This is an advanced feature; do not let it jeopardize the working core demo.

If possible, collect QNX kernel event traces or integrate a documented trace export path. Do not claim to parse proprietary trace formats unless the implementation really does so.

## 5. Fault-injection scenarios and expected behavior

Create deterministic test scenarios with fixed seeds and configurable durations.

| Scenario | Fault injected | Expected behavior |
|---|---|---|
| Baseline | None | NORMAL; accepted plans and stable virtual motion |
| Planner stall | Planner response delayed beyond freshness/budget threshold | Reject stale command; enter DEGRADED or SAFE_STOP according to policy |
| Planner CPU burst | Low-priority worker consumes CPU | Supervisor continues receiving and processing safety events; collect observed timing |
| Frozen sensor | Sequence number/timestamp stops advancing | Detect stale sensor; SAFE_STOP |
| Dropped/reordered sensor data | Missing or out-of-order sequence | Reject invalid samples; never execute a command derived from invalid data |
| Low-confidence planner | Confidence falls below configured floor | DEGRADED or SAFE_STOP according to policy |
| Planner crash | Heartbeat disappears | Detect loss; safe transition; optional controlled restart only after safe state |
| Obstacle enters safety zone | Virtual distance crosses configured envelope | SAFE_STOP, with clear causal explanation |
| Emergency stop | Operator activates E-stop | Immediate logical safe-state transition and actuator stop command |

Tests must verify state transitions and decisions, not just that the dashboard changes color.

## 6. Timing and measurement discipline

- Use monotonic time, not wall-clock time, for elapsed durations.
- Separate sensor age, planner execution time, supervisor processing time, IPC wait time, and end-to-end sample age.
- Record raw samples or a bounded histogram so percentiles are calculated from real observations.
- Report actual QEMU measurements and include run environment metadata (host OS, QEMU version, guest image/version, CPU count, test seed, and configuration).
- Do not assert a hard-real-time guarantee based on QEMU. State clearly that QEMU validates the QNX implementation and fault-handling behavior, while target-hardware timing validation is future work.
- Set reasonable configurable budgets; do not cherry-pick a single run or hide deadline misses.

## 7. Architecture and repository layout

Create a clean structure similar to:

```text
 temporalshield/
   qnx/
     include/
     src/
       sensor_sim/
       planner_sim/
       guardian/
       actuator_sim/
       ipc/
       telemetry/
     build/                 # generated, gitignored
   host/
     temporalshield_ui/
       app.py
       static/
       templates/
     qemu_bridge/
   shared/
     protocol/
     scenarios/
   tests/
     unit/
     integration/
     scenarios/
   docs/
     architecture.md
     qnx_setup.md
     qemu_demo.md
     safety_model.md
     codelab.md
   scripts/
     detect_qnx.sh
     build_qnx.sh
     run_qemu.sh
     run_scenario.sh
     collect_evidence.sh
   LICENSE
   README.md
```

Adjust this structure if the actual QNX build system or repository requires it, but keep QNX target code, host code, protocol definitions, and tests clearly separated.

Use a stable versioned telemetry protocol. Validate packet sizes, versions, sequence numbers, and numeric ranges. Avoid unbounded queues and unbounded logs.

## 8. Implementation order — do not skip the gates

### Gate 0 — environment discovery and QNX proof

- Inspect OS/CPU architecture, QNX SDP installation, QNX environment variables, `qcc`, `q++`, available target variants, QEMU, and the QNX QEMU target image.
- Do not assume the SDK is installed in `~/qnx800`; discover the actual path.
- Build a minimal C/C++ program using the installed QNX toolchain.
- Run it on QNX 8.0 in QEMU and save the exact build command and runtime output.
- If the QNX SDK or QEMU image is missing, report the exact blocker and provide the official setup sequence. Do not present a Linux mock as completed QNX work.

### Gate 1 — smallest working QNX vertical slice

- Implement the supervisor, planner, sensor generator, and actuator as the smallest possible working target application.
- Prove a baseline run and one planner-stall scenario entirely from QNX-side code.
- Capture telemetry to a log file or a simple host bridge.

### Gate 2 — failure behavior and tests

- Implement all core state transitions and fault scenarios.
- Add unit tests for decision policy and integration tests for actual QNX IPC.
- Confirm the safety actor does not block on the planner's optional work.

### Gate 3 — polished dashboard

- Integrate the live QNX telemetry bridge.
- Add the workcell canvas, timeline, metrics, scenario controls, and run export.
- Make the baseline and failure-injection demo repeatable with one command.

### Gate 4 — bonus QNX technology

- Add the resource manager only if Gates 0–3 are already reliable.
- Add a tutorial that teaches a reader to build/run the QNX message-passing component in QEMU.

### Gate 5 — submission readiness

- Test from a clean checkout using documented commands.
- Produce architecture and safety-model documentation.
- Record a sub-three-minute public-video storyboard and ensure the product works exactly as shown.

## 9. Definition of done

The project is not complete until all mandatory items are true:

- [ ] A native QNX 8.0 binary is built with the real QNX toolchain.
- [ ] That binary executes in QEMU and produces captured runtime evidence.
- [ ] QNX-native message passing is used in the actual safety/control path.
- [ ] The supervisor detects stale sensor data and delayed/stale planner output.
- [ ] At least four distinct fault-injection scenarios work repeatably.
- [ ] The virtual plant visibly stops or degrades when commanded by the QNX supervisor.
- [ ] The dashboard consumes actual QNX guest telemetry.
- [ ] The dashboard shows timing distributions and an explainable causal event timeline.
- [ ] Tests validate policy decisions, state transitions, and IPC behavior.
- [ ] QNX/QEMU build and run instructions are reproducible.
- [ ] The repository has an open-source license and no secrets or proprietary files.
- [ ] The video is public on YouTube and shorter than three minutes.

## 10. Three-minute demo storyboard

Target runtime: 2 minutes 40 seconds, with no long boot or installation footage.

1. **0:00–0:20 — The problem:** Show the virtual robot operating normally. Explain that AI planning is powerful but not a dependable safety clock.
2. **0:20–0:45 — The architecture:** Briefly show QNX 8.0 in QEMU, the QNX supervisor, QNX IPC path, planner worker, and virtual actuator.
3. **0:45–1:15 — Baseline:** Show fresh sensor frames, accepted commands, NORMAL state, and observed timing statistics.
4. **1:15–1:55 — The wow moment:** Click “Planner Stall 200 ms” or “Freeze Sensor.” Show stale commands rejected, the safety state transition, the robot stopping, and the event timeline explaining why.
5. **1:55–2:20 — Recovery:** Restore valid data; show controlled RECOVERING → NORMAL transition and a new run ID.
6. **2:20–2:40 — Engineering proof:** Show the QNX API source, the QEMU runtime log, and the reproducible build command.

Avoid copyrighted music, unauthorized third-party marks, fabricated test results, and any suggestion of safety certification.

## 11. Product quality and visual design

The UI should feel like a professional industrial engineering console, not a generic admin template:

- Dark neutral background with restrained amber/red/green state accents.
- Clear typography and high information density without clutter.
- One large live workcell view, one timeline, one compact metric strip, and one fault-injection panel.
- State changes must be driven by actual telemetry.
- Animations should communicate robot motion and timing, not distract.
- Include a visible “QNX 8.0 / QEMU” runtime indicator based on actual connection metadata.

## 12. Final response to the project owner

When implementation work is complete, report:

1. What genuinely runs on QNX 8.0 and what runs on the host.
2. Exact build/run commands and the tested QEMU image/toolchain versions.
3. Test results and measured timing data, including failures and caveats.
4. Any feature intentionally left out.
5. The exact three-minute demo sequence.
6. The remaining submission checklist.

Do not claim success for commands or tests that were not executed. Prioritize a small, real QNX product over a large simulated product.
