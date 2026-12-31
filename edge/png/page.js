// The page of the one-file machine. createFmrbEdge, Machine, RD_HID_KEYMAP and
// SOUND_WORKLET come before it (build.rb). fmrbApp: null, or the app that this
// file is for (edge/html/export.mjs).
const COMMIT = '__COMMIT__';
const app = self.fmrbApp;
const alone = app && !app.desktop;
const say = (en, ja) => (navigator.language.startsWith('ja') ? ja : en);
const marks = { start: performance.now() };
const css = document.createElement('style');
css.textContent = `body{margin:0;background:#1c1f26;color:#9aa3b2;font:13px/1.6 system-ui,sans-serif;display:flex;flex-direction:column;align-items:center;justify-content:center;min-height:100vh}
canvas,img{width:min(100vw,calc((100vh - 4.5rem)*426/240));image-rendering:pixelated;background:#000;outline:none;touch-action:none}
a{color:inherit}.licenses{box-sizing:border-box;width:min(48rem,100%);padding:1rem}summary{cursor:pointer}pre{white-space:pre-wrap;margin:0 0 1rem}`;
document.head.append(css);
// This same file, as the PNG it is; with an app it is none.
const picture = app ? document.createElement('div') : Object.assign(new Image(), { src: location.href });
const canvas = Object.assign(document.createElement('canvas'), { width: 426, height: 240, tabIndex: 0 });
const line = Object.assign(document.createElement('div'), { textContent: say('Starting', '\u8d77\u52d5\u4e2d') });
const licenses = Object.assign(document.createElement('a'), { textContent: 'Licenses', href: '#' });
const BAR = `\n\n${'='.repeat(78)}\n\n`;                                  // between the files of the part (build.rb)
licenses.onclick = async (ev) => {
  ev.preventDefault();
  const own = new TextDecoder().decode(await fmrbPart('licenses')).split(BAR);
  const names = ['GPL-3.0', 'software of others in it', 'pictures, fonts and sounds'];
  const list = document.createElement('div');
  list.className = 'licenses';
  list.append(...[...appLicenses(), ...own.map((text, i) => [`Family mruby: ${own.length === names.length ? names[i] : 'licenses'}`, text])].map(([name, text]) => {
    const item = document.createElement(text ? 'details' : 'div');
    if (text) item.append(Object.assign(document.createElement('summary'), { textContent: name }), Object.assign(document.createElement('pre'), { textContent: text }));
    else item.textContent = name;
    return item;
  }));
  document.body.append(list);
  list.scrollIntoView();
  licenses.onclick = (again) => { again.preventDefault(); list.scrollIntoView(); };
};
// [name, text] of the licenses of the app, of the apps it needs and of the gems.
// apps: [name, author, license, paths of licence files], as far as they say; one
// that says MIT and has no LICENSE of its own gets the text of that license.
// gems: [folder, name and licences, licence files].
function appLicenses() {
  const { apps = [], gems = [] } = app || {};
  const read = (path) => new TextDecoder().decode(bytesOf(app.files.find((f) => f[0] === path)[1]));
  const items = (name, paths, text) => {
    const files = paths.map((path) => [`${name}: ${path.replace(/^.*\//, '')}`, read(path)]);
    return text || !files.length ? [[name, text], ...files] : files;
  };
  return [...apps.flatMap(([name, author, license, paths]) => items(name + (author && ` by ${author}`) + (license && ` (${license})`), paths,
    /^MIT( License)?$/i.test(license) && !paths.some((path) => /\/(licen[sc]e|copying)(\.\w+)?$/i.test(path)) ? mitLicense(author) : '')),
    ...gems.flatMap(([dir, name, texts]) => items(`gem ${name}`, texts.map((file) => `${dir}/${file}`), ''))];
}
const mitLicense = (author) => `MIT License
${author && `
Copyright (c) ${author}
`}
Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
`;
const about = document.createElement('div');
about.append(app ? `${app.title}${app.license && ` (${app.license})`} / ` : '', 'Family mruby, GPL-3.0. ', Object.assign(document.createElement('a'),
  { textContent: 'Source', href: `https://github.com/family-mruby/fmruby-core/tree/${COMMIT}` }), ' / ', licenses);
document.body.append(picture, line, about);
document.title = app ? app.title : 'Family mruby';                      // the <title> went with the old body
const context = canvas.getContext('2d');

// ---- /home, in IndexedDB; each app has its own ----
// A page that goes away may not live until a write of it has ended. What
// IndexedDB has not got by then goes to localStorage, which is written at once,
// as changes to what IndexedDB has; the next page puts them into it. `at` says
// which of two is the later one, also when they come from two tabs.
const homeName = app ? `fmrb-app ${app.start} ${app.title}` : 'fmrb-png';
const db = await new Promise((done) => {
  try {
    const r = indexedDB.open(homeName, 1);
    r.onupgradeneeded = () => r.result.createObjectStore('home');
    r.onsuccess = () => done(r.result);
    r.onerror = () => done(null);
  } catch { done(null); }
});
const bytesOf = (text) => Uint8Array.from(atob(text), (c) => c.charCodeAt(0));
function textOf(bytes) {
  let text = '';
  for (let i = 0; i < bytes.length; i += 0x6000) text += String.fromCharCode(...bytes.subarray(i, i + 0x6000));
  return btoa(text);
}
function readLeft() {
  try { return JSON.parse(localStorage.getItem(homeName)); } catch { return null; }
}
function dropLeft(at) {                                                  // it is in IndexedDB, or older than what is
  const left = readLeft();
  if (left && left.at <= at) localStorage.removeItem(homeName);
}
// What was saved last. inDb: IndexedDB has it too, not only localStorage.
const home = { files: [], made: undefined, at: 0, inDb: true };
if (db) {
  const left = readLeft();
  await new Promise((done, failed) => {
    const t = db.transaction('home', left ? 'readwrite' : 'readonly'), s = t.objectStore('home');
    const [files, made, at] = ['files', 'made', 'at'].map((name) => s.get(name));
    let later = false;
    at.onsuccess = () => {
      Object.assign(home, { files: files.result || [], made: made.result, at: at.result || 0 });
      later = left?.at > home.at;
      if (!later) return;
      const all = new Map(left.whole ? [] : home.files.map((f) => [f.path, f]));
      for (const path of left.gone) all.delete(path);
      for (const [path, kind, data] of left.files) all.set(path, { path, kind, data: bytesOf(data) });
      Object.assign(home, { files: [...all.values()], made: left.made, at: left.at });
      putHome(s, home);
    };
    t.oncomplete = done;
    t.onabort = () => { home.inDb = false; if (later) done(); else failed(t.error); };
  });
  if (home.inDb) dropLeft(home.at);
}
function putHome(s, { files, made, at }) {
  if (app) s.put(made, 'made');
  s.put(at, 'at');
  s.put(files, 'files');
}
// The gems that came with the app are in /home, but not in what is saved of it:
// they are always as this file has them. Nor are the folders above them, when
// there is nothing else in those.
const gemDirs = new Set((app?.gems || []).map(([dir]) => dir));
const ofGem = (path) => gemDirs.has(path.split('/', 6).join('/'));       // /home/lib/ruby/gems/<one>
const aboveGems = new Set(Array.from(gemDirs).flatMap((dir) => dir.split('/').slice(2, -1).map((_, i, all) => ['/home', ...all.slice(0, i + 1)].join('/'))));
const withoutGems = (list) => {
  const kept = list.filter((f) => f.path !== '/home' && !ofGem(f.path));
  return kept.filter((f) => !aboveGems.has(f.path) || kept.some((other) => !aboveGems.has(other.path) && other.path.startsWith(`${f.path}/`)));
};
let files = home.files;
if (app) {
  const withDirs = (list) => {
    const dirs = new Set(list.flatMap(([path]) => path.split('/').slice(1, -1).map((_, i, all) => '/' + all.slice(0, i + 1).join('/'))));
    return [...Array.from(dirs, (path) => ({ path, kind: 'd' })), ...list.map(([path, data]) => ({ path, kind: 'f', data: bytesOf(data) }))];
  };
  const own = withDirs(app.files.filter(([path]) => !ofGem(path)));
  // The files of /home that were saved with this version of the app have its
  // own among them, as it left them. Another version's own go over the saved.
  const same = home.made === app.made;
  if (!same) home.inDb = false;
  files = same ? [...own.filter((f) => !f.path.startsWith('/home/')), ...files] : [...files, ...own];
  files = [...files.filter((f) => !ofGem(f.path)), ...withDirs(app.files.filter(([path]) => ofGem(path)))];
}
let listed;                                                              // what /home was when it was saved or read
let settled;                                                             // the same, where the next page finds it whatever happens
let stored = null;                                                       // the files that IndexedDB has, and their states
let mayHave = new Set();                                                 // the paths of `stored`, and of saves on their way
let savingAt = 0;
const homeFiles = () => withoutGems(machine.listFiles('/home'));
const stateOf = (f) => (f.kind === 'f' ? `${f.size} ${f.mtime}` : f.kind);
const statesOf = (list) => new Map(list.map((f) => [f.path, stateOf(f)]));
const nextAt = () => (home.at = Math.max(Date.now(), home.at + 1));      // also when the clock was set back
const note = (text) => { if (!ended) line.textContent = text; };
let saving = Promise.resolve();                                          // the last save, which may still be on its way
function saveHome() {
  if (!db) return saving;
  const list = homeFiles();
  const now = JSON.stringify(list);
  if (now === listed) return saving;
  listed = now;
  if (now !== settled) settled = null;
  const at = savingAt = nextAt();
  for (const f of list) mayHave.add(f.path);
  const copy = list.map((f) => ({ path: f.path, kind: f.kind, data: f.kind === 'f' ? machine.readFile(f.path) : new Uint8Array(0) }));
  saving = new Promise((done, failed) => {
    const t = db.transaction('home', 'readwrite');
    putHome(t.objectStore('home'), { files: copy, made: app?.made, at });
    t.commit?.();                                                        // so that it ends also when the page does
    t.oncomplete = done;
    t.onabort = () => failed(t.error);                                   // an error ends in this too
  }).then(
    () => {
      stored = statesOf(list);
      if (listed === now) { settled = now; mayHave = new Set(stored.keys()); }
      dropLeft(at);
      note(say('/home is saved in this browser', '/home \u3092\u3053\u306e\u30d6\u30e9\u30a6\u30b6\u306b\u4fdd\u5b58\u3057\u307e\u3057\u305f') + ` (${new Date().toLocaleTimeString()})`);
    },
    (error) => {
      listed = null;                                                     // tried again
      note(`${say('/home is not saved', '/home \u3092\u4fdd\u5b58\u3067\u304d\u307e\u305b\u3093')}: ${error?.message}`);
    });
  return saving;
}
// The page may be about to go. Changes too big for localStorage (about 5 MB,
// which all files opened from a disk can have to share) are left to saveHome().
function leaveHome() {
  if (!db) return;
  const list = homeFiles();
  const now = JSON.stringify(list);
  if (now !== settled) {
    const states = statesOf(list);
    const changed = list.filter((f) => stored?.get(f.path) !== stateOf(f));
    const changes = {
      at: now === listed ? savingAt : nextAt(), made: app?.made, whole: !stored,
      files: changed.map((f) => [f.path, f.kind, f.kind === 'f' ? textOf(machine.readFile(f.path)) : '']),
      gone: [...mayHave].filter((path) => !states.has(path)),
    };
    try { localStorage.setItem(homeName, JSON.stringify(changes)); settled = now; } catch { /* no room */ }
  }
  saveHome();
}

// ---- the machine ----
const [wasm, pack] = await Promise.all([fmrbPart('core.wasm'), fmrbPart('flash.pack')]);
marks.unpacked = performance.now();
const wasmModule = await WebAssembly.compile(wasm);
marks.compiled = performance.now();
const machine = await Machine.boot({ createModule: createFmrbEdge, wasmModule, pack, files,
  args: app ? [`--fmrb-conf=startup_app="${app.start}"`, `--fmrb-conf=boot_mode="${alone ? 'app' : 'desktop'}"`,
    '--fmrb-conf=startup_app_retries=0', '--fmrb-conf=boot_splash=false'] : [],
  moduleOptions: { print() {}, printErr() {} } });
const m = machine.module;
marks.booted = performance.now();
{                                                                        // no program has run yet
  const list = homeFiles();
  if (home.inDb) {
    stored = statesOf(list);
    mayHave = new Set(stored.keys());
  }
  if (home.inDb || home.made !== app?.made) listed = settled = JSON.stringify(list);
}
document.addEventListener('visibilitychange', () => { if (document.hidden) leaveHome(); });
addEventListener('pagehide', leaveHome);

const waiting = [];
let timer = null, seq = -1, savedAt = performance.now();
const soon = new MessageChannel();
soon.port1.onmessage = () => tick();
function tick() {
  timer = null;
  for (const e of waiting.splice(0, 16)) {
    const words = m.HEAPU32, w = m._fmrb_wasm_input_wr_ptr() >> 2;
    const slot = (m._fmrb_wasm_input_ring() >> 2) + (words[w] % m._fmrb_wasm_input_ring_events()) * 5;
    for (let i = 0; i < 5; i++) words[slot + i] = e[i] || 0;
    words[w]++;
  }
  try {
    machine.pump(10);
  } catch (error) {
    line.textContent = `${say('Stopped', '\u505c\u6b62\u3057\u307e\u3057\u305f')}: ${error.message}`;
    throw error;
  }
  hear();
  if (alone) watch();
  const wait = waiting.length ? 0 : machine.nextMs();
  if (m._fmrb_wasm_frame_seq() !== seq) draw();
  if (performance.now() - savedAt > 3000) { savedAt = performance.now(); saveHome(); }
  if (wait === 0) { timer = 0; soon.port2.postMessage(0); }
  else timer = setTimeout(tick, wait < 0 || wait > 1000 ? 1000 : wait);
}
// An app that is alone: when it has ended there is nothing else to use. After
// an error the machine's own screen says which.
let ran = false, ended = false;
function watch() {
  const runs = machine.anyApp();
  if (runs) ran = true;
  if (runs || !ran || ended) return;
  ended = true;
  const again = Object.assign(document.createElement('button'), { textContent: say('Start again', '\u3082\u3046\u4e00\u5ea6') });
  again.onclick = async () => { await saveHome(); location.reload(); };
  line.replaceChildren(say('The app has ended. ', '\u30a2\u30d7\u30ea\u304c\u7d42\u308f\u308a\u307e\u3057\u305f\u3002 '), again);
  again.focus();
}
function draw() {
  const w = m._fmrb_wasm_frame_width(), h = m._fmrb_wasm_frame_height();
  if (!w || !h) return;
  seq = m._fmrb_wasm_frame_seq();
  if (canvas.width !== w || canvas.height !== h) Object.assign(canvas, { width: w, height: h });
  const rgba = m._fmrb_wasm_frame_rgba();
  context.putImageData(new ImageData(new Uint8ClampedArray(m.HEAPU8.slice(rgba, rgba + w * h * 4).buffer), w, h), 0, 0);
  if (!marks.firstFrame) {
    marks.firstFrame = performance.now();
    picture.replaceWith(canvas);
    canvas.focus();
    note(say('Sound starts with the first key or click. No network.', '\u97f3\u306f\u3001\u6700\u521d\u306e\u30ad\u30fc\u304b\u30af\u30ea\u30c3\u30af\u306e\u5f8c\u304b\u3089\u51fa\u307e\u3059\u3002\u30cd\u30c3\u30c8\u30ef\u30fc\u30af\u306f\u4f7f\u3048\u307e\u305b\u3093\u3002'));
  }
}
// ---- sound, from the first key or click on: a browser gives none before ----
let speaker = null, asked = false, heardTo = 0, hearAt = 0;
const heard = () => speaker?.audio.state === 'running';
// Called for each press and release. Not each counts for the browser (a touch
// does when it ends), and it may have stopped the sound since.
async function openSound() {
  if (speaker && !heard()) speaker.audio.resume().catch(() => {});
  if (asked) return;
  asked = true;
  try {
    const audio = new AudioContext({ latencyHint: 'interactive' });
    // Not as a blob:, which Chromium does not load from file://.
    await audio.audioWorklet.addModule('data:text/javascript;charset=utf-8,' + encodeURIComponent(SOUND_WORKLET));
    const node = new AudioWorkletNode(audio, 'fmrb-player', { numberOfInputs: 0, outputChannelCount: [1], processorOptions: { behind: 0.12 } });
    node.connect(audio.destination);
    machine.soundHeard(true);
    heardTo = machine.soundWritten();
    speaker = { audio, node };
    self.fmrbSpeaker = speaker;
  } catch (error) {
    note(`${say('No sound', '\u97f3\u3092\u51fa\u305b\u307e\u305b\u3093')}: ${error.message}`);
  }
}
function hear() {
  if (!speaker) return;
  // In a hidden tab the browser may let the machine run once a second: what
  // sound comes of that is a click each time. And what is sent to a speaker
  // that is stopped piles up there.
  const late = performance.now() - hearAt > 400;
  hearAt = performance.now();
  if (late || !heard()) { heardTo = machine.soundWritten(); return; }
  const ring = machine.soundRing(), size = (machine.soundWritten() - heardTo) >>> 0;
  if (!size) return;
  if (size > ring.length) { heardTo = machine.soundWritten(); return; }
  const samples = Int16Array.from({ length: size }, (_, i) => ring[(heardTo + i) % ring.length]);
  speaker.node.port.postMessage({ at: heardTo, first: false, samples }, [samples.buffer]);
  heardTo = (heardTo + size) >>> 0;
}
function input(e) {
  if (e[0] <= 3) openSound();                                            // keys and buttons
  waiting.push(e);
  if (timer) { clearTimeout(timer); timer = 0; soon.port2.postMessage(0); }
}

// ---- keys and the mouse ----
const place = (ev) => {
  const r = canvas.getBoundingClientRect(), at = (v, max) => Math.min(Math.max(Math.floor(v), 0), max - 1);
  return [at((ev.clientX - r.left) * canvas.width / r.width, canvas.width), at((ev.clientY - r.top) * canvas.height / r.height, canvas.height)];
};
const button = (ev) => (ev.button === 2 ? 3 : ev.button === 1 ? 2 : 1);
canvas.addEventListener('pointermove', (ev) => input([4, ...place(ev)]));
canvas.addEventListener('pointerdown', (ev) => {
  ev.preventDefault(); canvas.focus(); canvas.setPointerCapture(ev.pointerId);
  input([4, ...place(ev)]); input([3, ...place(ev), button(ev), 1]);
});
canvas.addEventListener('pointerup', (ev) => input([3, ...place(ev), button(ev), 0]));
canvas.addEventListener('contextmenu', (ev) => ev.preventDefault());
canvas.addEventListener('wheel', (ev) => { ev.preventDefault(); if (ev.deltaY) input([5, ...place(ev), ev.deltaY < 0 ? 1 : -1]); }, { passive: false });
const held = new Set();
const key = (ev, down) => {
  const code = RD_HID_KEYMAP[ev.code];
  if (!code || ev.isComposing) return;
  ev.preventDefault();
  if (down) held.add(code); else held.delete(code);
  input([down ? 1 : 2, code, rdModMask(ev)]);
};
canvas.addEventListener('keydown', (ev) => key(ev, true));
canvas.addEventListener('keyup', (ev) => key(ev, false));
canvas.addEventListener('blur', () => { for (const code of held) input([2, code, 0]); held.clear(); });

Object.assign(self, { fmrb: machine, fmrbMarks: marks, fmrbInput: input });
tick();
