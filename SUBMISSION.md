# TemporalShield Submission

## Elevator pitch

TemporalShield lets an AI-driven robot fail gracefully: the AI can fall behind, but the independent QNX safety supervisor keeps control of the safety envelope.

## About the project

### Inspiration

The rise of AI-driven robotics presents a critical safety challenge: perception and planning software can become slow, overloaded, stale, or unavailable. A safety-critical control path must not blindly wait for an optional AI process or execute an outdated command. Real-time operating systems like QNX provide the deterministic scheduling and message passing primitives needed to separate time-critical safety decisions from non-critical AI workloads. This project demonstrates that separation using QNX SDP 8.0's native APIs.

### What it does

TemporalShield supervises a virtual industrial robot when its AI planner workload simulation stalls, returns old proposals, or exits. The QNX guardian owns the actuator and its safety envelope. A Python console shows what the guest observed, decided, and applied.

The system implements a 20 ms control loop with explicit SCHED_RR priorities:
- **Guardian thread (priority 35)**: Owns the safety decision, evaluates sensor freshness, command age, confidence, operating envelope, and deadline budgets
- **Sensor thread (priority 25)**: Generates deterministic, seeded virtual sensor samples
- **Broker thread (priority 12)**: Exchanges data with the planner process via pipes and forwards completed plans via native IPC
- **Planner process (priority 10)**: Runs as a separate process so fault injection can terminate it without terminating the supervisor

The guardian checks E-stop, supervisor/IPC deadline, sensor validity and age, sequence integrity, projected obstacle clearance, and planner heartbeat in that order. Each check can request SAFE_STOP. In DEGRADED mode, the supervisor supplies its own reduced-speed command when the preceding state permitted movement.

The dashboard visualizes:
- Live workcell state with virtual robot position
- State indicator (NORMAL, DEGRADED, SAFE_STOP, RECOVERING)
- Stage timing distributions (sensor age, planner elapsed, supervisor processing, IPC wait, release jitter, sensor-to-actuator age)
- Scenario controls for injecting faults (planner stall, sensor freeze, CPU burst, etc.)
- Causal event timeline showing state transitions and reasons
- JSON and HTML export capabilities

### How we built it

The QNX supervisor is written in C and uses QNX-native APIs:

- **ChannelCreate** with `_NTO_CHF_FIXED_PRIORITY` to preserve guardian priority across messages
- **ConnectAttach**, **MsgSend**, **MsgReceive**, **MsgReply** for synchronous request/response
- **TimerTimeout** to bound MsgReceive and MsgSend operations
- **MsgSendPulse** for shutdown signaling
- **CLOCK_MONOTONIC** for all timing measurements
- **pthread_setschedparam** with SCHED_RR for explicit priority assignment
- **Anonymous pipes** for planner process communication
- **TCP sockets** for host dashboard connection

The safety policy is in `qnx/src/guardian.c` with configurable budgets:
- Supervisor period: 20 ms
- Maximum sensor age: 65 ms
- Maximum source age for proposals: 100 ms
- Planner elapsed time: 70 ms
- Scheduled release to decision completion: 12 ms
- IPC wait and sender timeout: 8 ms
- Planner heartbeat limit: 350 ms
- Continuous recovery dwell: 600 ms

The clearance calculation projects the clearance consumed during the sensor-age budget plus one control period:
$$
\text{clearance} = d - (v + a \cdot t) \cdot t - \frac{(v + a \cdot t)^2}{2b} - \frac{c \cdot (v + a \cdot t)}{b}
$$
where $d$ is distance, $v$ is speed, $a$ is acceleration, $t$ is the horizon, $b$ is braking rate, and $c$ is closing speed.

The host dashboard is a Python Flask application with:
- Real-time NDJSON protocol parsing from QNX guest
- WebSocket-like polling for live updates
- Static HTML/CSS/JavaScript frontend with modern UI
- Scenario injection via TCP commands

### Challenges we ran into

1. **QNX SDK availability**: The QNX toolchain, QEMU, and official target image were unavailable in the accessible development environment. We compiled the C policy to WebAssembly for host tests and tested the Python bridge with controlled TCP fixtures. Native compilation, QEMU execution, timing measurements, and live guest-to-console verification were completed later on the official QNX/QEMU environment.

2. **Priority scheduling verification**: Ensuring that SCHED_RR priorities were actually applied required runtime checks with `pthread_getschedparam()`. The guardian verifies effective settings before starting the control loop.

3. **Lock-free ring buffer**: The telemetry ring uses atomic head/tail indices to avoid mutex contention in the real-time control path. The consumer skips records if it falls behind.

4. **Process isolation**: Running the planner as a separate process required careful pipe setup with `posix_spawn` and nonblocking I/O to prevent the broker from blocking on a crashed planner.

5. **Deadline enforcement**: The guardian must check the release clock before accepting another message and skip elapsed release slots after a scheduler overrun. A watchdog function forces SAFE_STOP if the decision budget is exceeded.

### Accomplishments that we're proud of

- **Native QNX message passing**: The core control path uses QNX MsgSend/MsgReceive/MsgReply with TimerTimeout for bounded IPC, not a Python-only simulation.

- **Explicit priority separation**: Guardian (35), sensor (25), broker (12), and planner (10) run with verified SCHED_RR priorities.

- **Comprehensive fault scenarios**: 13 scenarios including planner stall, sensor freeze, CPU burst, frame drops, reorders, noise, low confidence, planner crash, obstacle approach, and E-stop.

- **Real-time telemetry**: A 512-slot lock-free ring buffer publishes decision records with microsecond timing for all stages.

- **Live dashboard**: A polished web UI shows state transitions, timing distributions, and causal evidence in real-time.

- **Reproducible build**: Shell scripts for QNX detection, building, QEMU launch, deployment, and evidence capture.

- **Native IPC proof**: A standalone QNX program exercises MsgReceivePulse and the timed send path to verify the API usage.

### What we learned

- **QNX message passing semantics**: The difference between synchronous send/reply and pulses, and how TimerTimeout bounds both operations.

- **Real-time scheduling**: The importance of explicit priority assignment and runtime verification, especially with `_NTO_CHF_FIXED_PRIORITY` channels.

- **Safety policy design**: The value of a layered decision order (E-stop → deadline → sensor validity → sequence → clearance → heartbeat → quality → confidence) and recovery dwell periods.

- **Process vs thread isolation**: Running the planner as a separate process allows fault injection without terminating the supervisor, but requires careful IPC design.

- **Telemetry design**: Lock-free single-producer/single-consumer rings work well for real-time systems when the consumer can skip records.

### What's next for TemporalShield

- **Hardware validation**: Port to actual QNX hardware (Raspberry Pi or industrial controller) to establish real-world timing bounds.

- **Multi-axis expansion**: Extend from one-axis carriage to 3D workspace with obstacle avoidance in multiple dimensions.

- **Sensor fusion**: Add multiple simulated sensor types (lidar, camera) with quality-weighted fusion.

- **Policy formalization**: Model the safety policy in a formal verification tool (e.g., TLA+) for mathematical proof of properties.

- **Certification pathway**: Document the design for IEC 61508 or ISO 26262 compliance as a reference implementation.

## Built with

- QNX SDP 8.0
- QNX Neutrino RTOS
- QNX qcc compiler (gcc_ntox86_64 variant)
- QNX Message Passing (ChannelCreate, ConnectAttach, MsgSend, MsgReceive, MsgReply)
- QNX TimerTimeout
- QNX SCHED_RR scheduling
- QNX pthread API
- QNX anonymous pipes
- QNX CLOCK_MONOTONIC
- Python 3
- Flask
- HTML5/CSS3/JavaScript
- QEMU 8.2.2
- Ubuntu 24.04 WSL2

## If it existed before

N/A (new project created during the submission period)

## Category

Robotics & Medical

## Build and run instructions

**QNX version**: QNX SDP 8.0  
**Target**: QEMU Quick Start Target Image (official QSTI package `com.qnx.qnx800.quickstart.qemu`, build `0.5.0.00050T202609021847L`)  
**Toolchain**: qcc with gcc_ntox86_64 variant (12.2.0)

```bash
# On Ubuntu 22.04 or 24.04 host with QNX SDP 8.0 installed
source /actual/sdp/path/qnxsdp-env.sh
bash scripts/detect_qnx.sh /actual/unpacked/qemu
bash scripts/build_qnx.sh
bash scripts/run_qemu.sh /actual/unpacked/qemu

# In another terminal, get guest IP and deploy
guest=qnxuser@GUEST_IP
bash scripts/deploy_qnx.sh "$guest"
python3 scripts/record_environment.py --image ACTUAL_QSTI_BUILD --out evidence/environment.json
bash scripts/run_demo.sh "$guest" evidence/environment.json
```

Open http://127.0.0.1:8080 to view the dashboard. Wait for NORMAL state, then inject "Planner stall" or "Sensor freeze" to see the safety response.

## Explain how your project meets the main technology requirement

TemporalShield runs natively on QNX 8.0 in QEMU and uses QNX-specific functionality meaningfully:

1. **QNX SDP 8.0**: The entire guest application is built with the QNX qcc compiler (gcc_ntox86_64 variant, version 12.2.0). See `scripts/build_qnx.sh` for the build command and `qnx/src/main.c` line 1-3 for the compile-time guard that enforces QNX builds.

2. **QNX Neutrino message passing**: The core control path uses `ChannelCreate`, `ConnectAttach`, `MsgSend`, `MsgReceive`, and `MsgReply` for synchronous request/reply communication between the guardian, sensor, and broker threads. See `qnx/src/main.c` lines 476-479 (channel creation), 106-114 (transact function), and 233-268 (receive function).

3. **QNX TimerTimeout**: All IPC operations are bounded using `TimerTimeout` with `_NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY` flags. See `qnx/src/main.c` lines 109-110 and 237-238.

4. **QNX SCHED_RR scheduling**: Explicit priority assignment with `pthread_setschedparam` and runtime verification with `pthread_getschedparam`. Priorities: guardian (35), sensor (25), broker (12), planner (10). See `qnx/src/main.c` lines 79-104 (priority functions) and 473-475 (priority range check).

5. **QNX pulses**: `MsgSendPulse` is used for shutdown signaling to wake a waiting guardian. See `qnx/src/main.c` lines 523-524.

6. **QNX CLOCK_MONOTONIC**: All timing measurements use `clock_gettime(CLOCK_MONOTONIC)` for deterministic, non-adjustable time. See `qnx/src/main.c` lines 61-65.

7. **QNX anonymous pipes**: The planner process communicates via inherited anonymous pipes with nonblocking I/O. See `qnx/src/main.c` lines 336-361 (planner process spawn) and 363-383 (broker plan exchange).

8. **QNX process isolation**: The planner runs as a separate process using `posix_spawnp` so fault injection can terminate it without affecting the supervisor. See `qnx/src/main.c` lines 295-332 (planner process function).

9. **QNX priority preservation**: The channel uses `_NTO_CHF_FIXED_PRIORITY` to preserve the guardian's assigned priority across sensor and broker messages. See `qnx/src/main.c` line 476.

The native IPC proof program in `tests/integration/qnx_ipc.c` demonstrates these APIs in isolation, and the live dashboard shows real QNX telemetry with versioned handshakes. The host dashboard is a client and visualization layer—the safety logic runs entirely in the QNX guest.

## Which AI tools have you leveraged while working on this project?

Claude (Anthropic) was used for code generation, documentation writing, and architectural design assistance throughout the project development.
