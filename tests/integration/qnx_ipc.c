#ifndef __QNXNTO__
#error This integration test exercises the QNX kernel.
#endif

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/neutrino.h>
#include <sys/utsname.h>
#include <time.h>

enum { PROOF_PULSE = _PULSE_CODE_MINAVAIL };
static const uint64_t wait_ns = 500000000;

static void require(int ok, const char *line) {
    if (!ok) { fprintf(stderr, "IPC proof failed: %s (errno %d)\n", line, errno); exit(1); }
}

static void *server(void *arg) {
    int chid = *(int *)arg;
    union { int request; struct _pulse pulse; } msg;
    struct _msg_info info;
    require(TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_RECEIVE, NULL, &wait_ns, NULL) != -1, "receive timer");
    int id = MsgReceive(chid, &msg, sizeof(msg), &info);
    require(id > 0 && info.srcmsglen == sizeof(int) && msg.request == 27, "request payload");
    int reply = 42;
    require(MsgReply(id, 0, &reply, sizeof(reply)) != -1, "reply");
    require(TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_RECEIVE, NULL, &wait_ns, NULL) != -1, "pulse timer");
    require(MsgReceivePulse(chid, &msg.pulse, sizeof(msg.pulse), NULL) == 0, "receive pulse");
    require(msg.pulse.code == PROOF_PULSE && msg.pulse.value.sival_int == 8, "pulse payload");
    return NULL;
}

int main(void) {
    struct utsname os;
    require(uname(&os) == 0, "uname");
    int chid = ChannelCreate(_NTO_CHF_PRIVATE | _NTO_CHF_FIXED_PRIORITY);
    require(chid != -1, "private channel");
    int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    require(coid != -1, "connection");
    pthread_t worker;
    require(pthread_create(&worker, NULL, server, &chid) == 0, "server thread");
    int request = 27, reply = 0;
    require(TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY,
                         NULL, &wait_ns, NULL) != -1, "send/reply timer");
    require(MsgSend(coid, &request, sizeof(request), &reply, sizeof(reply)) == 0 && reply == 42, "reply payload");
    require(MsgSendPulse(coid, -1, PROOF_PULSE, 8) == 0, "send pulse");
    require(pthread_join(worker, NULL) == 0, "server join");
    const uint64_t short_wait = 12000000;
    require(TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY,
                         NULL, &short_wait, NULL) != -1, "unserved request timer");
    require(MsgSend(coid, &request, sizeof(request), NULL, 0) == -1 && errno == ETIMEDOUT, "unserved request timeout");
    require(ConnectDetach(coid) == 0 && ChannelDestroy(chid) == 0, "IPC teardown");
    printf("%s %s %s: native request/reply, pulse and send timeout passed\n", os.sysname, os.release, os.machine);
    return 0;
}
