// frames.mjs - the picture on its way to the viewers: only the tiles that
// changed, and for each viewer those that changed since what it was last sent.
//
// A tile is 16 x 16 pixels and carries the number of the capture that last
// changed it. A viewer is one such number: what it has. So a slow viewer costs
// nothing but its number, gets the newest picture whenever it is ready, and
// one that just came (number 0) gets every tile.
//
// A message: u8 kind (1), u8 flags (bit 0: deflated), u16 width, u16 height,
// u16 0, u32 capture, then the body, raw deflate when flagged: a bit for every
// tile (1 = in here), then those tiles, each as packTile() below made it.

export const TILE = 16;
export const HEADER_BYTES = 12;
export const KIND_FRAME = 1;
const COLOURS = 16;

export class Frames {
  constructor() {
    this.width = 0;
    this.height = 0;
    this.capture = 0;
    this.pixels = null;      // the last capture, RGBA as one number a pixel
    this.changedAt = null;   // per tile
    this.cached = null;      // the last message, for viewers at the same place
  }

  // rgba: a Uint32Array over the machine's picture. Returns whether anything
  // is different from the last capture.
  take(rgba, width, height) {
    const fresh = width !== this.width || height !== this.height;
    if (fresh) {
      this.width = width;
      this.height = height;
      this.columns = Math.ceil(width / TILE);
      this.rows = Math.ceil(height / TILE);
      this.pixels = new Uint32Array(width * height);
      this.changedAt = new Uint32Array(this.columns * this.rows);
    }
    const next = this.capture + 1;
    const { pixels, changedAt, columns } = this;
    let any = false;
    for (let y = 0; y < height; y++) {
      const row = (y >> 4) * columns;
      const at = y * width;
      for (let x = 0; x < width; x++) {
        if (pixels[at + x] !== rgba[at + x]) {
          // The rest of the tile's line need not be looked at.
          const tile = x >> 4;
          const end = Math.min(width, (tile + 1) * TILE);
          for (let i = x; i < end; i++) pixels[at + i] = rgba[at + i];
          changedAt[row + tile] = next;
          any = true;
          x = end - 1;
        }
      }
    }
    if (fresh) changedAt.fill(next);
    if (any || fresh) this.capture = next;
    return any || fresh;
  }

  // What a viewer that has `since` lacks, or null when it has everything.
  // deflate: (Uint8Array) -> Uint8Array, raw deflate.
  message(since, deflate) {
    if (since >= this.capture) return null;
    if (this.cached && this.cached.since === since && this.cached.capture === this.capture) return this.cached.bytes;
    const body = this.body(since);
    const packed = deflate ? deflate(body) : body;
    const bytes = new Uint8Array(HEADER_BYTES + packed.length);
    const view = new DataView(bytes.buffer);
    view.setUint8(0, KIND_FRAME);
    view.setUint8(1, deflate ? 1 : 0);
    view.setUint16(2, this.width, true);
    view.setUint16(4, this.height, true);
    view.setUint32(8, this.capture, true);
    bytes.set(packed, HEADER_BYTES);
    this.cached = { since, capture: this.capture, bytes };
    return bytes;
  }

  body(since) {
    const { changedAt, columns, rows } = this;
    const map = Math.ceil(changedAt.length / 8);
    let count = 0;
    for (let i = 0; i < changedAt.length; i++) if (changedAt[i] > since) count++;
    const out = new Uint8Array(map + count * (1 + TILE * TILE * 2));
    let at = map;
    for (let row = 0; row < rows; row++) {
      for (let column = 0; column < columns; column++) {
        const i = row * columns + column;
        if (changedAt[i] <= since) continue;
        out[i >> 3] |= 1 << (i & 7);
        at = this.packTile(column * TILE, row * TILE, out, at);
      }
    }
    return out.subarray(0, at);
  }

  // A tile of at most 16 colours: how many, the colours (RGB565), and the
  // pixels in 1, 2 or 4 bits (none for one colour). With more: 0 and every
  // pixel's RGB565. The machine draws in RGB565, so nothing is lost.
  packTile(x0, y0, out, start) {
    const w = Math.min(TILE, this.width - x0);
    const h = Math.min(TILE, this.height - y0);
    const { pixels, width } = this;
    const colours = tileColours;
    let n = 0;
    let last = -1;
    let lastIndex = 0;
    let k = 0;
    scan: for (let y = 0; y < h; y++) {
      let at = (y0 + y) * width + x0;
      for (let x = 0; x < w; x++, at++) {
        const p = pixels[at];
        if (p !== last) {
          let j = 0;
          while (j < n && colours[j] !== p) j++;
          if (j === n) {
            if (n === COLOURS) { n = 0; break scan; }
            colours[n++] = p;
          }
          last = p;
          lastIndex = j;
        }
        tileIndexes[k++] = lastIndex;
      }
    }
    let to = start;
    out[to++] = n;
    if (n === 0) {
      for (let y = 0; y < h; y++) {
        let at = (y0 + y) * width + x0;
        for (let x = 0; x < w; x++, at++) {
          const c = rgb565(pixels[at]);
          out[to++] = c & 0xFF;
          out[to++] = c >> 8;
        }
      }
      return to;
    }
    for (let j = 0; j < n; j++) {
      const c = rgb565(colours[j]);
      out[to++] = c & 0xFF;
      out[to++] = c >> 8;
    }
    const bits = bitsFor(n);
    if (bits > 0) {
      const perByte = 8 / bits;
      for (let i = 0; i < k; i += perByte) {
        let byte = 0;
        for (let j = 0; j < perByte && i + j < k; j++) byte |= tileIndexes[i + j] << (j * bits);
        out[to++] = byte;
      }
    }
    return to;
  }
}

const tileColours = new Float64Array(COLOURS);
const tileIndexes = new Uint8Array(TILE * TILE);

function bitsFor(colours) {
  return colours <= 1 ? 0 : colours <= 2 ? 1 : colours <= 4 ? 2 : 4;
}

function rgb565(rgba) {
  return ((rgba & 0xF8) << 8) | ((rgba >> 5) & 0x7E0) | ((rgba >> 19) & 0x1F);
}

function rgba8888(c) {
  const r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
  return (0xFF000000 | (Math.floor(b * 255 / 31) << 16) | (Math.floor(g * 255 / 63) << 8) | Math.floor(r * 255 / 31)) >>> 0;
}

// The viewer's side: puts a message's tiles into `screen`
// ({ width, height, pixels: Uint32Array }), which is replaced when the size
// changed. body: the message's body, inflated. Returns { width, height, capture }.
export function frameHeader(bytes) {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  return {
    kind: view.getUint8(0),
    deflated: (view.getUint8(1) & 1) === 1,
    width: view.getUint16(2, true),
    height: view.getUint16(4, true),
    capture: view.getUint32(8, true),
  };
}

export function drawBody(screen, header, body) {
  const { width, height } = header;
  if (screen.width !== width || screen.height !== height) {
    screen.width = width;
    screen.height = height;
    screen.pixels = new Uint32Array(width * height);
  }
  const { pixels } = screen;
  const columns = Math.ceil(width / TILE);
  const rows = Math.ceil(height / TILE);
  let from = Math.ceil(columns * rows / 8);
  const colours = new Uint32Array(COLOURS);
  const next = () => { const c = body[from] | (body[from + 1] << 8); from += 2; return rgba8888(c); };
  for (let i = 0; i < columns * rows; i++) {
    if (!(body[i >> 3] & (1 << (i & 7)))) continue;
    const x0 = (i % columns) * TILE;
    const y0 = Math.floor(i / columns) * TILE;
    const w = Math.min(TILE, width - x0);
    const h = Math.min(TILE, height - y0);
    const n = body[from++];
    for (let j = 0; j < n; j++) colours[j] = next();
    const bits = bitsFor(n);
    for (let k = 0; k < w * h; k++) {
      let p;
      if (n === 0) p = next();
      else if (bits === 0) p = colours[0];
      else p = colours[(body[from + ((k * bits) >> 3)] >> ((k * bits) & 7)) & ((1 << bits) - 1)];
      pixels[(y0 + Math.floor(k / w)) * width + x0 + (k % w)] = p;
    }
    if (n > 0) from += Math.ceil(w * h * bits / 8);
  }
}
