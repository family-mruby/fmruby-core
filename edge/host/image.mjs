// image.mjs - a machine at rest as data: the wasm memory in 64 KB pages, and
// the little that is not in it. Nothing here is Node's or a Worker's own.
//
//   image = { build, memoryBytes, stack, pages: Map(index -> Uint8Array) }
//
// Pages that are all zero are left out. For storing, an image is either one
// block of bytes (encodeImage/decodeImage) or a header and its pages, each
// with its own checksum (imageHeader, checkPage), so that a store with a limit
// on a row's size can keep one page a row and write only those that changed.

export const PAGE_BYTES = 65536;
const MAGIC = 'FMRBIMG1';

const crcTable = new Uint32Array(256);
for (let i = 0; i < 256; i++) {
  let c = i;
  for (let k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
  crcTable[i] = c;
}

export function crc32(bytes) {
  let crc = 0xFFFFFFFF;
  for (let i = 0; i < bytes.length; i++) crc = (crc >>> 8) ^ crcTable[(crc ^ bytes[i]) & 0xFF];
  return (crc ^ 0xFFFFFFFF) >>> 0;
}

function isZero(page) {
  const words = new Uint32Array(page.buffer, page.byteOffset, page.length >> 2);
  for (let i = 0; i < words.length; i++) if (words[i] !== 0) return false;
  return true;
}

// The pages of `memory` (a view of the whole wasm memory) that are not all
// zero, as [index, view]: nothing is copied.
export function* livePages(memory) {
  for (let i = 0; i * PAGE_BYTES < memory.length; i++) {
    const page = memory.subarray(i * PAGE_BYTES, (i + 1) * PAGE_BYTES);
    if (!isZero(page)) yield [i, page];
  }
}

export function takePages(memory) {
  const pages = new Map();
  for (const [i, page] of livePages(memory)) pages.set(i, page.slice());
  return pages;
}

// `pages`: a Map, or anything else that gives [index, bytes] one by one.
export function putPages(memory, pages) {
  memory.fill(0);
  for (const [i, page] of pages) memory.set(page, i * PAGE_BYTES);
}

// What has to be written to turn a stored `base` into `image`: the pages that
// differ, and the numbers of those that are zero now and were not then.
export function changedPages(base, image) {
  const changed = new Map();
  for (const [i, page] of image.pages) {
    const old = base.pages.get(i);
    if (!old || !samePage(old, page)) changed.set(i, page);
  }
  const zeroed = [...base.pages.keys()].filter((i) => !image.pages.has(i));
  return { changed, zeroed };
}

function samePage(a, b) {
  const x = new Uint32Array(a.buffer, a.byteOffset, a.length >> 2);
  const y = new Uint32Array(b.buffer, b.byteOffset, b.length >> 2);
  for (let i = 0; i < x.length; i++) if (x[i] !== y[i]) return false;
  return true;
}

// Everything but the pages, as an object JSON can carry.
export function imageHeader(image) {
  return {
    build: image.build,
    memoryBytes: image.memoryBytes,
    stack: image.stack,
    pages: [...image.pages].map(([i, page]) => [i, crc32(page)]),
  };
}

export function checkPage(index, page, crc) {
  if (page.length !== PAGE_BYTES || crc32(page) !== crc) throw new Error(`edge image: page ${index} is damaged`);
}

export function encodeImage(image) {
  const header = new TextEncoder().encode(JSON.stringify(imageHeader(image)));
  const start = MAGIC.length + 8;
  const out = new Uint8Array(start + header.length + image.pages.size * PAGE_BYTES);
  const view = new DataView(out.buffer);
  out.set(new TextEncoder().encode(MAGIC), 0);
  view.setUint32(MAGIC.length, header.length, true);
  view.setUint32(MAGIC.length + 4, crc32(header), true);
  out.set(header, start);
  let at = start + header.length;
  for (const page of image.pages.values()) {
    out.set(page, at);
    at += PAGE_BYTES;
  }
  return out;
}

export function decodeImage(bytes) {
  const start = MAGIC.length + 8;
  if (bytes.length < start || new TextDecoder().decode(bytes.subarray(0, MAGIC.length)) !== MAGIC) {
    throw new Error('edge image: not an image');
  }
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const length = view.getUint32(MAGIC.length, true);
  const headerBytes = bytes.subarray(start, start + length);
  if (headerBytes.length !== length || crc32(headerBytes) !== view.getUint32(MAGIC.length + 4, true)) {
    throw new Error('edge image: the header is damaged');
  }
  const header = JSON.parse(new TextDecoder().decode(headerBytes));
  let at = start + length;
  if (bytes.length !== at + header.pages.length * PAGE_BYTES) throw new Error('edge image: the length is wrong');
  const pages = new Map();
  for (const [i, crc] of header.pages) {
    // A copy: slice() of Node's Buffer is a view, at any offset.
    const page = new Uint8Array(bytes.subarray(at, at + PAGE_BYTES));
    checkPage(i, page, crc);
    pages.set(i, page);
    at += PAGE_BYTES;
  }
  return { build: header.build, memoryBytes: header.memoryBytes, stack: header.stack, pages };
}
