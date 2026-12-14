"use strict";

const byId = (id) => document.getElementById(id);
const show = (id, value) => { byId(id).textContent = value; };
const ms = (us) => us == null ? "—" : `${(us / 1000).toFixed(2)} ms`;
const stamp = (us) => `${(us / 1e6).toFixed(3)} s`;
const speed = (value) => `${value.toFixed(2)} m/s`;
const reasonLabel = {
  ACCEPTED: "Plan accepted",
  STALE_SENSOR: "Sensor frame expired",
  INVALID_SENSOR: "Sensor frame invalid",
  SENSOR_SEQUENCE: "Sensor sequence rejected",
  SENSOR_QUALITY: "Sensor quality below floor",
  STALE_PLAN: "Planner proposal expired",
  INVALID_PLAN: "Planner proposal invalid",
  LOW_CONFIDENCE: "Planner confidence below floor",
  OBSTACLE_ENVELOPE: "Obstacle crossed the stopping envelope",
  PLANNER_HEARTBEAT_LOST: "Planner heartbeat lost",
  DEADLINE_BUDGET_EXCEEDED: "Safety timing budget exceeded",
  OPERATOR_ESTOP: "Operator E-stop latched",
  RECOVERY_DWELL: "Verifying fresh inputs",
  PLAN_UNAVAILABLE: "Waiting for a current proposal",
};
const colors = { NORMAL: "#79dfb7", DEGRADED: "#f0ba71", SAFE_STOP: "#ff8e8a", RECOVERING: "#8dbbea" };
const scenarioLabel = {
  baseline: "Baseline", stall: "Planner stall", burst: "CPU burst", freeze: "Sensor freeze",
  delay: "Delayed frame", drop: "Drop frames", reorder: "Reorder frames", noise: "Sensor noise",
  "low-confidence": "Low confidence", crash: "Planner failure", obstacle: "Obstacle approach",
  estop: "Emergency stop",
};

const canvas = byId("workcell");
const ctx = canvas.getContext("2d");
const axis = (x) => 100 + x * 115;
let current = null;
let renderedX = null;
let receipt = null;
let posting = false;
let lastEventSequence = null;

function rect(context, x, y, width, height, radius, fill, stroke) {
  context.beginPath();
  context.roundRect(x, y, width, height, radius);
  if (fill) { context.fillStyle = fill; context.fill(); }
  if (stroke) { context.strokeStyle = stroke; context.stroke(); }
}

function line(context, x1, y1, x2, y2, color, weight = 1) {
  context.beginPath();
  context.moveTo(x1, y1);
  context.lineTo(x2, y2);
  context.strokeStyle = color;
  context.lineWidth = weight;
  context.stroke();
}

function dot(x, y, radius, fill, stroke) {
  ctx.beginPath();
  ctx.arc(x, y, radius, 0, 2 * Math.PI);
  ctx.fillStyle = fill;
  ctx.fill();
  if (stroke) { ctx.strokeStyle = stroke; ctx.lineWidth = 1.5; ctx.stroke(); }
}

function label(text, x, y, color = "#849396", size = 13, align = "left") {
  ctx.font = `${size}px Consolas, monospace`;
  ctx.fillStyle = color;
  ctx.textAlign = align;
  ctx.fillText(text, x, y);
}

function workcell() {
  ctx.fillStyle = "#111617";
  ctx.fillRect(0, 0, 960, 420);
  ctx.lineWidth = 1;
  for (let x = 16; x < 960; x += 24) line(ctx, x, 12, x, 405, "#1b2324");
  for (let y = 12; y < 420; y += 24) line(ctx, 16, y, 944, y, "#1b2324");
  rect(ctx, 37, 40, 886, 323, 9, "#191f20", "#354142");
  label("TRANSFER CELL", 58, 66, "#a6b2b1", 14);
  label("TOP VIEW", 902, 66, "#a6b2b1", 12, "right");

  rect(ctx, 69, 104, 822, 102, 9, "#232c2d", "#475354");
  rect(ctx, 82, 116, 796, 77, 5, "#171d1e", "#374143");
  for (let x = 93; x < 876; x += 24) {
    line(ctx, x, 123, x, 187, "#30393b", 2);
    dot(x, 111, 2, "#647274");
    dot(x, 199, 2, "#647274");
  }
  label("CONVEYOR", 58, 94);
  label("ROBOT RAIL", 58, 240);
  rect(ctx, 93, 271, 713, 28, 5, "#273033", "#445154");
  line(ctx, 102, 280, 797, 280, "#556463", 2);
  line(ctx, 102, 291, 797, 291, "#556463", 2);
  for (let n = 0; n < 7; n++) {
    const x = axis(n);
    line(ctx, x, 310, x, 318, "#4d5b5d");
    label(`${n} m`, x, 337, "#879697", 12, "center");
  }
  if (!current?.latest) {
    rect(ctx, 316, 165, 328, 55, 6, "#171e1f", "#485556");
    label("Awaiting guest telemetry", 480, 198, "#c5cfce", 17, "center");
    return;
  }

  const { latest: r, guest, connected } = current;
  if (renderedX == null || matchMedia("(prefers-reduced-motion: reduce)").matches) renderedX = r.plant[0];
  renderedX += (r.plant[0] - renderedX) * .2;
  const x = axis(renderedX);
  const direction = r.plant[3];
  const stateColor = connected ? colors[r.state] : "#849396";
  const edgeDistance = r.sensor[2] - r.plant[4] + guest.envelope.min_distance;
  const edge = Math.max(69, Math.min(887, x + direction * edgeDistance * 115));
  const obstacle = Math.max(91, Math.min(864, x + direction * r.sensor[2] * 115));

  if (r.sensor[0]) {
    ctx.setLineDash([7, 5]);
    ctx.lineWidth = 1.5;
    rect(ctx, Math.min(x, edge) - 10, 118, Math.abs(edge - x) + 20, 202, 7, `${stateColor}16`, stateColor);
    ctx.setLineDash([]);
    rect(ctx, obstacle - 24, 133, 48, 45, 4, "#5b4128", "#e3ab69");
    rect(ctx, obstacle - 18, 139, 36, 32, 2, "#745333", "#9f784d");
    line(ctx, obstacle, 139, obstacle, 171, "#d09c61");
    label("TRACKED OBJECT", obstacle, 221, "#e0ad72", 11, "center");
  }

  const elbow = x + direction * 25;
  const tool = x + direction * 10;
  rect(ctx, x - 34, 259, 68, 51, 9, "#293e3c", stateColor);
  line(ctx, x, 282, elbow, 223, "#101415", 22);
  line(ctx, x, 282, elbow, 223, "#4e7971", 14);
  line(ctx, elbow, 223, tool, 172, "#101415", 17);
  line(ctx, elbow, 223, tool, 172, "#628e84", 10);
  dot(x, 282, 15, "#1d2e2c", stateColor);
  dot(elbow, 223, 9, "#233735", stateColor);
  dot(tool, 172, 6, stateColor);
  label("ROBOT", x, 353, stateColor, 11, "center");
  const caption = connected ? `${speed(r.plant[1])}   /   TARGET ${speed(r.plant[2])}` : "LAST RECEIVED POSITION";
  label(caption, 480, 394, stateColor, 15, "center");
}

function animate() {
  workcell();
  requestAnimationFrame(animate);
}

function drawSpeed(history, maximum = .85) {
  const plot = byId("speed");
  const chart = plot.getContext("2d");
  chart.clearRect(0, 0, plot.width, plot.height);
  const y = (v) => 70 - Math.min(1, Math.abs(v) / maximum) * 54;
  for (const pct of [0, .5, 1]) line(chart, 8, y(pct * maximum), 638, y(pct * maximum), "#324042");
  if (history.length < 2) return;
  const start = history[0][0];
  const span = history.at(-1)[0] - start;
  if (span <= 0) return;
  const x = (us) => 8 + (us - start) / span * 630;
  history.slice(1).forEach(([us, measured, target, state], index) => {
    const prev = history[index];
    chart.fillStyle = `${colors[state]}16`;
    chart.fillRect(x(prev[0]), 12, x(us) - x(prev[0]), 58);
    line(chart, x(prev[0]), y(prev[2]), x(us), y(target), "#8c9d9e", 1);
    line(chart, x(prev[0]), y(prev[1]), x(us), y(measured), colors[state], 2);
  });
}

function budget(id, prefix, actual, limit) {
  const node = byId(id);
  node.textContent = `${prefix} ${ms(actual)} / ${ms(limit)}`;
  node.classList.toggle("over-budget", actual !== null && actual > limit);
}

function renderEvents(events, run) {
  if (!events.length) return;
  const eventKey = `${run}/${events.at(-1).seq}`;
  if (eventKey === lastEventSequence) return;
  lastEventSequence = eventKey;
  byId("events").replaceChildren(...events.slice().reverse().map((event) => {
    const row = document.createElement("li");
    const time = document.createElement("time");
    time.textContent = stamp(event.t[4]);
    const body = document.createElement("div");
    const name = document.createElement("strong");
    name.textContent = `${event.state} · ${reasonLabel[event.reason]}`;
    name.className = event.state;
    const detail = document.createElement("p");
    const evidence = {
      STALE_SENSOR: `frame age ${ms(event.t[4] - event.t[0])}`,
      STALE_PLAN: `compute ${ms(event.t[2] - event.t[1])}, proposal age ${ms(event.t[4] - event.t[7])}`,
      SENSOR_SEQUENCE: `accepted frame #${event.sensor[0]}, observed #${event.sensor[1]}`,
      OBSTACLE_ENVELOPE: `projected clearance ${event.plant[4].toFixed(2)} m`,
      LOW_CONFIDENCE: `confidence ${event.plan[2].toFixed(2)}`,
      DEADLINE_BUDGET_EXCEEDED: `IPC ${ms(event.ipc_us)}, release jitter ${ms(event.jitter_us)}`,
    }[event.reason] ?? scenarioLabel[event.scenario];
    detail.textContent = `${evidence} · actuator target ${speed(event.plant[2])}`;
    body.append(name, detail);
    row.append(time, body);
    return row;
  }));
}

function renderControls(connected, latest) {
  document.querySelectorAll("[data-scenario]").forEach((button) => {
    button.disabled = !connected || ((posting || receipt !== null) && button.dataset.scenario !== "estop");
    button.classList.toggle("selected", latest?.scenario === button.dataset.scenario);
  });
}

function render(data) {
  if (current?.guest?.run !== data.guest?.run) renderedX = null;
  current = data;
  const { connected, guest, latest: r, environment } = data;
  byId("connection").classList.toggle("live", connected);
  const runtime = guest && connected ? `${guest.os}${environment.qemu_version ? " / QEMU" : " guest"}` : "Guest offline";
  show("runtime", runtime);
  byId("connection").title = connected ? runtime : data.connection;
  show("run", guest ? `Run ${guest.run}   ·   ${guest.arch}   ·   ${guest.cpus} vCPU   ·   Seed ${guest.seed}` :
    "Connect a QNX 8.0 guest to start a run.");
  const mode = connected && r ? r.state : "OFFLINE";
  show("mode-text", mode);
  byId("mode").className = `mode ${mode}`;
  if (guest) show("provenance", environment.qemu_version ? "Observed in QEMU · Guest monotonic clock" : "Observed on QNX · Guest monotonic clock");
  renderControls(connected, r);
  if (!r) return;
  if (receipt && r.ack === receipt.id) {
    show("control-status", `Guest acknowledged ${receipt.label}.`);
    receipt = null;
  } else if (receipt && Date.now() > receipt.expires) {
    show("control-status", `No guest acknowledgment for ${receipt.label}.`);
    receipt = null;
  } else if (!posting && !receipt && byId("control-status").textContent.startsWith("Controls enable")) {
    show("control-status", connected ? "Timed faults return to baseline automatically." : data.connection);
  }
  renderControls(connected, r);
  const stats = data.stats_us.end_to_end;
  show("samples", stats.n.toLocaleString());
  for (const key of ["p50", "p95", "p99", "max"]) show(key, ms(stats[key]));
  ["missed", "stale", "changes"].forEach((key, index) => show(key, r.counts[index].toLocaleString()));
  show("active", scenarioLabel[r.scenario]);
  show("tick", `#${r.seq.toLocaleString()} · ${stamp(r.t[4])}`);
  show("distance", r.sensor[0] ? `Obstacle ${r.sensor[2].toFixed(2)} m · Clearance ${r.plant[4].toFixed(2)} m` : "Clearance —");
  show("motion-status", `${speed(r.plant[1])} measured`);
  const [capture, start, finish, , tick, decision, actuator, origin] = r.t;
  const b = guest.budget_us;
  show("sensor-time", r.sensor[0] ? stamp(capture) : "—");
  show("planner-time", r.plan[0] ? stamp(finish) : "—");
  show("decision-time", stamp(decision));
  show("actuator-time", stamp(actuator));
  budget("sensor-age", "Age", r.sensor[0] ? tick - capture : null, b.sensor);
  budget("planner-age", "Compute", r.plan[0] ? finish - start : null, b.planner);
  budget("decision-age", "Compute", decision - tick, b.guardian);
  budget("actuator-age", "Plan age", r.plan[0] ? actuator - origin : null, b.plan_age);
  show("sensor-seq", `Frame #${r.sensor[0]} · Quality ${r.sensor[4].toFixed(2)}`);
  show("proposal", r.plan[0] ? `Proposed ${speed(r.plan[1])} · #${r.plan[0]}` : "Pending proposal");
  show("verdict", reasonLabel[r.reason]);
  show("target", `${r.accepted ? "Accepted" : "Supervisor"} target ${speed(r.plant[2])}`);
  show("ipc", `IPC wait ${ms(r.ipc_us)} / ${ms(b.ipc)}`);
  show("jitter", `Release jitter ${ms(r.jitter_us)}`);
  show("gaps", `Receive gaps ${data.gaps} · Ring drops ${r.counts[3]}`);
  drawSpeed(data.history, guest.envelope.max_speed);
  renderEvents(data.events, guest.run);
}

async function poll() {
  try {
    const response = await fetch("/api/state", { signal: AbortSignal.timeout(2500) });
    if (!response.ok) throw new Error("Dashboard unavailable");
    render(await response.json());
  } catch {
    show("runtime", "Dashboard disconnected");
    show("mode-text", "OFFLINE");
    byId("mode").className = "mode";
    byId("connection").classList.remove("live");
    if (current) current.connected = false;
    renderControls(false);
  } finally {
    setTimeout(poll, 340);
  }
}

document.querySelectorAll("[data-scenario]").forEach((button) => {
  button.addEventListener("click", async () => {
    if (posting) return;
    const scenario = button.dataset.scenario;
    const label = button.firstChild.textContent.trim() || (scenario === "estop" ? "Emergency stop" : scenario);
    const duration = ["estop", "baseline", "reset"].includes(scenario) ? 0 : Number(byId("duration").value);
    posting = true;
    renderControls(current?.connected, current?.latest);
    show("control-status", `Sending ${label}…`);
    try {
      const response = await fetch("/api/scenario", {
        method: "POST", headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ scenario, duration_ms: duration }), signal: AbortSignal.timeout(2000),
      });
      const result = await response.json();
      if (!response.ok) throw new Error(result.error);
      receipt = { id: result.id, label, expires: Date.now() + 2200 };
      show("control-status", `Waiting for guest acknowledgment · ${label}`);
    } catch (error) {
      show("control-status", error.message);
    } finally {
      posting = false;
      renderControls(current?.connected, current?.latest);
    }
  });
});

animate();
poll();
