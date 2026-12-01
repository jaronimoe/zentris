// Turns what happens in a Game into music and sound effects. Shared by every platform: the
// platform only calls update() after each Game::tick and feeds Soundtrack::render() to its
// audio output.
#pragma once

#include "core/game.h"
#include "core/soundtrack.h"

namespace zentris {

class GameSound {
 public:
  explicit GameSound(Soundtrack& music) : music_(music) {}

  // Call after every Game::tick. The title stays quiet apart from the mode blip; the music
  // starts with a game, follows its level, pauses with it and winds down at game over.
  void update(const Game& game);

 private:
  Soundtrack& music_;
  GameState state_ = GameState::Title;
  int level_ = 0;
};

}  // namespace zentris
