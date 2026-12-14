# QNX 8.0 and QEMU setup

Use the supported x86-64 Ubuntu 22.04 or 24.04 host for the official QEMU Quick Start image. The September 2026 release notes list QSTI package `com.qnx.qnx800.quickstart.qemu`, build `0.5.0.00050T202609021847L`. Confirm the version installed in your own QNX Software Center. QNX documents Windows support for the SDP itself and the Ubuntu requirement for this QSTI package. [QNX Everywhere release notes](https://www.qnx.com/developers/docs/qnxeverywhere/rel_notes.html) · [QNX SDP installation](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.qnxsdp.quickstart/topic/install_host.html)

1. Obtain and deploy a free non-commercial SDP 8.0 license in a myQNX account. Install QNX Software Center and the `com.qnx.qnx800` SDP package. [QNX license and QSTI prerequisites](https://www.qnx.com/developers/docs/qnxeverywhere/com.qnx.doc.target_images/topic/qsti_qemu/about.html)
2. In QNX Software Center, find the QSTI package under **Available → QNX Software Development Platform → Reference Images**. Clear **Show Only Latest Version** if the package is hidden. Install the Ubuntu and QEMU host prerequisites and unpack the image with the supplied `unpack_qemu_image.sh`. Preserve the image's sibling `local` and `output` directories. [Official QEMU Quick Start guide](https://www.qnx.com/developers/docs/qnxeverywhere/com.qnx.doc.target_images/topic/qsti_qemu/getting_started.html)
3. Source `qnxsdp-env.sh` from the actual SDP installation. Run the detector from this repository, then the build script. The x86-64 compiler variant defaults to `gcc_ntox86_64`. Record the `qcc -V` output and the build transcript. [QNX qcc reference](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.utilities/topic/q/qcc.html)

```bash
source /actual/sdp/path/qnxsdp-env.sh
bash scripts/detect_qnx.sh /actual/unpacked/qemu
mkdir -p evidence
set -o pipefail
bash scripts/build_qnx.sh 2>&1 | tee evidence/build.log
```

## Boot and prove the guest

In one terminal, run `bash scripts/run_qemu.sh /actual/unpacked/qemu`. In another terminal, source the SDK and run `mkqnximage --getip` inside that same image directory. Use its guest IP and a guest account with SSH access. `qnxuser` is the standard image development account. Keep the guest on a development network and use your own SSH credentials. [QNX mkqnximage reference](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.utilities/topic/m/mkqnximage.html)

```bash
guest=qnxuser@GUEST_IP
bash scripts/deploy_qnx.sh "$guest"
ssh "$guest" 'uname -a; ~/qnx_ipc_proof && ~/policy_tests'
ssh "$guest" 'exec ~/temporalshield --port 0 --stdout --ticks 90' > evidence/baseline.ndjson
```

The proof program sends and receives a native message and pulse, then checks that an unserved send times out. A baseline capture begins with an `os` field from guest `uname()` and includes the guardian decisions. A scheduler permission rejection appears on guest stderr. The app checks the priority range and uses `SCHED_RR` priorities 10–35. Inspect the guest's configured priority limits and permissions if scheduling setup fails. [QNX priority range](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.prog/topic/overview_Priority_range.html)

## Live transport

Test the SSH network path with the proof command before starting the dashboard. The guest listens on `127.0.0.1:7760` and the SSH tunnel forwards host `127.0.0.1:7761`. With a configured SSH key, `bash scripts/run_demo.sh "$guest" evidence/environment.json` launches both the SSH session and the Python console. For an interactive SSH login, run these in two terminals:

```bash
ssh -T -o ExitOnForwardFailure=yes -L 127.0.0.1:7761:127.0.0.1:7760 "$guest" 'exec ~/temporalshield'
```

```bash
python3 -m host.temporalshield_ui.app --environment evidence/environment.json
```

For a serial-console evidence capture, run `~/temporalshield --port 0 --stdout --ticks 245 --scenario stall` in the guest serial terminal after deploying the executables. Save the console output with the terminal's transcript feature. The interactive dashboard uses the SSH/TCP transport. The finite stdout stream supports native evidence capture without the dashboard, and excludes the TCP listener when `--port 0` is selected.

If localhost receives the dashboard but its guest is offline, confirm the remote program is still running, check its stderr, and confirm that SSH permits local forwarding. If the host cannot reach the guest IP, check the QSTI's network setup before using SSH. Record the exact QEMU version, QSTI package build, host OS, host CPU count, QNX guest version and vCPU count with each set of results.
