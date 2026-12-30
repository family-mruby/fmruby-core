// The page of the one-file machine. createFmrbEdge, Machine and RD_HID_KEYMAP
// come before it (build.rb).
const COMMIT = '__COMMIT__';
const say = (en, ja) => (navigator.language.startsWith('ja') ? ja : en);
const marks = { start: performance.now() };
const css = document.createElement('style');
css.textContent = `body{margin:0;background:#1c1f26;color:#9aa3b2;font:13px/1.6 system-ui,sans-serif;display:flex;flex-direction:column;align-items:center;justify-content:center;min-height:100vh}
canvas,img{width:min(100vw,calc((100vh - 4.5rem)*426/240));image-rendering:pixelated;background:#000;outline:none;touch-action:none}
a{color:inherit}pre{white-space:pre-wrap;max-width:80ch;padding:1rem}`;
document.head.append(css);
const picture = Object.assign(new Image(), { src: location.href });      // this same file, as the PNG it is
const canvas = Object.assign(document.createElement('canvas'), { width: 426, height: 240, tabIndex: 0 });
const line = Object.assign(document.createElement('div'), { textContent: say('Starting', '\u8d77\u52d5\u4e2d') });
const licenses = Object.assign(document.createElement('a'), { textContent: 'Licenses', href: '#' });
licenses.onclick = async (ev) => {
  ev.preventDefault();
  const text = Object.assign(document.createElement('pre'), { textContent: new TextDecoder().decode(await fmrbPart('licenses')) });
  document.body.append(text);
  text.scrollIntoView();
  licenses.onclick = (again) => { again.preventDefault(); text.scrollIntoView(); };
};
const about = document.createElement('div');
about.append('Family mruby, GPL-3.0. ', Object.assign(document.createElement('a'),
  { textContent: 'Source', href: `https://github.com/family-mruby/fmruby-core/tree/${COMMIT}` }), ' / ', licenses);
document.body.append(picture, line, about);
const context = canvas.getContext('2d');

// ---- /home, in IndexedDB ----
const db = await new Promise((done) => {
  try {
    const r = indexedDB.open('fmrb-png', 1);
    r.onupgradeneeded = () => r.result.createObjectStore('home');
    r.onsuccess = () => done(r.result);
    r.onerror = () => done(null);
  } catch { done(null); }
});
const store = (mode, fn) => new Promise((done, failed) => {
  const t = db.transaction('home', mode), r = fn(t.objectStore('home'));
  t.oncomplete = () => done(r.result);
  t.onerror = () => failed(t.error);
});
const files = (db && await store('readonly', (s) => s.get('files'))) || [];
let listed = null;
async function saveHome() {
  if (!db) return;
  const list = machine.listFiles('/home').filter((f) => f.path !== '/home');
  const now = JSON.stringify(list);
  if (now === listed) return;
  const first = listed === null;
  listed = now;
  if (first) return;
  const copy = list.map((f) => ({ path: f.path, kind: f.kind, data: f.kind === 'f' ? machine.readFile(f.path) : new Uint8Array(0) }));
  await store('readwrite', (s) => s.put(copy, 'files'));
  line.textContent = say('/home is saved in this browser', '/home \u3092\u3053\u306e\u30d6\u30e9\u30a6\u30b6\u306b\u4fdd\u5b58\u3057\u307e\u3057\u305f') + ` (${new Date().toLocaleTimeString()})`;
}

// ---- the machine ----
const [wasm, pack] = await Promise.all([fmrbPart('core.wasm'), fmrbPart('flash.pack')]);
marks.unpacked = performance.now();
const wasmModule = await WebAssembly.compile(wasm);
marks.compiled = performance.now();
const machine = await Machine.boot({ createModule: createFmrbEdge, wasmModule, pack, files,
  moduleOptions: { print() {}, printErr() {} } });
const m = machine.module;
marks.booted = performance.now();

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
  const wait = waiting.length ? 0 : machine.nextMs();
  if (m._fmrb_wasm_frame_seq() !== seq) draw();
  if (performance.now() - savedAt > 3000) { savedAt = performance.now(); saveHome(); }
  if (wait === 0) { timer = 0; soon.port2.postMessage(0); }
  else timer = setTimeout(tick, wait < 0 || wait > 1000 ? 1000 : wait);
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
    line.textContent = say('Keyboard and mouse work. No sound and no network.', '\u30ad\u30fc\u30dc\u30fc\u30c9\u3068\u30de\u30a6\u30b9\u3067\u64cd\u4f5c\u3067\u304d\u307e\u3059\u3002\u97f3\u3068\u30cd\u30c3\u30c8\u30ef\u30fc\u30af\u306f\u4f7f\u3048\u307e\u305b\u3093\u3002');
  }
}
function input(e) {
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
