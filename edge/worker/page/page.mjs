// page.mjs - the page of one machine: draws what comes over its WebSocket and
// sends keys and the mouse (src/protocol.mjs). keymap.js is the browser
// build's (tools/web/remote/keymap.js).

import { HEADER_BYTES, drawBody, frameHeader } from './frames.mjs';

const name = location.pathname.split('/')[2];
const canvas = document.getElementById('screen');
const context = canvas.getContext('2d');
const field = (id) => document.getElementById(id);
const screen = {};

document.title = `${name} - Family mruby`;

// ---- the connection --------------------------------------------------------

let socket = null;
let retryMs = 500;
let work = Promise.resolve();        // pictures are drawn in their order

function connect() {
  const ws = new WebSocket(`${location.protocol === 'https:' ? 'wss' : 'ws'}://${location.host}/m/${name}/ws`);
  ws.binaryType = 'arraybuffer';
  ws.onopen = () => {
    retryMs = 500;
    socket = ws;
    if (document.hidden) send({ t: 'seen', on: false });
  };
  ws.onmessage = (ev) => {
    if (typeof ev.data === 'string') return told(JSON.parse(ev.data));
    work = work.then(() => draw(ws, new Uint8Array(ev.data))).catch((e) => console.error(e));
  };
  ws.onclose = () => {
    socket = null;
    field('state').textContent = '接続し直している';
    setTimeout(connect, retryMs);
    retryMs = Math.min(retryMs * 2, 10000);
  };
}

function send(message) {
  if (socket && socket.readyState === WebSocket.OPEN) socket.send(JSON.stringify(message));
}

const STATES = { starting: '起動中', running: '動作中', asleep: '停止中', stopped: '異常終了' };
const HOWS = {
  boot: '新しく起動', resume: '前の続き', restart: '起動し直した',
  other_build: 'ファームウェアが替わったので新しく起動 (/home は残っている)',
  damaged: '保存が壊れていたので新しく起動 (/home は残っている)',
};

function told(m) {
  if (m.t === 'state') {
    const more = m.state === 'stopped' ? m.message : HOWS[m.how];
    field('state').textContent = STATES[m.state] + (more ? `: ${more}` : '');
    field('viewers').textContent = `${m.viewers} 人が接続`;
  } else if (m.t === 'saved') {
    field('saved').textContent = m.error ? `保存に失敗: ${m.error}` : `保存: ${new Date(m.at).toLocaleTimeString()}`;
  }
}

async function draw(ws, bytes) {
  const header = frameHeader(bytes);
  let body = bytes.subarray(HEADER_BYTES);
  if (header.deflated) {
    const stream = new Blob([body]).stream().pipeThrough(new DecompressionStream('deflate-raw'));
    body = new Uint8Array(await new Response(stream).arrayBuffer());
  }
  drawBody(screen, header, body);
  if (canvas.width !== header.width || canvas.height !== header.height) {
    canvas.width = header.width;
    canvas.height = header.height;
  }
  context.putImageData(new ImageData(new Uint8ClampedArray(screen.pixels.buffer), header.width, header.height), 0, 0);
  if (ws === socket) send({ t: 'ack', n: header.capture });
}

document.addEventListener('visibilitychange', () => {
  letGo();
  send({ t: 'seen', on: !document.hidden });
});

// ---- the mouse -------------------------------------------------------------

// Moves go out at most once a picture, everything else at once with the move
// before it.
let moved = null;
let moveTimer = null;

function flushMove() {
  if (moveTimer) clearTimeout(moveTimer);
  moveTimer = null;
  const events = moved ? [moved] : [];
  moved = null;
  return events;
}

function input(...events) { send({ t: 'in', e: [...flushMove(), ...events] }); }

function place(ev) {
  const r = canvas.getBoundingClientRect();
  const x = Math.floor((ev.clientX - r.left) * canvas.width / r.width);
  const y = Math.floor((ev.clientY - r.top) * canvas.height / r.height);
  return [Math.min(Math.max(x, 0), canvas.width - 1), Math.min(Math.max(y, 0), canvas.height - 1)];
}

const button = (ev) => (ev.button === 2 ? 3 : ev.button === 1 ? 2 : 1);

canvas.addEventListener('pointermove', (ev) => {
  moved = [4, ...place(ev)];
  moveTimer ??= setTimeout(() => input(), 33);
});
canvas.addEventListener('pointerdown', (ev) => {
  ev.preventDefault();
  canvas.focus();
  canvas.setPointerCapture(ev.pointerId);      // a drag may end outside
  moved = [4, ...place(ev)];
  input([3, ...place(ev), button(ev), 1]);
});
const up = (ev) => input([3, ...place(ev), button(ev), 0]);
canvas.addEventListener('pointerup', up);
canvas.addEventListener('pointercancel', up);
canvas.addEventListener('contextmenu', (ev) => ev.preventDefault());

let wheel = 0;
canvas.addEventListener('wheel', (ev) => {
  ev.preventDefault();
  // As in the browser build: 100 pixels a notch, up is positive.
  wheel -= ev.deltaY * (ev.deltaMode === 1 ? 16 : ev.deltaMode === 2 ? 400 : 1) / 100;
  const notches = Math.trunc(wheel);
  if (notches === 0) return;
  wheel -= notches;
  input([5, ...place(ev), Math.min(Math.max(notches, -100), 100)]);
}, { passive: false });

// ---- the keyboard ----------------------------------------------------------

const held = new Map();

function key(ev, down) {
  const code = RD_HID_KEYMAP[ev.code];
  if (!code || ev.isComposing) return;
  ev.preventDefault();
  if (down) held.set(code, true); else held.delete(code);
  input([down ? 1 : 2, code, rdModMask(ev)]);
}

function letGo() {
  if (held.size > 0) input(...[...held.keys()].map((code) => [2, code, 0]));
  held.clear();
}

canvas.addEventListener('keydown', (ev) => key(ev, true));
canvas.addEventListener('keyup', (ev) => key(ev, false));
canvas.addEventListener('blur', letGo);

// ---- the buttons -----------------------------------------------------------

field('save').addEventListener('click', () => { send({ t: 'save' }); canvas.focus(); });
field('restart').addEventListener('click', () => {
  if (confirm('最初から起動し直す。保存していない内容は消える。/home のファイルは残る。')) send({ t: 'restart' });
  canvas.focus();
});

canvas.focus();
connect();
