// The robot on the left of every screen. Its face shows what the robot shows,
// and its head can be dragged to move the real one.

import { Face, loadFace, playFace } from './qgif';
import { el } from './ui';

export type Key = [pan: number, tilt: number, ms: number];

const DEPTH = 112;        // of the head, in px
const LAYER_GAP = 3;

let pan = 0;
let tilt = 0;
let panLimit = 60;
let tiltLimit = 25;
let onDrag: (pan: number, tilt: number) => void = () => undefined;

const reduced = matchMedia('(prefers-reduced-motion: reduce)');
const clamp = (v: number, limit: number): number => Math.max(-limit, Math.min(limit, v));

// ---------------------------------------------------------------- head

export const pose = (): { pan: number; tilt: number } => ({ pan, tilt });

export function setLimits(panMax: number, tiltMax: number): void {
  panLimit = panMax;
  tiltLimit = tiltMax;
}

export function setPose(nextPan: number, nextTilt: number): void {
  pan = nextPan;
  tilt = nextTilt;
  el('head').style.transform = `rotateY(${pan.toFixed(1)}deg) rotateX(${tilt.toFixed(1)}deg)`;
  el('pose').textContent = `${Math.round(pan)}° turn, ${Math.round(tilt)}° tilt`;
}

let gestureTimer = 0;

export function stopGesture(): void {
  clearInterval(gestureTimer);
}

/** Moves the drawn head the way the firmware moves the real one. */
export function playGesture(keys: Key[], { vary = true, tilts = true } = {}): void {
  stopGesture();
  if (reduced.matches) {
    setPose(0, 0);
    return;
  }
  const size = vary ? 0.85 + Math.random() * 0.25 : 1;
  const side = vary && Math.random() < 0.5 ? -1 : 1;
  let k = 0;
  let from = [pan, tilt];
  let start = performance.now();
  gestureTimer = window.setInterval(() => {
    const target = [keys[k][0] * size * side, tilts ? keys[k][1] * size : 0];
    const x = Math.min(1, (performance.now() - start) / keys[k][2]);
    const ease = x * x * (3 - 2 * x);
    setPose(from[0] + (target[0] - from[0]) * ease, from[1] + (target[1] - from[1]) * ease);
    if (x < 1) return;
    from = target;
    start = performance.now();
    if (++k >= keys.length) {
      stopGesture();
      setPose(0, 0);
    }
  }, 20);
}

function initDrag(): void {
  const grip = el('grip');
  let start: { x: number; y: number; pan: number; tilt: number } | null = null;

  grip.addEventListener('pointerdown', (e) => {
    grip.setPointerCapture(e.pointerId);
    stopGesture();
    start = { x: e.clientX, y: e.clientY, pan, tilt };
    grip.classList.add('held');
  });
  grip.addEventListener('pointermove', (e) => {
    if (!start) return;
    onDrag(
      Math.round(clamp(start.pan + (e.clientX - start.x) * 0.4, panLimit)),
      Math.round(clamp(start.tilt - (e.clientY - start.y) * 0.3, tiltLimit)),
    );
  });
  const release = (): void => {
    start = null;
    grip.classList.remove('held');
  };
  grip.addEventListener('pointerup', release);
  grip.addEventListener('pointercancel', release);

  grip.addEventListener('keydown', (e) => {
    const step: Record<string, [number, number]> = {
      ArrowLeft: [-5, 0], ArrowRight: [5, 0], ArrowUp: [0, 5], ArrowDown: [0, -5],
    };
    if (e.key === 'Home') onDrag(0, 0);
    else if (step[e.key]) {
      onDrag(clamp(Math.round(pan) + step[e.key][0], panLimit), clamp(Math.round(tilt) + step[e.key][1], tiltLimit));
    } else return;
    e.preventDefault();
    stopGesture();
  });
  el('face-forward').addEventListener('click', () => onDrag(0, 0));
}

// A rounded block is drawn as a stack of rounded slices.
function buildHead(): void {
  const head = el('head');
  for (let z = -DEPTH / 2; z <= DEPTH / 2; z += LAYER_GAP) {
    const slice = document.createElement('div');
    slice.className = 'slice';
    slice.style.transform = `translateZ(${z}px)`;
    slice.style.setProperty('--shade', String(Math.round((1 - (z + DEPTH / 2) / DEPTH) * 100)));
    head.prepend(slice);
  }
}

// ---------------------------------------------------------------- face

let stopFace: () => void = () => undefined;
let token = 0;
let currentFace = 'emotion_happy.qgif';
let live = 0;                 // timer of a drawn screen, such as the clock

export const shownFace = (): string => currentFace;

export function caption(title: string, detail: string): void {
  el('stage-title').textContent = title;
  el('stage-detail').textContent = detail;
}

function clear(): number {
  stopFace();
  stopFace = () => undefined;
  clearInterval(live);
  live = 0;
  return ++token;
}

/** Shows a face, from the library unless one is given. */
export function showFace(filename: string, face?: Face): void {
  currentFace = filename;
  const mine = clear();
  const start = (f: Face): void => {
    if (mine === token) stopFace = playFace(el<HTMLCanvasElement>('screen'), f);
  };
  if (face) start(face);
  else loadFace(filename).then(start, () => undefined);
}

/** Shows something drawn here, such as the clock. Kept to pure black and white. */
export function showDrawing(draw: (ctx: CanvasRenderingContext2D) => void, everyMs: number): void {
  clear();
  const ctx = el<HTMLCanvasElement>('screen').getContext('2d', { willReadFrequently: true });
  if (!ctx) return;
  const paint = (): void => {
    ctx.fillStyle = '#000';
    ctx.fillRect(0, 0, 128, 64);
    ctx.fillStyle = ctx.strokeStyle = '#fff';
    draw(ctx);
    const image = ctx.getImageData(0, 0, 128, 64);
    for (let i = 0; i < image.data.length; i += 4) {
      const lit = image.data[i] > 110 ? 255 : 0;
      image.data[i] = image.data[i + 1] = image.data[i + 2] = lit;
    }
    ctx.putImageData(image, 0, 0);
  };
  paint();
  live = window.setInterval(paint, everyMs);
}

/** Back from a drawing to the last face. */
export function showLastFace(): void {
  if (live) showFace(currentFace);
}

export function initStage(drag: (pan: number, tilt: number) => void): void {
  onDrag = drag;
  buildHead();
  initDrag();
  setPose(0, 0);
  showFace(currentFace);
}
