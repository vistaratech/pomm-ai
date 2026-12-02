// Reactions: faces, head motion and sounds together, by hand or automatic.
// Talks to the robot with the commands in firmware/src/reactions_api.h.
// Without a robot, everything still previews on the stage.

import { animateOnPoint, screenCanvas, watchThumbnail } from './faces';
import { connected, onRobot, openRobotSheet, send } from './robot';
import { Key, caption, playGesture, setLimits, setPose, showFace, stopGesture } from './stage';
import { el, toast } from './ui';

// ------------------------------------------------------------ content

// Same gestures as firmware/src/servo_motion.cpp: [pan, tilt, milliseconds]
const GESTURES: Record<string, Key[]> = {
  PERK: [[10, 8, 150], [0, 0, 250]],
  NOD: [[0, -14, 200], [0, 8, 220], [0, -14, 220], [0, 6, 200], [0, 0, 200]],
  WIGGLE: [[20, 8, 200], [-20, 8, 300], [15, 8, 250], [0, 0, 200]],
  SHAKE: [[30, -6, 200], [-30, -6, 300], [30, -6, 300], [-30, -6, 300], [0, 0, 250]],
  STARTLE: [[12, 18, 120], [10, 18, 350], [0, 0, 600]],
  DROOP: [[-10, -18, 1200], [-10, -18, 1500], [0, 0, 1200]],
  YAWN: [[0, 18, 900], [0, 18, 700], [0, -12, 900], [0, 0, 700]],
  LOOK: [[25, 12, 500], [25, 12, 700], [-25, 12, 800], [-25, 12, 500], [0, 0, 500]],
  PEEK: [[45, -8, 900], [45, 8, 800], [0, 0, 700]],
  SCAN: [[50, -6, 1000], [-50, 8, 1800], [0, 0, 1000]],
  SWAY: [[15, 8, 600], [-15, -6, 1000], [15, 8, 1000], [0, 0, 600]],
  TREMBLE: [[6, -4, 80], [-6, -6, 100], [6, -4, 100], [-6, -6, 100], [6, -4, 100], [-6, -6, 100], [0, 0, 100]],
  DOUBLE: [[20, 0, 500], [20, 0, 300], [-8, 12, 180], [-8, 12, 700], [0, 0, 300]],
  DANCE: [[25, 10, 300], [-25, -10, 350], [25, 10, 350], [-25, -10, 350], [15, 6, 250], [-15, -6, 250], [0, 0, 250]],
  BUZZ: [[15, 8, 180], [5, -5, 120], [25, 10, 200], [12, -5, 150], [35, 8, 250], [-10, 0, 400], [0, 0, 250]],
  LAUGH: [[4, 8, 110], [-4, -6, 140], [4, 8, 140], [-4, -6, 140], [4, 8, 140], [-4, -6, 140], [0, 0, 120]],
  TEST: [[30, 0, 700], [-30, 0, 1100], [0, 0, 700], [0, 0, 500], [0, 15, 700], [0, -15, 1100], [0, 0, 700]],
};

const GROUPS = ['Cheerful', 'Playful', 'Curious', 'Upset', 'Sleepy', 'Characters', 'More'];

interface Info { label: string; group: number; face: string; gesture: string }
const r = (label: string, group: number, face: string, gesture: string): Info => ({ label, group, face, gesture });

// Faces as in firmware/src/reactions.cpp
const REACTIONS: Record<string, Info> = {
  hello:      r('Hello', 0, 'Hello', 'WIGGLE'),
  wave:       r('Wave', 0, 'action_wave', 'WIGGLE'),
  happy:      r('Happy', 0, 'emotion_happy', 'WIGGLE'),
  excited:    r('Excited', 0, 'emotion_excited', 'WIGGLE'),
  laugh:      r('Laugh', 0, 'emotion_laughing', 'LAUGH'),
  love:       r('Love', 0, 'emotion_love_02', 'SWAY'),
  starry:     r('Starry', 0, 'emotion_star_eyes', 'WIGGLE'),
  cute:       r('Cute', 0, 'emotion_uwu', 'SWAY'),
  yes:        r('Yes', 0, 'action_nod', 'NOD'),
  heartbeat:  r('Heartbeat', 0, 'action_heartbeat', 'PERK'),
  shy:        r('Shy', 1, 'emotion_blush', 'SWAY'),
  cool:       r('Cool', 1, 'emotion_cool', 'SWAY'),
  wink:       r('Wink', 1, 'eye_wink', 'PERK'),
  dance:      r('Dance', 1, 'action_equalizer', 'DANCE'),
  pingpong:   r('Ping pong', 1, 'action_pingpong', 'LOOK'),
  smug:       r('Smug', 1, 'emotion_smug', 'PEEK'),
  peek:       r('Peek', 2, 'eye_peek', 'PEEK'),
  thinking:   r('Thinking', 2, 'emotion_thinking', 'LOOK'),
  confused:   r('Confused', 2, 'emotion_confused', 'DOUBLE'),
  suspicious: r('Suspicious', 2, 'eye_squint', 'LOOK'),
  scan:       r('Scan', 2, 'cyber_scanner', 'SCAN'),
  shocked:    r('Shocked', 2, 'emotion_shocked', 'STARTLE'),
  sad:        r('Sad', 3, 'emotion_sad', 'DROOP'),
  cry:        r('Cry', 3, 'emotion_crying', 'DROOP'),
  pout:       r('Pout', 3, 'emotion_pout', 'PEEK'),
  angry:      r('Angry', 3, 'emotion_angry', 'SHAKE'),
  no:         r('No', 3, 'action_shake', 'SHAKE'),
  eyeroll:    r('Eye roll', 3, 'action_roll_eyes', 'LOOK'),
  dizzy:      r('Dizzy', 4, 'emotion_dizzy', 'SWAY'),
  sleepy:     r('Sleepy', 4, 'emotion_sleepy', 'DROOP'),
  yawn:       r('Yawn', 4, 'action_yawn', 'YAWN'),
  cat:        r('Cat', 5, 'theme_cat', 'PEEK'),
  bee:        r('Bee', 5, 'theme_bee', 'BUZZ'),
  ghost:      r('Ghost', 5, 'theme_ghost', 'TREMBLE'),
  rocket:     r('Rocket', 5, 'theme_rocket', 'STARTLE'),
  fire:       r('Fire', 5, 'theme_fire', 'TREMBLE'),
  glitch:     r('Glitch', 5, 'cyber_glitch', 'TREMBLE'),
};

const infoFor = (name: string): Info =>
  REACTIONS[name] || r(name.charAt(0).toUpperCase() + name.slice(1), 6, '', '');

const WHY: Record<string, string> = {
  you: 'You asked', mood: 'Just felt like it', startup: 'Woke up', phone: 'Phone connected or left',
  wifi: 'Wi-Fi changed', home: 'Smart home switched', lonely: 'Lonely', 'missed you': 'Missed you',
  hour: 'New hour', morning: 'Good morning', lunch: 'Lunch time', evening: 'Good evening',
  night: 'Getting late', bedtime: 'Bedtime', preview: 'Preview only',
};

const ERRORS: Record<string, string> = {
  BUSY: 'The robot is showing a game, timer or menu. Try again when its face is back.',
  NO_REACTION: 'This robot does not know that reaction.',
  SERVO_OFF: 'Head movement is off, or the servo is not available.',
  AUTO_JSON: 'The robot could not read that setting.',
};

const STYLES = ['Calm', 'Balanced', 'Playful', 'Grumpy'];
const LONELY_BIT = 8;
const TRIGGERS: [number, string, string][] = [
  [1, 'Random moods', 'Picks one to suit its personality'],
  [2, 'Little glances', 'Small head movements in between'],
  [4, 'Time of day', 'Greetings and an hourly nod'],
  [LONELY_BIT, 'Being alone', 'Sulks when ignored, cheers up when you return'],
  [16, 'Connections', 'Startup, phone and Wi-Fi changes'],
  [32, 'Smart home', 'When a relay switches'],
];
const GAPS = [15, 30, 45, 60, 90, 120, 180, 300, 600, 900, 1800];
const LONELY = [1, 2, 5, 10, 20, 30, 60, 120, 240];

// ------------------------------------------------------------ state

interface Settings {
  on: number; snd: number; mov: number; trg: number; sty: number; gap: number; lon: number;
  q: number; qs: number; qe: number; qnow: number; srv: number; lim: number;
  tlt?: number;   // tilt limit, 0 = no tilt servo, missing = firmware without tilt
  fd?: number;    // seconds per face when faces change by themselves, 0 = keep the face
  last?: string; why?: string; ago?: number;
}

type Robot = 'offline' | 'checking' | 'ready' | 'unsupported';

let robot: Robot = 'offline';
let screenOpen = false;
let settings: Settings = {
  on: 1, snd: 0, mov: 1, trg: 63, sty: 1, gap: 90, lon: 10, q: 1, qs: 23, qe: 7, qnow: 0, srv: 1, lim: 60, tlt: 25, fd: 0,
};
let holdUntil = 0;          // do not overwrite a control that is being changed
let pollTimer: number | undefined;

// ------------------------------------------------------------ talking to the robot

const PIECE = 160;          // size of a part of a long Bluetooth reply, as in ble_task.cpp
let streamBuffer = '';
let messageBuffer = '';
let queue: Promise<unknown> = Promise.resolve();
let waiting: { expect: RegExp; done: (line: string) => void } | null = null;

// Text from USB: lines, in pieces of any size.
function onStream(text: string): void {
  streamBuffer += text;
  const lines = streamBuffer.split('\n');
  streamBuffer = lines.pop() || '';
  lines.forEach((l) => onLine(l.trim()));
}

// One Bluetooth message. Long replies come in parts and end with a newline;
// other messages, such as PONG, are complete without one.
function onMessage(text: string): void {
  const last = text.endsWith('\n');
  if (text.startsWith('EVENT:') || (!last && text.length !== PIECE)) {
    onLine(text.trim());
    return;
  }
  messageBuffer += text;
  if (!last) return;
  const line = messageBuffer.trim();
  messageBuffer = '';
  onLine(line);
}

function onLine(line: string): void {
  if (line.startsWith('EVENT:REACT:')) {
    const [name, why] = line.slice(12).split(':');
    onReaction(name, why);
  } else if (waiting && waiting.expect.test(line)) {
    waiting.done(line);
  } else if (line.startsWith('ERR:SERVO_OFF') && Date.now() - servoOffShown > 5000) {
    servoOffShown = Date.now();   // a head position sent without waiting was refused
    toast(ERRORS.SERVO_OFF);
  }
}
let servoOffShown = 0;

// One command at a time, each waiting for its own reply.
function command(text: string): Promise<string> {
  // Each reply is matched to its own kind of command, since head positions are
  // sent without waiting and their replies arrive in between.
  const expect = text === 'REACT:LIST' ? /^(REACTIONS:|ERR:COMMAND)/
    : text.startsWith('REACT:') ? /^(OK:REACT:|ERR:(BUSY|NO_REACTION):)/
    : text.startsWith('SERVO:') ? /^(OK:SERVO:|ERR:SERVO)/ : /^(AUTO:\{|ERR:AUTO)/;

  const exchange = (): Promise<string> => new Promise((resolve, reject) => {
    const finish = (f: () => void): void => {
      clearTimeout(timer);
      waiting = null;
      f();
    };
    const timer = window.setTimeout(() => finish(() => reject(new Error('No reply from the robot'))), 4000);
    waiting = {
      expect,
      done: (line) => finish(() => {
        if (line.startsWith('ERR:')) reject(new Error(ERRORS[line.split(':')[1]] || line));
        else resolve(line);
      }),
    };
    messageBuffer = '';   // drop what is left of a reply that never finished
    send(text).then((ok) => {
      if (!ok) finish(() => reject(new Error('Could not reach the robot')));
    });
  });

  const run = queue.then(() => {
    if (!connected()) throw new Error('Not connected');
    return exchange();
  });
  queue = run.catch(() => undefined);
  return run;
}

const attempt = (p: Promise<unknown>): void => {
  p.catch((e: Error) => toast(e.message));
};

async function sync(): Promise<void> {
  if (robot === 'checking' || robot === 'ready') return;
  setRobot('checking');
  try {
    const names = (await command('REACT:LIST')).slice(10).split(',').filter(Boolean);
    drawReactions(names);
    const reply = await command('AUTO:GET');
    setRobot('ready');
    applyReply(reply, true);
  } catch {
    setRobot(connected() ? 'unsupported' : 'offline');
  }
}

function applyReply(reply: string, first = false): void {
  const s = JSON.parse(reply.slice(5)) as Settings;
  if (first && s.last) showLast(s.last, s.why || '', s.ago || 0);
  if (!first && Date.now() < holdUntil) return;
  settings = s;
  drawSettings();
}

/** Called when the user opens or leaves this screen. */
export function reactionsOnScreen(open: boolean): void {
  screenOpen = open;
  clearInterval(pollTimer);
  if (!open) return;
  if (connected()) void sync();
  pollTimer = window.setInterval(() => {
    if (robot === 'ready' && !document.hidden) command('AUTO:GET').then((x) => applyReply(x), () => undefined);
  }, 15000);
}

function setRobot(state: Robot): void {
  robot = state;
  const ready = state === 'ready';
  document.querySelectorAll<HTMLFieldSetElement>('[data-rx-live]').forEach((f) => { f.disabled = !ready; });
  el('rx-banner').hidden = ready;
  el('rx-banner-text').textContent = {
    offline: 'Not connected. You can preview every reaction here. Connect your robot to send them.',
    checking: 'Checking what your robot can do…',
    unsupported: 'Your robot did not answer. Its firmware may not have reactions yet: upload the newest firmware, then reconnect.',
    ready: '',
  }[state];
  el('rx-connect').hidden = state !== 'offline';
  drawSettings();
}

// ------------------------------------------------------------ reactions

function drawReactions(names: string[]): void {
  const box = el('rx-groups');
  box.textContent = '';
  GROUPS.forEach((title, g) => {
    const members = names.filter((n) => infoFor(n).group === g);
    if (members.length === 0) return;
    const heading = document.createElement('h3');
    heading.textContent = title;
    const grid = document.createElement('div');
    grid.className = 'grid small';
    members.forEach((n) => {
      const b = document.createElement('button');
      b.type = 'button';
      b.className = 'face-show';
      b.dataset.rx = n;
      const canvas = screenCanvas();
      const label = document.createElement('span');
      label.className = 'face-name';
      label.textContent = infoFor(n).label;
      b.append(canvas, label);
      b.addEventListener('click', () => react(n));
      if (infoFor(n).face) {
        b.dataset.file = `${infoFor(n).face}.qgif`;
        watchThumbnail(b);
        animateOnPoint(b, canvas, b.dataset.file);
      }
      grid.append(b);
    });
    box.append(heading, grid);
  });
}

function react(name: string): void {
  if (robot === 'ready') {
    attempt(command(`REACT:${name}`));   // the robot reports back with an event
    return;
  }
  if (name === 'random') {
    const all = Object.keys(REACTIONS);
    name = all[Math.floor(Math.random() * all.length)];
  }
  onReaction(name, 'preview');
}

function onReaction(name: string, why: string): void {
  showLast(name, why, 0);

  if (why !== 'preview') {
    const list = el('rx-log');
    list.querySelector('.empty')?.remove();
    const item = document.createElement('li');
    const time = document.createElement('time');
    time.textContent = new Date().toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', second: '2-digit' });
    const what = document.createElement('span');
    what.textContent = `${infoFor(name).label}. ${WHY[why] || why}.`;
    item.append(time, what);
    list.prepend(item);
    while (list.children.length > 30) list.lastElementChild?.remove();
  }
  if (settings.mov) gesture(infoFor(name).gesture);
}

function showLast(name: string, why: string, ago: number): void {
  const info = infoFor(name);
  caption(info.label, (WHY[why] || why) + (ago >= 60 ? `, ${Math.round(ago / 60)} min ago` : ''));
  document.querySelectorAll<HTMLElement>('[data-rx]').forEach((b) => b.classList.toggle('on', b.dataset.rx === name));
  if (info.face && screenOpen) showFace(`${info.face}.qgif`);
}

function gesture(name: string): void {
  setHeadControls(0, 0);   // every gesture finishes facing forward
  playGesture(GESTURES[name] || [[0, 0, 300]], { vary: name !== 'TEST', tilts: !!settings.tlt });
}

function setHeadControls(pan: number, tilt: number): void {
  el<HTMLInputElement>('rx-pan').value = String(pan);
  el('rx-pan-out').textContent = `${pan}°`;
  el<HTMLInputElement>('rx-tilt').value = String(tilt);
  el('rx-tilt-out').textContent = `${tilt}°`;
}

// ------------------------------------------------------------ settings

let pending: Partial<Settings> = {};
let saveTimer: number | undefined;

function change(patch: Partial<Settings>): void {
  Object.assign(settings, patch);
  Object.assign(pending, patch);
  holdUntil = Date.now() + 2500;
  drawSettings();
  clearTimeout(saveTimer);
  saveTimer = window.setTimeout(() => {
    const body = JSON.stringify(pending);
    pending = {};
    attempt(command(`AUTO:SET:${body}`).then((x) => applyReply(x)));
  }, 300);
}

const FACE_SECONDS = 30;   // how long each face stays when faces change by themselves
const nearest = (list: number[], v: number): number =>
  list.reduce((best, x, i) => (Math.abs(x - v) < Math.abs(list[best] - v) ? i : best), 0);
const spell = (sec: number): string =>
  sec < 60 ? `${sec} seconds` : sec === 60 ? 'minute' : `${sec / 60} minutes`;
const hourName = (h: number): string => `${h % 12 || 12} ${h < 12 ? 'am' : 'pm'}`;

function drawSettings(): void {
  document.querySelectorAll<HTMLInputElement>('[data-rx-key]').forEach((i) => {
    i.checked = !!settings[i.dataset.rxKey as 'on'];
  });
  document.querySelectorAll<HTMLInputElement>('[data-rx-bit]').forEach((i) => {
    i.checked = !!(settings.trg & Number(i.dataset.rxBit));
  });
  [...el('rx-styles').children].forEach((b, i) => b.setAttribute('aria-pressed', String(i === settings.sty)));
  const g = nearest(GAPS, settings.gap);
  el<HTMLInputElement>('rx-gap').value = String(g);
  el('rx-gap').setAttribute('aria-valuetext', spell(GAPS[g]));
  el('rx-gap-out').textContent = `About every ${spell(GAPS[g])}`;
  el<HTMLSelectElement>('rx-lonely').value = String(LONELY[nearest(LONELY, settings.lon)]);
  el('rx-lonely-row').hidden = !(settings.trg & LONELY_BIT);
  el('rx-quiet-row').hidden = !settings.q;
  el<HTMLSelectElement>('rx-qs').value = String(settings.qs);
  el<HTMLSelectElement>('rx-qe').value = String(settings.qe);
  el('rx-quiet-hint').textContent = settings.qnow ? 'Quiet right now' : 'No automatic movement or sound';
  el<HTMLInputElement>('rx-faces').checked = !!settings.fd;
  el('rx-faces-row').hidden = settings.fd === undefined;   // firmware that cannot change this
  el('rx-faces-hint').textContent = settings.fd
    ? `A new face every ${spell(settings.fd)}` : 'Off: it keeps the face you pick';

  const tiltLimit = settings.tlt || 0;
  const setRange = (id: string, limit: number): void => {
    el<HTMLInputElement>(id).min = String(-limit);
    el<HTMLInputElement>(id).max = String(limit);
  };
  setRange('rx-pan', settings.lim || 60);
  setRange('rx-tilt', tiltLimit);
  setLimits(settings.lim || 60, tiltLimit);
  el('rx-tilt-field').hidden = tiltLimit === 0;
  el('rx-test').hidden = settings.tlt === undefined;
  ['rx-pan', 'rx-tilt', 'rx-center', 'rx-test'].forEach((id) => {
    el<HTMLInputElement>(id).disabled = !settings.mov;
  });

  let note = '';
  if (robot === 'ready' && settings.mov) {
    if (settings.srv === 0) note = 'The servos are not available. Their pins may be in use by something else.';
    else if (settings.tlt === undefined) note = 'This robot\'s firmware has no up and down axis. Upload the newest firmware to use it.';
    else if (tiltLimit === 0) note = 'The up and down servo is not available. Its pin may be in use by something else.';
  }
  el('rx-servo-note').textContent = note;
  el('rx-servo-note').hidden = note === '';
}

// ------------------------------------------------------------ head

let aimBusy = false;
let aimNext: string | null = null;

/** Turns the head, here and on the robot. */
export async function aim(panDeg: number, tiltDeg: number): Promise<void> {
  stopGesture();
  setPose(panDeg, tiltDeg);
  setHeadControls(panDeg, tiltDeg);
  if (robot !== 'ready' || !settings.mov) return;
  aimNext = settings.tlt ? `${panDeg},${tiltDeg}` : String(panDeg);
  if (aimBusy) return;      // the newest position goes out as soon as this one is written
  aimBusy = true;
  // Only the newest position matters, so this does not wait for replies.
  while (aimNext !== null) {
    const to: string = aimNext;
    aimNext = null;
    if (!(await send(`SERVO:${to}`))) {
      toast('Could not reach the robot');
      aimNext = null;
    }
    await new Promise((done) => setTimeout(done, AIM_GAP_MS));
  }
  aimBusy = false;
}
const AIM_GAP_MS = 30;

// Moves one servo, then the other, so that a dead one is easy to spot.
function testServos(): void {
  const start = (): void => {
    toast('Left and right first, then up and down');
    gesture('TEST');
  };
  if (robot === 'ready') attempt(command('SERVO:TEST').then(start));
  else start();
}

// ------------------------------------------------------------ start

function toggleRow(title: string, hint: string, data: Record<string, string>): [HTMLElement, HTMLInputElement] {
  const row = document.createElement('label');
  row.className = 'line';
  const text = document.createElement('span');
  text.textContent = title;
  const small = document.createElement('small');
  small.textContent = hint;
  text.append(small);
  const input = document.createElement('input');
  input.type = 'checkbox';
  input.className = 'switch';
  input.setAttribute('role', 'switch');
  Object.assign(input.dataset, data);
  row.append(text, input);
  return [row, input];
}

export function initReactions(): void {
  onRobot({
    stream: onStream,
    message: onMessage,
    connection: (now) => {
      robot = 'offline';
      setRobot('offline');
      if (now && screenOpen) void sync();
    },
  });

  STYLES.forEach((name, i) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.textContent = name;
    b.addEventListener('click', () => change({ sty: i }));
    el('rx-styles').append(b);
  });

  TRIGGERS.forEach(([bit, title, hint]) => {
    const [row, input] = toggleRow(title, hint, { rxBit: String(bit) });
    input.addEventListener('change', () => change({ trg: input.checked ? settings.trg | bit : settings.trg & ~bit }));
    el('rx-triggers').append(row);
    if (bit === LONELY_BIT) el('rx-triggers').append(el('rx-lonely-row'));
  });

  LONELY.forEach((m) => {
    const label = m < 60 ? `${m} minute${m === 1 ? '' : 's'}` : `${m / 60} hour${m === 60 ? '' : 's'}`;
    el<HTMLSelectElement>('rx-lonely').add(new Option(label, String(m)));
  });
  for (let hour = 0; hour < 24; hour++) {
    el<HTMLSelectElement>('rx-qs').add(new Option(hourName(hour), String(hour)));
    el<HTMLSelectElement>('rx-qe').add(new Option(hourName(hour), String(hour)));
  }
  el<HTMLInputElement>('rx-gap').max = String(GAPS.length - 1);

  document.querySelectorAll<HTMLInputElement>('[data-rx-key]').forEach((i) => {
    i.addEventListener('change', () => {
      const key = i.dataset.rxKey as 'on';
      change({ [key]: i.checked ? 1 : 0 });
      if (i.dataset.rxKey === 'mov') {
        stopGesture();
        setPose(0, 0);
        setHeadControls(0, 0);
      }
    });
  });

  el('rx-faces').addEventListener('change', () => {
    change({ fd: el<HTMLInputElement>('rx-faces').checked ? FACE_SECONDS : 0 });
  });

  const number = (id: string): number => Number(el<HTMLInputElement>(id).value);
  el('rx-gap').addEventListener('input', () => change({ gap: GAPS[number('rx-gap')] }));
  el('rx-lonely').addEventListener('change', () => change({ lon: number('rx-lonely') }));
  el('rx-qs').addEventListener('change', () => change({ qs: number('rx-qs') }));
  el('rx-qe').addEventListener('change', () => change({ qe: number('rx-qe') }));
  ['rx-pan', 'rx-tilt'].forEach((id) => {
    el(id).addEventListener('input', () => void aim(number('rx-pan'), number('rx-tilt')));
  });
  el('rx-center').addEventListener('click', () => void aim(0, 0));
  el('rx-test').addEventListener('click', testServos);
  el('rx-random').addEventListener('click', () => react('random'));
  el('rx-connect').addEventListener('click', openRobotSheet);

  document.querySelectorAll<HTMLElement>('[data-rx-tab]').forEach((b) => {
    b.addEventListener('click', () => {
      document.querySelectorAll<HTMLElement>('[data-rx-tab]').forEach((x) => {
        x.setAttribute('aria-pressed', String(x === b));
        el(`rx-page-${x.dataset.rxTab}`).hidden = x !== b;
      });
    });
  });

  drawReactions(Object.keys(REACTIONS));
  setRobot('offline');
}
