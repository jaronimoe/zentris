#pragma once

#include <cstdint>

namespace zentris::miyoo {

// What SNDCTL_DSP_GETOSPACE reports about the OSS output buffer.
struct DspSpace {
  int free_bytes = 0;
  int total_bytes = 0;
};

// Keeps /dev/dsp topped up from the main loop, like the simulator's feed_audio: no audio
// thread, a non-blocking device, and a small queue so the sound effects still feel immediate.
// No Linux headers, so it is tested on the host. Each pass:
//
//   int n = pump.frames_wanted(have_space ? &space : nullptr, now);
//   if (n > 0) { music.render(mono, n); pump.push(mono, n); }
//   if (pump.pending_bytes()) { w = write(fd, pump.pending(), pump.pending_bytes());
//                               if (w > 0) pump.consumed(w, now); }
//
// What a short write leaves stays pending and goes out first next pass, so nothing is lost
// or reordered. When the driver can't say how full it is (no GETOSPACE), the pump paces by
// the clock instead, counting what it wrote against the time that passed.
class AudioPump {
 public:
  static constexpr int kMaxFrames = 4096;  // per pass, and what may wait pending

  AudioPump(int sample_rate, int channels, int target_ms);

  // Mono frames to render now. `space` is null when GETOSPACE isn't available.
  int frames_wanted(const DspSpace* space, uint64_t now_ns);

  // Appends `frames` mono samples, spread over the device's channels.
  void push(const int16_t* mono, int frames);

  const uint8_t* pending() const { return buffer_ + head_; }
  int pending_bytes() const { return tail_ - head_; }

  // `bytes` of pending() reached the device.
  void consumed(int bytes, uint64_t now_ns);

  int frame_bytes() const { return frame_bytes_; }
  int target_frames() const { return target_frames_; }

 private:
  // Bytes the device holds by the clock's estimate.
  int clock_queued_bytes(uint64_t now_ns);

  int sample_rate_;
  int channels_;
  int frame_bytes_;
  int target_frames_;
  uint64_t end_ns_ = 0;  // clock pacing: when what was written runs out
  int head_ = 0;
  int tail_ = 0;
  uint8_t buffer_[kMaxFrames * 2 * sizeof(int16_t)];  // up to stereo
};

}  // namespace zentris::miyoo
