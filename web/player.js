"use strict";

// Runs the game core (zentris.js / zentris.wasm) in the page: a fixed 60 Hz step like the
// desktop simulator, on-screen buttons for touch screens, the simulator's keyboard keys, and
// the soundtrack through Web Audio (audio-worklet.js).

const W = 320;
const H = 240;
const STEP_MS = 1000 / 60;

// Mirrors zentris::Action in src/core/game.h.
const Action = {
  Left: 1 << 0,
  Right: 1 << 1,
  Up: 1 << 2,
  Down: 1 << 3,
  HardDrop: 1 << 4,
  RotateCW: 1 << 5,
  RotateCCW: 1 << 6,
  Start: 1 << 7,
  Pause: 1 << 8,
};

// Same bindings as the simulator: arrows / WASD, Space drops, Z/J and X/K rotate.
const KEYS = {
  ArrowLeft: Action.Left, KeyA: Action.Left,
  ArrowRight: Action.Right, KeyD: Action.Right,
  ArrowUp: Action.Up, KeyW: Action.Up,
  ArrowDown: Action.Down, KeyS: Action.Down,
  Space: Action.HardDrop,
  KeyX: Action.RotateCW, KeyK: Action.RotateCW,
  KeyZ: Action.RotateCCW, KeyJ: Action.RotateCCW,
  Enter: Action.Start, NumpadEnter: Action.Start,
  KeyP: Action.Pause,
};

const DIRS = { up: Action.Up, down: Action.Down, left: Action.Left, right: Action.Right };

const keysHeld = new Set();
const pointers = new Map();  // pointerId -> { el, action }
// Presses since the last tick, so a tap shorter than one step still registers.
let latched = 0;

function heldMask() {
  let held = 0;
  for (const code of keysHeld) held |= KEYS[code];
  for (const p of pointers.values()) held |= p.action;
  return held;
}

function press(action) {
  latched |= action;
}

function releaseAll() {
  keysHeld.clear();
  pointers.clear();
  showPressed();
}

// --- On-screen controls ---------------------------------------------------------------

const dpad = document.getElementById("dpad");
const arms = [...dpad.querySelectorAll(".arm")];
const buttons = [...document.querySelectorAll("button[data-action]")];

function showPressed() {
  const active = new Set([...pointers.values()].map((p) => p.el));
  for (const el of buttons) el.classList.toggle("pressed", active.has(el));
  for (const el of arms) el.classList.toggle("pressed", active.has(el));
}

function buzz() {
  if (navigator.vibrate) navigator.vibrate(8);
}

for (const el of buttons) {
  const action = Action[el.dataset.action];
  el.addEventListener("pointerdown", (e) => {
    e.preventDefault();
    el.setPointerCapture(e.pointerId);
    pointers.set(e.pointerId, { el, action });
    press(action);
    buzz();
    showPressed();
  });
}

// The pad is one touch area: the direction follows the thumb as it slides between arms.
// A small dead zone in the middle; otherwise the dominant axis wins (no diagonals).
function dpadArm(e) {
  const r = dpad.getBoundingClientRect();
  const dx = (e.clientX - (r.left + r.width / 2)) / (r.width / 2);
  const dy = (e.clientY - (r.top + r.height / 2)) / (r.height / 2);
  if (Math.hypot(dx, dy) < 0.22) return null;
  const dir = Math.abs(dx) > Math.abs(dy) ? (dx < 0 ? "left" : "right") : (dy < 0 ? "up" : "down");
  return arms.find((a) => a.dataset.dir === dir);
}

function dpadUpdate(e) {
  const arm = dpadArm(e);
  const prev = pointers.get(e.pointerId);
  if (prev && prev.el === arm) return;
  if (arm) {
    const action = DIRS[arm.dataset.dir];
    pointers.set(e.pointerId, { el: arm, action });
    press(action);
    buzz();
  } else {
    pointers.set(e.pointerId, { el: null, action: 0 });
  }
  showPressed();
}

dpad.addEventListener("pointerdown", (e) => {
  e.preventDefault();
  dpad.setPointerCapture(e.pointerId);
  dpadUpdate(e);
});
dpad.addEventListener("pointermove", (e) => {
  if (pointers.has(e.pointerId)) dpadUpdate(e);
});

function pointerEnd(e) {
  if (pointers.delete(e.pointerId)) showPressed();
}
for (const type of ["pointerup", "pointercancel", "lostpointercapture"])
  document.addEventListener(type, pointerEnd, true);

// Long presses must not open menus; iOS also needs its pinch gesture blocked.
document.addEventListener("contextmenu", (e) => e.preventDefault());
document.addEventListener("gesturestart", (e) => e.preventDefault());
document.addEventListener("dblclick", (e) => e.preventDefault());

// --- Sound ----------------------------------------------------------------------------
//
// Pushed from the game loop like the simulator does it: after the frame's ticks, the wasm
// side renders enough to keep about AUDIO_QUEUE_S queued, and the worklet plays it. The
// soundtrack renders at the context's own rate, so nothing is resampled.

const AUDIO_QUEUE_S = 0.1;  // rides out an uneven frame; still feels immediate
const MAX_AUDIO_FRAMES = 8192;  // zentris_audio_render's limit

const soundButton = document.getElementById("sound");
const audio = { game: null, ctx: null, node: null, gain: null, end: 0 };  // end: when the queue runs dry
let muted = false;
try {
  muted = localStorage.getItem("zentris.muted") === "1";
} catch (e) {}

function showMuted() {
  soundButton.setAttribute("aria-pressed", String(muted));
  if (audio.gain) audio.gain.gain.value = muted ? 0 : 1;
}

function toggleMute() {
  muted = !muted;
  try {
    localStorage.setItem("zentris.muted", muted ? "1" : "0");
  } catch (e) {}
  showMuted();
}

// Browsers only start audio from a user gesture, so the context is made on the first one.
// Nothing in the game happens before an input, so the soundtrack still sees it all.
function unlockAudio() {
  if (!audio.game) return;
  if (!audio.ctx) {
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!AC) return;
    const ctx = new AC({ latencyHint: "interactive" });
    audio.ctx = ctx;
    if (!ctx.audioWorklet) return;  // old browser, or not a secure context: no sound
    audio.game._zentris_audio_init(ctx.sampleRate);
    ctx.audioWorklet.addModule("audio-worklet.js").then(() => {
      const node = new AudioWorkletNode(ctx, "zentris-output",
                                        { numberOfInputs: 0, outputChannelCount: [1] });
      const gain = ctx.createGain();
      node.connect(gain).connect(ctx.destination);
      audio.node = node;
      audio.gain = gain;
      showMuted();
    }).catch((err) => console.warn("No sound:", err));
  }
  if (audio.ctx.state !== "running" && !document.hidden) audio.ctx.resume().catch(() => {});
}

for (const type of ["pointerdown", "pointerup", "touchend", "keydown"])
  window.addEventListener(type, unlockAudio, true);

function feedAudio() {
  const { ctx, node, game } = audio;
  if (!node || ctx.state !== "running") return;
  const now = ctx.currentTime;
  if (audio.end < now) audio.end = now;  // ran dry (a stall, a hidden tab)
  const frames = Math.min(Math.floor((now + AUDIO_QUEUE_S - audio.end) * ctx.sampleRate),
                          MAX_AUDIO_FRAMES);
  if (frames < 128) return;  // one render quantum at least
  const ptr = game._zentris_audio_render(frames) >> 2;
  const chunk = game.HEAPF32.slice(ptr, ptr + frames);
  node.port.postMessage(chunk, [chunk.buffer]);
  audio.end += frames / ctx.sampleRate;
}

// No focus on press, so Space (hard drop) can't toggle it again afterwards.
soundButton.addEventListener("pointerdown", (e) => e.preventDefault());
soundButton.addEventListener("click", toggleMute);
showMuted();

// --- Keyboard -------------------------------------------------------------------------

window.addEventListener("keydown", (e) => {
  if (e.code === "KeyM" && !e.repeat && !e.ctrlKey && !e.metaKey && !e.altKey) {
    e.preventDefault();
    toggleMute();
    return;
  }
  if (!(e.code in KEYS) || e.ctrlKey || e.metaKey || e.altKey) return;
  e.preventDefault();
  if (!e.repeat) press(KEYS[e.code]);
  keysHeld.add(e.code);
});
window.addEventListener("keyup", (e) => keysHeld.delete(e.code));
window.addEventListener("blur", releaseAll);

// --- Screen ---------------------------------------------------------------------------

const box = document.getElementById("screen-box");
const canvas = document.getElementById("screen");
const ctx = canvas.getContext("2d");
const image = ctx.createImageData(W, H);
const statusLine = document.getElementById("status");

// Fills the box. Phones are too narrow to give up space for whole-pixel scaling, and at
// their pixel densities the slightly uneven pixels are hard to see.
function fitScreen() {
  const r = box.getBoundingClientRect();
  const scale = Math.min(r.width / W, r.height / H);
  canvas.style.width = `${W * scale}px`;
  canvas.style.height = `${H * scale}px`;
}

new ResizeObserver(fitScreen).observe(box);
window.addEventListener("resize", fitScreen);
fitScreen();

// --- Game loop ------------------------------------------------------------------------

createZentris().then((game) => {
  const seed = crypto.getRandomValues(new Uint32Array(1))[0];
  game._zentris_init(seed);
  audio.game = game;
  statusLine.textContent = "";

  const tick = () => {
    game._zentris_tick(heldMask() | latched);
    latched = 0;
  };

  // Leaving the page (app switch, locked phone) pauses a running game.
  // The sound stops with it and comes back with the page.
  document.addEventListener("visibilitychange", () => {
    if (audio.ctx) {
      if (document.hidden) audio.ctx.suspend().catch(() => {});
      else audio.ctx.resume().catch(() => {});
    }
    if (!document.hidden) return;
    releaseAll();
    if (game._zentris_playing()) {
      tick();  // flush presses still waiting for a tick
      press(Action.Pause);
      tick();
    }
  });

  let last = performance.now();
  let acc = STEP_MS;  // draw the first frame right away

  function frame(now) {
    acc = Math.min(acc + now - last, 5 * STEP_MS);  // don't spiral after a stall
    last = now;
    let stepped = false;
    while (acc >= STEP_MS) {
      tick();
      acc -= STEP_MS;
      stepped = true;
    }
    if (stepped) {
      const ptr = game._zentris_render();
      image.data.set(game.HEAPU8.subarray(ptr, ptr + W * H * 4));
      ctx.putImageData(image, 0, 0);
    }
    feedAudio();
    requestAnimationFrame(frame);
  }
  requestAnimationFrame(frame);
}).catch((err) => {
  statusLine.textContent = "Could not start the game.";
  console.error(err);
});
