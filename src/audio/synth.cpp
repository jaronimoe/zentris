#include "audio/synth.h"

#include <algorithm>
#include <cmath>

#include "audio/notes.h"

namespace chip {

namespace {

// Pitches, vibrato and the bus effects are recomputed every this many samples.
constexpr int kControlInterval = 32;
constexpr float kTwoPi = 6.2831853f;

uint32_t duty_threshold(Duty duty) {
  switch (duty) {
    case Duty::Eighth: return 0x20000000u;
    case Duty::Quarter: return 0x40000000u;
    case Duty::Half: return 0x80000000u;
    case Duty::ThreeQuarters: return 0xC0000000u;
  }
  return 0x80000000u;
}

}  // namespace

Synth::Synth(int sample_rate) : sample_rate_(sample_rate) { control_update(); }

void Synth::set_bus(int voice, Bus bus) {
  if (voice >= 0 && voice < kVoices) voices_[voice].bus = bus;
}

void Synth::note_on(int voice, float note, const Instrument& instrument, float velocity) {
  if (voice < 0 || voice >= kVoices) return;
  Voice& v = voices_[voice];
  const float sr = static_cast<float>(sample_rate_);
  v.ins = instrument;
  v.note = note;
  v.velocity = velocity;
  v.age = 0.0f;
  v.duty = duty_threshold(instrument.duty);
  v.attack_inc = 1.0f / std::max(1.0f, instrument.attack * sr);
  v.decay_inc = (1.0f - instrument.sustain) / std::max(1.0f, instrument.decay * sr);
  if (instrument.sustain <= 0.0f) v.decay_inc = 1.0f / std::max(1.0f, instrument.decay * sr);
  // Restarting from the current level (not from zero) avoids a click on repeated notes.
  v.stage = Stage::Attack;
  update_pitch(v);
}

void Synth::note_off(int voice) {
  if (voice < 0 || voice >= kVoices) return;
  Voice& v = voices_[voice];
  if (v.stage == Stage::Off || v.stage == Stage::Release) return;
  v.release_inc = v.env / std::max(1.0f, v.ins.release * static_cast<float>(sample_rate_));
  v.stage = Stage::Release;
}

void Synth::silence() {
  for (Voice& v : voices_) {
    v.stage = Stage::Off;
    v.env = 0.0f;
  }
}

bool Synth::sounding(int voice) const {
  return voice >= 0 && voice < kVoices && voices_[voice].stage != Stage::Off;
}

void Synth::update_pitch(Voice& v) {
  float note = v.note + v.ins.slide * v.age;
  if (v.ins.vibrato_depth > 0.0f && v.age > v.ins.vibrato_delay)
    note += v.ins.vibrato_depth *
            std::sin(kTwoPi * v.ins.vibrato_rate * (v.age - v.ins.vibrato_delay));
  if (v.bus == Bus::Music) note += fx_.pitch;
  const float sr = static_cast<float>(sample_rate_);
  const float hz = note_hz(note);
  if (v.ins.wave == Wave::Noise) {
    v.noise_rate = std::min(8.0f, hz * 4.0f / sr);
  } else {
    const float cycles = std::min(hz / sr, 0.49f);
    v.step = static_cast<uint32_t>(cycles * 4294967296.0f);
  }
}

void Synth::control_update() {
  const float sr = static_cast<float>(sample_rate_);
  const float dt = kControlInterval / sr;
  for (Voice& v : voices_) {
    if (v.stage == Stage::Off) continue;
    v.age += dt;
    update_pitch(v);
  }
  const float cutoff = std::clamp(fx_.lowpass_hz, 20.0f, sr * 0.45f);
  lp_coef_ = 1.0f - std::exp(-kTwoPi * cutoff / sr);
  crush_levels_ = fx_.crush_bits >= 15.5f ? 0.0f : std::exp2(std::max(1.0f, fx_.crush_bits) - 1.0f);
}

float Synth::oscillator(Voice& v) {
  switch (v.ins.wave) {
    case Wave::Pulse:
      v.phase += v.step;
      return v.phase < v.duty ? 1.0f : -1.0f;
    case Wave::Triangle: {
      // 32 steps of 4 bits, like the NES triangle channel.
      v.phase += v.step;
      const int idx = static_cast<int>(v.phase >> 27);
      const int level = idx < 16 ? 15 - idx : idx - 16;
      return level / 7.5f - 1.0f;
    }
    case Wave::Noise:
      v.noise_acc += v.noise_rate;
      while (v.noise_acc >= 1.0f) {
        v.noise_acc -= 1.0f;
        const int tap = v.ins.short_noise ? 6 : 1;
        const uint16_t bit = (v.lfsr ^ (v.lfsr >> tap)) & 1u;
        v.lfsr = static_cast<uint16_t>((v.lfsr >> 1) | (bit << 14));
      }
      return (v.lfsr & 1u) ? 1.0f : -1.0f;
  }
  return 0.0f;
}

void Synth::envelope(Voice& v) {
  switch (v.stage) {
    case Stage::Off:
    case Stage::Sustain:
      break;
    case Stage::Attack:
      v.env += v.attack_inc;
      if (v.env >= 1.0f) {
        v.env = 1.0f;
        v.stage = Stage::Decay;
      }
      break;
    case Stage::Decay:
      v.env -= v.decay_inc;
      if (v.env <= v.ins.sustain) {
        if (v.ins.sustain <= 0.0f) {
          v.env = 0.0f;
          v.stage = Stage::Off;
        } else {
          v.env = v.ins.sustain;
          v.stage = Stage::Sustain;
        }
      }
      break;
    case Stage::Release:
      v.env -= v.release_inc;
      if (v.env <= 0.0f) {
        v.env = 0.0f;
        v.stage = Stage::Off;
      }
      break;
  }
}

void Synth::render(int16_t* out, int frames) {
  for (int i = 0; i < frames; ++i) {
    if (control_left_ <= 0) {
      control_update();
      control_left_ = kControlInterval;
    }
    --control_left_;

    float music = 0.0f;
    float effects = 0.0f;
    for (Voice& v : voices_) {
      if (v.stage == Stage::Off) continue;
      const float s = oscillator(v) * v.env * v.ins.volume * v.velocity;
      envelope(v);
      (v.bus == Bus::Music ? music : effects) += s;
    }

    // Music bus: gain, low-pass, then the lo-fi crush (after the filter, so it stays gritty).
    music *= fx_.gain;
    lp_ += lp_coef_ * (music - lp_);
    music = lp_;
    hold_acc_ += 1.0f;
    if (hold_acc_ >= fx_.crush_hold) {
      hold_acc_ -= fx_.crush_hold;
      if (hold_acc_ >= fx_.crush_hold) hold_acc_ = 0.0f;
      held_ = music;
    }
    music = held_;
    if (crush_levels_ > 0.0f) music = std::round(music * crush_levels_) / crush_levels_;

    // Pulse waves carry a DC offset (more so the thin ones): a gentle high-pass removes it.
    const float x = music + effects;
    dc_y_ = x - dc_x_ + 0.995f * dc_y_;
    dc_x_ = x;

    float mix = dc_y_ * master;
    if (mix > 1.0f) {
      mix = 1.0f;
      ++clipped_;
    } else if (mix < -1.0f) {
      mix = -1.0f;
      ++clipped_;
    }
    out[i] = static_cast<int16_t>(std::lrint(mix * 32767.0f));
  }
}

}  // namespace chip
