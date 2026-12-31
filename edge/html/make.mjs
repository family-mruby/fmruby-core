// make.mjs - export.mjs from the command line (rake edge:html).
//
//   node edge/html/make.mjs <template.png> <app> <output.html> [--desktop] [<path on the machine>]
//
// app: a program (<name>.app.rb and the like), taken with the files beside it
// whose names begin with "<name>.", or a folder with <name>.app.* in it, taken
// whole but for hidden files: as FmrbAppPackage does for `asend -a`. What lies
// in a flash/ directory keeps its path; the rest becomes /app/usr/<name>/.
// --desktop: also a full-screen app has the desktop behind it (export.mjs).

import fs from 'node:fs';
import path from 'node:path';
import { exportApp } from './export.mjs';

const PROGRAM = /^(.+)\.app\.(rb|lua|py|bas)$/;
const desktop = process.argv.includes('--desktop');
const [template, given, output, place] = process.argv.slice(2).filter((a) => a !== '--desktop');
if (!output) throw new Error('usage: make.mjs <template.png> <app> <output.html> [--desktop] [<path on the machine>]');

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

const files = names.sort().map((n) => ({ path: `${home}/${n}`, data: new Uint8Array(fs.readFileSync(path.join(dir, n))) }));
const bytes = exportApp(new Uint8Array(fs.readFileSync(template)), { start: `${home}/${program}`, files, desktop });
fs.writeFileSync(output, bytes);
for (const f of files) console.log(`${f.path}: ${f.data.length}`);
console.log(`${output}: ${bytes.length} bytes`);
