// machine.mjs - one machine: the wasm module with its files, started from the
// beginning or from an image (image.mjs). Nothing here is Node's or a
// Worker's own; who calls pump(), and when, is up to the host
// (edge/tools/host.js for Node).
//
//   const machine = await Machine.boot({ createModule, wasmModule, pack });
//   const machine = await Machine.resume({ createModule, wasmModule, image });
//   machine.pump(50); wait = machine.nextMs(); image = machine.save();
//
//   createModule  what core.js exports
//   wasmModule    core.wasm as a WebAssembly.Module
//   pack          the storage at first boot (edge/tools/pack.rb), a Uint8Array
//   files         more files for a first boot, over the pack's: anything that
//                 gives { path, kind: 'f' or 'd', data }, a directory first
//   moduleOptions more for Emscripten's Module (print, onExit, onAbort, ...)

import { livePages, putPages, takePages } from './image.mjs';

// The identity of a build: edge/tools/stamp.rb hashes core.wasm and core.js
// into a custom section of core.wasm.
export function buildId(wasmModule) {
  const sections = WebAssembly.Module.customSections(wasmModule, 'fmrb_build');
  if (sections.length !== 1) throw new Error('edge: core.wasm carries no build id');
  return new TextDecoder().decode(sections[0]);
}

export class Machine {
  static async create({ createModule, wasmModule, moduleOptions = {} }) {
    const machine = new Machine();
    machine.build = buildId(wasmModule);
    machine.module = await createModule({
      ...moduleOptions,
      noInitialRun: true,
      instantiateWasm: (imports, done) => {
        WebAssembly.instantiate(wasmModule, imports).then((instance) => done(instance));
        return {};
      },
    });
    machine.edge = machine.module.fmrbEdge;
    return machine;
  }

  static async boot(options) {
    const machine = await Machine.create(options);
    machine.unpack(options.pack);
    for (const file of options.files || []) machine.unpack(packOne(file));
    // Creates the first tasks and leaves with the runtime alive.
    machine.edge.main(options.args || []);
    return machine;
  }

  static async resume(options) {
    const { image } = options;
    // Before anything is made of it: a stack of another build is not a stack.
    if (image.build !== buildId(options.wasmModule)) {
      throw new Error('edge image: it is of another build of the machine');
    }
    const machine = await Machine.create(options);
    if (!machine.edge.grow(image.memoryBytes)) throw new Error('edge image: no memory for it');
    putPages(machine.edge.memory(), image.pages);
    machine.edge.stackRestore(image.stack);
    // The time since the save did not pass for the machine.
    machine.module._fmrb_edge_resumed();
    return machine;
  }

  pump(maxMs) { this.module._fmrb_edge_pump(maxMs); }

  // ms until pump() has to be called again; 0 now, negative: only for input.
  nextMs() { return this.module._fmrb_edge_next_ms(); }

  // The programs that are in a long `sleep`, or were in one
  // (edge/backend/long_sleep_edge.c). When the first has to wake, in ms as
  // Date.now(), which may have gone by; null: nobody sleeps until a time.
  sleepUntil() {
    const until = this.module._fmrb_edge_sleep_until();
    return until >= 0 && until <= 8.64e15 ? until : null;
  }

  // How many are awake after one and have not come to the next.
  awake() { return this.module._fmrb_edge_sleep_awake(); }

  // The sound (edge/backend/audio_backend_edge.c): how many samples there were
  // ever, as a u32 that wraps, and the last 16384 of them, number n at n % 16384.
  // The view is good until the next pump.
  soundWritten() { return this.module._fmrb_edge_audio_written() >>> 0; }
  soundRing() {
    const m = this.module;
    return new Int16Array(m.HEAPU8.buffer, m._fmrb_edge_audio_ring(), m._fmrb_edge_audio_ring_samples());
  }

  // Whether somebody listens: the samples then come in smaller pieces.
  soundHeard(on) { this.module._fmrb_edge_audio_heard(on ? 1 : 0); }

  // The machine as an image. Between two pumps only.
  save() { return { ...this.header(), pages: takePages(this.edge.memory()) }; }

  // The same in parts, for a host without the memory for a copy: what is not
  // in the pages, and the pages as [index, view]. Nothing of the machine may be
  // called between the two.
  header() {
    if (!this.edge.atRest()) throw new Error('edge: the machine is not at rest');
    return { build: this.build, memoryBytes: this.edge.memory().length, stack: this.edge.stackSave() };
  }

  pages() { return livePages(this.edge.memory()); }

  // What is at `path` and below, a directory before what is in it:
  // [{ path, kind: 'f' or 'd', size, mtime }], mtime as a string.
  listFiles(path) {
    const m = this.module;
    return this.withPath(path, (name) => {
      for (let cap = 16384; ; cap *= 2) {
        const buffer = m._malloc(cap);
        if (!buffer) throw new Error('edge: no memory');
        try {
          const length = m._fmrb_edge_file_list(name, buffer, cap);
          if (length < 0) return [];
          if (length > cap) continue;
          const text = new TextDecoder().decode(this.edge.memory().slice(buffer, buffer + length));
          return text.split('\0').slice(0, -1).map((line) => {
            const [, kind, size, mtime, entry] = /^(.) (\d+) (\S+) ([^]*)$/.exec(line);
            return { path: entry, kind, size: Number(size), mtime };
          });
        } finally {
          m._free(buffer);
        }
      }
    });
  }

  // A file of the machine's storage (a path as an app writes it), or null.
  readFile(path) {
    const m = this.module;
    return this.withPath(path, (name) => {
      const size = m._fmrb_edge_file_size(name);
      if (size < 0) return null;
      const buffer = m._malloc(size + 1);
      try {
        const got = m._fmrb_edge_file_read(name, buffer, size);
        return got < 0 ? null : this.edge.memory().slice(buffer, buffer + got);
      } finally {
        m._free(buffer);
      }
    });
  }

  removeFile(path) { return this.withPath(path, (name) => this.module._fmrb_edge_file_remove(name)) === 0; }

  // Whether the desktop is there, after a start from the beginning.
  booted() { return this.module._fmrb_edge_booted() !== 0; }

  // Apps that come from another machine and go back (edge/backend/guests_edge.c).
  // One request at a time: guestIn() or guestOut(), pump() until guestAnswer()
  // is not null, guestForget().

  // image, attributes: what doc/checkpoint has as <name>.ckpt and <name>.toml.
  guestIn(name, image, attributes) {
    const path = `/tmp/${name}.ckpt`;
    const files = [[`/tmp/${name}.toml`, attributes], [path, image]];
    for (const [file, data] of files) this.unpack(packOne({ path: file, kind: 'f', data }));
    return this.withPath(path, (at) => this.module._fmrb_edge_guest_in(at)) === 0;
  }

  guestOut({ pid, gen }) { return this.module._fmrb_edge_guest_out(pid, gen) === 0; }

  // Whether a request has not been forgotten, answered or not.
  guestAsked() { return this.module._fmrb_edge_guest_status() !== 0; }

  // { ok, what, pid, gen }: `what` is why not, the image's path (out) or the
  // methods that the program calls and this build has not (in).
  guestAnswer() {
    const m = this.module;
    const status = m._fmrb_edge_guest_status();
    if (status < 2) return null;
    const memory = this.edge.memory();
    const from = m._fmrb_edge_guest_what();
    const what = new TextDecoder().decode(memory.slice(from, memory.indexOf(0, from)));
    return { ok: status === 2, what, pid: m._fmrb_edge_guest_pid(), gen: m._fmrb_edge_guest_gen() >>> 0 };
  }

  guestForget() { this.module._fmrb_edge_guest_forget(); }

  appLives({ pid, gen }) { return this.module._fmrb_edge_app_lives(pid, gen) !== 0; }

  // Behind a full-screen app.
  appStopped({ pid }) { return this.module._fmrb_edge_app_stopped(pid) !== 0; }

  // Whether an app runs.
  anyApp() { return this.module._fmrb_edge_any_user_app() !== 0; }

  unpack(pack) {
    this.withBytes(pack, (ptr, length) => {
      if (this.module._fmrb_edge_unpack(ptr, length) < 0) throw new Error('edge: the storage pack is damaged');
    });
  }

  withPath(path, fn) { return this.withBytes(new TextEncoder().encode(path + '\0'), fn); }

  withBytes(bytes, fn) {
    const ptr = this.module._malloc(bytes.length || 1);
    if (!ptr) throw new Error('edge: no memory');
    try {
      this.edge.memory().set(bytes, ptr);
      return fn(ptr, bytes.length);
    } finally {
      this.module._free(ptr);
    }
  }
}

// A pack of one entry (edge/backend/files_edge.c).
function packOne({ path, kind, data = new Uint8Array(0) }) {
  const name = new TextEncoder().encode('flash' + path);
  const out = new Uint8Array(8 + 9 + name.length + data.length);
  const view = new DataView(out.buffer);
  out.set(new TextEncoder().encode('FMRBPAK1' + kind), 0);
  view.setUint32(9, name.length, true);
  view.setUint32(13, data.length, true);
  out.set(name, 17);
  out.set(data, 17 + name.length);
  return out;
}
