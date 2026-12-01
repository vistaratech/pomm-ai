// Clock, photo studio, route and home screens.

import { connected, needRobot, onRobot, send } from './robot';
import { caption, showDrawing } from './stage';
import { el, log, toast, wait } from './ui';

const remember = (key: string, value: string): void => {
  try {
    localStorage.setItem(key, value);
  } catch { /* storage is blocked */ }
};
const recall = (key: string): string | null => {
  try {
    return localStorage.getItem(key);
  } catch {
    return null;
  }
};

const PIXEL = "'Pixelify Sans', monospace";

// ---------------------------------------------------------------- clock

const is24 = (): boolean => el<HTMLInputElement>('clock-24').checked;

function timeParts(): { time: string; half: string; date: string } {
  const now = new Date();
  const hours = is24() ? now.getHours() : now.getHours() % 12 || 12;
  return {
    time: `${String(hours).padStart(2, '0')}:${String(now.getMinutes()).padStart(2, '0')}`,
    half: is24() ? '' : now.getHours() < 12 ? 'AM' : 'PM',
    date: now.toLocaleDateString('en-GB', { weekday: 'short', day: 'numeric', month: 'short' }),
  };
}

function drawClock(ctx: CanvasRenderingContext2D): void {
  const { time, half, date } = timeParts();
  ctx.textAlign = 'center';
  ctx.font = `34px ${PIXEL}`;
  ctx.fillText(time, half ? 54 : 64, 37);
  if (half) {
    ctx.font = `13px ${PIXEL}`;
    ctx.fillText(half, 112, 37);
  }
  ctx.font = `13px ${PIXEL}`;
  ctx.fillText(date, 64, 57);
}

export function openClock(): void {
  caption('Clock', connected() ? 'On your robot' : 'Preview. Connect your robot to show it there.');
  showDrawing(drawClock, 1000);
  void send('CLOCK');
}

function initClock(): void {
  const tz = el<HTMLSelectElement>('clock-tz');
  const full = el<HTMLInputElement>('clock-24');
  tz.value = recall('pommai_tz') || 'Asia/Kolkata';
  if (!tz.value) tz.value = 'Etc/UTC';   // saved by an older version
  full.checked = recall('pommai_24h') === '1';

  const tick = (): void => {
    const { time, half } = timeParts();
    el('clock-time').textContent = time;
    el('clock-half').textContent = half;
    el('clock-date').textContent = new Date().toLocaleDateString('en-GB', {
      weekday: 'long', day: 'numeric', month: 'long', year: 'numeric',
    });
  };
  tick();
  setInterval(tick, 1000);

  full.addEventListener('change', () => {
    tick();
    remember('pommai_24h', full.checked ? '1' : '0');
    void send(`FMT24:${full.checked ? 1 : 0}`);
  });
  tz.addEventListener('change', () => {
    remember('pommai_tz', tz.value);
    void send(`TZ:${tz.value}`);
  });
  el('clock-show').addEventListener('click', async () => {
    if (needRobot() && await send('CLOCK')) toast('Clock is on your robot');
  });
  el('clock-sync').addEventListener('click', async () => {
    if (!needRobot()) return;
    await send(`TZ:${tz.value}`);
    await wait(60);
    await send(`FMT24:${full.checked ? 1 : 0}`);
    await wait(60);
    const ok = await send(`TIME:${Math.floor(Date.now() / 1000)}`);
    toast(ok ? 'Time sent to your robot' : 'Could not reach the robot');
  });
}

// ---------------------------------------------------------------- studio

let bitmap: Uint8Array | null = null;
let picture: HTMLImageElement | null = null;
let camera: MediaStream | null = null;
let cameraTimer = 0;
const preview = document.createElement('canvas');
preview.width = 128;
preview.height = 64;

function toBitmap(source: CanvasImageSource, w: number, h: number): Uint8Array {
  const ctx = preview.getContext('2d', { willReadFrequently: true })!;
  const scale = Math.max(128 / w, 64 / h);
  ctx.drawImage(source, (128 - w * scale) / 2, (64 - h * scale) / 2, w * scale, h * scale);
  const image = ctx.getImageData(0, 0, 128, 64);

  const brightness = Number(el<HTMLInputElement>('photo-bright').value);
  const contrast = Number(el<HTMLInputElement>('photo-contrast').value);
  const invert = el<HTMLInputElement>('photo-invert').checked;
  const dither = el<HTMLInputElement>('photo-dither').checked;

  const gray = new Float32Array(128 * 64);
  for (let i = 0; i < gray.length; i++) {
    const [r, g, b] = [image.data[i * 4], image.data[i * 4 + 1], image.data[i * 4 + 2]];
    gray[i] = Math.max(0, Math.min(255, (0.299 * r + 0.587 * g + 0.114 * b - 128) * contrast + 128 + brightness));
  }
  const bits = new Uint8Array(1024);
  for (let y = 0; y < 64; y++) {
    for (let x = 0; x < 128; x++) {
      const i = y * 128 + x;
      const on = gray[i] >= 128;
      if (dither) {   // Floyd-Steinberg
        const error = gray[i] - (on ? 255 : 0);
        if (x < 127) gray[i + 1] += (error * 7) / 16;
        if (y < 63) {
          if (x > 0) gray[i + 127] += (error * 3) / 16;
          gray[i + 128] += (error * 5) / 16;
          if (x < 127) gray[i + 129] += error / 16;
        }
      }
      const lit = on !== invert;
      if (!lit) bits[i >> 3] |= 1 << (7 - (i & 7));   // 1 = dark
      image.data[i * 4] = image.data[i * 4 + 1] = image.data[i * 4 + 2] = lit ? 255 : 0;
      image.data[i * 4 + 3] = 255;
    }
  }
  ctx.putImageData(image, 0, 0);
  return bits;
}

function reprocess(): void {
  const video = el<HTMLVideoElement>('photo-video');
  if (camera && video.videoWidth) bitmap = toBitmap(video, video.videoWidth, video.videoHeight);
  else if (picture) bitmap = toBitmap(picture, picture.width, picture.height);
}

function setSource(source: 'picture' | 'camera'): void {
  el('photo-from-picture').setAttribute('aria-pressed', String(source === 'picture'));
  el('photo-from-camera').setAttribute('aria-pressed', String(source === 'camera'));
  el('photo-choose').hidden = source === 'camera';
}

export function stopCamera(): void {
  clearInterval(cameraTimer);
  camera?.getTracks().forEach((t) => t.stop());
  camera = null;
  setSource('picture');
}

export function openStudio(): void {
  caption('Studio', picture ? 'Your picture, as the robot will show it' : 'Choose a picture or start the camera');
  showDrawing((ctx) => {
    if (bitmap) {
      ctx.drawImage(preview, 0, 0);
      return;
    }
    ctx.textAlign = 'center';
    ctx.font = `14px ${PIXEL}`;
    ctx.fillText('No picture yet', 64, 37);
  }, 100);
}

async function sendBitmap(last: string): Promise<boolean> {
  if (!bitmap) return false;
  await send('PHOTO_START');
  await wait(40);
  const hex = Array.from(bitmap, (b) => b.toString(16).padStart(2, '0')).join('');
  for (let i = 0; i < hex.length; i += 128) {
    await send(`PHOTO_DATA:${hex.slice(i, i + 128)}`);
    await wait(20);
  }
  return send(last);
}

function initStudio(): void {
  const file = el<HTMLInputElement>('photo-file');
  const bright = el<HTMLInputElement>('photo-bright');
  const contrast = el<HTMLInputElement>('photo-contrast');

  bright.addEventListener('input', () => {
    el('photo-bright-out').textContent = bright.value;
    reprocess();
  });
  contrast.addEventListener('input', () => {
    el('photo-contrast-out').textContent = `${contrast.value}×`;
    reprocess();
  });
  el('photo-invert').addEventListener('change', reprocess);
  el('photo-dither').addEventListener('change', reprocess);

  el('photo-choose').addEventListener('click', () => file.click());
  file.addEventListener('change', () => {
    const chosen = file.files?.[0];
    file.value = '';
    if (!chosen) return;
    const image = new Image();
    image.onload = () => {
      stopCamera();
      picture = image;
      el('photo-choose-text').textContent = chosen.name;
      reprocess();
      openStudio();
      URL.revokeObjectURL(image.src);
    };
    image.onerror = () => toast('That picture could not be opened');
    image.src = URL.createObjectURL(chosen);
  });

  el('photo-from-picture').addEventListener('click', () => {
    stopCamera();
    reprocess();
    openStudio();
  });
  el('photo-from-camera').addEventListener('click', async () => {
    try {
      camera = await navigator.mediaDevices.getUserMedia({
        video: { width: { ideal: 320 }, height: { ideal: 240 }, facingMode: 'user' }, audio: false,
      });
      const video = el<HTMLVideoElement>('photo-video');
      video.srcObject = camera;
      await video.play();
      setSource('camera');
      caption('Studio', 'Live from your camera');
      cameraTimer = window.setInterval(reprocess, 100);
    } catch (err) {
      stopCamera();
      toast(`Could not start the camera: ${(err as Error).message}`);
    }
  });

  el('photo-send').addEventListener('click', async () => {
    if (!bitmap) toast('Choose a picture or start the camera first');
    else if (needRobot()) toast(await sendBitmap('PHOTO_SHOW') ? 'Picture is on your robot' : 'Could not reach the robot');
  });
  el('photo-save').addEventListener('click', async () => {
    if (!bitmap) {
      toast('Choose a picture or start the camera first');
      return;
    }
    if (!needRobot()) return;
    const name = (el<HTMLInputElement>('photo-name').value.trim() || 'my_photo').replace(/[^a-zA-Z0-9_-]/g, '_');
    toast(await sendBitmap(`PHOTO_SAVE:${name}`) ? `Saved on your robot as ${name}` : 'Could not reach the robot');
  });
}

// ---------------------------------------------------------------- route

const route = { icon: 'RIGHT', dist: '250m', street: 'Anna Salai' };

// Arrows on a 40x40 grid, as SVG paths.
const ARROWS: Record<string, string> = {
  STRAIGHT: 'M20 36V6M9 17 20 6l11 11',
  RIGHT: 'M10 36V20q0-6 6-6h16M23 4l10 10-10 10',
  LEFT: 'M30 36V20q0-6-6-6H8M17 4 7 14l10 10',
  SLIGHT_RIGHT: 'M14 36V24L30 8M17 8h13v13',
  SLIGHT_LEFT: 'M26 36V24L10 8M23 8H10v13',
  SHARP_RIGHT: 'M10 36V8l20 18M31 13v14H17',
  SHARP_LEFT: 'M30 36V8L10 26M9 13v14h14',
  UTURN: 'M30 36V16a9 9 0 0 0-18 0v16M3 23l9 10 9-10',
  ROUNDABOUT: 'M20 36V27M20 27a9 9 0 1 1 9-9M22 11l7 8 8-7',
  ARRIVED: 'M11 37V5M11 6h20l-5 7 5 7H11',
};

function drawRoute(ctx: CanvasRenderingContext2D): void {
  ctx.save();
  ctx.translate(4, 4);
  ctx.lineWidth = 5;
  ctx.lineCap = ctx.lineJoin = 'round';
  ctx.stroke(new Path2D(ARROWS[route.icon] || ARROWS.STRAIGHT));
  ctx.restore();
  ctx.textAlign = 'left';
  ctx.font = `27px ${PIXEL}`;
  ctx.fillText(route.dist, 52, 33, 74);
  ctx.textAlign = 'center';
  ctx.font = `13px ${PIXEL}`;
  ctx.fillText(route.street, 64, 59, 124);
}

export function openRoute(): void {
  caption('Route', connected() ? 'Choose a turn to send it' : 'Preview. Connect your robot to send turns.');
  showDrawing(drawRoute, 400);
}

async function sendRoute(): Promise<void> {
  openRoute();
  if (!connected()) return;
  const ok = await send(`NAV:${route.icon}:${route.dist}:${route.street}`);
  if (ok) caption('Route', 'On your robot');
  else toast('Could not reach the robot');
}

const NS = 'http://www.w3.org/2000/svg';
function arrowIcon(name: string): SVGElement {
  const svg = document.createElementNS(NS, 'svg');
  svg.setAttribute('viewBox', '0 0 40 40');
  svg.setAttribute('aria-hidden', 'true');
  svg.classList.add('arrow');
  const path = document.createElementNS(NS, 'path');
  path.setAttribute('d', ARROWS[name]);
  svg.append(path);
  return svg;
}

function initRoute(): void {
  const icon = el<HTMLSelectElement>('route-icon');
  const dist = el<HTMLInputElement>('route-dist');
  const street = el<HTMLInputElement>('route-street');

  const read = (): void => {
    route.icon = icon.value;
    route.dist = dist.value.trim() || '0m';
    route.street = street.value.trim();
  };
  [icon, dist, street].forEach((input) => input.addEventListener('input', () => {
    read();
    openRoute();
  }));

  const quick: [string, string, string, string][] = [
    ['LEFT', '150m', 'Anna Salai', 'Left'], ['STRAIGHT', '1.2km', 'GST Road', 'Straight'],
    ['RIGHT', '250m', '100 Feet Rd', 'Right'], ['UTURN', '50m', 'U-Turn Point', 'U-turn'],
    ['ROUNDABOUT', '200m', 'Rotary Exit 2', 'Roundabout'], ['ARRIVED', '0m', 'You have arrived', 'Arrived'],
  ];
  quick.forEach(([id, d, s, label]) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.className = 'turn';
    const text = document.createElement('span');
    text.textContent = label;
    const small = document.createElement('small');
    small.textContent = d;
    b.append(arrowIcon(id), text, small);
    b.addEventListener('click', () => {
      icon.value = id;
      dist.value = d;
      street.value = s;
      read();
      void sendRoute();
    });
    el('route-quick').append(b);
  });

  el('route-send').addEventListener('click', () => {
    read();
    if (needRobot()) void sendRoute();
  });
  el('route-stop').addEventListener('click', async () => {
    if (needRobot() && await send('NAV:STOP')) toast('Route stopped');
  });
}

// ---------------------------------------------------------------- home

const relays = [false, false];

function showRelay(ch: number, on: boolean): void {
  relays[ch] = on;
  el<HTMLInputElement>(`relay-${ch + 1}`).checked = on;
  el(`relay-card-${ch + 1}`).classList.toggle('on', on);
  el(`relay-state-${ch + 1}`).textContent = on ? 'On' : 'Off';
}

export async function openHome(): Promise<void> {
  if (await send('STATUS')) return;
  try {   // works when this page is served on the robot's own network
    const res = await fetch('/api/relay');
    if (!res.ok || !res.headers.get('content-type')?.includes('json')) return;
    const state = await res.json();
    showRelay(0, !!state.r1);
    showRelay(1, !!state.r2);
  } catch { /* not on that network */ }
}

async function setRelay(ch: number, on: boolean): Promise<void> {
  if (!needRobot()) {
    showRelay(ch, relays[ch]);
    return;
  }
  if (await send(`R${ch + 1}:${on ? 1 : 0}`)) showRelay(ch, on);
  else {
    showRelay(ch, relays[ch]);
    toast('Could not reach the robot');
  }
}

function initHome(): void {
  [0, 1].forEach((ch) => {
    const input = el<HTMLInputElement>(`relay-${ch + 1}`);
    input.addEventListener('change', () => void setRelay(ch, input.checked));
    document.querySelectorAll<HTMLElement>(`#relay-card-${ch + 1} [data-sec]`).forEach((b) => {
      b.addEventListener('click', async () => {
        if (!needRobot()) return;
        if (await send(`TIMER:${ch + 1}:${b.dataset.sec}`)) {
          showRelay(ch, true);
          toast(`On for ${b.textContent}, then off`);
        } else toast('Could not reach the robot');
      });
    });
  });
  el('relays-off').addEventListener('click', async () => {
    if (!needRobot()) return;
    await setRelay(0, false);
    await wait(60);
    await setRelay(1, false);
  });
  el('relays-sync').addEventListener('click', () => {
    if (needRobot()) void openHome();
  });
  onRobot({
    message: (text) => {
      if (text.startsWith('OK:') || text.startsWith('AUTO:')) return;
      [0, 1].forEach((ch) => {
        const found = text.match(new RegExp(`R${ch + 1}:([01])`));
        if (found) showRelay(ch, found[1] === '1');
      });
    },
  });
}

export function initScreens(): void {
  initClock();
  initStudio();
  initRoute();
  initHome();
  log('Ready');
}
