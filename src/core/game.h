#pragma once

#include <cstdint>

#include "core/board.h"
#include "core/oracle.h"
#include "core/pieces.h"
#include "core/storage.h"

namespace zentris {

// Logical inputs. The platform layer maps stick, buttons and keys onto these.
enum Action : uint16_t {
  kLeft = 1 << 0,
  kRight = 1 << 1,
  kUp = 1 << 2,
  kDown = 1 << 3,
  kHardDrop = 1 << 4,
  kRotateCW = 1 << 5,
  kRotateCCW = 1 << 6,
  kStart = 1 << 7,
  kPause = 1 << 8,
};

enum class GameState : uint8_t { Title, Playing, Paused, GameOver };

// Sub-state while playing.
enum class Phase : uint8_t {
  Falling,    // a piece is under player control
  Entry,      // short delay before the next piece appears
  LineClear,  // full rows are being wiped
};

// Things the oracle may comment on. At most one per locked piece.
enum class GameEvent : uint8_t {
  None,
  Start,
  AsForeseen,    // cleared lines exactly where the oracle meant the piece to go
  Bold,          // cleared more lines than the oracle planned (tucks, spins)
  StreakBroken,  // created a hole while the streak had a multiplier
  LevelUp,
  FourLines,
  GameOver,
};

// What the last tick should sound like, as bits. Unlike GameEvent there can be several per
// tick, and every hole counts (not only the ones that break a multiplier).
enum SoundFlag : uint16_t {
  kSoundMove = 1 << 0,
  kSoundRotate = 1 << 1,
  kSoundLock = 1 << 2,           // the piece landed by gravity or soft drop
  kSoundHardDrop = 1 << 3,
  kSoundClear = 1 << 4,          // clear_count() rows are going
  kSoundGap = 1 << 5,            // the piece left a new hole
  kSoundStreakBroken = 1 << 6,   // ... and that broke a streak with a multiplier
  kSoundSelect = 1 << 7,         // a menu's cursor or the help page changed
};

// The pause menu, top to bottom. The cursor starts on RESUME each time the game pauses.
enum class PauseItem : uint8_t { Resume, Help, Quit };
constexpr int kPauseItemCount = 3;

// The help screen's pages, flipped with left/right.
enum class HelpPage : uint8_t { Controls, Modes };
constexpr int kHelpPageCount = 2;

struct ActivePiece {
  PieceType type;
  int rot, x, y;
};

constexpr int kTicksPerSecond = 60;

// Chosen on the title screen. Modes differ in how fast the levels (and so the speed) go up.
// In ZERO EFFORT every piece spawns lined up over its spot and the oracle builds toward a
// 4-line clear every cycle; in NO MERCY it deals the worst piece it can. The values index the
// saved records, so new modes go at the end.
enum class GameMode : uint8_t { Mellow, Rush, Zenless, ZeroEffort, NoMercy };
constexpr int kModeCount = 5;

int lines_per_level(GameMode mode);
const char* mode_name(GameMode mode);
// The modes in the order the title lists them, easiest first, hardest last.
GameMode title_mode(int slot);
// The title's list: the modes in slots 0..kModeCount-1, then HELP.
constexpr int kTitleHelpSlot = kModeCount;
constexpr int kTitleSlotCount = kModeCount + 1;

enum RecordFlag : uint8_t {
  kRecordScore = 1 << 0,
  kRecordLines = 1 << 1,
  kRecordLevel = 1 << 2,
  kRecordStreak = 1 << 3,
};

// Line-clear multiplier for a clean streak (pieces placed in a row without a new hole).
int streak_multiplier(int streak);

class Game {
 public:
  // `storage` (optional) keeps the high score between sessions.
  explicit Game(uint32_t seed, Storage* storage = nullptr);

  // Advances one fixed 1/60 s step. `held` is the bitmask of Actions held this step.
  void tick(uint16_t held);

  GameState state() const { return state_; }
  Phase phase() const { return phase_; }
  const Board& board() const { return board_; }
  bool has_piece() const { return has_piece_; }
  const ActivePiece& piece() const { return piece_; }
  // Where the oracle meant the current piece to go. For debugging; the player never sees it.
  const Placement& oracle_target() const { return oracle_target_; }
  uint32_t frame() const { return frame_; }

  GameMode mode() const { return mode_; }
  // The title's cursor (see kTitleHelpSlot). On HELP, mode() stays the last mode picked.
  int title_slot() const { return title_slot_; }
  // The pause menu's cursor.
  PauseItem pause_item() const { return pause_item_; }
  // The help screen shows over the title or the pause menu (state() stays Title or Paused)
  // until it is closed again.
  bool help_open() const { return help_open_; }
  HelpPage help_page() const { return help_page_; }

  uint32_t score() const { return score_; }
  // Best score for the current mode, including the game in progress.
  uint32_t hi_score() const;
  // Saved records for the current mode (not counting the game in progress).
  const Records& records() const { return records_[static_cast<int>(mode_)]; }
  // Which records the last finished game broke, as RecordFlag bits.
  uint8_t new_records() const { return new_records_; }
  int level() const { return level_; }
  int lines() const { return lines_; }
  int streak() const { return streak_; }
  int best_streak() const { return best_streak_; }
  int multiplier() const { return streak_multiplier(streak_); }

  // The most recent event; event_count() goes up by one per event so observers can spot new ones.
  GameEvent last_event() const { return last_event_; }
  uint32_t event_count() const { return event_count_; }

  // SoundFlag bits for the last tick only.
  uint16_t sounds() const { return sounds_; }

  // Replaces the board contents. For tests and debug tools.
  void load_board(const Board& board) { board_ = board; }

  // Line clear animation: rows being wiped and how far the wipe has spread (0..4).
  bool is_clearing_row(int y) const;
  int clear_count() const { return clear_count_; }
  int line_clear_step() const;

  // Game over animation: visible rows covered from the top, and whether it finished.
  int curtain_rows() const;
  bool game_over_ready() const;

 private:
  void start();
  void spawn();
  void lock_piece();
  void game_over();
  void quit_to_title();
  void save_records();
  void tick_title(uint16_t pressed);
  void tick_paused(uint16_t pressed);
  void tick_help(uint16_t pressed);
  void tick_playing(uint16_t held, uint16_t pressed);
  void tick_falling(uint16_t held, uint16_t pressed);
  int das_step(uint16_t held);
  bool fits(int dx, int dy) const;
  bool try_move(int dx, int dy);
  void try_rotate(int dir);
  void after_move();
  void emit(GameEvent event);
  uint32_t random();

  Storage* storage_;
  Board board_;
  GameState state_ = GameState::Title;
  Phase phase_ = Phase::Entry;
  ActivePiece piece_{PieceType::I, 0, 0, 0};
  Placement oracle_target_;
  FourLinePlanner planner_;  // ZERO EFFORT only
  int last_type_ = -1;       // the piece dealt last, and how many times in a row (NO MERCY)
  int repeats_ = 0;
  bool has_piece_ = false;

  uint32_t rng_;

  uint32_t frame_ = 0;
  uint16_t prev_held_ = 0;
  int phase_timer_ = 0;
  int gravity_timer_ = 0;
  int lock_timer_ = 0;
  int lock_resets_ = 0;
  int lowest_y_ = 0;
  int das_dir_ = 0;
  int das_timer_ = 0;

  int clear_rows_[kMaxClearRows] = {};
  int clear_count_ = 0;

  GameMode mode_ = GameMode::Mellow;
  int title_slot_ = 1;  // MELLOW
  PauseItem pause_item_ = PauseItem::Resume;
  bool help_open_ = false;
  HelpPage help_page_ = HelpPage::Controls;

  uint32_t score_ = 0;
  Records records_[kModeCount];
  uint8_t new_records_ = 0;
  int level_ = 0;
  int lines_ = 0;
  int streak_ = 0;
  int best_streak_ = 0;

  GameEvent last_event_ = GameEvent::None;
  uint32_t event_count_ = 0;
  uint16_t sounds_ = 0;
};

}  // namespace zentris
