// server.mjs - the Worker in a local workerd, by way of wrangler dev, for
// dev.mjs, test.mjs and measure.mjs. No Cloudflare account is used, nothing is
// sent about its use, and it listens on 127.0.0.1 only.

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const WORKER = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const BUILD = path.resolve(WORKER, '../build');
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

export class Server {
  // state: where workerd keeps the Durable Objects' storage.
  constructor({ port, inspectorPort, state, vars = {}, output = 'ignore' }) {
    Object.assign(this, { port, inspectorPort, state, vars, output });
    this.base = `http://127.0.0.1:${port}`;
  }

  async start() {
    const args = [path.join(WORKER, 'node_modules/wrangler/bin/wrangler.js'), 'dev', '--local',
      '--ip', '127.0.0.1', '--port', String(this.port), '--persist-to', this.state,
      '--inspector-ip', '127.0.0.1', '--inspector-port', String(this.inspectorPort),
      '--show-interactive-dev-session=false'];
    for (const [name, value] of Object.entries(this.vars)) args.push('--var', `${name}:${value}`);
    // A process group of its own, so that stop() reaches workerd as well.
    this.child = spawn(process.execPath, args, {
      cwd: WORKER, detached: true, stdio: ['ignore', this.output, this.output],
      env: { ...process.env, WRANGLER_SEND_METRICS: 'false', WRANGLER_HIDE_BANNER: 'true',
             CLOUDFLARE_CF_FETCH_ENABLED: 'false', CI: '1',
             // No recording of every call and message, which takes time as well.
             X_LOCAL_OBSERVABILITY: 'false', X_LOCAL_EXPLORER: 'false',
             // Its logs and notes stay in the build directory.
             XDG_CONFIG_HOME: path.join(BUILD, 'wrangler') },
    });
    this.exited = new Promise((resolve) => this.child.once('exit', resolve));
    let gone = false;
    this.exited.then(() => { gone = true; });
    for (let i = 0; i < 300; i++) {
      if (gone) throw new Error('wrangler dev ended');
      const ok = await fetch(this.base + '/').then((r) => r.ok, () => false);
      if (ok) return this;
      await sleep(100);
    }
    await this.stop();
    throw new Error('wrangler dev did not answer');
  }

  // signal: SIGTERM, or SIGKILL for workerd ending in the middle of its work.
  async stop(signal = 'SIGTERM') {
    try {
      process.kill(-this.child.pid, signal);
    } catch {
      return;
    }
    await Promise.race([this.exited, sleep(5000)]);
    try {
      process.kill(-this.child.pid, 'SIGKILL');
    } catch {
      // gone as it should be
    }
    for (let i = 0; i < 50 && this.pids().length > 0; i++) await sleep(100);
  }

  // The processes of the group: [pid, name].
  pids() {
    const found = [];
    for (const entry of fs.readdirSync('/proc')) {
      if (!/^\d+$/.test(entry)) continue;
      try {
        const stat = fs.readFileSync(`/proc/${entry}/stat`, 'utf8');
        const [, name, rest] = /^\d+ \((.*)\) (.*)$/s.exec(stat);
        const [status, , group] = rest.split(' ');
        if (Number(group) === this.child.pid && status !== 'Z') found.push([Number(entry), name]);
      } catch {
        // it ended meanwhile
      }
    }
    return found;
  }

  // The files of the Durable Objects, for looking into them or changing them
  // while the server is down.
  databases() {
    return fs.readdirSync(this.state, { recursive: true })
      .filter((file) => file.includes('MachineObject') && file.endsWith('.sqlite') && !file.includes('metadata'))
      .map((file) => path.join(this.state, file));
  }
}
