// The browser build's side of compare.rb --web (doc/rack_server N11b): the
// requests of cases asked from a tab of the browser that has the Family
// mruby page open, at the Web app's address (<page folder>webapp/<port>/),
// so each goes through the page's Service Worker to the app, as a person's
// tab would. Prints one JSON line per case: status, the headers, the body
// (base64) and the time.
//
//   node test/rack_server/web_ask.mjs CDP_PORT APP_URL CASES_JSON
//
// CDP_PORT: the browser's remote debugging port (it must be the browser
// that holds the page). APP_URL: the app's address, ending in a slash. A
// redirect is not followed: fetch cannot read a 3xx (redirect: "manual"
// gives an opaque answer), so its status and headers are taken from the
// browser's own record of the response (the Network domain's
// redirectResponse).
import fs from "node:fs";

const [port, appUrl, casesFile] = process.argv.slice(2);
const cases = JSON.parse(fs.readFileSync(casesFile, "utf8"));
const base = `http://127.0.0.1:${port}`;

// a tab at the app's address (the first case's page loads the Service
// Worker's client there)
let target = (await (await fetch(`${base}/json/list`)).json()).find((t) => t.type === "page" && t.url.startsWith(appUrl));
if (!target) {
  target = await (await fetch(`${base}/json/new?${encodeURIComponent(appUrl)}`, { method: "PUT" })).json();
}
const ws = new WebSocket(target.webSocketDebuggerUrl);
await new Promise((r) => ws.addEventListener("open", r));
let id = 0;
const pending = new Map();
const responses = [];
ws.addEventListener("message", (ev) => {
  const m = JSON.parse(ev.data);
  if (m.id && pending.has(m.id)) { pending.get(m.id)(m); pending.delete(m.id); }
  // a redirect shows as the next request's redirectResponse (Chrome reports
  // it even when the fetch does not follow it)
  if (m.method === "Network.responseReceived") responses.push(m.params.response);
  if (m.method === "Network.requestWillBeSent" && m.params.redirectResponse) responses.push(m.params.redirectResponse);
});
const send = (method, params = {}) => new Promise((r) => {
  const i = ++id;
  pending.set(i, r);
  ws.send(JSON.stringify({ id: i, method, params }));
});
const evaluate = async (expression) => {
  const r = await send("Runtime.evaluate", { expression, awaitPromise: true, returnByValue: true });
  if (r.result?.exceptionDetails) throw new Error(JSON.stringify(r.result.exceptionDetails).slice(0, 600));
  return r.result?.result?.value;
};
await send("Network.enable");
await send("Page.enable");
// the tab has its page (a fresh tab is about:blank until the app answers)
for (let i = 0; i < 600; i++) {
  const st = await evaluate("location.href + ' ' + document.readyState").catch(() => "");
  if (st.startsWith(appUrl) && st.endsWith(" complete")) break;
  await new Promise((r) => setTimeout(r, 100));
}

const ASK = `async (c, appUrl) => {
  const url = new URL(c.path.replace(/^\\//, "") + (c.query ? "?" + c.query : ""), appUrl).href;
  const init = { method: c.method, headers: Object.assign({}, c.headers || {}), redirect: "manual", cache: "no-store" };
  if (c.body !== undefined && c.body !== null) init.body = c.body;
  const t0 = performance.now();
  const r = await fetch(url, init);
  const ms = performance.now() - t0;
  const buf = new Uint8Array(await r.arrayBuffer());
  let bin = "";
  for (let i = 0; i < buf.length; i++) bin += String.fromCharCode(buf[i]);
  const headers = {};
  for (const [k, v] of r.headers) headers[k] = v;
  return { url, type: r.type, status: r.status, headers, body: btoa(bin), ms };
}`;

for (const c of cases) {
  responses.length = 0;
  const out = await evaluate(`(${ASK})(${JSON.stringify(c)}, ${JSON.stringify(appUrl)})`);
  if (out.type === "opaqueredirect") {
    // the 3xx as the browser received it from the Service Worker (its
    // record may come a moment after the fetch has resolved)
    let seen = null;
    for (let i = 0; i < 20 && !seen; i++) {
      seen = responses.filter((x) => x.url === out.url).pop();
      if (!seen) await new Promise((r) => setTimeout(r, 50));
    }
    if (seen) {
      out.status = seen.status;
      out.headers = {};
      for (const [k, v] of Object.entries(seen.headers)) out.headers[k.toLowerCase()] = v;
    }
  }
  delete out.type;
  delete out.url;
  console.log(JSON.stringify(out));
}
ws.close();
