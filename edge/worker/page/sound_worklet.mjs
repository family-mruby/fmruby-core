// sound_worklet.mjs - the page's Player (sound.mjs) on the thread that makes the
// sound. It is sent the blocks as page.mjs has read them, and null to forget
// what it has.

import { Player } from './sound.mjs';

registerProcessor('fmrb-player', class extends AudioWorkletProcessor {
  constructor({ processorOptions }) {
    super();
    const seconds = processorOptions?.behind;
    this.player = new Player(sampleRate, seconds);
    this.port.onmessage = ({ data }) => {
      if (data) this.player.push(data);
      else this.player = new Player(sampleRate, seconds);
    };
  }

  process(inputs, [[out]]) {
    this.player.pull(out);
    return true;
  }
});
