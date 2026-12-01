#include "core/game_sound.h"

namespace zentris {

void GameSound::update(const Game& game) {
  const GameState state = game.state();
  if (state != state_) {
    switch (state) {
      case GameState::Playing:
        if (state_ == GameState::Paused) {
          music_.set_paused(false);
        } else {
          music_.start(Soundtrack::stage_for_level(game.level()));  // (silences the synth first)
          music_.play(Sfx::Select);
        }
        break;
      case GameState::Paused: music_.set_paused(true); break;
      case GameState::GameOver: music_.game_over(); break;
      case GameState::Title: music_.stop(); break;
    }
    state_ = state;
    level_ = game.level();
  }
  if (game.level() != level_) {
    level_ = game.level();
    music_.set_stage(Soundtrack::stage_for_level(level_));
  }

  const uint16_t sounds = game.sounds();
  if (sounds & kSoundSelect) music_.play(Sfx::Select);
  if (sounds & kSoundMove) music_.play(Sfx::Move);
  if (sounds & kSoundRotate) music_.play(Sfx::Rotate);
  if (sounds & kSoundHardDrop) music_.play(Sfx::HardDrop);
  else if (sounds & kSoundLock) music_.play(Sfx::Lock);
  if (sounds & kSoundClear) music_.clear(game.clear_count());
  if (sounds & kSoundGap) music_.gap((sounds & kSoundStreakBroken) != 0);
}

}  // namespace zentris
