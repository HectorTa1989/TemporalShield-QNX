# QEMU demo and recording plan

## Collect evidence

Follow the [setup guide](qnx_setup.md) on the QEMU host. Use the actual QSTI package build and collect the complete native run, including misses, before recording:

```bash
guest=qnxuser@GUEST_IP
python3 scripts/record_environment.py --image ACTUAL_QSTI_BUILD --out evidence/environment.json
bash scripts/collect_evidence.sh "$guest" evidence/environment.json
bash scripts/run_demo.sh "$guest" evidence/environment.json
```

The collector writes native IPC and policy output, per-scenario raw NDJSON and stderr, JSON and HTML summaries, and a test result list. It checks real decision reasons, rejected actuator targets, braking, recovery, and guardian activity during long planner calls. The suite runs twice by default, with a fresh process and the same seed for each scenario. Runtime stats and measurements are pending until a real run is captured. Keep the full evidence directory locally with the recording.

## 2:40 recording

| Time | Screen and action |
| --- | --- |
| 0:00–0:20 | Show the moving virtual workcell. Introduce a planner whose response time can vary and the independent deadline-aware QNX guardian. |
| 0:20–0:45 | Show the QNX guest and diagram. Point out the private channel, 20 ms loop, and separate lower-priority planner process. |
| 0:45–1:15 | Show `NORMAL`, an accepted proposal, actual actuator speed, and P50/P95/P99/max from the run. Identify the QEMU and guest versions. |
| 1:15–1:55 | Select a six-second planner stall for a visible `DEGRADED` interval. Point to the 200 ms compute observation, `STALE_PLAN` event, reduced target, and continued ticks. Then select sensor freeze and show `SAFE_STOP` and braking. |
| 1:55–2:20 | Let the timed fault expire. Show `RECOVERING → NORMAL` and the same run ID. Export a summary. If showing a new ID, restart the application and show the new handshake. |
| 2:20–2:40 | Show the native IPC test output, one saved guest NDJSON record, and `bash scripts/build_qnx.sh`. Close on the console. |

## Submission checklist

- Run the documented commands from a clean checkout and record the exact toolchain, QEMU, and image build.
- Verify live QNX dashboard transport, guest runtime metadata, and control acknowledgments.
- Capture the native IPC proof and scenario suite outcomes with measured QEMU timings.
- Record and verify the sub-three-minute video before publishing it to the owner's YouTube account.
- Include the public repository link, video link, and selected authentic evidence in the submission.

The optional `/dev/temporalshield/status` resource manager and QNX kernel trace integration are outside the core build.
