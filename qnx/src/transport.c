#include "runtime.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

bool ts_parse_unsigned(const char *s, unsigned low, unsigned high, unsigned *result) {
    unsigned value = 0;
    if (!*s) return false;
    for (; *s; ++s) {
        if (*s < '0' || *s > '9') return false;
        unsigned digit = (unsigned)(*s - '0');
        if (digit > high || value > (high - digit) / 10) return false;
        value = 10 * value + digit;
    }
    if (value < low) return false;
    *result = value;
    return true;
}

bool ts_parse_scenario(const char *name, TsScenario *scenario) {
    for (unsigned i = 0; i < TS_SCENARIO_COUNT; ++i) {
        if (strcmp(name, ts_scenarios[i]) == 0) {
            *scenario = (TsScenario)i;
            return true;
        }
    }
    return false;
}

static void close_fd(int *fd) {
    if (*fd >= 0 && close(*fd) == -1) perror("close telemetry socket");
    *fd = -1;
}

static void disconnect(TsTransport *t) {
    close_fd(&t->client);
    t->in_used = t->out_used = t->out_offset = 0;
}

bool ts_transport_open(TsTransport *t, unsigned port) {
    *t = (TsTransport){.listener = -1, .client = -1};
    if (!port) return true;
    t->listener = socket(AF_INET, SOCK_STREAM, 0);
    if (t->listener == -1) return false;
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((uint16_t)port);
    int reuse = 1;
    if (fcntl(t->listener, F_SETFL, O_NONBLOCK) == -1 ||
        setsockopt(t->listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) == -1 ||
        bind(t->listener, (struct sockaddr *)&addr, sizeof(addr)) == -1 ||
        listen(t->listener, 2) == -1) return false;
    return true;
}

bool ts_transport_queue(TsTransport *t, const char *line) {
    if (t->client < 0 || t->out_used) return false;
    size_t length = strlen(line);
    if (length >= sizeof(t->out)) return false;
    memcpy(t->out, line, length);
    t->out_used = (unsigned)length;
    return true;
}

static bool command_line(char *line, TsCommand *cmd) {
    if (strncmp(line, "TS1 ", 4)) return false;
    char *id = line + 4;
    char *scenario = strchr(id, ' ');
    if (!scenario) return false;
    *scenario++ = '\0';
    char *duration = strchr(scenario, ' ');
    if (!duration) return false;
    *duration++ = '\0';
    unsigned serial, ms;
    if (!ts_parse_unsigned(id, 1, UINT32_MAX, &serial) ||
        !ts_parse_scenario(scenario, &cmd->scenario) ||
        !ts_parse_unsigned(duration, 0, 30000, &ms)) return false;
    bool untimed = cmd->scenario == TS_BASELINE || cmd->scenario == TS_ESTOP ||
                   cmd->scenario == TS_RESET;
    if (untimed ? ms != 0 : ms < 250) return false;
    cmd->id = serial;
    cmd->duration_ms = ms;
    return true;
}

bool ts_transport_poll(TsTransport *t, const char *hello, TsCommand *cmd) {
    if (t->listener < 0) return false;
    if (t->client < 0) {
        t->client = accept(t->listener, NULL, NULL);
        if (t->client < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) perror("accept");
            return false;
        }
        if (fcntl(t->client, F_SETFL, O_NONBLOCK) == -1) {
            perror("nonblocking client");
            disconnect(t);
            return false;
        }
        (void)ts_transport_queue(t, hello);
    }
    if (t->out_used) {
        ssize_t n = send(t->client, t->out + t->out_offset, t->out_used - t->out_offset, 0);
        if (n > 0) {
            t->out_offset += (unsigned)n;
            if (t->out_offset == t->out_used) t->out_offset = t->out_used = 0;
        } else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            disconnect(t);
            return false;
        }
    }
    /* Limit work per poll and leave subsequent commands in the socket buffer. */
    for (unsigned i = 0; i < sizeof(t->in); ++i) {
        char c;
        ssize_t n = recv(t->client, &c, 1, 0);
        if (n <= 0) {
            if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
                disconnect(t);
            break;
        }
        if (c == '\n') {
            t->in[t->in_used] = '\0';
            t->in_used = 0;
            if (command_line(t->in, cmd)) return true;
            disconnect(t);
            break;
        }
        if (c < ' ' || c > '~' || t->in_used == sizeof(t->in) - 1) {
            disconnect(t);
            break;
        }
        t->in[t->in_used++] = c;
    }
    return false;
}

void ts_transport_close(TsTransport *t) {
    disconnect(t);
    close_fd(&t->listener);
}

static unsigned long long relative(uint64_t value, uint64_t start) {
    return value >= start ? value - start : 0;
}

bool ts_format_tick(char *line, const TsRecord *r, uint64_t start) {
    const TsSensor *s = &r->sensor;
    const TsPlan *p = &r->plan;
    const TsDecision *d = &r->decision;
    int n = snprintf(line, TS_LINE_MAX,
        "{\"v\":1,\"type\":\"tick\",\"seq\":%llu,\"scenario\":\"%s\",\"ack\":%u,"
        "\"state\":\"%s\",\"reason\":\"%s\",\"accepted\":%s,\"transition\":%s,"
        "\"t\":[%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu],\"ipc_us\":%llu,\"jitter_us\":%llu,"
        "\"sensor\":[%u,%u,%.3f,%.3f,%.3f,%.4f,%.4f],\"plan\":[%u,%.3f,%.3f],"
        "\"plant\":[%.4f,%.4f,%.4f,%d,%.4f],\"counts\":[%llu,%llu,%llu,%llu]}\n",
        (unsigned long long)r->seq, ts_scenarios[r->scenario], r->command_id,
        ts_states[d->state], ts_reasons[d->reason], d->accepted ? "true" : "false",
        d->transitioned ? "true" : "false", relative(s->captured, start),
        relative(p->started, start), relative(p->finished, start), relative(p->received, start),
        relative(r->tick, start), relative(r->decided, start), relative(r->actuator, start),
        relative(p->captured, start),
        (unsigned long long)r->ipc, (unsigned long long)r->jitter, s->seq, r->sensor_observed,
        s->distance, s->closing, s->quality, s->x, s->velocity, p->source_seq, p->velocity, p->confidence,
        r->plant.x, r->plant.velocity, d->target, r->plant.direction, d->clearance,
        (unsigned long long)r->missed, (unsigned long long)r->stale,
        (unsigned long long)r->transitions, (unsigned long long)r->dropped);
    return n > 0 && n < TS_LINE_MAX;
}
