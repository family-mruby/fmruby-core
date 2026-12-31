// make.mjs - export.mjs from the command line (rake edge:html).
//
//   node edge/html/make.mjs <template.png> <app> <output.html> [<path on the machine>]
//     [--desktop] [--gems=<folder>] [--gem=<name>,...]
//
// app: a program (<name>.app.rb and the like), taken with the files beside it
// whose names begin with "<name>.", or a folder with <name>.app.* in it, taken
// whole but for hidden files: as FmrbAppPackage does for `asend -a`. What lies
// in a flash/ directory keeps its path; the rest becomes /app/usr/<name>/.
// --desktop: also a full-screen app has the desktop behind it (export.mjs).
// --gems: a folder like the machine's /home/lib/ruby/gems, from which the gems
// that the app requires are taken; --gem: more of them, by name.

import fs from 'node:fs';
import path from 'node:path';
import { parseArgs } from 'node:util';
import { exportApp, findNeeds, machineContents } from './export.mjs';

const PROGRAM = /^(.+)\.app\.(rb|lua|py|bas)$/;
const { values: options, positionals } = parseArgs({ allowPositionals: true,
  options: { desktop: { type: 'boolean' }, gems: { type: 'string' }, gem: { type: 'string', default: '' } } });
const [templateFile, given, output, place] = positionals;
if (!output) throw new Error('usage: make.mjs <template.png> <app> <output.html> [<path on the machine>] [--desktop] [--gems=<folder>] [--gem=<name>,...]');

function walk(dir, rel = '') {
  return fs.readdirSync(path.join(dir, rel), { withFileTypes: true }).filter((e) => !e.name.startsWith('.')).flatMap((e) => {
    const at = path.join(rel, e.name);
    return e.isDirectory() ? walk(dir, at) : [at];
  });
}

const source = path.resolve(given);
const whole = fs.statSync(source).isDirectory();
const dir = whole ? source : path.dirname(source);
let name, names, program;
if (whole) {
  name = path.basename(source);
  names = walk(dir);
  const programs = names.filter((n) => PROGRAM.test(n) && !n.includes('/'));
  program = programs.find((n) => PROGRAM.exec(n)[1] === name) || programs[0];
} else {
  program = path.basename(source);
  name = PROGRAM.exec(program)?.[1];
  names = fs.readdirSync(dir).filter((n) => n.startsWith(`${name}.`) && fs.statSync(path.join(dir, n)).isFile());
}
if (!name || !program) throw new Error(`${given}: no program of an app (<name>.app.rb, .lua, .py, .bas)`);

const flash = `${path.sep}flash${path.sep}`;
const at = dir.lastIndexOf(flash);
const home = place?.replace(/\/+$/, '') || (at >= 0 ? '/' + dir.slice(at + flash.length) : `/app/usr/${name}`);

const load = (from, rels, to = '') => rels.sort().map((n) => ({ path: to + n, data: new Uint8Array(fs.readFileSync(path.join(from, n))) }));
const start = `${home}/${program}`, files = load(dir, names, `${home}/`);
const template = new Uint8Array(fs.readFileSync(templateFile));
const needs = findNeeds({ files }, { machine: await machineContents(template), extra: options.gem.split(/[, ]+/).filter(Boolean),
  installed: options.gems ? load(options.gems, walk(options.gems)) : [] });
const bytes = exportApp(template, { start, files, gems: needs.gems, desktop: options.desktop });
fs.writeFileSync(output, bytes);

for (const f of files) console.log(`${f.path}: ${f.data.length}`);
for (const { dir: gem, files: own } of needs.gems) console.log(`gem ${gem}: ${own.length} files, ${own.reduce((sum, f) => sum + f.data.length, 0)}`);
console.log(`${output}: ${bytes.length} bytes`);
const tell = (title, list) => { if (list.length) console.log([title, ...list.map(({ name, from }) => `  ${name}  (${from})`)].join('\n')); };
tell('Required, and neither built in nor among the gems:', needs.missing.filter((m) => !m.lazy));
const lazy = needs.missing.filter((m) => m.lazy).map((m) => m.name);
if (lazy.length) console.log(`The same within the gems, in code that the app may never use: ${lazy.join(', ')}`);
tell('Gems with a C library, which do not work in a browser and are left out:', needs.native);
// Only a guess (export.mjs). /home is where apps keep what they make themselves.
const mine = ({ name }) => /^\/home(\/|$)/.test(name);
tell('Strings in the app that look like files it does not have. This is a guess, and others may be missing:', needs.paths.filter((p) => !mine(p)));
tell('The same in /home, where the app may make them itself:', needs.paths.filter(mine));
