# Virtual workcell safety model

The plant moves a simulated carriage along one axis. Its pose and signed velocity feed back to the sensor thread. The sensor produces seeded obstacle ranges and relative closing speeds. The planner proposes a velocity and confidence score for the current frame. The guardian owns the actual acceleration-limited actuator target.

## Decision order

The guardian checks E-stop, supervisor/IPC deadline, sensor validity and age, sequence integrity, projected obstacle clearance, and planner heartbeat in that order. Each of these can request `SAFE_STOP`. It then checks sensor quality and the plan's epoch, source sequence, source timestamp, source quality, compute time, age, velocity, and confidence. Invalid plans are rejected. In `DEGRADED`, the supervisor supplies its own reduced-speed command when the preceding state permitted movement. After a stop or a degraded interval, healthy input must persist for the recovery dwell before the guardian applies planner commands again. Any renewed fault interrupts the dwell.

The clearance calculation projects the clearance consumed during the sensor-age budget plus one control period. The estimate includes acceleration during that interval, braking from the resulting velocity, and continued motion of an approaching obstacle through braking. The projection must retain at least 0.48 m. Virtual speed is capped at 0.85 m/s, degraded speed is 0.22 m/s, nominal acceleration is 1.7 m/s², and braking uses up to 2.5 m/s². A zero target brakes the simulated carriage across successive control ticks.

| Budget | Default |
| --- | ---: |
| Supervisor period | 20 ms |
| Maximum sensor age | 65 ms |
| Maximum source age for a proposal | 100 ms |
| Planner elapsed time | 70 ms |
| Scheduled release to decision completion | 12 ms |
| IPC wait and sender timeout | 8 ms |
| Planner heartbeat limit | 350 ms |
| Continuous recovery dwell | 600 ms |
| Minimum sensor quality and planner confidence | 0.65 |

All defaults are in `qnx/src/guardian.c`. The QNX entry point also accepts `--recovery-ms` and `--plan-budget-ms`. The model uses a simulated one-axis plant and an assumed braking rate. E-stop is a latched software command evaluated at the next guardian decision, and `Reset E-stop` explicitly clears it. The control path uses guest-local inputs and makes no claim of safety certification or physical E-stop performance.

## Scenarios

| Scenario | Injection | Expected policy response |
| --- | --- | --- |
| Baseline | Seeded frames and heuristic commands | Recovery, then `NORMAL` and accepted motion |
| Planner stall | 200 ms delay per in-flight job | `DEGRADED`, stale proposal rejected, guardian ticks continue |
| CPU burst | 135 ms elapsed CPU-loop workload in planner | Planner budget miss and continued guardian ticks |
| Sensor freeze | Repeat the last sequence and timestamp | Age passes 65 ms and guardian requests `SAFE_STOP` |
| Delayed frame | Withhold one frame for 110 ms | Guardian stops on age and discards expired input |
| Drop frames | Omit a repeating group of samples | Reject a subsequent gap or stop when age expires |
| Reorder frames | Submit an older sequence periodically | Reject it and invalidate proposals that precede the gap |
| Sensor noise | Reduce sample quality and add seeded distance noise | Reject planner actuation and degrade speed |
| Low confidence | Return a plan with confidence 0.28 | Reject planner actuation and degrade speed |
| Planner failure | Exit the planner process with code 42 | Heartbeat expires and guardian requests `SAFE_STOP` |
| Obstacle approach | Reduce distance and report positive closing speed | Stop when the projected clearance falls below the floor |
| Emergency stop | Set the E-stop latch | Request zero actuator target until reset and recovery |
