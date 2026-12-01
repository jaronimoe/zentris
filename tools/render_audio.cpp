// Renders the soundtrack and sound effects to WAV files, to listen to them without the game.
// Usage: zentris_audio [out_dir]   (default: sounds)
//
//   stage_01.wav .. stage_10.wav  each stage's 8-bar loop
//   journey.wav                   stages 1 to 10, four bars each, as a game would move through them
//   clears.wav                    stage 5 with a 1-, 2-, 3- and 4-line clear
//   gaps.wav                      stage 5 with a gap, then a gap that breaks a streak
//   game_over.wav                 stage 7, then the game ends
//   sfx.wav                       the control sounds: move, rotate, lock, hard drop, select

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "core/soundtrack.h"

using namespace zentris;

namespace {

constexpr int kRate = Soundtrack::kSampleRate;

void put_u32(std::FILE* f, uint32_t v) {
  const unsigned char b[4] = {static_cast<unsigned char>(v), static_cast<unsigned char>(v >> 8),
                              static_cast<unsigned char>(v >> 16),
                              static_cast<unsigned char>(v >> 24)};
  std::fwrite(b, 1, 4, f);
}

void put_u16(std::FILE* f, uint16_t v) {
  const unsigned char b[2] = {static_cast<unsigned char>(v), static_cast<unsigned char>(v >> 8)};
  std::fwrite(b, 1, 2, f);
}

// 16-bit mono PCM.
bool write_wav(const std::string& path, const std::vector<int16_t>& samples) {
  std::FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const uint32_t data_size = static_cast<uint32_t>(samples.size() * 2);
  std::fwrite("RIFF", 1, 4, f);
  put_u32(f, 36 + data_size);
  std::fwrite("WAVEfmt ", 1, 8, f);
  put_u32(f, 16);
  put_u16(f, 1);  // PCM
  put_u16(f, 1);  // mono
  put_u32(f, kRate);
  put_u32(f, kRate * 2);
  put_u16(f, 2);
  put_u16(f, 16);
  std::fwrite("data", 1, 4, f);
  put_u32(f, data_size);
  for (int16_t s : samples) put_u16(f, static_cast<uint16_t>(s));
  return std::fclose(f) == 0;
}

void render(Soundtrack& music, double seconds, std::vector<int16_t>& out) {
  const size_t n = static_cast<size_t>(seconds * kRate);
  const size_t at = out.size();
  out.resize(at + n);
  music.render(out.data() + at, static_cast<int>(n));
}

int g_failures = 0;

void save(const std::string& dir, const char* name, const std::vector<int16_t>& samples) {
  const std::string path = dir + "/" + name;
  if (write_wav(path, samples)) {
    std::printf("wrote %s (%.1f s)\n", path.c_str(), samples.size() / double(kRate));
  } else {
    std::printf("could not write %s\n", path.c_str());
    ++g_failures;
  }
}

}  // namespace

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : "sounds";
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  long clipped = 0;

  for (int stage = 1; stage <= Soundtrack::kStages; ++stage) {
    Soundtrack music;
    std::vector<int16_t> out;
    music.start(stage);
    render(music, Soundtrack::seconds_per_bar(stage) * Soundtrack::kBars, out);
    music.stop();
    render(music, 0.5, out);
    char name[32];
    std::snprintf(name, sizeof name, "stage_%02d.wav", stage);
    save(dir, name, out);
    clipped += music.clipped_samples();
  }

  {
    Soundtrack music;
    std::vector<int16_t> out;
    music.start(1);
    for (int stage = 1; stage <= Soundtrack::kStages; ++stage) {
      const double bar = Soundtrack::seconds_per_bar(stage);
      render(music, bar * 3.5, out);
      if (stage < Soundtrack::kStages) music.set_stage(stage + 1);
      render(music, bar * 0.5, out);
    }
    render(music, Soundtrack::seconds_per_bar(10) * 4, out);
    save(dir, "journey.wav", out);
    clipped += music.clipped_samples();
  }

  {
    Soundtrack music;
    std::vector<int16_t> out;
    const double bar = Soundtrack::seconds_per_bar(5);
    music.start(5);
    render(music, bar * 1.5, out);
    music.clear(1);
    render(music, bar * 1.0, out);
    music.clear(2);
    render(music, bar * 1.0, out);
    music.clear(3);
    render(music, bar * 1.75, out);
    music.clear(4);
    render(music, bar * 2.75, out);
    save(dir, "clears.wav", out);
    clipped += music.clipped_samples();
  }

  {
    Soundtrack music;
    std::vector<int16_t> out;
    const double bar = Soundtrack::seconds_per_bar(5);
    music.start(5);
    render(music, bar * 2.3, out);
    music.gap(false);
    render(music, bar * 3.0, out);
    music.gap(true);
    render(music, bar * 2.7, out);
    save(dir, "gaps.wav", out);
    clipped += music.clipped_samples();
  }

  {
    Soundtrack music;
    std::vector<int16_t> out;
    music.start(7);
    render(music, Soundtrack::seconds_per_bar(7) * 4.4, out);
    music.game_over();
    render(music, 2.5, out);
    save(dir, "game_over.wav", out);
    clipped += music.clipped_samples();
  }

  {
    Soundtrack music;
    std::vector<int16_t> out;
    const Sfx sounds[] = {Sfx::Move, Sfx::Move, Sfx::Move, Sfx::Rotate, Sfx::Rotate,
                          Sfx::Lock, Sfx::HardDrop, Sfx::Select};
    for (Sfx s : sounds) {
      music.play(s);
      render(music, 0.5, out);
    }
    save(dir, "sfx.wav", out);
    clipped += music.clipped_samples();
  }

  if (clipped > 0) std::printf("warning: %ld samples clipped\n", clipped);
  return g_failures == 0 ? 0 : 1;
}
