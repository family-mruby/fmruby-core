// export_test.mjs - tests of export.mjs without a browser: rake edge:html_test
//
// The template here is a small PNG of the same chunks as build.rb makes, with
// the real boot.html. What a browser would find is read back from the result.

import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import zlib from 'node:zlib';
import { appSettings, exportApp } from './export.mjs';

const latin = (bytes) => Buffer.from(bytes).toString('latin1');
const bytes = (text) => new Uint8Array(Buffer.from(text));
const NOTICE = 'GPL-3.0; the source is at 0123';
// Every byte but CR, which build.rb leaves none of, and what could end something.
const PARTS = Buffer.concat([Buffer.from('</script></plaintext><!--'), Buffer.from(Uint8Array.from({ length: 256 }, (_, i) => i).filter((b) => b !== 13))]);

function template(page = fs.readFileSync(new URL('../png/boot.html', import.meta.url), 'latin1')) {
  const chunk = (type, data) => {
    const body = Buffer.concat([Buffer.from(type), Buffer.from(data, 'latin1')]), ends = Buffer.alloc(8);
    ends.writeUInt32BE(body.length - 4, 0);
    ends.writeUInt32BE(zlib.crc32(body), 4);
    return Buffer.concat([ends.subarray(0, 4), body, ends.subarray(4)]);
  };
  const html = page.replace('__PARTS__', '[]').replace('__TOTAL__', String(PARTS.length));
  return new Uint8Array(Buffer.concat([Buffer.from('\x89PNG\r\n\x1a\n', 'latin1'), chunk('IHDR', '\0'.repeat(13)), chunk('tEXt', 'Comment\0' + html),
    chunk('IDAT', 'picture'), chunk('tEXt', 'Copyright\0' + NOTICE), chunk('fmRb', '--><plaintext>' + latin(PARTS)), chunk('IEND', '')]));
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
