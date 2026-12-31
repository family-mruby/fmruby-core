// export_test.mjs - tests of export.mjs without a browser: rake edge:html_test
//
// The template here is a small PNG of the same chunks as build.rb makes, with
// the real boot.html. What a browser would find is read back from the result.

import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import zlib from 'node:zlib';
import { appFiles, appName, appRequires, appSettings, exportApp, filesFor, findNeeds, machineContents, mayHoldKeys, needGroups, whyNot } from './export.mjs';

const latin = (bytes) => Buffer.from(bytes).toString('latin1');
const bytes = (text) => new Uint8Array(Buffer.from(text));
const NOTICE = 'GPL-3.0; the source is at 0123';
// Every byte but CR, which build.rb leaves none of, and what could end something.
const PARTS = Buffer.concat([Buffer.from('</script></plaintext><!--'), Buffer.from(Uint8Array.from({ length: 256 }, (_, i) => i).filter((b) => b !== 13))]);

function template(page = fs.readFileSync(new URL('../png/boot.html', import.meta.url), 'latin1'), index = [], parts = PARTS) {
  const chunk = (type, data) => {
    const body = Buffer.concat([Buffer.from(type), Buffer.from(data, 'latin1')]), ends = Buffer.alloc(8);
    ends.writeUInt32BE(body.length - 4, 0);
    ends.writeUInt32BE(zlib.crc32(body), 4);
    return Buffer.concat([ends.subarray(0, 4), body, ends.subarray(4)]);
  };
  const html = page.replace('__PARTS__', JSON.stringify(index)).replace('__TOTAL__', String(parts.length));
  return new Uint8Array(Buffer.concat([Buffer.from('\x89PNG\r\n\x1a\n', 'latin1'), chunk('IHDR', '\0'.repeat(13)), chunk('tEXt', 'Comment\0' + html),
    chunk('IDAT', 'picture'), chunk('tEXt', 'Copyright\0' + NOTICE), chunk('fmRb', '--><plaintext>' + latin(parts)), chunk('IEND', '')]));
}

// What the page gets: its <title>, the app, and the parts as they are at the end.
function read(out) {
  const html = latin(out);
  const script = html.slice(html.indexOf('<script type=module>') + 20, html.indexOf('</script>'));
  const line = script.split('\n').filter((l) => l.startsWith('const app='));
  assert.equal(line.length, 1);
  const { app, tail } = new Function(`${line[0]}\nreturn { app, tail };`)();
  return { html, line: line[0], app, tail, title: /<title>([^<]*)<\/title>/.exec(html)[1] };
}

const START = '/app/usr/probe/probe.app.rb';
const program = { path: START, data: bytes('puts 1\n') };
const make = (more = {}) => exportApp(template(), { start: START, files: [program], ...more });

test('the result is HTML from its first byte, with the parts at its end', () => {
  const out = make(), { html, tail } = read(out);
  assert.ok(html.startsWith('<!doctype html>'));
  assert.equal(tail, 0);
  assert.deepEqual(Buffer.from(out.subarray(out.length - PARTS.length)), PARTS);
  // One comment from the page to the parts, with the notice in it.
  const from = html.indexOf('</script>') + 9;
  assert.match(html.slice(from, html.length - PARTS.length), /^<!--\n Family mruby: GPL-3\.0; the source is at 0123 --><plaintext>$/);
  assert.ok(!html.includes('\r'));
});

test('a title is text, whatever is in it', () => {
  const title = '</title><script>alert("1")</script> \' & $& $1 --> \u8ff7\u8def \u{1f600}\u2028\r\n\\';
  const { app, html, line, title: shown } = read(make({ title }));
  assert.equal(app.title, title);
  assert.ok(!/[<>&\r\u007f-\uffff]/.test(line));
  assert.equal(html.split('<script').length, 2);
  assert.equal(shown.replace(/&#(\d+);/g, (_, n) => String.fromCodePoint(n)), title);
  assert.ok(!/["'<>]/.test(shown));
});

test('the author and the license of an app come from its settings, and may be missing', () => {
  const other = [{ path: '/app/usr/engine/engine.app.toml', data: bytes('app_author = "B"\n') }, { path: '/app/usr/engine/LICENSE', data: bytes('free') }, { path: '/app/usr/engine/engine.app.lua', data: bytes('') }];
  const toml = (text) => ({ path: '/app/usr/probe/probe.app.toml', data: bytes(text) });
  const told = (...files) => { const { app } = read(make({ files: [program, ...files] })); return [app.license, app.apps]; };
  assert.deepEqual(told(), ['', []]);
  assert.deepEqual(told(toml('app_screen_name = "P"\n')), ['', []]);
  assert.deepEqual(told(toml('app_screen_name = "P"\napp_author = "A"\napp_license = "MIT"\n'), ...other),
    ['MIT', [['P', 'A', 'MIT', []], ['engine', 'B', '', ['/app/usr/engine/LICENSE']]]]);
});

test('the files come as they are, whatever is in them', () => {
  const files = [program,
    { path: '/app/usr/probe/end.txt', data: bytes('--> </script> <!-- </plaintext>') },
    { path: '/app/usr/probe/data/\u7d75 1.bin', data: Uint8Array.from({ length: 70000 }, (_, i) => (i * 7) & 255) },
    { path: '/app/usr/probe/empty', data: new Uint8Array(0) }];
  const { app, html } = read(make({ files }));
  assert.deepEqual(app.files.map(([path, data]) => [path, Buffer.from(data, 'base64')]), files.map((f) => [f.path, Buffer.from(f.data)]));
  assert.equal(html.indexOf('-->'), html.indexOf('--><plaintext>'));
});

test('another content or another name is another version of the app', () => {
  const made = (files) => read(make({ files })).app.made;
  const first = made([program]);
  assert.equal(made([{ ...program }]), first);
  assert.notEqual(made([{ ...program, data: bytes('puts 2\n') }]), first);
  assert.notEqual(made([program, { path: '/home/a', data: bytes('') }]), made([program, { path: '/home/b', data: bytes('') }]));
});

test('paths that are none on the machine are refused', () => {
  for (const start of ['probe.app.rb', '/', '/app/../etc/x.app.rb', '/app//x.app.rb', '/app/x y.app.rb', '/app/"x".app.rb', '/app/\u7d75.app.rb', `/app/${'x'.repeat(80)}.app.rb`]) {
    assert.throws(() => make({ start, files: [{ ...program, path: start }] }), /not a path/, start);
  }
  for (const path of ['data.txt', '/app/usr/../../etc/system_conf.toml', '/app/./x', '/app/x/', '/app//x', '/a\0b', '']) {
    assert.throws(() => make({ files: [program, { path, data: bytes('') }] }), /not a path/, path);
  }
  assert.throws(() => make({ files: [] }), /not among the files/);
});

test('another file is not taken for the template', () => {
  const app = { start: START, files: [program] };
  assert.throws(() => exportApp(template('<!doctype html><!--'), app), /no place for an app/);
  assert.throws(() => exportApp(bytes('<!doctype html>' + ' '.repeat(100)), app), /not the machine's PNG/);
});

test('the settings are read as the machine reads them', () => {
  const settings = (code, toml, start = START) => {
    const files = [{ path: start, data: bytes(code) }];
    if (toml !== undefined) files.push({ path: start.replace(/\w+$/, 'toml'), data: bytes(toml) });
    return appSettings(files, start);
  };
  const full = 'default_window_mode = "fullscreen"', fence = `#---fmrb\n# app_screen_name = "Fence"\n# ${full}\n#---\nputs 1\n`;
  const window = { title: 'probe', fullscreen: false }, screen = { title: 'probe', fullscreen: true };
  assert.deepEqual(settings('puts 1\n'), window);
  assert.deepEqual(settings('puts 1\n', `# ${full}\napp_screen_name = "A \\"b\\" \u3042"  # c\n`), { title: 'A "b" \u3042', fullscreen: false });
  assert.deepEqual(settings('puts 1\n', `app_screen_name_ja = "\u3042"\r\n${full}   # c\r\n`), screen);
  assert.deepEqual(settings('puts 1\n', "default_window_mode='fullscreen'"), screen);
  assert.deepEqual(settings('puts 1\n', `[other]\n${full}\n`), window);
  // The comment: of a .rb, before its first line of code, closed, within 512 bytes.
  assert.deepEqual(settings(`# a\n\n${fence}`), { title: 'Fence', fullscreen: true });
  assert.deepEqual(settings(`puts 1\n${fence}`), window);
  assert.deepEqual(settings(fence.replace('#---\n', '\n')), window);
  assert.deepEqual(settings(`#${'x'.repeat(480)}\n${fence}`), window);
  assert.deepEqual(settings(fence, undefined, '/app/usr/probe/probe.app.lua'), window);
  // With an .app.toml the comment is not read, not even for what that leaves out.
  assert.deepEqual(settings(fence, 'default_window_width = 200\n'), window);
  // BASIC has the whole screen unless it asks for something else.
  const basic = '/app/usr/probe/probe.app.bas';
  assert.deepEqual(settings('10 PRINT', undefined, basic), screen);
  assert.deepEqual(settings('10 PRINT', 'default_window_mode = "window"\n', basic), window);
});

test('only a full-screen app is alone, and only without the desktop asked for', () => {
  const on = (mode, desktop) => read(make({ desktop, files: [program, { path: '/app/usr/probe/probe.app.toml', data: bytes(`default_window_mode = "${mode}"\n`) }] })).app.desktop;
  assert.deepEqual([on('fullscreen'), on('fullscreen', true), on('window'), on('window', true)], [false, true, true, true]);
});

test('the files of an app are those of its name, or its whole folder', () => {
  const paths = ['/home/a.app.rb', '/home/a.app.toml', '/home/a.png', '/home/ab.png', '/home/a.d/x', '/home/key.txt', '/app/usr/a/a.app.rb', '/app/usr/a/data/m.txt', '/app/usr/a/.git/x', '/app/usr/a/data/.x', '/app/usr/ab/x'];
  assert.deepEqual(appFiles(paths, '/home/a.app.rb', false), ['/home/a.app.rb', '/home/a.app.toml', '/home/a.png']);
  assert.deepEqual(appFiles(paths, '/app/usr/a/a.app.rb', true), ['/app/usr/a/a.app.rb', '/app/usr/a/data/m.txt']);
  assert.deepEqual(appFiles(['a.app.rb', 'b/c.png', '.x'], 'a.app.rb', true), ['a.app.rb', 'b/c.png']);
  assert.deepEqual(['/home/a.b.app.lua', 'x.app.bas', '/home/a.rb', '/home/.app.rb', '/a/b.app.wasm'].map(appName), ['a.b', 'x', undefined, undefined, undefined]);
  assert.deepEqual([whyNot('/home/a.app.rb'), /WebAssembly/.test(whyNot('/home/a.app.wasm')), /not a path/.test(whyNot('/home/a b.app.rb'))], [null, true, true]);
});

test('the other apps that an app needs are those of its app_requires', () => {
  const requires = (toml) => appRequires([{ path: '/app/usr/a/a.app.toml', data: bytes(toml) }], '/app/usr/a/a.app.rb');
  assert.deepEqual(requires('app_requires = ["rd_engine", \'b-2\']  # c\napp_requires_min = { rd_engine = "1.1.0" }\n'), ['rd_engine', 'b-2']);
  assert.deepEqual([requires('app_requires = [\n  "a",\n  "b",\n]\n'), requires('app_name = "x"\n'), requires('[t]\napp_requires = ["a"]\n'), requires('# app_requires = ["a"]\n')], [['a', 'b'], [], [], []]);
});

test('what may hold keys is known by its name', () => {
  for (const name of ['secrets.toml', 'wifi.toml', 'wifi_p4.toml', 'API_KEY.txt', 'data/password.json', 'client.pem', 'client.key', '.ssh/id', '.x']) assert.ok(mayHoldKeys(`/app/usr/a/${name}`), name);
  for (const name of ['a.app.rb', 'secret_door.app.toml', 'secrets.app.toml', 'token.png', 'keys.rb', 'settings.toml']) assert.ok(!mayHoldKeys(`/app/usr/a/${name}`), name);
});

// ---- the gems, and what is missing ----

const GEMS = '/home/lib/ruby/gems';
const MACHINE = { features: new Set(['json', 'set']), withGems: new Set(['zlib']), paths: new Set(['/app', '/etc', '/etc/a.toml', '/lib', '/lib/my_lib.rb', '/usr', '/usr/share', '/usr/share/b.png']) };
// { 'a-1.0': { needs, files: { 'lib/a.rb': code } } } as the files of the folder
const gemFiles = (gems) => Object.entries(gems).flatMap(([dir, { files, ...about }]) =>
  Object.entries({ 'gem.json': JSON.stringify(about), ...files }).map(([path, text]) => ({ path: `${dir}/${path}`, data: bytes(text) })));
const needsOf = (code, gems = {}, more = {}, extra = []) => findNeeds({ start: START, files: [{ path: START, data: bytes(code) },
  ...Object.entries(more).map(([path, text]) => ({ path, data: bytes(text) }))] }, { machine: MACHINE, installed: gemFiles(gems), extra });
const dirs = (needs) => needs.gems.map((g) => g.dir).sort();
const names = (list) => list.map((n) => (n.lazy ? `(${n.name})` : n.name));

test('the gems of the requires are taken, with what they need, and no others', () => {
  const gems = {
    'rack-3.2.9': { files: { 'lib/rack.rb': "autoload :Utils, 'rack/utils'\nrequire 'zlib'\n", 'lib/rack/utils.rb': "require 'erb'\n" } },
    'rack-protection-4.2.2': { needs: ['rack'], files: { 'lib/rack/protection.rb': "require_relative 'protection/base'\n", 'lib/rack/protection/base.rb': "  require 'logger'\n" } },
    'erb-6.1.0': { files: { 'lib/erb.rb': '' } }, 'logger-1.7.0': { files: { 'lib/logger.rb': '' } }, 'mqtt-0.7.0': { files: { 'lib/mqtt.rb': '' } },
  };
  const found = needsOf('require "rack/protection"\nrequire "json"\nrequire "my_lib"\n', gems);
  assert.deepEqual(dirs(found), ['erb-6.1.0', 'logger-1.7.0', 'rack-3.2.9', 'rack-protection-4.2.2']);
  assert.deepEqual([found.missing, found.native, found.paths], [[], [], []]);
  assert.deepEqual(dirs(needsOf('puts 1\n', gems)), []);
  assert.deepEqual(dirs(needsOf('puts 1\n', gems, {}, ['logger', 'none'])), ['logger-1.7.0']);
  assert.deepEqual(names(needsOf('puts 1\n', gems, {}, ['none']).missing), ['none']);
});

test('of a gem in two versions the newer one is taken, and only what the machine can load', () => {
  const files = { 'lib/a.rb': '', 'lib/a.mrb': 'RITE', 'mrb/0400/lib/a.mrb': 'RITE', LICENSE: 'free' };
  const taken = (about) => needsOf('require "a"\n', { 'a-1.9.0': { files }, 'a-1.10.0': { files, ...about }, 'a-2': { files: {} } , 'b': { files } }).gems.map((g) => [g.dir, g.files.map((f) => f.path)]);
  // Version 2 has no lib/a.rb, and the machine looks into the newest alone.
  assert.deepEqual(taken({}), []);
  const two = (about) => needsOf('require "a"\n', { 'a-1.9.0': { files }, 'a-1.10.0': { files, ...about } }).gems.map((g) => [g.dir, g.files.map((f) => f.path)]);
  assert.deepEqual(two({ mrb_root: '/mnt/sd/lib/ruby/gems' }), [['a-1.10.0', ['gem.json', 'lib/a.rb', 'LICENSE']]]);
  assert.deepEqual(two({ mrb_root: GEMS, mrb_rite: '0400' }), [['a-1.10.0', ['gem.json', 'lib/a.rb', 'lib/a.mrb', 'LICENSE']]]);
});

test('a gem that requires names made at run time may load any of its files', () => {
  const lib = (how) => ({ 'tilt-2.10.0': { files: { 'lib/tilt.rb': `def load(file)\n  ${how}\nend\n`, 'lib/tilt/erb.rb': "require 'erb'\n", 'lib/tilt/haml.rb': "require 'haml'\n" } }, 'erb-6.1.0': { files: { 'lib/erb.rb': '' } } });
  for (const how of ['require(file)', 'require file', 'require "tilt/#{file}"']) {
    const found = needsOf('require "tilt"\n', lib(how));
    assert.deepEqual([dirs(found), names(found.missing)], [['erb-6.1.0', 'tilt-2.10.0'], ['(haml)']], how);
  }
  assert.deepEqual(dirs(needsOf('require "tilt"\n', lib("puts 'require it'"))), ['tilt-2.10.0']);
});

test('what is nowhere is told, once, and with its place', () => {
  const gems = { 'a-1.0': { needs: ['gone'], files: { 'lib/a.rb': "require 'b'\nbegin\n  require 'c'\nrescue LoadError\nend\n" } } };
  const found = needsOf('# require "no"\n=begin\nrequire "no"\n=end\nputs "x"; require "x"\nrequire("x")\nbegin require "a"; rescue LoadError; end\nrequire "/app/usr/probe/y"\nrequire_relative "z"\nrequire "#{D}/w"\nrequire "own"\n__END__\nrequire "no"\n',
    gems, { '/app/usr/probe/lib/own.rb': '', '/app/usr/probe/y.rb': '' });
  assert.deepEqual(names(found.missing), ['x', 'gone', 'b', '(c)', 'z']);
  assert.deepEqual(found.missing.slice(0, 3).map((m) => m.from), [`${START}:5`, 'a-1.0/gem.json', 'a-1.0/lib/a.rb:1']);
});

test('what only a file asks for that the program does not load may do without', () => {
  const more = { '/app/usr/probe/lib/a.rb': 'require_relative "b"\n', '/app/usr/probe/lib/b.rb': 'require "x"\n', '/app/usr/probe/tools/t.rb': 'require "y"\nrequire_relative "u"\n' };
  assert.deepEqual(names(needsOf('require "a"\n', {}, more).missing), ['x', '(y)', '(u)']);
});

test('a gem with a C library is told and not taken', () => {
  const found = needsOf('require "quirc"\nrequire "c"\n', { 'quirc-0.1.0': { files: { 'lib/quirc.rb': "require 'json'\n", 'native/esp32p4.fnl': '' } }, 'c-1': { needs: ['quirc'], files: { 'lib/c.rb': '' } } });
  assert.deepEqual([dirs(found), found.missing, found.native], [['c-1'], [], [{ name: 'quirc', from: `${START}:1` }]]);
});

test('strings that look like files are told when there is no such file', () => {
  const code = ['"/etc/a.toml" "/usr/share" "b.png" "/usr/share/none.png"', '\'c.wav\' "#{dir}/d.txt" "#{dir}/there.txt" "#{n}.png" "/tmp/x.txt"',
    '"/hello" "/home/save" "/home/save/a.dat" "GET /x" ".json" "two words.txt" "1/2"', '# "/etc/no.toml"', 'require "/app/usr/probe/part"'].join('\n');
  const found = needsOf(code, {}, { '/app/usr/probe/there.txt': '', '/app/usr/probe/part.rb': '' });
  assert.deepEqual(names(found.paths), ['/usr/share/none.png', 'c.wav', '#{dir}/d.txt', '/home/save/a.dat']);
  assert.equal(found.paths[0].from, `${START}:1`);
  assert.deepEqual(names(needsOf('x = "a.png"', {}, { '/app/usr/probe/p.lua': 'load("z.png")' }).paths), ['a.png', 'z.png']);
});

test('the needs are told in groups, and the files they may mean are found', () => {
  const found = needsOf('require "x"\nrequire "a"\nrequire_relative "../util"\n"/home/pic/a.png" "/home/pic" "e.png" "#{d}/c.txt" "/mnt/s.txt"\n', { 'a-1': { files: { 'lib/a.rb': "begin\n  require 'c'\nrescue LoadError\nend\n" } } });
  const groups = needGroups(found);
  assert.deepEqual(Object.fromEntries(Object.entries(groups).map(([k, list]) => [k, list.map((n) => n.name)])),
    { missing: ['x', '../util'], native: [], lazy: ['c'], paths: ['e.png', '#{d}/c.txt', '/mnt/s.txt'], home: ['/home/pic/a.png'] });
  const there = ['/app/usr/util.rb', '/home/util.rb', '/home/pic/a.png', '/home/pic/e.png', '/home/c.txt', '/home/xb.png', '/app/usr/eng/eng.rb', '/app/usr/eng/data/m.bin', '/app/usr/eng.txt'];
  assert.deepEqual(filesFor(groups.missing[1], there), ['/app/usr/util.rb']);
  assert.deepEqual(filesFor(groups.home[0], there), ['/home/pic/a.png']);
  assert.deepEqual(groups.paths.map((n) => filesFor(n, there)), [['/home/pic/e.png'], ['/home/c.txt'], []]);
  assert.deepEqual(filesFor({ name: '/app/usr/eng' }, there), ['/app/usr/eng/eng.rb', '/app/usr/eng/data/m.bin']);
  assert.deepEqual(filesFor({ name: 'x' }, there), []);
});

test('the gems come to their folder, and the page is told which they are', () => {
  const { gems } = needsOf('require "a"\n', { 'a-b-1.0': { licenses: ['MIT', 'ISC'], license_files: ['MINE.txt'], files: { 'lib/a.rb': 'A', 'MINE.txt': 'free', COPYING: 'too', 'lib/LICENSE': 'x' } } });
  const { app } = read(make({ gems })), one = `${GEMS}/a-b-1.0`;
  assert.deepEqual(app.files.map(([path]) => path), [START, `${one}/gem.json`, `${one}/lib/a.rb`, `${one}/MINE.txt`, `${one}/COPYING`]
    .toSpliced(5, 0, `${one}/lib/LICENSE`));
  assert.deepEqual(app.gems, [[one, 'a-b 1.0 (MIT, ISC)', ['MINE.txt', 'COPYING']]]);
  assert.notEqual(app.made, read(make()).app.made);
  assert.deepEqual(read(make()).app.gems, []);
});

test('what the machine has is read from the template', async () => {
  const entry = (kind, path, data) => { const head = Buffer.alloc(9); head.write(kind); head.writeUInt32LE(path.length, 1); head.writeUInt32LE(data.length, 5); return Buffer.concat([head, Buffer.from(path + data)]); };
  const contents = { 'flash.pack': Buffer.concat([Buffer.from('FMRBPAK1'), entry('d', 'flash', ''), entry('d', 'flash/lib', ''), entry('f', 'flash/lib/x.rb', 'puts 1')]),
    'features.json': Buffer.from(JSON.stringify({ features: ['json'], withGems: ['zlib'] })) };
  const index = [], parts = [];                                          // packed as build.rb does it
  for (const [name, data] of Object.entries(contents)) {
    const packed = Buffer.from(latin(zlib.deflateRawSync(data)).replace(/[\r=]/g, (c) => '=' + String.fromCharCode(c.charCodeAt(0) + 64)), 'latin1');
    index.push([name, Buffer.concat(parts).length, packed.length]);
    parts.push(packed);
  }
  const page = fs.readFileSync(new URL('../png/boot.html', import.meta.url), 'latin1');
  assert.deepEqual(await machineContents(template(page, index, Buffer.concat(parts))),
    { features: new Set(['json']), withGems: new Set(['zlib']), paths: new Set(['', '/lib', '/lib/x.rb']) });
  await assert.rejects(machineContents(template()), /older kind/);
});
