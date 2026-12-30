// client.mjs - a viewer without a browser, for test.mjs and measure.mjs.

import fs from 'node:fs';
import zlib from 'node:zlib';
import { HEADER_BYTES, drawBody, frameHeader } from '../src/frames.mjs';
import { KIND_SOUND, readBlock } from '../src/sound.mjs';

export const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

export const KEY = { enter: 40, escape: 41, backspace: 42, space: 44, right: 79, left: 80 };

const GREEN = 0xFF00FF00;            // as the pixels are, ABGR
const EDITOR_LABEL = [16, 90, 40, 12];

export class Client {
  // ackDelay: ms between a picture and its ack; Infinity: never.
  // port: of something in front of the server.
  static async open(server, name, { ackDelay = 0, port = server.port } = {}) {
    const client = new Client();
    client.ackDelay = ackDelay;
    client.screen = {};
    client.told = [];                // the JSON messages
    client.pictures = 0;
    client.bytes = 0;
    client.sound = [];               // blocks, as readBlock() has them, with cameAt
    client.soundBytes = 0;
    client.waiting = new Set();
    client.openedAt = performance.now();
    client.ws = new WebSocket(`ws://127.0.0.1:${port}/m/${name}/ws`);
    client.ws.binaryType = 'arraybuffer';
    client.closed = new Promise((resolve) => { client.ws.onclose = resolve; });
    client.ws.onmessage = (ev) => client.receive(ev.data);
    await new Promise((resolve, reject) => {
      client.ws.onopen = resolve;
      client.ws.onerror = () => reject(new Error('no WebSocket'));
    });
    return client;
  }

  receive(data) {
    if (typeof data === 'string') {
      this.told.push(JSON.parse(data));
    } else if (new Uint8Array(data)[0] === KIND_SOUND) {
      this.hear(new Uint8Array(data));
    } else {
      const bytes = new Uint8Array(data);
      const header = frameHeader(bytes);
      drawBody(this.screen, header, header.deflated ? zlib.inflateRawSync(bytes.subarray(HEADER_BYTES)) : bytes.subarray(HEADER_BYTES));
      this.pictures++;
      this.bytes += bytes.length;
      this.pictureAt = performance.now();
      const ack = () => this.send({ t: 'ack', n: header.capture });
      if (this.ackDelay === 0) ack();
      else if (this.ackDelay !== Infinity) setTimeout(ack, this.ackDelay);
    }
    for (const check of [...this.waiting]) check();
  }

  // As page.mjs says it, half as often as blocks come.
  hear(bytes) {
    const cameAt = performance.now();
    this.soundBytes += bytes.length;
    readBlock(bytes, (body) => zlib.inflateRawSync(body)).then((block) => {
      this.sound.push({ ...block, cameAt });
    });
    if (this.ackDelay === Infinity) return;
    this.unheard = (this.unheard || 0) + 1;
    if (this.unheard < 2) return;
    const n = this.unheard;
    this.unheard = 0;
    setTimeout(() => this.send({ t: 'heard', n }), this.ackDelay);
  }

  listen(on) { this.send({ t: 'sound', on }); }

  send(message) { if (this.ws.readyState === WebSocket.OPEN) this.ws.send(JSON.stringify(message)); }

  // Until test() is true, looked at with every message.
  until(what, test, ms = 15000) {
    if (test()) return Promise.resolve();
    return new Promise((resolve, reject) => {
      const done = (fn, value) => { clearTimeout(timer); this.waiting.delete(check); fn(value); };
      const check = () => { if (test()) done(resolve); };
      const timer = setTimeout(() => done(reject, new Error('waited in vain for: ' + what)), ms);
      this.waiting.add(check);
    });
  }

  // The next JSON message of a kind after now.
  async next(t, test = () => true, ms) {
    const from = this.told.length;
    const find = () => this.told.slice(from).find((m) => m.t === t && test(m));
    await this.until(t, find, ms);
    return find();
  }

  async ask(t, answer = t) {
    const next = this.next(answer);
    this.send({ t });
    return next;
  }

  async running() {
    const state = () => this.told.findLast((m) => m.t === 'state');
    await this.until('a running machine', () => state()?.state === 'running' && this.pictures > 0);
    return state();
  }

  // Until the desktop has its icons: the label below the editor's.
  desktop() {
    return this.until('the desktop', () => this.screen.width === 426 &&
      this.cut(EDITOR_LABEL).filter((p) => p === GREEN).length > 40);
  }

  input(...events) { this.send({ t: 'in', e: events }); }

  async key(code, mod = 0) {
    this.input([1, code, mod]);
    await sleep(25);
    this.input([2, code, mod]);
    await sleep(25);
  }

  // Letters, digits, spaces and newlines.
  async type(text) {
    for (const c of text) {
      if (c === ' ') await this.key(KEY.space);
      else if (c === '\n') await this.key(KEY.enter);
      else if (c >= '1' && c <= '9') await this.key(30 + c.charCodeAt(0) - 49);
      else await this.key(4 + c.charCodeAt(0) - 97);
    }
  }

  async click(x, y) {
    this.input([4, x, y]);
    await sleep(60);
    this.input([3, x, y, 1, 1]);
    await sleep(60);
    this.input([3, x, y, 1, 0]);
    await sleep(60);
  }

  // Until the picture has been the same for `ms`; clocks and cursors that blink
  // are left out by comparing only `area` (x, y, width, height).
  async still(area, ms = 400) {
    let last = this.cut(area);
    let since = performance.now();
    while (performance.now() - since < ms) {
      await sleep(40);
      const now = this.cut(area);
      if (!same(last, now)) { last = now; since = performance.now(); }
    }
    return last;
  }

  cut([x, y, width, height]) {
    const out = new Uint32Array(width * height);
    for (let row = 0; row < height; row++) {
      const at = (y + row) * this.screen.width + x;
      out.set(this.screen.pixels.subarray(at, at + width), row * width);
    }
    return out;
  }

  async close() {
    this.ws.close();
    await this.closed;
  }

  // The picture as a PNG file.
  savePng(file) {
    const { width, height, pixels } = this.screen;
    const rows = Buffer.alloc(height * (1 + width * 3));
    for (let i = 0; i < pixels.length; i++) {
      const at = Math.floor(i / width) * (1 + width * 3) + 1 + (i % width) * 3;
      rows[at] = pixels[i] & 0xFF;
      rows[at + 1] = (pixels[i] >> 8) & 0xFF;
      rows[at + 2] = (pixels[i] >> 16) & 0xFF;
    }
    const chunk = (type, data) => {
      const body = Buffer.concat([Buffer.from(type), data]);
      const out = Buffer.alloc(body.length + 8);
      out.writeUInt32BE(data.length, 0);
      body.copy(out, 4);
      out.writeUInt32BE(zlib.crc32(body), body.length + 4);
      return out;
    };
    const head = Buffer.from([0, 0, 0, 0, 0, 0, 0, 0, 8, 2, 0, 0, 0]);
    head.writeUInt32BE(width, 0);
    head.writeUInt32BE(height, 4);
    fs.writeFileSync(file, Buffer.concat([Buffer.from('\x89PNG\r\n\x1a\n', 'latin1'),
      chunk('IHDR', head), chunk('IDAT', zlib.deflateSync(rows)), chunk('IEND', Buffer.alloc(0))]));
  }
}

export function same(a, b) {
  return a.length === b.length && a.every((v, i) => v === b[i]);
}
