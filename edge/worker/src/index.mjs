// index.mjs - the Worker: hands out the page and passes a machine's WebSocket
// on to its Durable Object. Files of the site (edge/build/site) are answered
// before the Worker is asked.
//
//   /               what this is, and the way to a machine
//   /m/<name>       the page of one machine
//   /m/<name>/ws    its WebSocket (src/protocol.mjs)
//   /m/<name>/stats what is known of it, as JSON, without starting it
//   /m/<name>/guests, /m/<name>/guests/<id>[/take|/done]
//                   apps that another machine brings and takes back
//                   (src/guests.mjs)

import { GUEST_ID, PARCEL_BYTES } from './guests.mjs';
import { MachineObject } from './machine_object.mjs';

export { MachineObject };

const MACHINE = /^\/m\/([a-z0-9-]{1,32})(?:\/(ws|stats|guests(?:\/[^/]+(?:\/(?:take|done))?)?))?$/;

// Which request it is; null: none.
function guestRequest(method, [id, act]) {
  if (id === undefined) return method === 'GET' ? 'list' : null;
  if (!GUEST_ID.test(id)) return null;
  if (act) return method === 'POST' ? act : null;
  return method === 'GET' || method === 'PUT' ? method : null;
}

async function guests(request, machine, path) {
  // A header that a page of another site cannot send.
  if (request.headers.get('X-Fmrb-Guest') !== '1') return new Response('Not from a machine\n', { status: 403 });
  const what = guestRequest(request.method, path);
  if (!what) return new Response('Not a request\n', { status: 400 });
  if (what === 'list') return Response.json(await machine.guestList());
  let bytes = null;
  if (what === 'PUT') {
    const length = Number(request.headers.get('Content-Length'));
    if (!(length > 0)) return new Response('Its length is needed\n', { status: 411 });
    // It has not been seen: the app can go on where it was.
    if (length > PARCEL_BYTES) return Response.json({ state: 'refused', reason: 'it is too large' }, { status: 413 });
    bytes = await request.arrayBuffer();
  }
  const answer = await machine.guest(what, path[0], bytes);
  if (answer.bytes) return new Response(answer.bytes, { status: answer.status });
  return Response.json(answer.json, { status: answer.status });
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    const [, name, part] = MACHINE.exec(url.pathname) || [];
    if (!name) return new Response('Not found\n', { status: 404 });
    if (!part) return env.ASSETS.fetch(new Request(new URL('/machine', url), { method: request.method }));

    const machine = env.MACHINES.get(env.MACHINES.idFromName(name));
    if (part === 'stats') return Response.json(await machine.stats());
    if (part.startsWith('guests')) return guests(request, machine, part.split('/').slice(1));
    if (request.headers.get('Upgrade') !== 'websocket') {
      return new Response('A WebSocket is expected here\n', { status: 426 });
    }
    // A page of another site must not reach a machine through its visitor.
    const origin = request.headers.get('Origin');
    if (origin && URL.parse(origin)?.host !== url.host) return new Response('Another origin\n', { status: 403 });
    return machine.fetch(request);
  },
};
