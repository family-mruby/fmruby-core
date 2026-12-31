// export.mjs - one app as one HTML file that starts it, made of the machine's
// one-file form (edge/png/build.rb) without a build. No Node.js and no DOM in
// here: edge/html/make.mjs calls it, and a web page can.
//
//   bytes = exportApp(template, { start, files });
//
//   template  family_mruby.png as build.rb makes it, a Uint8Array
//   start     the program's path on the machine
//   files     [{ path, data }], with the program among them
//   gems      the Ruby gems it uses, as findNeeds() gives them; they come to
//             /home/lib/ruby/gems, and the page does not save them
//   title     the app's name, for people; else its app_screen_name, or the
//             program's name
//   desktop   true: also a full-screen app has the desktop behind it, which is
//             there when it ends; else it is alone on the machine
//
// An app with a window is always opened on the desktop, at its own size.
//
//   machine = await machineContents(template);
//   needs = findNeeds({ start, files }, { machine, installed, extra });
//
// finds out from the app's code which gems those are, and what of the things it
// names is nowhere (at findNeeds). What belongs to an app is decided here too
// (at appFiles), for all who call this.
//
// Of the template come the page (the tEXt chunk with boot.html), which the app
// goes into, and the machine's parts (the fmRb chunk). The picture stays behind:
// the result is HTML from its first byte.

const NO_APP = 'const app=null,tail=16;';
const PATH_MAX = 80;                 // startup_app with its quotes has to fit CONF_VALUE_MAX (page_settings_wasm.c)

const TABLE = Uint32Array.from({ length: 256 }, (_, n) => {
  for (let k = 0; k < 8; k++) n = n & 1 ? (n >>> 1) ^ 0xEDB88320 : n >>> 1;
  return n;
});
function crc32(bytes, crc = 0) {
  crc = ~crc;
  for (const b of bytes) crc = TABLE[(crc ^ b) & 255] ^ (crc >>> 8);
  return ~crc >>> 0;
}

function base64(bytes) {
  let text = '';
  for (let i = 0; i < bytes.length; i += 0x6000) text += btoa(String.fromCharCode(...bytes.subarray(i, i + 0x6000)));
  return text;
}

// ASCII only, whatever the title is: the page is read as windows-1252, and
// nothing of it may look like markup.
const literal = (value) => JSON.stringify(value).replace(/[<>&\u007f-\uffff]/g, (c) => '\\u' + c.charCodeAt(0).toString(16).padStart(4, '0'));
const markup = (text) => Array.from(text, (c) => (/[\w .,-]/.test(c) ? c : `&#${c.codePointAt(0)};`)).join('');

// ---- which files are an app's ----

const APP = /([^/]+)\.app\.(?:rb|lua|py|bas)$/;
const folderOf = (path) => path.slice(0, path.lastIndexOf('/') + 1);

// The name of the app that a program is, or undefined: <name>.app.rb, .lua, .py, .bas.
export const appName = (path) => APP.exec(path)?.[1];

// Why there can be no HTML file for a program, or null.
export function whyNot(start) {
  if (start.endsWith('.app.wasm')) return 'a WebAssembly app does not run in the HTML file';
  if (!isPath(start) || !/^[\w./-]+$/.test(start) || start.length > PATH_MAX) return `not a path of letters, digits, "_", "-" and ".", up to ${PATH_MAX}`;
  return null;
}

// Of all `paths` those of the app with the program `start`, as `asend -a` takes
// them (FmrbAppPackage): the files beside it whose names begin with "<name>.",
// or with `whole` all there is in its folder but for hidden files.
export function appFiles(paths, start, whole) {
  const dir = folderOf(start), name = `${appName(start)}.`;
  return paths.filter((path) => {
    if (!path.startsWith(dir)) return false;
    const rest = path.slice(dir.length);
    return whole ? !/(^|\/)\./.test(rest) : rest.startsWith(name) && !rest.includes('/');
  });
}

// Whether a file may hold keys, by its name. Such a file is not to be given away
// with an app.
const KEYS = /(^|\/)((secrets?|tokens?|passwords?|credentials?|api_?keys?|wifi\w*)(\.(toml|txt|json|ya?ml|conf|ini))+|[^/]+\.(pem|key|p12|pfx))$/i;
export const mayHoldKeys = (path) => KEYS.test(path) || /\/\./.test(path);

// The app's settings as the machine reads them (components/fmrb_toml/
// fmrb_app_meta.c): those of <name>.app.toml, or, for a .rb without that file,
// those in the "#---fmrb" comment within its first 512 bytes.
const FENCE_BYTES = 512;

function settingsText(files, start) {
  const text = (data) => new TextDecoder().decode(data);
  const beside = files.find((f) => f.path === start.replace(/\.[^.]*$/, '.toml'));
  if (beside) return text(beside.data);
  if (!start.endsWith('.rb')) return '';
  const lines = text(files.find((f) => f.path === start).data.subarray(0, FENCE_BYTES)).split('\n').slice(0, -1);
  const from = lines.findIndex((l) => /^#---fmrb\s*$/.test(l) || !/^(#|\s*$)/.test(l));
  if (from < 0 || !lines[from].startsWith('#')) return '';
  const length = lines.slice(from + 1).findIndex((l) => /^#---\s*$/.test(l) || !l.startsWith('#'));
  if (length < 0 || !/^#---\s*$/.test(lines[from + 1 + length])) return '';
  return lines.slice(from + 1, from + 1 + length).map((l) => l.replace(/^# ?/, '')).join('\n');
}

// A string among the settings before the first [table], or null.
function setting(text, name) {
  for (const line of text.split('\n')) {
    if (/^\s*\[/.test(line)) break;
    const found = /^\s*([\w-]+)\s*=\s*(?:"((?:[^"\\]|\\.)*)"|'([^']*)')/.exec(line);
    if (found?.[1] !== name) continue;
    if (found[3] !== undefined) return found[3];
    try { return JSON.parse(`"${found[2]}"`); } catch { return found[2]; }
  }
  return null;
}

// { title, fullscreen } of the app whose program is at `start`.
export function appSettings(files, start) {
  const text = settingsText(files, start);
  const mode = setting(text, 'default_window_mode');
  // As the spawner has it (main/app/fmrb_app_spawner.c): BASIC has the whole
  // screen unless its settings say otherwise.
  const fullscreen = mode === 'fullscreen' || (start.endsWith('.bas') && !['window', 'fullwindow', 'background'].includes(mode));
  return { title: setting(text, 'app_screen_name') || start.replace(/^.*\//, '').replace(/\.app\.\w+$/, ''), fullscreen };
}

// The ids of the apps that it needs beside it (app_requires, as the App Store
// reads it): each is a folder of /app/usr.
export function appRequires(files, start) {
  const top = settingsText(files, start).split(/^\s*\[/m)[0];
  const [, list = ''] = /^\s*app_requires\s*=\s*\[([^\]]*)\]/m.exec(top) || [];
  return Array.from(list.matchAll(/"([\w-]+)"|'([\w-]+)'/g), (m) => m[1] ?? m[2]);
}

const GEMS = '/home/lib/ruby/gems';
const json = (data) => { try { return JSON.parse(new TextDecoder().decode(data)) || {}; } catch { return {}; } };

const LICENCE = /^(licen[sc]e|copying|bsdl|notice)[^/]*$/i;

// What the page tells of the app, and of the others that came with it, as their
// settings have it: [name, app_author, app_license, paths of licence files].
// All but the name may be empty; an app that says nothing of it is left out.
function appNotices(files, start) {
  const others = files.map((f) => f.path).filter((path) => path.endsWith('.app.toml')).map((path) => path.replace(/toml$/, 'rb'));
  const programs = [start, ...others.filter((path) => path !== start.replace(/\w+$/, 'rb'))];
  return programs.map((program) => {
    const text = settingsText(files, program), dir = folderOf(program);
    return [appSettings(files, program).title, setting(text, 'app_author') || '', setting(text, 'app_license') || '',
      files.map((f) => f.path).filter((path) => path.startsWith(dir) && LICENCE.test(path.slice(dir.length)))];
  }).filter(([, author, licence, texts]) => author || licence || texts.length);
}

// What the page has to know of a gem: [folder, name for people, licence files].
function gemNotice({ dir, files }) {
  const { licenses = [], license_files: named = [] } = json(files.find((f) => f.path === 'gem.json')?.data);
  const texts = files.map((f) => f.path).filter((path) => named.includes(path) || LICENCE.test(path));
  return [`${GEMS}/${dir}`, `${dir.replace(/-(?=[^-]*$)/, ' ')} (${[licenses].flat().join(', ') || '?'})`, texts];
}

// A path on the machine: from the root, and nothing that leads elsewhere.
const isPath = (path) => /^(\/[^/\0]+)+$/.test(path) && !path.split('/').some((part) => part === '.' || part === '..');

function putApp(html, { start, files: given, gems = [], title, desktop = false }) {
  const files = [...given, ...gems.flatMap(({ dir, files: own }) => own.map(({ path, data }) => ({ path: `${GEMS}/${dir}/${path}`, data })))];
  if (whyNot(start)) throw new Error(`${start}: ${whyNot(start)}`);
  for (const { path } of files) if (!isPath(path)) throw new Error(`${path}: not a path on the machine`);
  if (!files.some((f) => f.path === start)) throw new Error(`${start} is not among the files`);
  let made = 0;
  for (const { path, data } of files) made = crc32(data, crc32(new TextEncoder().encode(path), made));
  const own = appSettings(files, start);
  title ||= own.title;
  const app = { title, start, desktop: Boolean(desktop) || !own.fullscreen, made, license: setting(settingsText(given, start), 'app_license') || '', apps: appNotices(given, start), gems: gems.map(gemNotice), files: files.map(({ path, data }) => [path, base64(data)]) };
  if (html.split(NO_APP).length !== 2) throw new Error('the template has no place for an app');
  return html.replace(NO_APP, () => `const app=${literal(app)},tail=0;`)
             .replace(/<title>[^<]*<\/title>/, () => `<title>${markup(title)}</title>`);
}

const PARTS_FROM = '--><plaintext>'.length;

// The template's page, its notice, and the bytes of the machine's parts.
function readTemplate(template) {
  const view = new DataView(template.buffer, template.byteOffset, template.byteLength);
  const latin = (from, to) => { let s = ''; for (let i = from; i < to; i++) s += String.fromCharCode(template[i]); return s; };
  let page = null, notice = '', parts = null;
  for (let at = 8; at + 12 <= template.length;) {
    const body = at + 8, end = body + view.getUint32(at), type = latin(at + 4, body);
    if (type === 'tEXt' && latin(body, body + 8) === 'Comment\0') page = latin(body + 8, end);
    if (type === 'tEXt' && latin(body, body + 10) === 'Copyright\0') notice = latin(body + 10, end);
    if (type === 'fmRb') parts = template.subarray(body, end);
    at = end + 4;
  }
  if (!page || !parts || !page.trimEnd().endsWith('<!--')) throw new Error('the template is not the machine\'s PNG');
  return { page, notice, parts };
}

export function exportApp(template, app) {
  const { page, notice, parts } = readTemplate(template);
  // The page ends with the start of a comment, which the parts end.
  const text = `${putApp(page, app)} Family mruby: ${notice} `;
  const out = new Uint8Array(text.length + parts.length);
  for (let i = 0; i < text.length; i++) out[i] = text.charCodeAt(i);
  out.set(parts, text.length);
  return out;
}

// ---- what an app needs that is not in it ----

// What the template's machine has: { features, withGems, paths }.
//   features  names that `require` takes as they are, built into the machine
//   withGems  more of them, from when the first gem is loaded on
//   paths     its files and directories
export async function machineContents(template) {
  const { page, parts } = readTemplate(template);
  const index = JSON.parse(/const parts=(\[.*?\]),total=/.exec(page)?.[1] || '[]');
  const part = async (name) => {                                         // as boot.html reads it
    const found = index.find((p) => p[0] === name);
    if (!found) throw new Error(`the template has no ${name}: it is of an older kind (rake edge:png makes one)`);
    const from = PARTS_FROM + found[1], packed = parts.subarray(from, from + found[2]), bytes = new Uint8Array(packed.length);
    let size = 0;
    for (let i = 0; i < packed.length; i++) bytes[size++] = packed[i] === 61 ? packed[++i] - 64 : packed[i];
    return new Uint8Array(await new Response(new Blob([bytes.subarray(0, size)]).stream().pipeThrough(new DecompressionStream('deflate-raw'))).arrayBuffer());
  };
  const { features, withGems } = json(await part('features.json'));
  const pack = await part('flash.pack'), view = new DataView(pack.buffer), paths = new Set();
  for (let at = 8; at < pack.length;) {                                  // edge/tools/pack.rb
    const name = view.getUint32(at + 1, true), from = at + 9;
    paths.add(new TextDecoder().decode(pack.subarray(from, from + name)).replace(/^flash/, ''));
    at = from + name + view.getUint32(at + 5, true);
  }
  return { features: new Set(features), withGems: new Set(withGems), paths };
}

// Ruby code with its comments blank, line by line as it was.
function rubyCode(data) {
  let inComment = false, ended = false;
  return new TextDecoder().decode(data).split('\n').map((line) => {
    ended ||= /^__END__\s*$/.test(line);
    if (/^=begin\b/.test(line)) inComment = true;
    const blank = ended || inComment || /^\s*#/.test(line);
    if (/^=end\b/.test(line)) inComment = false;
    return blank ? '' : line;
  });
}

// [{ how, name, line, always }] of the `require`, `require_relative` and
// `autoload` with a plain string. always: it is not within anything, so that
// it is done whenever the file is loaded.
const BEFORE = '(?:^|[;{(|&=]|\\b(?:do|then|begin|else|rescue|and|or|if|unless)\\b)\\s*';
const REQUIRE = new RegExp(BEFORE + /(?:(require|require_relative)\b\s*\(?|(autoload)\b\s*\(?\s*:\w+\s*,)\s*(?:"([^"#]+)"|'([^']+)')/.source, 'g');
// A `require` of a name that is made while it runs.
const REQUIRE_ANY = new RegExp(BEFORE + /require\b\s*\(?\s*(?:[\w@$:(]|"[^"]*#\{)/.source);
const requiresOf = (code) => code.flatMap((text, i) => Array.from(text.matchAll(REQUIRE),
  (m) => ({ how: m[1] || m[2], name: m[3] ?? m[4], line: i + 1, always: m.index === 0 && text.startsWith('require') })));

const parent = (path) => path.replace(/\/[^/]*$/, '');
function join(dir, path) {
  const out = [];
  for (const part of (path.startsWith('/') ? path : `${dir}/${path}`).split('/')) {
    if (part === '..') out.pop(); else if (part && part !== '.') out.push(part);
  }
  return out.join('/');
}
const NAMES = (path) => (/\.m?rb$/.test(path) ? [path] : [`${path}.mrb`, `${path}.rb`]);

// The installed gems as the machine sees them (picoruby-fmrb-const): of each
// name the newest, in the order of the names.
function newestGems(installed) {
  const all = new Map();
  for (const { path, data } of installed) {
    const [, dir, rest] = /^([^/]+)\/(.+)$/.exec(path) || [];
    if (dir) all.set(dir, (all.get(dir) || new Map()).set(rest, data));
  }
  const newer = (a, b) => { for (let i = 0; i < Math.max(a.length, b.length); i++) if (a[i] !== b[i]) return (a[i] ?? -1) > (b[i] ?? -1); return false; };
  const best = new Map();
  for (const [dir, files] of all) {
    const at = dir.lastIndexOf('-'), name = dir.slice(0, at), version = dir.slice(at + 1).split('.').map((n) => parseInt(n, 10) || 0);
    if (at < 1 || !files.has('gem.json')) continue;
    if (!best.has(name) || newer(version, best.get(name).version)) best.set(name, { name, dir, version, files, about: json(files.get('gem.json')) });
  }
  return [...best.values()].sort((a, b) => (a.name < b.name ? -1 : 1));
}

// What of a gem's folder the machine can use: no sets of .mrb as the store has
// them, and no .mrb made for another place than this one.
const useful = ({ files, about }) => [...files].filter(([path]) => !path.startsWith('mrb/') && (!path.endsWith('.mrb') || about.mrb_root === GEMS)).map(([path, data]) => ({ path, data }));

// The files of the app that its program loads, and what those load, by the names
// in their code. A folder may hold tools for the PC that nothing loads.
function loadedFrom(start, ruby) {
  const loaded = new Set(ruby.has(start) ? [start] : ruby.keys());
  for (const path of loaded) {                                           // which grows
    for (const { how, name } of ruby.get(path)) {
      const ends = NAMES(how === 'require_relative' ? '/' + join(parent(path), name) : '/' + join('', name));
      for (const other of ruby.keys()) if (ends.some((end) => (how === 'require_relative' ? other === end : other.endsWith(end)))) loaded.add(other);
    }
  }
  return loaded;
}

// findNeeds(app, { machine, installed, extra }) -> what the app needs besides
// its own files.
//
//   app        { start, files }, as for exportApp()
//   machine    machineContents()
//   installed  the gems there are to take from, [{ path, data }], the paths as
//              they are in the machine's folder of gems: "tilt-2.10.0/lib/tilt.rb"
//   extra      names of gems to take in any case
//
//   gems       [{ dir, files }] for exportApp()
//   missing    [{ name, from, lazy }] what is required and is nowhere. lazy: in
//              a gem, and not whenever that is loaded, or in a file of the app
//              that nothing seems to load, so it may do without.
//              at: the path, where a require_relative of the app says it
//   native     [{ name, from }] gems with a C library: not for this machine, and
//              not among `gems`
//   paths      [{ name, from }] files that the app's strings seem to name, and
//              that are neither in the app nor on the machine
//
// `from` is where that was read. The code is read, not run: a name that is put
// together while it runs is not seen, and one of `paths` may be a file that the
// app makes itself.
export function findNeeds({ start, files }, { machine, installed = [], extra = [] }) {
  const gems = newestGems(installed), used = new Map(), read = new Map();
  const missing = new Map(), native = new Map();
  const own = new Set(files.map((f) => f.path));
  const there = (path) => own.has(path) || machine.paths.has(path);
  const note = (map, name, from, lazy = false, more = {}) => { if (!map.has(name) || (map.get(name).lazy && !lazy)) map.set(name, { name, from, lazy, ...more }); };

  function take(gem, from) {
    if (used.has(gem.name) || native.has(gem.name)) return;
    if ([...gem.files.keys()].some((path) => /^native\/[^/]+\.fnl$/.test(path))) { note(native, gem.name, from); return; }
    used.set(gem.name, gem);
    for (const name of [gem.about.needs || []].flat()) takeNamed(name, `${gem.dir}/gem.json`, true);
  }
  // By its name, with nothing said about its files: from the one it begins with.
  function takeNamed(name, from, lazy) {
    const gem = gems.find((g) => g.name === name);
    if (!gem) { note(missing, name, from); return; }
    take(gem, from);
    for (const main of [name, name.replaceAll('-', '/')]) if (gem.files.has(`lib/${main}.rb`)) follow(gem, `lib/${main}.rb`, lazy);
  }
  // The requires of a file of a gem, and of what those lead to. lazy: the file
  // itself may never be loaded.
  function follow(gem, path, lazy) {
    const at = `${gem.dir}/${path}`;
    if (!used.has(gem.name) || read.get(at) === false || (lazy && read.has(at)) || !path.endsWith('.rb')) return;
    read.set(at, lazy);
    const code = rubyCode(gem.files.get(path));
    for (const { how, name, line, always } of requiresOf(code)) {
      if (how === 'require_relative') {
        const found = NAMES(join(parent(path), name)).filter((n) => gem.files.has(n));
        if (found.length) follow(gem, found.at(-1), lazy || !always); else note(missing, name, `${at}:${line}`, lazy || !always);
      } else need(name, `${at}:${line}`, lazy || !always);
    }
    // Tilt and Mustermann load the file for a kind of template or pattern so:
    // it can be any file of the gem.
    if (code.some((text) => REQUIRE_ANY.test(text))) for (const other of gem.files.keys()) if (other.startsWith('lib/')) follow(gem, other, true);
  }
  function need(name, from, lazy) {
    if (machine.features.has(name) || (used.size && machine.withGems.has(name))) return;
    if (/^\.?\.?\//.test(name)) {                                        // from the root, or the working directory, which is not known
      const at = NAMES('/' + join('', name));
      if (!at.some((n) => (name.startsWith('/') ? there(n) : [...own].some((path) => path.endsWith(n))))) note(missing, name, from, lazy);
      return;
    }
    if (NAMES(`/lib/${name}`).some((n) => machine.paths.has(n))) return;
    for (const gem of gems) {
      const found = NAMES(`lib/${name}`).filter((n) => gem.files.has(n));
      if (!found.length) continue;
      take(gem, from);
      follow(gem, found.at(-1), lazy);
      return;
    }
    // The app may have put a folder of its own on the load path.
    if (![...own].some((path) => NAMES(`/${name}`).some((n) => path.endsWith(n)))) note(missing, name, from, lazy);
  }

  for (const name of extra) takeNamed(name, 'GEM', false);
  const ruby = new Map(files.filter((f) => f.path.endsWith('.rb')).map(({ path, data }) => [path, requiresOf(rubyCode(data))]));
  const loaded = loadedFrom(start, ruby);
  for (const [path, requires] of ruby) {
    for (const { how, name, line } of requires) {
      const from = `${path}:${line}`, lazy = !loaded.has(path);
      if (how !== 'require_relative') need(name, from, lazy);
      else {
        const at = '/' + join(parent(path), name);
        if (!NAMES(at).some(there)) note(missing, name, from, lazy, { at });
      }
    }
  }
  const values = (map) => [...map.values()];
  const taken = values(used).map((gem) => ({ dir: gem.dir, files: useful(gem) }));
  return { gems: taken, missing: values(missing),
    native: values(native).map(({ name, from }) => ({ name, from })), paths: namedPaths(files, [...machine.paths, ...own, ...taken.flatMap(({ dir, files: of }) => of.map(({ path }) => `${GEMS}/${dir}/${path}`))]) };
}

// The needs in the groups that people are told of them in. What `missing` and
// `native` say is so; lazy, paths and home are guesses, and /home is where apps
// keep what they make themselves.
export function needGroups({ missing, native, paths }) {
  const mine = ({ name }) => /^\/home(\/|$)/.test(name);
  return { missing: missing.filter((m) => !m.lazy), native, lazy: missing.filter((m) => m.lazy), paths: paths.filter((p) => !mine(p)), home: paths.filter(mine) };
}

// Of `paths`, files that are on the machine, those that such a need may mean:
// the file, all in a folder of that name, or, where the need does not say from
// the root, whatever ends so.
export function filesFor({ name, at }, paths) {
  const tail = name.replace(/^.*#\{[^}]*\}/, ''), path = at || '/' + join('', tail);
  if (path === '/') return [];
  const files = [path, ...NAMES(path)];
  if (!at && !(tail === name && name.startsWith('/'))) return paths.filter((p) => files.some((f) => p.endsWith(f)));
  const found = paths.filter((p) => files.includes(p));
  return found.length ? found : paths.filter((p) => p.startsWith(`${path}/`));
}

// Strings of the app's programs that look like the path of a file: from the
// root, or with the ending of a picture, a sound or data. Of one with something
// put into it ("#{dir}/a.png") the end is looked for. /tmp is empty when the machine starts, so
// what is named there the app makes itself.
const PROGRAM = /\.(rb|lua|py|bas)$/;
const STRING = /"((?:[^"\\]|\\.)*)"|'((?:[^'\\]|\\.)*)'/g;
const DATA = /[^/]\.(png|bmp|jpe?g|gif|raw|rgb|b332|wav|mp3|ogg|midi?|smf|nsf|mml|txt|csv|tsv|json|toml|ya?ml|dat|bin|map|obj|stl|html)$/i;

function namedPaths(files, all) {
  const known = new Set(all.flatMap((path) => { const up = []; for (let p = path; p; p = parent(p)) up.push(p); return up; }));
  const roots = new Set(['home', 'mnt', 'tmp', ...[...known].map((path) => path.split('/')[1])]);
  const found = new Map();
  for (const { path, data } of files.filter((f) => PROGRAM.test(f.path))) {
    rubyCode(data).forEach((text, i) => {
      for (const m of text.matchAll(STRING)) {
        const whole = m[1] ?? m[2], name = whole.replace(/^.*#\{[^}]*\}/, '');
        if (!/^[\w./-]+$/.test(name) || /\/\.|^\.\w/.test(name) || found.has(whole)) continue;
        const fromRoot = name === whole && name.startsWith('/');
        if (fromRoot ? !DATA.test(name) && !roots.has(name.split('/')[1]) : !DATA.test(name) || (name !== whole && !name.startsWith('/'))) continue;
        const at = '/' + join('', name);
        if (at === '/' || at.startsWith('/tmp/') || (fromRoot ? [at, ...NAMES(at)].some((p) => known.has(p)) : all.some((p) => p.endsWith(at)))) continue;
        found.set(whole, { name: whole, from: `${path}:${i + 1}` });
      }
    });
  }
  // Not a folder of which a file is there as well.
  const list = [...found.values()];
  return list.filter(({ name }) => !list.some((other) => other.name.startsWith(`${name}/`)));
}
