// away.mjs - an app goes from the native Linux program to a machine in a local
// workerd, goes on there with nobody watching, and comes back
// (rake edge:worker:test_away).
//
//   node edge/worker/tools/away.mjs [--reps=n] [--port=18890]
//
// Several machines at home at once, each with one of its own in the cloud. In
// between is a proxy that can lose a request or an answer, or hold it. What
// happened in the cloud is read from the databases there, so that looking does
// not keep a machine in memory. Four pictures go to edge/build/away_*.png.

import http from 'node:http';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { DatabaseSync } from 'node:sqlite';
import { Client, sleep } from './client.mjs';
import { check, ms, option, repeat } from './harness.mjs';
import { Home } from './native.mjs';

const port = option('port', 18890);
const BUILD = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../build');
const vars = { SAVE_SECONDS: 3, ALONE_SECONDS: 5, AGAIN_SECONDS: 6 };
const EVERY = 15;
const CTRL = 4;
const KEY_Q = 20;
const HEADERS = { 'X-Fmrb-Guest': '1' };

// ---- between the two ----------------------------------------------------------

// once[name]: what happens to the next request of that machine that `test`
// matches: { test, lose: 'request' or 'answer' } or { test, hold: 'request' or
// 'answer', until: a promise }.
class Proxy {
  constructor(server) {
    this.once = {};
    this.http = http.createServer(async (request, response) => {
      const body = [];
      for await (const part of request) body.push(part);
      const name = request.url.split('/')[2];
      const rule = this.once[name];
      const matches = rule?.test.test(`${request.method} ${request.url}`);
      if (matches) delete this.once[name];
      const at = async (where) => {
        if (!matches) return false;
        rule.reached?.(where);
        if (rule.hold === where) await rule.until;
        return rule.lose === where;
      };
      if (await at('request')) return request.socket.destroy();
      const { method, headers } = request;
      const answer = await fetch(server.base + request.url, {
        method, headers: { 'X-Fmrb-Guest': headers['x-fmrb-guest'] || '' }, body: method === 'GET' ? undefined : Buffer.concat(body),
      });
      const bytes = Buffer.from(await answer.arrayBuffer());
      if (await at('answer')) return request.socket.destroy();
      response.writeHead(answer.status, { 'Content-Length': bytes.length });
      response.end(bytes);
    });
  }

  listen(at) { return new Promise((resolve) => this.http.listen(at, '127.0.0.1', resolve)); }

  close() {
    this.http.closeAllConnections();
    this.http.close();
  }
}

const PUT = /^PUT /;
const TAKE = /^POST .*\/take$/;

// ---- the two sides of a case ----------------------------------------------------

class Case {
  constructor(server, dir, name, index, apps) {
    Object.assign(this, { server, name });
    this.home = new Home({
      dir: path.join(dir, name), port: port + 10 + index, url: `http://127.0.0.1:${port + 2}/m/${name}`, apps,
    });
  }

  async ask(method, what, body) {
    const answer = await fetch(`${this.server.base}/m/${this.name}/guests${what}`, { method, headers: HEADERS, body });
    return { status: answer.status, bytes: new Uint8Array(await answer.arrayBuffer()) };
  }

  async json(method, what, body) {
    const { status, bytes } = await this.ask(method, what, body);
    return { status, ...JSON.parse(new TextDecoder().decode(bytes)) };
  }

  async stats() { return (await fetch(`${this.server.base}/m/${this.name}/stats`)).json(); }

  // Straight from the database, once stats() has said which it is.
  read(look) {
    const db = new DatabaseSync(this.server.databases().find((name) => name.includes(this.id)), { readOnly: true, timeout: 2000 });
    try {
      return look(db);
    } finally {
      db.close();
    }
  }

  file(name) {
    const row = this.read((db) => db.prepare('SELECT data FROM home WHERE path = ?').get(name));
    return row ? Buffer.from(row.data).toString() : '';
  }

  // What was written in the cloud.
  diary() { return this.file('/home/diary.txt').trim().split('\n').filter(Boolean); }

  lastWake() { return this.read((db) => JSON.parse(db.prepare('SELECT last FROM wake').get()?.last || 'null')); }

  // Both sides in the order of the numbers.
  all() { return [...this.home.diary(), ...this.diary()].sort((a, b) => parseInt(a) - parseInt(b)); }

  async until(what, test, seconds) {
    for (const end = Date.now() + seconds * 1000; Date.now() < end; await sleep(100)) if (test()) return;
    throw new Error(`${this.name}: waited in vain for ${what}: ${JSON.stringify([this.home.diary(), this.diary()])}`);
  }

  async leave() {
    this.home.now();
    this.home.enter();
    await this.home.reaches('away', 30);
    this.id = (await this.stats()).id;
  }

  async bring() {
    this.home.now();
    this.home.enter();
    await this.home.reaches('telling', 30);
  }
}

// "3: 2026-12-30 09:00:15, 3 in the list": the local variable of the Task, the
// time, the size of the list that is only in memory. Each number once: it ran
// in one place.
const goesOn = (lines) => lines.length > 0 &&
  lines.every((line, i) => line.startsWith(`${i + 1}: `) && line.endsWith(`, ${i + 1} in the list`));

const times = (lines) => lines.map((line) => Date.parse(line.slice(line.indexOf(' ') + 1).split(',')[0].replace(' ', 'T') + 'Z') / 1000);

function apart(lines) {
  const at = times(lines);
  return at.slice(1).map((time, i) => time - at[i]);
}

const inTime = (gaps) => gaps.every((gap) => gap >= EVERY && gap <= EVERY + 1);
const count = (text, part) => text.split(part).length - 1;

// ---- the cases --------------------------------------------------------------------

// There and back, the machine at home off meanwhile.
async function round(one) {
  const { home } = one;
  await home.start();
  await home.beginDiary();
  await home.openAway();
  home.shot(path.join(BUILD, 'away_1_before.png'));
  const asked = Date.now();
  await one.leave();
  const [guest] = (await one.json('GET', '')).guests;
  home.shot(path.join(BUILD, 'away_3_list.png'));
  check('it goes to a machine that was never started', guest.state === 'here' && !home.runs('Long Diary') && home.states()[0].state === 'away',
        `${ms(guest.arrivedAt - asked)}`);
  await home.kill();
  const atHome = home.diary().length;
  await sleep(1500);
  const first = await one.stats();
  await one.until('two entries', () => one.diary().length >= 2, 45);
  const second = one.lastWake();
  await one.until('one more', () => one.diary().length >= 3, 20);
  const third = one.lastWake();
  check('it goes on with nobody watching and nothing on at home', goesOn(one.all()) && home.diary().length === atHome,
        `${atHome} at home, ${one.diary().length} there`);
  check('out of memory in between', new Set([first.life, second.life, third.life]).size === 3 && second.how === 'resume' && third.how === 'resume');
  const client = await Client.open(one.server, one.name);
  await client.running();
  await sleep(1500);
  client.savePng(path.join(BUILD, 'away_2_cloud.png'));
  await client.close();
  await home.start();
  await home.openAway();
  await one.bring();
  await sleep(800);
  home.shot(path.join(BUILD, 'away_4_back.png'));
  const back = one.all().length;
  const { state } = await one.json('GET', `/${guest.id}`);
  await one.until('an entry at home', () => one.all().length > back, 20);
  await sleep(300);
  const lines = one.all();
  check('and is back', goesOn(lines) && home.diary().at(-1) === lines.at(-1) && home.states().length === 0 && state === 'done',
        `${home.diary().length} at home, ${one.diary().length} there`);
  check('each entry in its time, also around the moves', inTime(apart(lines)), `${apart(lines).join(' ')} seconds apart`);
}

// Its time comes while it is on its way.
async function late(one, proxy) {
  const { home } = one;
  await home.start();
  await home.openAway();
  await home.beginDiary();
  const gone = async (test, act) => {
    const last = times(one.id ? one.all() : home.diary()).at(-1);
    const due = last + EVERY;
    // The clocks of both are this PC's; the diary's is in its time zone.
    const zone = Math.round((last - Date.now() / 1000) / 900) * 900;
    await sleep((due - zone) * 1000 - Date.now() - 2500);
    proxy.once[one.name] = { test, hold: test === PUT ? 'request' : 'answer', until: sleep(6000) };
    await act();
    return due;
  };
  const there = await gone(PUT, () => one.leave());
  await one.until('the entry', () => one.diary().length === 1, 5);
  const [came] = times(one.diary());
  check('an app that arrives after its time wakes there at once', goesOn(one.all()) && came > there && came <= there + 6, `${came - there} s late`);
  const here = await gone(TAKE, () => one.bring());
  await sleep(1500);
  const lines = one.all();
  const at = times(lines).at(-1);
  check('and on the way back', goesOn(lines) && lines.length === 3 && home.diary().at(-1) === lines.at(-1) && at > here && at <= here + 6,
        `${at - here} s late`);
}

// What cannot go goes on where it is.
async function refused(one) {
  const { home } = one;
  await home.start();
  await home.openAway();
  const steps = (name) => [...home.log.matchAll(new RegExp(`${name}: (?:main|n)=(\\d+)`, 'g'))].map((m) => Number(m[1]));
  for (const [app, name, why] of [['ckpt_file', 'Ckpt File', 'C data of class File'], ['ckpt_requires', 'Ckpt Requires', "requires the method 'linux_settings'"]]) {
    home.open(`/app/test/${app}.app.rb`);
    await sleep(1500);
    const from = home.log.length;
    home.enter();
    await home.said(`away: ${name} stays: `, from);
    const reason = home.log.slice(home.log.lastIndexOf(' stays: ') + 8).split('\n')[0];
    await sleep(1500);
    const seen = steps(app);
    const { guests } = await one.json('GET', '');
    check(`${name} stays, with the reason`, reason.includes(why) && home.runs(name) && home.states().length === 0 &&
          seen.every((n, i) => n === i + 1) && guests.every((g) => g.state !== 'here'), `${reason} (${seen.length} steps)`);
    home.input('sleep', 1);
    home.tool('app', 'kill', /"pid": (\d+), "name": "Ckpt/.exec(home.tool('app', 'ps'))[1]);
    await sleep(500);
  }
}

// Requests and answers that get lost, one after the other.
async function lost(one, proxy) {
  const { home } = one;
  await home.start();
  await home.openAway();
  await home.beginDiary();
  const guest = async () => (await one.json('GET', '')).guests.at(-1)?.state;
  const once = (test, lose) => { proxy.once[one.name] = { test, lose }; };

  once(PUT, 'request');
  home.now();
  home.enter();
  await home.reaches('telling', 30);
  one.id = (await one.stats()).id;
  check('the request to go is lost: it stays', home.runs('Long Diary') && await guest() === 'done');
  once(PUT, 'answer');
  await one.leave();
  check('the answer is lost: it is there', !home.runs('Long Diary') && await guest() === 'here');
  once(TAKE, 'request');
  await one.bring();
  check('the request to come is lost: asked again', home.runs('Long Diary') && await guest() !== 'here');
  await one.leave();
  once(TAKE, 'answer');
  await one.bring();
  await sleep(500);
  check('the answer is lost: given again', home.runs('Long Diary') && await guest() === 'done');
  const before = one.all().length;
  await one.until('an entry', () => one.all().length > before, 20);
  check('it ran in one place all the time', goesOn(one.all()) && inTime(apart(one.all())), `${apart(one.all()).join(' ')} seconds apart`);
}

// The machine at home goes off in the middle.
async function off(one, proxy) {
  const { home } = one;
  const cut = async (test) => {
    const reached = new Promise((resolve) => {
      proxy.once[one.name] = { test, hold: 'answer', lose: 'answer', until: new Promise((free) => { one.free = free; }),
                               reached: (where) => { if (where === 'answer') resolve(); } };
    });
    home.enter();
    await reached;
    await home.kill();
    one.free();
    const [{ state }] = home.states();
    await home.start();
    home.now();
    await home.openAway();
    return state;
  };
  await home.start();
  await home.beginDiary();
  await home.openAway();
  const going = await cut(PUT);
  one.id = (await one.stats()).id;
  await home.reaches('away', 20);
  check('off before the answer to a PUT: it is there', going === 'leaving' && !home.runs('Long Diary'));
  const coming = await cut(TAKE);
  await home.reaches('telling', 30);
  check('off before the answer to a take: it comes', coming === 'taking' && home.runs('Long Diary'));
  const before = one.all().length;
  await one.until('an entry', () => one.all().length > before, 20);
  check('it goes on', goesOn(one.all()) && home.diary().at(-1) === one.all().at(-1), `${one.all().length} entries`);
}

// Somebody there sees it come and closes it. Then the requests by themselves.
async function closed(one) {
  const { home } = one;
  await home.start();
  await home.beginDiary();
  await home.openAway();
  const client = await Client.open(one.server, one.name);
  await client.running();
  await client.desktop();
  await sleep(1500);
  const place = [150, 40, 210, 160];         // of its Window
  const before = client.cut(place);
  await one.leave();
  await sleep(1500);
  const changed = client.cut(place).filter((pixel, i) => pixel !== before[i]).length;
  check('it comes up before those who watch', changed > before.length / 2, `${changed} of ${before.length} pixels changed`);
  await client.click(300, 150);
  await client.key(KEY_Q, CTRL);
  await sleep(1500);
  await client.close();
  home.now();
  home.enter();
  await home.reaches('lost', 20);
  const [{ id }] = home.states();
  const { reason } = await one.json('GET', `/${id}`);
  const parcel = (await one.ask('POST', `/${id}/take`)).bytes;
  const again = (await one.ask('POST', `/${id}/take`)).bytes;
  check('it was closed there: said, and not started by itself', reason === 'it was closed there' && !home.runs('Long Diary'));
  home.now();
  home.enter();
  await home.reaches('telling', 20);
  await sleep(500);
  check('the image it left with can be started', home.runs('Long Diary') && (await one.json('GET', `/${id}`)).state === 'done');

  check('a take can be repeated', parcel.length > 1000 && Buffer.compare(parcel, again) === 0, `${parcel.length} bytes`);
  const url = `${one.server.base}/m/${one.name}/guests`;
  check('without the header nothing is answered', (await fetch(url)).status === 403 && (await fetch(`${url}/${id}`, { method: 'PUT', body: parcel })).status === 403);
  const none = await one.json('PUT', `/${id}`, parcel);
  check('one that is done is not started again', none.state === 'done');
  const damaged = parcel.slice(0, -100);
  check('a damaged parcel is not taken', (await one.json('PUT', '/00000000000000aa', damaged)).state === 'unknown' &&
        (await one.json('POST', '/00000000000000aa/done')).state === 'done');
  const large = await one.json('PUT', '/00000000000000ab', new Uint8Array(3 * 1024 * 1024));
  check('nor one that is too large', large.status === 413 && large.state === 'refused');
  const twice = await Promise.all([1, 2].map(() => one.json('PUT', '/00000000000000ac', parcel)));
  let guests = 1;
  let full;
  for (; guests < 40; guests++) {
    full = await one.json('PUT', `/${(0xb0000 + guests).toString(16).padStart(16, '0')}`, parcel);
    if (full.state !== 'here') break;
  }
  const here = (await one.json('GET', '')).guests.filter(({ state }) => state === 'here').length;
  check('the same request twice at once starts it once', twice.every(({ state }) => state === 'here') && here === guests);
  check('no more when there is no room', full.state === 'refused' && full.reason.includes('no room') && guests >= 3, `after ${guests}: ${full.reason}`);
}

// Another build of the machine there.
async function rebuilt(one) {
  const { home } = one;
  await home.start();
  await home.openAway();
  home.open('/app/usr/packer.app.rb');
  await sleep(1500);
  await one.leave();
  await one.until('the app it brought', () => one.file('/app/usr/brought/brought.app.rb') !== '', 15);
}

async function afterRebuild(one) {
  const { home } = one;
  const client = await Client.open(one.server, one.name);
  const { how } = await client.running();
  await client.desktop();
  await sleep(1500);
  await client.close();
  await sleep(500);
  const row = one.read((db) => db.prepare("SELECT mtime, data FROM home WHERE path = '/app/usr/brought/brought.app.rb'").get());
  check('an app put there outlives another build', how === 'other_build' && row.mtime !== 'old' && Buffer.from(row.data).toString().includes('BroughtApp'));
  home.now();
  home.enter();
  await home.reaches('lost', 20);
  check('one that stayed there does not, and is given back as it came', (await one.json('GET', '')).guests[0].reason === 'the machine there was started anew');
}

async function run(server) {
  const proxy = new Proxy(server);
  const names = ['round', 'late', 'refused', 'lost', 'off', 'closed', 'rebuilt'];
  const [aRound, aLate, aRefused, aLost, anOff, aClosed, aRebuilt] = names.map((name, i) =>
    new Case(server, path.join(server.state, 'home'), name, i, name === 'rebuilt' ? { '/app/usr/packer.app.rb': 'edge/worker/tools/away_apps/packer.app.rb' } : {}));
  const all = [aRound, aLate, aRefused, aLost, anOff, aClosed, aRebuilt];
  try {
    await proxy.listen(port + 2);
    await server.start();
    const results = await Promise.allSettled([
      round(aRound), late(aLate, proxy), refused(aRefused), lost(aLost, proxy), off(anOff, proxy), closed(aClosed), rebuilt(aRebuilt),
    ]);
    results.forEach(({ reason }, i) => { if (reason) check(`${names[i]} went to its end`, false, reason.stack); });
    if (results[6].status === 'rejected') return;
    await server.stop();
    const db = new DatabaseSync(server.databases().find((name) => name.includes(aRebuilt.id)));
    db.exec("UPDATE image SET build = 'another'; UPDATE home SET mtime = 'old'");
    db.close();
    await server.start();
    await afterRebuild(aRebuilt);
  } finally {
    proxy.close();
    await Promise.all(all.map(({ home }) => home.kill()));
  }
}

await repeat('edge:worker:away', run, { port, inspectorPort: port + 1, vars });
