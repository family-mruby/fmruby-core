// measure.mjs - what a machine costs in a local workerd (rake edge:worker:measure).
//
// The clock of a Worker stands still while it computes, so CPU time is that of
// the whole workerd process (/proc), and so is the memory here, with the
// compiled code and SQLite in it; memory.mjs has the isolate's part. One
// viewer. wrangler runs a second workerd in front, which is not counted.

import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { Client, KEY, same, sleep } from './client.mjs';
import * as duel from './duel.mjs';
import { Server } from './server.mjs';

const TEXT = [6, 36, 236, 166];
const SCENE_MS = 10000;
const port = 18990;
const state = fs.mkdtempSync(path.join(os.tmpdir(), 'fmrb-edge-worker-'));
const server = new Server({ port, inspectorPort: port + 1, state, vars: { SAVE_SECONDS: 3600 } });
for (const signal of ['SIGINT', 'SIGTERM']) process.on(signal, async () => { await server.stop('SIGKILL'); process.exit(1); });

// The process with the machines: of the server's two workerds the one that does
// not listen on its port.
let machines = null;
function findMachines() {
  const listening = execFileSync('ss', ['-ltnpH', `sport = :${port}`], { encoding: 'utf8' });
  const front = Number(/pid=(\d+)/.exec(listening)[1]);
  const others = server.pids().filter(([pid, name]) => name === 'workerd' && pid !== front);
  if (others.length !== 1) throw new Error(`${others.length} processes that may have the machines`);
  machines = others[0][0];
}
const tick = 10;                     // ms, of the times in /proc/<pid>/stat
const cpuMs = () => {
  const fields = fs.readFileSync(`/proc/${machines}/stat`, 'utf8').replace(/^.*\) /s, '').split(' ');
  return (Number(fields[11]) + Number(fields[12])) * tick;
};
const processMb = () => {
  const status = fs.readFileSync(`/proc/${machines}/status`, 'utf8');
  return ['VmRSS', 'VmHWM'].map((key) => `${key} ${(Number(new RegExp(`${key}:\\s+(\\d+)`).exec(status)[1]) / 1024).toFixed(0)} MB`).join(', ');
};

const typing = async (client, until) => {
  for (let i = 0; performance.now() < until; i++) {
    await client.key(4 + (i % 26));
    await sleep(75);
  }
};
const idle = (client, until) => sleep(until - performance.now());

const SCENES = {
  idle: { prepare: () => {}, during: idle },
  typing: {
    prepare: async (client) => { await client.click(37, 80); await client.click(37, 80); await sleep(1500); },
    during: typing,
  },
  breakout: {
    prepare: async (client) => {
      await client.click(109, 80);
      await client.click(109, 80);
      await sleep(2500);
      await client.key(KEY.space);
    },
    during: async (client, until) => {
      // The next ball, when one is lost.
      while (performance.now() < until) { await client.key(KEY.space); await sleep(900); }
    },
  },
};

async function measure(client, during, ms) {
  const from = { cpu: cpuMs(), at: performance.now(), bytes: client.bytes, pictures: client.pictures, sent: client.sentCount || 0, stats: await client.ask('stats') };
  await during(client, from.at + ms);
  const seconds = (performance.now() - from.at) / 1000;
  const stats = await client.ask('stats');
  const per = (value) => value / seconds;
  return {
    cpu: per(cpuMs() - from.cpu), bytes: per(client.bytes - from.bytes), pictures: per(client.pictures - from.pictures),
    up: per(client.sentCount - from.sent), pumps: per(stats.pumps - from.stats.pumps),
  };
}

const known = new Set();
async function fresh(name) {
  const client = await Client.open(server, name);
  const send = client.send.bind(client);
  client.sentCount = 0;
  client.send = (message) => { client.sentCount++; send(message); };
  await client.running();
  if (!known.has(name)) await client.desktop();
  known.add(name);
  client.desktopAfter = performance.now() - client.openedAt;
  await sleep(2500);
  return client;
}

const only = process.argv.includes('--duel');        // the two players alone
const show = (label, text) => console.log(`${label.padEnd(26)} ${text}`);

// What a minute changes, and coming back after the object left memory.
async function aMinute() {
  const clients = {};
  for (const [name, { prepare }] of Object.entries(SCENES)) {
    clients[name] = await fresh(name);
    if (name !== 'idle') await clients[name].key(KEY.space);
    await clients[name].ask('save', 'saved');
  }
  const until = performance.now() + 60000;
  await Promise.all(Object.entries(clients).map(([name, client]) => SCENES[name].during(client, until)));
  for (const [name, client] of Object.entries(clients)) {
    const from = performance.now();
    const { rows, pages } = await client.ask('save', 'saved');
    const { storedBytes } = await client.ask('stats');
    show(`a minute of ${name}`, `${rows} rows, ${pages} pages, ${(performance.now() - from).toFixed(0)} ms, ` +
         `${(storedBytes / 1048576).toFixed(1)} MB stored`);
    client.savePng(path.join(path.dirname(new URL(import.meta.url).pathname), `../../build/worker_${name}.png`));
    await client.close();
  }
  await sleep(12000);
  for (const name of Object.keys(SCENES)) {
    const client = await Client.open(server, name);
    const { how } = await client.running();
    show(`coming back to ${name}`, `${how}, the first picture after ${(client.pictureAt - client.openedAt).toFixed(0)} ms`);
    await client.close();
  }
}

try {
  await server.start();
  findMachines();
  await sleep(1000);
  const quiet = cpuMs();
  await sleep(3000);
  show('workerd, no machine', `${((cpuMs() - quiet) / 3).toFixed(1)} ms CPU/s; ${processMb()}`);

  const first = await fresh('idle');
  show('first boot', `the desktop after ${first.desktopAfter.toFixed(0)} ms, ${first.bytes} bytes so far`);
  show('memory, one machine', processMb());
  const at = performance.now();
  const saved = await first.ask('save', 'saved');
  show('first save', `${saved.rows} rows, ${saved.pages} pages, ${(performance.now() - at).toFixed(0)} ms`);
  show('memory right after it', processMb());

  for (const [name, { prepare, during }] of only ? [] : Object.entries(SCENES)) {
    const client = name === 'idle' ? first : await fresh(name);
    await prepare(client);
    // The compiler works in the background on what a scene uses first.
    await during(client, performance.now() + 6000);
    // Without answers no picture is taken, compared or packed.
    const shown = await measure(client, during, SCENE_MS);
    client.ackDelay = Infinity;
    await sleep(200);
    const blind = await measure(client, during, SCENE_MS);
    show(name, `${shown.cpu.toFixed(0)} ms CPU/s (${blind.cpu.toFixed(0)} without pictures), ${shown.pumps.toFixed(0)} pumps/s, ` +
         `${shown.pictures.toFixed(1)} pictures/s, ${(shown.bytes / 1024).toFixed(2)} KB/s down, ${shown.up.toFixed(1)} messages/s up`);
    client.ackDelay = 0;
    client.send({ t: 'ack', n: 0 });
    if (name === 'typing') {
      const times = [];
      for (let i = 0; i < 20; i++) {
        const before = client.cut(TEXT);
        const sent = performance.now();
        client.input([1, 4 + i, 0], [2, 4 + i, 0]);
        await client.until('the letter', () => !same(before, client.cut(TEXT)));
        times.push(performance.now() - sent);
        await sleep(70 + i);
      }
      times.sort((a, b) => a - b);
      show('  key to picture', `median ${times[10].toFixed(0)} ms, longest ${times[19].toFixed(0)} ms (20 keys)`);
    }
    await client.close();
  }

  // Two who play Trail Duel at the same time, a turn every 310 ms each. The
  // first round is for the compiler.
  const players = [await fresh('duel')];
  await duel.openDuel(players[0]);
  players.push(await fresh('duel'));
  for (const [i, client] of players.entries()) await duel.sit(client, i);
  for (const client of players) await client.key(duel.BUTTON);
  for (const label of [null, 'two players']) {
    await Promise.all(players.map(duel.running));
    const before = await players[0].ask('stats');
    const marks = players.map((client) => [client.bytes, client.sentCount, client.pictures]);
    const cpu = cpuMs();
    const at = performance.now();
    const times = await Promise.all(players.map((client, i) => duel.wave(client, i, 30)));
    const seconds = (performance.now() - at) / 1000;
    const used = cpuMs() - cpu;
    if (label) {
      const { pumps } = await players[0].ask('stats');
      show(label, `${(used / seconds).toFixed(0)} ms CPU/s, ${((pumps - before.pumps) / seconds).toFixed(0)} pumps/s`);
      players.forEach((client, i) => {
        const [bytes, up, pictures] = marks[i];
        const stats = (values) => {
          values.sort((a, b) => a - b);
          return `median ${values[values.length >> 1].toFixed(0)} ms, longest ${values.at(-1).toFixed(0)} ms`;
        };
        show(`  ${i + 1}P`, `key to the head turned: ${stats(times[i].pointed)}; to the first cell: ${stats(times[i].moved)}`);
        show('', `${((client.bytes - bytes) / 1024 / seconds).toFixed(2)} KB/s down, ${((client.sentCount - up) / seconds).toFixed(1)} messages/s up, ` +
             `${((client.pictures - pictures) / seconds).toFixed(1)} pictures/s`);
      });
      break;
    }
    await duel.cleared(players[0]);
  }
  for (const client of players) await client.close();
  if (!only) await aMinute();
} catch (error) {
  console.error(error);
  process.exitCode = 1;
} finally {
  await server.stop('SIGKILL');
  fs.rmSync(state, { recursive: true, force: true });
}
process.exit();
