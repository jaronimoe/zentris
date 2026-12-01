// Tests for the chip synthesizer and the soundtrack. Run via `ctest` or directly.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "audio/notes.h"
#include "audio/synth.h"
#include "bot.h"
#include "core/game.h"
#include "core/game_sound.h"
#include "core/soundtrack.h"

using namespace zentris;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
      ++g_failures;                                                    \
    }                                                                  \
  } while (0)

constexpr int kRate = Soundtrack::kSampleRate;

std::vector<int16_t> render(Soundtrack& music, double seconds) {
  std::vector<int16_t> out(static_cast<size_t>(seconds * kRate));
  music.render(out.data(), static_cast<int>(out.size()));
  return out;
}

double rms(const std::vector<int16_t>& s) {
  double sum = 0;
  for (int16_t v : s) sum += double(v) * v;
  return s.empty() ? 0 : std::sqrt(sum / s.size());
}

int peak(const std::vector<int16_t>& s) {
  int p = 0;
  for (int16_t v : s) p = std::max(p, std::abs(int(v)));
  return p;
}

void test_parse_note() {
  CHECK(chip::parse_note("C4") == 60);
  CHECK(chip::parse_note("A4") == 69);
  CHECK(chip::parse_note("Bb3") == 58);
  CHECK(chip::parse_note("F#5") == 78);
  CHECK(chip::parse_note(".") == -1);
  CHECK(chip::parse_note("H4") == -1);
  int used = 0;
  chip::parse_note("Bb4 C5", &used);
  CHECK(used == 3);
  CHECK(std::fabs(chip::note_hz(69) - 440.0f) < 0.01f);
  CHECK(std::fabs(chip::note_hz(81) - 880.0f) < 0.01f);
}

void test_synth_basics() {
  chip::Synth synth(kRate);
  std::vector<int16_t> buf(2048);
  synth.render(buf.data(), int(buf.size()));
  CHECK(peak(buf) == 0);  // silent until a note plays

  chip::Instrument ins;
  ins.sustain = 0.0f;  // one-shot
  ins.decay = 0.05f;
  synth.note_on(0, 69, ins);
  CHECK(synth.sounding(0));
  synth.render(buf.data(), int(buf.size()));
  CHECK(peak(buf) > 1000);
  std::vector<int16_t> rest(kRate / 2);
  synth.render(rest.data(), int(rest.size()));
  CHECK(!synth.sounding(0));  // decayed to nothing

  // Deterministic: the same calls give the same samples.
  chip::Synth a(kRate), b(kRate);
  chip::Instrument noise;
  noise.wave = chip::Wave::Noise;
  std::vector<int16_t> sa(4000), sb(4000);
  a.note_on(1, 100, noise);
  b.note_on(1, 100, noise);
  a.render(sa.data(), 4000);
  b.render(sb.data(), 4000);
  CHECK(sa == sb);
}

void test_crush_quantizes() {
  chip::Synth synth(kRate);
  chip::Instrument ins;
  ins.wave = chip::Wave::Triangle;
  ins.volume = 0.5f;
  ins.sustain = 1.0f;
  ins.attack = 0.001f;
  synth.note_on(0, 57, ins);
  synth.music_fx().crush_bits = 3.0f;  // 4 levels per side
  std::vector<int16_t> warm(kRate / 4);
  synth.render(warm.data(), int(warm.size()));
  // A triangle has many distinct values; crushed it has only a handful (before the DC filter
  // smears them slightly), so count coarse buckets of the sample values.
  std::vector<int16_t> buf(4000);
  synth.render(buf.data(), int(buf.size()));
  int changes = 0;
  for (size_t i = 1; i < buf.size(); ++i)
    if (std::abs(buf[i] - buf[i - 1]) > 2000) ++changes;
  int small_moves = 0;
  for (size_t i = 1; i < buf.size(); ++i)
    if (std::abs(buf[i] - buf[i - 1]) > 0 && std::abs(buf[i] - buf[i - 1]) <= 2000) ++small_moves;
  CHECK(changes > 20);  // steps between the few levels
  CHECK(small_moves > changes);  // the DC filter's slow drift in between
}

void test_stage_for_level() {
  CHECK(Soundtrack::stage_for_level(0) == 1);
  CHECK(Soundtrack::stage_for_level(4) == 5);
  CHECK(Soundtrack::stage_for_level(9) == 10);
  CHECK(Soundtrack::stage_for_level(25) == 10);
  CHECK(Soundtrack::seconds_per_bar(10) < Soundtrack::seconds_per_bar(1));
}

// RMS of the sample-to-sample differences: a crude measure of how bright the sound is.
double brightness(const std::vector<int16_t>& s) {
  double sum = 0;
  for (size_t i = 1; i < s.size(); ++i) {
    const double d = double(s[i]) - s[i - 1];
    sum += d * d;
  }
  return s.size() < 2 ? 0 : std::sqrt(sum / (s.size() - 1));
}

void test_every_stage_plays_without_clipping() {
  double loud[Soundtrack::kStages + 1] = {}, bright[Soundtrack::kStages + 1] = {};
  for (int stage = 1; stage <= Soundtrack::kStages; ++stage) {
    Soundtrack music;
    music.start(stage);
    const auto out = render(music, Soundtrack::seconds_per_bar(stage) * Soundtrack::kBars);
    CHECK(music.clipped_samples() == 0);
    CHECK(peak(out) < 30000);
    loud[stage] = rms(out);
    bright[stage] = brightness(out);
    CHECK(loud[stage] > 300);
  }
  // The build-up is mostly density and brightness, only a little loudness.
  CHECK(loud[10] > loud[1] * 1.2);
  CHECK(bright[10] > bright[1] * 3.0);
  CHECK(bright[5] > bright[1] && bright[10] > bright[5]);
}

void test_stage_changes_on_the_bar() {
  Soundtrack music;
  music.start(1);
  const double bar = Soundtrack::seconds_per_bar(1);
  render(music, bar * 0.5);
  music.set_stage(2);
  CHECK(music.stage() == 1);
  render(music, bar * 0.4);
  CHECK(music.stage() == 1);  // still the first bar
  render(music, bar * 0.2);
  CHECK(music.stage() == 2);
  CHECK(music.bar() == 1);
}

void test_four_lines_preview_the_next_stage() {
  Soundtrack music;
  music.start(3);
  const double bar = Soundtrack::seconds_per_bar(3);
  render(music, bar * 0.3);
  music.clear(4);
  render(music, bar * 0.8);  // into the second bar
  CHECK(music.stage() == 3);
  CHECK(music.bar_stage() == 4);
  render(music, bar * 1.0);  // the bar after the preview
  CHECK(music.bar_stage() == 3);
  CHECK(music.clipped_samples() == 0);

  Soundtrack top;
  top.start(10);
  top.clear(4);
  render(top, Soundtrack::seconds_per_bar(10) * 1.5);
  CHECK(top.bar_stage() == 10);  // nothing above the climax
}

void test_clears_pump_the_music() {
  Soundtrack music;
  music.start(5);
  render(music, Soundtrack::seconds_per_bar(5) * 0.6);
  music.clear(3);
  // The flourish waits for the next sixteenth, then the music dips.
  render(music, Soundtrack::seconds_per_bar(5) / 16.0 + 0.01);
  CHECK(music.music_fx().gain < 0.8f);
  render(music, Soundtrack::seconds_per_bar(5) * 0.5);
  CHECK(std::fabs(music.music_fx().gain - 1.0f) < 0.01f);
  CHECK(music.clipped_samples() == 0);
}

// The clear flourishes and gap buzzes sustain while held, so they must be let go: their last
// note used to ring on until the game ended.
void test_stingers_ring_out() {
  for (int rate : {kRate, 48000}) {
    for (int event = 0; event < 6; ++event) {  // clears of 1-4 lines, a gap, a broken streak
      Soundtrack music(rate);
      music.start(1);
      std::vector<int16_t> buf(rate);
      music.render(buf.data(), rate);
      if (event < 4) music.clear(event + 1); else music.gap(event == 5);
      music.render(buf.data(), rate / 4);
      CHECK(music.stinger_sounding());
      music.render(buf.data(), rate * 7 / 4);
      CHECK(!music.stinger_sounding());
    }

    // And it is gone from the mix: next to the same music without the clear, next to nothing
    // is left two seconds on.
    Soundtrack with(rate), without(rate);
    with.start(1);
    without.start(1);
    std::vector<int16_t> a(rate), b(rate);
    with.render(a.data(), rate);
    without.render(b.data(), rate);
    with.clear(1);
    for (int i = 0; i < 3; ++i) {
      with.render(a.data(), rate);
      without.render(b.data(), rate);
    }
    double diff = 0;
    for (int i = 0; i < rate; ++i) diff += std::abs(a[i] - b[i]);
    // A held note left about 600 here; the filter's fading swell leaves a few.
    CHECK(diff / rate < 50.0);
  }
}

void test_gap_glitch_recovers() {
  for (bool broken : {false, true}) {
    Soundtrack music;
    music.start(5);
    render(music, 1.0);
    music.gap(broken);
    render(music, 0.15);
    CHECK(music.music_fx().crush_bits < 8.0f);
    CHECK(music.music_fx().pitch < -0.5f);
    render(music, Soundtrack::seconds_per_bar(5) * (broken ? 2.2 : 1.2));
    CHECK(music.music_fx().crush_bits > 15.9f);
    CHECK(std::fabs(music.music_fx().pitch) < 0.01f);
    CHECK(music.clipped_samples() == 0);
  }
}

void test_game_over_winds_down() {
  Soundtrack music;
  music.start(8);
  render(music, 2.0);
  music.game_over();
  render(music, 1.0);
  CHECK(music.playing());
  CHECK(music.music_fx().pitch < -3.0f);
  render(music, 1.0);
  CHECK(!music.playing());
  const auto tail = render(music, 0.5);
  CHECK(peak(tail) < 50);
}

void test_pause_muffles() {
  Soundtrack music;
  music.start(6);
  render(music, 1.0);
  const float open = music.music_fx().lowpass_hz;
  music.set_paused(true);
  render(music, 1.5);
  CHECK(music.music_fx().lowpass_hz < 800.0f);
  CHECK(music.music_fx().gain < 0.7f);
  music.set_paused(false);
  render(music, 1.5);
  CHECK(music.music_fx().lowpass_hz > open * 0.9f);
}

void test_sfx_without_music() {
  Soundtrack music;
  for (Sfx s : {Sfx::Move, Sfx::Rotate, Sfx::Lock, Sfx::HardDrop, Sfx::Select}) {
    music.play(s);
    const auto out = render(music, 0.3);
    CHECK(peak(out) > 500);
  }
  CHECK(!music.playing());
  CHECK(music.clipped_samples() == 0);
}

// Ticks until `flag` shows up in Game::sounds() (or gives up); returns whether it did.
template <typename Input>
bool tick_until_sound(Game& g, uint16_t flag, Input input, int max_ticks = 5000) {
  for (int i = 0; i < max_ticks; ++i) {
    g.tick(input(g));
    if (g.sounds() & flag) return true;
  }
  return false;
}

void test_game_sound_flags() {
  Game g(5);
  g.tick(kDown);
  CHECK(g.sounds() == kSoundSelect);  // the title's mode changed
  g.tick(0);
  g.tick(kStart);
  g.tick(0);
  CHECK(tick_until_sound(g, kSoundMove, [](const Game&) { return uint16_t(kLeft); }, 60));
  g.tick(0);
  g.tick(kRotateCW);
  CHECK(g.sounds() & kSoundRotate);
  g.tick(0);
  g.tick(kHardDrop);
  CHECK(g.sounds() & kSoundHardDrop);
  CHECK(!(g.sounds() & kSoundLock));
  CHECK(tick_until_sound(g, kSoundLock, [](const Game&) { return uint16_t(0); }));
  CHECK(!(g.sounds() & kSoundHardDrop));

  // Dropping everything in the middle soon leaves holes.
  Game reckless(7);
  reckless.tick(kStart);
  int frame = 0;
  CHECK(tick_until_sound(reckless, kSoundGap, [&frame](const Game&) {
    return uint16_t(++frame % 2 ? kHardDrop : 0);
  }));

  // The bot clears lines; the flag comes with the number of rows.
  Game cleared(9);
  tools::GreedyBot bot;
  cleared.tick(kStart);
  cleared.tick(0);
  CHECK(tick_until_sound(cleared, kSoundClear, [&bot](const Game& g) { return bot.input(g); },
                         20000));
  CHECK(cleared.clear_count() >= 1);
}

void test_game_sound_follows_the_game() {
  Soundtrack music;
  GameSound sound(music);
  Game g(3);
  std::vector<int16_t> buf(kRate / 60);
  const auto step = [&](uint16_t input) {
    g.tick(input);
    sound.update(g);
    music.render(buf.data(), int(buf.size()));
  };

  step(0);
  CHECK(!music.playing());  // the title is quiet
  // ZENLESS levels up every line, so the stage moves quickly.
  while (g.mode() != GameMode::Zenless) {
    step(kDown);
    step(0);
  }
  step(kStart);
  step(0);
  CHECK(music.playing());
  CHECK(music.stage() == 1);

  step(kPause);
  for (int i = 0; i < 90; ++i) step(0);
  CHECK(music.music_fx().lowpass_hz < 800.0f);
  step(kPause);
  for (int i = 0; i < 90; ++i) step(0);
  CHECK(music.music_fx().lowpass_hz > 1500.0f);

  tools::GreedyBot bot;
  for (int i = 0; i < 20000 && g.level() < 2 && g.state() == GameState::Playing; ++i)
    step(bot.input(g));
  CHECK(g.level() >= 2);
  for (int i = 0; i < 200; ++i) step(0);  // past the next bar
  CHECK(music.stage() == Soundtrack::stage_for_level(g.level()));

  tools::GreedyBot reckless;
  reckless.set_reckless(true);
  for (int i = 0; i < 20000 && g.state() != GameState::GameOver; ++i) step(reckless.input(g));
  CHECK(g.state() == GameState::GameOver);
  for (int i = 0; i < 150; ++i) step(0);  // the tape stop takes 1.6 s
  CHECK(!music.playing());
  CHECK(music.clipped_samples() == 0);
}

}  // namespace

int main() {
  test_parse_note();
  test_synth_basics();
  test_crush_quantizes();
  test_stage_for_level();
  test_every_stage_plays_without_clipping();
  test_stage_changes_on_the_bar();
  test_four_lines_preview_the_next_stage();
  test_clears_pump_the_music();
  test_stingers_ring_out();
  test_gap_glitch_recovers();
  test_game_over_winds_down();
  test_pause_muffles();
  test_sfx_without_music();
  test_game_sound_flags();
  test_game_sound_follows_the_game();
  if (g_failures == 0) std::printf("all audio tests passed\n");
  return g_failures == 0 ? 0 : 1;
}
