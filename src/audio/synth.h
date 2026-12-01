// A small chip-style synthesizer: pulse, triangle and noise voices mixed to mono 16-bit.
// Hardware-free and deterministic (the same calls give the same samples), and it knows
// nothing about any game: a game drives it with note_on/note_off and the music bus effects.
#pragma once

#include <cstdint>

namespace chip {

enum class Wave : uint8_t { Pulse, Triangle, Noise };

// Pulse widths, as on the NES: thin and nasal (12.5%) to round and hollow (50%).
enum class Duty : uint8_t { Eighth, Quarter, Half, ThreeQuarters };

struct Instrument {
  Wave wave = Wave::Pulse;
  Duty duty = Duty::Half;
  float volume = 0.2f;          // peak level, 0..1
  float attack = 0.005f;        // seconds up to the peak
  float decay = 0.1f;           // seconds from the peak down to the sustain level
  float sustain = 0.6f;         // level while held, as a fraction of the peak (0: one-shot)
  float release = 0.08f;        // seconds down to silence after note_off
  float slide = 0.0f;           // pitch change in semitones per second, from note-on
  float vibrato_depth = 0.0f;   // semitones
  float vibrato_rate = 5.5f;    // Hz
  float vibrato_delay = 0.25f;  // seconds after note-on before the vibrato starts
  bool short_noise = false;     // metallic, tonal noise instead of hiss
};

// Each voice plays on one of two buses. Only the music bus goes through BusFx, so sound
// effects stay clean while the music is filtered, ducked or crushed.
enum class Bus : uint8_t { Music, Effects };

struct BusFx {
  float gain = 1.0f;
  float pitch = 0.0f;           // semitones added to every music voice
  float lowpass_hz = 20000.0f;  // one-pole low-pass
  float crush_bits = 16.0f;     // amplitude resolution; 16 = off
  float crush_hold = 1.0f;      // keep each sample this many samples (lo-fi rate); 1 = off
};

class Synth {
 public:
  static constexpr int kVoices = 10;

  explicit Synth(int sample_rate);

  int sample_rate() const { return sample_rate_; }

  void set_bus(int voice, Bus bus);
  // Starts (or restarts, without a click) a note. `note` is a MIDI number and may be
  // fractional; for noise it sets how bright the hiss is.
  void note_on(int voice, float note, const Instrument& instrument, float velocity = 1.0f);
  void note_off(int voice);
  void silence();  // every voice off at once
  bool sounding(int voice) const;

  BusFx& music_fx() { return fx_; }
  const BusFx& music_fx() const { return fx_; }
  float master = 0.8f;

  void render(int16_t* out, int frames);

  // Samples that had to be clamped since construction (a mix that is too loud).
  long clipped_samples() const { return clipped_; }

 private:
  enum class Stage : uint8_t { Off, Attack, Decay, Sustain, Release };
  struct Voice {
    Instrument ins;
    Bus bus = Bus::Music;
    Stage stage = Stage::Off;
    float note = 60.0f;
    float velocity = 1.0f;
    float env = 0.0f;
    float age = 0.0f;
    float attack_inc = 0.0f;
    float decay_inc = 0.0f;
    float release_inc = 0.0f;
    uint32_t phase = 0;
    uint32_t step = 0;
    uint32_t duty = 0x80000000u;
    uint16_t lfsr = 1;
    float noise_acc = 0.0f;
    float noise_rate = 0.0f;
  };

  float oscillator(Voice& v);
  void envelope(Voice& v);
  void update_pitch(Voice& v);
  void control_update();

  int sample_rate_;
  Voice voices_[kVoices];
  BusFx fx_;
  int control_left_ = 0;
  float lp_ = 0.0f;
  float lp_coef_ = 1.0f;
  float held_ = 0.0f;
  float hold_acc_ = 0.0f;
  float crush_levels_ = 0.0f;
  float dc_x_ = 0.0f;
  float dc_y_ = 0.0f;
  long clipped_ = 0;
};

}  // namespace chip
