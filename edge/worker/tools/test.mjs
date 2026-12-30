// test.mjs - the Worker in a local workerd, seen by viewers without a browser
// (rake edge:worker:test).
//
//   node edge/worker/tools/test.mjs [--reps=n] [--port=18890]
//
// Every repetition starts with no machine. It takes about a minute, of which
// twelve seconds are the wait for workerd to take the idle Durable Objects out
// of memory, which it does after ten.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import { Client, KEY, same, sleep } from './client.mjs';
import { Server } from './server.mjs';

const option = (name, value) => Number(process.argv.map((a) => new RegExp(`^--${name}=(\\d+)$`).exec(a)?.[1]).find(Boolean) ?? value);
const reps = option('reps', 1);
const port = option('port', 18890);

const SAVE_SECONDS = 3;
const ASLEEP_MS = 12000;
// Places on the 426 x 240 desktop.
const EDITOR_ICON = [37, 80];
const BREAKOUT_ICON = [109, 80];
const TEXT = [6, 36, 236, 166];      // the text of the editor's window
const FIELD = [36, 26, 246, 200];    // the game's window without its title
const DESKTOP = [6, 16, 280, 220];   // below the bar with the clock

let failures = 0;
let checks = 0;
function check(what, ok, more = '') {
  checks++;
  if (!ok) failures++;
  console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}${more === '' ? '' : `: ${more}`}`);
}

const ms = (value) => `${Math.round(value)} ms`;
const median = (values) => [...values].sort((a, b) => a - b)[values.length >> 1];
const colours = (screen) => new Set(screen.pixels).size;

async function open(server, name, options) {
  const client = await Client.open(server, name, options);
  if (options?.ackDelay === Infinity) return client;
  client.start = await client.running();
  return client;
}

async function openEditor(client) {
  await client.click(...EDITOR_ICON);
  await client.click(...EDITOR_ICON);
  await sleep(1500);
  return client.still(TEXT);
}

// From a key sent by one viewer to the picture with it at another.
async function keyToPicture(from, at, count = 8) {
  const times = [];
  for (let i = 0; i < count; i++) {
    const before = at.cut(TEXT);
    const sent = performance.now();
    from.input([1, 4 + i, 0], [2, 4 + i, 0]);
    await at.until('the letter', () => !same(before, at.cut(TEXT)), 3000);
    times.push(performance.now() - sent);
    await sleep(60);
  }
  return median(times);
}

let server = null;
for (const signal of ['SIGINT', 'SIGTERM']) {
  process.on(signal, async () => { await server?.stop('SIGKILL'); process.exit(1); });
}

async function run(state) {
  server = new Server({ port, inspectorPort: port + 1, state, vars: { SAVE_SECONDS } });
  await server.start();
  try {
    console.log('a desktop');
    const a = await open(server, 'desk');
    check('starts from the beginning', a.start.how === 'boot');
    await a.until('the desktop', () => colours(a.screen) > 100);
    check('the desktop is there', a.screen.width === 426 && a.screen.height === 240, ms(performance.now() - a.openedAt));

    console.log('two viewers');
    await openEditor(a);
    const b = await open(server, 'desk');
    check('one that comes later has the same picture', same(await a.still(DESKTOP), await b.still(DESKTOP)));
    const alone = await keyToPicture(a, b);
    check('keys of one appear at the other', true, ms(alone));
    await a.type('abc');
    check('and both are the same again', same(await a.still(DESKTOP), await b.still(DESKTOP)));

    console.log('a slow viewer');
    const slow = await open(server, 'desk', { ackDelay: Infinity });
    const beside = await keyToPicture(b, a);
    check('does not hold up the other', beside < alone + 30, `${ms(beside)} beside it, ${ms(alone)} before`);
    check('and gets no picture before its answer', slow.pictures === 1, slow.pictures);
    slow.ackDelay = 0;
    slow.send({ t: 'ack', n: 0 });
    await sleep(500);
    check('then the newest one', same(slow.cut(DESKTOP), a.cut(DESKTOP)));
    await slow.close();

    console.log('another name');
    const other = await open(server, 'other');
    await other.until('the desktop', () => colours(other.screen) > 100);
    await sleep(1500);
    check('is another machine', other.start.how === 'boot' && other.start.life !== a.start.life);
    const desktop = await other.still(DESKTOP);
    await a.type('xyz');
    await sleep(300);
    check('that sees nothing of the first', same(desktop, other.cut(DESKTOP)) && !same(desktop, a.cut(DESKTOP)));
    // A file in /home, on this one and on a third.
    const third = await open(server, 'third');
    await third.until('the desktop', () => colours(third.screen) > 100);
    await sleep(1500);
    for (const client of [other, third]) {
      await openEditor(client);
      await client.type('kept text');
      await client.key(22, 4);                 // Ctrl+S
      await sleep(500);
      await client.type('r');
      await client.key(55);                    // .
      await client.type('txt\n');
      await sleep(500);
    }

    console.log('nobody watches: a text that is not saved, a game, a hidden tab');
    const game = await open(server, 'game');
    await game.until('the desktop', () => colours(game.screen) > 100);
    await sleep(1500);
    await game.click(...BREAKOUT_ICON);
    await game.click(...BREAKOUT_ICON);
    await sleep(2500);
    await game.key(KEY.space);
    await sleep(1500);
    const text = await a.still(TEXT);
    const field = game.cut(FIELD);
    game.send({ t: 'seen', on: false });
    const hidden = game.next('saved');
    await Promise.all([a, b, other, third].map((client) => client.close()));
    check('hiding the tab saves', (await hidden).pages > 0);
    await sleep(ASLEEP_MS);

    const again = await open(server, 'desk');
    check('the Durable Object had left memory', again.start.life !== a.start.life && again.start.how === 'resume',
          `the first picture after ${ms(again.pictureAt - again.openedAt)}`);
    check('the text is there', same(text, await again.still(TEXT)));
    await again.type('d');
    check('typing goes on', !same(text, await again.still(TEXT)));
    await again.key(KEY.backspace);
    check('and back', same(text, await again.still(TEXT)));

    const from = game.pictures;
    const awake = game.next('state', (m) => m.state === 'running');
    game.send({ t: 'seen', on: true });
    const woken = await awake;
    await game.until('a picture', () => game.pictures > from);
    check('the hidden tab stayed connected', woken.life !== game.start.life && woken.how === 'resume');
    const differ = game.cut(FIELD).reduce((n, v, i) => n + (v !== field[i] ? 1 : 0), 0);
    check('the game is where it was', differ < 1500, `${differ} of ${field.length} pixels differ`);
    const then = game.cut(FIELD);
    await sleep(700);
    check('and goes on', !same(then, game.cut(FIELD)));

    console.log('workerd is killed');
    await again.next('saved');
    const seen = [await again.still(TEXT)];
    await again.next('saved');
    for (const letter of 'efg') {
      await again.type(letter);
      seen.push(await again.still(TEXT, 100));
    }
    await server.stop('SIGKILL');
    check('all its processes are gone', server.pids().length === 0);

    // While it is down: the image of one machine gets another build, a page of
    // another one a wrong byte.
    const databases = new Map(server.databases().map((file) => {
      const db = new DatabaseSync(file);
      const size = (name) => db.prepare(`SELECT count(*) AS n FROM ${name}`).get().n;
      const found = db.prepare("SELECT path FROM home WHERE path = '/home/r.txt'").get();
      const entry = { file, kept: !!found, pages: size('page') };
      db.close();
      return [file, entry];
    }));
    const kept = [...databases.values()].filter((entry) => entry.kept);
    check('/home is in two of the four databases', databases.size === 4 && kept.length === 2);
    const edit = (file, ...statements) => {
      const db = new DatabaseSync(file);
      for (const statement of statements) db.exec(statement);
      db.close();
    };
    edit(kept[0].file, "UPDATE image SET build = 'another'", "UPDATE home SET mtime = 'old'");
    edit(kept[1].file, "UPDATE page SET data = CAST(substr(data, 1, 100) || x'5A5A' || substr(data, 103) AS BLOB) " +
         'WHERE i = (SELECT i FROM page ORDER BY i LIMIT 1 OFFSET 50)', "UPDATE home SET mtime = 'old'");
    await server.start();

    const after = await open(server, 'desk');
    const at = seen.findIndex((cut) => same(cut, after.cut(TEXT)));
    check('it goes on from a save', after.start.how === 'resume' && at >= 0, `${seen.length - 1 - at} of 3 letters lost`);
    await after.close();

    console.log('an image that cannot be used');
    const files = [await open(server, 'other'), await open(server, 'third')];
    const hows = files.map((client) => client.start.how).sort();
    check('starts from the beginning', hows.join() === 'damaged,other_build', hows.join());
    await files[0].until('the desktop', () => colours(files[0].screen) > 100);
    await sleep(1000);
    for (const client of files) await client.ask('save', 'saved');
    // Restarting by hand, with a file that is not stored yet.
    const restarted = files[0].next('state', (m) => m.state === 'running');
    files[0].send({ t: 'restart' });
    check('restarting by hand', (await restarted).how === 'restart');
    await files[0].until('the desktop', () => colours(files[0].screen) > 100);
    for (const client of files) {
      await client.ask('save', 'saved');
      await client.close();
    }
    await server.stop();
    const home = (file) => {
      const db = new DatabaseSync(file);
      const row = db.prepare("SELECT mtime, data FROM home WHERE path = '/home/r.txt'").get();
      const broken = db.prepare('SELECT reason FROM broken_image').get();
      const pages = db.prepare('SELECT count(*) AS n FROM broken_page').get().n;
      db.close();
      return { text: row && Buffer.from(row.data).toString().trim(), fromMachine: row && row.mtime !== 'old', broken, pages };
    };
    // The rows were written anew by a machine that had the file.
    const results = kept.map(({ file }) => home(file));
    check('/home came along', results.every((r) => r.text === 'kept text' && r.fromMachine), results.map((r) => r.text).join());
    check('the damaged image is kept', !results[0].broken && results[1].broken && results[1].pages === kept[1].pages,
          results[1].broken?.reason);
  } finally {
    await server.stop('SIGKILL');
  }
}

for (let i = 0; i < reps; i++) {
  console.log(`--- run ${i + 1} of ${reps}`);
  const state = fs.mkdtempSync(path.join(os.tmpdir(), 'fmrb-edge-worker-'));
  const started = performance.now();
  try {
    await run(state);
  } catch (error) {
    check('the run went to its end', false, error.stack);
  } finally {
    fs.rmSync(state, { recursive: true, force: true });
  }
  console.log(`    ${((performance.now() - started) / 1000).toFixed(0)} s`);
}
console.log(failures === 0 ? `edge:worker:test: all ${checks} checks passed` : `edge:worker:test: ${failures} of ${checks} checks failed`);
process.exit(failures === 0 ? 0 : 1);
