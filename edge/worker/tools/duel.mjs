// duel.mjs - Trail Duel (edge/apps/game/trail_duel) as a viewer without a browser
// sees and plays it, for test.mjs and measure.mjs. The places and colours are
// those trail_duel.app.rb draws with on 426 x 240.

import { sleep } from './client.mjs';

export const ICON = [109, 165];
export const KEYS = [82, 79, 81, 80];          // up, right, down, left: as TrailRules counts them
export const UP = 0, RIGHT = 1, DOWN = 2, LEFT = 3;
export const BUTTON = 29;                      // Z

const CELL = 6, COLS = 70, ROWS = 36, X0 = 3, Y0 = 21;
const HEAD = [0xFFFFFF00, 0xFF00FFFF];         // ABGR: cyan, yellow
const TRAIL = [0xFFFF9100, 0xFF0048DE];        // blue, orange
const BLACK = 0xFF000000, WHITE = 0xFFFFFFFF;
const NOTCH = [[2, 0], [4, 2], [2, 4], [0, 2]];
const LAMP = [[14, 0], [28, 10], [14, 20], [0, 10]];

const pixel = (client, x, y) => client.screen.pixels[y * client.screen.width + x];

// { heads: [{ x, y, dir } or null, ...], trails: [Set of cells, ...] }
export function board(client) {
  const heads = [null, null];
  const trails = [new Set(), new Set()];
  for (let y = 0; y < ROWS; y++) {
    for (let x = 0; x < COLS; x++) {
      const left = X0 + x * CELL, top = Y0 + y * CELL;
      const color = pixel(client, left, top);
      if (color === BLACK) continue;
      const player = HEAD.indexOf(color);
      if (player >= 0) {
        const dir = NOTCH.findIndex(([dx, dy]) => pixel(client, left + dx, top + dy) === BLACK);
        if (dir >= 0) heads[player] = { x, y, dir };
      }
      const trail = TRAIL.indexOf(color);
      if (trail >= 0) trails[trail].add(y * COLS + x);
    }
  }
  return { heads, trails };
}

export const lampLit = (client, player, dir) =>
  pixel(client, 106 + player * 213 - 18 + LAMP[dir][0] + 4, Y0 + 126 + LAMP[dir][1] + 4) === HEAD[player];

export const joined = (client, player) => client.cut([46 + player * 213, Y0 + 102, 120, 8]).includes(WHITE);

export const roundsWon = (client, player) =>
  [0, 1, 2].filter((i) => pixel(client, (player === 0 ? 57 + i * 10 : 363 - i * 10) + 3, 8) === HEAD[player]).length;

// From the desktop, by whoever may use the mouse. The pointer is left in the
// corner, off the board.
export async function openDuel(client, icon = ICON) {
  await client.click(...icon);
  await client.click(...icon);
  await client.until('the title of Trail Duel', () => client.cut([46, Y0 + 80, 120, 16]).includes(HEAD[0]), 8000);
  client.input([4, 425, 239]);
  await sleep(500);
}

// The state as it is after asking for a seat, given or not.
export async function sit(client, seat) {
  client.send({ t: 'sit', seat });
  await client.ask('stats');
  return client.told.findLast((m) => m.t === 'state');
}

export const press = (client, dir) => client.key(KEYS[dir]);

// Until both are running: from the first step on. A trail of the round before
// does not count, when the caller has waited for cleared().
export async function running(client) {
  await client.until('the round', () => board(client).trails.every((trail) => trail.size > 0), 8000);
}

export async function cleared(client) {
  await client.until('an empty board', () => board(client).trails.every((trail) => trail.size === 0), 15000);
}

// Keeps a player going for `turns` turns, one every 310 ms, in a wave towards
// the other side: not a multiple of the game's step, so that the keys come at
// every point of it. For each turn the ms from the key to the head pointing the
// new way, and to the first cell gone that way.
export async function wave(client, player, turns) {
  const ahead = player === 0 ? RIGHT : LEFT;
  const dirs = player === 0 ? [UP, ahead, DOWN, ahead] : [DOWN, ahead, UP, ahead];
  const pointed = [], moved = [];
  const from = performance.now();
  for (let i = 0; i < turns; i++) {
    await sleep(from + i * 310 - performance.now());
    const dir = dirs[i % 4];
    const head = () => board(client).heads[player];
    const at = head();
    const sent = performance.now();
    client.input([1, KEYS[dir], 0]);
    await client.until('the head to turn', () => head()?.dir === dir, 2000);
    pointed.push(client.pictureAt - sent);
    const gone = () => {
      const now = head();
      return now && (dir === UP ? now.y < at.y : dir === DOWN ? now.y > at.y : dir === RIGHT ? now.x > at.x : now.x < at.x);
    };
    await client.until('the head to go', gone, 2000);
    moved.push(client.pictureAt - sent);
    client.input([2, KEYS[dir], 0]);
  }
  return { pointed, moved };
}
