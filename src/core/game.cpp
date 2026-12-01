#include "core/game.h"

namespace zentris {
namespace {

constexpr int kDasDelay = 10;  // frames a direction is held before it auto-repeats
constexpr int kDasRepeat = 3;  // frames between auto-repeat moves
constexpr int kSoftDropFrames = 2;
constexpr int kLockDelay = 30;
constexpr int kMaxLockResets = 15;
constexpr int kEntryDelay = 6;
constexpr int kClearStepFrames = 4;
constexpr int kLineClearFrames = kClearStepFrames * 5;
constexpr int kCurtainRowFrames = 3;
constexpr int kCurtainFrames = kCurtainRowFrames * kVisibleRows;
constexpr int kGameOverInputDelay = kCurtainFrames + 30;

constexpr uint32_t kLineScores[kMaxClearRows + 1] = {0, 40, 100, 300, 1200};

// Menus confirm with Start or A (rotate clockwise); the help screen closes with Start,
// B (rotate counter-clockwise) or Pause.
constexpr uint16_t kMenuConfirm = kStart | kRotateCW;
constexpr uint16_t kHelpClose = kStart | kRotateCCW | kPause;

// Frames per row of gravity, NES style.
int gravity_frames(int level) {
  static constexpr uint8_t kTable[] = {48, 43, 38, 33, 28, 23, 18, 13, 8, 6,
                                       5,  5,  5,  4,  4,  4,  3,  3,  3};
  if (level < static_cast<int>(sizeof(kTable))) return kTable[level];
  return level < 29 ? 2 : 1;
}

bool same_cells(const ActivePiece& piece, const Placement& target) {
  for (const Cell& a : piece_cells(piece.type, piece.rot)) {
    bool found = false;
    for (const Cell& b : piece_cells(piece.type, target.rot))
      if (piece.x + a.x == target.x + b.x && piece.y + a.y == target.y + b.y) found = true;
    if (!found) return false;
  }
  return true;
}

}  // namespace

int lines_per_level(GameMode mode) {
  switch (mode) {
    case GameMode::Mellow: return 10;  // classic NES pace
    case GameMode::Rush: return 4;
    case GameMode::Zenless: return 1;
    case GameMode::ZeroEffort: return 10;
    case GameMode::NoMercy: return 10;
  }
  return 10;
}

const char* mode_name(GameMode mode) {
  switch (mode) {
    case GameMode::Mellow: return "MELLOW";
    case GameMode::Rush: return "RUSH";
    case GameMode::Zenless: return "ZENLESS";
    case GameMode::ZeroEffort: return "ZERO EFFORT";
    case GameMode::NoMercy: return "EVIL ORACLE";
  }
  return "";
}

GameMode title_mode(int slot) {
  static constexpr GameMode kOrder[kModeCount] = {GameMode::ZeroEffort, GameMode::Mellow,
                                                  GameMode::Rush, GameMode::Zenless,
                                                  GameMode::NoMercy};
  return kOrder[((slot % kModeCount) + kModeCount) % kModeCount];
}

int streak_multiplier(int streak) {
  if (streak >= 50) return 4;
  if (streak >= 25) return 3;
  if (streak >= 10) return 2;
  return 1;
}

Game::Game(uint32_t seed, Storage* storage)
    : storage_(storage), rng_(seed ? seed : 0x9E3779B9u) {
  if (storage_)
    for (int m = 0; m < kModeCount; ++m) records_[m] = storage_->load_records(m);
}

uint32_t Game::hi_score() const {
  const uint32_t stored = records().score;
  // On the title screen score_ may belong to a game in another mode.
  if (state_ == GameState::Title) return stored;
  return stored > score_ ? stored : score_;
}

void Game::tick(uint16_t held) {
  const uint16_t pressed = held & ~prev_held_;
  prev_held_ = held;
  ++frame_;
  sounds_ = 0;

  if (state_ == GameState::Title) random();  // the moment Start is pressed seeds the run
  if (help_open_) {
    tick_help(pressed);
    return;
  }

  switch (state_) {
    case GameState::Title:
      tick_title(pressed);
      break;
    case GameState::Paused:
      tick_paused(pressed);
      break;
    case GameState::GameOver:
      ++phase_timer_;
      if (game_over_ready() && (pressed & kStart)) state_ = GameState::Title;
      break;
    case GameState::Playing:
      if (pressed & (kStart | kPause)) {
        state_ = GameState::Paused;
        pause_item_ = PauseItem::Resume;
        break;
      }
      tick_playing(held, pressed);
      break;
  }
}

void Game::tick_title(uint16_t pressed) {
  if (pressed & (kUp | kDown)) {
    const int step = (pressed & kUp) ? kTitleSlotCount - 1 : 1;  // wraps around
    title_slot_ = (title_slot_ + step) % kTitleSlotCount;
    if (title_slot_ != kTitleHelpSlot) mode_ = title_mode(title_slot_);
    sounds_ |= kSoundSelect;
  }
  if (pressed & kMenuConfirm) {
    if (title_slot_ == kTitleHelpSlot) {
      help_open_ = true;
      help_page_ = HelpPage::Controls;
    } else {
      start();
    }
  }
}

// Pause (SELECT) resumes at once; otherwise up/down pick an item and Start or A confirms it.
void Game::tick_paused(uint16_t pressed) {
  if (pressed & kPause) {
    state_ = GameState::Playing;
    return;
  }
  if (pressed & (kUp | kDown)) {
    const int step = (pressed & kUp) ? kPauseItemCount - 1 : 1;
    pause_item_ = static_cast<PauseItem>((static_cast<int>(pause_item_) + step) % kPauseItemCount);
    sounds_ |= kSoundSelect;
  }
  if (!(pressed & kMenuConfirm)) return;
  switch (pause_item_) {
    case PauseItem::Resume:
      state_ = GameState::Playing;
      break;
    case PauseItem::Help:
      help_open_ = true;
      help_page_ = HelpPage::Controls;
      break;
    case PauseItem::Quit:
      quit_to_title();
      break;
  }
}

void Game::tick_help(uint16_t pressed) {
  if (pressed & (kLeft | kRight)) {
    const int step = (pressed & kLeft) ? kHelpPageCount - 1 : 1;
    help_page_ = static_cast<HelpPage>((static_cast<int>(help_page_) + step) % kHelpPageCount);
    sounds_ |= kSoundSelect;
  }
  if (pressed & kHelpClose) help_open_ = false;  // back to the title or the pause menu
}

bool Game::is_clearing_row(int y) const {
  if (phase_ != Phase::LineClear) return false;
  for (int i = 0; i < clear_count_; ++i)
    if (clear_rows_[i] == y) return true;
  return false;
}

int Game::line_clear_step() const {
  const int step = phase_timer_ / kClearStepFrames;
  return step > 4 ? 4 : step;
}

int Game::curtain_rows() const {
  const int rows = phase_timer_ / kCurtainRowFrames;
  return rows > kVisibleRows ? kVisibleRows : rows;
}

bool Game::game_over_ready() const {
  return state_ == GameState::GameOver && phase_timer_ >= kGameOverInputDelay;
}

void Game::start() {
  board_.clear();
  score_ = 0;
  lines_ = 0;
  level_ = 0;
  streak_ = 0;
  best_streak_ = 0;
  new_records_ = 0;
  clear_count_ = 0;
  das_dir_ = 0;
  das_timer_ = 0;
  planner_.reset();
  last_type_ = -1;
  repeats_ = 0;
  state_ = GameState::Playing;
  emit(GameEvent::Start);
  spawn();
}

// The next piece is only decided now, after the previous one landed and its lines cleared.
void Game::spawn() {
  const bool zero_effort = mode_ == GameMode::ZeroEffort;
  OracleChoice choice;
  if (mode_ == GameMode::NoMercy) {
    // The worst piece, but never three of the same in a row.
    choice = choose_worst_piece(board_, random(), repeats_ >= 2 ? last_type_ : -1);
  } else if (!zero_effort || !planner_.next(board_, random(), choice)) {
    choice = choose_piece(board_, random());
  }
  const int type = static_cast<int>(choice.type);
  repeats_ = type == last_type_ ? repeats_ + 1 : 1;
  last_type_ = type;
  oracle_target_ = choice.target;
  piece_ = {choice.type, 0, kSpawnX, kSpawnY};
  // ZERO EFFORT: the piece comes already turned and lined up over its spot.
  const Placement& t = choice.target;
  if (zero_effort && t.valid() && board_.fits(choice.type, t.rot, t.x, kSpawnY)) {
    piece_.rot = t.rot;
    piece_.x = t.x;
  }
  phase_ = Phase::Falling;
  phase_timer_ = 0;
  gravity_timer_ = 0;
  lock_timer_ = 0;
  lock_resets_ = 0;
  lowest_y_ = piece_.y;
  if (!fits(0, 0)) {
    game_over();
    return;
  }
  has_piece_ = true;
}

void Game::lock_piece() {
  const Placement landed = evaluate_placement(board_, piece_.type, piece_.rot, piece_.x,
                                              piece_.y, count_holes(board_));
  const bool as_planned = oracle_target_.valid() && same_cells(piece_, oracle_target_);
  board_.place(piece_.type, piece_.rot, piece_.x, piece_.y);
  has_piece_ = false;

  bool all_hidden = true;
  for (const Cell& c : piece_cells(piece_.type, piece_.rot))
    if (piece_.y + c.y >= kHiddenRows) all_hidden = false;
  if (all_hidden) {
    game_over();
    return;
  }

  if (!(sounds_ & kSoundHardDrop)) sounds_ |= kSoundLock;
  const int prev_streak = streak_;
  if (landed.new_holes > 0) {
    streak_ = 0;
    sounds_ |= kSoundGap;
    if (streak_multiplier(prev_streak) > 1) sounds_ |= kSoundStreakBroken;
  } else if (++streak_ > best_streak_) {
    best_streak_ = streak_;
  }

  const int prev_level = level_;
  phase_timer_ = 0;
  clear_count_ = board_.find_full_rows(clear_rows_);
  if (clear_count_ > 0) {
    score_ += kLineScores[clear_count_] * static_cast<uint32_t>(level_ + 1) *
              static_cast<uint32_t>(streak_multiplier(streak_));
    lines_ += clear_count_;
    level_ = lines_ / lines_per_level(mode_);
    phase_ = Phase::LineClear;
    sounds_ |= kSoundClear;
  } else {
    phase_ = Phase::Entry;
  }

  if (clear_count_ == 4) emit(GameEvent::FourLines);
  else if (level_ > prev_level) emit(GameEvent::LevelUp);
  else if (streak_ == 0 && streak_multiplier(prev_streak) > 1) emit(GameEvent::StreakBroken);
  else if (oracle_target_.valid() && clear_count_ > oracle_target_.lines) emit(GameEvent::Bold);
  else if (clear_count_ > 0 && as_planned) emit(GameEvent::AsForeseen);
}

void Game::game_over() {
  has_piece_ = false;
  state_ = GameState::GameOver;
  phase_timer_ = 0;
  save_records();
  emit(GameEvent::GameOver);
}

// QUIT from the pause menu: what the run beat so far still counts, then back to the title
// without the curtain or the oracle's game-over line.
void Game::quit_to_title() {
  has_piece_ = false;
  phase_ = Phase::Entry;
  clear_count_ = 0;
  save_records();
  state_ = GameState::Title;
}

void Game::save_records() {
  Records& best = records_[static_cast<int>(mode_)];
  const auto beat = [this](uint32_t& record, uint32_t value, RecordFlag flag) {
    if (value <= record) return;
    record = value;
    new_records_ |= flag;
  };
  beat(best.score, score_, kRecordScore);
  beat(best.lines, static_cast<uint32_t>(lines_), kRecordLines);
  beat(best.level, static_cast<uint32_t>(level_), kRecordLevel);
  beat(best.streak, static_cast<uint32_t>(best_streak_), kRecordStreak);
  if (new_records_ && storage_) storage_->save_records(static_cast<int>(mode_), best);
}

void Game::emit(GameEvent event) {
  last_event_ = event;
  ++event_count_;
}

void Game::tick_playing(uint16_t held, uint16_t pressed) {
  switch (phase_) {
    case Phase::Falling:
      tick_falling(held, pressed);
      break;
    case Phase::Entry:
      das_step(held);  // keep the auto-repeat charged between pieces
      if (++phase_timer_ >= kEntryDelay) spawn();
      break;
    case Phase::LineClear:
      das_step(held);
      if (++phase_timer_ >= kLineClearFrames) {
        board_.remove_rows(clear_rows_, clear_count_);
        clear_count_ = 0;
        spawn();
      }
      break;
  }
}

void Game::tick_falling(uint16_t held, uint16_t pressed) {
  if (const int dir = das_step(held)) {
    if (try_move(dir, 0)) {
      after_move();
      sounds_ |= kSoundMove;
    }
  }
  if (pressed & kRotateCW) try_rotate(1);
  if (pressed & kRotateCCW) try_rotate(-1);

  if (pressed & kHardDrop) {
    sounds_ |= kSoundHardDrop;
    uint32_t dist = 0;
    while (try_move(0, 1)) ++dist;
    score_ += 2 * dist;
    lock_piece();
    return;
  }

  const bool soft = held & kDown;
  int interval = gravity_frames(level_);
  if (soft && interval > kSoftDropFrames) interval = kSoftDropFrames;
  if (++gravity_timer_ >= interval) {
    gravity_timer_ = 0;
    if (try_move(0, 1)) {
      if (soft) score_ += 1;
      if (piece_.y > lowest_y_) {
        lowest_y_ = piece_.y;
        lock_resets_ = 0;
      }
    }
  }

  if (fits(0, 1)) {
    lock_timer_ = 0;
    return;
  }
  if (++lock_timer_ >= kLockDelay) lock_piece();
}

// Returns -1/+1 on frames where the held direction should move the piece, else 0.
int Game::das_step(uint16_t held) {
  int dir = 0;
  if (held & kLeft) dir -= 1;
  if (held & kRight) dir += 1;
  if (dir == 0) {
    das_dir_ = 0;
    das_timer_ = 0;
    return 0;
  }
  if (dir != das_dir_) {
    das_dir_ = dir;
    das_timer_ = 0;
    return dir;
  }
  if (++das_timer_ >= kDasDelay) {
    das_timer_ = kDasDelay - kDasRepeat;
    return dir;
  }
  return 0;
}

bool Game::fits(int dx, int dy) const {
  return board_.fits(piece_.type, piece_.rot, piece_.x + dx, piece_.y + dy);
}

bool Game::try_move(int dx, int dy) {
  if (!fits(dx, dy)) return false;
  piece_.x += dx;
  piece_.y += dy;
  return true;
}

void Game::try_rotate(int dir) {
  const int rot = (piece_.rot + dir) & 3;
  for (int i = 0; i < kick_count(piece_.type); ++i) {
    const Kick k = kick(piece_.type, piece_.rot, dir, i);
    if (board_.fits(piece_.type, rot, piece_.x + k.dx, piece_.y + k.dy)) {
      piece_.rot = rot;
      piece_.x += k.dx;
      piece_.y += k.dy;
      after_move();
      sounds_ |= kSoundRotate;
      return;
    }
  }
}

// A successful move or rotation on the ground buys more time, up to a limit that only
// resets once the piece reaches a new lowest row.
void Game::after_move() {
  if (piece_.y > lowest_y_) {
    lowest_y_ = piece_.y;
    lock_resets_ = 0;
  }
  if (lock_timer_ > 0 && lock_resets_ < kMaxLockResets) {
    lock_timer_ = 0;
    ++lock_resets_;
  }
}

uint32_t Game::random() {
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return rng_;
}

}  // namespace zentris
