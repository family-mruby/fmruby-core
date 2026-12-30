// wake_measure.mjs - what a program costs that sleeps, wakes with nobody
// watching and sleeps again, in a local workerd (rake edge:worker:measure_wake).
//
//   node edge/worker/tools/wake_measure.mjs            Long Diary every 15 s: alone,
//                                                      behind Breakout.py
//                                                      (--alone, --breakout: that one)
//   node edge/worker/tools/wake_measure.mjs --minutes  one sleep of ten minutes
//
// CPU time is that of the workerd process, from before a wake to twelve seconds
// after it, when the machine has left memory. rows: what SQLite says, and the
// two alarms and two rows of the table `wake` of each time.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import { Client, KEY, sleep } from './client.mjs';
import { Server } from './server.mjs';

const WAKES = 6;
const BESIDE_ROWS = 4;
const DIARY = [109, 206];
const BREAKOUT = [109, 80];
const GAME = [36, 26, 246, 200];     // Breakout.py's window without its title
const port = 18990;
const state = fs.mkdtempSync(path.join(os.tmpdir(), 'fmrb-edge-worker-'));
const server = new Server({ port, inspectorPort: port + 1, state });
for (const signal of ['SIGINT', 'SIGTERM']) process.on(signal, async () => { await server.stop('SIGKILL'); process.exit(1); });

const median = (values) => [...values].sort((a, b) => a - b)[values.length >> 1];
const range = (values, digits = 0) =>
  `${median(values).toFixed(digits)} (${Math.min(...values).toFixed(digits)} to ${Math.max(...values).toFixed(digits)})`;

function last(id) {
  const db = new DatabaseSync(server.databases().find((file) => file.includes(id)), { readOnly: true, timeout: 2000 });
  try {
    return JSON.parse(db.prepare('SELECT last FROM wake').get()?.last || 'null');
  } finally {
    db.close();
  }
}

async function wakes(id, count, seconds) {
  const runs = [];
  let cpu = server.cpuMs();
  for (const end = Date.now() + seconds * 1000; runs.length < count; await sleep(50)) {
    if (Date.now() > end) throw new Error('waited in vain');
    const run = last(id);
    if (!run || run.from === runs.at(-1)?.from) continue;
    runs.push(run);
    await sleep(12000);
    const now = server.cpuMs();
    run.cpu = now - cpu;
    cpu = now;
  }
  return runs;
}

async function start(name) {
  const client = await Client.open(server, name);
  await client.running();
  await client.desktop();
  await sleep(1500);
  return client;
}

async function diary(client, ...keys) {
  await client.click(...DIARY);
  await client.click(...DIARY);
  await sleep(1500);
  for (const code of [...keys, KEY.enter]) await client.key(code);
  await sleep(500);
}

async function leave(client, name) {
  await client.close();
  await sleep(300);
  const { id } = await (await fetch(`${server.base}/m/${name}/stats`)).json();
  await sleep(500);
  return id;
}

const BESIDE = {
  alone: async (client) => diary(client, KEY.left, KEY.left),
  breakout: async (client) => {
    await diary(client, KEY.left, KEY.left);
    await client.click(...BREAKOUT);
    await client.click(...BREAKOUT);
    await sleep(2500);
    await client.key(KEY.space);
    await sleep(500);
  },
};

const only = Object.keys(BESIDE).find((name) => process.argv.includes(`--${name}`));

try {
  await server.start();
  if (process.argv.includes('--minutes')) {
    const client = await start('minutes');
    await diary(client);
    const id = await leave(client, 'minutes');
    console.log(`left at ${new Date().toISOString()}`);
    const [run] = await wakes(id, 1, 660);
    console.log(`woken at ${new Date(run.from).toISOString()}, ${run.from - run.scheduled} ms late, ${run.to - run.from} ms awake, ` +
                `${run.rows + BESIDE_ROWS} rows, ${run.cpu} ms CPU, ${run.how}, at rest: ${run.atRest}`);
    const db = new DatabaseSync(server.databases()[0], { readOnly: true, timeout: 2000 });
    console.log(Buffer.from(db.prepare("SELECT data FROM home WHERE path = '/home/diary.txt'").get().data).toString().trim());
    db.close();
  } else {
    for (const [name, prepare] of Object.entries(BESIDE)) {
      if (only && name !== only) continue;
      const client = await start(name);
      await prepare(client);
      const field = client.cut(GAME);
      const id = await leave(client, name);
      const runs = await wakes(id, WAKES, 40 * WAKES);
      const of = (get) => runs.map(get);
      console.log(`${name}: ${WAKES} wakes, at rest: ${of((r) => r.atRest).join()}`);
      console.log(`  awake ${range(of((r) => r.to - r.from))} ms, late ${range(of((r) => r.from - r.scheduled))} ms, ` +
                  `${range(of((r) => r.rows + BESIDE_ROWS))} rows, CPU ${range(of((r) => r.cpu).slice(1))} ms`);
      const again = await Client.open(server, name);
      await again.running();
      again.savePng(path.join(path.dirname(new URL(import.meta.url).pathname), `../../build/wake_${name}.png`));
      if (name === 'breakout') {
        console.log(`  ${again.cut(GAME).reduce((n, v, i) => n + (v !== field[i] ? 1 : 0), 0)} pixels of the game differ`);
      }
      await again.close();
    }
  }
} catch (error) {
  console.error(error);
  process.exitCode = 1;
} finally {
  await server.stop('SIGKILL');
  fs.rmSync(state, { recursive: true, force: true });
}
process.exit();
