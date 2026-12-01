#include "platform/miyoo/audio_pump.h"

#include <algorithm>
#include <cstring>

namespace zentris::miyoo {

AudioPump::AudioPump(int sample_rate, int channels, int target_ms)
    : sample_rate_(std::max(1, sample_rate)),
      channels_(std::clamp(channels, 1, 2)),
      frame_bytes_(channels_ * static_cast<int>(sizeof(int16_t))),
      target_frames_(std::clamp(sample_rate_ * target_ms / 1000, 1, kMaxFrames)) {}

int AudioPump::clock_queued_bytes(uint64_t now_ns) {
  if (end_ns_ < now_ns) end_ns_ = now_ns;  // ran dry (a stall, the device slept)
  const uint64_t ahead_frames = (end_ns_ - now_ns) * static_cast<uint64_t>(sample_rate_) /
                                1000000000ull;
  return static_cast<int>(std::min<uint64_t>(ahead_frames, kMaxFrames * 4)) * frame_bytes_;
}

int AudioPump::frames_wanted(const DspSpace* space, uint64_t now_ns) {
  int device_queued = 0;
  int room = kMaxFrames;
  if (space) {
    device_queued = std::max(0, space->total_bytes - space->free_bytes) / frame_bytes_;
    room = std::max(0, space->free_bytes - pending_bytes()) / frame_bytes_;
  } else {
    device_queued = clock_queued_bytes(now_ns) / frame_bytes_;
  }
  const int pending_frames = pending_bytes() / frame_bytes_;
  const int capacity = kMaxFrames - (pending_bytes() + frame_bytes_ - 1) / frame_bytes_;
  const int want = target_frames_ - device_queued - pending_frames;
  return std::max(0, std::min({want, room, capacity}));
}

void AudioPump::push(const int16_t* mono, int frames) {
  if (head_ > 0) {  // keep the pending bytes at the front
    std::memmove(buffer_, buffer_ + head_, static_cast<size_t>(tail_ - head_));
    tail_ -= head_;
    head_ = 0;
  }
  frames = std::min(frames, (static_cast<int>(sizeof buffer_) - tail_) / frame_bytes_);
  for (int i = 0; i < frames; ++i)
    for (int c = 0; c < channels_; ++c) {
      std::memcpy(buffer_ + tail_, &mono[i], sizeof(int16_t));
      tail_ += sizeof(int16_t);
    }
}

void AudioPump::consumed(int bytes, uint64_t now_ns) {
  bytes = std::clamp(bytes, 0, pending_bytes());
  head_ += bytes;
  if (head_ == tail_) head_ = tail_ = 0;

  // Clock pacing counts it whether or not GETOSPACE works; harmless when it does.
  if (end_ns_ < now_ns) end_ns_ = now_ns;
  const uint64_t bytes_per_s = static_cast<uint64_t>(sample_rate_) * frame_bytes_;
  end_ns_ += (static_cast<uint64_t>(bytes) * 1000000000ull + bytes_per_s - 1) / bytes_per_s;
}

}  // namespace zentris::miyoo
