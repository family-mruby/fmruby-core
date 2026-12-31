// export.mjs - one app as one HTML file that starts it, made of the machine's
// one-file form (edge/png/build.rb) without a build. No Node.js and no DOM in
// here: edge/html/make.mjs calls it, and a web page can.
//
//   bytes = exportApp(template, { start, files });
//
//   template  family_mruby.png as build.rb makes it, a Uint8Array
//   start     the program's path on the machine
//   files     [{ path, data }], with the program among them
//   title     the app's name, for people; else its app_screen_name, or the
//             program's name
//   desktop   true: also a full-screen app has the desktop behind it, which is
//             there when it ends; else it is alone on the machine
//
// An app with a window is always opened on the desktop, at its own size.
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

// A path on the machine: from the root, and nothing that leads elsewhere.
const isPath = (path) => /^(\/[^/\0]+)+$/.test(path) && !path.split('/').some((part) => part === '.' || part === '..');

function putApp(html, { start, files, title, desktop = false }) {
  if (!isPath(start) || !/^[\w./-]+$/.test(start) || start.length > PATH_MAX) throw new Error(`${start}: not a path of letters, digits, "_", "-" and ".", up to ${PATH_MAX}`);
  for (const { path } of files) if (!isPath(path)) throw new Error(`${path}: not a path on the machine`);
  if (!files.some((f) => f.path === start)) throw new Error(`${start} is not among the files`);
  let made = 0;
  for (const { path, data } of files) made = crc32(data, crc32(new TextEncoder().encode(path), made));
  const own = appSettings(files, start);
  title ||= own.title;
  const app = { title, start, desktop: Boolean(desktop) || !own.fullscreen, made, files: files.map(({ path, data }) => [path, base64(data)]) };
  if (html.split(NO_APP).length !== 2) throw new Error('the template has no place for an app');
  return html.replace(NO_APP, () => `const app=${literal(app)},tail=0;`)
             .replace(/<title>[^<]*<\/title>/, () => `<title>${markup(title)}</title>`);
}

export function exportApp(template, app) {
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
  // The page ends with the start of a comment, which the parts end.
  const text = `${putApp(page, app)} Family mruby: ${notice} `;
  const out = new Uint8Array(text.length + parts.length);
  for (let i = 0; i < text.length; i++) out[i] = text.charCodeAt(i);
  out.set(parts, text.length);
  return out;
}
