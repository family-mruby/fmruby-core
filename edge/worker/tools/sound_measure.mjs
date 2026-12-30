// sound_measure.mjs - what the sound costs, in a local workerd
// (rake edge:worker:measure_sound).
//
//   node edge/worker/tools/sound_measure.mjs [--seconds=60] [--port=18990]
//
// Three workerds at once, each with one machine and two viewers: an idle
// desktop, Trail Duel played by both, and a song. Each with nobody, one and both
// listening. CPU time is that of the whole workerd process (/proc). A build
// without sound gives the first column alone.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { Client, sleep } from './client.mjs';
import * as duel from './duel.mjs';
import { option } from './harness.mjs';
import { Server } from './server.mjs';

// V8 compiles the machine a second time in the background: about 0.7 s of CPU
// time, one to two minutes after the start. That must be over.
const WARM_MS = 120000;
const seconds = option('seconds', 60);
const port = option('port', 18990);
const SITE = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../build/site_sound');
const SOUNDS_ICON = [37, 118];
const DUEL_ICON = [37, 160];

const idle = (clients, until) => sleep(until - performance.now());

const SCENES = {
  idle: { prepare: () => {}, during: idle },
  duel: {
    prepare: async (clients) => {
      await duel.openDuel(clients[0], DUEL_ICON);
      for (const [i, client] of clients.entries()) await duel.sit(client, i);
    },
    // A turn every 310 ms each, without looking; a button joins the next match.
    during: (clients, until) => Promise.all(clients.map(async (client, player) => {
      for (let i = 0; performance.now() < until; i++) {
        const next = performance.now() + 310;
        await client.key(i % 10 === 9 ? duel.BUTTON : duel.KEYS[[duel.UP, player === 0 ? duel.RIGHT : duel.LEFT, duel.DOWN][i % 3]]);
        await sleep(next - performance.now());
      }
    })),
  },
  song: {
    prepare: async ([client]) => {
      await client.click(...SOUNDS_ICON);
      await client.click(...SOUNDS_ICON);
      await sleep(2000);
      await client.key(31);
      await sleep(500);
    },
    during: idle,
  },
};

const total = (clients, key) => clients.reduce((sum, client) => sum + client[key], 0);

async function measure(server, name, { prepare, during }) {
  await server.start();
  const clients = [await Client.open(server, name), await Client.open(server, name)];
  for (const client of clients) await client.running();
  await clients[0].desktop();
  await sleep(2500);
  await prepare(clients);
  await during(clients, performance.now() + WARM_MS);
  const lines = [];
  for (const listeners of clients[0].listen ? [0, 1, 2] : [0]) {
    for (const client of clients.slice(0, listeners)) client.listen(true);
    await during(clients, performance.now() + 6000);
    const before = await clients[0].ask('stats');
    const from = { cpu: server.cpuMs(), at: performance.now(), bytes: total(clients, 'bytes'), sound: total(clients, 'soundBytes') };
    await during(clients, from.at + seconds * 1000);
    const time = (performance.now() - from.at) / 1000;
    const cpu = server.cpuMs() - from.cpu;
    const after = await clients[0].ask('stats');
    lines.push(`${name.padEnd(6)} ${listeners} listening: ${(cpu / time).toFixed(1)} ms CPU/s, ${((after.pumps - before.pumps) / time).toFixed(1)} pumps/s, ` +
               `pictures ${((total(clients, 'bytes') - from.bytes) / 1024 / time / clients.length).toFixed(2)} KB/s for each, ` +
               `sound ${listeners ? ((total(clients, 'soundBytes') - from.sound) / 1024 / time / listeners).toFixed(2) : 0} KB/s for each listener, ` +
               `${(after.memoryBytes / 1048576).toFixed(1)} MB linear`);
  }
  return lines;
}

const state = fs.mkdtempSync(path.join(os.tmpdir(), 'fmrb-edge-worker-'));
const servers = Object.keys(SCENES).map((name, i) =>
  new Server({ port: port + 2 * i, inspectorPort: port + 2 * i + 1, state: path.join(state, name), site: SITE, vars: { SAVE_SECONDS: 3600 } }));
const stop = () => Promise.all(servers.map((server) => server.child && server.stop('SIGKILL')));
for (const signal of ['SIGINT', 'SIGTERM']) process.on(signal, async () => { await stop(); process.exit(1); });
try {
  const all = await Promise.all(Object.entries(SCENES).map(([name, scene], i) => measure(servers[i], name, scene)));
  console.log(all.flat().join('\n'));
} catch (error) {
  console.error(error);
  process.exitCode = 1;
} finally {
  await stop();
  fs.rmSync(state, { recursive: true, force: true });
}
process.exit();
