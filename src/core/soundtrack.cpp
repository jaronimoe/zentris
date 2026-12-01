#include "core/soundtrack.h"

#include <algorithm>
#include <cmath>

#include "audio/notes.h"

namespace zentris {

namespace {

using chip::Duty;
using chip::Instrument;
using chip::Wave;

enum VoiceId : int {
  kLead,
  kArp,
  kCounter,
  kBass,
  kDrums,  // hats and snare
  kKick,
  kSfxTone,     // controls: move, rotate, lock, drop
  kSfxStinger,  // clear flourishes, the gap buzz
  kSfxNoise,    // cymbals, crunches, drop noise
  kVoiceCount,
};
static_assert(kVoiceCount <= chip::Synth::kVoices, "not enough synth voices");
constexpr int kMusicVoices = kSfxTone;

// ---------------------------------------------------------------------------------------------
// The arrangement of each stage. Every stage keeps what came before and adds or varies one
// thing, so moving up a level never breaks the music.

enum class Bass : uint8_t { None, Drone, Walk, Syncopated };
enum class Arp : uint8_t { None, Eighths, Sixteenths };
enum class Lead : uint8_t { None, A, B };
enum class Counter : uint8_t { None, GuideTones, Thirds };
enum class Drums : uint8_t { None, Hats, Groove, Groove16, Climax };

struct Arrangement {
  float bpm;
  int transpose;     // semitones
  float lowpass_hz;  // the higher the stage, the brighter
  Bass bass;
  Arp arp;
  Lead lead;
  Counter counter;
  Drums drums;
};

constexpr Arrangement kArrangements[Soundtrack::kStages] = {
    // bpm  key  bright  bass               arp               lead     counter               drums
    {84, 0, 1800, Bass::Drone, Arp::None, Lead::None, Counter::None, Drums::None},           // 1
    {86, 0, 2400, Bass::Drone, Arp::Eighths, Lead::None, Counter::None, Drums::None},        // 2
    {88, 0, 3000, Bass::Walk, Arp::Eighths, Lead::None, Counter::None, Drums::None},         // 3
    {90, 0, 3600, Bass::Walk, Arp::Eighths, Lead::None, Counter::None, Drums::Hats},         // 4
    {92, 0, 4300, Bass::Walk, Arp::Eighths, Lead::A, Counter::None, Drums::Hats},            // 5
    {95, 0, 5000, Bass::Walk, Arp::Eighths, Lead::A, Counter::None, Drums::Groove},          // 6
    {98, 0, 5800, Bass::Walk, Arp::Eighths, Lead::A, Counter::GuideTones, Drums::Groove},    // 7
    {101, 0, 6800, Bass::Walk, Arp::Sixteenths, Lead::A, Counter::GuideTones, Drums::Groove16},  // 8
    {104, 0, 8000, Bass::Syncopated, Arp::Sixteenths, Lead::B, Counter::GuideTones, Drums::Groove16},  // 9
    {108, 2, 9500, Bass::Syncopated, Arp::Sixteenths, Lead::B, Counter::Thirds, Drums::Climax},  // 10
};

// ---------------------------------------------------------------------------------------------
// The song: one chord per bar in F major,
// Fmaj7 | Am7 | Bbmaj7 | Cadd9 | Dm7 | Am7 | Gm7 | C7sus4.

struct Chord {
  int root;      // for the bass, octave 2-3
  int tones[4];  // close voicing for the arpeggio, octave 4-5, ascending
};

constexpr Chord kChords[Soundtrack::kBars] = {
    {41, {65, 69, 72, 76}},  // Fmaj7   F A C E
    {45, {64, 67, 69, 72}},  // Am7     E G A C
    {46, {65, 69, 70, 74}},  // Bbmaj7  F A Bb D
    {48, {67, 72, 74, 76}},  // Cadd9   G C D E
    {50, {65, 69, 72, 74}},  // Dm7     F A C D
    {45, {64, 67, 69, 72}},  // Am7     E G A C
    {43, {65, 67, 70, 74}},  // Gm7     F G Bb D
    {48, {65, 67, 70, 72}},  // C7sus4  F G Bb C
};

// Melodies, one bar per line, one token per eighth note: a note starts, "." holds, "-" rests.
const char* const kMelodyA[Soundtrack::kBars] = {
    "E5 . . . C5 . A4 .",
    "G4 . A4 . C5 . . .",
    "D5 . . . C5 . A4 .",
    "G4 . . . . . - -",
    "F4 . A4 . C5 . D5 .",
    "E5 . . . C5 . . .",
    "D5 . Bb4 . A4 . G4 .",
    "G4 . A4 . Bb4 . C5 .",
};

// The variation from stage 9 on: higher, busier, the same contour.
const char* const kMelodyB[Soundtrack::kBars] = {
    "E5 . F5 E5 C5 . A4 C5",
    "G5 . E5 . C5 . A4 .",
    "D5 . F5 . A5 . F5 .",
    "G5 . . . E5 . C5 .",
    "F5 . E5 . D5 . A4 .",
    "C5 . E5 . A5 . G5 .",
    "F5 . D5 . Bb4 . D5 .",
    "C5 . . . F5 . G5 .",
};

// A slow counter-line on the chords' guide tones, under the melody.
const char* const kGuideTones[Soundtrack::kBars] = {
    "C5 . . . A4 . . .",
    "G4 . . . E4 . . .",
    "F4 . . . A4 . . .",
    "G4 . . . . . . .",
    "A4 . . . F4 . . .",
    "E4 . . . G4 . . .",
    "G4 . . . F4 . . .",
    "F4 . . . G4 . . .",
};

// ---------------------------------------------------------------------------------------------
// Instruments.

Instrument make(Wave wave, Duty duty, float volume, float attack, float decay, float sustain,
                float release, float slide = 0.0f, float vibrato = 0.0f) {
  Instrument ins;
  ins.wave = wave;
  ins.duty = duty;
  ins.volume = volume;
  ins.attack = attack;
  ins.decay = decay;
  ins.sustain = sustain;
  ins.release = release;
  ins.slide = slide;
  ins.vibrato_depth = vibrato;
  return ins;
}

const Instrument kDrone = make(Wave::Triangle, Duty::Half, 0.24f, 0.05f, 0.8f, 0.55f, 0.35f);
const Instrument kWalk = make(Wave::Triangle, Duty::Half, 0.30f, 0.005f, 0.25f, 0.45f, 0.06f);
const Instrument kArpSoft = make(Wave::Pulse, Duty::Eighth, 0.055f, 0.002f, 0.2f, 0.15f, 0.08f);
const Instrument kArpFast = make(Wave::Pulse, Duty::Eighth, 0.045f, 0.002f, 0.09f, 0.1f, 0.04f);
const Instrument kLeadA =
    make(Wave::Pulse, Duty::Quarter, 0.11f, 0.01f, 0.3f, 0.55f, 0.15f, 0.0f, 0.12f);
const Instrument kLeadB =
    make(Wave::Pulse, Duty::Half, 0.10f, 0.008f, 0.25f, 0.6f, 0.15f, 0.0f, 0.18f);
const Instrument kGuide = make(Wave::Pulse, Duty::Quarter, 0.06f, 0.04f, 0.4f, 0.7f, 0.25f);
const Instrument kThirds =
    make(Wave::Pulse, Duty::Eighth, 0.065f, 0.01f, 0.3f, 0.6f, 0.15f, 0.0f, 0.15f);
const Instrument kHat = make(Wave::Noise, Duty::Half, 0.04f, 0.001f, 0.035f, 0.0f, 0.01f);
const Instrument kOpenHat = make(Wave::Noise, Duty::Half, 0.035f, 0.001f, 0.2f, 0.0f, 0.05f);
const Instrument kSnare = make(Wave::Noise, Duty::Half, 0.10f, 0.001f, 0.15f, 0.0f, 0.05f);
const Instrument kKickDrum =
    make(Wave::Triangle, Duty::Half, 0.34f, 0.001f, 0.16f, 0.0f, 0.03f, -110.0f);
const Instrument kCymbal = make(Wave::Noise, Duty::Half, 0.045f, 0.01f, 1.4f, 0.0f, 0.3f);

const Instrument kClearArp = make(Wave::Pulse, Duty::Quarter, 0.09f, 0.002f, 0.12f, 0.3f, 0.1f);
const Instrument kGapBuzz =
    make(Wave::Pulse, Duty::Half, 0.10f, 0.002f, 0.35f, 0.3f, 0.15f, -14.0f);
Instrument gap_crunch() {
  Instrument ins = make(Wave::Noise, Duty::Half, 0.08f, 0.001f, 0.25f, 0.0f, 0.05f);
  ins.short_noise = true;
  return ins;
}
const Instrument kGapCrunch = gap_crunch();

const Instrument kMoveTick = make(Wave::Pulse, Duty::Eighth, 0.04f, 0.001f, 0.025f, 0.0f, 0.01f);
const Instrument kRotateBlip =
    make(Wave::Pulse, Duty::Quarter, 0.05f, 0.001f, 0.05f, 0.0f, 0.02f, 40.0f);
const Instrument kLockThud =
    make(Wave::Triangle, Duty::Half, 0.20f, 0.001f, 0.08f, 0.0f, 0.02f, -50.0f);
const Instrument kDropThud =
    make(Wave::Triangle, Duty::Half, 0.26f, 0.001f, 0.14f, 0.0f, 0.03f, -70.0f);
const Instrument kDropNoise = make(Wave::Noise, Duty::Half, 0.11f, 0.001f, 0.12f, 0.0f, 0.03f);
const Instrument kSelectBlip = make(Wave::Pulse, Duty::Quarter, 0.06f, 0.001f, 0.09f, 0.0f, 0.03f);

// ---------------------------------------------------------------------------------------------

bool in_f_major(int note) {
  static const bool kScale[12] = {true, false, true, false, true,  true,
                                  false, true, false, true, true, false};
  return kScale[((note % 12) + 12) % 12];
}

// The note `degrees` scale steps below `note` in F major (2 = a third below).
int diatonic_below(int note, int degrees) {
  int n = note;
  for (int count = 0; count < degrees;) {
    --n;
    if (in_f_major(n)) ++count;
  }
  return n;
}

}  // namespace

// Parses one melody bar (eighth-note tokens) into sixteenth-note steps.
template <typename HitT>
static void parse_bar(const char* line, HitT* out) {
  int step = 0;
  int last = -1;
  const char* p = line;
  while (*p && step < Soundtrack::kStepsPerBar) {
    while (*p == ' ') ++p;
    if (!*p) break;
    int used = 0;
    const int note = chip::parse_note(p, &used);
    if (note >= 0) {
      out[step].note = static_cast<int16_t>(note);
      out[step].len = 2;
      last = step;
      p += used;
    } else {
      if (*p == '.' && last >= 0) out[last].len = static_cast<uint8_t>(out[last].len + 2);
      if (*p == '-') last = -1;
      ++p;
    }
    step += 2;
  }
}

Soundtrack::Soundtrack(int sample_rate) : synth_(sample_rate), sample_rate_(sample_rate) {
  for (int v = kSfxTone; v < kVoiceCount; ++v) synth_.set_bus(v, chip::Bus::Effects);
  synth_.master = 0.85f;
  for (int b = 0; b < kBars; ++b) {
    parse_bar(kMelodyA[b], melody_a_[b]);
    parse_bar(kMelodyB[b], melody_b_[b]);
    parse_bar(kGuideTones[b], guide_[b]);
    for (int s = 0; s < kStepsPerBar; ++s) {
      const Hit& h = melody_b_[b][s];
      if (h.len) thirds_[b][s] = {static_cast<int16_t>(diatonic_below(h.note, 2)), h.len};
    }
  }
}

int Soundtrack::stage_for_level(int level) { return std::clamp(level + 1, 1, kStages); }

double Soundtrack::seconds_per_bar(int stage) {
  return 4.0 * 60.0 / kArrangements[std::clamp(stage, 1, kStages) - 1].bpm;
}

double Soundtrack::seconds_per_beat() const {
  return samples_per_step_ * 4.0 / sample_rate_;
}

void Soundtrack::start(int stage) {
  synth_.silence();
  stage_ = pending_stage_ = bar_stage_ = std::clamp(stage, 1, kStages);
  running_ = true;
  paused_ = ending_ = false;
  step_ = bar_ = 0;
  step_timer_ = 0.0;
  preview_pending_ = cymbal_pending_ = false;
  pending_clear_ = 0;
  phrase_active_ = false;
  stinger_gate_ = 0;
  for (int& g : gate_) g = 0;
  duck_t_ = damage_t_ = 1e9f;
  duck_depth_ = boost_hz_ = damage_ = damage_sag_ = pause_mix_ = 0.0f;
  tape_ = 1.0f;
  lowpass_ = kArrangements[stage_ - 1].lowpass_hz;
  samples_per_step_ = sample_rate_ * 60.0 / (kArrangements[stage_ - 1].bpm * 4.0);
  update_fx(0);
}

void Soundtrack::stop() {
  running_ = false;
  ending_ = false;
  phrase_active_ = false;
  stinger_gate_ = 0;
  synth_.silence();
}

void Soundtrack::set_stage(int stage) { pending_stage_ = std::clamp(stage, 1, kStages); }

void Soundtrack::clear(int lines) {
  if (!running_ || ending_) return;
  pending_clear_ = std::max(pending_clear_, std::clamp(lines, 1, 4));
  if (lines >= 4) preview_pending_ = true;
}

void Soundtrack::gap(bool streak_broken) {
  if (!running_ || ending_) return;
  damage_t_ = 0.0f;
  damage_recovery_ = static_cast<float>(seconds_per_bar(stage_) * (streak_broken ? 2.0 : 1.0));
  damage_sag_ = streak_broken ? 1.6f : 0.8f;
  // The melody drops out at once and comes back once the glitch has mostly passed.
  synth_.note_off(kLead);
  synth_.note_off(kCounter);
  gate_[kLead] = gate_[kCounter] = 0;
  if (streak_broken) {
    const int notes[2] = {52, 46};  // a falling tritone
    start_phrase(notes, 2, 0.12 * sample_rate_, kGapBuzz);
  } else {
    synth_.note_on(kSfxStinger, 50.0f, kGapBuzz);
    stinger_gate_ = static_cast<int>(0.24 * sample_rate_);  // two of the phrase's notes
    phrase_active_ = false;
  }
  synth_.note_on(kSfxNoise, 62.0f, kGapCrunch);
}

void Soundtrack::set_paused(bool paused) { paused_ = paused; }

bool Soundtrack::stinger_sounding() const { return synth_.sounding(kSfxStinger); }

void Soundtrack::game_over() {
  if (running_) ending_ = true;
}

void Soundtrack::play(Sfx sfx) {
  switch (sfx) {
    case Sfx::Move: synth_.note_on(kSfxTone, 88.0f, kMoveTick); break;
    case Sfx::Rotate: synth_.note_on(kSfxTone, 79.0f, kRotateBlip); break;
    case Sfx::Lock: synth_.note_on(kSfxTone, 45.0f, kLockThud); break;
    case Sfx::HardDrop:
      synth_.note_on(kSfxTone, 40.0f, kDropThud);
      synth_.note_on(kSfxNoise, 70.0f, kDropNoise);
      break;
    case Sfx::Select: synth_.note_on(kSfxTone, 84.0f, kSelectBlip); break;
  }
}

void Soundtrack::hit(int voice, int note, int len, const Instrument& ins, float velocity) {
  synth_.note_on(voice, static_cast<float>(note), ins, velocity);
  gate_[voice] = len;
}

void Soundtrack::start_phrase(const int* notes, int count, double interval, const Instrument& ins) {
  phrase_.count = std::min(count, 12);
  for (int i = 0; i < phrase_.count; ++i) phrase_.notes[i] = notes[i];
  phrase_.index = 0;
  phrase_.interval = interval;
  phrase_.timer = 0.0;
  phrase_.ins = ins;
  phrase_active_ = true;
}

void Soundtrack::start_clear(int lines) {
  // A quick rising run over the current chord, longer for more lines, in thirty-seconds.
  static const int kLength[5] = {0, 3, 4, 6, 9};
  const Chord& c = kChords[bar_];
  const int tr = kArrangements[bar_stage_ - 1].transpose;
  int notes[12];
  const int count = kLength[lines];
  for (int i = 0; i < count; ++i) notes[i] = c.tones[i % 4] + 12 * (1 + i / 4) + tr;
  start_phrase(notes, count, samples_per_step_ / 2.0, kClearArp);
  duck_t_ = 0.0f;
  duck_depth_ = 0.15f + 0.1f * lines;
  boost_hz_ = 1200.0f * lines;
}

void Soundtrack::begin_bar() {
  bar_ = (step_ / kStepsPerBar) % kBars;
  if (pending_stage_ != stage_) {
    stage_ = pending_stage_;
    cymbal_pending_ = true;
  }
  bar_stage_ = stage_;
  if (preview_pending_) {
    bar_stage_ = std::min(stage_ + 1, kStages);
    preview_pending_ = false;
    cymbal_pending_ = true;
  }
  samples_per_step_ = sample_rate_ * 60.0 / (kArrangements[bar_stage_ - 1].bpm * 4.0);
  if (cymbal_pending_) {
    synth_.note_on(kSfxNoise, 104.0f, kCymbal);
    cymbal_pending_ = false;
  }
}

void Soundtrack::bass_step(int b, int s) {
  const Arrangement& a = kArrangements[bar_stage_ - 1];
  const int root = kChords[b].root + a.transpose;
  int approach = kChords[(b + 1) % kBars].root + a.transpose - 1;  // a half step below the next root
  while (approach < root) approach += 12;
  switch (a.bass) {
    case Bass::None: break;
    case Bass::Drone:
      if (s == 0) hit(kBass, root, 8, kDrone);
      if (s == 8) hit(kBass, root + 7, 8, kDrone);
      break;
    case Bass::Walk:
      if (s % 4 == 0) {
        const int beat = s / 4;
        const bool lead_in = beat == 3 && b % 2 == 1;
        const int n = beat == 0 ? root : beat == 2 ? root + 12 : lead_in ? approach : root + 7;
        hit(kBass, n, 3, kWalk);
      }
      break;
    case Bass::Syncopated: {
      struct Note { int step, interval, len; };
      static const Note kPattern[] = {{0, 0, 3},  {3, 0, 2},   {6, 12, 2}, {8, 7, 3},
                                      {11, 7, 1}, {12, 12, 2}, {14, -1, 2}};
      for (const Note& n : kPattern)
        if (n.step == s) hit(kBass, n.interval < 0 ? approach : root + n.interval, n.len, kWalk);
      break;
    }
  }
}

void Soundtrack::drum_step(int b, int s) {
  const Drums drums = kArrangements[bar_stage_ - 1].drums;
  if (drums == Drums::None) return;
  // A fill on the last beat before a new stage, and twice per loop at the climax.
  const bool fill = s >= 12 && (pending_stage_ != stage_ || preview_pending_ ||
                                (drums == Drums::Climax && (b == 3 || b == 7)));
  const bool has_snare = drums != Drums::Hats;

  if (fill) {
    if (has_snare)
      hit(kDrums, 90 + (s - 12), 1, kSnare, 0.55f + 0.15f * (s - 12));
    else
      hit(kDrums, 110, 1, kHat, 0.6f + 0.13f * (s - 12));
  } else if (has_snare && (s == 4 || s == 12)) {
    hit(kDrums, 92, 2, kSnare);
  } else if (drums == Drums::Climax && s % 4 == 2) {
    hit(kDrums, 108, 2, kOpenHat);
  } else if (drums == Drums::Groove16 || drums == Drums::Climax) {
    hit(kDrums, 110, 1, kHat, s % 2 == 0 ? 0.9f : 0.5f);
  } else if (s % 2 == 0) {
    hit(kDrums, 110, 1, kHat, s % 4 == 2 ? 1.0f : 0.6f);
  }

  if (has_snare) {
    const bool kick = s == 0 || s == 8 ||
                      (drums >= Drums::Groove16 && s == 10) || (drums == Drums::Climax && s == 6);
    if (kick) hit(kKick, 52, 2, kKickDrum);
  }
}

void Soundtrack::on_step() {
  const int s = step_ % kStepsPerBar;
  if (s == 0) begin_bar();
  for (int v = 0; v < kMusicVoices; ++v)
    if (gate_[v] > 0 && --gate_[v] == 0) synth_.note_off(v);

  const Arrangement& a = kArrangements[bar_stage_ - 1];
  const int b = bar_;
  const Chord& chord = kChords[b];
  const bool melody_on = damage_ < 0.3f;

  bass_step(b, s);

  if (a.arp == Arp::Eighths && s % 2 == 0) {
    static const int kPattern[8] = {0, 2, 1, 3, 0, 2, 1, 3};
    hit(kArp, chord.tones[kPattern[s / 2]] + a.transpose, 2, kArpSoft, s % 4 == 0 ? 1.0f : 0.75f);
  } else if (a.arp == Arp::Sixteenths) {
    static const int kPattern[16] = {0, 1, 2, 3, 4, 3, 2, 1, 0, 1, 2, 3, 4, 5, 4, 3};
    const int i = kPattern[s];
    const int note = i < 4 ? chord.tones[i] : chord.tones[i - 4] + 12;
    hit(kArp, note + a.transpose, 1, kArpFast, s % 4 == 0 ? 1.0f : 0.7f);
  }

  if (melody_on && a.lead != Lead::None) {
    const Hit& h = (a.lead == Lead::A ? melody_a_ : melody_b_)[b][s];
    if (h.len) hit(kLead, h.note + a.transpose, h.len, a.lead == Lead::A ? kLeadA : kLeadB);
  }
  if (melody_on && a.counter != Counter::None) {
    const bool thirds = a.counter == Counter::Thirds;
    const Hit& h = (thirds ? thirds_ : guide_)[b][s];
    if (h.len) hit(kCounter, h.note + a.transpose, h.len, thirds ? kThirds : kGuide);
  }

  drum_step(b, s);

  if (pending_clear_ > 0) {
    start_clear(pending_clear_);
    pending_clear_ = 0;
  }
  ++step_;
}

void Soundtrack::update_fx(int frames) {
  const float dt = static_cast<float>(frames) / sample_rate_;
  chip::BusFx& fx = synth_.music_fx();
  const float beat = static_cast<float>(seconds_per_beat());

  // Clear: a quick dip, a swell a little above normal over one beat, back by the second.
  float gain = 1.0f;
  duck_t_ += dt;
  if (duck_t_ < 2.0f * beat) {
    const float x = duck_t_ / beat;
    const float low = 1.0f - duck_depth_;
    const float high = 1.0f + 0.25f * duck_depth_;
    if (x < 0.08f)
      gain = low;
    else if (x < 1.0f)
      gain = low + (high - low) * (x - 0.08f) / 0.92f;
    else
      gain = high + (1.0f - high) * (x - 1.0f);
  }
  boost_hz_ *= std::exp(-dt / 0.6f);

  // Gap: the glitch hits within 0.1 s and fades out over the recovery time.
  damage_t_ += dt;
  constexpr float kAttack = 0.1f;
  if (damage_t_ < kAttack)
    damage_ = damage_t_ / kAttack;
  else
    damage_ = std::max(0.0f, 1.0f - (damage_t_ - kAttack) / damage_recovery_);
  float pitch = -damage_sag_ * damage_;

  // Pause: muffled and quieter, gliding in and out.
  const float pause_target = paused_ ? 1.0f : 0.0f;
  pause_mix_ += (pause_target - pause_mix_) * std::min(1.0f, dt / 0.25f);
  gain *= 1.0f - 0.45f * pause_mix_;

  float target = kArrangements[bar_stage_ - 1].lowpass_hz + boost_hz_;
  target += (450.0f - target) * pause_mix_;
  lowpass_ += (target - lowpass_) * (1.0f - std::exp(-dt / 0.2f));

  // Game over: pitch and tempo sink like a tape stopping.
  if (ending_) {
    tape_ -= dt / 1.6f;
    if (tape_ <= 0.0f) {
      stop();
      tape_ = 0.0f;
    }
    pitch += 12.0f * std::log2(std::max(tape_, 0.06f));
    gain *= tape_;
  }

  fx.gain = gain;
  fx.pitch = pitch;
  fx.lowpass_hz = lowpass_;
  fx.crush_bits = 16.0f - 11.0f * damage_;
  fx.crush_hold = 1.0f + 3.0f * damage_;
}

void Soundtrack::render(int16_t* out, int frames) {
  constexpr int kChunk = 64;
  while (frames > 0) {
    if (running_ && step_timer_ <= 0.0) {
      on_step();
      step_timer_ += samples_per_step_;
    }
    if (phrase_active_ && phrase_.timer <= 0.0) {
      synth_.note_on(kSfxStinger, static_cast<float>(phrase_.notes[phrase_.index]), phrase_.ins);
      // Each note is held until the next one is due; the last one then rings out.
      stinger_gate_ = std::max(1, static_cast<int>(std::ceil(phrase_.interval)));
      phrase_.timer += phrase_.interval;
      if (++phrase_.index >= phrase_.count) phrase_active_ = false;
    }
    int n = std::min(frames, kChunk);
    if (running_) n = std::min(n, static_cast<int>(std::ceil(step_timer_ / std::max(tape_, 0.05f))));
    if (phrase_active_) n = std::min(n, static_cast<int>(std::ceil(phrase_.timer)));
    if (stinger_gate_ > 0) n = std::min(n, stinger_gate_);
    n = std::max(n, 1);

    update_fx(n);
    synth_.render(out, n);
    out += n;
    frames -= n;
    step_timer_ -= n * (ending_ ? std::max(tape_, 0.05f) : 1.0f);
    if (phrase_active_) phrase_.timer -= n;
    if (stinger_gate_ > 0 && (stinger_gate_ -= n) <= 0) {
      stinger_gate_ = 0;
      synth_.note_off(kSfxStinger);
    }
  }
}

}  // namespace zentris
