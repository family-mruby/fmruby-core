// machine_object.mjs - one Family mruby machine as a Durable Object.
//
// The machine runs while somebody watches it: a timer calls pump() when the
// machine asks for it, input calls it at once. When nobody watches, it is saved
// (store.mjs) and every timer is off, so that the Durable Object can leave
// memory with the WebSockets of hidden tabs still open. It continues from the
// image when somebody watches again.
//
// A program in a long `sleep` goes on at its time without anybody watching: the
// time of the first one is the alarm of the Durable Object. The machine then
// runs alone until all that woke sleep again, and is put away (alarm()).
//
// Apps from another machine can stay here (guests.mjs). Their requests run the
// machine without viewers as well (visit()).
//
// Two of the viewers can take the seats of 1P and 2P. As long as one of them is
// taken, only the players are listened to, and it is decided here.
//
// Those who ask for it get the sound as well (sound.mjs), apart from the picture
// and only as fast as they say that it comes.
//
// The clock stands still while this code computes (Workers), so nothing here
// measures how long a call took.

import { DurableObject } from 'cloudflare:workers';
import { deflateRawSync } from 'node:zlib';
import createModule from '../../build/worker/core.mjs';
import wasmModule from '../../build/worker/core.wasm';
import { Machine, buildId } from '../../host/machine.mjs';
import { Frames } from './frames.mjs';
import { Guests } from './guests.mjs';
import { KEY_DOWN, KEY_UP, MOUSE_BUTTON, PAD_BUTTON, PAD_KEYS, SEATS, parseMessage } from './protocol.mjs';
import { Sound } from './sound.mjs';
import { Store } from './store.mjs';

const PUMP_MS = 10;                  // the most one pump may take
const FRAME_MS = 33;                 // the least between two pictures
const LONGEST_WAIT_MS = 1000;        // so that a save is not missed
const SOON_MS = 1000;                // a program that wakes this soon is waited for
const SETTLE_MS = 500;               // for an app that came to get to its `sleep`
const LONGEST_PAUSE_MS = 24 * 3600 * 1000;
const BLOCKS_ON_THEIR_WAY = 8;       // of sound, to a viewer, 50 ms each
const SHORTEST_REST_MS = 1000;       // for a viewer whose connection is too slow for
const LONGEST_REST_MS = 16000;       // the sound; twice as long every time
const EVENTS_PER_PUMP = 32;          // the machine's ring has 256
const EVENTS_WAITING = 2048;

const deflate = (bytes) => deflateRawSync(bytes, { level: 1 });
const deflateSound = (bytes) => deflateRawSync(bytes);

export class MachineObject extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.store = new Store(ctx.storage);
    this.guests = new Guests(this);
    this.saveMs = Math.max(1, Number(env.SAVE_SECONDS) || 60) * 1000;
    this.aloneMs = Math.max(1, Number(env.ALONE_SECONDS) || 20) * 1000;
    this.againMs = Math.max(1, Number(env.AGAIN_SECONDS) || 60) * 1000;
    this.life = crypto.randomUUID();
    this.viewers = new Map();        // WebSocket -> newViewer()
    this.machine = null;
    this.sound = null;
    this.state = 'asleep';
    this.how = null;                 // of the last start
    this.message = null;             // why it stopped
    this.timer = null;
    this.starting = false;
    this.alone = null;               // of a run that nobody watches: { scheduled, from, until, pumps, done }
    this.visits = 0;                 // requests that need the machine running
    this.arrivedAt = 0;              // when the last guest came
    this.justSaved = false;          // nothing has run since
    this.alarmAt = null;             // as it is stored; known from start() on
    this.wakes = null;               // what the viewers were told
    this.input = [];
    this.counts = { pumps: 0, pictures: 0, sent: 0, sound: 0, saves: 0 };
    // After hibernation the WebSockets are still there. Those were hidden tabs,
    // which have no seats: a seat is only kept by who watches.
    for (const ws of ctx.getWebSockets()) this.viewers.set(ws, newViewer(ws.deserializeAttachment()?.seen));
  }

  // ---- the viewers ---------------------------------------------------------

  async fetch() {
    const [client, server] = Object.values(new WebSocketPair());
    this.ctx.acceptWebSocket(server);
    this.see(server, newViewer(false), true);
    return new Response(null, { status: 101, webSocket: client });
  }

  webSocketMessage(ws, data) {
    const m = parseMessage(data);
    const viewer = this.viewers.get(ws);
    if (!m || !viewer) return;
    switch (m.t) {
      case 'in':
        if (this.mayAct(viewer)) this.addInput(viewer, m.e);
        break;
      case 'sit': this.sit(ws, viewer, m.seat); break;
      case 'stand': this.stand(viewer); break;
      case 'ack':
        viewer.ready = true;
        this.sendPicture();
        break;
      case 'sound':
        viewer.listens = m.on && viewer.seen;
        this.listen();
        break;
      case 'heard': viewer.blocks = Math.max(0, viewer.blocks - m.n); break;
      case 'seen': this.see(ws, viewer, m.on); break;
      case 'save': if (this.machine && this.mayAct(viewer)) this.save(); break;
      case 'restart': if (this.mayAct(viewer)) this.restart(); break;
      case 'stats': this.stats().then((stats) => this.send(ws, JSON.stringify(stats))); break;
    }
  }

  webSocketClose(ws, code) {
    this.leave(ws);
    try {
      ws.close(code === 1005 ? 1000 : code);   // the answer, for the page to be done as well
    } catch {
      // it has gone out already, or the connection was cut
    }
  }

  webSocketError(ws) { this.leave(ws); }

  leave(ws) {
    const viewer = this.viewers.get(ws);
    if (!viewer) return;
    this.release(viewer);
    this.viewers.delete(ws);
    this.listen();
    this.update();
  }

  see(ws, viewer, on) {
    if (!on) {
      this.release(viewer);
      viewer.seat = null;
      viewer.listens = false;
      this.listen();
    }
    viewer.seen = on;
    viewer.ready = true;
    viewer.has = 0;                  // the whole picture first
    this.viewers.set(ws, viewer);
    ws.serializeAttachment({ seen: on });
    if (on && this.state === 'stopped') this.state = 'asleep';   // try the last image again
    this.update();
  }

  watched() {
    for (const viewer of this.viewers.values()) if (viewer.seen) return true;
    return false;
  }

  // The machine is told whether anybody listens.
  listen() { this.sound?.listen([...this.viewers.values()].some((viewer) => viewer.listens)); }

  // data: a string or bytes.
  send(ws, data) {
    try {
      ws.send(data);
    } catch {
      // It is closing; webSocketClose() follows.
    }
  }

  // ---- the seats -----------------------------------------------------------

  seats() {
    const taken = new Array(SEATS).fill(false);
    for (const { seat } of this.viewers.values()) if (seat !== null) taken[seat] = true;
    return taken;
  }

  mayAct(viewer) { return viewer.seen && (viewer.seat !== null || !this.seats().includes(true)); }

  sit(ws, viewer, seat) {
    if (!viewer.seen || viewer.seat !== null || this.seats()[seat]) return this.tellState(ws);
    // What anybody holds down was meant for the time before: the others do not
    // act any more, and the player's own keys may be buttons from here on.
    for (const other of this.viewers.values()) if (other.seat === null) this.release(other);
    viewer.seat = seat;
    this.tellState();
  }

  stand(viewer) {
    if (viewer.seat === null) return;
    this.release(viewer);
    viewer.seat = null;
    this.tellState();
  }

  tellAll(message) {
    const text = JSON.stringify(message);
    for (const ws of this.viewers.keys()) this.send(ws, text);
  }

  // To everybody, or to one.
  tellState(only = null) {
    const { state, how, life, message } = this;
    const wakes = this.wakes = this.machine ? this.machine.sleepUntil() : this.alarmAt;
    const all = { t: 'state', state, how, life, message, wakes, viewers: this.viewers.size, seats: this.seats() };
    for (const [ws, { seat }] of this.viewers) {
      if (!only || ws === only) this.send(ws, JSON.stringify({ ...all, seat }));
    }
  }

  // ---- input ---------------------------------------------------------------

  addInput(viewer, events) {
    if (!this.machine || this.input.length + events.length > EVENTS_WAITING) return;
    for (const event of events) {
      const e = this.asPlayer(viewer, event);
      if (!e) continue;
      // What a viewer holds down is let go when it leaves.
      const [type, a, b, c, d] = e;
      if (type === KEY_DOWN) viewer.held.set('k' + a, [KEY_UP, a, 0]);
      else if (type === KEY_UP) viewer.held.delete('k' + a);
      else if (type === PAD_BUTTON && c) viewer.held.set('p' + b, [PAD_BUTTON, a, b, 0]);
      else if (type === PAD_BUTTON) viewer.held.delete('p' + b);
      else if (type === MOUSE_BUTTON && d) viewer.held.set('b' + c, [MOUSE_BUTTON, a, b, c, 0]);
      else if (type === MOUSE_BUTTON) viewer.held.delete('b' + c);
      this.input.push(e);
    }
    this.schedule(0);
  }

  // A player's key as a button, once however long the key repeats. null: nothing
  // to send.
  asPlayer(viewer, e) {
    const [type, code] = e;
    const button = PAD_KEYS.get(code);
    if (viewer.seat === null || button === undefined || (type !== KEY_DOWN && type !== KEY_UP)) return e;
    const down = type === KEY_DOWN;
    return viewer.held.has('p' + button) === down ? null : [PAD_BUTTON, viewer.seat, button, down ? 1 : 0];
  }

  release(viewer) {
    if (this.machine && viewer.held.size > 0) {
      this.input.push(...viewer.held.values());
      if (this.watched()) this.schedule(0);
    }
    viewer.held.clear();
  }

  feed(most) {
    if (this.input.length === 0) return;
    const m = this.machine.module;
    const words = m.HEAPU32;
    const ring = m._fmrb_wasm_input_ring() >> 2;
    const size = m._fmrb_wasm_input_ring_events();
    const at = m._fmrb_wasm_input_wr_ptr() >> 2;
    for (const e of this.input.splice(0, most)) {
      const slot = ring + (words[at] % size) * 5;
      for (let i = 0; i < 5; i++) words[slot + i] = e[i] || 0;
      words[at]++;
    }
  }

  // ---- the machine ---------------------------------------------------------

  busy() { return this.watched() || this.alone !== null || this.visits > 0; }

  canResume() { return this.store.hasImage(buildId(wasmModule)); }

  // Run or rest, as the viewers want it.
  update() {
    if (this.starting) return;       // start() looks again at its end
    if (this.watched()) {
      this.leaveAlone();
      const { tries, last } = this.store.wake();
      if (tries > 0) this.store.putWake({ tries: 0, last });
    }
    if (!this.busy()) {
      if (this.machine) this.rest();
      return;
    }
    if (this.state === 'stopped') return this.tellState();
    if (!this.machine) return void this.start(null);
    this.state = 'running';
    this.tellState();
    this.schedule(0);
  }

  // how: null for the saved image when it can be used, or 'restart'.
  async start(how) {
    this.starting = true;
    this.state = 'starting';
    this.message = null;
    this.tellState();
    try {
      this.alarmAt = await this.ctx.storage.getAlarm();
      const image = how ? null : this.store.image();
      if (image && image.build !== buildId(wasmModule)) {
        how = 'other_build';
      } else if (image) {
        try {
          this.machine = await Machine.resume({ ...this.parts(), image });
          how = 'resume';
        } catch (error) {
          console.error(`the saved image cannot be used: ${error.message}`);
          this.store.keepBroken(String(error.message));
          how = 'damaged';
        }
      }
      if (!this.machine) {
        const pack = await this.env.ASSETS.fetch('https://assets/flash.pack');
        if (!pack.ok) throw new Error('flash.pack: ' + pack.status);
        this.machine = await Machine.boot({
          ...this.parts(), pack: new Uint8Array(await pack.arrayBuffer()), files: this.store.home(),
        });
      }
      this.how = how || 'boot';
      if (this.how !== 'resume') this.guests.loseAll('the machine there was started anew');
      this.state = 'running';
      this.frames = new Frames();
      this.sound = new Sound(this.machine, deflateSound);
      this.listen();
      this.pictureSeq = -1;
      this.pictureAt = 0;
      this.savedAt = Date.now();
      for (const viewer of this.viewers.values()) viewer.has = 0;
    } catch (error) {
      this.stop(error);
    }
    this.starting = false;
    this.update();
  }

  parts() {
    const log = this.env.MACHINE_LOG ? (line) => console.log(line) : () => {};
    return { createModule, wasmModule, moduleOptions: { print: log, printErr: log } };
  }

  schedule(ms) {
    if (this.timer !== null) clearTimeout(this.timer);
    this.timer = setTimeout(() => this.tick(), ms);
  }

  tick() {
    this.timer = null;
    if (!this.machine || !this.busy()) return;
    this.justSaved = false;
    let wait;
    try {
      this.feed(EVENTS_PER_PUMP);
      this.machine.pump(PUMP_MS);
      this.counts.pumps++;
      wait = this.input.length > 0 ? 0 : this.machine.nextMs();
    } catch (error) {
      this.stop(error);
      this.tellState();
      return;
    }
    if (this.alone && this.endAlone()) return;
    if (this.machine.sleepUntil() !== this.wakes) this.tellState();
    this.sendSound();
    const picture = this.sendPicture();
    if (Date.now() - this.savedAt >= this.saveMs) this.save();
    if (wait < 0 || wait > LONGEST_WAIT_MS) wait = LONGEST_WAIT_MS;
    this.schedule(Math.min(wait, picture));
  }

  // The newest picture to every viewer that has shown the one before. Returns
  // the ms until there is one to send that had to wait for its turn.
  sendPicture() {
    if (!this.machine) return Infinity;
    const ready = [...this.viewers].filter(([, viewer]) => viewer.seen && viewer.ready);
    if (ready.length === 0) return Infinity;
    const m = this.machine.module;
    const seq = m._fmrb_wasm_frame_seq();
    if (seq !== this.pictureSeq) {
      const now = Date.now();
      const wait = this.pictureAt + FRAME_MS - now;
      if (wait > 0 && wait <= FRAME_MS) return wait;
      const width = m._fmrb_wasm_frame_width();
      const height = m._fmrb_wasm_frame_height();
      if (width === 0 || height === 0) return Infinity;
      const pixels = new Uint32Array(m.HEAPU32.buffer, m._fmrb_wasm_frame_rgba(), width * height);
      if (this.frames.take(pixels, width, height)) this.counts.pictures++;
      this.pictureSeq = seq;
      this.pictureAt = now;
    }
    for (const [ws, viewer] of ready) {
      const bytes = this.frames.message(viewer.has, deflate);
      if (!bytes) continue;
      viewer.has = this.frames.capture;
      viewer.ready = false;
      this.counts.sent += bytes.length;
      this.send(ws, bytes);
    }
    return Infinity;
  }

  // To everybody who listens. It must not pile up in front of the pictures: when
  // too much is on its way to a viewer, it gets none for a while.
  sendSound() {
    const now = Date.now();
    for (const bytes of this.sound.take()) {
      for (const [ws, viewer] of this.viewers) {
        if (!viewer.listens || now < viewer.restUntil) continue;
        if (viewer.blocks >= BLOCKS_ON_THEIR_WAY) {
          const again = now < viewer.restUntil + LONGEST_REST_MS;
          viewer.restMs = again ? Math.min(viewer.restMs * 2, LONGEST_REST_MS) : SHORTEST_REST_MS;
          viewer.restUntil = now + viewer.restMs;
          continue;
        }
        viewer.blocks++;
        this.counts.sound += bytes.length;
        this.send(ws, bytes);
      }
    }
  }

  // also(): more for the same transaction.
  saveOrThrow(also) {
    this.savedAt = Date.now();
    const { machine } = this;
    const written = this.store.save(machine, () => { also?.(); this.guests.look(machine); });
    this.counts.saves++;
    this.justSaved = true;
    this.setAlarm();
    this.tellAll({ t: 'saved', at: this.savedAt, ...written });
    return written;
  }

  save() {
    try {
      return this.saveOrThrow();
    } catch (error) {
      console.error('saving failed:', error.stack);
      this.tellAll({ t: 'saved', error: String(error.message) });
    }
  }

  // ---- the guests ------------------------------------------------------------

  // Runs the machine for fn(machine), a request that nobody has to watch.
  async visit(fn) {
    this.visits++;
    try {
      if (this.state === 'stopped') this.state = 'asleep';
      this.update();
      while (this.starting) await scheduler.wait(5);
      if (!this.machine) throw new Error(this.message || 'the machine did not start');
      return await fn(this.machine);
    } finally {
      this.visits--;
      if (!this.busy() && this.machine && this.justSaved) this.pause();
      else this.update();
    }
  }

  // For what must not go on in memory if it is not stored.
  saveOrDrop(also) {
    try {
      this.saveOrThrow(also);
    } catch (error) {
      this.drop(error.message);
      throw error;
    }
  }

  // Back to the last image.
  drop(why) {
    this.stop(new Error(why));
    this.state = 'asleep';
  }

  guestList() { return this.guests.list(); }

  // method: GET, PUT, take or done. Returns { status, json } or { status, bytes }.
  async guest(method, id, bytes) {
    try {
      if (method === 'PUT') return await this.guests.put(id, new Uint8Array(bytes));
      if (method === 'take') return await this.guests.take(id);
      if (method === 'done') return await this.guests.done(id);
      return { status: 200, json: this.guests.one(id) };
    } catch (error) {
      console.error(`guest ${method}:`, error.stack);
      return { status: 503, json: { error: String(error.message) } };
    }
  }

  // ---- the programs that sleep ----------------------------------------------

  // The alarm that belongs to the image just saved. `at`: a time that does not
  // come from the machine.
  setAlarm(at = this.nextAlarm()) {
    if (at === this.alarmAt) return;
    this.alarmAt = at;
    if (at === null) this.ctx.storage.deleteAlarm();
    else this.ctx.storage.setAlarm(at);
  }

  nextAlarm() {
    if (this.alone) return this.alarmAt;         // alarm() has set it
    const now = Date.now();
    const toRun = this.machine.awake() > 0 || now - this.arrivedAt < SETTLE_MS;
    const next = toRun ? now : this.machine.sleepUntil();
    if (next === null) return null;
    // While somebody watches, the alarm is for a machine that was lost in the
    // middle of it: every save puts it off.
    return Math.ceil(this.watched() ? Math.max(next, now + 2 * this.saveMs) : next);
  }

  async alarm(info) {
    this.alarmAt = null;
    if (this.watched() || this.starting || this.visits > 0) {
      return this.setAlarm(this.watched() && this.machine && !this.starting ? undefined : Date.now() + 2 * this.saveMs);
    }
    if (!this.machine && !this.canResume()) return;   // of another build: gone
    // Set before anything can go wrong: whatever ends this run in the middle,
    // it is tried again, later every time.
    const { tries, last } = this.store.wake();
    this.store.putWake({ tries: tries + 1, last });
    const from = Date.now();
    this.setAlarm(from + Math.min(this.againMs * 2 ** tries, LONGEST_PAUSE_MS));
    if (this.state === 'stopped') this.state = 'asleep';
    // Until it is put away, for the Durable Object to stay.
    await new Promise((done) => {
      this.alone = { scheduled: info?.scheduledTime ?? from, from, until: from + this.aloneMs, pumps: this.counts.pumps, done };
      this.update();
    });
  }

  // After a pump: whether the run is over, because all that woke sleep again or
  // because it took too long.
  endAlone() {
    const now = Date.now();
    const { scheduled, from, until, pumps } = this.alone;
    const next = this.machine.sleepUntil();
    // Nobody is known to sleep: a guest that has not had its turn may be there.
    this.alone.settled ??= from + (next === null ? SETTLE_MS : 0);
    const atRest = this.machine.awake() === 0 && (next === null || next > now + SOON_MS) &&
      now >= Math.max(this.alone.settled, this.arrivedAt + SETTLE_MS);
    if (this.visits > 0 || (!atRest && now < until)) return false;
    // Too long: the alarm stays where alarm() has put it, for the others too.
    if (atRest) this.leaveAlone();
    const written = this.rest();
    this.store.putWake({
      tries: atRest ? 0 : this.store.wake().tries,
      last: { scheduled, from, to: Date.now(), atRest, pumps: this.counts.pumps - pumps, life: this.life, how: this.how, ...written },
    });
    this.leaveAlone();
    return true;
  }

  leaveAlone() {
    this.alone?.done();
    this.alone = null;
  }

  // Nobody watches: save, and nothing that would keep this object in memory.
  rest() {
    if (!this.pause()) return;
    this.feed(this.input.length);
    return this.save();
  }

  // Whether it was running.
  pause() {
    if (this.timer !== null) clearTimeout(this.timer);
    this.timer = null;
    if (this.state !== 'running') return false;
    this.state = 'asleep';
    return true;
  }

  // The machine broke off (a trap in wasm). It is not saved: the last image is
  // from before.
  stop(error) {
    console.error('the machine stopped:', error?.stack || error);
    if (this.timer !== null) clearTimeout(this.timer);
    this.timer = null;
    this.machine = null;
    this.sound = null;
    this.input = [];
    this.state = 'stopped';
    this.message = String(error?.message || error);
    this.leaveAlone();
  }

  async restart() {
    if (this.starting) return;
    if (this.timer !== null) clearTimeout(this.timer);
    this.timer = null;
    if (this.machine) {
      try {
        this.store.saveHomeOnly(this.machine);
      } catch (error) {
        console.error('/home is as last saved:', error.message);
      }
    }
    this.machine = null;
    this.sound = null;
    this.input = [];
    this.store.dropImage();
    await this.start('restart');
  }

  // Over a viewer's WebSocket, or from the Worker without anybody watching: it
  // does not start the machine.
  async stats() {
    return {
      t: 'stats', id: this.ctx.id.toString(), wakes: await this.ctx.storage.getAlarm(), wake: this.store.wake(), life: this.life, state: this.state, how: this.how, ...this.counts,
      memoryBytes: this.machine ? this.machine.edge.memory().length : 0,
      storedBytes: this.store.bytes(),
    };
  }
}

// has: the number of the picture it was sent last; ready: it has shown that;
// held: what is down -> the event that lets it go; seat: 0, 1 or null; listens:
// wants the sound; blocks: of it, on their way; restMs, restUntil: sendSound().
function newViewer(seen) {
  return {
    seen: !!seen, ready: true, has: 0, held: new Map(), seat: null,
    listens: false, blocks: 0, restMs: SHORTEST_REST_MS, restUntil: 0,
  };
}
