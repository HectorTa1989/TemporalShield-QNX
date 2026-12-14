#!/usr/bin/env bash
set -eu
cd -- "$(dirname -- "$0")/.."
target=${1:?Usage: bash scripts/run_demo.sh qnxuser@GUEST_IP [environment.json]}
args=()
if [ "${2:-}" ]; then args+=(--environment "$2"); fi
ssh -T -o BatchMode=yes -o ExitOnForwardFailure=yes -o ServerAliveInterval=5 \
    -L 127.0.0.1:7761:127.0.0.1:7760 -- "$target" 'exec ~/temporalshield' &
guest_session=$!
trap 'kill "$guest_session" 2>/dev/null || true; wait "$guest_session" 2>/dev/null || true' EXIT
python3 -m host.temporalshield_ui.app "${args[@]}"
