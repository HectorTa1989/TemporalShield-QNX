# TemporalShield

TemporalShield supervises a virtual industrial robot when its AI planner workload simulation stalls, returns old proposals, or exits. The QNX guardian owns the actuator and its safety envelope. A Python console shows what the guest observed, decided, and applied.

This is a software-only research demonstrator for a virtual workcell. Real machinery requires a certified safety system and target-hardware validation.

## Build and run

Use the official **QNX SDP 8.0 Quick Start Target Image for QEMU** on its supported Ubuntu host. Install and unpack the image, source the environment script from the actual SDK location, and start the supplied image using the [setup guide](docs/qnx_setup.md).

```bash
source /path/to/qnx-sdp/qnxsdp-env.sh
bash scripts/detect_qnx.sh /path/to/unpacked/qemu
bash scripts/build_qnx.sh
bash scripts/run_qemu.sh /path/to/unpacked/qemu
```

In a second terminal, get the guest IP with `mkqnximage --getip` from the same image directory. Deploy, record the installed image version, and launch with an SSH key.

```bash
guest=qnxuser@GUEST_IP
bash scripts/deploy_qnx.sh "$guest"
python3 scripts/record_environment.py --image ACTUAL_QSTI_BUILD --out evidence/environment.json
bash scripts/run_demo.sh "$guest" evidence/environment.json
```

Open [the local console](http://127.0.0.1:8080). Wait for `NORMAL`. Inject **Planner stall** to see a 200 ms proposal rejected, or **Sensor freeze** to see a controlled stop. The normal timed faults expire automatically. A planner failure ends the planner process for that run. Restart the guest application to start a new run.

Run native IPC and policy checks and capture isolated guest fault scenarios with:

```bash
bash scripts/collect_evidence.sh "$guest" evidence/environment.json
```

## Verification status

The project was authored on Windows x64. The QNX toolchain, QEMU, and official target image were unavailable in the accessible environment. The C policy was compiled to WebAssembly for host tests, and the Python bridge was tested with controlled TCP fixtures. Native compilation, QEMU execution, timing measurements, and live guest-to-console verification are pending. The console starts offline and enables scenario controls when a versioned QNX handshake and control ticks arrive.

| Guide | Coverage |
| --- | --- |
| [QNX setup](docs/qnx_setup.md) | Official image, toolchain, deployment, and guest connection |
| [Architecture](docs/architecture.md) | Scheduling, messaging paths, and measurements |
| [Safety model](docs/safety_model.md) | Decision rules, fault scenarios, and limits |
| [Protocol v1](shared/protocol/README.md) | Record fields, acknowledgments, and export semantics |
| [IPC codelab](docs/codelab.md) | QNX proof program and host test commands |
| [QEMU demo](docs/qemu_demo.md) | Evidence collection and 2:40 recording plan |

The final handoff checklist is in [SUBMISSION_CHECKLIST.md](SUBMISSION_CHECKLIST.md). It records which items are complete in the repository and which must be captured on the QNX/QEMU host before submission.

The project source is available under the [MIT License](LICENSE). Obtain the QNX SDK and guest image from QNX.
