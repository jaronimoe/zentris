// Minimal self-contained tests for the game core. Run via `ctest` or directly.

#include <cstdio>
#include <string>

#include "bot.h"
#include "core/board.h"
#include "core/game.h"
#include "core/oracle.h"
#include "core/oracle_speech.h"
#include "core/pieces.h"
#include "core/storage.h"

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

bool has_cell(const Shape& s, int x, int y) {
  for (const Cell& c : s)
    if (c.x == x && c.y == y) return true;
  return false;
}

// Starts a game and releases Start so later presses register.
Game started_game() {
  Game g(1);
  g.tick(kStart);
  g.tick(0);
  return g;
}

void test_rotations() {
  const Shape& t_right = piece_cells(PieceType::T, 1);
  CHECK(has_cell(t_right, 1, 0) && has_cell(t_right, 1, 1) && has_cell(t_right, 1, 2) &&
        has_cell(t_right, 2, 1));

  const Shape& i_right = piece_cells(PieceType::I, 1);
  for (int y = 0; y < 4; ++y) CHECK(has_cell(i_right, 2, y));

  const Shape& i_left = piece_cells(PieceType::I, 3);
  for (int y = 0; y < 4; ++y) CHECK(has_cell(i_left, 1, y));

  for (int r = 1; r < 4; ++r) {
    const Shape& o = piece_cells(PieceType::O, r);
    CHECK(has_cell(o, 1, 0) && has_cell(o, 2, 0) && has_cell(o, 1, 1) && has_cell(o, 2, 1));
  }
}

void test_kicks() {
  // SRS 0->R second and third tests are (-1,0) and (-1,+1 up), i.e. y = -1 in screen space.
  const Kick k1 = kick(PieceType::T, 0, 1, 1);
  const Kick k2 = kick(PieceType::T, 0, 1, 2);
  CHECK(k1.dx == -1 && k1.dy == 0);
  CHECK(k2.dx == -1 && k2.dy == -1);
  CHECK(kick_count(PieceType::O) == 1);
}

void test_remove_rows() {
  Board b;
  for (int x = 0; x < kBoardW; ++x) {
    b.set(x, kBoardH - 1, 1);
    b.set(x, kBoardH - 2, 2);
  }
  b.set(0, kBoardH - 3, 3);
  int rows[kMaxClearRows];
  const int n = b.find_full_rows(rows);
  CHECK(n == 2);
  CHECK(rows[0] == kBoardH - 2 && rows[1] == kBoardH - 1);
  b.remove_rows(rows, n);
  CHECK(b.at(0, kBoardH - 1) == 3);
  for (int x = 1; x < kBoardW; ++x) CHECK(b.at(x, kBoardH - 1) == 0);
  CHECK(b.at(0, kBoardH - 3) == 0);
}

// Fills rows from the bottom; each string is one row, '#' = block.
Board board_from(const char* const* rows, int count) {
  Board b;
  for (int i = 0; i < count; ++i) {
    const int y = kBoardH - count + i;
    for (int x = 0; x < kBoardW; ++x)
      if (rows[i][x] == '#') b.set(x, y, 1);
  }
  return b;
}

void test_oracle_deep_well_gets_i() {
  const char* rows[] = {"######.###", "######.###", "######.###", "######.###"};
  const Board b = board_from(rows, 4);
  for (uint32_t r = 0; r < 16; ++r) {
    const OracleChoice c = choose_piece(b, r);
    CHECK(c.type == PieceType::I);
    CHECK(c.target.lines == 4);
    for (const Cell& cell : piece_cells(c.type, c.target.rot)) CHECK(c.target.x + cell.x == 6);
  }
}

void test_oracle_picks_a_clearing_piece() {
  // The board from the first play test: only the bottom row can be completed.
  const char* rows[] = {".#..#...##", "##..##.###", "######.###"};
  const Board b = board_from(rows, 3);
  CHECK(best_placement(b, PieceType::I).lines == 1);
  CHECK(best_placement(b, PieceType::O).lines == 0);
  for (uint32_t r = 0; r < 32; ++r) {
    const OracleChoice c = choose_piece(b, r);
    CHECK(c.target.valid());
    CHECK(c.target.lines == 1);
  }
}

bool is_one_of(PieceType t, const char* names) {
  const char kNames[] = "IOTSZJL";
  for (; *names; ++names)
    if (kNames[static_cast<int>(t)] == *names) return true;
  return false;
}

// Play-test board: six pieces clear the bottom row, but only T and S do it without
// leaving a hole or a tower.
void test_oracle_prefers_clean_clears() {
  const char* rows[] = {"#.........", "#........#", "##.#######"};
  const Board b = board_from(rows, 3);
  for (uint32_t r = 0; r < 64; ++r) {
    const OracleChoice c = choose_piece(b, r);
    CHECK(is_one_of(c.type, "TS"));
    CHECK(c.target.lines == 1);
    CHECK(c.target.new_holes == 0);
  }
}

// Play-test boards where no piece clears a line: the oracle fills one of the two bottom
// gaps without creating a hole. With tall walls next to the gaps, J and L can't do that.
void test_oracle_fills_lowest_gap() {
  const char* walled[] = {"......##..", "##....##..", "###...###.", "###...###.", "###...###.",
                          "###...###.", "###...###.", "###...###.", "###.#.####"};
  const char* open[] = {".......#..", ".......#..", "#.#...####", "###.#.####"};
  const Board walled_board = board_from(walled, 9);
  const Board open_board = board_from(open, 4);
  bool walled_seen[kPieceCount] = {};
  bool open_seen[kPieceCount] = {};
  for (uint32_t r = 0; r < 64; ++r) {
    const OracleChoice w = choose_piece(walled_board, r);
    CHECK(is_one_of(w.type, "ITSZ"));
    CHECK(w.target.lines == 0 && w.target.new_holes == 0 && w.target.deepest == kBoardH - 1);
    walled_seen[static_cast<int>(w.type)] = true;

    const OracleChoice o = choose_piece(open_board, r);
    CHECK(is_one_of(o.type, "ITSZJL"));
    CHECK(o.target.lines == 0 && o.target.new_holes == 0 && o.target.deepest == kBoardH - 1);
    open_seen[static_cast<int>(o.type)] = true;
  }
  // Every clean gap-filler gets dealt, not just the flattest one.
  for (int t = 0; t < kPieceCount; ++t) {
    CHECK(walled_seen[t] == is_one_of(static_cast<PieceType>(t), "ITSZ"));
    CHECK(open_seen[t] == is_one_of(static_cast<PieceType>(t), "ITSZJL"));
  }
}

// On an empty board, every piece that can lie flat without a hole is fair game; S and Z
// always leave one.
void test_oracle_empty_board() {
  const Board empty;
  bool seen[kPieceCount] = {};
  for (uint32_t r = 0; r < 64; ++r) {
    const OracleChoice c = choose_piece(empty, r);
    CHECK(c.target.valid());
    CHECK(c.target.lines == 0 && c.target.new_holes == 0);
    seen[static_cast<int>(c.type)] = true;
  }
  for (int t = 0; t < kPieceCount; ++t)
    CHECK(seen[t] == is_one_of(static_cast<PieceType>(t), "IOTJL"));
}

void test_spawn_and_gravity() {
  Game g = started_game();
  CHECK(g.state() == GameState::Playing);
  CHECK(g.has_piece());
  CHECK(g.piece().x == 3 && g.piece().y == kHiddenRows);

  const int y0 = g.piece().y;
  int ticks = 1;  // the release tick in started_game() already counted one gravity frame
  while (g.piece().y == y0 && ticks < 100) {
    g.tick(0);
    ++ticks;
  }
  CHECK(ticks == 48);  // level 0 gravity
}

void test_hard_drop() {
  Game g = started_game();
  const ActivePiece p = g.piece();
  int dist = 0;
  while (g.board().fits(p.type, p.rot, p.x, p.y + dist + 1)) ++dist;

  g.tick(kHardDrop);
  CHECK(g.score() == static_cast<uint32_t>(2 * dist));
  CHECK(!g.has_piece());
  CHECK(g.phase() == Phase::Entry);
  for (int i = 0; i < 6; ++i) g.tick(0);
  CHECK(g.has_piece());
}

void test_das() {
  Game g = started_game();
  const int x0 = g.piece().x;
  g.tick(kRight);
  CHECK(g.piece().x == x0 + 1);  // immediate move on press
  for (int i = 0; i < 9; ++i) g.tick(kRight);
  CHECK(g.piece().x == x0 + 1);  // still charging
  g.tick(kRight);
  CHECK(g.piece().x == x0 + 2);  // auto-repeat kicks in
  for (int i = 0; i < 3; ++i) g.tick(kRight);
  CHECK(g.piece().x == x0 + 3);
  for (int i = 0; i < 30; ++i) g.tick(kRight);
  const ActivePiece& p = g.piece();
  CHECK(!g.board().fits(p.type, p.rot, p.x + 1, p.y));  // stopped at the wall
}

void test_pause() {
  Game g = started_game();
  g.tick(kPause);
  CHECK(g.state() == GameState::Paused);
  const int y = g.piece().y;
  for (int i = 0; i < 200; ++i) g.tick(0);
  CHECK(g.piece().y == y);
  g.tick(kPause);
  CHECK(g.state() == GameState::Playing);
}

void test_reckless_top_out() {
  Game g(7);
  tools::GreedyBot bot;
  bot.set_reckless(true);
  int frames = 0;
  while (g.state() != GameState::GameOver && frames < 5000) {
    g.tick(bot.input(g));
    ++frames;
  }
  CHECK(g.state() == GameState::GameOver);
  CHECK(g.score() > 0);
  CHECK(g.hi_score() == g.score());
  CHECK(g.new_records() & kRecordScore);
}

void test_bot_clears_lines() {
  Game g(42);
  tools::GreedyBot bot;
  int prev_lines = 0;
  uint32_t prev_score = 0;
  for (int i = 0; i < 20000 && g.state() != GameState::GameOver; ++i) {
    g.tick(bot.input(g));
    if (g.lines() > prev_lines) {
      CHECK(g.score() > prev_score);
      CHECK(g.level() == g.lines() / lines_per_level(g.mode()));
    }
    prev_lines = g.lines();
    prev_score = g.score();
  }
  CHECK(g.lines() >= 20);
}

class MemoryStorage : public Storage {
 public:
  explicit MemoryStorage(uint32_t score) {
    for (Records& r : records_) r.score = score;
  }
  Records load_records(int mode) override { return records_[mode]; }
  void save_records(int mode, const Records& records) override {
    records_[mode] = records;
    ++saves_;
  }
  Records records_[kModeCount];
  int saves_ = 0;
};

// Hard-drops the first piece, then swaps in `board` before the next piece is chosen.
void start_with_board(Game& g, const Board& board) {
  g.tick(kStart);
  g.tick(0);
  g.tick(kHardDrop);
  g.load_board(board);
  g.tick(0);
}

// Lets the bot play until the game reports a new event; returns it.
GameEvent next_event(Game& g, tools::GreedyBot& bot) {
  const uint32_t count = g.event_count();
  for (int i = 0; i < 2000 && g.event_count() == count; ++i) g.tick(bot.input(g));
  return g.event_count() == count ? GameEvent::None : g.last_event();
}

void test_streak_multiplier() {
  CHECK(streak_multiplier(0) == 1);
  CHECK(streak_multiplier(9) == 1);
  CHECK(streak_multiplier(10) == 2);
  CHECK(streak_multiplier(25) == 3);
  CHECK(streak_multiplier(49) == 3);
  CHECK(streak_multiplier(50) == 4);
  CHECK(streak_multiplier(500) == 4);
}

void test_streak_counts_and_breaks() {
  Game g(5);
  g.tick(kStart);
  g.tick(0);
  g.tick(kHardDrop);  // the oracle only deals flat, hole-free pieces on an empty board
  CHECK(g.streak() == 1);

  // A lone block under the spawn column: any piece dropped straight down bridges it.
  const char* bump[] = {"....#....."};
  g.load_board(board_from(bump, 1));
  while (!g.has_piece()) g.tick(0);
  g.tick(kHardDrop);
  CHECK(g.streak() == 0);
  CHECK(g.best_streak() == 1);
}

// One press: the action down for a tick, then released.
void tap(Game& g, uint16_t action) {
  g.tick(action);
  g.tick(0);
}

void test_pause_menu() {
  Game g = started_game();
  tap(g, kStart);
  CHECK(g.state() == GameState::Paused);
  CHECK(g.pause_item() == PauseItem::Resume);
  tap(g, kStart);  // RESUME is selected, so Start pauses and resumes as before
  CHECK(g.state() == GameState::Playing);

  tap(g, kPause);
  g.tick(kDown);
  CHECK(g.sounds() & kSoundSelect);
  g.tick(0);
  CHECK(g.pause_item() == PauseItem::Help);
  tap(g, kDown);
  CHECK(g.pause_item() == PauseItem::Quit);
  tap(g, kDown);  // wraps around
  CHECK(g.pause_item() == PauseItem::Resume);
  tap(g, kUp);
  CHECK(g.pause_item() == PauseItem::Quit);
  tap(g, kPause);  // Pause resumes whatever is selected
  CHECK(g.state() == GameState::Playing);

  tap(g, kPause);
  CHECK(g.pause_item() == PauseItem::Resume);  // the cursor starts over
  const ActivePiece before = g.piece();
  tap(g, kRotateCW);  // A confirms too, without rotating the piece
  CHECK(g.state() == GameState::Playing);
  CHECK(g.piece().rot == before.rot);
}

// QUIT counts like a game over for the records, then goes straight to the title.
void test_quit_keeps_records() {
  MemoryStorage storage(0);
  Game g(7, &storage);
  tap(g, kStart);
  tap(g, kHardDrop);
  const uint32_t score = g.score();
  CHECK(score > 0);
  const uint32_t events = g.event_count();
  tap(g, kPause);
  tap(g, kUp);
  CHECK(g.pause_item() == PauseItem::Quit);
  tap(g, kStart);
  CHECK(g.state() == GameState::Title);
  CHECK(!g.has_piece());
  CHECK(g.event_count() == events);  // no game-over line from the oracle
  CHECK(storage.saves_ == 1);
  CHECK(storage.records_[static_cast<int>(GameMode::Mellow)].score == score);
  CHECK(g.hi_score() == score);
  CHECK(g.mode() == GameMode::Mellow);

  tap(g, kStart);  // a new game in the same mode
  CHECK(g.state() == GameState::Playing);
  CHECK(g.score() == 0);
}

void test_help_from_title() {
  Game g(3);
  for (int i = 0; i < 4; ++i) tap(g, kDown);
  CHECK(g.title_slot() == kTitleHelpSlot);
  CHECK(g.mode() == GameMode::NoMercy);
  tap(g, kStart);
  CHECK(g.help_open());
  CHECK(g.state() == GameState::Title);
  CHECK(g.help_page() == HelpPage::Controls);
  g.tick(kRight);
  CHECK(g.sounds() & kSoundSelect);
  g.tick(0);
  CHECK(g.help_page() == HelpPage::Modes);
  tap(g, kRight);  // wraps around
  CHECK(g.help_page() == HelpPage::Controls);
  tap(g, kLeft);
  CHECK(g.help_page() == HelpPage::Modes);
  tap(g, kUp);  // the title's list doesn't move under the help screen
  CHECK(g.title_slot() == kTitleHelpSlot);
  tap(g, kStart);  // closes help; doesn't start a game
  CHECK(!g.help_open());
  CHECK(g.state() == GameState::Title);
  tap(g, kDown);
  CHECK(g.mode() == GameMode::ZeroEffort);
}

void test_help_from_pause() {
  Game g = started_game();
  tap(g, kPause);
  tap(g, kDown);
  tap(g, kStart);
  CHECK(g.help_open());
  CHECK(g.state() == GameState::Paused);
  CHECK(g.help_page() == HelpPage::Controls);
  const int y = g.piece().y;
  for (int i = 0; i < 200; ++i) g.tick(0);
  CHECK(g.piece().y == y);  // still paused underneath
  tap(g, kPause);  // closes help, back on the pause menu
  CHECK(!g.help_open());
  CHECK(g.state() == GameState::Paused);
  CHECK(g.pause_item() == PauseItem::Help);
  tap(g, kRotateCW);
  CHECK(g.help_open());
  tap(g, kRotateCCW);  // B closes it too
  CHECK(!g.help_open());
  CHECK(g.state() == GameState::Paused);
}

void test_hi_score_storage() {
  MemoryStorage high(1000000);
  Game a(7, &high);
  CHECK(a.hi_score() == 1000000);
  tools::GreedyBot reckless;
  reckless.set_reckless(true);
  while (a.state() != GameState::GameOver) a.tick(reckless.input(a));
  CHECK(!(a.new_records() & kRecordScore));
  CHECK(high.records_[0].score == 1000000);

  MemoryStorage empty(0);
  Game b(7, &empty);
  while (b.state() != GameState::GameOver) b.tick(reckless.input(b));
  CHECK(empty.saves_ == 1);
  CHECK(empty.records_[0].score == b.score());
}

// Each record is beaten on its own: a new best score doesn't touch a better lines record.
void test_records_are_independent() {
  MemoryStorage storage(0);
  storage.records_[0].lines = 50;
  storage.records_[0].streak = 1000;
  Game g(7, &storage);
  CHECK(g.records().lines == 50);
  tools::GreedyBot reckless;
  reckless.set_reckless(true);
  while (g.state() != GameState::GameOver) g.tick(reckless.input(g));
  CHECK(g.new_records() & kRecordScore);
  CHECK(!(g.new_records() & kRecordLines));
  CHECK(!(g.new_records() & kRecordStreak));
  CHECK(storage.records_[0].score == g.score());
  CHECK(storage.records_[0].lines == 50);
  CHECK(storage.records_[0].streak == 1000);
}

void test_modes() {
  CHECK(lines_per_level(GameMode::Mellow) == 10);
  CHECK(lines_per_level(GameMode::Rush) == 4);
  CHECK(lines_per_level(GameMode::Zenless) == 1);
  CHECK(lines_per_level(GameMode::ZeroEffort) == 10);
  CHECK(lines_per_level(GameMode::NoMercy) == 10);

  // The title lists the easiest first; the enum order only indexes the saved records.
  CHECK(title_mode(0) == GameMode::ZeroEffort);
  CHECK(title_mode(1) == GameMode::Mellow);
  CHECK(title_mode(3) == GameMode::Zenless);
  CHECK(title_mode(4) == GameMode::NoMercy);

  Game g(3);
  CHECK(g.mode() == GameMode::Mellow);
  CHECK(g.title_slot() == 1);
  g.tick(kUp);
  CHECK(g.sounds() & kSoundSelect);
  g.tick(0);
  CHECK(g.mode() == GameMode::ZeroEffort);
  g.tick(kUp);  // wraps around to HELP, below the modes
  g.tick(0);
  CHECK(g.title_slot() == kTitleHelpSlot);
  CHECK(g.mode() == GameMode::ZeroEffort);  // HELP isn't a mode
  g.tick(kUp);
  g.tick(0);
  CHECK(g.mode() == GameMode::NoMercy);
  g.tick(kUp);
  g.tick(0);
  CHECK(g.mode() == GameMode::Zenless);
  g.tick(kDown);
  g.tick(0);
  g.tick(kDown);
  g.tick(0);
  CHECK(g.title_slot() == kTitleHelpSlot);
  g.tick(kDown);
  g.tick(0);
  CHECK(g.mode() == GameMode::ZeroEffort);
  g.tick(kDown);
  g.tick(0);
  CHECK(g.mode() == GameMode::Mellow);
  g.tick(kDown);
  g.tick(0);
  CHECK(g.mode() == GameMode::Rush);
}

// High scores are kept per mode, and the title shows the selected mode's.
void test_hi_score_per_mode() {
  MemoryStorage storage(0);
  storage.records_[2].score = 777;
  Game g(9, &storage);
  CHECK(g.hi_score() == 0);
  g.tick(kDown);  // Rush
  g.tick(0);
  tools::GreedyBot reckless;
  reckless.set_reckless(true);
  while (g.state() != GameState::GameOver) g.tick(reckless.input(g));
  CHECK(g.mode() == GameMode::Rush);
  CHECK(storage.records_[0].score == 0);
  CHECK(storage.records_[1].score == g.score());
  CHECK(storage.records_[2].score == 777);

  while (g.state() != GameState::Title) g.tick(reckless.input(g));
  g.tick(0);
  g.tick(kDown);  // Zenless
  CHECK(g.hi_score() == 777);
}

void test_zenless_levels_per_line() {
  Game g(42);
  g.tick(kDown);  // Rush
  g.tick(0);
  g.tick(kDown);  // Zenless
  g.tick(0);
  tools::GreedyBot bot;
  while (g.lines() < 12 && g.state() != GameState::GameOver) g.tick(bot.input(g));
  CHECK(g.level() == g.lines());
}

void test_events() {
  tools::GreedyBot bot;

  Game foreseen(11);
  const char* playtest[] = {"#.........", "#........#", "##.#######"};
  start_with_board(foreseen, board_from(playtest, 3));
  CHECK(foreseen.last_event() == GameEvent::Start);
  CHECK(next_event(foreseen, bot) == GameEvent::AsForeseen);

  Game four(11);
  const char* well[] = {"######.###", "######.###", "######.###", "######.###"};
  start_with_board(four, board_from(well, 4));
  CHECK(next_event(four, bot) == GameEvent::FourLines);

  Game over(11);
  tools::GreedyBot reckless;
  reckless.set_reckless(true);
  while (over.state() != GameState::GameOver) over.tick(reckless.input(over));
  CHECK(over.last_event() == GameEvent::GameOver);
}

void test_speech() {
  Game g(11);
  OracleSpeech speech;
  tools::GreedyBot reckless;
  reckless.set_reckless(true);
  while (g.state() != GameState::GameOver) {
    g.tick(reckless.input(g));
    speech.tick(g);
  }
  CHECK(speech.speaking());
  const LineSet game_over = oracle_lines(GameEvent::GameOver);
  bool from_set = false;
  for (int i = 0; i < game_over.count; ++i) from_set |= speech.line() == game_over.lines[i];
  CHECK(from_set);
  for (int i = 0; i < 400; ++i) speech.tick(g);
  CHECK(!speech.speaking());
}

void test_wrap_text() {
  char lines[kSpeechLines][kSpeechChars + 1];
  CHECK(wrap_text("THAT HOLE WAS NOT IN THE PLAN.", lines, kSpeechLines) == 3);
  CHECK(std::string(lines[0]) == "THAT HOLE");
  CHECK(std::string(lines[1]) == "WAS NOT IN");
  CHECK(std::string(lines[2]) == "THE PLAN.");
  CHECK(wrap_text("INTERESTING...", lines, kSpeechLines) == 0);
  CHECK(wrap_text("ONE TWO THREE FOUR FIVE SIX SEVEN", lines, kSpeechLines) == 0);
}

// Every line in oracle_lines.cpp has to fit the bubble.
void test_oracle_lines_fit() {
  const GameEvent events[] = {GameEvent::Start,        GameEvent::AsForeseen, GameEvent::Bold,
                              GameEvent::StreakBroken, GameEvent::LevelUp,    GameEvent::FourLines,
                              GameEvent::GameOver};
  char lines[kSpeechLines][kSpeechChars + 1];
  for (int voice = 0; voice < 2; ++voice)
  for (GameEvent e : events) {
    const LineSet set = oracle_lines(e, voice ? GameMode::NoMercy : GameMode::Mellow);
    CHECK(set.count > 0);
    for (int i = 0; i < set.count; ++i) {
      if (wrap_text(set.lines[i], lines, kSpeechLines) == 0) {
        std::printf("does not fit the bubble: \"%s\"\n", set.lines[i]);
        ++g_failures;
      }
    }
  }
}

uint32_t xorshift(uint32_t& s) {
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return s;
}

// Drops the oracle's piece on its target, like a player who never touches anything, and
// clears full rows. Returns how many.
int land(Board& b, const OracleChoice& c) {
  b.place(c.type, c.target.rot, c.target.x, c.target.y);
  int rows[kMaxClearRows];
  const int n = b.find_full_rows(rows);
  b.remove_rows(rows, n);
  return n;
}

bool board_is_empty(const Board& b) {
  for (int y = 0; y < kBoardH; ++y)
    for (int x = 0; x < kBoardW; ++x)
      if (b.at(x, y)) return false;
  return true;
}

// From an empty board every cycle is nine flush pieces and an I that clears four lines,
// leaving the board empty again. Wells and pieces vary from cycle to cycle.
void test_zero_effort_cycles() {
  bool wells[kBoardW] = {};
  bool types[kPieceCount] = {};
  int max_nodes = 0;
  for (uint32_t seed = 1; seed <= 300; ++seed) {
    FourLinePlanner planner;
    Board b;
    uint32_t rng = seed;
    for (int cycle = 0; cycle < 4; ++cycle) {
      for (int piece = 0; piece < kMaxPlanSteps; ++piece) {
        OracleChoice c;
        CHECK(planner.next(b, xorshift(rng), c));
        if (piece == 0) {
          wells[planner.well()] = true;
          if (planner.last_search_nodes() > max_nodes) max_nodes = planner.last_search_nodes();
        }
        types[static_cast<int>(c.type)] = true;
        const bool last = piece == kMaxPlanSteps - 1;
        CHECK(c.target.valid() && c.target.new_holes == 0);
        CHECK(c.target.lines == (last ? 4 : 0));
        if (last) CHECK(c.type == PieceType::I);
        CHECK(land(b, c) == (last ? 4 : 0));
      }
      CHECK(board_is_empty(b));
    }
  }
  for (bool w : wells) CHECK(w);
  for (bool t : types) CHECK(t);
  CHECK(max_nodes < 200);  // plans from an empty board are found quickly
}

// A piece put somewhere else gets a new plan if the board can still become a 4-line clear;
// otherwise the planner gives up and the normal oracle takes over until it can again.
void test_zero_effort_replans_and_gives_up() {
  FourLinePlanner planner;
  OracleChoice c;

  const char* hole[] = {".#........", "##.......#"};
  CHECK(!planner.next(board_from(hole, 2), 1, c));
  CHECK(planner.well() == -1);

  const char* tall[] = {"#.........", "#.........", "#.........", "#.........", "#........."};
  CHECK(!planner.next(board_from(tall, 5), 1, c));

  // Only column 5 is free for a well, and five columns of three cells can't be filled.
  const char* no_well[] = {"#####.####"};
  CHECK(!planner.next(board_from(no_well, 1), 1, c));

  // A J and an L dropped at the walls, not part of any plan: finished within one cycle, then
  // back to empty.
  const char* off_plan[] = {"#........#", "###....###"};
  for (uint32_t seed = 1; seed <= 50; ++seed) {
    Board b = board_from(off_plan, 2);
    uint32_t rng = seed;
    int pieces = 0;
    int lines = 0;
    while (lines == 0 && pieces < kMaxPlanSteps) {
      CHECK(planner.next(b, xorshift(rng), c));
      CHECK(c.target.new_holes == 0);
      lines = land(b, c);
      ++pieces;
    }
    CHECK(lines == 4);
    CHECK(board_is_empty(b));
  }

  // Once the board is empty again, a new cycle starts.
  CHECK(planner.next(Board{}, 7, c));
  CHECK(planner.well() >= 0);
}

// ZERO EFFORT with nobody at the controls (or only dropping): every piece spawns lined up
// over its spot and every clear is four lines, ten pieces apart.
void test_zero_effort_game_plays_itself() {
  for (int hard = 0; hard < 2; ++hard) {
    Game g(21);
    g.tick(kUp);  // Mellow -> ZERO EFFORT
    g.tick(0);
    CHECK(g.mode() == GameMode::ZeroEffort);
    g.tick(kStart);
    g.tick(0);
    int pieces = 0;
    int prev_lines = 0;
    bool had_piece = false;
    uint16_t input = 0;
    for (int i = 0; i < 500000 && g.lines() < 40 && g.state() == GameState::Playing; ++i) {
      if (g.has_piece() && !had_piece) {
        CHECK(g.piece().rot == g.oracle_target().rot && g.piece().x == g.oracle_target().x);
        ++pieces;
      }
      had_piece = g.has_piece();
      input = hard && g.has_piece() && !input ? kHardDrop : 0;
      g.tick(input);
      if (g.lines() != prev_lines) {
        CHECK(g.lines() - prev_lines == 4);
        CHECK(pieces % kMaxPlanSteps == 0);
        prev_lines = g.lines();
      }
    }
    CHECK(g.state() == GameState::Playing);
    CHECK(g.lines() == 40 && pieces == 100);
    CHECK(g.level() == 4);
    CHECK(g.streak() == 100);
  }
}

// ZERO EFFORT after the player pushes one piece to the right wall and then lets go: the normal
// oracle may take over for a while, but 4-line clears come back without any help.
void test_zero_effort_comes_back() {
  for (uint32_t seed = 1; seed <= 20; ++seed) {
    Game g(seed);
    g.tick(kUp);  // ZERO EFFORT
    g.tick(0);
    g.tick(kStart);
    g.tick(0);
    int pieces = 0;
    int after = -1;  // pieces since the push
    bool had_piece = false;
    bool back = false;
    for (int i = 0; i < 1000000 && !back && after < 100; ++i) {
      if (g.has_piece() && !had_piece) {
        ++pieces;
        if (after >= 0) ++after;
      }
      had_piece = g.has_piece();
      uint16_t input = 0;
      if (after < 0 && pieces == 3 + static_cast<int>(seed % 5) && g.has_piece()) {
        const ActivePiece& p = g.piece();
        if (g.board().fits(p.type, p.rot, p.x + 1, p.y)) input = (i & 1) ? kRight : 0;
        else after = 0;
      }
      const int lines = g.lines();
      g.tick(input);
      back = after >= 0 && g.lines() - lines == 4;
    }
    CHECK(back);
    CHECK(g.state() == GameState::Playing);
  }
}

// A gap that only a flat I fills, under an overhang: straight drops can't get there, sliding
// in along the bottom row can.
void test_reachable_finds_tucks() {
  const char* rows[] = {"##........", "#.....####"};
  const Board b = board_from(rows, 2);
  const Placement straight = best_placement(b, PieceType::I);
  const Placement tuck = best_reachable_placement(b, PieceType::I);
  CHECK(tuck.valid());
  CHECK(tuck.score > straight.score);
  bool under_overhang = false;
  for (const Cell& c : piece_cells(PieceType::I, tuck.rot)) {
    CHECK(tuck.y + c.y == kBoardH - 1);
    if (tuck.x + c.x == 1) under_overhang = true;
  }
  CHECK(under_overhang);

  // A full board still lets nothing spawn.
  Board full;
  for (int y = 0; y < kBoardH; ++y)
    for (int x = 0; x < kBoardW; ++x)
      if ((x + y) % 3) full.set(x, y, 1);
  CHECK(!best_reachable_placement(full, PieceType::T).valid());
}

// Every straight drop is reachable too, so the reachable best is never worse.
void test_reachable_covers_straight_drops() {
  uint32_t rng = 77;
  for (int trial = 0; trial < 200; ++trial) {
    Board b;
    for (int x = 0; x < kBoardW; ++x) {
      const int h = static_cast<int>(xorshift(rng) % 9);
      for (int r = 0; r < h; ++r)
        if (xorshift(rng) % 5) b.set(x, kBoardH - 1 - r, 1);  // some holes and overhangs
    }
    int rows[kMaxClearRows];
    if (b.find_full_rows(rows) > 0) continue;
    for (int t = 0; t < kPieceCount; ++t) {
      const Placement straight = best_placement(b, static_cast<PieceType>(t));
      const Placement any = best_reachable_placement(b, static_cast<PieceType>(t));
      CHECK(straight.valid() == any.valid());
      if (straight.valid()) CHECK(any.score >= straight.score);
    }
  }
}

// The deep well that only an I clears completely (T, S, Z, J and L reach in for a line or
// two): NO MERCY never deals the I.
void test_no_mercy_withholds_the_clear() {
  const char* rows[] = {"######.###", "######.###", "######.###", "######.###"};
  const Board b = board_from(rows, 4);
  for (uint32_t r = 0; r < 64; ++r) {
    const OracleChoice c = choose_worst_piece(b, r * 0x9E3779B9u, -1);
    CHECK(c.type != PieceType::I);
    CHECK(c.target.valid() && c.target.lines < 4);
  }
}

// It always deals one of the two worst pieces (by their best reachable spot), both of them
// over time, and never the banned one.
void test_no_mercy_deals_from_the_worst_two() {
  const char* rows[] = {"#.........", "##..#...##", "###.##.###"};
  const Board b = board_from(rows, 3);
  int scores[kPieceCount];
  for (int t = 0; t < kPieceCount; ++t)
    scores[t] = best_reachable_placement(b, static_cast<PieceType>(t)).score;
  for (int banned = -1; banned < kPieceCount; ++banned) {
    bool seen[kPieceCount] = {};
    for (uint32_t r = 0; r < 64; ++r) {
      const OracleChoice c = choose_worst_piece(b, r * 0x9E3779B9u, banned);
      const int t = static_cast<int>(c.type);
      CHECK(t != banned);
      seen[t] = true;
      int better = 0;  // pieces (not banned) worse than this one
      for (int o = 0; o < kPieceCount; ++o)
        if (o != banned && scores[o] < scores[t]) ++better;
      CHECK(better <= 1);
      CHECK(c.target.score == scores[t]);
    }
    int kinds = 0;
    for (bool s : seen) kinds += s;
    CHECK(kinds >= 2);
  }
}

// A whole game: never three of the same piece in a row, and the bot does far worse than in
// MELLOW.
void test_no_mercy_game() {
  int mellow_lines = 0;
  int mercy_lines = 0;
  for (uint32_t seed = 1; seed <= 4; ++seed) {
    for (int mercy = 0; mercy < 2; ++mercy) {
      Game g(seed);
      if (mercy) {
        for (int i = 0; i < 3; ++i) {  // MELLOW -> RUSH -> ZENLESS -> NO MERCY
          g.tick(kDown);
          g.tick(0);
        }
        CHECK(g.mode() == GameMode::NoMercy);
      }
      tools::GreedyBot bot;
      int last = -1;
      int run = 0;
      bool had_piece = false;
      for (int i = 0; i < 300000 && g.state() != GameState::GameOver && g.lines() < 150; ++i) {
        if (g.has_piece() && !had_piece) {
          const int t = static_cast<int>(g.piece().type);
          run = t == last ? run + 1 : 1;
          last = t;
          if (mercy) CHECK(run <= 2);
        }
        had_piece = g.has_piece();
        g.tick(bot.input(g));
      }
      (mercy ? mercy_lines : mellow_lines) += g.lines();
    }
  }
  CHECK(mercy_lines * 3 < mellow_lines);
}

}  // namespace

int main() {
  test_rotations();
  test_kicks();
  test_remove_rows();
  test_oracle_deep_well_gets_i();
  test_oracle_picks_a_clearing_piece();
  test_oracle_prefers_clean_clears();
  test_oracle_fills_lowest_gap();
  test_oracle_empty_board();
  test_spawn_and_gravity();
  test_hard_drop();
  test_das();
  test_pause();
  test_pause_menu();
  test_quit_keeps_records();
  test_help_from_title();
  test_help_from_pause();
  test_reckless_top_out();
  test_bot_clears_lines();
  test_streak_multiplier();
  test_streak_counts_and_breaks();
  test_hi_score_storage();
  test_records_are_independent();
  test_modes();
  test_hi_score_per_mode();
  test_zenless_levels_per_line();
  test_events();
  test_speech();
  test_wrap_text();
  test_oracle_lines_fit();
  test_zero_effort_cycles();
  test_zero_effort_replans_and_gives_up();
  test_zero_effort_game_plays_itself();
  test_zero_effort_comes_back();
  test_reachable_finds_tucks();
  test_reachable_covers_straight_drops();
  test_no_mercy_withholds_the_clear();
  test_no_mercy_deals_from_the_worst_two();
  test_no_mercy_game();
  if (g_failures == 0) std::printf("all tests passed\n");
  return g_failures == 0 ? 0 : 1;
}
