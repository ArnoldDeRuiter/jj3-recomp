// Asks once for the player's own game folder and keeps it, and the saves, in this browser. Nothing is uploaded.
const $ = id => document.getElementById(id);
const HOME = `/jazz/${EDITION}`, GAME = `${HOME}/game`, SAVE = `${HOME}/save`;     // also the names this browser keeps them under
let jazz;

const say = text => { $('text').textContent = text; };
const sync = load => new Promise((done, fail) => jazz.FS.syncfs(load, error => error ? fail(error) : done()));
const hasGame = () => jazz.FS.analyzePath(`${GAME}/${PROGRAM}`).exists;

// With OpenGL the game draws in its worker and sends each picture here; "shown" tells it to send the next.
let frame = null;
function show() {
  $('gl').style.display = 'block';
  $('gl').getContext('bitmaprenderer').transferFromImageBitmap(frame.jazzFrame);
  Atomics.store(frame.shown, 0, 1);
  Atomics.notify(frame.shown, 0);
  frame = null;
}
window.Worker = class extends Worker {
  constructor(...args) {
    super(...args);
    this.addEventListener('message', e => {
      if (!e.data?.jazzFrame) return;
      e.stopImmediatePropagation();
      if (frame) frame.jazzFrame.close(); else requestAnimationFrame(show);
      frame = e.data;
    });
  }
};

let saving = Promise.resolve();
const save = () => (saving = saving.then(() => sync(false)).catch(error => console.error(error)));

function menu() {
  const ready = hasGame();
  $('pick').hidden = ready;
  $('play').hidden = $('forget').hidden = !ready;
  say(ready ? 'The keys are the game\'s own; Esc opens its menu.'
            : `Choose the folder with your copy of the game, the one that holds ${PROGRAM}. It stays in this browser.`);
}

async function install(files) {
  const exe = files.find(f => f.webkitRelativePath.toUpperCase().endsWith(`/${PROGRAM.toUpperCase()}`));   // PROGRAM may sit in a folder
  if (!exe) { say(`That folder has no ${PROGRAM}. Choose the folder of the game.`); return; }
  say('Copying…');
  const top = exe.webkitRelativePath.slice(0, -PROGRAM.length);    // the game keeps its folders and the case of its names
  for (const f of files.filter(f => f.webkitRelativePath.startsWith(top))) {
    const parts = f.webkitRelativePath.slice(top.length).split('/');
    for (let i = 1; i < parts.length; i++) {
      const dir = `${GAME}/${parts.slice(0, i).join('/')}`;
      if (!jazz.FS.analyzePath(dir).exists) jazz.FS.mkdir(dir);
    }
    jazz.FS.writeFile(`${GAME}/${parts.join('/')}`, new Uint8Array(await f.arrayBuffer()));
  }
  await save();
  menu();
}

function start(args) {
  document.querySelector('main').hidden = true;
  $('canvas').style.display = 'block';
  $('canvas').focus();
  setInterval(save, 5000);
  addEventListener('visibilitychange', () => { if (document.hidden) save(); });
  jazz.callMain(args || ['--save', SAVE, GAME]);
}

async function ended(code) {
  await save();
  window.jazzExit = code;
  $('canvas').style.display = $('gl').style.display = 'none';
  document.querySelector('main').hidden = false;
  $('play').textContent = 'Play again';
  $('play').onclick = () => location.reload();
  say(code ? `The game stopped with code ${code}. The browser console says why.` : 'Thanks for playing.');
}

async function load() {
  $('title').textContent = document.title = TITLE;
  if (!crossOriginIsolated) { say('This page needs two HTTP headers to run. Open it through scripts/serve.py.'); return; }
  jazz = await createJazz({ canvas: $('canvas'), onExit: ended, print: t => console.log(t), printErr: t => console.log(t) });
  for (const dir of new Set(['/jazz', HOME, GAME, SAVE])) jazz.FS.mkdir(dir);
  for (const dir of [GAME, SAVE]) jazz.FS.mount(jazz.IDBFS, {}, dir);
  await sync(true);
  $('files').onchange = e => install([...e.target.files]).catch(error => say(String(error)));
  $('play').onclick = () => start();
  $('forget').onclick = async () => {
    for (const n of jazz.FS.readdir(GAME)) if (n !== '.' && n !== '..') jazz.FS.unlink(`${GAME}/${n}`);
    await save();
    menu();
  };
  menu();
  window.jazzPage = { FS: jazz.FS, start, GAME };
}

load().catch(error => say(String(error)));
