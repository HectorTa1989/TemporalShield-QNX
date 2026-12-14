#include "temporalshield.h"

const TsConfig ts_default_config = {
    .tick = TS_MS(20), .sensor_age = TS_MS(65), .plan_age = TS_MS(100),
    .plan_compute = TS_MS(70), .guardian = TS_MS(12), .heartbeat = TS_MS(350),
    .recovery = TS_MS(600), .ipc = TS_MS(8), .min_distance = 0.48,
    .max_speed = 0.85, .degraded_speed = 0.22, .acceleration = 1.7,
    .braking = 2.5, .confidence = 0.65,
};

const char *const ts_scenarios[] = {
    "baseline", "stall", "burst", "freeze", "delay", "drop", "reorder",
    "noise", "low-confidence", "crash", "obstacle", "estop", "reset",
};
const char *const ts_states[] = {"NORMAL", "DEGRADED", "SAFE_STOP", "RECOVERING"};
const char *const ts_reasons[] = {
    "ACCEPTED", "STALE_SENSOR", "INVALID_SENSOR", "SENSOR_SEQUENCE", "SENSOR_QUALITY",
    "STALE_PLAN", "INVALID_PLAN", "LOW_CONFIDENCE", "OBSTACLE_ENVELOPE",
    "PLANNER_HEARTBEAT_LOST", "DEADLINE_BUDGET_EXCEEDED", "OPERATOR_ESTOP",
    "RECOVERY_DWELL", "PLAN_UNAVAILABLE",
};

static bool in_range(double value, double low, double high) {
    return value >= low && value <= high;
}

void ts_guardian_init(TsGuardian *g, const TsConfig *cfg, uint64_t now) {
    *g = (TsGuardian){.cfg = *cfg, .state = TS_SAFE_STOP, .boot = now, .epoch = 1};
}

void ts_guardian_epoch(TsGuardian *g) {
    ++g->epoch;
    g->healthy_since = 0;
}

void ts_guardian_sensor(TsGuardian *g, TsSensor s, uint64_t now) {
    if (s.seq != 0 && s.seq == g->observed_seq && s.seq == g->sensor.seq &&
        s.captured == g->sensor.captured && s.distance == g->sensor.distance &&
        s.closing == g->sensor.closing && s.quality == g->sensor.quality &&
        s.x == g->sensor.x && s.velocity == g->sensor.velocity && s.valid) {
        return; /* A frozen frame cannot refresh its capture clock. */
    }
    uint32_t previous = g->observed_seq;
    if (s.seq > previous) g->observed_seq = s.seq;
    if (!s.valid || !s.captured || s.captured > now ||
        !in_range(s.distance, 0, 20) || !in_range(s.closing, -5, 5) ||
        !in_range(s.quality, 0, 1) || !in_range(s.x, 0, 8) ||
        !in_range(s.velocity, -g->cfg.max_speed, g->cfg.max_speed)) {
        g->sensor_fault = TS_INVALID_SENSOR;
    } else if (!s.seq || (previous && (s.seq != previous + 1 || s.captured <= g->sensor.captured))) {
        g->sensor_fault = TS_SENSOR_SEQUENCE;
    } else if (now - s.captured > g->cfg.sensor_age) {
        g->sensor_fault = TS_STALE_SENSOR;
    } else {
        g->sensor_fault = TS_ACCEPTED;
        g->sensor = s;
        g->history[s.seq % TS_SENSOR_HISTORY] = s;
        return;
    }
    g->min_plan_seq = g->observed_seq + 1;
    g->healthy_since = 0;
}

void ts_guardian_plan(TsGuardian *g, TsPlan plan, uint64_t now) {
    if (!plan.source_seq || plan.epoch > g->epoch || plan.captured > plan.started ||
        plan.started > plan.finished || plan.finished > now) return;
    g->heartbeat = now;
    if (plan.epoch != g->epoch || plan.source_seq <= g->plan.source_seq) return;
    g->plan_invalid = !in_range(plan.velocity, -g->cfg.max_speed, g->cfg.max_speed) ||
                      !in_range(plan.confidence, 0, 1);
    /* Preserve a parseable record when an invalid number cannot be serialized as JSON. */
    if (!in_range(plan.velocity, -2, 2)) plan.velocity = 0;
    if (!in_range(plan.confidence, 0, 1)) plan.confidence = 0;
    plan.received = now;
    g->plan = plan;
}

static TsReason plan_reason(const TsGuardian *g, uint64_t now, bool *miss) {
    const TsPlan *p = &g->plan;
    if (!p->source_seq || p->epoch != g->epoch) return TS_PLAN_UNAVAILABLE;
    if (now - p->captured > g->cfg.plan_age || p->finished - p->started > g->cfg.plan_compute) {
        *miss = true;
        return TS_STALE_PLAN;
    }
    const TsSensor *source = &g->history[p->source_seq % TS_SENSOR_HISTORY];
    if (source->seq != p->source_seq || source->captured != p->captured ||
        p->source_seq < g->min_plan_seq || source->quality < g->cfg.confidence ||
        g->plan_invalid) return TS_INVALID_PLAN;
    return p->confidence < g->cfg.confidence ? TS_LOW_PLAN_CONFIDENCE : TS_ACCEPTED;
}

TsDecision ts_guardian_tick(TsGuardian *g, const TsPlant *plant,
                             uint64_t now, uint64_t scheduled, uint64_t ipc_us) {
    TsDecision d = {.state = TS_SAFE_STOP};
    const double speed = plant->velocity < 0 ? -plant->velocity : plant->velocity;
    const double closing = g->sensor.closing > 0 ? g->sensor.closing : 0;
    const double horizon = (double)(g->cfg.sensor_age + g->cfg.tick) / 1000000.0;
    const double reaction_speed = speed + g->cfg.acceleration * horizon;
    d.clearance = g->sensor.distance - (reaction_speed + closing) * horizon -
                  reaction_speed * reaction_speed / (2 * g->cfg.braking) -
                  closing * reaction_speed / g->cfg.braking;

    bool plan_miss = false;
    TsReason proposed = plan_reason(g, now, &plan_miss);
    const bool late = now - scheduled > g->cfg.guardian || ipc_us > g->cfg.ipc;
    const bool stale_sensor = !g->sensor.captured || now - g->sensor.captured > g->cfg.sensor_age;
    d.budget_missed = late || plan_miss || (stale_sensor && g->sensor.captured) ||
                      g->sensor_fault == TS_STALE_SENSOR;
    if (proposed == TS_STALE_PLAN && g->plan.source_seq != g->counted_stale) {
        g->counted_stale = g->plan.source_seq;
        d.stale_rejected = true;
    }

    if (g->estop) d.reason = TS_OPERATOR_ESTOP;
    else if (late) d.reason = TS_DEADLINE_BUDGET_EXCEEDED;
    else if (g->sensor_fault == TS_INVALID_SENSOR) d.reason = TS_INVALID_SENSOR;
    else if (stale_sensor || g->sensor_fault == TS_STALE_SENSOR) d.reason = TS_STALE_SENSOR;
    else if (g->sensor_fault == TS_SENSOR_SEQUENCE) d.reason = TS_SENSOR_SEQUENCE;
    else if (d.clearance < g->cfg.min_distance) d.reason = TS_OBSTACLE_ENVELOPE;
    else if (now - (g->heartbeat ? g->heartbeat : g->boot) > g->cfg.heartbeat)
        d.reason = TS_PLANNER_HEARTBEAT_LOST;
    else if (g->sensor.quality < g->cfg.confidence || proposed != TS_ACCEPTED) {
        if (g->state == TS_NORMAL || g->state == TS_DEGRADED) d.state = TS_DEGRADED;
        d.reason = g->sensor.quality < g->cfg.confidence ? TS_SENSOR_QUALITY : proposed;
    } else {
        if (!g->healthy_since) g->healthy_since = now;
        if (g->state == TS_NORMAL || now - g->healthy_since >= g->cfg.recovery) {
            d.state = TS_NORMAL;
            d.reason = TS_ACCEPTED;
            d.accepted = true;
            d.target = g->plan.velocity;
        } else {
            d.state = TS_RECOVERING;
            d.reason = TS_RECOVERY_DWELL;
        }
    }
    if (d.state == TS_DEGRADED) d.target = plant->direction * g->cfg.degraded_speed;
    if (d.state == TS_SAFE_STOP || d.state == TS_DEGRADED) g->healthy_since = 0;
    d.transitioned = g->state != d.state;
    g->state = d.state;
    return d;
}

void ts_guardian_watchdog(TsGuardian *g, TsDecision *d) {
    d->transitioned = d->transitioned || g->state != TS_SAFE_STOP;
    g->state = d->state = TS_SAFE_STOP;
    if (!g->estop) d->reason = TS_DEADLINE_BUDGET_EXCEEDED;
    g->healthy_since = 0;
    d->accepted = false;
    d->target = 0;
    d->budget_missed = true;
}

void ts_plant_tick(TsPlant *plant, const TsConfig *cfg, const TsDecision *d) {
    const double dt = (double)cfg->tick / 1000000.0;
    /* Finish braking before applying the acceleration limit in the opposite direction. */
    const double target = d->target * plant->velocity < 0 ? 0 : d->target;
    const double delta = target - plant->velocity;
    const bool braking = plant->velocity * delta < 0;
    const double limit = dt * (braking ? cfg->braking : cfg->acceleration);
    plant->velocity += delta > limit ? limit : (delta < -limit ? -limit : delta);
    plant->x += plant->velocity * dt;
    if (plant->x <= 1.0) plant->direction = 1;
    if (plant->x >= 5.8) plant->direction = -1;
}
