// Browser player: the game core compiled to WebAssembly. player.js runs the 60 Hz loop,
// passes in the held Actions from the on-screen buttons and keyboard, draws the RGBA frame
// this file hands back and pulls the soundtrack's samples for Web Audio. Records are kept in
// localStorage.

#include <emscripten/emscripten.h>

#include <algorithm>
#include <cstdint>

#include "core/game.h"
#include "core/game_sound.h"
#include "core/gfx.h"
#include "core/next_window.h"
#include "core/oracle_speech.h"
#include "core/render.h"
#include "core/soundtrack.h"
#include "core/storage.h"

// One key per game mode, "score lines level streak". Storage may be unavailable (private
// browsing, blocked site data); records then just last for the session.
EM_JS(void, js_load_records, (int mode, uint32_t* out), {
  try {
    const s = localStorage.getItem("zentris.records." + mode);
    if (!s) return;
    const v = s.split(" ");
    for (let i = 0; i < 4; ++i) HEAPU32[(out >> 2) + i] = (Number(v[i]) || 0) >>> 0;
  } catch (e) {}
});

EM_JS(void, js_save_records, (int mode, uint32_t score, uint32_t lines, uint32_t level,
                              uint32_t streak), {
  try {
    localStorage.setItem("zentris.records." + mode,
                         [score >>> 0, lines >>> 0, level >>> 0, streak >>> 0].join(" "));
  } catch (e) {}
});

namespace {

class LocalStorage : public zentris::Storage {
 public:
  zentris::Records load_records(int mode) override {
    uint32_t v[4] = {};
    js_load_records(mode, v);
    return {v[0], v[1], v[2], v[3]};
  }

  void save_records(int mode, const zentris::Records& r) override {
    js_save_records(mode, r.score, r.lines, r.level, r.streak);
  }
};

// The help screen's CONTROLS page: the on-screen buttons first, then the keys.
constexpr zentris::ControlHelp kHelpControls[] = {
    {"D-PAD, ARROWS", "MOVE, SOFT DROP"},
    {"DROP, SPACE", "HARD DROP"},
    {"RIGHT ROUND, X", "ROTATE CLOCKWISE"},
    {"LEFT ROUND, Z", "ROTATE COUNTER-CLOCKWISE"},
    {"START, ENTER", "START, PAUSE"},
    {"PAUSE, P", "PAUSE, RESUME"},
    {"SPEAKER, M", "SOUND ON/OFF"},
    {"IN MENUS", "UP/DOWN, THEN START"},
};

zentris::RenderOptions render_options() {
  zentris::RenderOptions options;
  options.controls = kHelpControls;
  options.control_count = static_cast<int>(sizeof(kHelpControls) / sizeof(kHelpControls[0]));
  options.help_hint = "LEFT/RIGHT: PAGE    START: BACK";
  return options;
}

uint16_t pixels[zentris::kScreenW * zentris::kScreenH];
uint8_t rgba[zentris::kScreenW * zentris::kScreenH * 4];

zentris::Framebuffer fb{pixels, zentris::kScreenW, zentris::kScreenH};
LocalStorage storage;
zentris::Game* game = nullptr;
zentris::MysteryNextWindow next;
zentris::OracleSpeech speech;

// Made by zentris_audio_init once the page knows the audio device's sample rate.
zentris::Soundtrack* music = nullptr;
zentris::GameSound* sound = nullptr;

constexpr int kMaxAudioFrames = 8192;
int16_t audio_pcm[kMaxAudioFrames];
float audio_out[kMaxAudioFrames];

}  // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE void zentris_init(uint32_t seed) {
  static zentris::Game instance(seed, &storage);
  game = &instance;
}

// Advances one 1/60 s step with the given Action bitmask held.
EMSCRIPTEN_KEEPALIVE void zentris_tick(uint16_t held) {
  game->tick(held);
  next.tick();
  speech.tick(*game);
  if (sound) sound->update(*game);
}

EMSCRIPTEN_KEEPALIVE bool zentris_playing() {
  return game->state() == zentris::GameState::Playing;
}

// Draws the current frame and returns it as 320x240 RGBA bytes.
EMSCRIPTEN_KEEPALIVE uint8_t* zentris_render() {
  static const zentris::RenderOptions options = render_options();
  zentris::render(*game, next, speech, fb, options);
  for (int i = 0; i < zentris::kScreenW * zentris::kScreenH; ++i) {
    const uint16_t c = pixels[i];
    const uint8_t r = c >> 11, g = (c >> 5) & 0x3F, b = c & 0x1F;
    rgba[i * 4 + 0] = static_cast<uint8_t>((r << 3) | (r >> 2));
    rgba[i * 4 + 1] = static_cast<uint8_t>((g << 2) | (g >> 4));
    rgba[i * 4 + 2] = static_cast<uint8_t>((b << 3) | (b >> 2));
    rgba[i * 4 + 3] = 255;
  }
  return rgba;
}

// Sets up the soundtrack at the audio device's rate, so nothing needs resampling.
EMSCRIPTEN_KEEPALIVE void zentris_audio_init(int sample_rate) {
  if (music) return;
  static zentris::Soundtrack music_instance(sample_rate);
  static zentris::GameSound sound_instance(music_instance);
  music = &music_instance;
  sound = &sound_instance;
}

// Renders the next `frames` mono samples (at most 8192) as floats in [-1, 1] and returns them.
EMSCRIPTEN_KEEPALIVE float* zentris_audio_render(int frames) {
  frames = std::clamp(frames, 0, kMaxAudioFrames);
  if (!music) {
    std::fill(audio_out, audio_out + frames, 0.0f);
    return audio_out;
  }
  music->render(audio_pcm, frames);
  for (int i = 0; i < frames; ++i) audio_out[i] = audio_pcm[i] * (1.0f / 32768.0f);
  return audio_out;
}

}  // extern "C"
