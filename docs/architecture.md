# Architecture

```mermaid
flowchart LR
  S[Sensor thread · priority 25] -->|QNX MsgSend| G[Guardian · priority 35]
  G -->|MsgReply with virtual pose| S
  G -->|One pending job| B[Broker · priority 12]
  B <-->|Anonymous pipes| P[Planner process · priority 10]
  B -->|QNX MsgSend plan or command| G
  G --> A[Virtual actuator in guardian thread]
  G --> R[Bounded telemetry ring]
  R --> B
  B <-->|TCP via SSH| H[Python dashboard]
```

The guardian, sensor, and broker run in one guest process. The planner runs as a separate process so fault injection can terminate it without terminating the supervisor. The virtual actuator runs in the guardian thread, which owns decision state and plant mutation. Guardian and sensor scheduling is explicit, and `pthread_getschedparam()` verifies effective settings. [QNX scheduling API](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/p/pthread_setschedparam.html)

The private `_NTO_CHF_FIXED_PRIORITY` channel preserves the guardian's assigned priority across sensor and broker messages. `TimerTimeout()` bounds `MsgReceive()` to the next absolute 20 ms release and bounds each sender's send/reply wait. The guardian checks the release clock before accepting another message. It skips elapsed release slots after an overrun and evaluates the deadline watchdog before applying motion. A native pulse wakes a waiting guardian on shutdown. The standalone proof exercises `MsgReceivePulse()` and the timed send path. [QNX channel flags](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/channelcreate.html) · [QNX kernel timeouts](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/t/timertimeout.html)

The guardian submits at most one job through a lock-free slot. The lower-priority broker exchanges input and output through inherited anonymous pipes and forwards a completed plan by native IPC. A completed result with valid timestamps updates the planner heartbeat. A crashed or silent worker stops producing results, and the guardian independently enforces a 350 ms heartbeat limit. This run remains stopped after an injected process exit until the application restarts. [QNX pipe reference](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/p/pipe.html)

The guardian publishes decision records to a 512-slot single-producer, single-consumer ring with 511 usable entries. If the consumer falls behind it skips new records and counts the drops. Formatting, output, and network I/O run in the broker. The dashboard keeps the latest 4,096 ticks and up to 192 decision events. The guest's cumulative counters retain full run totals through a reconnect to the same process. Stdout and TCP use the same telemetry schema.

## Timing observations

All stage clocks come from `CLOCK_MONOTONIC` in the guest. The host computes nearest-rank percentiles from the window of received raw observations.

| Metric | Definition |
| --- | --- |
| Sensor age | Guardian release observation minus latest valid capture |
| Planner elapsed | Planner finish minus planner start, one observation per received proposal sequence |
| Supervisor processing | Decision completion minus control tick start |
| IPC wait | Maximum sender timestamp to guardian receive time since the previous tick, when nonzero |
| Release jitter | Actual tick start minus scheduled release |
| Sensor-to-actuator age | Actuator application minus the accepted plan's source capture, one observation per accepted tick |

Planner elapsed includes simulated sleeps and time descheduled from CPU. Percentiles describe delivered samples in the retained window. Receive gaps count missing sequence numbers between received ticks, ring drops count records the guest could not publish, and cumulative budget misses count ticks with one or more budget violations. The guest records QNX, architecture, vCPU count, seed, budgets, and priorities. `record_environment.py` captures the QEMU host and image details so browser and exported reports can label observations appropriately. QEMU execution can establish functional behavior. Timing bounds for real hardware require separate validation.
