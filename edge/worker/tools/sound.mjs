// sound.mjs - the sound in a local workerd, checked by numbers
// (rake edge:worker:test). Nothing is heard: the browser is headless and muted.
//
//   node edge/worker/tools/sound.mjs [--reps=n] [--port=18890]
//
// Without a headless Chromium (browser.mjs) the checks of the page are left out,
// and it says so.

import net from 'node:net';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { DatabaseSync } from 'node:sqlite';
import zlib from 'node:zlib';
import { Player, RATE, SAMPLES, Sound, readBlock } from '../src/sound.mjs';
import { Browser, findChrome } from './browser.mjs';
import { Client, sleep } from './client.mjs';
import * as duel from './duel.mjs';
import { check, ms, option, repeat } from './harness.mjs';

const port = option('port', 18890);
const SITE = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../build/site_sound');
const SOUNDS_ICON = [37, 118];
const DUEL_ICON = [37, 160];
const TONE = 30, SONG = 31, QUIET = 32, NOTE = 17;       // the keys of sound_apps/sounds.app.rb
const TONE_HZ = 1789773 / 16 / 254;                      // the nearest to 440 that the APU has

const median = (values) => [...values].sort((a, b) => a - b)[values.length >> 1];
const rms = (samples) => Math.sqrt(samples.reduce((sum, s) => sum + s * s, 0) / samples.length);

// Upward crossings of zero for each second, between the first and the last.
function pitch(samples, rate) {
  const at = [];
  for (let i = 1; i < samples.length; i++) if (samples[i - 1] < 0 && samples[i] >= 0) at.push(i);
  return (at.length - 1) * rate / (at.at(-1) - at[0]);
}

// Where pieces of 5 ms have less than half of the usual level, in seconds.
function holes(samples, rate) {
  const size = Math.round(rate / 200);
  const usual = rms(samples);
  const found = [];
  for (let i = 0; i + size <= samples.length; i += size) if (rms(samples.slice(i, i + size)) < usual / 2) found.push((i / rate).toFixed(2));
  return found;
}

// ---- without a machine ---------------------------------------------------------

async function alone() {
  const deflate = (bytes) => zlib.deflateRawSync(bytes);
  const inflate = (bytes) => zlib.inflateRawSync(bytes);
  // The blocks of `samples`, numbered from just before the u32 wraps.
  const START = 0xFFFFFFFF - 3 * SAMPLES;
  const blocksOf = async (samples) => {
    const ring = new Int16Array(16384);
    let written = START;
    const sound = new Sound({ soundWritten: () => written >>> 0, soundRing: () => ring, soundHeard() {} }, deflate);
    sound.listen(true);
    const blocks = [];
    for (let i = 0; i < samples.length; i++) {
      // As the machine does it: number n (as a u32) at n % 16384.
      ring[(written >>> 0) % 16384] = samples[i];
      written++;
      if (i % SAMPLES === SAMPLES - 1) for (const bytes of sound.take()) blocks.push({ size: bytes.length, ...await readBlock(bytes, inflate) });
    }
    return blocks;
  };

  const square = Int16Array.from({ length: RATE * 20 }, (_, i) => (i % 36 < 18 ? 400 : -400));
  const exact = await blocksOf(square);
  check('few levels come through unchanged', exact.length === Math.floor(square.length / SAMPLES) &&
        exact.every(({ samples }, i) => samples.every((s, j) => s === square[i * SAMPLES + j])), `${exact[5].size} bytes for 50 ms`);
  const wave = Int16Array.from({ length: RATE }, (_, i) => 8000 * Math.sin(i / 9) + 3000 * Math.sin(i / 2.3) + 300 * Math.sin(i * i));
  const near = await blocksOf(wave);
  let signal = 0, error = 0;
  near.forEach(({ samples }, i) => samples.forEach((s, j) => { signal += wave[i * SAMPLES + j] ** 2; error += (s - wave[i * SAMPLES + j]) ** 2; }));
  const snr = 10 * Math.log10(signal / error);
  check('others as ADPCM', near.length === Math.floor(RATE / SAMPLES) && near.every(({ size }) => size === 405) && snr > 15, `${snr.toFixed(1)} dB above the error`);
  const rests = await blocksOf(square.map((s, i) => (i % RATE < RATE / 2 ? s : 128)));
  check('silence is not sent, at any level', rests.length < exact.length * 0.6 && rests.filter((b) => b.first).length === 20);

  // Blocks that come up to 90 ms late, from a clock that is 300 ppm slow, to an
  // output of 48 kHz.
  const player = new Player(48000);
  const out = [], piece = new Float32Array(128);
  const came = exact.map((block, i) => ({ block, at: (i + 1) * 0.05 * 1.0003 + ((i * 7919) % 90) / 1000 }));
  for (let i = 1; i < came.length; i++) came[i].at = Math.max(came[i].at, came[i - 1].at);
  for (let time = 0; time < 19.5; time += 128 / 48000) {
    while (came.length > 0 && came[0].at <= time) player.push(came.shift().block);
    player.pull(piece);
    out.push(...piece);
  }
  const heard = out.slice(48000);
  check('blocks that come unevenly are played evenly', holes(heard, 48000).length === 0 && player.counts.begun === 1 && player.counts.late === 0 &&
        Math.abs(pitch(heard, 48000) / (RATE / 36) - 1) < 0.005, `${JSON.stringify(player.counts)}, ${player.delay().toFixed(3)} s behind`);
  for (let i = 0; i < 400; i++) player.pull(piece);
  check('and the last sound does not stay', Math.max(...piece.map(Math.abs)) < 1e-5);
}

// ---- the machine ------------------------------------------------------------------

async function open(server, name, options) {
  const client = await Client.open(server, name, options);
  await client.running();
  return client;
}

async function openSounds(server, name) {
  const client = await open(server, name);
  await client.desktop();
  await sleep(2500);                 // the sound of the start is over
  await client.click(...SOUNDS_ICON);
  await client.click(...SOUNDS_ICON);
  await sleep(2000);
  return client;
}

// Takes what the page plays, for take().
const LISTEN = `
  const connect = AudioNode.prototype.connect;
  AudioNode.prototype.connect = function (to, ...more) {
    if (this instanceof AudioWorkletNode && to === this.context.destination) {
      const code = "registerProcessor('test-tap', class extends AudioWorkletProcessor { process([[a]]) { if (a) this.port.postMessage(a.slice()); return true; } });";
      this.context.audioWorklet.addModule(URL.createObjectURL(new Blob([code], { type: 'text/javascript' }))).then(() => {
        const tap = new AudioWorkletNode(this.context, 'test-tap');
        window.heard = [];
        window.rate = this.context.sampleRate;
        tap.port.onmessage = ({ data }) => window.heard.push(data);
        connect.call(this, tap);
        connect.call(tap, this.context.destination);
      });
    }
    return connect.call(this, to, ...more);
  };
  window.take = () => {
    const all = Int16Array.from(window.heard.flatMap((a) => [...a]), (s) => s * 32768);
    window.heard = [];
    let text = '';
    const bytes = new Uint8Array(all.buffer);
    for (let i = 0; i < bytes.length; i += 32768) text += String.fromCharCode(...bytes.subarray(i, i + 32768));
    return btoa(text);
  };`;

const samplesOf = (text) => {
  const bytes = Buffer.from(text, 'base64');
  return new Int16Array(bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.length));
};

// Two pages, of which one has its button pressed.
async function pages(server) {
  const program = findChrome();
  if (!program) return console.log('  ---- no headless Chromium: the page is not checked');
  const client = await openSounds(server, 'page');
  await client.key(TONE);
  const browser = await Browser.start(program);
  try {
    const url = `${server.base}/m/page`;
    const [one, two] = [await browser.open(url, LISTEN), await browser.open(url, LISTEN)];
    await sleep(2000);
    const before = one.binary[2] + two.binary[2];
    await one.click('#sound');
    await sleep(2000);
    await one.run('take()');
    client.listen(true);
    await sleep(30000);
    const heard = samplesOf(await one.run('take()'));
    const rate = await one.run('rate');
    const original = client.sound.flatMap(({ samples }) => [...samples]);
    const longest = Math.max(...client.sound.slice(1).map((block, i) => block.cameAt - client.sound[i].cameAt));
    client.listen(false);
    check('nothing comes before the button is pressed', before === 0);
    check('then to that page alone', one.binary[2] > 600 && two.binary[2] === 0 && !await two.run('window.heard?.length || 0'), `${one.binary[2]} and ${two.binary[2]} blocks`);
    check('30 seconds without a hole', heard.length > 29 * rate && holes(heard, rate).length === 0,
          `${(heard.length / rate).toFixed(1)} s at ${rate} Hz${holes(heard, rate).map((at) => ` ${at}`).join()}, blocks at most ${ms(longest)} apart`);
    check('at the pitch and level of the machine', Math.abs(pitch(heard, rate) / TONE_HZ - 1) < 0.005 && Math.abs(rms(heard) / rms(original) - 1) < 0.05,
          `${pitch(heard, rate).toFixed(1)} Hz for ${TONE_HZ.toFixed(1)}, level ${rms(heard).toFixed(0)} for ${rms(original).toFixed(0)}`);
    await one.click('#sound');
    await sleep(500);
    const then = one.binary[2];
    await sleep(1500);
    check('and stops with the button', one.binary[2] === then && await one.run("document.getElementById('sound').textContent") === '音を出す');
    check('no errors in the pages', one.errors.length + two.errors.length === 0, [...one.errors, ...two.errors].join('; '));
  } finally {
    await browser.stop();
    await client.close();
  }
}

async function quiet(server) {
  const client = await openSounds(server, 'quiet');
  const other = await open(server, 'quiet');
  client.listen(true);
  await sleep(10000);
  check('silence sends nothing', client.soundBytes === 0);
  client.listen(false);
  await client.key(TONE);
  await sleep(5000);
  check('nor does a sound that nobody listens to', client.soundBytes === 0 && (await client.ask('stats')).sound === 0);
  other.listen(true);
  await sleep(1000);
  const [{ cameAt }] = other.sound;
  const early = other.sound.filter((block) => block.cameAt < cameAt + 100).length;
  check('who comes later does not get what was before', other.sound.length >= 14 && early <= 7 && client.soundBytes === 0,
        `${early} blocks in the first 100 ms`);
  other.send({ t: 'seen', on: false });
  await other.ask('stats');
  const hidden = other.soundBytes;
  await sleep(1000);
  check('nothing goes to a hidden page', other.soundBytes === hidden);
  await client.close();
  await other.close();
}

// How far the song is against the machine's clock: unheard, heard, after a sleep.
async function song(server) {
  const client = await openSounds(server, 'song');
  await client.key(SONG);
  await sleep(500);
  const seen = [];
  const note = async (who) => { await who.key(NOTE); await sleep(300); };
  await note(client);
  await sleep(15000);
  await note(client);
  client.listen(true);
  await sleep(15000);
  await note(client);
  const blocks = client.sound;
  check('a song without a hole', blocks.length > 200 && blocks.every((block, i) => i === 0 || block.first || block.at === blocks[i - 1].at + SAMPLES),
        `${blocks.length} blocks, ${(client.soundBytes / 1024 / 15).toFixed(1)} KB/s`);
  const last = blocks.at(-1);
  await client.close();
  await sleep(500);
  const { id, life } = await (await fetch(`${server.base}/m/song/stats`)).json();
  await sleep(13000);

  const again = await open(server, 'song');
  const state = again.told.findLast((m) => m.t === 'state');
  again.listen(true);
  await sleep(3000);
  await note(again);
  const [first] = again.sound;
  const between = (first.at - last.at) / RATE;
  const burst = again.sound.filter((block) => block.cameAt < first.cameAt + 100).length;
  check('after a sleep it goes on where it was', state.how === 'resume' && state.life !== life && between > 0 && between < 2 && burst <= 7,
        `${between.toFixed(2)} s further after 13 s, ${burst} blocks in the first 100 ms`);
  await again.ask('save', 'saved');
  await again.close();
  const db = new DatabaseSync(server.databases().find((file) => file.includes(id)), { readOnly: true, timeout: 2000 });
  const text = Buffer.from(db.prepare("SELECT data FROM home WHERE path = '/home/song.txt'").get().data).toString();
  db.close();
  for (const line of text.trim().split('\n')) seen.push(line.split(' ').map(Number));
  const off = seen.slice(1).map(([at, frames], i) => frames - seen[i][1] - (at - seen[i][0]) * 60 / 1000);
  check('it is as far whether somebody listens or not', seen.length === 4 && off.every((frames) => Math.abs(frames) <= 2),
        `${off.map((frames) => frames.toFixed(1)).join(', ')} frames off, unheard, heard, slept`);
}

// A connection that lets through `rate` bytes a second towards the viewer.
function slowly(rate) {
  const server = net.createServer((from) => {
    const to = net.connect(port, '127.0.0.1');
    from.pipe(to);
    let free = 0;
    const waiting = [];
    let timer = null;
    const pass = () => {
      timer = null;
      const data = waiting.shift();
      if (!data) return to.resume();
      if (!from.destroyed) from.write(data);
      timer = setTimeout(pass, data.length / rate * 1000);
    };
    to.on('data', (data) => {
      // In small pieces, and no more is read while they wait.
      for (let i = 0; i < data.length; i += 256) waiting.push(data.subarray(i, i + 256));
      to.pause();
      if (!timer) pass();
    });
    for (const [one, other] of [[from, to], [to, from]]) {
      one.on('error', () => other.destroy());
      one.on('close', () => { clearTimeout(timer); other.destroy(); });
    }
  });
  return server;
}

// A lamp in Trail Duel, as a viewer behind a slow connection sees it, with a
// song and without.
async function slow(server) {
  const client = await openSounds(server, 'slow');
  await client.key(SONG);
  await sleep(300);
  await duel.openDuel(client, DUEL_ICON);
  client.listen(true);
  const lamps = async (viewer) => {
    const times = [];
    for (let i = 0; i < 24; i++) {
      const dir = i % 4;
      const sent = performance.now();
      client.input([1, duel.KEYS[dir], 0]);
      await viewer.until('the lamp', () => duel.lampLit(viewer, 0, dir), 5000);
      times.push(performance.now() - sent);
      client.input([2, duel.KEYS[dir], 0]);
      await viewer.until('no lamp', () => !duel.lampLit(viewer, 0, dir), 5000);
      await sleep(150);
    }
    return times;
  };
  for (const [i, rate] of [30000, 6000].entries()) {
    const proxy = slowly(rate);
    await new Promise((resolve) => proxy.listen(port + 2 + i, '127.0.0.1', resolve));
    const viewer = await open(server, 'slow', { port: port + 2 + i });
    await sleep(3000);
    const without = await lamps(viewer);
    viewer.listen(true);
    await sleep(4000);
    const withSound = await lamps(viewer);
    const fast = new Map(client.sound.map((block) => [block.at, block.cameAt]));
    const late = viewer.sound.filter((block) => fast.has(block.at)).map((block) => block.cameAt - fast.get(block.at));
    const enough = rate > 12000;
    check(`at ${rate / 1000} KB/s sound delays the picture by 60 ms at most as a rule, by 1 s at worst`, median(withSound) < median(without) + 60 && Math.max(...withSound) < Math.max(...without) + 1000,
          `median ${ms(median(withSound))} for ${ms(median(without))}, longest ${ms(Math.max(...withSound))} for ${ms(Math.max(...without))}`);
    check(enough ? 'and the sound comes whole' : 'and the sound is left out in parts, never late',
          Math.max(...late) < 1000 && (enough ? viewer.sound.every((b, j, all) => j === 0 || b.first || b.at === all[j - 1].at + SAMPLES) : late.length > 0),
          `${viewer.sound.length} blocks, at most ${ms(Math.max(...late))} later than elsewhere`);
    await viewer.close();
    proxy.close();
  }
  await client.close();
}

async function run(server) {
  await alone();
  await server.start();
  const parts = { pages, quiet, song, slow };
  const results = await Promise.allSettled(Object.values(parts).map((part) => part(server)));
  results.forEach(({ reason }, i) => { if (reason) check(`${Object.keys(parts)[i]} went to its end`, false, reason.stack); });
}

await repeat('edge:worker:sound', run, { port, inspectorPort: port + 1, site: SITE, vars: { SAVE_SECONDS: 3 } });
