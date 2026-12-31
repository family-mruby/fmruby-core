// sound.mjs - the sound on its way to the viewers who listen, in blocks of
// 50 ms, each of which can be read without the one before.
//
// A block: u8 kind (2), u8 flags (1: nothing was sent just before, for there was
// silence or nobody listened; 2: IMA ADPCM), u8 index, u8 0, i16 predictor, u16
// how many samples, u32 the number of the first one, then the samples. The
// numbers are those of the machine, one for each of its samples, sent or not:
// the page knows from them where a block belongs. Silence is not sent.
//
// The samples are i16, raw deflate: the APU has few levels, and most music
// becomes hardly larger than as ADPCM, which blurs square waves. What becomes
// larger than LARGEST (speech, noise) is sent as ADPCM, 4 bits for a sample, the
// low half of a byte first.
//
// Used by the Durable Object (Sound) and by the page (readBlock in page.mjs,
// Player in sound_worklet.mjs).

export const RATE = 15720;           // mono
export const KIND_SOUND = 2;
export const SAMPLES = 786;          // 3 frames of the APU
const HEADER = 12;
const FIRST = 1;
const ADPCM = 2;
const LARGEST = 720;                 // bytes; ADPCM has 393
const QUIET = 2;                     // a block that moves by no more is silence

const STEPS = Int16Array.from({ length: 89 }, (_, i) => [
  7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
  130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
  1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
  7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767][i]);
const TURNS = [-1, -1, -1, -1, 2, 4, 6, 8];

// What is known after each sample, on both sides.
class Adpcm {
  constructor(value = 0, index = 0) {
    this.value = value;
    this.index = index;
  }

  decode(code) {
    const step = STEPS[this.index];
    let change = step >> 3;
    if (code & 4) change += step;
    if (code & 2) change += step >> 1;
    if (code & 1) change += step >> 2;
    this.value = Math.max(-32768, Math.min(32767, this.value + (code & 8 ? -change : change)));
    this.index = Math.max(0, Math.min(88, this.index + TURNS[code & 7]));
    return this.value;
  }

  encode(sample) {
    let left = sample - this.value;
    let code = 0;
    if (left < 0) { code = 8; left = -left; }
    let step = STEPS[this.index];
    if (left >= step) { code |= 4; left -= step; }
    step >>= 1;
    if (left >= step) { code |= 2; left -= step; }
    step >>= 1;
    if (left >= step) code |= 1;
    this.decode(code);
    return code;
  }
}

// at: the number of the first sample; index: of the ADPCM block before.
function pack(samples, at, first, index, deflate) {
  let body = deflate(new Uint8Array(samples.buffer));
  const coder = body.length > LARGEST ? new Adpcm(samples[0], index) : null;
  if (coder) {
    body = new Uint8Array(Math.ceil(samples.length / 2));
    for (let i = 0; i < samples.length; i++) body[i >> 1] |= coder.encode(samples[i]) << ((i & 1) * 4);
  }
  const bytes = new Uint8Array(HEADER + body.length);
  const view = new DataView(bytes.buffer);
  bytes[0] = KIND_SOUND;
  bytes[1] = (first ? FIRST : 0) | (coder ? ADPCM : 0);
  bytes[2] = index;
  view.setInt16(4, samples[0], true);
  view.setUint16(6, samples.length, true);
  view.setUint32(8, at, true);
  bytes.set(body, HEADER);
  return { bytes, index: coder ? coder.index : index };
}

// inflate(bytes) may return a promise. { at, first, samples: Int16Array }
export async function readBlock(bytes, inflate) {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const body = bytes.subarray(HEADER);
  const samples = new Int16Array(view.getUint16(6, true));
  if (bytes[1] & ADPCM) {
    const coder = new Adpcm(view.getInt16(4, true), bytes[2]);
    for (let i = 0; i < samples.length; i++) samples[i] = coder.decode((body[i >> 1] >> ((i & 1) * 4)) & 15);
  } else {
    new Uint8Array(samples.buffer).set(await inflate(body));
  }
  return { at: view.getUint32(8, true), first: (bytes[1] & FIRST) !== 0, samples };
}

// The machine's side.
export class Sound {
  // deflate(bytes): raw deflate, at once.
  constructor(machine, deflate) {
    this.machine = machine;
    this.deflate = deflate;
    this.heard = false;
    this.index = 0;
    machine.soundHeard(false);
    this.leave();
  }

  // What was made up to now is not sent any more.
  leave() {
    this.at = this.machine.soundWritten();
    this.first = true;
  }

  listen(on) {
    if (on === this.heard) return;
    this.heard = on;
    this.machine.soundHeard(on);
    this.leave();
  }

  // The blocks since the last call.
  take() {
    if (!this.heard) return [];
    const blocks = [];
    const written = this.machine.soundWritten();
    const ring = this.machine.soundRing();
    if (((written - this.at) >>> 0) > ring.length) this.leave();
    for (; ((written - this.at) >>> 0) >= SAMPLES; this.at = (this.at + SAMPLES) >>> 0) {
      const samples = new Int16Array(SAMPLES);
      let low = 32767, high = -32768;
      for (let i = 0; i < SAMPLES; i++) {
        const sample = samples[i] = ring[(this.at + i) % ring.length];
        if (sample < low) low = sample;
        if (sample > high) high = sample;
      }
      const quiet = high - low <= QUIET;
      if (!quiet) {
        const { bytes, index } = pack(samples, this.at, this.first, this.index, this.deflate);
        this.index = index;
        blocks.push(bytes);
      }
      this.first = quiet;
    }
    return blocks;
  }
}

// The page's side: takes blocks as they come and gives samples as the output
// asks for them, about BEHIND after they came. It keeps its place in the
// machine's samples also where none are sent, so that a rest lasts as long as
// it does there.
const BEHIND = 0.2 * RATE;           // this far behind the newest sample
const LEAST = 0.06 * RATE;           // closer than this, or further away than
const MOST = 0.4 * RATE;             // this: begin again at BEHIND
const PULL = 0.005;                  // the most the speed is changed to stay there
const RING = 32768;

export class Player {
  // seconds: another BEHIND, for a page that has the machine in itself.
  constructor(outputRate, seconds = 0) {
    this.wanted = seconds * RATE || BEHIND;
    this.step = RATE / outputRate;
    this.ring = new Float32Array(RING);
    this.end = 0;                    // after the newest sample, as a number that does not wrap
    this.next = 0;                   // the same as the machine counts
    this.place = 0;                  // of the output
    this.played = 0;                 // up to here has been given out
    this.level = 0;                  // the last sample, which is held where there is none
    this.slow = 0;                   // the part of the output that is no sound
    this.speed = 1;
    this.behind = this.wanted;       // smoothed, when a block has come
    this.counts = { blocks: 0, lost: 0, late: 0, begun: 0 };
  }

  // How far behind the newest sample, in seconds.
  delay() { return (this.end - this.place) / RATE; }

  // What readBlock() returned.
  push({ at, first, samples }) {
    const { ring, counts } = this;
    const ahead = (at - this.next) | 0;
    counts.blocks++;
    if (counts.blocks > 1 && !first && ahead !== 0) counts.lost++;
    if (counts.blocks > 1 && ahead === 0 && this.place > this.end) counts.late++;
    // The gap: all of the ring if it is larger, or if it is another machine.
    const gap = ahead < 0 ? RING : Math.min(ahead, RING);
    const held = gap > 0 ? samples[0] : 0;
    for (let i = 0; i < gap; i++) ring[(this.end + i) % RING] = held;
    this.end += gap;
    for (let i = 0; i < samples.length; i++) ring[(this.end + i) % RING] = samples[i];
    this.end += samples.length;
    this.next = (at + samples.length) >>> 0;

    const behind = this.end - this.place;
    if (behind < LEAST || behind > MOST) {
      this.place = this.end - this.wanted;
      this.behind = this.wanted;
      this.speed = 1;
      counts.begun++;
    } else {
      this.behind += (behind - this.behind) * 0.05;
      this.speed = 1 + Math.max(-PULL, Math.min(PULL, (this.behind - this.wanted) / RATE / 4));
    }
  }

  // Fills `out` with the next samples, -1 to 1.
  pull(out) {
    const { ring } = this;
    for (let i = 0; i < out.length; i++) {
      const whole = Math.floor(this.place);
      // What was given out already is not repeated.
      if (whole + 1 < this.end && whole >= this.played) {
        const a = ring[whole % RING];
        this.level = a + (ring[(whole + 1) % RING] - a) * (this.place - whole);
      }
      this.place += this.step * this.speed;
      // The level of silence is not always 0: what does not move goes away
      // slowly, without a click (a high pass at about 10 Hz).
      this.slow += (this.level - this.slow) * SLOW * this.step;
      out[i] = (this.level - this.slow) / 32768;
    }
    this.played = Math.max(this.played, Math.min(Math.floor(this.place), this.end - 1));
  }
}

const SLOW = 2 * Math.PI * 10 / RATE;
