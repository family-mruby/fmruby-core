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
//   moduleOptions more for Emscripten's Module (print, onExit, onAbort, ...)

import { putPages, takePages } from './image.mjs';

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
    machine.withBytes(options.pack, (ptr, length) => {
      if (machine.module._fmrb_edge_unpack(ptr, length) < 0) throw new Error('edge: the storage pack is damaged');
    });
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

  // Between two pumps only.
  save() {
    if (!this.edge.atRest()) throw new Error('edge: the machine is not at rest');
    const memory = this.edge.memory();
    return {
      build: this.build,
      memoryBytes: memory.length,
      stack: this.edge.stackSave(),
      pages: takePages(memory),
    };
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
