#ifndef TEMPORALSHIELD_RUNTIME_H
#define TEMPORALSHIELD_RUNTIME_H

#include "temporalshield.h"

#define TS_LINE_MAX 2048

typedef struct { TsScenario scenario; uint32_t duration_ms, id; } TsCommand;
typedef struct {
    TsScenario scenario;
    uint64_t scenario_start;
    double x, velocity;
} TsSensorReply;

typedef struct {
    TsSensor sensor;
    TsPlan plan;
    TsDecision decision;
    TsPlant plant;
    TsScenario scenario;
    uint64_t seq, tick, decided, actuator, ipc, jitter, dropped, missed, stale, transitions;
    uint32_t command_id, sensor_observed;
} TsRecord;

typedef struct {
    int listener, client;
    char in[96], out[TS_LINE_MAX];
    unsigned in_used, out_used, out_offset;
} TsTransport;

bool ts_transport_open(TsTransport *transport, unsigned port);
bool ts_transport_poll(TsTransport *transport, const char *hello, TsCommand *command);
bool ts_transport_queue(TsTransport *transport, const char *line);
void ts_transport_close(TsTransport *transport);
bool ts_parse_unsigned(const char *string, unsigned low, unsigned high, unsigned *result);
bool ts_parse_scenario(const char *name, TsScenario *scenario);
bool ts_format_tick(char *line, const TsRecord *r, uint64_t start);

#endif
