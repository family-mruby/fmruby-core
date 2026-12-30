// away_measure.mjs - how long Long Diary takes to go from the native program to
// a machine in a local workerd and to come back, and how large it is
// (rake edge:worker:measure_away). Both on this PC: the network is not in it.
//
//   node edge/worker/tools/away_measure.mjs [--times=5] [--port=18890]
//
// The times are from the log of the native program: from the key to the answer
// that says it runs there, and from the key to its first run here.

import path from 'node:path';
import { sleep } from './client.mjs';
import { option, repeat } from './harness.mjs';
import { Home } from './native.mjs';

const times = option('times', 5);
const port = option('port', 18890);

// The time of the first line with `text` after `from`, in ms.
function at(log, text, from) {
  const end = log.indexOf(text, from);
  if (end < 0) throw new Error(`not in the log: ${text}`);
  return Number(/\((\d+)\)/.exec(log.slice(log.lastIndexOf('\n', end) + 1, end))[1]);
}

const row = (what, values) => {
  const sorted = [...values].sort((a, b) => a - b);
  console.log(`  ${what.padEnd(44)} ${String(sorted[sorted.length >> 1]).padStart(6)}   ${values.join(' ')}`);
};

async function run(server) {
  const found = {};
  const add = (what, value) => { (found[what] ??= []).push(value); };
  const homes = [];
  await server.start();
  try {
    for (let i = 0; i < times; i++) {
      const url = `${server.base}/m/m${i}`;
      const home = new Home({ dir: path.join(server.state, 'home', String(i)), port: port + 10 + i, url });
      homes.push(home);
      await home.start();
      await home.beginDiary();
      await home.openAway();
      const stats = async () => (await fetch(`${url}/stats`)).json();
      const go = async (from, to, there) => {
        home.now();
        const start = home.mark;
        home.enter();
        await home.reaches(to, 30);
        const how = await stats();
        const ran = there ? at(home.log, ` ${to}\n`, start) : at(home.log, 'restored /home/away/', start);
        add(`${there ? 'go' : 'come back'}, ${how.life === home.life ? 'in memory' : how.how === 'boot' ? 'no machine yet' : 'asleep'} (ms)`,
            ran - at(home.log, ` ${from}\n`, start));
        home.life = how.life;
        const sizes = [...home.log.slice(start).matchAll(/(?:written: \S+|restored \S+) \((\d+) bytes/g)];
        add(`image, ${there ? 'going' : 'coming back'} (bytes)`, Number(sizes.at(-1)[1]));
        await sleep(1000);
      };
      await go('writing', 'away', true);
      await go('taking', 'telling', false);
      await go('writing', 'away', true);
      await sleep(26000);        // over an entry, and out of memory after it
      await go('taking', 'telling', false);
      await sleep(14000);
      await go('writing', 'away', true);
      await home.kill();
    }
  } finally {
    await Promise.all(homes.map((home) => home.kill()));
  }
  console.log(`  ${'median, then each'.padEnd(44)}`);
  for (const what of Object.keys(found).sort()) row(what, found[what]);
}

await repeat('edge:worker:measure_away', run, { port, inspectorPort: port + 1, vars: { SAVE_SECONDS: 3, ALONE_SECONDS: 5 } });
