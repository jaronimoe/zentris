// Desktop simulator: runs the game core in a 320x240 SDL window, with the keyboard for the
// buttons and the soundtrack on the default audio device.

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/game.h"
#include "core/game_sound.h"
#include "core/gfx.h"
#include "core/next_window.h"
#include "core/oracle_speech.h"
#include "core/render.h"
#include "core/soundtrack.h"
#include "platform/common/file_storage.h"

namespace {

struct KeyBinding {
  SDL_Scancode key;
  uint16_t action;
};

// Stick: arrows / WASD. Stick click: Space. Buttons: Z/J, X/K, Enter, P.
// Simulator only: H toggles the oracle's target outline, M mutes, Esc quits.
constexpr KeyBinding kBindings[] = {
    {SDL_SCANCODE_LEFT, zentris::kLeft},       {SDL_SCANCODE_A, zentris::kLeft},
    {SDL_SCANCODE_RIGHT, zentris::kRight},     {SDL_SCANCODE_D, zentris::kRight},
    {SDL_SCANCODE_UP, zentris::kUp},           {SDL_SCANCODE_W, zentris::kUp},
    {SDL_SCANCODE_DOWN, zentris::kDown},       {SDL_SCANCODE_S, zentris::kDown},
    {SDL_SCANCODE_SPACE, zentris::kHardDrop},  {SDL_SCANCODE_X, zentris::kRotateCW},
    {SDL_SCANCODE_K, zentris::kRotateCW},      {SDL_SCANCODE_Z, zentris::kRotateCCW},
    {SDL_SCANCODE_J, zentris::kRotateCCW},     {SDL_SCANCODE_RETURN, zentris::kStart},
    {SDL_SCANCODE_P, zentris::kPause},
};

// The help screen's CONTROLS page.
constexpr zentris::ControlHelp kHelpControls[] = {
    {"LEFT/RIGHT, A/D", "MOVE"},
    {"DOWN, S", "SOFT DROP"},
    {"SPACE", "HARD DROP"},
    {"X, K", "ROTATE CLOCKWISE"},
    {"Z, J", "ROTATE COUNTER-CLOCKWISE"},
    {"ENTER", "START, PAUSE"},
    {"P", "PAUSE, RESUME"},
    {"M", "SOUND ON/OFF"},
    {"H", "ORACLE TARGET - DEBUG"},
    {"ESC", "QUIT THE SIMULATOR"},
    {"IN MENUS", "UP/DOWN, THEN ENTER OR X"},
};

uint16_t read_input() {
  const bool* keys = SDL_GetKeyboardState(nullptr);
  uint16_t held = 0;
  for (const KeyBinding& b : kBindings)
    if (keys[b.key]) held |= b.action;
  return held;
}

int parse_scale(int argc, char** argv) {
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::strcmp(argv[i], "--scale") == 0) {
      const int scale = std::atoi(argv[i + 1]);
      if (scale > 0) return scale;
    }
  }
  return 3;
}

// The main loop keeps this much audio queued (about 4 frames at 60 Hz): enough to ride out a
// late frame, short enough that the sound effects still feel immediate.
constexpr int kAudioQueueSamples = zentris::Soundtrack::kSampleRate * 70 / 1000;

void feed_audio(SDL_AudioStream* stream, zentris::Soundtrack& music) {
  if (!stream) return;
  static int16_t chunk[256];
  int queued = SDL_GetAudioStreamQueued(stream) / static_cast<int>(sizeof(int16_t));
  while (queued < kAudioQueueSamples) {
    music.render(chunk, 256);
    SDL_PutAudioStreamData(stream, chunk, sizeof chunk);
    queued += 256;
  }
}

}  // namespace

int main(int argc, char** argv) {
  const int scale = parse_scale(argc, argv);

  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
    std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Window* window = SDL_CreateWindow("Zentris", zentris::kScreenW * scale,
                                        zentris::kScreenH * scale, SDL_WINDOW_RESIZABLE);
  SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
  if (!renderer) {
    std::fprintf(stderr, "Window setup failed: %s\n", SDL_GetError());
    return 1;
  }
  SDL_SetRenderVSync(renderer, 1);
  SDL_SetRenderLogicalPresentation(renderer, zentris::kScreenW, zentris::kScreenH,
                                   SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);
  SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB565,
                                           SDL_TEXTUREACCESS_STREAMING, zentris::kScreenW,
                                           zentris::kScreenH);
  SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);

  static uint16_t pixels[zentris::kScreenW * zentris::kScreenH];
  zentris::Framebuffer fb{pixels, zentris::kScreenW, zentris::kScreenH};
  // One line per mode: score lines level streak.
  const char* home = std::getenv("HOME");
  zentris::FileStorage storage(std::string(home ? home : ".") + "/.zentris_hiscore");
  zentris::Game game(static_cast<uint32_t>(SDL_GetTicksNS()) ^ 0xA5A5A5A5u, &storage);
  zentris::MysteryNextWindow next;
  zentris::OracleSpeech speech;
  zentris::RenderOptions options;
  options.controls = kHelpControls;
  options.control_count = static_cast<int>(sizeof(kHelpControls) / sizeof(kHelpControls[0]));
  options.help_hint = "LEFT/RIGHT: PAGE    ENTER OR Z: BACK";

  // Audio is pushed from this loop (no audio thread, so no locking). Without a device the
  // game runs silent.
  zentris::Soundtrack music;
  zentris::GameSound sound(music);
  const SDL_AudioSpec audio_spec{SDL_AUDIO_S16, 1, zentris::Soundtrack::kSampleRate};
  SDL_AudioStream* audio =
      SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &audio_spec, nullptr, nullptr);
  if (audio)
    SDL_ResumeAudioStreamDevice(audio);
  else
    std::fprintf(stderr, "No audio: %s\n", SDL_GetError());
  bool muted = false;

  constexpr uint64_t kStepNs = 1000000000ull / zentris::kTicksPerSecond;
  uint64_t last = SDL_GetTicksNS();
  uint64_t accumulator = 0;
  bool running = true;

  while (running) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_EVENT_QUIT) running = false;
      if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE)
        running = false;
      if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_H &&
          !event.key.repeat)
        options.show_oracle_target = !options.show_oracle_target;
      if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_M &&
          !event.key.repeat) {
        muted = !muted;
        music.set_volume(muted ? 0.0f : 1.0f);
      }
    }

    const uint64_t now = SDL_GetTicksNS();
    accumulator += now - last;
    last = now;
    if (accumulator > 5 * kStepNs) accumulator = 5 * kStepNs;  // don't spiral after a stall
    while (accumulator >= kStepNs) {
      game.tick(read_input());
      next.tick();
      speech.tick(game);
      sound.update(game);
      accumulator -= kStepNs;
    }
    feed_audio(audio, music);

    zentris::render(game, next, speech, fb, options);
    SDL_UpdateTexture(texture, nullptr, pixels, zentris::kScreenW * sizeof(uint16_t));
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    SDL_RenderTexture(renderer, texture, nullptr, nullptr);
    SDL_RenderPresent(renderer);
  }

  if (audio) SDL_DestroyAudioStream(audio);
  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
