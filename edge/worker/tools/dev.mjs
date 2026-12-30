// dev.mjs - the Worker on this PC (rake edge:worker:dev). Machines are kept in
// edge/build/worker-state. Ctrl-C ends it.

import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { Server } from './server.mjs';

const port = Number(/^--port=(\d+)$/.exec(process.argv[2] || '')?.[1] || 8790);
const state = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../build/worker-state');
const server = new Server({ port, inspectorPort: port + 1, state, output: 'inherit' });
for (const signal of ['SIGINT', 'SIGTERM']) process.on(signal, async () => { await server.stop(); process.exit(0); });
await server.start();
console.log(`open ${server.base}/`);
await server.exited;
