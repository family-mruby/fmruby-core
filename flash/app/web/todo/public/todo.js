// The TODO page: every change is a request to the JSON API (config.ru maps
// it at /api). The URLs are relative (api/todos), so the page works under
// any path: rackup's http://localhost:9292/ or a page in the browser.
const api = "api/todos";
const $ = (id) => document.getElementById(id);

async function call(method, url, body) {
  const init = { method, headers: {} };
  if (body !== undefined) {
    init.headers["content-type"] = "application/json";
    init.body = JSON.stringify(body);
  }
  const t0 = performance.now();
  const r = await fetch(url, init);
  const text = await r.text();
  $("status").textContent = `${method} ${url} -> ${r.status} (${Math.round(performance.now() - t0)} ms)`;
  return text ? JSON.parse(text) : null;
}

async function refresh() {
  const list = await call("GET", api);
  $("list").replaceChildren(...list.map((t) => {
    const li = document.createElement("li");
    li.className = t.done ? "done" : "";
    const box = document.createElement("input");
    box.type = "checkbox";
    box.checked = t.done;
    box.onchange = async () => { await call("PATCH", `${api}/${t.id}`, { done: box.checked }); refresh(); };
    const span = document.createElement("span");
    span.textContent = t.title;
    const del = document.createElement("button");
    del.textContent = "Delete";
    del.onclick = async () => { await call("DELETE", `${api}/${t.id}`); refresh(); };
    li.append(box, span, del);
    return li;
  }));
}

$("add").onsubmit = async (ev) => {
  ev.preventDefault();
  await call("POST", api, { title: $("title").value });
  $("title").value = "";
  refresh();
};
refresh();
