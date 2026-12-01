// Faces: the library of animations.

import { Face, drawThumbnail, loadFace, parseQgif, playFace, rememberFace } from './qgif';
import { connected, needRobot, onRobot, send } from './robot';
import { caption, showFace } from './stage';
import { el, log, toast, wait } from './ui';

const BUILT_IN = [
  'Hello', 'action_battery', 'action_countdown', 'action_equalizer', 'action_heartbeat', 'action_nod',
  'action_pingpong', 'action_roll_eyes', 'action_shake', 'action_wave', 'action_wifi', 'action_yawn', 'bird',
  'cyber_binary', 'cyber_glitch', 'cyber_loading', 'cyber_matrix', 'cyber_radar', 'cyber_reticle', 'cyber_scanner',
  'effect_rotate', 'emotion_angry', 'emotion_blush', 'emotion_confused', 'emotion_cool', 'emotion_crying',
  'emotion_dizzy', 'emotion_excited', 'emotion_happy', 'emotion_laughing', 'emotion_love_02', 'emotion_pout',
  'emotion_sad', 'emotion_shocked', 'emotion_sleepy', 'emotion_smug', 'emotion_star_eyes', 'emotion_thinking',
  'emotion_uwu', 'eye_peek', 'eye_squint', 'eye_wink', 'game_dino', 'game_invader', 'game_pacman', 'game_pong',
  'game_snake', 'theme_bee', 'theme_cat', 'theme_fire', 'theme_ghost', 'theme_rocket',
];

const KINDS: [id: string, label: string][] = [
  ['all', 'All'], ['starred', 'Favourites'], ['emotion', 'Emotions'], ['action', 'Actions'], ['eye', 'Eyes'],
  ['theme', 'Characters'], ['cyber', 'Tech'], ['game', 'Games'], ['mine', 'Mine'],
];

interface Entry { file: string; kind: string; mine: boolean }

const kindOf = (file: string): string => {
  const prefix = file.split('_')[0];
  if (KINDS.some(([id]) => id === prefix)) return prefix;
  return file.startsWith('bird') ? 'theme' : file.startsWith('Hello') ? 'emotion' : 'cyber';
};

/** emotion_star_eyes.qgif -> "Star eyes" */
export function faceName(file: string): string {
  const bare = file.replace(/\.qgif$/, '').replace(/^(emotion|action|eye|theme|cyber|game|effect)_/, '').replace(/_\d+$/, '');
  const words = bare.replace(/[_-]+/g, ' ').trim();
  return words.charAt(0).toUpperCase() + words.slice(1);
}

let entries: Entry[] = BUILT_IN.map((n) => ({ file: `${n}.qgif`, kind: kindOf(n), mine: false }));
let kind = 'all';
let playing = '';

const starKey = (e: Entry): string => `star_${e.file.replace(/\.qgif$/, '')}`;
const isStarred = (e: Entry): boolean => {
  try {
    return localStorage.getItem(starKey(e)) === '1';
  } catch {
    return false;
  }
};

// ---------------------------------------------------------------- actions

async function choose(e: Entry): Promise<void> {
  playing = e.file;
  markPlaying();
  showFace(e.file);
  if (!connected()) {
    caption(faceName(e.file), 'Preview. Connect your robot to show it there.');
    return;
  }
  caption(faceName(e.file), 'Sending to your robot…');
  if (!(await send(`PLAY:${e.file}`))) toast('Could not reach the robot');
}

/** Sends a face the robot does not have yet. It plays when it arrives. */
async function upload(file: string): Promise<void> {
  let face: Face;
  try {
    face = await loadFace(file);
  } catch {
    toast(`Could not load ${faceName(file)}`);
    return;
  }
  const bytes = new Uint8Array(face.bytes);
  log(`Sending ${file} (${bytes.length} bytes)`);
  await send(`QGIF_START:${file}`);
  await wait(60);
  const size = 64;
  for (let i = 0; i < bytes.length; i += size) {
    if (!connected()) return;
    const hex = Array.from(bytes.subarray(i, i + size), (b) => b.toString(16).padStart(2, '0')).join('');
    await send(`QGIF_DATA:${hex}`);
    if (i % (size * 8) === 0) caption(faceName(file), `Copying to your robot, ${Math.round((i / bytes.length) * 100)}%`);
    await wait(20);
  }
  await send('QGIF_END');
}

function download(e: Entry): void {
  loadFace(e.file).then((face) => {
    const url = URL.createObjectURL(new Blob([face.bytes], { type: 'application/octet-stream' }));
    const a = document.createElement('a');
    a.href = url;
    a.download = e.file;
    a.click();
    URL.revokeObjectURL(url);
  }, (err: Error) => toast(err.message));
}

function remove(e: Entry): void {
  entries = entries.filter((x) => x !== e);
  render();
  toast(e.mine ? `${faceName(e.file)} removed` : `${faceName(e.file)} hidden until you reload`);
}

function addFiles(files: FileList | null): void {
  Array.from(files || []).forEach(async (file) => {
    try {
      const face = parseQgif(await file.arrayBuffer());
      rememberFace(file.name, face);
      entries = [{ file: file.name, kind: 'mine', mine: true }, ...entries.filter((e) => e.file !== file.name)];
      render();
      void choose(entries[0]);
    } catch (err) {
      toast(`${file.name}: ${(err as Error).message}`);
    }
  });
}

// ---------------------------------------------------------------- drawing

// Only the tiles on screen animate, and only while pointed at.
const watcher = new IntersectionObserver((seen) => {
  seen.forEach((s) => {
    if (!s.isIntersecting) return;
    watcher.unobserve(s.target);
    const tile = s.target as HTMLElement;
    const canvas = tile.querySelector('canvas')!;
    loadFace(tile.dataset.file!).then((face) => drawThumbnail(canvas, face), () => undefined);
  });
}, { rootMargin: '200px' });

/** Draws the thumbnail of an element with data-file and a canvas once it is near the screen. */
export function watchThumbnail(target: HTMLElement): void {
  watcher.observe(target);
}

export function animateOnPoint(target: HTMLElement, canvas: HTMLCanvasElement, file: string): void {
  let stop: (() => void) | null = null;
  const start = (): void => {
    loadFace(file).then((face) => {
      stop?.();
      stop = playFace(canvas, face);
    }, () => undefined);
  };
  const end = (): void => {
    stop?.();
    stop = null;
    loadFace(file).then((face) => drawThumbnail(canvas, face), () => undefined);
  };
  target.addEventListener('pointerenter', start);
  target.addEventListener('pointerleave', end);
  target.addEventListener('focusin', start);
  target.addEventListener('focusout', end);
}

export function screenCanvas(): HTMLCanvasElement {
  const canvas = document.createElement('canvas');
  canvas.width = 128;
  canvas.height = 64;
  canvas.className = 'oled';
  return canvas;
}

function tile(e: Entry): HTMLElement {
  const box = document.createElement('article');
  box.className = 'face';
  box.dataset.file = e.file;

  const show = document.createElement('button');
  show.type = 'button';
  show.className = 'face-show';
  const canvas = screenCanvas();
  const name = document.createElement('span');
  name.className = 'face-name';
  name.textContent = faceName(e.file);
  show.append(canvas, name);
  show.addEventListener('click', () => void choose(e));
  animateOnPoint(show, canvas, e.file);

  const star = document.createElement('button');
  star.type = 'button';
  star.className = 'face-star';
  const showStar = (): void => {
    star.setAttribute('aria-pressed', String(isStarred(e)));
    star.setAttribute('aria-label', `Favourite ${faceName(e.file)}`);
    star.textContent = isStarred(e) ? '★' : '☆';
  };
  star.addEventListener('click', () => {
    try {
      localStorage.setItem(starKey(e), isStarred(e) ? '0' : '1');
    } catch { /* storage is blocked */ }
    showStar();
    if (kind === 'starred') render();
  });
  showStar();

  const menu = document.createElement('details');
  menu.className = 'face-menu';
  const summary = document.createElement('summary');
  summary.textContent = '⋯';
  summary.setAttribute('aria-label', `More for ${faceName(e.file)}`);
  const list = document.createElement('div');
  const item = (label: string, act: () => void): void => {
    const b = document.createElement('button');
    b.type = 'button';
    b.textContent = label;
    b.addEventListener('click', () => {
      menu.open = false;
      act();
    });
    list.append(b);
  };
  item('Download', () => download(e));
  item(e.mine ? 'Remove' : 'Hide', () => remove(e));
  menu.append(summary, list);

  box.append(show, star, menu);
  watchThumbnail(box);
  return box;
}

function markPlaying(): void {
  document.querySelectorAll<HTMLElement>('.face').forEach((f) => f.classList.toggle('on', f.dataset.file === playing));
}

function render(): void {
  const find = el<HTMLInputElement>('face-search').value.trim().toLowerCase();
  const shown = entries
    .filter((e) => kind === 'all' || (kind === 'starred' ? isStarred(e) : e.kind === kind))
    .filter((e) => e.file.toLowerCase().includes(find) || faceName(e.file).toLowerCase().includes(find))
    .sort((a, b) => Number(b.mine) - Number(a.mine) || Number(isStarred(b)) - Number(isStarred(a))
      || faceName(a.file).localeCompare(faceName(b.file)));

  const grid = el('face-grid');
  grid.replaceChildren(...shown.map(tile));
  el('face-count').textContent = `${shown.length} ${shown.length === 1 ? 'face' : 'faces'}`;
  el('face-empty').hidden = shown.length > 0;
  el('face-empty').textContent = find ? `No face matches “${find}”.`
    : kind === 'starred' ? 'Tap the star on a face to keep it here.'
    : kind === 'mine' ? 'Faces you add will appear here.' : 'No faces here.';
  markPlaying();
}

export function initFaces(): void {
  KINDS.forEach(([id, label]) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.textContent = label;
    b.setAttribute('aria-pressed', String(id === kind));
    b.addEventListener('click', () => {
      kind = id;
      [...el('face-kinds').children].forEach((c) => c.setAttribute('aria-pressed', String(c === b)));
      render();
    });
    el('face-kinds').append(b);
  });

  el('face-search').addEventListener('input', render);

  const input = el<HTMLInputElement>('face-files');
  const drop = el('face-drop');
  drop.addEventListener('click', () => input.click());
  input.addEventListener('change', () => {
    addFiles(input.files);
    input.value = '';
  });
  const page = el('view-faces');
  page.addEventListener('dragover', (e) => {
    e.preventDefault();
    drop.classList.add('over');
  });
  page.addEventListener('dragleave', () => drop.classList.remove('over'));
  page.addEventListener('drop', (e) => {
    e.preventDefault();
    drop.classList.remove('over');
    addFiles(e.dataTransfer?.files || null);
  });

  // A menu closes when anything else is clicked.
  document.addEventListener('click', (e) => {
    document.querySelectorAll<HTMLDetailsElement>('.face-menu[open]').forEach((m) => {
      if (!m.contains(e.target as Node)) m.open = false;
    });
  });

  onRobot({
    message: (raw) => {
      const text = raw.trim();
      if (text.startsWith('OK:PLAY:')) {
        playing = text.slice(8);
        markPlaying();
        showFace(playing);
        caption(faceName(playing), 'On your robot');
      } else if (text.startsWith('ERR:NO_FILE:') && needRobot()) {
        void upload(text.slice(12));
      }
    },
  });

  render();
}
