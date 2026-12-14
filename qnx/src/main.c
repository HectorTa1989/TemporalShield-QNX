#ifndef __QNXNTO__
#error Build the TemporalShield runtime with the QNX SDP toolchain.
#endif

#include "runtime.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { PLANNER_PRIORITY = 10, BROKER_PRIORITY = 12, SENSOR_PRIORITY = 25, GUARDIAN_PRIORITY = 35 };
enum { IPC_SENSOR = 1, IPC_PLAN, IPC_COMMAND, PULSE_STOP = _PULSE_CODE_MINAVAIL };
#define RING_SIZE 512
_Static_assert(ATOMIC_INT_LOCK_FREE == 2, "IPC queues require lock-free atomics");
_Static_assert(ATOMIC_BOOL_LOCK_FREE == 2, "IPC flags require lock-free atomics");

typedef struct {
    unsigned kind;
    uint64_t sent;
    union { TsSensor sensor; TsPlan plan; TsCommand command; } body;
} Message;

typedef struct {
    int chid, coid;
    uint64_t start;
    unsigned ticks, port, seed;
    bool capture_stdout;
    TsConfig cfg;
    TsCommand initial;
    atomic_bool stop, done;
    atomic_int failure;
    atomic_uint head, tail;
    TsRecord records[RING_SIZE];
    atomic_bool job_ready;
    TsJob job;
} Runtime;

static volatile sig_atomic_t interrupted;
extern char **environ;

static void on_signal(int signum) { (void)signum; interrupted = 1; }

static void die(const char *operation, int error) {
    fprintf(stderr, "%s: %s\n", operation, strerror(error));
    exit(EXIT_FAILURE);
}

static uint64_t mono(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == -1) _Exit(EXIT_FAILURE);
    return (uint64_t)ts.tv_sec * UINT64_C(1000000) + (uint64_t)ts.tv_nsec / 1000;
}

static struct timespec time_us(uint64_t us) {
    return (struct timespec){(time_t)(us / 1000000), (long)(us % 1000000 * 1000)};
}

static int sleep_until(uint64_t us) {
    struct timespec deadline = time_us(us);
    int status;
    do { status = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL); }
    while (status == EINTR);
    return status;
}

static int check_priority(int priority) {
    struct sched_param actual;
    int policy = 0;
    int status = pthread_getschedparam(pthread_self(), &policy, &actual);
    if (status) return status;
    return policy == SCHED_RR && actual.sched_priority == priority ? 0 : EPERM;
}

static int set_priority(int priority) {
    struct sched_param param = {.sched_priority = priority};
    int status = pthread_setschedparam(pthread_self(), SCHED_RR, &param);
    return status ? status : check_priority(priority);
}

static void start_thread(pthread_t *id, int priority, void *(*entry)(void *), Runtime *r) {
    pthread_attr_t attr;
    struct sched_param param = {.sched_priority = priority};
    int status = pthread_attr_init(&attr);
    if (!status) status = pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    if (!status) status = pthread_attr_setschedpolicy(&attr, SCHED_RR);
    if (!status) status = pthread_attr_setschedparam(&attr, &param);
    if (!status) status = pthread_create(id, &attr, entry, r);
    if (status) die("start SCHED_RR thread", status);
    status = pthread_attr_destroy(&attr);
    if (status) die("pthread_attr_destroy", status);
}

static int transact(Runtime *r, Message *msg, TsSensorReply *reply) {
    uint64_t timeout = r->cfg.ipc * 1000;
    msg->sent = mono();
    if (TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY,
                     NULL, &timeout, NULL) == -1) return errno;
    if (MsgSend(r->coid, msg, sizeof(*msg), reply, reply ? sizeof(*reply) : 0) == -1)
        return errno;
    return 0;
}

static bool transient_ipc(int status) {
    return status == ETIMEDOUT || status == EINTR || status == ESRCH;
}

static uint32_t rng_next(uint32_t *state) {
    *state = *state * UINT32_C(1664525) + UINT32_C(1013904223);
    return *state;
}

static void *sensor_thread(void *arg) {
    Runtime *r = arg;
    TsSensorReply reply = {.x = 2.0};
    TsSensor last = {0};
    uint32_t seed = r->seed, seq = 0;
    uint64_t next = mono();
    int status = check_priority(SENSOR_PRIORITY);
    while (!status && !atomic_load(&r->stop)) {
        const uint64_t now = mono();
        TsSensor sample = {.seq = seq + 1, .captured = now, .valid = true, .quality = 1.0,
                           .x = reply.x, .velocity = reply.velocity,
                           .distance = 1.64 + (double)(rng_next(&seed) % 260) / 1000.0};
        if (reply.scenario == TS_FREEZE && last.seq) sample = last;
        else ++seq;
        if (reply.scenario == TS_OBSTACLE) {
            double elapsed = (double)(now - reply.scenario_start) / 1000000.0;
            sample.distance = elapsed < 0.72 ? 1.87 - 2.2 * elapsed : 0.286;
            sample.closing = elapsed < 0.72 ? 2.2 : 0;
        }
        if (reply.scenario == TS_NOISE) {
            sample.quality = 0.38;
            sample.distance += (double)(rng_next(&seed) % 200) / 1000.0 - 0.10;
        }
        if (reply.scenario == TS_REORDER && seq >= 4 && seq % 6 == 0) sample.seq -= 2;
        if (reply.scenario == TS_DELAY && seq % 5 == 0) {
            status = sleep_until(now + TS_MS(110));
            if (status) break;
        }
        if (reply.scenario != TS_DROP || seq % 9 >= 4) {
            Message msg = {.kind = IPC_SENSOR, .body.sensor = sample};
            status = transact(r, &msg, &reply);
            if (!status) last = sample;
            if (transient_ipc(status)) status = 0;
        }
        if (status) break;
        next += r->cfg.tick;
        const uint64_t end = mono();
        if (next <= end) next = end + r->cfg.tick;
        status = sleep_until(next);
    }
    if (status) { atomic_store(&r->failure, status); atomic_store(&r->stop, true); }
    return NULL;
}

typedef struct {
    TsGuardian guardian;
    TsPlant plant;
    TsScenario scenario;
    uint32_t command_id, last_job_seq, in_flight;
    uint64_t changed, expires, ipc, seq, dropped, missed, stale, transitions;
} Control;

static void apply_command(Control *c, TsCommand cmd, uint64_t now) {
    c->command_id = cmd.id;
    c->scenario = cmd.scenario;
    if (cmd.scenario == TS_ESTOP) c->guardian.estop = true;
    if (cmd.scenario == TS_RESET) {
        c->guardian.estop = false;
        c->scenario = TS_BASELINE;
    }
    c->changed = now;
    c->expires = cmd.duration_ms ? now + TS_MS(cmd.duration_ms) : 0;
    ts_guardian_epoch(&c->guardian);
}

static void tick(Runtime *r, Control *c, uint64_t now, uint64_t scheduled) {
    if (c->expires && now >= c->expires) {
        apply_command(c, (TsCommand){.scenario = TS_BASELINE, .id = c->command_id}, now);
    }
    const TsState previous_state = c->guardian.state;
    TsDecision d = ts_guardian_tick(&c->guardian, &c->plant, now, scheduled, c->ipc);
    uint64_t decided = mono();
    if (decided - scheduled > r->cfg.guardian) {
        ts_guardian_watchdog(&c->guardian, &d);
        d.transitioned = d.state != previous_state;
        decided = mono();
    }
    ts_plant_tick(&c->plant, &r->cfg, &d);
    const uint64_t actuator = mono();
    TsGuardian *g = &c->guardian;
    TsSensor *s = &g->sensor;
    if (!c->in_flight && !g->sensor_fault && s->seq > c->last_job_seq &&
        now - s->captured <= r->cfg.sensor_age) {
        r->job = (TsJob){.sensor = *s, .scenario = c->scenario, .direction = c->plant.direction,
                         .epoch = g->epoch};
        atomic_store(&r->job_ready, true);
        c->last_job_seq = c->in_flight = s->seq;
    }
    c->stale += d.stale_rejected;
    c->missed += d.budget_missed;
    c->transitions += d.transitioned;
    ++c->seq;
    unsigned head = atomic_load(&r->head);
    const unsigned next_head = (head + 1) % RING_SIZE;
    if (next_head == atomic_load(&r->tail)) ++c->dropped;
    else {
        TsRecord *out = &r->records[head];
        *out = (TsRecord){.seq = c->seq, .scenario = c->scenario, .command_id = c->command_id,
                         .sensor = *s, .sensor_observed = g->observed_seq, .plan = g->plan,
                         .decision = d, .plant = c->plant, .tick = now, .decided = decided,
                         .actuator = actuator, .jitter = now - scheduled, .ipc = c->ipc,
                         .dropped = c->dropped, .missed = c->missed, .stale = c->stale,
                         .transitions = c->transitions};
        atomic_store(&r->head, next_head);
    }
    c->ipc = 0;
}

static int receive(Runtime *r, Control *c, uint64_t deadline) {
    union { Message msg; struct _pulse pulse; } received;
    struct _msg_info info;
    const uint64_t nsec = deadline * 1000;
    if (TimerTimeout(CLOCK_MONOTONIC, TIMER_ABSTIME | _NTO_TIMEOUT_RECEIVE,
                     NULL, &nsec, NULL) == -1) return errno;
    int id = MsgReceive(r->chid, &received, sizeof(received), &info);
    if (id < 0) return transient_ipc(errno) ? 0 : errno;
    if (id == 0) {
        if (received.pulse.code == PULSE_STOP) atomic_store(&r->stop, true);
        return 0;
    }
    const uint64_t now = mono();
    const Message *m = &received.msg;
    if (info.msglen != (int)sizeof(*m) || info.srcmsglen != (int)sizeof(*m) ||
        m->kind < IPC_SENSOR || m->kind > IPC_COMMAND || m->sent > now) {
        if (MsgError(id, EINVAL) == -1 && errno != ESRCH) return errno;
        return 0;
    }
    const uint64_t wait = now - m->sent;
    if (wait > c->ipc) c->ipc = wait;
    if (m->kind == IPC_SENSOR) {
        ts_guardian_sensor(&c->guardian, m->body.sensor, now);
        TsSensorReply ack = {c->scenario, c->changed, c->plant.x, c->plant.velocity};
        if (MsgReply(id, 0, &ack, sizeof(ack)) == -1 && errno != ESRCH) return errno;
        return 0;
    }
    if (m->kind == IPC_PLAN && m->body.plan.source_seq == c->in_flight) {
        c->in_flight = 0;
        ts_guardian_plan(&c->guardian, m->body.plan, now);
    } else if (m->kind == IPC_COMMAND) {
        apply_command(c, m->body.command, now);
    }
    if (MsgReply(id, 0, NULL, 0) == -1 && errno != ESRCH) return errno;
    return 0;
}

static void *guardian_thread(void *arg) {
    Runtime *r = arg;
    int status = check_priority(GUARDIAN_PRIORITY);
    Control c = {.plant = {.x = 2.0, .direction = 1}};
    ts_guardian_init(&c.guardian, &r->cfg, r->start);
    uint64_t next = mono() + r->cfg.tick;
    uint64_t inject_at = r->start + TS_MS(1500);
    while (!status && !atomic_load(&r->stop)) {
        const uint64_t now = mono();
        if (now < next) { status = receive(r, &c, next); continue; }
        if (r->initial.scenario != TS_BASELINE && inject_at && now >= inject_at) {
            apply_command(&c, r->initial, now);
            inject_at = 0;
        }
        tick(r, &c, now, next);
        if (r->ticks && c.seq >= r->ticks) break;
        /* Preserve phase and skip elapsed release slots after a scheduler overrun. */
        next += ((now - next) / r->cfg.tick + 1) * r->cfg.tick;
    }
    if (status) atomic_store(&r->failure, status);
    atomic_store(&r->stop, true);
    atomic_store(&r->done, true);
    return NULL;
}

static int planner_process(int jobs, int results) {
    int status = set_priority(PLANNER_PRIORITY);
    if (status) die("planner priority", status);
    for (;;) {
        TsJob job;
        size_t used = 0;
        while (used < sizeof(job)) {
            ssize_t n = read(jobs, (char *)&job + used, sizeof(job) - used);
            if (n == 0) return used == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
            if (n < 0) {
                if (errno == EINTR) continue;
                die("read planner job", errno);
            }
            used += (size_t)n;
        }
        if (job.scenario == TS_CRASH) _Exit(42);
        const uint64_t started = mono();
        if (job.scenario == TS_STALL) {
            status = sleep_until(started + TS_MS(200));
            if (status) die("planner stall", status);
        }
        if (job.scenario == TS_BURST) {
            volatile uint32_t work = job.sensor.seq;
            do {
                for (unsigned i = 0; i < 1024; ++i) work = work * 1664525u + 1013904223u;
            } while (mono() - started < TS_MS(135));
        }
        const double limit = job.sensor.distance < 0.9 ? 0.32 : 0.72;
        TsPlan plan = {.source_seq = job.sensor.seq, .epoch = job.epoch,
                       .captured = job.sensor.captured, .started = started, .finished = mono(),
                       .velocity = job.direction * limit,
                       .confidence = job.scenario == TS_LOW_CONFIDENCE ? 0.28 : 0.94};
        ssize_t n;
        do { n = write(results, &plan, sizeof(plan)); } while (n < 0 && errno == EINTR);
        if (n < 0 && errno == EPIPE) return EXIT_SUCCESS;
        if (n != (ssize_t)sizeof(plan)) die("write planner result", n < 0 ? errno : EIO);
    }
}

typedef struct { int jobs, results; size_t used; TsPlan plan; } PlannerLink;

static pid_t start_planner(char *path, PlannerLink *link) {
    int jobs[2], results[2];
    if (pipe(jobs) == -1 || pipe(results) == -1) die("planner pipes", errno);
    if (fpathconf(jobs[1], _PC_PIPE_BUF) < (long)sizeof(TsJob) ||
        fpathconf(results[1], _PC_PIPE_BUF) < (long)sizeof(TsPlan)) die("planner pipe size", EIO);
    if (fcntl(jobs[1], F_SETFL, O_NONBLOCK) == -1 || fcntl(results[0], F_SETFL, O_NONBLOCK) == -1)
        die("broker nonblocking pipes", errno);
    char reader[24], writer[24];
    int nr = snprintf(reader, sizeof(reader), "%d", jobs[0]);
    int nw = snprintf(writer, sizeof(writer), "%d", results[1]);
    if (nr < 0 || (size_t)nr >= sizeof(reader) || nw < 0 || (size_t)nw >= sizeof(writer))
        die("planner descriptors", EOVERFLOW);
    char *args[] = {path, "--planner-fds", reader, writer, NULL};
    pid_t pid;
    posix_spawn_file_actions_t actions;
    int status = posix_spawn_file_actions_init(&actions);
    if (!status) status = posix_spawn_file_actions_addclose(&actions, jobs[1]);
    if (!status) status = posix_spawn_file_actions_addclose(&actions, results[0]);
    if (!status) status = posix_spawnp(&pid, path, &actions, NULL, args, environ);
    if (status) die("start planner process", status);
    status = posix_spawn_file_actions_destroy(&actions);
    if (status) die("posix_spawn_file_actions_destroy", status);
    if (close(jobs[0]) == -1 || close(results[1]) == -1) die("close child pipe ends", errno);
    *link = (PlannerLink){.jobs = jobs[1], .results = results[0]};
    return pid;
}

static int broker_plan(Runtime *r, PlannerLink *link) {
    if (atomic_load(&r->job_ready)) {
        ssize_t n = write(link->jobs, &r->job, sizeof(r->job));
        if (n == (ssize_t)sizeof(r->job) || (n < 0 && errno == EPIPE))
            atomic_store(&r->job_ready, false);
        else if (n >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
            return n < 0 ? errno : EIO;
    }
    if (link->used < sizeof(link->plan)) {
        ssize_t n = read(link->results, (char *)&link->plan + link->used, sizeof(link->plan) - link->used);
        if (n > 0) link->used += (size_t)n;
        else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return errno;
    }
    if (link->used == sizeof(link->plan)) {
        Message m = {.kind = IPC_PLAN, .body.plan = link->plan};
        int status = transact(r, &m, NULL);
        if (!status) link->used = 0;
        if (status && !transient_ipc(status)) return status;
    }
    return 0;
}

static bool write_hello(Runtime *r, char *hello, pid_t planner_pid, int prio_min, int prio_max) {
    struct utsname guest;
    if (uname(&guest) == -1) return false;
    long cpus = sysconf(_SC_NPROCESSORS_ONLN);
    if (cpus < 1) return false;
    int size = snprintf(hello, TS_LINE_MAX,
        "{\"v\":1,\"type\":\"hello\",\"source\":\"qnx\",\"run\":\"%llu-%d\","
        "\"os\":\"%s %s\",\"arch\":\"%s\",\"cpus\":%ld,\"seed\":%u,\"planner_pid\":%d,"
        "\"scheduling\":{\"policy\":\"SCHED_RR\",\"range\":[%d,%d],\"guardian\":%d,\"sensor\":%d,\"broker\":%d,\"planner\":%d},"
        "\"budget_us\":{\"tick\":%llu,\"sensor\":%llu,\"plan_age\":%llu,\"planner\":%llu,"
        "\"guardian\":%llu,\"heartbeat\":%llu,\"recovery\":%llu,\"ipc\":%llu},"
        "\"envelope\":{\"min_distance\":%.3f,\"max_speed\":%.3f,\"degraded_speed\":%.3f,"
        "\"acceleration\":%.3f,\"braking\":%.3f,\"confidence\":%.3f}}\n",
        (unsigned long long)r->start, (int)getpid(), guest.sysname, guest.release, guest.machine,
        cpus, r->seed, (int)planner_pid, prio_min, prio_max, GUARDIAN_PRIORITY, SENSOR_PRIORITY,
        BROKER_PRIORITY, PLANNER_PRIORITY, (unsigned long long)r->cfg.tick,
        (unsigned long long)r->cfg.sensor_age, (unsigned long long)r->cfg.plan_age,
        (unsigned long long)r->cfg.plan_compute, (unsigned long long)r->cfg.guardian,
        (unsigned long long)r->cfg.heartbeat, (unsigned long long)r->cfg.recovery,
        (unsigned long long)r->cfg.ipc, r->cfg.min_distance, r->cfg.max_speed, r->cfg.degraded_speed,
        r->cfg.acceleration, r->cfg.braking, r->cfg.confidence);
    return size > 0 && size < TS_LINE_MAX;
}

static bool report(Runtime *r, TsTransport *t) {
    for (unsigned i = 0; i < RING_SIZE; ++i) {
        unsigned tail = atomic_load(&r->tail);
        if (tail == atomic_load(&r->head)) break;
        if (t->client >= 0 && t->out_used && !atomic_load(&r->done)) break;
        TsRecord rec = r->records[tail];
        atomic_store(&r->tail, (tail + 1) % RING_SIZE);
        if (r->capture_stdout || t->client >= 0) {
            char line[TS_LINE_MAX];
            if (!ts_format_tick(line, &rec, r->start)) return false;
            if (r->capture_stdout && fputs(line, stdout) == EOF) return false;
            (void)ts_transport_queue(t, line);
        }
    }
    return true;
}

static void usage(void) {
    fputs("usage: temporalshield [--port 0..65535] [--stdout] [--ticks N] [--seed N]\n"
          "                      [--scenario NAME] [--duration-ms 250..30000]\n"
          "                      [--recovery-ms 100..5000] [--plan-budget-ms 10..90]\n", stderr);
    exit(EXIT_FAILURE);
}

static void parse_options(Runtime *r, int argc, char **argv) {
    r->port = 7760;
    r->seed = 27;
    r->cfg = ts_default_config;
    r->initial = (TsCommand){.duration_ms = 1800, .id = 1};
    for (int i = 1; i < argc; ++i) {
        const char *opt = argv[i];
        if (!strcmp(opt, "--stdout")) { r->capture_stdout = true; continue; }
        if (++i == argc) usage();
        const char *val = argv[i];
        unsigned scaled;
        if (!strcmp(opt, "--port") && ts_parse_unsigned(val, 0, 65535, &r->port)) continue;
        if (!strcmp(opt, "--ticks") && ts_parse_unsigned(val, 1, 200000, &r->ticks)) continue;
        if (!strcmp(opt, "--seed") && ts_parse_unsigned(val, 0, UINT32_MAX, &r->seed)) continue;
        if (!strcmp(opt, "--scenario") && ts_parse_scenario(val, &r->initial.scenario)) continue;
        if (!strcmp(opt, "--duration-ms") && ts_parse_unsigned(val, 250, 30000, &scaled)) {
            r->initial.duration_ms = scaled; continue;
        }
        if (!strcmp(opt, "--recovery-ms") && ts_parse_unsigned(val, 100, 5000, &scaled)) {
            r->cfg.recovery = TS_MS(scaled); continue;
        }
        if (!strcmp(opt, "--plan-budget-ms") && ts_parse_unsigned(val, 10, 90, &scaled)) {
            r->cfg.plan_compute = TS_MS(scaled); continue;
        }
        usage();
    }
    if (r->initial.scenario == TS_ESTOP || r->initial.scenario == TS_RESET) r->initial.duration_ms = 0;
}

int main(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[1], "--planner-fds")) {
        unsigned jobs, results;
        if (!ts_parse_unsigned(argv[2], 3, INT_MAX, &jobs) ||
            !ts_parse_unsigned(argv[3], 3, INT_MAX, &results) || jobs == results) usage();
        return planner_process((int)jobs, (int)results);
    }
    static Runtime r;
    parse_options(&r, argc, argv);
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR || signal(SIGINT, on_signal) == SIG_ERR ||
        signal(SIGTERM, on_signal) == SIG_ERR) die("signal setup", errno);
    int min = sched_get_priority_min(SCHED_RR), max = sched_get_priority_max(SCHED_RR);
    if (min < 0 || max < 0) die("priority range", errno);
    if (min > PLANNER_PRIORITY || max < GUARDIAN_PRIORITY) die("required SCHED_RR range", ERANGE);
    r.chid = ChannelCreate(_NTO_CHF_PRIVATE | _NTO_CHF_FIXED_PRIORITY);
    if (r.chid == -1) die("ChannelCreate", errno);
    r.coid = ConnectAttach(0, 0, r.chid, _NTO_SIDE_CHANNEL, 0);
    if (r.coid == -1) die("ConnectAttach", errno);

    PlannerLink link;
    pid_t planner = start_planner(argv[0], &link);
    TsTransport transport;
    if (!ts_transport_open(&transport, r.port)) {
        int error = errno;
        if (kill(planner, SIGKILL) == -1 && errno != ESRCH) perror("stop planner");
        die("listen on guest loopback", error);
    }
    int status = set_priority(BROKER_PRIORITY);
    if (status) die("broker priority", status);
    r.start = mono();
    char hello[TS_LINE_MAX];
    if (!write_hello(&r, hello, planner, min, max)) die("guest identity", EIO);
    if (r.capture_stdout && (setvbuf(stdout, NULL, _IOLBF, 0) != 0 || fputs(hello, stdout) == EOF))
        die("telemetry stdout", EIO);
    pthread_t guardian, sensor;
    start_thread(&guardian, GUARDIAN_PRIORITY, guardian_thread, &r);
    start_thread(&sensor, SENSOR_PRIORITY, sensor_thread, &r);

    while (!interrupted && !atomic_load(&r.stop)) {
        int child_status;
        if (planner > 0) {
            pid_t done = waitpid(planner, &child_status, WNOHANG);
            if (done == planner) {
                fprintf(stderr, "planner process exited (wait status %d)\n", child_status);
                planner = -1;
            } else if (done < 0 && errno != EINTR) { status = errno; break; }
        }
        if (planner > 0) status = broker_plan(&r, &link);
        if (status) break;
        TsCommand command;
        if (ts_transport_poll(&transport, hello, &command)) {
            Message msg = {.kind = IPC_COMMAND, .body.command = command};
            int delivery = transact(&r, &msg, NULL);
            if (delivery) fprintf(stderr, "command %u: %s\n", command.id, strerror(delivery));
        }
        if (!report(&r, &transport)) { status = EIO; break; }
        status = sleep_until(mono() + TS_MS(4));
        if (status) break;
    }

    atomic_store(&r.stop, true);
    if (!atomic_load(&r.done) && MsgSendPulse(r.coid, GUARDIAN_PRIORITY, PULSE_STOP, 0) == -1)
        perror("shutdown pulse");
    int joined = pthread_join(guardian, NULL);
    if (joined) die("join guardian", joined);
    joined = pthread_join(sensor, NULL);
    if (joined) die("join sensor", joined);
    ts_transport_close(&transport);
    if (!report(&r, &transport) && !status) status = EIO;
    if (planner > 0) {
        if (kill(planner, SIGKILL) == -1 && errno != ESRCH) perror("stop planner");
        pid_t reaped;
        do { reaped = waitpid(planner, NULL, 0); } while (reaped < 0 && errno == EINTR);
        if (reaped < 0) perror("reap planner");
    }
    if (close(link.jobs) == -1) perror("close planner jobs");
    if (close(link.results) == -1) perror("close planner results");
    if (ConnectDetach(r.coid) == -1) perror("ConnectDetach");
    if (ChannelDestroy(r.chid) == -1) perror("ChannelDestroy");
    if (!status) status = atomic_load(&r.failure);
    if (status) die("TemporalShield runtime", status);
    return EXIT_SUCCESS;
}
