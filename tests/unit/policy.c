#include "temporalshield.h"

/* Return the failing source line for both native C and the WebAssembly test runner. */
#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

static const uint64_t START = TS_MS(1000);

static TsSensor frame(uint32_t seq, uint64_t now) {
    return (TsSensor){.seq = seq, .captured = now - TS_MS(4), .distance = 1.75,
                      .quality = 1.0, .x = 2.0, .valid = true};
}

static TsPlan proposal(const TsGuardian *g, TsSensor sensor) {
    return (TsPlan){.source_seq = sensor.seq, .epoch = g->epoch, .captured = sensor.captured,
                    .started = sensor.captured + TS_MS(1), .finished = sensor.captured + TS_MS(2),
                    .velocity = 0.72, .confidence = 0.94};
}

static TsDecision healthy(TsGuardian *g, TsPlant *plant, uint32_t seq, uint64_t now) {
    TsSensor s = frame(seq, now);
    ts_guardian_sensor(g, s, now);
    ts_guardian_plan(g, proposal(g, s), now);
    return ts_guardian_tick(g, plant, now, now, 25);
}

static uint64_t enter_normal(TsGuardian *g, TsPlant *plant) {
    ts_guardian_init(g, &ts_default_config, START);
    for (uint32_t seq = 1; seq <= 31; ++seq) {
        TsDecision d = healthy(g, plant, seq, START + seq * TS_MS(20));
        ts_plant_tick(plant, &g->cfg, &d);
    }
    return START + TS_MS(640);
}

int test_startup_and_estop(void) {
    TsGuardian g;
    TsPlant plant = {2.0, 0, 1};
    ts_guardian_init(&g, &ts_default_config, START);
    TsDecision result = ts_guardian_tick(&g, &plant, START, START, 0);
    CHECK(result.state == TS_SAFE_STOP && result.reason == TS_STALE_SENSOR);
    result = healthy(&g, &plant, 1, START + TS_MS(20));
    CHECK(result.state == TS_RECOVERING && result.target == 0 && result.transitioned);
    for (uint32_t seq = 2; seq < 31; ++seq) {
        result = healthy(&g, &plant, seq, START + seq * TS_MS(20));
        CHECK(result.state == TS_RECOVERING && !result.accepted);
    }
    result = healthy(&g, &plant, 31, START + TS_MS(620));
    CHECK(result.state == TS_NORMAL && result.target == 0.72 && result.accepted);
    g.estop = true;
    result = healthy(&g, &plant, 32, START + TS_MS(640));
    CHECK(result.state == TS_SAFE_STOP && result.reason == TS_OPERATOR_ESTOP && result.target == 0);
    g.estop = false;
    ts_guardian_epoch(&g);
    result = healthy(&g, &plant, 33, START + TS_MS(660));
    CHECK(result.state == TS_RECOVERING && result.target == 0);
    return 0;
}

int test_planner_stall(void) {
    TsGuardian g;
    TsPlant plant = {2.0, 0.7, 1};
    uint64_t now = enter_normal(&g, &plant) + TS_MS(200);
    TsSensor source = g.sensor;
    TsPlan stalled = proposal(&g, source);
    stalled.finished = stalled.started + TS_MS(200);
    /* Give the late proposal an otherwise valid history identity. */
    ++stalled.source_seq;
    stalled.captured += TS_MS(20);
    stalled.started += TS_MS(20);
    stalled.finished += TS_MS(20);
    ts_guardian_sensor(&g, frame(32, source.captured + TS_MS(24)), now - TS_MS(200));
    ts_guardian_sensor(&g, frame(33, now), now);
    ts_guardian_plan(&g, stalled, now);
    TsDecision d = ts_guardian_tick(&g, &plant, now, now, 0);
    CHECK(d.state == TS_DEGRADED && d.reason == TS_STALE_PLAN && !d.accepted);
    CHECK(d.budget_missed && d.stale_rejected && d.target == g.cfg.degraded_speed);
    d = ts_guardian_tick(&g, &plant, now + 1, now + 1, 0);
    CHECK(!d.stale_rejected);
    return 0;
}

int test_sensor_faults(void) {
    TsGuardian g;
    TsPlant plant = {2.0, 0.7, 1};
    uint64_t now = enter_normal(&g, &plant);
    TsSensor frozen = g.sensor;
    now += TS_MS(60);
    ts_guardian_sensor(&g, frozen, now);
    TsDecision d = ts_guardian_tick(&g, &plant, now, now, 0);
    CHECK(g.sensor.captured == frozen.captured && d.state == TS_SAFE_STOP && d.reason == TS_STALE_SENSOR);

    now = enter_normal(&g, &plant);
    TsSensor jumped = frame(33, now);
    ts_guardian_sensor(&g, jumped, now);
    d = ts_guardian_tick(&g, &plant, now, now, 0);
    CHECK(d.reason == TS_SENSOR_SEQUENCE && d.target == 0 && g.sensor.seq == 31);
    const uint64_t next = now + TS_MS(20);
    ts_guardian_sensor(&g, frame(34, next), next);
    ts_guardian_plan(&g, proposal(&g, jumped), next);
    d = ts_guardian_tick(&g, &plant, next, next, 0);
    CHECK(d.reason == TS_INVALID_PLAN && !d.accepted);
    ts_guardian_sensor(&g, frame(32, next), next);
    d = ts_guardian_tick(&g, &plant, next, next, 0);
    CHECK(d.reason == TS_SENSOR_SEQUENCE && g.observed_seq == 34);
    return 0;
}

int test_envelope_and_watchdog(void) {
    TsGuardian g;
    TsPlant plant = {2.0, 0.72, 1};
    uint64_t now = enter_normal(&g, &plant);
    plant.velocity = 0.72;
    TsSensor approaching = frame(32, now);
    approaching.distance = 0.79;
    approaching.closing = 1.3;
    ts_guardian_sensor(&g, approaching, now);
    TsDecision d = ts_guardian_tick(&g, &plant, now, now, 0);
    CHECK(approaching.distance > g.cfg.min_distance && d.clearance < g.cfg.min_distance);
    CHECK(d.state == TS_SAFE_STOP && d.reason == TS_OBSTACLE_ENVELOPE && d.target == 0);
    ts_plant_tick(&plant, &g.cfg, &d);
    CHECK(plant.velocity > 0.66 && plant.velocity < 0.68);
    for (unsigned i = 0; i < 20; ++i) ts_plant_tick(&plant, &g.cfg, &d);
    CHECK(plant.velocity == 0);
    plant.velocity = 0.01;
    TsDecision reverse = {.target = -0.72};
    ts_plant_tick(&plant, &g.cfg, &reverse);
    CHECK(plant.velocity == 0);
    ts_plant_tick(&plant, &g.cfg, &reverse);
    CHECK(plant.velocity < -0.03 && plant.velocity > -0.035);
    now = enter_normal(&g, &plant);
    d = healthy(&g, &plant, 32, now);
    ts_guardian_watchdog(&g, &d);
    CHECK(d.state == TS_SAFE_STOP && d.reason == TS_DEADLINE_BUDGET_EXCEEDED && !d.accepted);
    d = ts_guardian_tick(&g, &plant, now, now, g.cfg.ipc + 1);
    CHECK(d.state == TS_SAFE_STOP && d.budget_missed);
    return 0;
}

int test_confidence_and_heartbeat(void) {
    TsGuardian g;
    TsPlant plant = {2.0, 0.72, 1};
    uint64_t now = enter_normal(&g, &plant);
    TsSensor s = frame(32, now);
    ts_guardian_sensor(&g, s, now);
    TsPlan plan = proposal(&g, s);
    plan.confidence = 0.28;
    ts_guardian_plan(&g, plan, now);
    TsDecision d = ts_guardian_tick(&g, &plant, now, now, 0);
    CHECK(d.state == TS_DEGRADED && d.reason == TS_LOW_PLAN_CONFIDENCE && !d.accepted);
    now += TS_MS(370);
    ts_guardian_sensor(&g, frame(33, now), now);
    d = ts_guardian_tick(&g, &plant, now, now, 0);
    CHECK(d.state == TS_SAFE_STOP && d.reason == TS_PLANNER_HEARTBEAT_LOST);
    return 0;
}

#ifndef __wasm__
#include <stdio.h>

int main(void) {
    int (*const tests[])(void) = {test_startup_and_estop, test_planner_stall, test_sensor_faults,
                                test_envelope_and_watchdog, test_confidence_and_heartbeat};
    for (unsigned i = 0; i < sizeof(tests) / sizeof(*tests); ++i) {
        int line = tests[i]();
        if (line) { fprintf(stderr, "Policy assertion failed at line %d\n", line); return 1; }
    }
    puts("5 policy cases passed");
    return 0;
}
#else
#include <stddef.h>

/* Freestanding compiler memory operations for the policy-only WASM test. */
void *memcpy(void *destination, const void *source, size_t count) {
    unsigned char *out = destination;
    const unsigned char *in = source;
    for (size_t i = 0; i < count; ++i) out[i] = in[i];
    return destination;
}

void *memset(void *destination, int value, size_t count) {
    unsigned char *out = destination;
    for (size_t i = 0; i < count; ++i) out[i] = (unsigned char)value;
    return destination;
}
#endif
