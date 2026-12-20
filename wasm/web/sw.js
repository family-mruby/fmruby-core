// The page's Service Worker (doc/rack_server N11b): the Web apps of the
// browser build, and the cross-origin isolation of coi-serviceworker.
//
// A Web app (an .app.toml with rack =) running in a Family mruby page of
// this origin is reached at <this folder>webapp/<port>/..., in any tab of
// the same browser. Such a request is not sent anywhere: it is written out
// as the bytes of an HTTP/1.1 request and given to the open Family mruby
// pages (wasm/web/webapps.js); the one whose app holds that port queues it
// for the app (picoruby-fmrb-rack's PageServer), which answers as it does
// over TCP on a board, and that answer is the Response. Nothing is kept
// here between requests (a Service Worker may be stopped at any time).
//
// Every other request is coi-serviceworker's, loaded below from ?coi= (its
// URL as the page has it): this file is registered in its place, at the
// same scope, so the page keeps one worker. The fetch listener here comes
// first and stops the event for the requests it answers.
//
// Borrowed from fmruby-web's web/sw.js (the relay to the window that holds
// the VM: an ack at once, then the answer); the request goes as HTTP bytes
// rather than as fields, since the app's server reads HTTP.
const PARAMS = new URL(self.location.href).searchParams;
const TOP = new URL(self.registration.scope).pathname;
const PREFIX = TOP + "webapp/";
const ACK_MS = 5000;

function plain(status, text) {
  return new Response(text + "\n", { status, headers: { "content-type": "text/plain; charset=utf-8" } });
}

// A string of bytes (each char < 256: a URL, header names and values) as bytes
function latin1(s) {
  const out = new Uint8Array(s.length);
  for (let i = 0; i < s.length; i++) out[i] = s.charCodeAt(i) & 0xff;
  return out;
}

// The request as HTTP/1.1 bytes: the request line with the path as it came
// (%XX kept), the headers, the body
async function httpBytes(req, url) {
  const lines = [`${req.method} ${url.pathname}${url.search} HTTP/1.1`, `host: ${url.host}`];
  for (const [k, v] of req.headers) {
    const name = k.toLowerCase();
    if (name === "host" || name === "content-length" || name === "transfer-encoding") continue;
    lines.push(`${name}: ${v}`);
  }
  const body = req.method === "GET" || req.method === "HEAD" ? new Uint8Array(0) : new Uint8Array(await req.arrayBuffer());
  if (body.length > 0) lines.push(`content-length: ${body.length}`);
  const head = latin1(lines.join("\r\n") + "\r\n\r\n");
  const all = new Uint8Array(head.length + body.length);
  all.set(head, 0);
  all.set(body, head.length);
  return all;
}

// Ask the Family mruby pages: the one holding the port answers {ack} at
// once and {mine, status, headers, body} when done; the others {mine: false}
function ask(wins, msg) {
  return new Promise((resolve) => {
    let left = wins.length;
    let acked = false;
    const timer = setTimeout(() => { if (!acked) resolve(null); }, ACK_MS);
    const end = (v) => { clearTimeout(timer); resolve(v); };
    if (!left) { end(null); return; }
    for (const w of wins) {
      const ch = new MessageChannel();
      ch.port1.onmessage = (m) => {
        const d = m.data || {};
        if (d.ack) { acked = true; clearTimeout(timer); return; }
        if (d.mine) { end(d); return; }
        if (--left === 0 && !acked) end(null);
      };
      w.postMessage(msg, [ch.port2]);
    }
  });
}

const NO_BODY = new Set([101, 103, 204, 205, 304]);

async function relay(req, url) {
  const m = /^(\d+)(\/.*)?$/.exec(url.pathname.slice(PREFIX.length));
  if (!m) return plain(404, "a Web app of this page is at webapp/<port>/");
  // the app's top as a folder, so its relative links stay under it
  if (!m[2]) return Response.redirect(url.origin + url.pathname + "/" + url.search, 301);
  const port = Number(m[1]);
  const raw = await httpBytes(req, url);
  const wins = (await self.clients.matchAll({ type: "window", includeUncontrolled: true }))
    .filter((c) => !new URL(c.url).pathname.startsWith(PREFIX));
  const a = await ask(wins, { t: "fmrb-rack-fetch", port, raw: raw.buffer });
  if (!a) return plain(503, `no Web app on port ${port} in an open Family mruby page of this browser`);
  const headers = new Headers();
  for (const [k, v] of a.headers || []) {
    const name = k.toLowerCase();
    // set-cookie cannot be given from here (a Service Worker's Response)
    if (name === "connection" || name === "transfer-encoding" || name === "set-cookie") continue;
    try { headers.append(name, v); } catch (e) { /* a value the Headers refuse */ }
  }
  const body = req.method === "HEAD" || NO_BODY.has(a.status) ? null : a.body;
  return new Response(body, { status: a.status, headers });
}

self.addEventListener("fetch", (ev) => {
  const url = new URL(ev.request.url);
  if (url.origin !== self.location.origin || !url.pathname.startsWith(PREFIX)) return;
  ev.stopImmediatePropagation();
  ev.respondWith(relay(ev.request, url).catch((e) => plain(502, `the Web app's answer was lost: ${e && e.message ? e.message : e}`)));
});

// coi-serviceworker, from this origin only
const COI = PARAMS.get("coi");
if (COI && new URL(COI, self.location.href).origin === self.location.origin) {
  importScripts(COI);
} else {
  self.addEventListener("install", () => self.skipWaiting());
  self.addEventListener("activate", (ev) => ev.waitUntil(self.clients.claim()));
}
