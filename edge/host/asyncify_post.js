// asyncify_post.js - linked into core.js (--post-js, edge/CMakeLists.txt):
// what saving the machine and resuming it in another process needs from the
// inside of Emscripten's runtime. It runs once, before main().
//
// Asyncify notes with every suspended stack the function it has to call to
// rewind it, as a number, and keeps the table from numbers to functions in
// JavaScript, filled in the order of first use. The numbers are in linear
// memory, so they come back with an image, but in a new process the table is
// empty. Here every function that can be in it (the wasm exports: a call into
// wasm from JavaScript always goes through one, the first call of a fiber
// through dynCall_vi) gets its number beforehand, in the order of the
// module's export section, which is fixed for one build.
//
// The names below are Emscripten's own. If a version of it differs, creating
// the module fails here instead of a resume going wrong later.
(() => {
  const need = (ok, what) => {
    if (!ok) throw new Error('edge: this Emscripten differs from the one this was written for: ' + what);
  };
  need(typeof Asyncify === 'object' && typeof Fibers === 'object', 'Asyncify or Fibers');
  need(Asyncify.callstackFuncToId instanceof Map && Asyncify.callStackIdToFunc instanceof Map &&
       Asyncify.funcWrappers instanceof Map, "Asyncify's tables");
  need(Asyncify.callstackFuncToId.size === 0 && Asyncify.callStackId === 0, 'a stack was unwound before main()');
  need(Array.isArray(Asyncify.exportCallStack) && Asyncify.State?.Normal === 0, "Asyncify's state");
  need('nextFiber' in Fibers && 'trampolineRunning' in Fibers, "Fibers' state");
  need(typeof growMemory === 'function' && typeof stackSave === 'function' &&
       typeof stackRestore === 'function' && typeof callMain === 'function', 'runtime functions');
  need(noExitRuntime === true, 'the runtime would exit when a call returns');

  for (const func of Asyncify.funcWrappers.keys()) Asyncify.getCallStackId(func);
  const known = Asyncify.callStackId;
  need(known > 0 && Asyncify.callStackIdToFunc.size === known, 'numbering the exports');

  Module['fmrbEdge'] = {
    main: (args) => callMain(args),
    // Nothing is half way between two stacks, and no function got a number
    // that another process would not give it.
    atRest: () => Asyncify.state === Asyncify.State.Normal && Asyncify.exportCallStack.length === 0 &&
                  !Fibers.trampolineRunning && !Fibers.nextFiber && Asyncify.callStackId === known,
    stackSave: () => stackSave(),
    stackRestore: (sp) => stackRestore(sp),
    grow: (bytes) => wasmMemory.buffer.byteLength >= bytes || growMemory(bytes) === 1,
    memory: () => new Uint8Array(wasmMemory.buffer),
  };
})();
