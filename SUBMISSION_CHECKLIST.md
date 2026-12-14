# TemporalShield submission checklist

This file separates repository work from evidence that can only be produced on the official QNX/QEMU environment.

## Captured on this host, 13 December 2026

- [x] QNX SDP 8.0 Windows cross-build with `12.2.0,gcc_ntox86_64`.
- [x] Official QEMU Quick Start image `0.5.0.00050T202609021847L` booted in Ubuntu 24.04 WSL2 using QEMU 8.2.2. KVM was unavailable, so this run used QEMU TCG.
- [x] Native guest identity: QNX 8.0.0, x86_64, four virtual CPUs.
- [x] Guest IPC request/reply, pulse, send timeout, and five policy cases passed; see [native proof](evidence/native-proof.txt).
- [x] Live dashboard run `182700148-966684` exported to [JSON](evidence/live-run.json) and [HTML](evidence/live-report.html). It contains `NORMAL`, `DEGRADED`, `SAFE_STOP`, and `RECOVERING` events from planner stall, sensor freeze, and emergency stop interactions.
- [x] A 2:41, 1080p [demo video](evidence/temporalshield-demo.mp4) with female neural narration shows those live interactions and the native proof. Its integrity hash and environment are in [the manifest](evidence/demo-manifest.json).

Public repository and video URLs still need to be added to the submission fields below after upload.

## Repository complete

- [x] QNX supervisor source with `ChannelCreate`, `ConnectAttach`, `MsgSend`, `MsgReceive`, `MsgReply`, pulses, `TimerTimeout`, monotonic timing, and explicit `SCHED_RR` priorities.
- [x] Sensor, planner workload, virtual actuator, safety envelope, deadline policy, heartbeat monitoring, bounded telemetry ring, and versioned protocol.
- [x] Host dashboard with live workcell, state indicator, stage timing, distributions, scenario controls, causal event timeline, JSON export, and HTML export.
- [x] Unit policy tests and dashboard/protocol integration tests.
- [x] QNX build, QEMU launch, deployment, environment capture, evidence capture, and scenario verification scripts.
- [x] MIT license and technical documentation.

## Must run on the QNX host

Run these commands from a clean checkout on Ubuntu 22.04 or 24.04 with QNX SDP 8.0 and the official QEMU Quick Start image installed.

```bash
source /actual/path/to/qnxsdp-env.sh
bash scripts/detect_qnx.sh /actual/unpacked/qemu
bash scripts/build_qnx.sh 2>&1 | tee evidence-build.log
bash scripts/run_qemu.sh /actual/unpacked/qemu
```

In another terminal, deploy and capture the QEMU environment.

```bash
guest=qnxuser@GUEST_IP
bash scripts/deploy_qnx.sh "$guest"
python3 scripts/record_environment.py \
  --image ACTUAL_QSTI_PACKAGE_BUILD \
  --out evidence/environment.json
ssh "$guest" 'uname -a; ~/qnx_ipc_proof && ~/policy_tests' \
  | tee evidence/native-proof.txt
bash scripts/collect_evidence.sh "$guest" evidence/environment.json evidence/guest
```

The evidence directory must contain the exact QNX build/toolchain identity, native IPC proof output, two repeated scenario runs, raw guest NDJSON, stderr, JSON summaries, and HTML reports.

## Video

Record the dashboard through the SSH tunnel with:

```bash
bash scripts/run_demo.sh "$guest" evidence/environment.json
```

Use the 2:40 storyboard in [docs/qemu_demo.md](docs/qemu_demo.md). The final recording must show actual QNX/QEMU telemetry, the `NORMAL → DEGRADED` or `SAFE_STOP` transition, the robot target changing, causal evidence in the timeline, recovery behavior, native IPC output, and the reproducible build command.

## Submission fields

Fill these only after the native run and recording are real.

```text
Repository URL: ______________________________
Public demo video URL: ________________________
QNX SDP version / qcc variant: _________________
QSTI package build: ___________________________
QEMU version: _________________________________
Evidence directory: ___________________________
```

Do not submit host-only WebAssembly or fixture-test output as QNX runtime evidence. QEMU timing validates the implementation and fault handling. It does not establish certified real-hardware timing.
