// Small things every screen uses.

export const el = <T extends HTMLElement = HTMLElement>(id: string): T => document.getElementById(id) as T;

export const wait = (ms: number): Promise<void> => new Promise((done) => setTimeout(done, ms));

let toastTimer = 0;
export function toast(message: string): void {
  const box = el('toast');
  box.textContent = message;
  box.classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = window.setTimeout(() => box.classList.remove('show'), 3600);
}

export function log(message: string): void {
  const box = el('log');
  box.append(`${new Date().toLocaleTimeString()}  ${message}\n`);
  while (box.childNodes.length > 400) box.firstChild?.remove();
  box.scrollTop = box.scrollHeight;
}

export function clearLog(): void {
  el('log').textContent = '';
}

// ---------------------------------------------------------------- connect sheet

export function openSheet(): void {
  const sheet = el<HTMLDialogElement>('connect-sheet');
  if (!sheet.open) sheet.showModal();
}

export function closeSheet(): void {
  el<HTMLDialogElement>('connect-sheet').close();
}

// ---------------------------------------------------------------- theme

const THEME_KEY = 'pommai_theme';

function showTheme(theme: string | null): void {
  if (theme) document.documentElement.dataset.theme = theme;
  else delete document.documentElement.dataset.theme;
}

export function initTheme(): void {
  let saved: string | null = null;
  try {
    saved = localStorage.getItem(THEME_KEY);
  } catch { /* storage is blocked */ }
  showTheme(saved);

  el('theme').addEventListener('click', () => {
    const current = document.documentElement.dataset.theme
      || (matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light');
    const next = current === 'dark' ? 'light' : 'dark';
    showTheme(next);
    try {
      localStorage.setItem(THEME_KEY, next);
    } catch { /* storage is blocked */ }
  });
}
