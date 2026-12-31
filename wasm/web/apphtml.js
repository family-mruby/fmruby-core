// "App as HTML" in the page's "Your files" (doc/html_export): an app of this
// machine's /app/usr as one HTML file that starts it. The file is put
// together here, in the page, and handed over as a download.
//
// The work is edge/html/export.mjs's, which rake edge:html uses too: which
// files are an app's, what else it needs, and the file itself. Here are the
// machine's files (M.FS, main.js) and what is shown. Neither that module nor
// the template (family_mruby.png, 5.5 MB) is fetched before the button is
// pressed.
//
// What goes in is what the list shows and has ticked, and the gems. Of /home
// nothing does but the gems: that is where a person's own files are. A file
// that may hold keys is not offered either (mayHoldKeys).
(function () {
  const $ = (id) => document.getElementById('app-html' + (id ? '-' + id : ''));
  const button = $('btn'), stateLine = $('state'), appSelect = $('app'), moreSelect = $('more');
  const FLASH = '/flash';   // the page's own prefix, as in main.js
  const APPS = '/app/usr', GEMS = '/home/lib/ruby/gems';

  let code = null;          // export.mjs
  let template = null;      // the bytes of family_mruby.png
  let machine = null;       // what the machine in it has
  let loading = false;
  let sizes = new Map();    // the files of /app/usr: path -> size
  let gemFiles = [];        // the installed gems, as findNeeds() takes them
  let more = new Set();     // what was added: files, folders ("/app/usr/x/"), gems ("gem:tilt")
  let without = new Set();  // files that were unticked
  let shown = '';           // what the lists were made from

  const el = (tag, text, props) => Object.assign(document.createElement(tag), text === undefined ? {} : { textContent: text }, props);
  const count = (n) => n + (n === 1 ? ' file' : ' files');
  const say = (text, bad) => { stateLine.textContent = text; stateLine.className = bad ? 'bad' : ''; };
  const read = (path) => M.FS.readFile(FLASH + path);

  function walk(dir, found) {
    let names;
    try { names = M.FS.readdir(FLASH + dir); } catch (e) { return found; }
    for (const name of names) {
      if (name === '.' || name === '..') continue;
      try {
        const st = M.FS.stat(FLASH + dir + '/' + name);
        if (M.FS.isDir(st.mode)) walk(dir + '/' + name, found);
        else if (M.FS.isFile(st.mode)) found.set(dir + '/' + name, st.size);
      } catch (e) { /* gone since */ }
    }
    return found;
  }

  async function fetchTemplate(url) {
    const res = await fetch(url);
    if (!res.ok) {
      throw new Error('HTTP ' + res.status +
                      (window.FMRB_WASM_BASE && res.status === 404 ? ' (rake edge:png makes it)' : ''));
    }
    const total = Number(res.headers.get('content-length')), parts = [];
    let size = 0;
    for (const reader = res.body.getReader(); ;) {
      const { done, value } = await reader.read();
      if (done) break;
      parts.push(value);
      size += value.length;
      say('Loading the machine for the file: ' + humanSize(size) + (total ? ' of ' + humanSize(total) : ''));
    }
    return new Uint8Array(await new Blob(parts).arrayBuffer());
  }

  async function load() {
    const from = window.FMRB_APP_HTML;
    const at = (url) => new URL(url, document.baseURI).href;
    code = code || await import(at(from.code));
    if (machine) return;
    try {
      const bytes = await fetchTemplate(at(from.template));
      machine = await code.machineContents(bytes);
      template = bytes;
    } catch (e) {
      throw new Error('family_mruby.png: ' + e.message);
    }
  }

  // ---- what is on the machine, and what of it goes in ----

  function scan() {
    sizes = walk(APPS, new Map());
    gemFiles = [...walk(GEMS, new Map()).keys()].map((path) => ({ path: path.slice(GEMS.length + 1), data: read(path) }));
    // Not in /home/lib: that is where the libraries are.
    $('home').hidden = ![...walk('/home', new Map()).keys()].some((p) => code.appName(p) && !p.startsWith('/home/lib/'));
  }

  // The app at `start` as it is now: its files, those unticked and left out, and
  // its needs.
  function gather(start) {
    const paths = [...sizes.keys()].sort();
    // An app in a folder is that folder; one in /app/usr itself, the files of its name.
    const own = new Set(code.appFiles(paths, start, /^\/app\/usr\/[^/]+\//.test(start)));
    // The apps that it says it needs, with their folders.
    const lacking = [], asked = new Set();
    const askFor = (program) => {
      const settings = program.replace(/\.[^.]*$/, '.toml');
      if (asked.has(program) || !sizes.has(settings)) return;
      asked.add(program);
      for (const id of code.appRequires([{ path: settings, data: read(settings) }], program)) {
        const other = APPS + '/' + id + '/', its = paths.filter((p) => p.startsWith(other) && !/\/\./.test(p));
        if (!its.length) lacking.push({ name: id, from: settings });
        for (const p of its) own.add(p);
        askFor(other + id + '.app.rb');
      }
    };
    askFor(start);
    const chosen = paths.filter((p) => own.has(p) || more.has(p) || [...more].some((m) => m.endsWith('/') && p.startsWith(m)));
    const listed = chosen.filter((p) => p === start || !code.mayHoldKeys(p));
    const files = listed.filter((p) => p === start || !without.has(p)).map((path) => ({ path, data: read(path) }));
    const extra = [...more].filter((m) => m.startsWith('gem:')).map((m) => m.slice(4));
    const needs = code.findNeeds({ start, files }, { machine, installed: gemFiles, extra });
    return { start, files, listed, needs, lacking, leftOut: chosen.filter((p) => !listed.includes(p)), settings: code.appSettings(files, start) };
  }
  const keyOf = ({ start, files, needs, lacking }) => JSON.stringify([start, files.map((f) => f.path), lacking, needs.gems.map((g) => g.dir), needs.missing, needs.native, needs.paths]);

  // ---- what is shown ----

  function add(what) {
    for (const w of what) {
      more.add(w);
      for (const p of [...without]) if (p === w || (w.endsWith('/') && p.startsWith(w))) without.delete(p);
    }
    show();
  }

  function showApps() {
    const keep = appSelect.value;
    const programs = [...sizes.keys()].filter((p) => (code.appName(p) || p.endsWith('.app.wasm')) && !/\/\./.test(p)).sort();
    appSelect.replaceChildren(...programs.map((path) => {
      const beside = path.replace(/\.[^.]*$/, '.toml');
      const { title } = code.appSettings([path, beside].filter((p) => sizes.has(p)).map((p) => ({ path: p, data: read(p) })), path);
      const no = code.whyNot(path);
      return el('option', title + ' - ' + path + (no ? ' (' + no + ')' : ''), { value: path, disabled: Boolean(no) });
    }));
    const usable = [...appSelect.options].filter((o) => !o.disabled);
    const now = usable.find((o) => o.value === keep) || usable[0];
    appSelect.value = now ? now.value : '';
    if (appSelect.value !== keep) choose();
    return Boolean(now);
  }

  function choose() {
    more = new Set();
    without = new Set();
    $('desktop').checked = false;
  }

  function showFiles({ start, files, listed, needs, leftOut }) {
    const inside = new Set(files.map((f) => f.path));
    const row = (text, checked, change) => {
      const li = el('li'), label = el('label'), box = el('input', undefined, { type: 'checkbox', checked, disabled: !change });
      if (change) box.addEventListener('change', () => { change(box.checked); show(); });
      label.append(box, el('span', text));
      li.append(label);
      return li;
    };
    const gemRow = ({ dir, files: own }) => {
      const name = 'gem:' + dir.slice(0, dir.lastIndexOf('-'));
      return row('gem ' + dir + ' (' + count(own.length) + ', ' + humanSize(own.reduce((sum, f) => sum + f.data.length, 0)) + ')', true,
                 more.has(name) ? () => more.delete(name) : null);
    };
    $('files').replaceChildren(
      ...listed.map((path) => row(path + ' (' + humanSize(sizes.get(path)) + ')', inside.has(path),
                                  path === start ? null : (on) => (on ? without.delete(path) : without.add(path)))),
      ...needs.gems.map(gemRow),
      ...leftOut.map((path) => el('li', 'left out, may hold keys: ' + path, { className: 'out' })));
  }

  // What else can be added: the other apps, and the gems.
  function showMore({ listed, needs }) {
    const have = new Set(listed), paths = [...sizes.keys()].filter((p) => !have.has(p) && !code.mayHoldKeys(p)).sort();
    const others = new Map();                            // a folder and how many files are in it, or a file
    for (const p of paths) {
      const [dir] = /^\/app\/usr\/[^/]+\//.exec(p) || [p];
      others.set(dir, dir === p ? 0 : (others.get(dir) || 0) + 1);
    }
    const group = (label, values, text) => {
      const g = el('optgroup', undefined, { label });
      g.append(...values.map((value) => el('option', text(value), { value })));
      return values.length ? [g] : [];
    };
    const gems = [...new Set(gemFiles.map((f) => f.path.split('/')[0]))].filter((dir) => /^[^.].*-/.test(dir) && !needs.gems.some((g) => g.dir === dir))
      .map((dir) => 'gem:' + dir.slice(0, dir.lastIndexOf('-')));
    moreSelect.replaceChildren(
      ...group('In /app/usr', [...others.keys()], (p) => p + ' (' + (others.get(p) ? count(others.get(p)) : humanSize(sizes.get(p))) + ')'),
      ...group('Gems', [...new Set(gems)].sort(), (g) => g.slice(4)));
    moreSelect.disabled = $('add').disabled = !moreSelect.options.length;
  }

  function showNeeds({ listed, needs, lacking }) {
    const groups = code.needGroups(needs), have = new Set(listed);
    const there = [...sizes.keys()].filter((p) => !have.has(p)).sort();
    const item = ({ need, found }) => {
      const li = el('li', need.name + ' ');
      li.append(el('span', need.from, { className: 'from' }));
      const offered = found.filter((p) => !code.mayHoldKeys(p)), folder = need.name.replace(/\/+$/, '') + '/';
      if (!found.length) return li;
      if (!offered.length) {
        li.append(' on this machine, may hold keys: not offered');
      } else if (offered.length > 1 && offered.every((p) => p.startsWith(folder))) {
        const b = el('button', 'Add ' + count(offered.length), { type: 'button' });
        b.addEventListener('click', () => add([folder]));
        li.append(' ', b);
      } else {
        for (const path of offered.slice(0, 5)) {
          const b = el('button', 'Add ' + path, { type: 'button' });
          b.addEventListener('click', () => add([path]));
          li.append(' ', b);
        }
      }
      return li;
    };
    const block = (title, list, sure) => {
      if (!list.length) return [];
      const box = el('div', undefined, { className: sure ? 'sure' : 'guess' }), ul = el('ul');
      // First what is on this machine.
      const all = list.map((need) => ({ need, found: code.filesFor(need, there) }));
      ul.append(...all.filter((n) => n.found.length).map(item), ...all.filter((n) => !n.found.length).map(item));
      box.append(el('p', title), ul);
      return [box];
    };
    const lazy = [];
    if (groups.lazy.length) {                            // tilt alone names some 40: folded
      const box = el('details', undefined, { className: 'guess' });
      box.append(el('summary', groups.lazy.length + ' more required by code that the app may never use'), el('p', groups.lazy.map((m) => m.name).join(', ')));
      lazy.push(box);
    }
    const guesses = [
      ...block('Names in it that look like files it does not have:', groups.paths),
      ...block('Files in /home that it names. They are not put in; the app may make them itself, and a file that it reads belongs in the app\'s folder:', groups.home), ...lazy];
    $('needs').replaceChildren(
      ...block('Missing: other apps that this one needs. They are in the App Store.', lacking, true),
      ...block('Missing: the app requires these, and they are not in the file. A gem is installed with "gem install" in the Shell.', groups.missing, true),
      ...block('Missing: gems with a C library, which do not work in the HTML file.', groups.native, true),
      ...(guesses.length ? [el('p', 'Perhaps missing (found by reading the code, which can be wrong)', { className: 'head' })] : []), ...guesses);
  }

  function show() {
    const got = gather(appSelect.value);
    showFiles(got);
    showMore(got);
    showNeeds(got);
    $('desktop-row').hidden = !got.settings.fullscreen;
    shown = keyOf(got);
    say('');
  }

  // ---- the buttons ----

  function refresh() {
    try {
      scan();
      const any = showApps();
      $('form').hidden = !any;
      if (any) show(); else say('There is no app in /app/usr (<name>.app.rb, .lua, .py, .bas) that can go into an HTML file.');
    } catch (e) {
      say('The files could not be read: ' + e.message, true);
      console.warn('fmrb: app as HTML:', e);
    }
  }

  async function open() {
    if (loading) return;
    if (machine && !$('').hidden) { $('').hidden = true; button.setAttribute('aria-expanded', 'false'); return; }
    loading = true;
    $('').hidden = false;
    button.setAttribute('aria-expanded', 'true');
    if (!window.FMRB_APP_HTML.template) {
      say('Not available: this page was published without family_mruby.png.', true);
      loading = false;
      return;
    }
    try {
      if (!machine) say('Loading the machine for the file...');
      await load();
      refresh();
    } catch (e) {
      say('Not loaded: ' + e.message + '. Press the button again to retry.', true);
      console.warn('fmrb: app as HTML:', e);
    } finally {
      loading = false;
    }
  }

  function make() {
    try {
      scan();
      const { start, files, needs, lacking, settings } = sizes.has(appSelect.value) ? gather(appSelect.value) : {};
      if (!start || keyOf({ start, files, needs, lacking }) !== shown) {
        refresh();
        say('The files have changed. The list is new; press Download again.', true);
        return;
      }
      const bytes = code.exportApp(template, { start, files, gems: needs.gems, desktop: settings.fullscreen && $('desktop').checked });
      const a = el('a', undefined, { href: URL.createObjectURL(new Blob([bytes], { type: 'text/html' })), download: code.appName(start) + '.html' });
      document.body.appendChild(a);
      a.click();
      a.remove();
      setTimeout(() => URL.revokeObjectURL(a.href), 10000);
      say('Wrote ' + a.download + ' (' + humanSize(bytes.length) + ').');
    } catch (e) {
      say('The file could not be made: ' + e.message, true);
      console.warn('fmrb: app as HTML:', e);
    }
  }

  button.addEventListener('click', open);
  $('again').addEventListener('click', refresh);
  appSelect.addEventListener('change', () => { choose(); show(); });
  $('add').addEventListener('click', () => { if (moreSelect.value) add([moreSelect.value]); });
  $('make').addEventListener('click', make);
})();
