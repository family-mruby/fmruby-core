// protocol.mjs - what goes over a machine's WebSocket.
//
// To the page: the picture (frames.mjs) and the sound (sound.mjs) as binary
// messages, told apart by their first byte, and JSON:
//   { t: 'state', state, how, life, viewers, message, seats, seat, wakes }
//     state    'starting', 'running' or 'stopped' (the machine broke off)
//     how      how it was started: 'boot', 'resume', 'restart', and with a boot
//              because of the saved image: 'other_build', 'damaged'
//     life     differs every time the Durable Object is made in memory
//     seats    [bool, bool]: whether 1P and 2P are taken
//     seat     the one of this page, 0 or 1, or null
//     wakes    when the first program in a long `sleep` goes on, watched or not
//              (ms as Date.now()), or null
//   { t: 'saved', at, rows, pages, files }   or { t: 'saved', error }
//   { t: 'stats', ... }                      the answer to 'stats'
//
// From the page, JSON:
//   { t: 'in', e: [[type, a, b, c], ...] }   input, as in wasm/backend/input_wasm.c
//   { t: 'ack', n }      the picture with this number is on the screen
//   { t: 'sound', on }   send the sound, or no more; off at first and when hidden
//   { t: 'heard', n }    n more blocks of sound have come
//   { t: 'seen', on }    the tab is in front, or hidden
//   { t: 'save' }        save now
//   { t: 'restart' }     start from the beginning, with the files of /home
//   { t: 'sit', seat }   take the seat of 1P (0) or 2P (1), if it is free
//   { t: 'stand' }       leave it
//   { t: 'stats' }
//
// While somebody has a seat, only those who have one are listened to: 'in',
// 'save' and 'restart' of the others are dropped. The keys in PAD_KEYS of a
// player go to the machine as buttons of the gamepad with the seat's number.

export const KEY_DOWN = 1;       // scancode, modifiers
export const KEY_UP = 2;
export const MOUSE_BUTTON = 3;   // x, y, button (1 left, 2 middle, 3 right), down
export const MOUSE_MOVE = 4;     // x, y
export const MOUSE_WHEEL = 5;    // x, y, notches (signed)

export const PAD_BUTTON = 8;     // gamepad, button, down: made here, never taken from a page

export const SEATS = 2;

// USB HID scancode -> FmrbConst::GP_*.
export const PAD_KEYS = new Map([
  [82, 12], [81, 13], [80, 14], [79, 15],   // the arrows: up, down, left, right
  [29, 2],                                  // Z: GP_CIRCLE
  [27, 1],                                  // X: GP_CROSS
  [40, 9],                                  // Enter: GP_START
]);

const EVENTS_PER_MESSAGE = 64;
const MESSAGE_CHARS = 4096;

const whole = (v, min, max) => Number.isInteger(v) && v >= min && v <= max;
const place = (x, y) => whole(x, 0, 4095) && whole(y, 0, 4095);

function validEvent(e) {
  if (!Array.isArray(e)) return false;
  const [type, a, b, c, d] = e;
  switch (type) {
    case KEY_DOWN:
    case KEY_UP: return whole(a, 1, 255) && whole(b, 0, 255);
    case MOUSE_BUTTON: return place(a, b) && whole(c, 1, 3) && whole(d, 0, 1);
    case MOUSE_MOVE: return place(a, b);
    case MOUSE_WHEEL: return place(a, b) && whole(c, -100, 100);
    default: return false;
  }
}

// A message from a page, or null for what is not one.
export function parseMessage(data) {
  if (typeof data !== 'string' || data.length > MESSAGE_CHARS) return null;
  let m;
  try {
    m = JSON.parse(data);
  } catch {
    return null;
  }
  if (!m || typeof m !== 'object') return null;
  switch (m.t) {
    case 'in': return Array.isArray(m.e) && m.e.length <= EVENTS_PER_MESSAGE && m.e.every(validEvent) ? m : null;
    case 'ack': return whole(m.n, 0, 0xFFFFFFFF) ? m : null;
    case 'heard': return whole(m.n, 1, 255) ? m : null;
    case 'sound':
    case 'seen': return typeof m.on === 'boolean' ? m : null;
    case 'sit': return whole(m.seat, 0, SEATS - 1) ? m : null;
    case 'stand':
    case 'save':
    case 'restart':
    case 'stats': return m;
    default: return null;
  }
}
