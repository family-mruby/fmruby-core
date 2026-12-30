// image_stats.mjs - the size of images, whole and as the pages that differ
// from a base (doc/cloudflare/report/e2.md).
//
//   node edge/tools/image_stats.mjs <base.img> <image.img> ...
import fs from 'node:fs';
import zlib from 'node:zlib';
import { changedPages, decodeImage, PAGE_BYTES } from '../host/image.mjs';

const gz = (bytes) => zlib.gzipSync(bytes, { level: 6 }).length;
const kb = (n) => `${Math.round(n / 1024)} KB`;
const each = (pages) => [...pages.values()].map(gz);
const sum = (list) => list.reduce((a, b) => a + b, 0);

const [baseFile, ...files] = process.argv.slice(2);
const base = decodeImage(fs.readFileSync(baseFile));
for (const file of [baseFile, ...files]) {
  const bytes = fs.readFileSync(file);
  const image = decodeImage(bytes);
  const { changed, zeroed } = changedPages(base, image);
  const t0 = performance.now();
  const whole = gz(bytes);
  const ms = performance.now() - t0;
  const diff = each(changed);
  console.log(`${file.replace(/.*\//, '')}: ${image.pages.size} pages, ${kb(bytes.length)}, ` +
    `gzip ${kb(whole)} in ${ms.toFixed(0)} ms, page by page ${kb(sum(each(image.pages)))}; ` +
    `not as in the base: ${changed.size} pages, ${kb(changed.size * PAGE_BYTES)}, page by page ${kb(sum(diff))}, ` +
    `largest page ${kb(Math.max(0, ...diff))}, ${zeroed.length} now zero`);
}
