// browser.mjs - headless Chromium for sound.mjs, by way of its debugging
// protocol. It never makes a sound (--mute-audio), and has a profile of its own
// that goes away with it.
//
// CHROME names the program; else the newest headless shell that Playwright has
// put into ~/.cache is taken.

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

export function findChrome() {
  if (process.env.CHROME) return process.env.CHROME;
  const cache = path.join(os.homedir(), '.cache/ms-playwright');
  if (!fs.existsSync(cache)) return null;
  return fs.readdirSync(cache).filter((name) => name.startsWith('chromium_headless_shell-')).sort().reverse()
    .flatMap((name) => fs.globSync(path.join(cache, name, '*/chrome-headless-shell')))[0] || null;
}

export class Browser {
  static async start(program) {
    const browser = new Browser();
    browser.profile = fs.mkdtempSync(path.join(os.tmpdir(), 'fmrb-edge-browser-'));
    browser.child = spawn(program, ['--headless', '--mute-audio', '--no-first-run', '--no-sandbox',
      '--remote-debugging-address=127.0.0.1', '--remote-debugging-port=0', `--user-data-dir=${browser.profile}`, 'about:blank'],
    { stdio: ['ignore', 'ignore', 'pipe'] });
    browser.exited = new Promise((resolve) => browser.child.once('exit', resolve));
    const url = await new Promise((resolve, reject) => {
      let text = '';
      browser.child.stderr.on('data', (data) => {
        text += data;
        const found = /listening on (ws:\S+)/.exec(text);
        if (found) resolve(found[1]);
      });
      browser.child.once('error', reject);
      browser.exited.then(() => reject(new Error('Chromium ended: ' + text)));
    });
    browser.ws = new WebSocket(url);
    browser.calls = new Map();
    browser.pages = new Map();       // session -> Page
    browser.ws.onmessage = ({ data }) => {
      const m = JSON.parse(data);
      if (!m.id) return browser.pages.get(m.sessionId)?.event(m);
      const { resolve, reject } = browser.calls.get(m.id);
      browser.calls.delete(m.id);
      if (m.error) reject(new Error(m.error.message)); else resolve(m.result);
    };
    await new Promise((resolve) => { browser.ws.onopen = resolve; });
    return browser;
  }

  call(method, params = {}, sessionId = undefined) {
    const id = this.last = (this.last || 0) + 1;
    return new Promise((resolve, reject) => {
      this.calls.set(id, { resolve, reject });
      this.ws.send(JSON.stringify({ id, method, params, sessionId }));
    });
  }

  // before: a script that runs in the page ahead of its own.
  async open(url, before = '') {
    const { targetId } = await this.call('Target.createTarget', { url: 'about:blank', newWindow: true });
    const { sessionId } = await this.call('Target.attachToTarget', { targetId, flatten: true });
    const page = new Page(this, sessionId);
    this.pages.set(sessionId, page);
    await page.call('Page.enable');
    await page.call('Network.enable');
    await page.call('Runtime.enable');
    await page.call('Page.addScriptToEvaluateOnNewDocument', { source: before });
    await page.call('Page.navigate', { url });
    return page;
  }

  async stop() {
    this.child.kill('SIGKILL');
    await this.exited;
    fs.rmSync(this.profile, { recursive: true, force: true, maxRetries: 5 });
  }
}

class Page {
  constructor(browser, session) {
    Object.assign(this, { browser, session, binary: [0, 0, 0], errors: [] });
  }

  call(method, params) { return this.browser.call(method, params, this.session); }

  event({ method, params }) {
    // Binary messages of the WebSocket by their first byte.
    if (method === 'Network.webSocketFrameReceived' && params.response.opcode === 2) {
      this.binary[Buffer.from(params.response.payloadData.slice(0, 4), 'base64')[0]]++;
    }
    if (method === 'Runtime.exceptionThrown') this.errors.push(params.exceptionDetails.exception?.description || params.exceptionDetails.text);
    if (method === 'Runtime.consoleAPICalled' && params.type === 'error') this.errors.push(params.args.map((a) => a.description || a.value).join(' '));
  }

  async run(expression) {
    const { result, exceptionDetails } = await this.call('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
    if (exceptionDetails) throw new Error(exceptionDetails.exception?.description || exceptionDetails.text);
    return result.value;
  }

  // As a person does it: a browser asks for that before there is sound.
  async click(selector) {
    const [x, y] = await this.run(`(() => { const r = document.querySelector('${selector}').getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; })()`);
    for (const type of ['mousePressed', 'mouseReleased']) {
      await this.call('Input.dispatchMouseEvent', { type, x, y, button: 'left', clickCount: 1 });
    }
  }
}
