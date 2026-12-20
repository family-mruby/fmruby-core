// The page's half of the Web apps (doc/rack_server N11b). sw.js hands a
// request for <this folder>webapp/<port>/... to every Family mruby page of
// the origin; the page whose app listens on that port queues it (the table
// globalThis.__fmrbRack, which picoruby-fmrb-rack's src/page_server.c reads
// and writes from the app's task) and, once the app has written its answer
// and closed the connection, sends that answer back.
//
// It also puts sw.js in coi-serviceworker's place: coi-serviceworker
// registers itself (its window half, loaded after this file), and this
// registers sw.js instead, which runs coi-serviceworker inside it. A page
// already cross-origin isolated by its server (the development server)
// does not register coi-serviceworker, so sw.js is registered here as well.
(function () {
  var t = globalThis.__fmrbRack;
  if (!t) { t = globalThis.__fmrbRack = { next: 1, servers: new Map(), conns: new Map() }; }
  var ANSWER_MS = 60000;

  function text(status, msg) {
    return { mine: true, status: status, headers: [["content-type", "text/plain; charset=utf-8"]],
             body: new TextEncoder().encode(msg + "\n").buffer };
  }

  // The app's answer (HTTP/1.1 bytes) as {status, headers, body}
  function parseAnswer(parts) {
    var n = 0;
    parts.forEach(function (p) { n += p.length; });
    var all = new Uint8Array(n);
    var at = 0;
    parts.forEach(function (p) { all.set(p, at); at += p.length; });
    var end = -1;
    for (var i = 0; i + 3 < all.length; i++) {
      if (all[i] === 13 && all[i + 1] === 10 && all[i + 2] === 13 && all[i + 3] === 10) { end = i; break; }
    }
    if (end < 0) return text(502, "the Web app's answer had no end of its headers");
    var head = "";
    for (var j = 0; j < end; j++) head += String.fromCharCode(all[j]);
    var lines = head.split("\r\n");
    var m = /^HTTP\/1\.[01] (\d{3})/.exec(lines[0]);
    if (!m) return text(502, "the Web app's answer had no status line");
    var headers = [];
    for (var k = 1; k < lines.length; k++) {
      var c = lines[k].indexOf(":");
      if (c > 0) headers.push([lines[k].slice(0, c).trim(), lines[k].slice(c + 1).trim()]);
    }
    return { mine: true, status: Number(m[1]), headers: headers, body: all.slice(end + 4).buffer };
  }

  // A port the app no longer serves: what waits for it is answered here
  t.dropServer = function (port) {
    var s = t.servers.get(port);
    if (!s) return;
    t.servers["delete"](port);
    s.queue.forEach(function (c) {
      t.conns["delete"](c.id);
      c.fail(503, "the Web app on port " + port + " stopped");
    });
  };

  // A link the browser would not open as a tab (a popup blocker): shown on
  // the page until it is clicked or closed
  function showLink(url) {
    var bar = document.getElementById("fmrb-webapp-link");
    if (!bar) {
      bar = document.createElement("div");
      bar.id = "fmrb-webapp-link";
      bar.style.cssText = "position:fixed;left:8px;bottom:8px;z-index:20;padding:6px 10px;background:#222;" +
        "color:#eee;font:13px sans-serif;border:1px solid #666;border-radius:4px";
      document.body.appendChild(bar);
    }
    bar.textContent = "Web app: ";
    var a = document.createElement("a");
    a.href = url;
    a.target = "_blank";
    a.rel = "noopener";
    a.textContent = url;
    a.style.color = "#9cf";
    var x = document.createElement("button");
    x.textContent = "x";
    x.style.marginLeft = "8px";
    var close = function () { if (bar.parentNode) bar.parentNode.removeChild(bar); };
    a.addEventListener("click", close);
    x.addEventListener("click", close);
    bar.appendChild(a);
    bar.appendChild(x);
  }

  // From the app's Open button: a new tab of this browser
  t.open = function (url) {
    var w = null;
    try { w = window.open(url, "_blank"); } catch (e) { w = null; }
    if (w) {
      try { w.opener = null; } catch (e) { /* nothing to undo */ }
      return true;
    }
    showLink(url);
    return false;
  };

  var sw = navigator.serviceWorker;
  if (!sw) return;

  sw.addEventListener("message", function (ev) {
    var d = ev.data;
    if (!d || d.t !== "fmrb-rack-fetch") return;
    var reply = ev.ports && ev.ports[0];
    if (!reply) return;
    var s = t.servers.get(d.port);
    if (!s) { reply.postMessage({ mine: false }); return; }
    reply.postMessage({ ack: true });
    var c = { id: t.next++, req: new Uint8Array(d.raw), out: [], port: d.port };
    var finished = false;
    var send = function (m) {
      if (finished) return;
      finished = true;
      clearTimeout(timer);
      reply.postMessage(m, m.body ? [m.body] : []);
    };
    c.done = function () { send(parseAnswer(c.out)); };
    c.fail = function (status, msg) { send(text(status, msg)); };
    var timer = setTimeout(function () {
      var q = t.servers.get(c.port);
      if (q) { var i = q.queue.indexOf(c); if (i >= 0) q.queue.splice(i, 1); }
      t.conns["delete"](c.id);
      c.fail(504, "the Web app on port " + c.port + " did not answer in time");
    }, ANSWER_MS);
    t.conns.set(c.id, c);
    s.queue.push(c);
  });
  sw.startMessages();

  if (!window.isSecureContext) return;
  function swUrl(coi) {
    return new URL("sw.js", location.href).href + "?coi=" + encodeURIComponent(new URL(coi, location.href).href);
  }
  var register = sw.register.bind(sw);
  sw.register = function (url, opts) {
    if (/coi-serviceworker\.js/.test(String(url))) url = swUrl(String(url));
    return register(url, opts);
  };
  var start = function () {
    var coi = document.querySelector('script[src*="coi-serviceworker"]');
    if (!coi) return;
    register(swUrl(coi.getAttribute("src")))["catch"](function (e) {
      console.warn("sw.js: not registered (" + (e && e.message ? e.message : e) + "); the Web apps cannot be opened");
    });
  };
  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", start);
  } else {
    start();
  }
})();
