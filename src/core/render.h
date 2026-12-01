#pragma once

#include "core/game.h"
#include "core/gfx.h"
#include "core/next_window.h"
#include "core/oracle_speech.h"

namespace zentris {

// One row of the help screen's CONTROLS page: a platform's button(s) and what they do.
// Uppercase, in the font's glyphs; at most 16 and 28 characters.
struct ControlHelp {
  const char* buttons;
  const char* action;
};

struct RenderOptions {
  bool show_oracle_target = false;  // debug: outline where the oracle meant the piece to go

  // The help screen's CONTROLS page lists these (at most kMaxControlRows); without them it
  // has nothing to show. `help_hint` (optional) goes at the foot of every help page and
  // says how to flip and close it on this platform.
  static constexpr int kMaxControlRows = 12;
  const ControlHelp* controls = nullptr;
  int control_count = 0;
  const char* help_hint = nullptr;
};

// Draws the whole 320x240 screen for the current game state.
void render(const Game& game, NextWindow& next, const OracleSpeech& speech, Framebuffer& fb,
            const RenderOptions& options = {});

}  // namespace zentris
