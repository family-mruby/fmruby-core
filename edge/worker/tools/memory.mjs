// memory.mjs - the memory of one machine as the isolate of a Worker counts it:
// the JavaScript heap, the wasm memory and the buffers. A local workerd does
// not tell, so the same code (Machine, Frames, Store) runs under Node.js here,
// with node:sqlite in place of the Durable Object's storage.
//
//   node --expose-gc edge/worker/tools/memory.mjs     (rake edge:worker:measure)
//
// "Outside" is the wasm memory (32 MB) and the buffers, those that wait for the
// garbage collector included.

import fs from 'node:fs';
import { createRequire } from 'node:module';
import path from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import { fileURLToPath } from 'node:url';
import { deflateRawSync } from 'node:zlib';
import { Machine } from '../../host/machine.mjs';
import { Frames } from '../src/frames.mjs';
import { Store } from '../src/store.mjs';

const build = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../build');

// As much of a Durable Object's storage as store.mjs uses.
function storage() {
  const db = new DatabaseSync(':memory:');
  const exec = (query, ...values) => {
    if (/^\s*(CREATE|DELETE FROM broken)/.test(query)) { db.exec(query); return { rowsWritten: 0 }; }
    const statement = db.prepare(query);
    if (!/^\s*SELECT/.test(query)) return { rowsWritten: Number(statement.run(...values).changes) };
    // A BLOB is an ArrayBuffer there and a Uint8Array here.
    const rows = function* () {
      for (const row of statement.iterate(...values)) {
        if (row.data) row.data = row.data.buffer;
        yield row;
      }
    };
    return { toArray: () => [...rows()], raw: () => [...rows()].map(Object.values), [Symbol.iterator]: rows };
  };
  return {
    sql: { exec, databaseSize: 0 },
    transactionSync(fn) {
      db.exec('BEGIN');
      const result = fn();
      db.exec('COMMIT');
      return result;
    },
  };
}

const mb = (bytes) => (bytes / 1048576).toFixed(1).padStart(6);
function show(label) {
  const { heapUsed, external } = process.memoryUsage();
  console.log(`${label.padEnd(32)} JS heap ${mb(heapUsed)} MB, outside it ${mb(external)} MB, together ${mb(heapUsed + external)} MB`);
}

const createModule = createRequire(import.meta.url)(path.join(build, 'core.js'));
const wasmModule = await WebAssembly.compile(fs.readFileSync(path.join(build, 'core.wasm')));
global.gc();
show('nothing yet');

const quiet = { print: () => {}, printErr: () => {} };
let pack = new Uint8Array(fs.readFileSync(path.join(build, 'flash.pack')));
let machine = await Machine.boot({ createModule, wasmModule, pack, moduleOptions: quiet });
show('just booted, with the pack');
pack = null;
const until = performance.now() + 4000;
while (performance.now() < until) {
  machine.pump(10);
  await new Promise((resolve) => setTimeout(resolve, Math.max(0, machine.nextMs())));
}
const frames = new Frames();
const m = machine.module;
frames.take(new Uint32Array(m.HEAPU32.buffer, m._fmrb_wasm_frame_rgba(), 426 * 240), 426, 240);
frames.message(0, (bytes) => deflateRawSync(bytes, { level: 1 }));
global.gc();
show('running');

const store = new Store(storage());
let from = performance.now();
let written = store.save(machine);
show(`first save, ${written.pages} pages`);
console.log(`  ${(performance.now() - from).toFixed(0)} ms`);
global.gc();
show('  after collecting');
machine.pump(10);
from = performance.now();
written = store.save(machine);
show(`the next, ${written.pages} pages`);
console.log(`  ${(performance.now() - from).toFixed(0)} ms`);

// A restart by hand: the new machine beside the old one.
global.gc();
const image = store.image();
const second = await Machine.resume({ createModule, wasmModule, image, moduleOptions: quiet });
show('a second one resumed beside it');
machine = null;
second.pump(1);
process.exit(0);
