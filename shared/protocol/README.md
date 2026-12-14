# TemporalShield wire protocol v1

The guest accepts one TCP client on loopback. Each guest line is UTF-8 JSON, ends with LF, and occupies fewer than 2,048 bytes, including LF. When opened, the stream sends one `hello` followed by `tick` lines. `--stdout` emits the same records for direct evidence collection. The dashboard treats incompatible versions, decreasing tick clocks, counters, or sequences, and invalid values as stream errors.

`hello` includes `v: 1`, `type: "hello"`, `source: "qnx"`, guest `os` and `arch`, `cpus`, `run`, `seed`, `planner_pid`, `scheduling`, `budget_us`, and `envelope`. `run` combines the monotonic process start and the guardian process ID and stays stable during a run. Emulator version and QSTI package build come from the QEMU host metadata file.

| `tick` field | Meaning |
| --- | --- |
| `v`, `type`, `seq` | Protocol version, `tick`, and strictly increasing decision index |
| `scenario`, `ack` | Effective scenario and most recent command's unsigned ID, or 0 before commands |
| `state`, `reason` | Guardian mode and primary reason code |
| `accepted`, `transition` | Whether the planner target was applied and whether the guardian state changed |
| `t` | `[latestValidSensorCapture, plannerStart, plannerFinish, plannerReceived, guardianStart, decisionComplete, actuatorApplied, proposalSourceCapture]` |
| `ipc_us`, `jitter_us` | Maximum observed receive wait since last tick and guardian release jitter |
| `sensor` | `[lastValidSeq, highestObservedSeq, distance, relativeClosingSpeed, quality, estimatedX, estimatedVelocity]` |
| `plan` | `[sourceSeq, proposedVelocity, confidence]` |
| `plant` | `[position, velocity, supervisorTarget, direction, projectedClearance]` |
| `counts` | `[missedBudgetTicks, staleProposalRejections, stateTransitions, ringDrops]` |

Timestamps use integer microseconds relative to process start. Zero represents an unavailable stage until a frame or proposal arrives. Distances are in meters and speeds in meters per second. Quality and confidence lie within 0–1. A plan observation describes the newest received proposal even if rejected. The `accepted` flag and `plant` tuple show the applied authority and target.

### Commands

The client sends `TS1 <id> <scenario> <duration_ms>` as an ASCII line with LF, below 96 bytes. `id` is a nonzero unsigned 32-bit integer. `baseline`, `estop`, and `reset` require duration 0. Timed faults accept 250–30,000 ms. See the [safety model](../../docs/safety_model.md) for the full scenario list. `reset` clears E-stop and restores baseline. Sending `baseline` alone leaves the E-stop latch intact. The client treats the guest's `ack` tick as acknowledgment, and does not retransmit automatically. The command endpoint is intended for the local development user through the SSH tunnel.
