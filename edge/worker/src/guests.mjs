// guests.mjs - apps that come from another machine, stay for a while and go
// back (doc/cloudflare/instruction_s2.md). The other machine asks, always:
//
//   GET  /m/<name>/guests             what is known of all of them
//   GET  /m/<name>/guests/<id>        of one
//   PUT  /m/<name>/guests/<id>        here it is (a parcel): start it
//   POST /m/<name>/guests/<id>/take   write it, close it and give it back
//   POST /m/<name>/guests/<id>/done   it runs there again: forget it
//
// <id> is made by the other machine, a new one for every stay. An app must not
// run in two places, and any answer may get lost on its way. So every request
// can be repeated with the same result, and the state of a guest and the image
// of the machine it is in (or no longer in) are stored in one transaction.
// Every answer names the state:
//
//   unknown  never heard of (GET only: the other two remember it as done)
//   here     it runs here; `reason`: why it could not be taken just now
//   taken    written and closed here; `take` gives that image
//   lost     it ended here; `take` gives the image it came with, `reason` why
//   refused  it could not be started, and never will under this id
//   done     over; it never runs here again under this id
//
// An answer without a state (503) says nothing: ask again.

const ANSWER_MS = 6000;              // for the machine to start or write an app
const MAGIC = 'FMRBAPP1';
const NO_RESOURCE = -9;              // FMRB_ERR_NO_RESOURCE

export const PARCEL_BYTES = 2 * 1024 * 1024 - 64 * 1024;    // of a row of SQLite
export const GUEST_ID = /^[0-9a-f]{16}$/;

// A parcel: the magic, the lengths of the three parts (u32, little endian),
// the parts, and "." at the end, where a reader can see that it is whole. The
// first part is JSON about the rest ("" in a PUT).
export function pack(about, attributes, image) {
  const parts = [new TextEncoder().encode(about), attributes, image];
  const out = new Uint8Array(20 + parts.reduce((sum, part) => sum + part.length, 0) + 1);
  const view = new DataView(out.buffer);
  out.set(new TextEncoder().encode(MAGIC));
  let at = 20;
  parts.forEach((part, i) => {
    view.setUint32(8 + 4 * i, part.length, true);
    out.set(part, at);
    at += part.length;
  });
  out[at] = 0x2E;
  return out;
}

// null: it is not one, or not whole.
export function unpack(bytes) {
  if (bytes.length < 21 || new TextDecoder().decode(bytes.subarray(0, 8)) !== MAGIC) return null;
  const view = new DataView(bytes.buffer, bytes.byteOffset);
  const sizes = [8, 12, 16].map((at) => view.getUint32(at, true));
  if (20 + sizes[0] + sizes[1] + sizes[2] + 1 !== bytes.length || bytes.at(-1) !== 0x2E) return null;
  let at = 20;
  const [about, attributes, image] = sizes.map((size) => bytes.subarray(at, at += size));
  return { about: new TextDecoder().decode(about), attributes, image };
}

const nameOf = (attributes) =>
  /^app_screen_name = "(.*)"$/m.exec(new TextDecoder().decode(attributes))?.[1] || '?';

export class Guests {
  // object: the MachineObject.
  constructor(object) {
    this.object = object;
    this.store = object.store;
    this.turn = Promise.resolve();
  }

  // One after the other. `act` returns { status, json } or { status, bytes }.
  request(act) {
    const result = this.turn.then(act);
    this.turn = result.catch(() => {});
    return result;
  }

  // Without starting the machine.
  list() { return { guests: this.store.guests().map((guest) => this.told(guest)) }; }

  one(id) {
    const guest = this.store.guest(id);
    return guest ? this.told(guest) : { state: 'unknown' };
  }

  told({ id, name, state, reason, arrived_at: arrivedAt }) {
    const { machine } = this.object;
    if (state === 'here') {
      if (machine ? this.ended(machine, this.store.guest(id)) : !this.object.canResume()) {
        [state, reason] = ['lost', 'it is not running there any more'];
      }
    }
    return { id, name, state, reason, arrivedAt };
  }

  // An app that is being written has closed, but is not lost.
  ended(machine, { pid, gen }) {
    const asked = machine.guestAsked() && machine.module._fmrb_edge_guest_pid() === pid;
    return !asked && !machine.appLives({ pid, gen });
  }

  // In the transaction of every save.
  look(machine) {
    for (const guest of this.store.guests()) {
      if (guest.state === 'here' && this.ended(machine, guest)) this.store.setGuest(guest.id, 'lost', 'it was closed there');
    }
  }

  // The machine was started afresh.
  loseAll(reason) {
    const here = this.store.guests().filter(({ state }) => state === 'here');
    if (here.length > 0) this.store.loseGuests(here.map(({ id }) => id), reason);
  }

  put(id, bytes) {
    return this.request(async () => {
      const known = this.store.guest(id);
      if (known) return { status: known.state === 'here' ? 200 : 409, json: this.told(known) };
      const parcel = unpack(bytes);
      if (!parcel) return { status: 400, json: { state: 'unknown', reason: 'the parcel is damaged' } };
      const { attributes, image } = parcel;
      const name = nameOf(attributes);

      return this.object.visit(async (machine) => {
        if (!await this.wait(machine, () => machine.booted())) throw new Error('the desktop did not come up');
        if (machine.guestAsked() || !machine.guestIn(id, image, attributes)) {
          return { status: 409, json: { state: 'unknown', reason: 'another app is on its way there' } };
        }
        const answer = await this.answer(machine);
        if (!answer) {
          // It might still come up: this machine is not the one to go on.
          this.object.drop('an app from outside did not start');
          return this.refuse(id, name, 'it did not start in time');
        }
        this.clear(machine, [`/tmp/${id}.ckpt`, `/tmp/${id}.toml`]);
        if (!answer.ok) return this.refuse(id, name, answer.what.replace(`error ${NO_RESOURCE}`, 'no room for another app'));
        const { pid, gen, what: missing } = answer;
        this.object.arrivedAt = Date.now();
        this.object.saveOrDrop(() => this.store.addGuest({ id, name, state: 'here', reason: missing && `not there: ${missing}`, pid, gen }, attributes, image));
        return { status: 200, json: this.one(id) };
      });
    });
  }

  refuse(id, name, reason) {
    this.store.addGuest({ id, name, state: 'refused', reason, pid: -1, gen: 0 });
    return { status: 422, json: this.one(id) };
  }

  take(id) {
    return this.request(async () => {
      const guest = this.store.guest(id);
      if (!guest) return this.finish(id, 'unknown');
      if (guest.state !== 'here') return this.parcel(id);
      if (!this.object.machine && !this.object.canResume()) this.loseAll('the machine there was replaced');
      else {
        const no = await this.object.visit((machine) => this.write(machine, id));
        if (no) return { status: 409, json: { ...this.one(id), reason: no } };
      }
      return this.parcel(id);
    });
  }

  // Has the image written and stored. Returns why not, for now.
  async write(machine, id) {
    const guest = this.store.guest(id);
    if (guest.state !== 'here') return null;        // it ended meanwhile
    if (this.ended(machine, guest)) {
      this.object.saveOrDrop();                     // look() finds it
      return null;
    }
    // A request that was not answered in time is still there.
    if (!machine.guestAsked()) {
      if (machine.appStopped(guest)) return 'it is behind a full-screen app there';
      machine.guestOut(guest);
    } else if (machine.module._fmrb_edge_guest_pid() !== guest.pid) {
      return 'another app is on its way there';
    }
    const answer = await this.answer(machine);
    if (!answer) return 'it has not answered yet';
    if (!answer.ok) {
      machine.guestForget();
      if (machine.appLives(guest)) return answer.what;
      this.object.saveOrDrop();
      return null;
    }
    const attributesPath = answer.what.replace(/\.ckpt$/, '.toml');
    const image = machine.readFile(answer.what);
    const attributes = machine.readFile(attributesPath);
    this.clear(machine, [answer.what, attributesPath]);
    this.object.saveOrDrop(() => this.store.takeGuest(id, attributes, image));
    return null;
  }

  // What it takes along, or that there is nothing.
  parcel(id) {
    const { state, reason, name, attributes, image } = this.store.guest(id, true);
    if (!image) return { status: 409, json: { state, reason } };
    return { status: 200, bytes: pack(JSON.stringify({ state, reason, name }), attributes, image) };
  }

  done(id) {
    return this.request(async () => {
      const guest = this.store.guest(id);
      if (guest?.state === 'here') return { status: 409, json: this.told(guest) };
      return this.finish(id, 'done');
    });
  }

  finish(id, state) {
    this.store.endGuest(id);
    return { status: 200, json: { state } };
  }

  answer(machine) { return this.wait(machine, () => machine.guestAnswer()); }

  // What look() gives once it is not false or null; null: it was not in time.
  async wait(machine, look) {
    for (const end = Date.now() + ANSWER_MS; Date.now() < end; await scheduler.wait(10)) {
      if (this.object.machine !== machine) throw new Error('the machine was started anew meanwhile');
      const found = look();
      if (found) return found;
    }
    return null;
  }

  clear(machine, files) {
    machine.guestForget();
    for (const file of files) machine.removeFile(file);
  }
}
