// Read the first decoded channel. Never copy audio to a speaker or into logs.
class PcmMeter extends AudioWorkletProcessor {
  frames = 0;
  energy = 0;
  crossings = 0;
  last = 0;

  process(inputs) {
    const channel = inputs[0][0];
    if (!channel) return true;
    for (const sample of channel) {
      this.energy += sample * sample;
      if (sample >= 0 && this.last < 0) ++this.crossings;
      this.last = sample;
    }
    this.frames += channel.length;
    if (this.frames >= sampleRate / 20) {
      this.port.postMessage({
        frames: this.frames, energy: this.energy, crossings: this.crossings
      });
      this.frames = this.energy = this.crossings = 0;
    }
    return true;
  }
}
registerProcessor('pcm-meter', PcmMeter);
