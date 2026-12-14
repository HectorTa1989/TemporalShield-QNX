#ifndef TEMPORALSHIELD_H
#define TEMPORALSHIELD_H

#include <stdbool.h>
#include <stdint.h>

#define TS_MS(value) (UINT64_C(1000) * (value))

typedef enum {
    TS_BASELINE, TS_STALL, TS_BURST, TS_FREEZE, TS_DELAY, TS_DROP,
    TS_REORDER, TS_NOISE, TS_LOW_CONFIDENCE, TS_CRASH, TS_OBSTACLE,
    TS_ESTOP, TS_RESET, TS_SCENARIO_COUNT
} TsScenario;

typedef enum { TS_NORMAL, TS_DEGRADED, TS_SAFE_STOP, TS_RECOVERING } TsState;

typedef enum {
    TS_ACCEPTED, TS_STALE_SENSOR, TS_INVALID_SENSOR, TS_SENSOR_SEQUENCE,
    TS_SENSOR_QUALITY, TS_STALE_PLAN, TS_INVALID_PLAN, TS_LOW_PLAN_CONFIDENCE,
    TS_OBSTACLE_ENVELOPE, TS_PLANNER_HEARTBEAT_LOST, TS_DEADLINE_BUDGET_EXCEEDED,
    TS_OPERATOR_ESTOP, TS_RECOVERY_DWELL, TS_PLAN_UNAVAILABLE
} TsReason;

typedef struct {
    uint64_t tick, sensor_age, plan_age, plan_compute, guardian, heartbeat, recovery, ipc;
    double min_distance, max_speed, degraded_speed, acceleration, braking, confidence;
} TsConfig;

typedef struct {
    uint32_t seq;
    uint64_t captured;
    double distance, closing, quality, x, velocity;
    bool valid;
} TsSensor;

typedef struct {
    TsSensor sensor;
    uint32_t epoch;
    TsScenario scenario;
    int direction;
} TsJob;

typedef struct {
    uint32_t source_seq, epoch;
    uint64_t captured, started, finished, received;
    double velocity, confidence;
} TsPlan;

typedef struct {
    TsState state;
    TsReason reason;
    bool accepted, transitioned, budget_missed, stale_rejected;
    double target, clearance;
} TsDecision;

typedef struct { double x, velocity; int direction; } TsPlant;

#define TS_SENSOR_HISTORY 32
typedef struct {
    TsConfig cfg;
    TsSensor sensor;
    TsSensor history[TS_SENSOR_HISTORY];
    TsPlan plan;
    TsState state;
    uint64_t boot, heartbeat, healthy_since;
    uint32_t observed_seq, min_plan_seq, epoch, counted_stale;
    TsReason sensor_fault;
    bool estop, plan_invalid;
} TsGuardian;

extern const TsConfig ts_default_config;
extern const char *const ts_scenarios[TS_SCENARIO_COUNT];
extern const char *const ts_states[];
extern const char *const ts_reasons[];

void ts_guardian_init(TsGuardian *guardian, const TsConfig *cfg, uint64_t now);
void ts_guardian_sensor(TsGuardian *guardian, TsSensor sensor, uint64_t now);
void ts_guardian_plan(TsGuardian *guardian, TsPlan plan, uint64_t now);
void ts_guardian_epoch(TsGuardian *guardian);
TsDecision ts_guardian_tick(TsGuardian *guardian, const TsPlant *plant,
                             uint64_t now, uint64_t scheduled, uint64_t ipc_us);
void ts_guardian_watchdog(TsGuardian *guardian, TsDecision *decision);
void ts_plant_tick(TsPlant *plant, const TsConfig *cfg, const TsDecision *decision);

#endif
