"use strict";

const $ = (id) => document.getElementById(id);
const all = (selector, root = document) => [...root.querySelectorAll(selector)];

let online = false;
let config = null; // last "config" message
let live = null; // last "live" message
let samples = []; // {t, move, target, y, out, p, i, d, known}, t in seconds

const HISTORY_S = 65;

function setText(element, text) {
  if (element.textContent !== text) element.textContent = text;
}

function number(value, digits = 0) {
  return (Object.is(value, -0) ? 0 : value).toFixed(digits).replace(/^-/, "\u2212");
}

function gainText(value) {
  const digits = value >= 100 ? 0 : value >= 10 ? 1 : value >= 1 ? 2 : 3;
  return String(Number(value.toFixed(digits)));
}

function store(key, value) {
  try {
    if (value === undefined) return JSON.parse(localStorage.getItem(key));
    localStorage.setItem(key, JSON.stringify(value));
  } catch {
    // Private browsing: the page works, it just forgets on reload.
  }
  return null;
}

// ------------------------------------------------------------- connection

let socket = null;
let lastHeard = 0;

function connect() {
  const mine = new WebSocket(`ws://${location.host}/ws`);
  socket = mine;
  lastHeard = performance.now();
  mine.onmessage = (event) => {
    if (socket === mine) receive(JSON.parse(event.data));
  };
  mine.onclose = () => {
    if (socket === mine) dropped();
  };
}

function dropped() {
  if (socket) {
    const old = socket;
    socket = null;
    old.close();
    setTimeout(connect, 1000);
  }
  online = false;
  releaseJog();
  giveUpWaiting("The connection was lost, so the motor test stopped.");
  render();
}

// A phone that walks out of range gets no close event for a long time.
setInterval(() => {
  if (socket && performance.now() - lastHeard > 4000) dropped();
}, 1000);

function send(message) {
  if (socket && socket.readyState === WebSocket.OPEN) {
    socket.send(JSON.stringify(message));
  }
}

function receive(message) {
  lastHeard = performance.now();
  switch (message.type) {
    case "config":
      config = message;
      showConfig();
      break;
    case "tune":
      showTune(message);
      break;
    case "live":
      receiveLive(message);
      break;
    case "error":
      notify(message.message);
      return;
  }
  online = config !== null && live !== null;
  checkWaiting();
  render();
}

let noticeSeq = null;
let clock = null; // browser time minus lift time, seconds

function receiveLive(message) {
  const batch = message.samples.map(([ms, move, target, y, out, p, i, d]) => ({
    t: ms / 1000, move, target, y, out, p, i, d, known: message.homed,
  }));
  const last = samples[samples.length - 1];
  if (batch.length && last && batch[0].t < last.t) {
    samples = []; // the lift restarted
    clock = null;
    noticeSeq = null;
    recording = null;
    skipMove = 0;
  }
  live = message;
  record(batch);
  samples.push(...batch);

  if (batch.length) {
    const newest = batch[batch.length - 1].t;
    const offset = performance.now() / 1000 - newest;
    clock = clock === null || offset < clock ? offset : clock + 0.02 * (offset - clock);
    while (samples.length && samples[0].t < newest - HISTORY_S) samples.shift();
  }

  if (noticeSeq !== null && message.noticeSeq !== noticeSeq) {
    notify(noticeText(message.notice));
  }
  noticeSeq = message.noticeSeq;
}

// --------------------------------------------------------------- messages

const FAULTS = {
  motorStalled: ["The motor is not moving",
    "If the cabin is at level 1 or 3, test that switch in Set-up, step 1. " +
    "Otherwise check the 12 V supply and its fuse, the motor and encoder wires, and that nothing blocks the cabin."],
  wrongDirection: ["The cabin moved the wrong way",
    "Reset, then run the motor check in Set-up, step 2. It sets the motor and encoder directions for you."],
  bottomSwitchMissing: ["The level 1 switch did not react",
    "Check that the cabin can press it, and test it by hand in Set-up, step 1."],
  middleSwitchMissing: ["The level 2 switch did not react",
    "The cabin reached level 3 without passing it. Test it by hand in Set-up, step 1."],
  topSwitchMissing: ["The level 3 switch did not react",
    "Check that the cabin can press it, and test it by hand in Set-up, step 1."],
  positionLost: ["The cabin is not where the encoder says",
    "The cable may have slipped. Reset and call a level: the lift finds level 1 again first."],
  overtravel: ["The cabin ran past the last level",
    "Lower Kp, raise Kd or lower the power limit. After a reset the lift finds level 1 again before it moves on."],
};

function noticeText(code) {
  switch (code) {
    case "learnFirst": return "Learn the levels first, in Set-up, step 3.";
    case "homeFirst": return "Call any level first, so the lift knows where the cabin is.";
    case "busy": return "Wait for the current run to finish, or press Stop.";
    case "clearFaultFirst": return "Reset the fault first.";
    case "homeDone": return testing ? "" : "Level 1 found.";
    case "learnDone": return "Levels learned. The lift is ready to take calls.";
    case "moveTimedOut":
      return `Stopped after 20 s, ${number(Math.abs(live.move.to - live.pos), 1)} mm from the level. ` +
        "The motor push was too weak to finish the move. Raise Kp, or use the I term.";
    case "tuneDone": return "Auto-tune finished. Pick a set of gains under Auto-tune.";
    case "tuneNoOscillation": return "Auto-tune found no steady swing. Try again with more test power.";
    case "tuneDrifted": return "Auto-tune stopped because the cabin swung too far from the middle. Try a different test power.";
    case "relearnNeeded": return "Direction changed. Learn the levels again, in Set-up, step 3.";
    case "cabinStillOn":
      return "A level switch shows that the cabin is still on the cable. Take it off, or choose 0 g or 100 g.";
    case "deadZoneNotFound":
      return "The motor did not start by 50% power. Check the 12 V supply and its fuse, the motor wires and the encoder wires.";
  }
  return "";
}

let noticeTimer = 0;

function notify(text) {
  if (!text) return;
  setText($("notice-text"), text);
  $("notice").hidden = false;
  clearTimeout(noticeTimer);
  noticeTimer = setTimeout(() => ($("notice").hidden = true), 12000);
}

$("notice-close").onclick = () => ($("notice").hidden = true);
$("fault-reset").onclick = () => send({ cmd: "clearFault" });

function stateText() {
  if (!online) return "Connecting to the lift";
  const at = live.at;
  switch (live.state) {
    case "idle":
      if (!config.learned) return "Set-up needed";
      if (!live.homed) return "Ready. Call a level to find the cabin";
      return at ? `Stopped at level ${at}` : "Stopped between levels";
    case "homing": return live.target ? `Finding level 1, then level ${live.target}` : "Finding level 1";
    case "learning": return "Learning the levels";
    case "moving": return `Going to level ${live.target}`;
    case "holding":
      return at === live.target ? `Parked at level ${live.target}`
        : `At level ${live.target}, but its switch is open`;
    case "tuneApproach": return "Moving to the test height";
    case "tuning": return `Auto-tuning, swing ${live.tuneCycle + 1}`;
    case "jogging": return "Motor check running";
    case "motorTest": return "Motor test running";
    case "fault": return "Stopped by a fault";
  }
  return "";
}

// ----------------------------------------------------------------- render

const BUSY = ["homing", "learning", "moving", "tuneApproach", "tuning", "jogging", "motorTest"];

function render() {
  const busy = online && (testing !== null || BUSY.includes(live.state));
  const fault = online && live.state === "fault";
  const learned = online && config.learned;
  const homed = learned && live.homed;
  const estimated = online && !config.travelMeasured;

  setText($("link"), online ? "Connected" : "No connection, retrying");
  setText($("state"), stateText());
  $("stop").disabled = !online;

  setText($("r-height"), homed ? `${estimated ? "about " : ""}${number(live.pos, 0)} mm` : "-");
  const controlled = homed && ["moving", "holding"].includes(live.state);
  setText($("r-error"), controlled ? `${number(live.move.to - live.pos, 1)} mm` : "-");
  setText($("r-speed"), homed ? `${number(live.vel)} mm/s` : "-");
  setText($("r-duty"), online ? `${number(live.duty)} %` : "-");
  $("estimate").hidden = !(learned && estimated);

  $("fault").hidden = !fault;
  if (fault) {
    const [title, text] = FAULTS[live.fault] || ["The lift stopped", "Reset to continue."];
    setText($("fault-title"), title);
    setText($("fault-text"), text);
  }

  renderCalls(learned && !fault && !testing &&
    !["learning", "tuneApproach", "tuning", "jogging", "motorTest"].includes(live.state));
  renderHeightHint(learned, homed);

  const last = samples[samples.length - 1];
  for (const [id, key] of [["v-p", "p"], ["v-i", "i"], ["v-d", "d"], ["v-out", "out"]]) {
    setText($(id), online && last ? `${number(last[key])} %` : "-");
  }

  all("#run .box input, #run .box button").forEach((control) => {
    if (!control.closest(".gain") && control.id !== "tune") control.disabled = !online;
  });
  for (const row of all(".gain")) {
    const off = row.hasAttribute("data-off");
    all("input", row).forEach((input) => (input.disabled = !online || (off && input.type !== "checkbox")));
  }
  renderTune(learned, homed, busy, fault);
  renderSetup(busy, fault);
  renderBench(learned, busy, fault);
}

function renderCalls(enabled) {
  for (const button of all(".call")) {
    const floor = Number(button.dataset.floor);
    const here = online && live.at === floor;
    const called = online && live.target === floor;
    button.disabled = !enabled;
    button.classList.toggle("called", called);
    const note = here ? (called ? "parked" : "here") : called ? "called" : "";
    setText(button.lastElementChild, note);
    const label = `Level ${floor}${note ? `, ${note}` : ""}`;
    if (button.getAttribute("aria-label") !== label) button.setAttribute("aria-label", label);
  }
}

function renderHeightHint(learned, homed) {
  let text = "";
  if (!online) text = "Connecting to the lift";
  else if (!learned) text = "No heights yet. Learn the levels in Set-up, step 3.";
  else if (!homed && live.state === "homing") text = "Moving down slowly to find level 1";
  else if (!homed) text = "Cabin position unknown. Call a level and the lift finds level 1 first.";
  $("height-empty").hidden = text === "" || (learned && samples.some((s) => s.known) && online);
  setText($("height-empty"), text);
}

// ------------------------------------------------------------------ gains

const GAIN_MAX = { kp: 100, ki: 500, kd: 20 };
const FIRST_GUESS = { ki: 6, kd: 0.6 };
const switchedOff = store("lift.switchedOff") || {}; // values of terms not in use

const gainRow = (key) => document.querySelector(`.gain[data-gain="${key}"]`);
const gainInput = (key) => $(key);
const gainSlider = (key) => gainRow(key).querySelector('input[type="range"]');

// Cubic, because useful gains sit near the low end of a wide range.
const toSlider = (key, value) => 1000 * Math.cbrt(value / GAIN_MAX[key]);
const fromSlider = (key, position) => GAIN_MAX[key] * (position / 1000) ** 3;

function showGain(key, value) {
  const row = gainRow(key);
  const box = row.querySelector('input[type="checkbox"]');
  const off = box !== null && value === 0;
  row.toggleAttribute("data-off", off);
  if (box) box.checked = !off;
  const shown = off ? switchedOff[key] ?? 0 : value;
  if (document.activeElement !== gainInput(key)) gainInput(key).value = gainText(shown);
  if (document.activeElement !== gainSlider(key)) gainSlider(key).value = toSlider(key, shown);
}

function sendGains(change) {
  const { kp, ki, kd } = { ...config, ...change };
  Object.assign(config, { kp, ki, kd });
  send({ cmd: "gains", kp, ki, kd });
}

let sliderTimer = 0;
for (const key of ["kp", "ki", "kd"]) {
  gainInput(key).onchange = () => {
    const value = readField(gainInput(key), key === "kp" ? "Kp" : key === "ki" ? "Ki" : "Kd");
    if (value === null) return;
    gainSlider(key).value = toSlider(key, value);
    sendGains({ [key]: value });
  };
  gainSlider(key).oninput = () => {
    const value = Number(gainText(fromSlider(key, Number(gainSlider(key).value))));
    gainInput(key).value = gainText(value);
    clearFieldError(gainInput(key));
    clearTimeout(sliderTimer);
    sliderTimer = setTimeout(() => sendGains({ [key]: value }), 100);
  };
  const box = gainRow(key).querySelector('input[type="checkbox"]');
  if (box) {
    box.onchange = () => {
      if (box.checked) {
        sendGains({ [key]: switchedOff[key] || FIRST_GUESS[key] });
      } else {
        switchedOff[key] = config[key];
        store("lift.switchedOff", switchedOff);
        sendGains({ [key]: 0 });
      }
      showGain(key, config[key]);
      render();
    };
  }
}

function readField(input, name) {
  const value = input.valueAsNumber;
  const min = Number(input.min);
  const max = Number(input.max);
  if (Number.isFinite(value) && value >= min && value <= max) {
    clearFieldError(input);
    return value;
  }
  let note = $(`${input.id}-error`);
  if (!note) {
    note = document.createElement("p");
    note.id = `${input.id}-error`;
    note.className = "field-error";
    note.setAttribute("role", "alert");
    (input.closest(".gain .number") || input.closest("label")).after(note);
  }
  note.textContent = `${name} must be between ${min} and ${max}.`;
  input.setAttribute("aria-invalid", "true");
  input.setAttribute("aria-describedby", note.id);
  return null;
}

function clearFieldError(input) {
  input.removeAttribute("aria-invalid");
  input.removeAttribute("aria-describedby");
  $(`${input.id}-error`)?.remove();
}

// ------------------------------------------------------- target and limits

const MOTION_FIELDS = { speed: "Top speed", accel: "Acceleration", maxDuty: "Power limit" };

function sendMotion(change) {
  const { mode, speed, accel, maxDuty } = { ...config, ...change };
  Object.assign(config, { mode, speed, accel, maxDuty });
  send({ cmd: "motion", mode, speed, accel, maxDuty });
  showMode();
}

function showMode() {
  const smooth = config.mode === "smooth";
  all('input[name="mode"]').forEach((radio) => (radio.checked = radio.value === config.mode));
  all(".smooth-only").forEach((field) => (field.hidden = !smooth));
  setText($("mode-text"), smooth
    ? "The target glides to the level, like a real lift."
    : "The target jumps to the level, which shows the step response.");
}

all('input[name="mode"]').forEach((radio) => (radio.onchange = () => sendMotion({ mode: radio.value })));
for (const [id, name] of Object.entries(MOTION_FIELDS)) {
  $(id).onchange = () => {
    const value = readField($(id), name);
    if (value !== null) sendMotion({ [id]: value });
  };
}

function showConfig() {
  for (const key of ["kp", "ki", "kd"]) showGain(key, config[key]);
  for (const id of Object.keys(MOTION_FIELDS)) {
    if (document.activeElement !== $(id)) $(id).value = config[id];
  }
  showMode();
  if (document.activeElement !== $("travel")) {
    $("travel").value = config.travelMeasured ? config.travel : "";
  }
  $("invert-motor").checked = config.invertMotor;
  $("invert-encoder").checked = config.invertEncoder;
  $("lcd-turned").checked = config.displayUpsideDown;
  $("lcd-light").checked = config.displayBacklight;
  if (!config.learned && !location.hash) location.hash = "#setup";
  drawShaft();
}

// -------------------------------------------------------------- auto-tune

const RULES = {
  tyreusLuyben: ["Tyreus-Luyben PID", "Recommended for a lift: little overshoot"],
  zieglerNicholsPid: ["Ziegler-Nichols PID", "Faster to correct, overshoots more"],
  zieglerNicholsPi: ["Ziegler-Nichols PI", "No D term, so nothing damps the overshoot"],
  zieglerNicholsP: ["Ziegler-Nichols P", "P alone: can stop short of the level"],
};

$("tune").onclick = () => {
  const duty = readField($("tune-duty"), "Test power");
  if (duty !== null) send({ cmd: "tune", duty });
};

function renderTune(learned, homed, busy, fault) {
  const running = online && ["tuneApproach", "tuning"].includes(live.state);
  $("tune").disabled = !homed || busy || fault;
  setText($("tune-why"), !online || running || fault ? ""
    : !learned ? "Learn the levels first, in Set-up, step 3."
    : !homed ? "Call any level first, so the lift knows where the cabin is."
    : busy ? "Wait until the cabin is parked."
    : "Keep the cabin clear. Stop, or any button on the lift, ends it.");
  $("tune-progress").hidden = !running;
  if (running) {
    $("tune-bar").max = live.tuneCycles;
    $("tune-bar").value = Math.min(live.tuneCycle, live.tuneCycles);
    setText($("tune-step"), live.state === "tuneApproach"
      ? "Moving halfway between two levels"
      : `${live.tuneCycle} swings measured, needs at least ${live.tuneCycles}`);
  }
}

function showTune(tune) {
  setText($("tune-found"),
    `Ultimate gain Ku ${gainText(tune.ku)} %/mm, period Tu ${tune.tu.toFixed(2)} s, ` +
    `swing \u00b1${tune.amplitude.toFixed(1)} mm.`);
  $("tune-rules").replaceChildren(...tune.rules.map((rule) => {
    const [name, note] = RULES[rule.id];
    const item = document.createElement("li");
    const title = document.createElement("b");
    title.textContent = name;
    const values = document.createElement("span");
    values.className = "values";
    values.textContent = `${gainText(rule.kp)} / ${gainText(rule.ki)} / ${gainText(rule.kd)}`;
    const why = document.createElement("span");
    why.textContent = note;
    const use = document.createElement("button");
    use.type = "button";
    use.textContent = "Use";
    use.setAttribute("aria-label", `Use ${name} gains`);
    use.onclick = () => {
      sendGains({ kp: rule.kp, ki: rule.ki, kd: rule.kd });
      for (const key of ["kp", "ki", "kd"]) showGain(key, config[key]);
      notify(`${name} gains are in use. Call a level to see the difference.`);
      render();
    };
    item.append(title, values, why, use);
    return item;
  }));
  $("tune-result").hidden = false;
}

// ----------------------------------------------------------------- set-up

const INPUTS = [
  { name: "Level 1 switch", gpio: 25, field: "limits", bit: 0, on: "closed", off: "open" },
  { name: "Level 1 button", gpio: 14, field: "buttons", bit: 0, on: "pressed", off: "released" },
  { name: "Level 2 switch", gpio: 27, field: "limits", bit: 1, on: "closed", off: "open" },
  { name: "Level 2 button", gpio: 13, field: "buttons", bit: 1, on: "pressed", off: "released" },
  { name: "Level 3 switch", gpio: 26, field: "limits", bit: 2, on: "closed", off: "open" },
  { name: "Level 3 button", gpio: 19, field: "buttons", bit: 2, on: "pressed", off: "released" },
];
for (const input of INPUTS) {
  input.item = document.createElement("li");
  input.item.append(document.createElement("i"), document.createElement("b"), document.createElement("span"));
  input.item.children[1].textContent = `${input.name}, GPIO ${input.gpio}`;
  input.seenOn = input.seenOff = false;
}
$("inputs").append(...INPUTS.map((input) => input.item));

function renderSetup(busy, fault) {
  for (const input of INPUTS) {
    const on = online && Boolean(live[input.field] & (1 << input.bit));
    if (online && on) input.seenOn = true;
    if (online && !on) input.seenOff = true;
    const works = input.seenOn && input.seenOff;
    input.item.classList.toggle("on", on);
    input.item.classList.toggle("seen", works);
    const now = on ? input.on : input.off;
    setText(input.item.children[2], !online ? "No connection" : works ? `Works, ${now} now` : `Not tested, ${now} now`);
  }
  setText($("lcd"), !online ? ""
    : live.lcd ? `Display found at address 0x${live.lcd.toString(16).toUpperCase()}. Set its contrast with the small screw on its back. If it stays blank, turn that screw first.`
    : "No display found on GPIO 21 and 22. The lift works without it. This line changes when one answers.");
  $("lcd-turned").disabled = $("lcd-light").disabled = !online;

  setText($("counts"), online ? number(live.counts) : "-");
  const free = online && !fault && (!busy || live.state === "jogging");
  all("[data-jog]").forEach((button) => (button.disabled = !free));
  $("invert-motor").disabled = $("invert-encoder").disabled = !online || busy || fault;

  $("learn").disabled = !online || busy || fault;
  setText($("learned"), online && config.learned
    ? `Learned. Level 2 is ${number(config.floors[1])} mm above level 1, at ${config.countsPerMm} encoder counts per mm.`
    : "Not learned yet.");
  all("#travel-form input, #travel-form button").forEach((c) => (c.disabled = !online || busy || fault));
  setText($("travel-state"), !online ? "" : config.travelMeasured
    ? `Using your measurement of ${config.travel} mm.`
    : `Not measured yet. Assuming ${config.travel} mm.`);
}

for (const id of ["lcd-turned", "lcd-light"]) {
  $(id).onchange = () => send({ cmd: "display", upsideDown: $("lcd-turned").checked, backlight: $("lcd-light").checked });
}

$("learn").onclick = () => send({ cmd: "learn" });

$("travel-form").onsubmit = (event) => {
  event.preventDefault();
  send({ cmd: "travel", mm: $("travel").valueAsNumber });
  notify("Travel saved. Run Auto-tune again, because the gains are per millimetre.");
};

for (const id of ["invert-motor", "invert-encoder"]) {
  $(id).onchange = () => sendWiring($("invert-motor").checked, $("invert-encoder").checked);
}

function sendWiring(invertMotor, invertEncoder) {
  send({ cmd: "wiring", invertMotor, invertEncoder });
}

// Hold-to-run motor check. The lift stops by itself when these messages stop.
let jog = null; // {direction, button, timer, startCounts}

function pressJog(button) {
  if (jog || button.disabled) return;
  const duty = readField($("jog-duty"), "Motor power");
  if (duty === null) return;
  const direction = Number(button.dataset.jog);
  const push = () => send({ cmd: "jog", duty: direction * duty });
  jog = { direction, button, startCounts: live.counts, timer: setInterval(push, 120) };
  push();
  button.classList.add("held");
  $("jog-ask").hidden = true;
  setText($("jog-result"), "");
}

function releaseJog() {
  if (!jog) return;
  const { direction, button, startCounts, timer } = jog;
  clearInterval(timer);
  button.classList.remove("held");
  jog = null;
  send({ cmd: "stop" });
  if (!online) return;
  setTimeout(() => {
    if (!online || jog) return;
    askJog(direction, live.counts - startCounts);
  }, 400);
}

let answer = null;
function askJog(direction, counted) {
  answer = { direction, counted };
  setText($("jog-question"), `You ran it ${direction > 0 ? "up" : "down"}. Which way did it really go?`);
  $("jog-ask").hidden = false;
}

all("[data-went]").forEach((button) => (button.onclick = () => {
  const went = Number(button.dataset.went);
  const { direction, counted } = answer;
  const counting = Math.abs(counted) >= 10;
  $("jog-ask").hidden = true;

  if (went === 0) {
    setText($("jog-result"), counting
      ? "The encoder counted, so the motor turns but the cabin does not follow. Check the drum and the cable."
      : "Check the 12 V supply and fuse, and the wires on GPIO 18, 23 and 2. If those are fine, try more motor power.");
    return;
  }
  if (!counting) {
    setText($("jog-result"), "The motor turns but the encoder does not count. Check that it has 3.3 V, and its wires on GPIO 32 and 33.");
    return;
  }
  const motorWrong = went !== direction;
  const encoderWrong = Math.sign(counted) !== went;
  if (motorWrong || encoderWrong) {
    sendWiring(config.invertMotor !== motorWrong, config.invertEncoder !== encoderWrong);
  }
  const fixed = [motorWrong && "motor", encoderWrong && "encoder"].filter(Boolean).join(" and ");
  setText($("jog-result"), fixed
    ? `The ${fixed} ran backwards. That is corrected now. Run it once more to be sure.`
    : "Motor and encoder both run the right way.");
}));

for (const button of all("[data-jog]")) {
  button.onpointerdown = (event) => {
    if (event.button !== 0) return;
    button.setPointerCapture(event.pointerId);
    pressJog(button);
  };
  button.onpointerup = button.onpointercancel = button.onlostpointercapture = releaseJog;
  button.oncontextmenu = (event) => event.preventDefault();
  button.onkeydown = (event) => {
    if (event.key !== " " && event.key !== "Enter") return;
    event.preventDefault();
    if (!event.repeat) pressJog(button);
  };
  button.onkeyup = button.onblur = releaseJog;
}
document.addEventListener("visibilitychange", () => document.hidden && releaseJog());

// ------------------------------------------------------- calls, stop, pages

all(".call").forEach((button) => (button.onclick = () => send({ cmd: "goto", floor: Number(button.dataset.floor) })));
$("stop").onclick = stopLift;

function stopLift() {
  send({ cmd: "stop" });
  giveUpWaiting("Motor test stopped.");
}

document.addEventListener("keydown", (event) => {
  if (event.key === "Escape") {
    stopLift();
    return;
  }
  const typing = event.target.closest?.("input, select");
  if (typing || event.ctrlKey || event.metaKey || event.altKey || event.repeat) return;
  const button = document.querySelector(`.call[data-floor="${event.key}"]`);
  if (button && !button.disabled && !$("run").hidden) button.click();
});

function showPage() {
  const page = ["report", "setup"].find((id) => location.hash === `#${id}`) || "run";
  for (const id of ["run", "report", "setup"]) {
    $(id).hidden = id !== page;
    if (id === page) $(`nav-${id}`).setAttribute("aria-current", "page");
    else $(`nav-${id}`).removeAttribute("aria-current");
  }
  scrollTo(0, 0);
}
addEventListener("hashchange", showPage);

let colours = {};
function applyTheme(theme) {
  document.documentElement.dataset.theme = theme;
  setText($("theme"), theme === "dark" ? "Light colours" : "Dark colours");
  const style = getComputedStyle(document.documentElement);
  for (const name of ["surface", "ink", "ink-2", "line", "cabin", "p", "i", "d", "m1", "m2", "m3"]) {
    colours[name] = style.getPropertyValue(`--${name}`).trim();
  }
  drawCompare();
}
$("theme").onclick = () => {
  const theme = document.documentElement.dataset.theme === "dark" ? "light" : "dark";
  store("lift.theme", theme);
  applyTheme(theme);
};

// ----------------------------------------------------------------- graphs

const PLOT_LEFT = 48;
const HEIGHT_TOP = 64;
const HEIGHT_BOTTOM = 48;

class Plot {
  constructor(canvas, draw, readout) {
    this.canvas = canvas;
    this.context = canvas.getContext("2d");
    this.width = this.height = 0;
    this.cursor = null; // 0..1 across the plot area
    this.draw = draw;
    new ResizeObserver(() => {
      const ratio = devicePixelRatio || 1;
      this.width = canvas.clientWidth;
      this.height = canvas.clientHeight;
      canvas.width = Math.round(this.width * ratio);
      canvas.height = Math.round(this.height * ratio);
      this.context.setTransform(ratio, 0, 0, ratio, 0, 0);
      this.draw(this);
      if (canvas.id === "height") drawShaft();
    }).observe(canvas);

    const move = (fraction) => {
      this.cursor = fraction === null ? null : Math.min(1, Math.max(0, fraction));
      this.draw(this);
      readout(this);
    };
    const point = (event) => move((event.offsetX - PLOT_LEFT) / (this.width - PLOT_LEFT));
    canvas.onpointermove = canvas.onpointerdown = point;
    canvas.onpointerleave = canvas.onblur = () => move(null);
    canvas.onfocus = () => canvas.matches(":focus-visible") && move(1);
    canvas.onkeydown = (event) => {
      const step = { ArrowLeft: -0.02, ArrowRight: 0.02 }[event.key];
      if (!step) return;
      event.preventDefault();
      move((this.cursor ?? 1) + step);
    };
  }

  x(fraction) {
    return PLOT_LEFT + fraction * (this.width - PLOT_LEFT);
  }

  begin() {
    const c = this.context;
    c.clearRect(0, 0, this.width, this.height);
    c.font = "14px Barlow, system-ui, sans-serif";
    c.lineJoin = c.lineCap = "round";
    return c;
  }

  // Horizontal rule with its label in the left margin.
  rule(y, label, colour = colours.line, dash = [], width = 1) {
    const c = this.context;
    c.strokeStyle = colour;
    c.lineWidth = width;
    c.setLineDash(dash);
    c.beginPath();
    c.moveTo(PLOT_LEFT, Math.round(y) + 0.5);
    c.lineTo(this.width, Math.round(y) + 0.5);
    c.stroke();
    c.setLineDash([]);
    if (label) this.text(label, PLOT_LEFT - 8, y, "right");
  }

  text(label, x, y, align, baseline = "middle") {
    const c = this.context;
    c.fillStyle = colours["ink-2"];
    c.textAlign = align;
    c.textBaseline = baseline;
    c.fillText(label, x, y);
  }

  line(points, colour, { dash = [], width = 2 } = {}) {
    const c = this.context;
    c.strokeStyle = colour;
    c.lineWidth = width;
    c.setLineDash(dash);
    c.beginPath();
    let pen = false;
    for (const point of points) {
      if (!point) {
        pen = false;
      } else if (pen) {
        c.lineTo(point[0], point[1]);
      } else {
        c.moveTo(point[0], point[1]);
        pen = true;
      }
    }
    c.stroke();
    c.setLineDash([]);
  }

  crosshair() {
    if (this.cursor === null) return;
    const c = this.context;
    c.strokeStyle = colours["ink-2"];
    c.lineWidth = 1;
    c.beginPath();
    c.moveTo(this.x(this.cursor), 0);
    c.lineTo(this.x(this.cursor), this.height);
    c.stroke();
  }
}

const travel = () => (config ? config.travel : 300);
const heightY = (mm, height) =>
  height - HEIGHT_BOTTOM - (mm / travel()) * (height - HEIGHT_TOP - HEIGHT_BOTTOM);

let paused = null; // {end, samples} while the graphs are frozen
const calm = matchMedia("(prefers-reduced-motion: reduce)");

function view() {
  const data = paused ? paused.samples : samples;
  const newest = data.length ? data[data.length - 1].t : 0;
  const span = Number($("window").value);
  let end = newest;
  if (paused) end = paused.end;
  else if (online && !calm.matches) {
    // Slightly behind, so the line glides although data arrives in batches.
    end = Math.min(newest, performance.now() / 1000 - clock - 0.12);
  }
  const start = end - span;
  let first = lowerBound(data, start);
  if (first > 0) first -= 1;
  const last = Math.min(data.length, lowerBound(data, end) + 1);
  return { start, end, span, data: data.slice(first, last) };
}

function lowerBound(data, t) {
  let lo = 0;
  let hi = data.length;
  while (lo < hi) {
    const mid = (lo + hi) >> 1;
    if (data[mid].t < t) lo = mid + 1;
    else hi = mid;
  }
  return lo;
}

function timeAxis(plot, span, y) {
  const room = plot.width - PLOT_LEFT;
  const step = [2, 5, 10, 20, 30].find((s) => (s / span) * room >= 44) || span;
  for (let s = step; s <= span - step / 2; s += step) {
    plot.text(`\u2212${s} s`, plot.x(1 - s / span), y, "center", "alphabetic");
  }
  plot.text("now", plot.width - 4, y, "right", "alphabetic");
}

function clipPlot(plot, paint) {
  const c = plot.context;
  c.save();
  c.beginPath();
  c.rect(PLOT_LEFT, 0, plot.width - PLOT_LEFT, plot.height);
  c.clip();
  paint(c);
  c.restore();
}

const heightPlot = new Plot($("height"), (plot) => {
  plot.begin();
  if (!plot.width) return;
  const { start, span, data } = view();
  const x = (t) => plot.x((t - start) / span);
  const y = (mm) => heightY(mm, plot.height);
  if (config?.learned) {
    config.floors.forEach((mm, i) => {
      plot.rule(y(mm), number(mm));
      plot.text(`Level ${i + 1}`, PLOT_LEFT + 6, y(mm) - 6, "left", "alphabetic");
    });
    plot.text("mm", PLOT_LEFT - 8, 20, "right");
  }
  clipPlot(plot, () => {
    plot.line(data.map((s) => s.known && [x(s.t), y(s.target)]), colours["ink-2"], { dash: [6, 4], width: 1.5 });
    plot.line(data.map((s) => s.known && [x(s.t), y(s.y)]), colours.cabin, { width: 2.5 });
  });
  timeAxis(plot, span, plot.height - 6);
  plot.crosshair();
}, liveReadout);

const TERMS_RANGE = 115;
const termsPlot = new Plot($("terms"), (plot) => {
  const c = plot.begin();
  if (!plot.width) return;
  const { start, span, data } = view();
  const bottom = 26;
  const x = (t) => plot.x((t - start) / span);
  const y = (v) => ((TERMS_RANGE - v) / (2 * TERMS_RANGE)) * (plot.height - bottom);
  for (const v of [100, 50, 0, -50, -100]) {
    plot.rule(y(v), number(v), v === 0 ? colours["ink-2"] : colours.line);
  }
  c.save();
  c.beginPath();
  c.rect(PLOT_LEFT, 0, plot.width - PLOT_LEFT, plot.height - bottom);
  c.clip();
  if (data.length) {
    c.fillStyle = colours.ink;
    c.globalAlpha = 0.1;
    c.beginPath();
    c.moveTo(x(data[0].t), y(0));
    for (const s of data) c.lineTo(x(s.t), y(s.out));
    c.lineTo(x(data[data.length - 1].t), y(0));
    c.fill();
    c.globalAlpha = 1;
  }
  for (const key of ["d", "i", "p"]) plot.line(data.map((s) => [x(s.t), y(s[key])]), colours[key]);
  plot.line(data.map((s) => [x(s.t), y(s.out)]), colours.ink);
  c.restore();
  timeAxis(plot, span, plot.height - 6);
  plot.crosshair();
}, liveReadout);

function liveReadout(plot) {
  const other = plot === heightPlot ? termsPlot : heightPlot;
  other.cursor = plot.cursor;
  other.draw(other);
  if (plot.cursor === null) return hideTip();
  const { start, span, data } = view();
  const t = start + plot.cursor * span;
  const s = data[Math.min(data.length - 1, lowerBound(data, t))];
  if (!s || Math.abs(s.t - t) > 0.5) return hideTip();
  showTip(plot, `${number(s.t - (start + span), 2)} s`, [
    s.known && ["cabin", `${number(s.y, 1)} mm`, "Cabin"],
    s.known && ["target", `${number(s.target, 1)} mm`, "Target"],
    ["p", `${number(s.p, 1)} %`, "P"],
    ["i", `${number(s.i, 1)} %`, "I"],
    ["d", `${number(s.d, 1)} %`, "D"],
    ["out", `${number(s.out, 1)} %`, "Motor"],
  ].filter(Boolean));
}

function showTip(plot, heading, rows) {
  const tip = $("tip");
  const title = document.createElement("p");
  title.textContent = heading;
  tip.replaceChildren(title, ...rows.map(([key, value, name]) => {
    const row = document.createElement("div");
    const mark = document.createElement("i");
    mark.className = `key ${key}`;
    const strong = document.createElement("b");
    strong.textContent = value;
    const label = document.createElement("span");
    label.textContent = name;
    row.append(mark, strong, label);
    return row;
  }));
  tip.hidden = false;
  const box = plot.canvas.getBoundingClientRect();
  const x = box.left + plot.x(plot.cursor);
  const left = x + 14 + tip.offsetWidth > innerWidth ? x - 14 - tip.offsetWidth : x + 14;
  const top = Math.min(box.top + 8, innerHeight - tip.offsetHeight - 8);
  tip.style.left = `${Math.max(4, left)}px`;
  tip.style.top = `${Math.max(4, top)}px`;
}

function hideTip() {
  $("tip").hidden = true;
}

$("pause").onclick = () => {
  paused = paused ? null : { end: view().end, samples: samples.slice() };
  $("pause").setAttribute("aria-pressed", String(paused !== null));
  setText($("pause"), paused ? "Resume graphs" : "Pause graphs");
};
$("window").onchange = () => drawLive();

function drawLive() {
  heightPlot.draw(heightPlot);
  termsPlot.draw(termsPlot);
  if (heightPlot.cursor !== null && !heightPlot.canvas.matches(":hover, :focus")) return;
  moveCabin();
}

// ------------------------------------------------------------------- shaft

const SVG = "http://www.w3.org/2000/svg";
let cabin = null;
let lamps = [];

function shape(parent, name, attributes) {
  const element = document.createElementNS(SVG, name);
  for (const [key, value] of Object.entries(attributes)) element.setAttribute(key, value);
  parent.append(element);
  return element;
}

// Front view after the CAD model, on the same height scale as the graph.
function drawShaft() {
  const svg = $("shaft");
  const w = svg.clientWidth;
  const h = svg.clientHeight;
  if (!w || !h) return;
  svg.setAttribute("viewBox", `0 0 ${w} ${h}`);
  svg.replaceChildren();
  const box = (x, y, width, height, fill, extra = {}) =>
    shape(svg, "rect", { x, y, width, height, style: `fill:var(--${fill})`, ...extra });
  const floors = config?.learned ? config.floors : [0, travel() / 2, travel()];
  const base = heightY(0, h);
  const middle = w / 2;

  const rod = Math.round(w * 0.1);
  const side = rod + 5 + Math.round(w * 0.05); // clear of the rod, so it reads as sliding along it

  box(rod, 14, 5, base, "rod");
  box(w - rod - 5, 14, 5, base, "rod");
  box(middle - 11, 1, 22, 9, "rod");
  box(middle - 14, 0, 4, 11, "edge");
  box(middle + 10, 0, 4, 11, "edge");

  cabin = shape(svg, "g", {});
  const cable = shape(cabin, "line", { x1: middle, x2: middle, y2: -38, class: "cable", style: "stroke:var(--edge);stroke-width:1.5" });
  cabin.cable = cable;
  cabin.pen = shape(cabin, "line", { x1: 0, x2: side, y1: 0, y2: 0, style: "stroke:var(--cabin);stroke-width:2.5" });
  shape(cabin, "path", {
    d: `M${side} 0V-14H${side + 5}V-38H${w - side - 5}V-14H${w - side}V0Z` +
      `M${side + 10} -6H${w - side - 10}V-33H${side + 10}Z`,
    "fill-rule": "evenodd",
    style: "fill:var(--cabin-fill);stroke:var(--cabin);stroke-width:1",
  });

  box(2, 11, w - 4, 9, "plate", { stroke: "var(--plate-line)" });
  box(2, base + 16, w - 4, 9, "plate", { stroke: "var(--plate-line)" });
  lamps = floors.map((mm) => {
    const y = heightY(mm, h);
    box(4, y + 1, w - 8, 8, "beam");
    return box(w - 15, y - 13, 9, 13, "surface", { stroke: "currentColor", "stroke-width": 1.5 });
  });
  for (const button of all(".call")) {
    button.style.top = `${heightY(floors[button.dataset.floor - 1], h)}px`;
  }
  moveCabin();
}

function moveCabin() {
  if (!cabin) return;
  const h = $("shaft").clientHeight;
  const { data } = view();
  const last = data[data.length - 1];
  const known = online && last !== undefined && last.known;
  const at = online && config.learned && live.at ? config.floors[live.at - 1] : travel() * 0.25;
  const y = heightY(known ? last.y : at, h);
  cabin.setAttribute("transform", `translate(0 ${y.toFixed(1)})`);
  cabin.setAttribute("opacity", known ? 1 : 0.35);
  cabin.cable.setAttribute("y1", (14 - y).toFixed(1));
  cabin.pen.setAttribute("visibility", known ? "visible" : "hidden");
  lamps.forEach((lamp, i) => {
    const on = online && Boolean(live.limits & (1 << i));
    lamp.style.fill = on ? "var(--cabin-fill)" : "var(--surface)";
  });
}

// ----------------------------------------------------------- compare moves

const MAX_MOVES = 8;
let moves = []; // newest first
let recording = null;
let skipMove = 0; // a move that was already running, or has been recorded

function record(batch) {
  for (const s of batch) {
    if (recording && s.move !== recording.id) finishMove();
    if (s.move === 0 || s.move === skipMove) continue;
    if (!recording) {
      const fresh = samples.length > 0 || s !== batch[0];
      const known = live.move.id === s.move;
      const { from, to, openLoop } = live.move;
      // A motor test started on another device is not this page's to record.
      const wanted = openLoop ? testing !== null : Math.abs(to - from) >= 5;
      if (!fresh || !known || !wanted) {
        skipMove = s.move;
        continue;
      }
      // The lift takes the first sample of a run on its first tick.
      recording = {
        id: s.move, from, to, openLoop, start: s.t, load: cabinLoad,
        level: live.target, kp: config.kp, ki: config.ki, kd: config.kd, mode: config.mode,
        samples: [],
      };
    }
    recording.samples.push({ ...s, t: s.t - recording.start });
  }
}

function finishMove() {
  const move = recording;
  recording = null;
  skipMove = move.id; // the PID may wake up again to correct a push
  if (move.openLoop) {
    testRun = move;
    return;
  }
  if (move.samples.length < 5) return;
  move.level = config.floors.reduce((best, mm, i) =>
    Math.abs(mm - move.to) < Math.abs(config.floors[best] - move.to) ? i : best, 0) + 1;
  move.fromLevel = config.floors.findIndex((mm) => Math.abs(mm - move.from) < 5) + 1; // 0 = between levels
  Object.assign(move, measure(move));
  move.slot = freeSlot();
  moves.unshift(move);
  moves = moves.slice(0, MAX_MOVES);
  showMoves();
}

function measure(move) {
  const distance = move.to - move.from;
  const share = move.samples.map((s) => (s.y - move.from) / distance);
  const reach = (level) => {
    const index = share.findIndex((value) => value >= level);
    return index < 0 ? null : move.samples[index].t;
  };
  const early = reach(0.1);
  const late = reach(0.9);
  let outside = -1;
  share.forEach((value, index) => {
    if (Math.abs(value - 1) > 0.02) outside = index;
  });
  const settled = outside < share.length - 1;
  const highest = Math.max(...share);
  const overshoot = Math.max(0, highest - 1) * Math.abs(distance);
  return {
    share,
    delay: reach(0.5),
    rise: late === null ? null : late - early,
    overshoot,
    // Without an overshoot worth showing there is no peak, only noise.
    peak: overshoot < 0.05 ? null : move.samples[share.indexOf(highest)].t,
    settle: settled ? move.samples[outside + 1].t : null,
    error: move.to - move.samples[move.samples.length - 1].y,
  };
}

function freeSlot() {
  const used = moves.filter((m) => m.slot).map((m) => m.slot);
  const free = [1, 2, 3].find((slot) => !used.includes(slot));
  if (free) return free;
  const oldest = moves.filter((m) => m.slot).pop();
  const slot = oldest.slot;
  oldest.slot = 0;
  return slot;
}

function showMoves() {
  $("moves-empty").hidden = moves.length > 0;
  $("moves-body").hidden = moves.length === 0;
  $("moves-clear").disabled = moves.length === 0;
  const seconds = (value, missing) => (value === null ? missing : `${value.toFixed(2)} s`);
  $("moves-rows").replaceChildren(...moves.map((move) => {
    const row = document.createElement("tr");
    const cell = (label, content) => {
      const td = document.createElement("td");
      td.dataset.label = label;
      td.append(content);
      row.append(td);
    };
    const pick = document.createElement("label");
    pick.className = "pick";
    const box = document.createElement("input");
    box.type = "checkbox";
    box.checked = move.slot > 0;
    box.setAttribute("aria-label", `Show move ${move.id} in the graph`);
    box.onchange = () => {
      move.slot = 0;
      if (box.checked) move.slot = freeSlot();
      showMoves();
      all("#moves-rows input")[moves.indexOf(move)].focus();
    };
    const mark = document.createElement("i");
    mark.className = `key ${move.slot ? `m${move.slot}` : "none"}`;
    pick.append(box, mark);

    const save = document.createElement("button");
    save.type = "button";
    save.textContent = "Save CSV";
    save.setAttribute("aria-label", `Save move ${move.id} as CSV`);
    save.onclick = () => saveMove(move);

    const up = move.to > move.from;
    cell("Show", pick);
    cell("Move", `${move.id}: ${up ? "up" : "down"} to level ${move.level}, ${move.mode}, ${move.load} g`);
    cell("Gains Kp / Ki / Kd", [move.kp, move.ki, move.kd].map(gainText).join(" / "));
    cell("Rise time", seconds(move.rise, "not reached"));
    cell("Overshoot", `${move.overshoot.toFixed(1)} mm`);
    cell("Settling time", seconds(move.settle, "did not settle"));
    cell("Final error", `${number(move.error, 1)} mm`);
    cell("Data", save);
    cell("Report", reportPicker(move));
    return row;
  }));
  drawCompare();
}

const comparePlot = new Plot($("compare"), (plot) => {
  const c = plot.begin();
  const shown = moves.filter((m) => m.slot);
  if (!plot.width) return;
  const bottom = 26;
  const { span, peak } = compareScale(shown);
  const y = (share) => 8 + ((peak - share) / (peak + 0.05)) * (plot.height - bottom - 8);
  c.fillStyle = colours.line;
  c.globalAlpha = 0.6;
  c.fillRect(PLOT_LEFT, y(1.02), plot.width - PLOT_LEFT, y(0.98) - y(1.02));
  c.globalAlpha = 1;
  plot.rule(y(0), "0%");
  plot.rule(y(0.5), "50%");
  plot.rule(y(1), "100%", colours["ink-2"], [6, 4], 1.5);
  clipPlot(plot, () => {
    for (const move of shown) {
      plot.line(move.samples.map((s, i) => [plot.x(s.t / span), y(move.share[i])]), colours[`m${move.slot}`]);
    }
  });
  const step = [0.5, 1, 2, 5, 10].find((s) => span / s <= 8) || 10;
  for (let t = 0; t < span - step * 0.4; t += step) {
    plot.text(`${t} s`, plot.x(t / span), plot.height - 6, t === 0 ? "left" : "center", "alphabetic");
  }
  plot.crosshair();
}, (plot) => {
  const shown = moves.filter((m) => m.slot);
  if (plot.cursor === null || !shown.length) return hideTip();
  const t = plot.cursor * compareScale(shown).span;
  showTip(plot, `${t.toFixed(2)} s after the call`, shown.map((move) => {
    const i = Math.min(move.samples.length - 1, lowerBound(move.samples, t));
    return [`m${move.slot}`, `${number(100 * move.share[i], 1)}%`, `Move ${move.id}, ${number(move.samples[i].y, 1)} mm`];
  }));
});

function compareScale(shown) {
  let span = 1;
  let peak = 1.1;
  for (const move of shown) {
    span = Math.max(span, move.samples[move.samples.length - 1].t);
    peak = Math.max(peak, ...move.share.map((value) => value + 0.05));
  }
  return { span, peak };
}

function drawCompare() {
  comparePlot.draw(comparePlot);
}

$("moves-clear").onclick = () => {
  moves = [];
  showMoves();
};

let cabinLoad = store("lift.load") || 0; // grams, written down with each move
$("load").value = cabinLoad;
$("load").onchange = () => {
  const grams = readField($("load"), "Load");
  if (grams === null) return;
  cabinLoad = grams;
  store("lift.load", grams);
};

// Slope through the neighbouring samples. The lift's own speed value is
// filtered, which would make every time constant look longer.
function speedAt(list, i) {
  const slope = (a, b) => (list[b].y - list[a].y) / (list[b].t - list[a].t);
  const end = list.length - 1;
  if (end < 2) return 0;
  // At the ends one side is missing. Carry the change in slope on, or a cabin
  // at rest would seem to start with half the speed of the next sample.
  if (i === 0) return 2 * slope(0, 1) - slope(0, 2);
  if (i === end) return 2 * slope(end - 1, end) - slope(end - 2, end);
  return slope(i - 1, i + 1);
}

function saveMove(move) {
  saveCsv(`lift-move-${move.id}-${move.load}g`, [
    ["time_s", "target_mm", "cabin_mm", "motor_percent", "p_percent", "i_percent", "d_percent",
      "speed_mm_s", "error_mm"],
    ...move.samples.map((s, i) => [round(s.t, 3), s.target, s.y, s.out, s.p, s.i, s.d,
      round(speedAt(move.samples, i), 1), round(s.target - s.y, 2)]),
  ]);
}

// -------------------------------------------------------------------- csv

function round(value, digits) {
  return value === null || value === undefined ? null : Number(value.toFixed(digits));
}

const decimalComma = () => $("csv-format").value === "comma";

function cellText(value) {
  if (value === null || value === undefined) return "";
  const text = String(value);
  return typeof value === "number" && decimalComma() ? text.replace(".", ",") : text;
}

// Keeps trailing zeros, for the tables: 6.0 and not 6.
function fixed(value, digits) {
  if (value === null || value === undefined) return null;
  const text = value.toFixed(digits).replace(/^-(0\.?0*)$/, "$1");
  return decimalComma() ? text.replace(".", ",") : text;
}

function saveCsv(name, rows) {
  const separator = decimalComma() ? ";" : ",";
  const quote = (text) =>
    text.includes(separator) || text.includes('"') ? `"${text.replaceAll('"', '""')}"` : text;
  const text = rows.map((row) => row.map((value) => quote(cellText(value))).join(separator)).join("\r\n") + "\r\n";
  // Excel only reads letters such as \u03c4 correctly behind a byte order mark.
  const mark = /[^\x00-\x7f]/.test(text) ? "\ufeff" : "";
  const link = document.createElement("a");
  link.href = URL.createObjectURL(new Blob([mark + text], { type: "text/csv" }));
  link.download = `${name}.csv`;
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 1000);
}

// ----------------------------------------------------------- report tables

const SUPPLY_V = 12;
const DUTIES = [10, 20, 30, 40, 50, 60, 70, 80, 90, 100];
const MODEL_DUTIES = [40, 60, 80];
const SETUPS = ["off", "empty", "loaded"]; // no cabin, 0 g, 100 g

// Scenario, configuration, and the gains that must be zero for it.
const TRANSIENT_ROWS = [
  ["S1", "P saja", ["ki", "kd"]],
  ["S1", "PD", ["ki"]],
  ["S1", "PI", ["kd"]],
  ["S1", "PID awal (Z-N)", []],
  ["S1", "PID final", []],
  ["S2", "PID final", []],
  ["S3", "PID final", []],
  ["S4", "PID final", []],
  ["S5", "PID final", []],
  ["S6", "PID final", []],
];
const STEP_ROWS = [["+150", 1], ["+300", 2], ["-150", -1], ["-300", -2]]; // mm, levels

const NOTHING = {
  transient: {},
  motor: { off: {}, empty: {}, loaded: {} }, // by set-up and duty: {speed, counts, tau}
  deadZone: {},
  steps: {},
  graph: {},
  volts: {}, amps: {}, tof: {}, ruler: {}, // typed in by hand
  countsPerTurn: 1320, // 11 pulses, 4 edges, 1:30 gearbox
};
const report = { ...structuredClone(NOTHING), ...store("lift.report") };

function reportChanged() {
  store("lift.report", report);
  showReport();
}

function forget(...keys) {
  for (const key of keys) report[key] = structuredClone(NOTHING[key]);
}

const hasAny = (...keys) => keys.some((key) => Object.keys(report[key]).length > 0);
const orDash = (value, digits) => (value === null ? "-" : fixed(value, digits));
const voltsAt = (duty) => (duty * SUPPLY_V) / 100;
const blank = (count) => Array(count).fill(null);

const MANUAL = {
  volts: { min: 0, max: 15 },
  amps: { min: 0, max: 30 },
  tof: { min: 0, max: 2100 },
  ruler: { min: -50, max: 2100 },
};
const typed = (kind, key) => ({ kind, key });

// Headings and rows are the ones in the report, so they can be pasted straight in.
const TABLES = {
  transient: {
    title: "Table 3.2",
    file: "tabel-3.2-respons-transien",
    head: () => ["Sken.", "Konfigurasi", "Kp", "Ki", "Kd", "Td (s)", "Tr (s)", "Tp (s)", "Ts (s)", "OS (mm)", "SSE (mm)"],
    rows: () => TRANSIENT_ROWS.map(([scenario, name, zero]) => {
      const m = report.transient[`${scenario} ${name}`];
      if (!m) return [scenario, name, null, zero.includes("ki") ? 0 : null, zero.includes("kd") ? 0 : null, ...blank(6)];
      return [scenario, name, m.kp, m.ki, m.kd,
        orDash(m.delay, 2), orDash(m.rise, 2), orDash(m.peak, 2), orDash(m.settle, 2),
        fixed(m.overshoot, 2), fixed(m.error, 2)];
    }),
    filled: () => hasAny("transient"),
    clear: () => forget("transient"),
  },
  motor: {
    title: "Table 3.3",
    file: "tabel-3.3-motor-dc",
    total: true,
    head: () => ["Duty cycle (%)", "Tegangan hitung (V)", "Tegangan terukur (V)", "Arus maks. (A)",
      "Kecepatan tanpa sangkar (rpm)", "Kecepatan naik, 0 g (rpm)", "Kecepatan naik, 100 g (rpm)"],
    rows: () => [
      ...DUTIES.map((duty) => [`${duty}%`, fixed(voltsAt(duty), 1), typed("volts", duty), typed("amps", duty),
        ...SETUPS.map((setup) => {
          const run = report.motor[setup][duty];
          return run ? fixed((run.counts * 60) / report.countsPerTurn, 1) : null;
        })]),
      ["Zona mati (%)", ...blank(3), ...SETUPS.map((setup) => fixed(report.deadZone[setup], 1))],
    ],
    filled: () => hasAny("deadZone", "volts", "amps") || SETUPS.some((setup) => Object.keys(report.motor[setup]).length),
    clear: () => forget("motor", "deadZone", "volts", "amps"),
  },
  model: {
    title: "Table 3.4",
    file: "tabel-3.4-parameter-model",
    total: true,
    head: () => ["Step PWM", "V (V)", "vss (mm/s)", "\u03c4 (s), saat 63,2% vss", "K = vss/V (mm/(V\u00b7s))"],
    rows: () => {
      const runs = MODEL_DUTIES.map((duty) => report.motor.empty[duty]);
      const gain = (run, i) => run.speed / voltsAt(MODEL_DUTIES[i]);
      const mean = (values) => values.reduce((sum, value) => sum + value, 0) / values.length;
      const allMoved = runs.every((run) => run && run.tau !== null);
      return [
        ...runs.map((run, i) => [`${MODEL_DUTIES[i]}%`, fixed(voltsAt(MODEL_DUTIES[i]), 1),
          ...(run ? [fixed(run.speed, 1), orDash(run.tau, 3), fixed(gain(run, i), 2)] : blank(3))]),
        ["Rata-rata", ...blank(2),
          ...(allMoved ? [fixed(mean(runs.map((run) => run.tau)), 3), fixed(mean(runs.map(gain)), 2)] : blank(2))],
      ];
    },
    filled: () => MODEL_DUTIES.some((duty) => report.motor.empty[duty]),
  },
  steps: {
    title: "Table 3.5",
    file: "tabel-3.5-step-loop-tertutup",
    head: () => ["Step setpoint (mm)", "Nilai target (mm)", "Terukur encoder (mm)", "Terukur VL53L0X (mm)",
      "Terukur penggaris (mm)", "Time response (s)"],
    rows: () => STEP_ROWS.map(([name]) => {
      const m = report.steps[name];
      return [name, fixed(m?.target, 1), fixed(m?.encoder, 1),
        typed("tof", name), typed("ruler", name), m ? orDash(m.settle, 2) : null];
    }),
    filled: () => hasAny("steps", "tof", "ruler"),
    clear: () => forget("steps", "tof", "ruler"),
  },
  graph: {
    title: "Graph 3.3",
    file: "grafik-3.3-dengan-dan-tanpa-beban",
    head: () => {
      const loaded = report.graph.loaded ? `beban ${report.graph.loaded.load} g` : "dengan beban";
      return ["Waktu (s)", "Kecepatan tanpa beban (mm/s)", `Kecepatan ${loaded} (mm/s)`,
        "Error tanpa beban (mm)", `Error ${loaded} (mm)`];
    },
    rows: () => {
      const { empty, loaded } = report.graph;
      const last = Math.max(...[empty, loaded].filter(Boolean).map((series) => series.points[series.points.length - 1].t));
      const rows = [];
      for (let i = 0; i * 0.02 <= last + 0.001; ++i) {
        const a = empty && pointAt(empty.points, i * 0.02);
        const b = loaded && pointAt(loaded.points, i * 0.02);
        rows.push([round(i * 0.02, 2), round(a?.speed, 1), round(b?.speed, 1), round(a?.error, 2), round(b?.error, 2)]);
      }
      return rows;
    },
    filled: () => hasAny("graph"),
    clear: () => forget("graph"),
  },
};

// Both moves on one time column needs values between their own samples.
function pointAt(points, t) {
  const i = lowerBound(points, t - 0.001);
  if (i === points.length) return null;
  if (i === 0) return points[0];
  const a = points[i - 1];
  const b = points[i];
  const share = Math.min(1, (t - a.t) / (b.t - a.t));
  return { speed: a.speed + share * (b.speed - a.speed), error: a.error + share * (b.error - a.error) };
}

function reportPicker(move) {
  const groups = { "Table 3.2": [], "Table 3.5": [], "Graph 3.3": [] };
  if (move.mode === "step") {
    for (const [scenario, name, zero] of TRANSIENT_ROWS) {
      if (!zero.every((key) => move[key] === 0)) continue;
      groups["Table 3.2"].push([`${scenario} ${name}`, () => {
        const { kp, ki, kd, delay, rise, peak, settle, overshoot, error } = move;
        report.transient[`${scenario} ${name}`] = { kp, ki, kd, delay, rise, peak, settle, overshoot, error };
      }]);
    }
    const step = move.fromLevel && STEP_ROWS.find(([, levels]) => levels === move.level - move.fromLevel);
    if (step) {
      groups["Table 3.5"].push([`Step ${step[0]} mm`, () => {
        report.steps[step[0]] = { target: move.to, encoder: move.to - move.error, settle: move.settle };
      }]);
    }
  }
  groups["Graph 3.3"].push([move.load ? `With load, ${move.load} g` : "Without load", () => {
    report.graph[move.load ? "loaded" : "empty"] = {
      load: move.load,
      name: `Move to level ${move.level}, ${move.mode}, Kp ${gainText(move.kp)}, Ki ${gainText(move.ki)}, Kd ${gainText(move.kd)}`,
      points: move.samples.map((s, i) => ({
        t: round(s.t, 3), speed: round(speedAt(move.samples, i), 2), error: round(s.target - s.y, 2),
      })),
    };
  }]);

  const picker = document.createElement("select");
  picker.setAttribute("aria-label", `Use move ${move.id} in the report`);
  picker.append(new Option("Choose a row", ""));
  const actions = [];
  for (const [title, choices] of Object.entries(groups)) {
    if (!choices.length) continue;
    const group = document.createElement("optgroup");
    group.label = title;
    for (const [name, use] of choices) {
      group.append(new Option(name, actions.length));
      actions.push([`${title}, ${name}`, use]);
    }
    picker.append(group);
  }
  picker.onchange = () => {
    const [place, use] = actions[Number(picker.value)];
    picker.value = "";
    use();
    reportChanged();
    notify(`Move ${move.id} is saved in ${place}.`);
  };
  return picker;
}

function manualInput({ kind, key }, label) {
  const input = document.createElement("input");
  input.type = "number";
  input.inputMode = "decimal";
  input.step = "any";
  Object.assign(input, MANUAL[kind]);
  input.setAttribute("aria-label", label);
  input.onchange = () => {
    if (!input.reportValidity()) return;
    if (input.value === "") delete report[kind][key];
    else report[kind][key] = input.valueAsNumber;
    reportChanged();
  };
  return input;
}

for (const [name, table] of Object.entries(TABLES)) {
  const element = $(`t-${name}`);
  if (!element) continue;
  const heads = table.head();
  const head = element.createTHead().insertRow();
  for (const text of heads) {
    const th = document.createElement("th");
    th.scope = "col";
    th.textContent = text;
    head.append(th);
  }
  const body = element.createTBody();
  // The rows are fixed, so they are made once and typing is never interrupted.
  table.boxes = table.rows().map((cells) => {
    const row = body.insertRow();
    return cells.map((cell, column) => {
      const box = document.createElement(column === 0 ? "th" : "td");
      if (column === 0) box.scope = "row";
      else box.dataset.label = heads[column];
      if (cell?.kind) box.append(manualInput(cell, `${heads[column]}, ${cells[0]}`));
      row.append(box);
      return box;
    });
  });
  if (table.total) body.lastElementChild.className = "total";
}

function showReport() {
  for (const [name, table] of Object.entries(TABLES)) {
    const filled = table.filled();
    all(`[data-save="${name}"], [data-clear="${name}"]`).forEach((button) => (button.disabled = !filled));
    if (!table.boxes) continue;
    table.rows().forEach((cells, r) => cells.forEach((cell, c) => {
      const box = table.boxes[r][c];
      if (!cell?.kind) setText(box, cellText(cell));
      else if (document.activeElement !== box.firstChild) box.firstChild.value = report[cell.kind][cell.key] ?? "";
    }));
  }
  for (const [slot, id] of [["empty", "graph-empty"], ["loaded", "graph-loaded"]]) {
    const series = report.graph[slot];
    setText($(id), !series ? "No move chosen yet"
      : `${series.load} g. ${series.name}. ${series.points[series.points.length - 1].t.toFixed(1)} s recorded.`);
  }
  if (document.activeElement !== $("counts-per-turn")) $("counts-per-turn").value = report.countsPerTurn;
}

for (const button of all("[data-save]")) {
  const table = TABLES[button.dataset.save];
  button.setAttribute("aria-label", `Save ${table.title} as CSV`);
  button.onclick = () => saveCsv(table.file, [table.head(), ...table.rows().map((cells) =>
    cells.map((cell) => (cell?.kind ? report[cell.kind][cell.key] ?? null : cell)))]);
}
for (const button of all("[data-clear]")) {
  const table = TABLES[button.dataset.clear];
  button.setAttribute("aria-label", `Clear ${table.title}`);
  button.onclick = () => {
    const more = table === TABLES.motor ? " Table 3.4 uses the same runs and is cleared too." : "";
    if (!confirm(`Clear every value in ${table.title}?${more} This cannot be undone.`)) return;
    table.clear();
    reportChanged();
  };
}

$("csv-format").value = store("lift.csvFormat") === "comma" ? "comma" : "point";
$("csv-format").onchange = () => {
  store("lift.csvFormat", $("csv-format").value);
  showReport();
};
$("counts-per-turn").onchange = () => {
  const counts = readField($("counts-per-turn"), "Counts per turn");
  if (counts === null) return;
  report.countsPerTurn = counts;
  reportChanged();
  render();
};

// -------------------------------------------------------------- motor test

let testing = null; // {setup, name, going, step, steps} while this page runs a test
let testRun = null; // samples of the last finished run

const waiting = new Set(); // {ready, resolve, reject, deadline}

// Resolves on the first live message for which ready() is true.
function until(ready, seconds) {
  return new Promise((resolve, reject) => {
    waiting.add({ ready, resolve, reject, deadline: performance.now() + 1000 * seconds });
  });
}

function checkWaiting() {
  for (const entry of waiting) {
    if (entry.ready()) {
      waiting.delete(entry);
      entry.resolve();
    } else if (performance.now() > entry.deadline) {
      waiting.delete(entry);
      entry.reject(new Error("The lift did not react in time, so the motor test stopped."));
    }
  }
}

function giveUpWaiting(reason) {
  for (const entry of waiting) entry.reject(new Error(reason));
  waiting.clear();
}

const JOBS = [["all", "Dead zone, then 10 to 100%"], ["zone", "Dead zone only"],
  ...DUTIES.map((duty) => [String(duty), `${duty}% only`])];
$("test-job").append(...JOBS.map(([value, name]) => new Option(name, value)));

const chosenSetup = () => document.querySelector('input[name="setup"]:checked').value;

$("test-run").onclick = async () => {
  const job = $("test-job").value;
  const setup = chosenSetup();
  const list = job === "all" ? ["zone", ...DUTIES] : [job === "zone" ? job : Number(job)];
  try {
    for (const [i, what] of list.entries()) {
      testing = { name: what === "zone" ? "Dead zone" : `${what}% power`, step: i, steps: list.length };
      render();
      await measureMotor(setup, what);
      reportChanged();
    }
    notify("Motor test finished. The values are in the tables.");
  } catch (error) {
    notify(error.message);
  }
  testing = null;
  render();
};

async function measureMotor(setup, what) {
  // Weak Wi-Fi drops samples, and a time constant needs all of them.
  for (let tries = 0; tries < 3; ++tries) {
    if (setup !== "off") await goToBottom();
    await until(() => Math.abs(live.vel) < 1, 5);
    const run = await runMotor(setup, what);
    if (!complete(run)) continue;
    if (what === "zone") report.deadZone[setup] = dutyAtStart(run);
    else report.motor[setup][what] = measureStep(run);
    return;
  }
  throw new Error("Too much data was lost on the way to this page. Move closer to the lift and start again.");
}

async function goToBottom() {
  testing.going = true;
  const before = live.noticeSeq;
  send({ cmd: "home" });
  await until(() => live.state === "homing" || live.noticeSeq !== before, 3);
  await until(() => live.state !== "homing", 90);
  if (live.noticeSeq === before || live.notice !== "homeDone") throw new Error("Motor test stopped.");
  testing.going = false;
}

async function runMotor(setup, what) {
  const cabin = setup !== "off";
  const { noticeSeq: before, move: { id } } = live;
  testRun = null;
  send(what === "zone" ? { cmd: "deadZone", cabin } : { cmd: "motorTest", duty: what, cabin });
  await until(() => live.move.id !== id || live.noticeSeq !== before, 3);
  await until(() => live.state !== "motorTest" && recording === null, 30);
  // Any other notice has already told the person what went wrong.
  if (live.noticeSeq === before) throw new Error("Motor test stopped.");
  if (live.notice !== "motorTestDone") throw new Error(noticeText(live.notice));
  return testRun;
}

function complete(run) {
  if (!run || run.samples.length < 10) return false;
  if (Math.abs(run.samples[0].y - run.from) > 0.5) return false;
  return run.samples.every((s, i) => i === 0 || s.t - run.samples[i - 1].t < 0.05);
}

// Steady speed is the slope of the last third. The time constant is when the
// speed first passes 63.2% of it, counted from the moment power went on.
function measureStep({ samples: list }) {
  const last = list[list.length - 1];
  const from = list[Math.floor((list.length * 2) / 3)];
  const speed = (last.y - from.y) / (last.t - from.t);
  const counts = speed * config.countsPerMm;
  if (speed < 0.5) return { speed: 0, counts: 0, tau: null };
  const goal = 0.632 * speed;
  let slower = { t: 0, speed: 0 };
  for (let i = 1; i < list.length; ++i) {
    const now = { t: list[i].t, speed: speedAt(list, i) };
    if (now.speed >= goal) {
      const share = (goal - slower.speed) / (now.speed - slower.speed);
      return { speed, counts, tau: slower.t + share * (now.t - slower.t) };
    }
    slower = now;
  }
  return { speed, counts, tau: null };
}

// Power was still rising while the motor picked up speed, so look back to the
// last sample at rest.
function dutyAtStart({ samples: list }) {
  const lowest = Math.min(...list.map((s) => s.y));
  return list.filter((s) => s.y <= lowest + 0.1).pop().out;
}

const SETUP_TEXT = {
  off: "Take the cable off the drum as well, or it winds up. Each run takes 5 s, long enough to read a multimeter on the motor.",
  empty: "Nothing in the cabin. Before each run it goes down to level 1, then it runs up and stops below level 3.",
  loaded: "Put 100 g in the cabin. Before each run it goes down to level 1, then it runs up and stops below level 3.",
};

function renderBench(learned, busy, fault) {
  const setup = chosenSetup();
  const locked = setup !== "off" && !learned;
  setText($("setup-text"), SETUP_TEXT[setup]);
  $("test-run").disabled = !online || busy || fault || locked;
  all('input[name="setup"], #test-job').forEach((control) => (control.disabled = testing !== null));
  setText($("test-why"), !online ? "Connecting to the lift."
    : testing ? "Stop, or any button on the lift, ends it."
    : fault ? "Reset the fault first."
    : locked ? "Learn the levels first, in Set-up, step 3."
    : busy ? "Wait until the cabin is parked."
    : "Keep hands and tools clear of the drum and the cabin.");
  $("test-progress").hidden = testing === null;
  if (testing) {
    $("test-bar").max = testing.steps;
    $("test-bar").value = testing.step;
    setText($("test-step"), `${testing.name}, ${testing.step + 1} of ${testing.steps}` +
      `${testing.going ? ". Going to level 1 first" : ""}`);
  }
  $("report-estimate").hidden = !(learned && !config.travelMeasured);
  const across = learned && config.travelMeasured ? report.countsPerTurn / (config.countsPerMm * Math.PI) : null;
  setText($("drum"), "It scales every rpm. 11 pulses \u00d7 4 \u00d7 gearbox ratio: 1320 for a 1:30 gearbox." +
    (across ? ` With your measured travel this means a drum ${number(across, 1)} mm across. If yours is different, correct the number.` : ""));
}

all('input[name="setup"]').forEach((radio) => (radio.onchange = render));

// ------------------------------------------------------------------- start

function frame() {
  if (!$("run").hidden && !paused) drawLive();
  requestAnimationFrame(frame);
}

applyTheme(store("lift.theme") === "light" ? "light" : "dark");
showReport();
showPage();
render();
document.fonts?.ready.then(() => drawCompare());
connect();
requestAnimationFrame(frame);
