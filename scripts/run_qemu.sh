#!/usr/bin/env bash
set -eu
if [ "$#" -ne 1 ] || ! command -v mkqnximage >/dev/null; then
    printf 'Source the QNX SDP, then run bash scripts/run_qemu.sh /path/to/unpacked/qemu\n' >&2
    exit 1
fi
cd -- "$1"
exec mkqnximage --run
