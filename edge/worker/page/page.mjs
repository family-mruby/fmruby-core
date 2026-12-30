// page.mjs - the page of one machine: draws what comes over its WebSocket and
// sends keys and the mouse (src/protocol.mjs). keymap.js is the browser
// build's (tools/web/remote/keymap.js).

import { HEADER_BYTES, drawBody, frameHeader } from './frames.mjs';
import { KIND_SOUND, readBlock } from './sound.mjs';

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
    else sitAgain();
    askForSound();
  };
  ws.onmessage = (ev) => {
    if (typeof ev.data === 'string') return told(JSON.parse(ev.data));
    const bytes = new Uint8Array(ev.data);
    if (bytes[0] === KIND_SOUND) return hear(bytes);
    work = work.then(() => draw(ws, bytes)).catch((e) => console.error(e));
  };
  ws.onclose = () => {
    socket = null;
    unheard = 0;
    lostSeat();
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
    field('wakes').textContent = m.wakes === null ? '' : `次に起きる時刻: ${new Date(m.wakes).toLocaleString()}`;
    field('viewers').textContent = `${m.viewers} 人が接続`;
    showSeats(m);
  } else if (m.t === 'saved') {
    field('saved').textContent = m.error ? `保存に失敗: ${m.error}` : `保存: ${new Date(m.at).toLocaleTimeString()}`;
  }
}

async function inflate(bytes) {
  const stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream('deflate-raw'));
  return new Uint8Array(await new Response(stream).arrayBuffer());
}

async function draw(ws, bytes) {
  const header = frameHeader(bytes);
  let body = bytes.subarray(HEADER_BYTES);
  if (header.deflated) body = await inflate(body);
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
  if (document.hidden) lostSeat();
  send({ t: 'seen', on: !document.hidden });
  if (!document.hidden) sitAgain();
  askForSound();
});

// ---- the sound -------------------------------------------------------------

// Off until the button is pressed, which is also what a browser waits for
// before it lets a page make a sound.
let audio = null;                    // { context, player }
let listening = false;
let openingAudio = null;
let blocks = Promise.resolve();      // are read in their order
let unheard = 0;                     // came, and the machine was not told
let hearTimer = null;

async function openAudio() {
  const context = new AudioContext({ latencyHint: 'interactive' });
  await context.audioWorklet.addModule('/sound_worklet.mjs');
  const player = new AudioWorkletNode(context, 'fmrb-player', { numberOfInputs: 0, outputChannelCount: [1] });
  player.connect(context.destination);
  return { context, player };
}

function askForSound() {
  if (!audio) return;
  const on = listening && !document.hidden;
  // What is left of before is not played later.
  audio.player.port.postMessage(null);
  if (on) audio.context.resume(); else audio.context.suspend();
  send({ t: 'sound', on });
}

function hear(bytes) {
  blocks = blocks.then(() => readBlock(bytes, inflate)).then((block) => {
    if (listening && !document.hidden) audio.player.port.postMessage(block, [block.samples.buffer]);
  }).catch((e) => console.error(e));
  if (++unheard >= 2) return sayHeard();
  hearTimer ??= setTimeout(sayHeard, 250);
}

function sayHeard() {
  clearTimeout(hearTimer);
  hearTimer = null;
  if (unheard > 0) send({ t: 'heard', n: unheard });
  unheard = 0;
}

field('sound').addEventListener('click', async () => {
  canvas.focus();
  listening = !listening;
  field('sound').textContent = listening ? '音を止める' : '音を出す';
  try {
    audio ??= await (openingAudio ??= openAudio());
  } catch (error) {
    console.error(error);
    openingAudio = null;
    listening = false;
    field('sound').textContent = '音を出せない';
  }
  askForSound();
});

// ---- the seats -------------------------------------------------------------

// Who has one decides the Durable Object; here is what it said last.
let seat = null;
let watching = false;                // somebody plays, and it is not this page
let lost = null;                     // { seat, at } of a seat lost with the connection
const BACK_MS = 60000;

function showSeats(m) {
  if (m.seat !== seat || watching !== (m.seat === null && m.seats.includes(true))) held.clear();
  seat = m.seat;
  watching = seat === null && m.seats.includes(true);
  m.seats.forEach((taken, i) => {
    field(`seat${i}`).textContent = i === seat ? 'あなた' : taken ? '使用中' : '空き';
    field(`seat${i}`).classList.toggle('mine', i === seat);
    field(`sit${i}`).hidden = taken || seat !== null;
  });
  field('stand').hidden = seat === null;
  field('role').textContent = watching ? '観戦中: 操作できるのは席に着いた人' : '';
  field('save').disabled = field('restart').disabled = watching;
}

function lostSeat() {
  if (seat !== null) lost = { seat, at: Date.now() };
  seat = null;
}

function sitAgain() {
  if (lost && Date.now() - lost.at < BACK_MS) send({ t: 'sit', seat: lost.seat });
  lost = null;
}

for (const i of [0, 1]) field(`sit${i}`).addEventListener('click', () => { send({ t: 'sit', seat: i }); canvas.focus(); });
field('stand').addEventListener('click', () => { send({ t: 'stand' }); canvas.focus(); });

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

function input(...events) {
  if (watching) return void flushMove();
  send({ t: 'in', e: [...flushMove(), ...events] });
}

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
const PAD_CODES = new Set(['ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight', 'KeyZ', 'KeyX', 'Enter']);

function key(ev, down) {
  const code = RD_HID_KEYMAP[ev.code];
  if (!code || ev.isComposing) return;
  ev.preventDefault();
  if (ev.repeat && seat !== null && PAD_CODES.has(ev.code)) return;     // a button does not repeat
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
