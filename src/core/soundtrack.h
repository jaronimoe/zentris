// Zentris's adaptive chiptune soundtrack and sound effects, on top of the chip synthesizer.
//
// One relaxed 8-bar song in F major, in 10 stages that build on each other: each stage adds
// or varies a layer (drone, arpeggio, walking bass, hats, melody, drums, counter-melody, ...)
// and stage 10 is the climax, a whole step higher. Stage changes wait for the next bar.
// Row clears give the music a short lift, gaps a short lo-fi glitch that recovers.
#pragma once

#include <cstdint>

#include "audio/synth.h"

namespace zentris {

enum class Sfx : uint8_t { Move, Rotate, Lock, HardDrop, Select };

class Soundtrack {
 public:
  static constexpr int kStages = 10;
  static constexpr int kBars = 8;
  static constexpr int kStepsPerBar = 16;  // sixteenth notes
  static constexpr int kSampleRate = 22050;

  explicit Soundtrack(int sample_rate = kSampleRate);

  // Music for a game level (0-based): stage 1 at level 0, the climax from level 9 on.
  static int stage_for_level(int level);

  void start(int stage = 1);  // the song from its first bar
  void stop();                // music and effects off at once
  void set_stage(int stage);  // takes effect at the next bar, with a fill before it

  void clear(int lines);           // a rising flourish and a pump; 4 lines preview the next stage
  void gap(bool streak_broken);    // a lo-fi glitch, deeper when a streak was broken
  void set_paused(bool paused);    // muffled and quieter while paused
  void game_over();                // the music winds down like a stopping tape, then stops
  void play(Sfx sfx);              // not tied to the beat, so controls feel immediate
  void set_volume(float volume) { synth_.master = 0.85f * volume; }  // 0 mutes, 1 is full

  void render(int16_t* out, int frames);

  bool playing() const { return running_; }
  bool stinger_sounding() const;  // a clear flourish or gap buzz still rings
  int stage() const { return stage_; }
  int bar_stage() const { return bar_stage_; }  // what the current bar plays (a preview may differ)
  int bar() const { return bar_; }
  static double seconds_per_bar(int stage);
  const chip::BusFx& music_fx() const { return synth_.music_fx(); }
  long clipped_samples() const { return synth_.clipped_samples(); }

 private:
  struct Hit {
    int16_t note = -1;
    uint8_t len = 0;  // in steps
  };
  struct Phrase {
    int notes[12] = {};
    int count = 0;
    int index = 0;
    double interval = 0.0;  // samples between notes
    double timer = 0.0;     // samples until the next note
    chip::Instrument ins;
  };

  void begin_bar();
  void on_step();
  void hit(int voice, int note, int len, const chip::Instrument& ins, float velocity = 1.0f);
  void bass_step(int bar, int s);
  void drum_step(int bar, int s);
  void start_phrase(const int* notes, int count, double interval, const chip::Instrument& ins);
  void start_clear(int lines);
  void update_fx(int frames);
  double seconds_per_beat() const;

  chip::Synth synth_;
  int sample_rate_;

  bool running_ = false;
  bool paused_ = false;
  bool ending_ = false;
  int stage_ = 1;
  int pending_stage_ = 1;
  int bar_stage_ = 1;
  int step_ = 0;
  int bar_ = 0;
  bool preview_pending_ = false;
  bool cymbal_pending_ = false;
  int pending_clear_ = 0;
  double samples_per_step_ = 1.0;
  double step_timer_ = 0.0;
  int gate_[chip::Synth::kVoices] = {};

  Phrase phrase_;
  bool phrase_active_ = false;
  // Samples until the stinger voice's note is let go (0: none held). Its instruments sustain,
  // so without this a flourish's last note would ring on.
  int stinger_gate_ = 0;

  // Effect state, in seconds since the event.
  float duck_t_ = 1e9f;
  float duck_depth_ = 0.0f;
  float boost_hz_ = 0.0f;
  float damage_t_ = 1e9f;
  float damage_recovery_ = 1.0f;
  float damage_sag_ = 0.0f;
  float damage_ = 0.0f;  // 0 clean .. 1 fully glitched
  float lowpass_ = 2000.0f;
  float pause_mix_ = 0.0f;
  float tape_ = 1.0f;

  Hit melody_a_[kBars][kStepsPerBar];
  Hit melody_b_[kBars][kStepsPerBar];
  Hit guide_[kBars][kStepsPerBar];
  Hit thirds_[kBars][kStepsPerBar];
};

}  // namespace zentris
