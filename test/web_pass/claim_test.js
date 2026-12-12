// The browser build takes its pass at load (wasm/web/main.js, the block
// between "pass claim: begin" and "pass claim: end"): the URL it opens, that
// it opens it once and closes it, that an expired link opens nothing, and
// what the page says when the door refuses. A fake WebSocket stands in for
// the door; there is no real door here.
//
//   node test/web_pass/claim_test.js
'use strict';
const fs = require('fs');
const path = require('path');

const src = fs.readFileSync(path.join(__dirname, '..', '..', 'wasm', 'web', 'main.js'), 'utf8');
const begin = src.indexOf('// ---- pass claim: begin');
const end = src.indexOf('// ---- pass claim: end ----');
if (begin < 0 || end < 0) throw new Error('the pass claim block is not in main.js');
const lib = new Function(src.slice(begin, end) +
  'return { passDoorUrl, passClaimPlan, claimPassAt, passTroubleText };')();

let failures = 0, checks = 0;
function check(ok, what, detail) {
  checks++;
  if (!ok) { failures++; console.log('FAIL ' + what + (detail !== undefined ? ' -- ' + JSON.stringify(detail) : '')); }
}

// A door: each WebSocket made is kept; the test says what happens to it.
const made = [];
class FakeWS {
  constructor(url) { this.url = url; this.closed = null; made.push(this); }
  close(code) { this.closed = code; }
}
const tick = (ms) => new Promise((r) => setTimeout(r, ms));

(async () => {
  const PASS = 'p4ss-AAAAAAAAAAAAAAAAAAAAAAAA';
  const PAGE = 'pageKEY_-0123456789ab';
  const base = { pass: PASS, page: PAGE, until: 0, nowMs: Date.now(), room: false, refused: false,
                 locator: 'ws/router.example.org:7443', protocol: 'https:' };

  // The URL: the one zp_ws_emscripten.c builds for the same locator.
  check(lib.passDoorUrl('ws/router.example.org:7443', 'https:', PASS, PAGE) ===
        `wss://router.example.org:7443/?pass=${PASS}&page=${PAGE}&door=1`, 'the URL the link opens');
  check(lib.passDoorUrl('ws/router.example.org:7443', 'https:', 'a b+', '') ===
        'wss://router.example.org:7443/?pass=a%20b%2B&door=1', 'pass encoded; no page key, no page=');
  check(lib.passDoorUrl('ws/router.example.org:7443', 'http:', PASS, PAGE) === '', 'http: no pass is sent');
  for (const l of ['ws/localhost:7449', 'ws/127.0.0.1:7449', 'ws/[::1]:7449', 'ws/x.localhost:1']) {
    check(lib.passDoorUrl(l, 'https:', PASS, PAGE) === '', 'loopback: no pass is sent (' + l + ')');
  }
  check(lib.passDoorUrl('', 'https:', PASS, PAGE) === '', 'no router');

  // The plan.
  check(lib.passClaimPlan(base).url === lib.passDoorUrl(base.locator, 'https:', PASS, PAGE), 'plan: claim');
  check(!lib.passClaimPlan({ ...base, room: true }).url, 'plan: not in a room');
  check(!lib.passClaimPlan({ ...base, refused: true }).url, 'plan: not for a refused link');
  check(!lib.passClaimPlan({ ...base, pass: '' }).url, 'plan: no pass, nothing');
  const past = Math.floor(Date.now() / 1000) - 60;
  const later = Math.floor(Date.now() / 1000) + 600;
  const exp = lib.passClaimPlan({ ...base, until: past });
  check(exp.expired === true && !exp.url, 'plan: an expired link does not try', exp);
  check(!!lib.passClaimPlan({ ...base, until: later }).url, 'plan: before the expiry, claim');

  // An expired link at load: no WebSocket at all, and the expired message.
  made.length = 0;
  {
    const plan = lib.passClaimPlan({ ...base, until: past });
    if (plan.url) lib.claimPassAt(plan.url, FakeWS, () => {}, 10, 100);
    check(made.length === 0, 'expired: no connection');
    const text = lib.passTroubleText(past, Date.now());
    check(/^the pass in this link expired at .+; open the page again from the Console$/.test(text), 'expired: message', text);
  }

  // A claim the door lets in: one WebSocket, the right URL, closed after the
  // door's notice.
  made.length = 0;
  {
    let result = null;
    const url = lib.passClaimPlan({ ...base, until: later }).url;
    lib.claimPassAt(url, FakeWS, (ok, notice) => { result = { ok, notice }; }, 50, 1000);
    check(made.length === 1 && made[0].url === url, 'claim: one WebSocket with the URL', made.map((w) => w.url));
    made[0].onopen();
    made[0].onmessage({ data: JSON.stringify({ door: { verified: true, node: 'wasm-pat' } }) });
    check(result && result.ok === true && result.notice.node === 'wasm-pat', 'claim: ok with the notice', result);
    check(made[0].closed === 1000, 'claim: closed after the notice');
    made[0].onclose();
    check(made.length === 1, 'claim: once');
  }

  // Let in, but no notice (an older door): closed waitMs after open.
  made.length = 0;
  {
    let result = null;
    lib.claimPassAt('wss://router.example.org:7443/?pass=x&door=1', FakeWS, (ok) => { result = ok; }, 20, 1000);
    made[0].onopen();
    check(result === null, 'no notice: waits');
    await tick(40);
    check(result === true && made[0].closed === 1000, 'no notice: ok and closed', result);
  }

  // Refused by the door: the WebSocket fails before it opens.
  made.length = 0;
  {
    let result = null;
    lib.claimPassAt('wss://router.example.org:7443/?pass=x&door=1', FakeWS, (ok) => { result = ok; }, 20, 1000);
    made[0].onerror();
    made[0].onclose();
    check(result === false, 'refused: not ok');
    const before = lib.passTroubleText(later, Date.now());
    check(before === 'the door refused this page\'s pass (another page may have taken it, or it was revoked); ' +
          'open the page again from the Console', 'refused before the expiry: message', before);
    check(/^the pass in this link expired at /.test(lib.passTroubleText(past, Date.now())),
          'refused after the expiry: the expired message');
    check(/it may have expired, another page may have taken it, or it was revoked/.test(lib.passTroubleText(0, Date.now())),
          'refused, no expiry in the link: the generic message');
  }

  // Nothing answers: given up after giveUpMs.
  made.length = 0;
  {
    let result = null;
    lib.claimPassAt('wss://router.example.org:7443/?pass=x&door=1', FakeWS, (ok) => { result = ok; }, 20, 30);
    await tick(60);
    check(result === false && made[0].closed === 1000, 'no answer: not ok, closed', result);
  }

  console.log(`${checks - failures}/${checks} checks passed`);
  process.exit(failures ? 1 : 0);
})();
