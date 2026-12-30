// native.mjs - the native Linux program as the machine at home, for away.mjs:
// started without a window, in directories and on a port of its own.
//
// It is the build of rake edge:worker:test_away. Keys, pictures and the list of
// processes go through tools/fmrb_native.rb of the parent repository
// (FMRB_ROOT, for a checkout that is not below it).
//
// Home is one with the Away app (edge/device/away) and Long Diary.

import { execFileSync, spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { sleep } from './client.mjs';

const CORE = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../..');
const PROGRAM = path.join(CORE, 'native/build/fmruby-native');
const TOOL = path.join(process.env.FMRB_ROOT || path.dirname(CORE), 'tools/fmrb_native.rb');

export class Native {
  // dir: for everything it writes. files: { '/home/x': text }, put there first.
  constructor({ dir, port, files = {} }) {
    Object.assign(this, { dir, port, log: '' });
    for (const [name, data] of Object.entries(files)) {
      fs.mkdirSync(path.dirname(this.file(name)), { recursive: true });
      fs.writeFileSync(this.file(name), data);
    }
  }

  // A file under /home or /app/usr.
  file(name) { return path.join(this.dir, 'user', name); }

  async start() {
    for (const name of ['user', 'cache', 'run']) fs.mkdirSync(path.join(this.dir, name), { recursive: true });
    this.log = '';
    this.child = spawn(PROGRAM, ['--user-dir', path.join(this.dir, 'user'), '--cache-dir', path.join(this.dir, 'cache'),
      '--run-dir', path.join(this.dir, 'run')], {
      cwd: path.join(this.dir, 'run'), stdio: ['ignore', 'pipe', 'pipe'],
      env: { ...process.env, SDL_VIDEODRIVER: 'dummy', SDL_AUDIODRIVER: 'dummy', FMRB_DEBUG_TCP_PORT: String(this.port) },
    });
    fs.writeFileSync(path.join(this.dir, 'run/debug_port'), `${this.port}\n`);
    fs.writeFileSync(path.join(this.dir, 'run/user_dir'), `${path.join(this.dir, 'user')}\n`);
    for (const out of [this.child.stdout, this.child.stderr]) out.on('data', (data) => { this.log += data; });
    this.exited = new Promise((resolve) => this.child.once('exit', resolve));
    await this.said('Boot complete', 0, 60);
    await sleep(1000);
  }

  // As a power cut.
  async kill() {
    if (!this.child) return;
    this.child.kill('SIGKILL');
    await this.exited;
    this.child = null;
  }

  // Until the log has `text` after `from`; returns where the log is then.
  async said(text, from = 0, seconds = 20) {
    for (const end = Date.now() + seconds * 1000; Date.now() < end; await sleep(20)) {
      const at = this.log.indexOf(text, from);
      if (at >= 0) return at + text.length;
    }
    throw new Error(`the machine at home did not say "${text}": ...${this.log.slice(-1500)}`);
  }

  tool(...args) {
    return execFileSync('ruby', [TOOL, '--run-dir', path.join(this.dir, 'run'), ...args.map(String)], { encoding: 'utf8' });
  }

  input(...commands) { this.tool('input', ...commands); }
  open(app) { this.tool('app', 'spawn', app); }
  shot(file) { this.tool('shot', file); }

  // Whether an app of that name runs.
  runs(name) { return this.tool('app', 'ps').includes(name); }
}

const EDGE = path.join(CORE, 'edge');
const AWAY = '/app/usr/away/away.app.rb';
const TITLE_OF_AWAY = [40, 29];

export class Home extends Native {
  // url: of the machine in the cloud. apps: more of them, { path here: file }.
  constructor({ dir, port, url, apps = {} }) {
    const files = { '/home/away.toml': `url = "${url}"\n` };
    const from = { '/app/usr/long_diary/long_diary': 'apps/demo/long_diary/long_diary', '/app/usr/away/away': 'device/away/away' };
    for (const [to, file] of Object.entries(from)) {
      for (const end of ['.app.rb', '.app.toml']) files[to + end] = fs.readFileSync(path.join(EDGE, file + end), 'utf8');
    }
    for (const [to, file] of Object.entries(apps)) files[to] = fs.readFileSync(path.join(CORE, file), 'utf8');
    super({ dir, port, files });
  }

  // Every 15 seconds. Returns when the first entry is written.
  async beginDiary() {
    this.open('/app/usr/long_diary/long_diary.app.rb');
    await sleep(1500);
    this.input('key', 'left', 'key', 'left', 'key', 'enter');
    for (let i = 0; i < 100 && this.diary().length === 0; i++) await sleep(20);
  }

  diary() {
    const file = this.file('/home/diary.txt');
    return fs.existsSync(file) ? fs.readFileSync(file, 'utf8').trim().split('\n') : [];
  }

  async openAway() {
    const from = this.log.length;
    this.open(AWAY);
    await this.said('User app spawned: id=', from);
    await sleep(1200);
  }

  // Leave the app that is in the first row, or bring it back.
  enter() {
    this.input('click', ...TITLE_OF_AWAY, 'sleep', 100, 'key', 'enter');
  }

  // Until the app is in one of these states; the state and when it was reached.
  async reaches(state, seconds = 20, from = this.mark) {
    this.mark = await this.said(` ${state}\n`, from, seconds);
    return Date.now();
  }

  // From here on for reaches().
  now() { this.mark = this.log.length; }

  // What Away has noted down: the states of all that are not at home.
  states() {
    const dir = this.file('/home/away');
    if (!fs.existsSync(dir)) return [];
    return fs.readdirSync(dir).filter((name) => name.endsWith('.state'))
      .map((name) => ({ id: name.replace('.state', ''), state: fs.readFileSync(path.join(dir, name), 'utf8').split('\n')[0] }));
  }
}
