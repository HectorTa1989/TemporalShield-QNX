#!/usr/bin/env bash
set -eu
cd -- "$(dirname -- "$0")/.."
target=${1:?Usage: bash scripts/deploy_qnx.sh qnxuser@GUEST_IP}
scp -- qnx/build/qnx_ipc_proof qnx/build/policy_tests qnx/build/temporalshield "$target:~/"
ssh -- "$target" 'chmod 755 ~/qnx_ipc_proof ~/policy_tests ~/temporalshield'
