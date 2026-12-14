#!/usr/bin/env bash
set -eu
cd -- "$(dirname -- "$0")/.."
if ! command -v qcc >/dev/null || [ -z "${QNX_TARGET:-}" ] || [ -z "${QNX_HOST:-}" ]; then
    printf 'Source the QNX SDP 8.0 qnxsdp-env.sh before building.\n' >&2
    exit 1
fi
variant=${QNX_VARIANT:-gcc_ntox86_64}
mkdir -p qnx/build
set -x
qcc "-V$variant" -std=c11 -D_QNX_SOURCE -O2 -Wall -Wextra \
    tests/integration/qnx_ipc.c -o qnx/build/qnx_ipc_proof
qcc "-V$variant" -std=c11 -D_QNX_SOURCE -O2 -Wall -Wextra -Iqnx/include \
    qnx/src/guardian.c tests/unit/policy.c -o qnx/build/policy_tests
qcc "-V$variant" -std=c11 -D_QNX_SOURCE -O2 -Wall -Wextra -Iqnx/include \
    qnx/src/main.c qnx/src/guardian.c qnx/src/transport.c -lsocket -o qnx/build/temporalshield
