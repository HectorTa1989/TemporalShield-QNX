"""Record emulator-host metadata from the host which launches QEMU."""

import argparse
import json
import os
from pathlib import Path
import platform
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", required=True, help="Installed QSTI package version/build from QNX Software Center")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    versions = subprocess.run(["qemu-system-x86_64", "--version"], check=True, capture_output=True, text=True)
    try:
        qcc = subprocess.run(["qcc", "-V"], capture_output=True, text=True)
        qcc_variants = (qcc.stdout + qcc.stderr).strip()
    except FileNotFoundError:
        qcc_variants = "qcc unavailable on QEMU host; cross-compiler may run on another host"
    metadata = {
        "qemu_host_os": platform.platform(), "qemu_host_logical_cpus": os.cpu_count(),
        "qemu_version": versions.stdout.splitlines()[0], "qsti_package_version": args.image,
        "qcc_variants": qcc_variants,
        "qnx_variant": os.environ.get("QNX_VARIANT", "gcc_ntox86_64"),
    }
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
