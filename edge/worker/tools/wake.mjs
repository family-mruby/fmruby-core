// wake.mjs - programs whose long sleep goes on with nobody watching, in a local
// workerd (rake edge:worker:test).
//
//   node edge/worker/tools/wake.mjs [--reps=n] [--port=18890]
//
// Six machines at once, two minutes. What a machine did alone is read
// from its database, so that looking does not keep it in memory. The programs
// are in apps/ here and in edge/apps/demo/long_diary.

import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { DatabaseSync } from 'node:sqlite';
import { Client, KEY, sleep } from './client.mjs';
import { check, ms, option, repeat } from './harness.mjs';

const port = option('port', 18890);
const SITE = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../build/site_test');

const vars = { SAVE_SECONDS: 3, ALONE_SECONDS: 5, AGAIN_SECONDS: 6 };
const CTRL = 4;
const KEY_Q = 20;
// Places on the desktop of build/site_test.
const ICON = {
  breakout: [37, 118], diary: [37, 160], every12: [37, 204],
  every17: [109, 30], spin: [109, 74], ways: [109, 118], works: [109, 160], duel: [109, 204],
};
const FIELD = [36, 26, 246, 200];    // the game's window without its title

class Case {
  constructor(server, name) { Object.assign(this, { server, name, runs: [] }); }

  async open() {
    const client = await Client.open(this.server, this.name);
    client.start = await client.running();
    this.client = client;
    return client;
  }

  async launch(...icons) {
    await this.client.desktop();
    await sleep(1500);
    for (const icon of icons) {
      await this.client.click(...ICON[icon]);
      await this.client.click(...ICON[icon]);
      await sleep(1000);
    }
  }

  // Without starting the machine, though the Durable Object is asked.
  async stats() { return (await fetch(`${this.server.base}/m/${this.name}/stats`)).json(); }

  // The last viewer leaves; from now on look() is enough.
  async leave() {
    await this.client.close();
    await sleep(300);
    const stats = await this.stats();
    this.id = stats.id;
    return stats;
  }

  // Straight from the database.
  look() {
    const file = this.server.databases().find((name) => name.includes(this.id));
    const db = new DatabaseSync(file, { readOnly: true, timeout: 2000 });
    try {
      const { tries, last } = db.prepare('SELECT tries, last FROM wake').get() || { tries: 0, last: null };
      const savedAt = db.prepare('SELECT saved_at FROM image').get().saved_at;
      const files = new Map(db.prepare("SELECT path, data FROM home WHERE path LIKE '%.txt'").all()
        .map(({ path: file, data }) => [file, Buffer.from(data).toString().trim().split('\n')]));
      const text = (name) => files.get(`/home/${name}.txt`) || [];
      return { tries, last: last && JSON.parse(last), savedAt, text };
    } finally {
      db.close();
    }
  }

  // Keeps every run alone in this.runs, until test(look) is true.
  async until(what, test, seconds) {
    for (const end = Date.now() + seconds * 1000; Date.now() < end; await sleep(100)) {
      const now = this.look();
      if (now.last && now.last.from !== this.runs.at(-1)?.from) this.runs.push(now.last);
      if (test(now)) return now;
    }
    const { tries, last, savedAt, text } = this.look();
    throw new Error(`${this.name}: waited in vain for ${what}: ${JSON.stringify({ tries, last, savedAt, files: text(this.name) })}`);
  }
}

const seconds = (value) => `${(value / 1000).toFixed(1)} s`;
const late = (run) => run.from - run.scheduled;

// "3: 2026-12-30 09:00:15, 3 in the list": the local variable of the Task, the
// time, the size of the list that is only in memory.
function diaryGoesOn(lines) {
  return lines.every((line, i) => line.startsWith(`${i + 1}: `) && line.endsWith(`, ${i + 1} in the list`));
}

function apart(lines) {
  const at = lines.map((line) => Number(line.split(' ')[1]));
  return at.slice(1).map((time, i) => time - at[i]);
}

async function run(server) {
  await server.start();
  const [diary, quiet, spin, two, ways, works] = ['diary', 'quiet', 'spin', 'two', 'ways', 'works']
    .map((name) => new Case(server, name));

  console.log('six machines are started and left');
  await Promise.all([diary, quiet, spin, two, ways, works].map((one) => one.open()));
  await Promise.all([
    quiet.launch('diary').then(async () => {
      const told = quiet.client.next('state', (m) => m.wakes !== null);
      await quiet.client.key(KEY.enter);
      const { wakes } = await told;
      check('the page is told when a program wakes', Math.abs(wakes - Date.now() - 600000) < 3000);
      const change = async (wanted, act) => {
        const next = quiet.client.next('state', (m) => (m.wakes !== null) === wanted);
        await act();
        await next;
      };
      const { client } = quiet;
      await change(false, async () => { await client.click(...ICON.duel); await client.click(...ICON.duel); });
      check('that none does behind a full-screen app, which stops the others', true);
      await sleep(1500);
      await change(true, () => client.key(KEY.escape));
      await sleep(1000);
      await client.click(250, 150);            // the diary's window, for the keys
      await change(false, () => client.key(KEY_Q, CTRL));
      check('and that none does once it is closed', true);
      await quiet.client.click(...ICON.breakout);
      await quiet.client.click(...ICON.breakout);
      await sleep(2500);
      await quiet.client.key(KEY.space);
      await sleep(1500);
    }),
    spin.launch('spin'),
    two.launch('every12', 'every17'),
    ways.launch('ways'),
    works.launch('works'),
  ]);
  await diary.launch('diary');
  for (const code of [KEY.left, KEY.left, KEY.enter]) await diary.client.key(code);
  await sleep(300);
  const field = quiet.client.cut(FIELD);
  const [asDiary, asQuiet] = await Promise.all([diary, quiet, spin, two, ways, works].map((one) => one.leave()));
  check('a sleeping program sets the alarm', asDiary.state === 'asleep' && asDiary.wakes > Date.now(),
        `in ${seconds(asDiary.wakes - Date.now())}`);
  check('a game sets none, and none is left of a program that was closed', asQuiet.state === 'asleep' && asQuiet.wakes === null);
  const quietSaved = quiet.look().savedAt;

  const spun = spin.until('its runs', () => spin.runs.length >= 2, 60).then(() => null, (error) => error);
  await diary.until('two wakes', () => diary.runs.length >= 2, 45);
  check('it wakes by itself, twice', diary.runs.every((r) => r.atRest) && diaryGoesOn(diary.look().text('diary')),
        diary.runs.map((r) => `${ms(r.to - r.from)}, ${late(r)} ms late, ${r.rows} rows`).join('; '));
  const lives = new Set([asDiary.life, ...diary.runs.map((r) => r.life)]);
  check('out of memory in between', lives.size === 3 && diary.runs.every((r) => r.how === 'resume'));

  console.log('somebody comes in the middle of it');
  await works.until('its work', (now) => now.tries === 1, 20);
  await sleep(500);
  const began = works.look();
  const done = began.text('works').length;     // two lines for each time
  await works.open();
  const joined = await works.client.ask('stats');
  await works.client.until('the next sleep', () => works.client.told.findLast((m) => m.t === 'state').wakes > Date.now(), 8000);
  const after = await works.leave();
  const lines = works.look().text('works');
  check('the machine goes on under them', joined.pumps > 10 && joined.saves === 0 && lines.length === done + 2 &&
        joined.how === 'resume' && after.life === joined.life, `${joined.pumps} pumps before`);
  check('and that was no failure', began.tries === 1 && works.look().tries === 0 && after.wakes > Date.now());

  console.log('workerd is killed in the middle of it, and is away for 16 seconds');
  await works.until('its work', (now) => now.tries === 1, 20);
  await sleep(1500);
  await server.stop('SIGKILL');
  check('all its processes are gone', server.pids().length === 0);
  check('what is stored is from before the work', works.look().text('works').length === done + 2);
  const written = diary.look().text('diary').length;
  await sleep(16000);
  const back = Date.now();
  await server.start();

  const redone = await works.until('its work', (now) => now.last?.from > back, 40);
  const again = redone.text('works').slice(done + 2);
  check('the work is done again from its beginning', again.length === 2 && again[0].startsWith(`begin ${done / 2 + 2} `) &&
        Number(again[0].split(' ')[2]) * 1000 >= back - 1000, `${again.join(', ')}, workerd back at ${Math.floor(back / 1000)}`);
  const resumed = await diary.until('an entry', (now) => now.last.from > back, 20);
  check('a time that went by is made up for', diaryGoesOn(resumed.text('diary')) && resumed.text('diary').length === written + 1 &&
        late(resumed.last) > 1000, `${seconds(late(resumed.last))} late`);

  console.log('a program that never sleeps again');
  const failed = await spun;
  if (failed) throw failed;
  const [first, second] = spin.runs;
  check('is stopped', !first.atRest && !second.atRest && [first, second].every((r) => r.to - r.from >= 4990 && r.to - r.from < 7000),
        [first, second].map((r) => seconds(r.to - r.from)).join(', '));
  check('and tried again after a while', second.scheduled - first.from >= 6000, `${seconds(second.scheduled - first.from)} later`);
  const { wakes, wake } = await spin.stats();
  check('later every time', wake.tries >= 2 && wakes - wake.last.from >= 6000 * 2 ** (wake.tries - 1) - 1,
        `then ${seconds(wakes - wake.last.from)}`);

  console.log('two programs, and every way to sleep');
  const twelve = apart(two.look().text('every12'));
  const seventeen = apart(two.look().text('every17'));
  // One of the times has the 16 seconds without workerd in it.
  const near = (times, every) => times.filter((time) => time >= every && time <= every + 2).length >= times.length - 1;
  check('each wakes at its own time', twelve.length >= 3 && seventeen.length >= 2 && near(twelve, 12) && near(seventeen, 17),
        `${twelve.join(' ')} and ${seventeen.join(' ')} seconds`);
  const all = await ways.until('the end', (now) => now.text('ways').at(-1) === 'end', 90);
  check('a sleep goes on wherever it is called', all.text('ways').join() ===
        'start,block 15,deep 650,ensure begins,rescued on purpose,ensured,calculation 1003,fiber 2 42,under C 1,2,3,' +
        'task done,count 1,count 2,count 3,end', all.text('ways').join(', '));
  check('and nothing is left when the program has ended', (await ways.stats()).wakes === null);

  console.log('they are opened again');
  const now = quiet.look();
  await quiet.open();
  const differ = quiet.client.cut(FIELD).reduce((n, v, i) => n + (v !== field[i] ? 1 : 0), 0);
  check('the game never ran', now.savedAt === quietSaved && now.last === null && differ < 1500, `${differ} pixels differ`);
  await quiet.leave();
  const entries = diary.look().text('diary');
  check('the diary has every entry', diaryGoesOn(entries) && entries.length >= 5, `${entries.length} entries`);
}

await repeat('edge:worker:wake', run, { port, inspectorPort: port + 1, vars, site: SITE });
