#!/usr/bin/env bash
set -eu
uname -sm
printf 'QNX_HOST=%s\nQNX_TARGET=%s\n' "${QNX_HOST:-unset}" "${QNX_TARGET:-unset}"
missing=0
for tool in qcc q++ mkqnximage qemu-system-x86_64; do
    if ! command -v "$tool"; then printf 'Missing %s\n' "$tool"; missing=1; fi
done
if command -v qcc >/dev/null; then qcc -V 2>&1 || true; fi
if command -v qemu-system-x86_64 >/dev/null; then qemu-system-x86_64 --version; fi
if [ "${1:-}" ]; then
    printf 'QSTI runtime directory: %s\n' "$1"
    if [ ! -d "$1/local" ] || [ ! -d "$1/output" ]; then
        printf 'Missing QSTI local/ or output/ directory\n' >&2
        missing=1
    fi
fi
exit "$missing"
