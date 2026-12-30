// index.mjs - the Worker: hands out the page and passes a machine's WebSocket
// on to its Durable Object. Files of the site (edge/build/site) are answered
// before the Worker is asked.
//
//   /               what this is, and the way to a machine
//   /m/<name>       the page of one machine
//   /m/<name>/ws    its WebSocket (src/protocol.mjs)
//   /m/<name>/stats what is known of it, as JSON, without starting it

import { MachineObject } from './machine_object.mjs';

export { MachineObject };

const MACHINE = /^\/m\/([a-z0-9-]{1,32})(?:\/(ws|stats))?$/;

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    const [, name, part] = MACHINE.exec(url.pathname) || [];
    if (!name) return new Response('Not found\n', { status: 404 });
    if (!part) return env.ASSETS.fetch(new Request(new URL('/machine', url), { method: request.method }));

    const machine = env.MACHINES.get(env.MACHINES.idFromName(name));
    if (part === 'stats') return Response.json(await machine.stats());
    if (request.headers.get('Upgrade') !== 'websocket') {
      return new Response('A WebSocket is expected here\n', { status: 426 });
    }
    // A page of another site must not reach a machine through its visitor.
    const origin = request.headers.get('Origin');
    if (origin && URL.parse(origin)?.host !== url.host) return new Response('Another origin\n', { status: 403 });
    return machine.fetch(request);
  },
};
