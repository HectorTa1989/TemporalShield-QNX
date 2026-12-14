# Codelab · QNX request, reply, and pulse

1. Install the official target image and complete the [QNX setup](qnx_setup.md).
2. Read `tests/integration/qnx_ipc.c`. The test creates a private channel, attaches a side-channel connection, and starts a receiver thread. The sender arms its kernel timeout immediately before `MsgSend()`. The receiver checks the actual message size and value and replies with `MsgReply()`.
3. Follow the pulse path. It carries a small value and is received through `MsgReceivePulse()`, so it has no reply. The last check sends to the same channel after the receiver exits. It should return `ETIMEDOUT`, proving that stalled request handling cannot wait indefinitely in this path.
4. Build and run the proof on QNX:

```bash
bash scripts/build_qnx.sh
bash scripts/deploy_qnx.sh qnxuser@GUEST_IP
ssh qnxuser@GUEST_IP '~/qnx_ipc_proof && ~/policy_tests'
```

5. Compare `transact()` and `receive()` in `qnx/src/main.c`. The runtime uses the same native request/reply pattern for sensor frames and plan results. The receive deadline is absolute and tied to the guardian's next control release. The shutdown pulse demonstrates an asynchronous wake-up in that loop.
6. Capture one native run with a late planner, then examine the `STALE_PLAN` reason and `counts` field as the guardian continues to advance:

```bash
ssh -T qnxuser@GUEST_IP 'exec ~/temporalshield --port 0 --stdout --ticks 245 --scenario stall' > stall.ndjson
```

## Host-only checks

Use Python 3.10 or newer for the dashboard and protocol checks:

```bash
python3 -m unittest discover -s tests/integration -p 'test_*.py' -v
```

With a desktop C compiler, run the same pure decision-policy tests on the host:

```bash
cc -std=c11 -Wall -Wextra -Werror -Iqnx/include qnx/src/guardian.c tests/unit/policy.c -o policy_tests
./policy_tests
```

With Clang, wasm-ld, and Node, you can run the policy independently of a host C runtime. This compiles and executes the decision and plant code only:

```bash
clang --target=wasm32 -std=c11 -ffreestanding -fno-builtin -nostdlib -O2 -Wall -Wextra -Werror \
    -Wl,--no-entry -Wl,--export-all -Iqnx/include qnx/src/guardian.c tests/unit/policy.c -o policy-tests.wasm
node tests/unit/run_wasm.mjs policy-tests.wasm
```
