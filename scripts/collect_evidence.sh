#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
target=${1:?Usage: bash scripts/collect_evidence.sh qnxuser@GUEST_IP evidence/environment.json [output_dir]}
environment=${2:?Provide the JSON produced by record_environment.py}
out=${3:-evidence/guest}
mkdir -p -- "$out"
ssh -T -- "$target" 'uname -a; ~/qnx_ipc_proof && ~/policy_tests' | tee "$out/native-proof.txt"
python3 -m scripts.run_scenarios "$target" --environment "$environment" --out "$out" | tee "$out/scenarios.txt"
