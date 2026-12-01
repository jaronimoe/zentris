"use strict";

// Plays the soundtrack samples player.js posts from the game loop (mono Float32Array chunks,
// in order). Runs dry → silence until more arrive; no resampling, the game renders at the
// context's own rate.
class ZentrisOutput extends AudioWorkletProcessor {
  constructor() {
    super();
    this.chunks = [];
    this.offset = 0;  // read position in chunks[0]
    this.port.onmessage = (e) => {
      if (e.data === "flush") {
        this.chunks = [];
        this.offset = 0;
      } else {
        this.chunks.push(e.data);
      }
    };
  }

  process(inputs, outputs) {
    const out = outputs[0][0];
    let i = 0;
    while (i < out.length && this.chunks.length) {
      const chunk = this.chunks[0];
      const n = Math.min(out.length - i, chunk.length - this.offset);
      out.set(chunk.subarray(this.offset, this.offset + n), i);
      i += n;
      this.offset += n;
      if (this.offset === chunk.length) {
        this.chunks.shift();
        this.offset = 0;
      }
    }
    out.fill(0, i);
    return true;
  }
}

registerProcessor("zentris-output", ZentrisOutput);
