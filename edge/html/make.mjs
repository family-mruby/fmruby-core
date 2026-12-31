// make.mjs - export.mjs from the command line (rake edge:html).
//
//   node edge/html/make.mjs <template.png> <app> <output.html> [<path on the machine>]
//     [--desktop] [--gems=<folder>] [--gem=<name>,...]
//
// app: a program (<name>.app.rb and the like), taken with the files beside it
// whose names begin with "<name>.", or a folder with <name>.app.* in it, taken
// whole but for hidden files (appFiles of export.mjs). What lies
// in a flash/ directory keeps its path; the rest becomes /app/usr/<name>/.
// --desktop: also a full-screen app has the desktop behind it (export.mjs).
// --gems: a folder like the machine's /home/lib/ruby/gems, from which the gems
// that the app requires are taken; --gem: more of them, by name.

import fs from 'node:fs';
import path from 'node:path';
import { parseArgs } from 'node:util';
import { appFiles, appName, appRequires, exportApp, findNeeds, machineContents, needGroups } from './export.mjs';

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
const names = whole ? walk(dir) : fs.readdirSync(dir).filter((n) => fs.statSync(path.join(dir, n)).isFile());
const programs = whole ? names.filter((n) => appName(n) && !n.includes('/')) : [path.basename(source)];
const program = programs.find((n) => appName(n) === path.basename(source)) || programs[0];
if (!program || !appName(program)) throw new Error(`${given}: no program of an app (<name>.app.rb, .lua, .py, .bas)`);
const name = whole ? path.basename(source) : appName(program);

const flash = `${path.sep}flash${path.sep}`;
const at = dir.lastIndexOf(flash);
const home = place?.replace(/\/+$/, '') || (at >= 0 ? '/' + dir.slice(at + flash.length) : `/app/usr/${name}`);

const load = (from, rels, to = '') => rels.sort().map((n) => ({ path: to + n, data: new Uint8Array(fs.readFileSync(path.join(from, n))) }));
const start = `${home}/${program}`, files = load(dir, appFiles(names, program, whole), `${home}/`);
const template = new Uint8Array(fs.readFileSync(templateFile));
const needs = findNeeds({ start, files }, { machine: await machineContents(template), extra: options.gem.split(/[, ]+/).filter(Boolean),
  installed: options.gems ? load(options.gems, walk(options.gems)) : [] });
const bytes = exportApp(template, { start, files, gems: needs.gems, desktop: options.desktop });
fs.writeFileSync(output, bytes);

for (const f of files) console.log(`${f.path}: ${f.data.length}`);
for (const { dir: gem, files: own } of needs.gems) console.log(`gem ${gem}: ${own.length} files, ${own.reduce((sum, f) => sum + f.data.length, 0)}`);
console.log(`${output}: ${bytes.length} bytes`);
const tell = (title, list) => { if (list.length) console.log([title, ...list.map(({ name, from }) => `  ${name}  (${from})`)].join('\n')); };
const groups = needGroups(needs);
const apps = appRequires(files, start);
if (apps.length) console.log(`The app needs other apps (app_requires), which are not put in here: ${apps.join(', ')}`);
tell('Required, and neither built in nor among the gems:', groups.missing);
if (groups.lazy.length) console.log(`The same in code of the gems, or in files of the app that nothing seems to load: ${groups.lazy.map((m) => m.name).join(', ')}`);
tell('Gems with a C library, which do not work in a browser and are left out:', groups.native);
tell('Strings in the app that look like files it does not have. This is a guess, and others may be missing:', groups.paths);
tell('The same in /home, where the app may make them itself:', groups.home);
