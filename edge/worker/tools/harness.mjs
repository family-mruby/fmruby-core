// harness.mjs - what test.mjs and wake.mjs have in common: checks that are
// counted, and a run that is repeated with an empty directory for the machines.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { Server } from './server.mjs';

export const option = (name, value) =>
  Number(process.argv.map((a) => new RegExp(`^--${name}=(\\d+)$`).exec(a)?.[1]).find(Boolean) ?? value);

export const ms = (value) => `${Math.round(value)} ms`;

let failures = 0;
let checks = 0;
export function check(what, ok, more = '') {
  checks++;
  if (!ok) failures++;
  console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}${more === '' ? '' : `: ${more}`}`);
}

// run(server): `server` is not started yet. Ends the process.
export async function repeat(name, run, options) {
  const reps = option('reps', 1);
  let server = null;
  for (const signal of ['SIGINT', 'SIGTERM']) {
    process.on(signal, async () => { await server?.stop('SIGKILL'); process.exit(1); });
  }
  for (let i = 0; i < reps; i++) {
    console.log(`--- ${name}, run ${i + 1} of ${reps}`);
    const state = fs.mkdtempSync(path.join(os.tmpdir(), 'fmrb-edge-worker-'));
    const started = performance.now();
    server = new Server({ ...options, state });
    try {
      await run(server);
    } catch (error) {
      check('the run went to its end', false, error.stack);
    } finally {
      await server.stop('SIGKILL');
      fs.rmSync(state, { recursive: true, force: true });
    }
    console.log(`    ${((performance.now() - started) / 1000).toFixed(0)} s`);
  }
  if (checks > 0) console.log(failures === 0 ? `${name}: all ${checks} checks passed` : `${name}: ${failures} of ${checks} checks failed`);
  process.exit(failures === 0 ? 0 : 1);
}
