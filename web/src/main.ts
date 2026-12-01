// PommAI web companion.

import { initFaces } from './faces';
import { aim, initReactions, reactionsOnScreen } from './reactions';
import { initRobot, onRobot, send } from './robot';
import { initScreens, openClock, openHome, openRoute, openStudio, stopCamera } from './screens';
import { initStage, showLastFace } from './stage';
import { clearLog, closeSheet, el, initTheme, openSheet, toast } from './ui';

type Screen = 'faces' | 'react' | 'clock' | 'studio' | 'route' | 'home';
let screen: Screen = 'faces';

function open(next: Screen): void {
  if (next === screen) return;
  const last = screen;
  screen = next;
  document.querySelectorAll<HTMLElement>('[data-go]').forEach((b) => {
    if (b.dataset.go === next) b.setAttribute('aria-current', 'page');
    else b.removeAttribute('aria-current');
  });
  document.querySelectorAll<HTMLElement>('.view').forEach((v) => { v.hidden = v.id !== `view-${next}`; });
  window.scrollTo(0, 0);

  if (last === 'studio') stopCamera();
  reactionsOnScreen(next === 'react');
  if (next === 'clock') openClock();
  else if (next === 'studio') openStudio();
  else if (next === 'route') openRoute();
  else {
    showLastFace();
    if (next === 'home') void openHome();
    // The clock stays on the robot until it is told to show its face again.
    if (last === 'clock' && next !== 'home') void send('FACE');
  }
}

const REPLIES: [string, string][] = [
  ['OK:TIME', 'Your robot has the right time'],
  ['OK:PHOTO_SHOWN', 'Picture is on your robot'],
  ['OK:TIMER_STOPPED', 'Timer stopped'],
];

function init(): void {
  initTheme();
  initStage((pan, tilt) => void aim(pan, tilt));
  initFaces();
  initReactions();
  initScreens();
  initRobot();

  document.querySelectorAll<HTMLElement>('[data-go]').forEach((b) => {
    b.addEventListener('click', () => open(b.dataset.go as Screen));
  });

  document.querySelectorAll('[data-connect]').forEach((b) => b.addEventListener('click', openSheet));
  el('sheet-close').addEventListener('click', closeSheet);
  el('connect-sheet').addEventListener('click', (e) => {
    if (e.target === e.currentTarget) closeSheet();   // the backdrop
  });
  el('log-clear').addEventListener('click', clearLog);

  onRobot({
    connection: (connected, name) => {
      document.body.classList.toggle('connected', connected);
      document.querySelectorAll<HTMLElement>('[data-connect-label]').forEach((b) => {
        b.textContent = connected ? (name === 'USB' ? 'USB connected' : name) : 'Connect';
      });
      el('disconnect').hidden = !connected;
    },
    message: (text) => {
      const reply = REPLIES.find(([start]) => text.startsWith(start));
      if (reply) toast(reply[1]);
    },
  });
}

document.addEventListener('DOMContentLoaded', init);
