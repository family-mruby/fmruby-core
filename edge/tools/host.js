// host.js - run an edge module (wasm without threads) under Node.js: call
// fmrb_edge_pump() when it asks to be called (hosted/port/port_fiber.h).
//
//   const { EdgeHost } = require('./host.js');
//   const host = await EdgeHost.start('edge/build/core.js', { stopClock: true });
//   ... host.wake() after writing input, host.stop() ...
//
// Options:
//   maxPumpMs   the time one pump may take (default 50)
//   stopClock   Date.now() and performance.now() stand still while wasm runs,
//               as on a Cloudflare Worker between two I/O events
//   args        main()'s arguments
'use strict';

const path = require('path');

class EdgeHost {
  static async start(file, opts = {}) {
    const host = new EdgeHost(opts);
    const create = require(path.resolve(file));
    host.exited = new Promise((resolve) => { host.resolveExit = resolve; });
    // main() creates the first tasks and leaves with the runtime alive.
    await host.asWasm(() => create({
      arguments: opts.args || [],
      onExit: (code) => { host.stop(); host.resolveExit(code); },
      onAbort: (what) => { host.aborted = String(what); },
      preRun: (m) => { host.module = m; },
    }));
    host.schedule(0);
    return host;
  }

  constructor(opts) {
    this.maxPumpMs = opts.maxPumpMs || 50;
    this.stopClock = !!opts.stopClock;
    this.pumps = 0;
    this.longestPumpMs = 0;
    this.pumpMs = 0;                  // time spent in pumps so far
    this.timer = null;
    this.stopped = false;
    this.aborted = null;
  }

  // Run fn with the clock standing still, when that is asked for.
  asWasm(fn) {
    if (!this.stopClock) return fn();
    const dateNow = Date.now;
    const perfNow = performance.now;
    const d = dateNow.call(Date);
    const p = perfNow.call(performance);
    Date.now = () => d;
    performance.now = () => p;
    try {
      return fn();
    } finally {
      Date.now = dateNow;
      performance.now = perfNow;
    }
  }

  pump() {
    const m = this.module;
    const t0 = process.hrtime.bigint();
    this.asWasm(() => m._fmrb_edge_pump(this.maxPumpMs));
    const ms = Number(process.hrtime.bigint() - t0) / 1e6;
    this.pumps++;
    this.pumpMs += ms;
    if (ms > this.longestPumpMs) this.longestPumpMs = ms;
    return m._fmrb_edge_next_ms();
  }

  schedule(wait) {
    if (this.stopped) return;
    const run = () => {
      this.timer = null;
      let next;
      try {
        next = this.pump();
      } catch (e) {
        this.stop();
        if (e && e.name === 'ExitStatus') return;
        this.aborted = this.aborted || String(e && e.stack || e);
        console.error('edge: ' + this.aborted);
        this.resolveExit(134);
        return;
      }
      this.schedule(next);
    };
    if (wait < 0) return;               // nothing waits for the time to pass
    if (wait === 0) this.timer = { immediate: setImmediate(run) };
    else this.timer = { timeout: setTimeout(run, wait) };
  }

  // Input has arrived: call at once instead of at the next timeout.
  wake() {
    this.cancel();
    this.schedule(0);
  }

  cancel() {
    if (!this.timer) return;
    if (this.timer.immediate) clearImmediate(this.timer.immediate);
    if (this.timer.timeout) clearTimeout(this.timer.timeout);
    this.timer = null;
  }

  stop() {
    this.stopped = true;
    this.cancel();
  }
}

module.exports = { EdgeHost };
