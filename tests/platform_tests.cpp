// Tests for the hardware-free helpers the device ports use (src/platform/common). Run via
// `ctest` or directly; prints how much a dirty-band push sends per frame.

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "bot.h"
#include "core/game.h"
#include "core/gfx.h"
#include "core/next_window.h"
#include "core/oracle_speech.h"
#include "core/render.h"
#include "platform/common/dirty_bands.h"
#include "platform/common/file_storage.h"
#include "platform/common/pad_input.h"
#include "platform/common/saved_records.h"
#include "platform/miyoo/audio_pump.h"
#include "platform/miyoo/miyoo_input.h"
#include "platform/miyoo/screen_blit.h"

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

constexpr int kPixels = kScreenW * kScreenH;
uint16_t g_frame[kPixels];
uint16_t g_panel[kPixels];

// Copies the spans into the stand-in panel, as the device's pushes would.
int push(const RowSpan* spans, int count) {
  int rows = 0;
  for (int i = 0; i < count; ++i) {
    std::memcpy(g_panel + spans[i].y * kScreenW, g_frame + spans[i].y * kScreenW,
                sizeof(uint16_t) * spans[i].h * kScreenW);
    rows += spans[i].h;
  }
  return rows;
}

void test_bands_first_diff_is_whole_frame() {
  Framebuffer fb{g_frame, kScreenW, kScreenH};
  fb.fill_rect(0, 0, kScreenW, kScreenH, rgb(10, 20, 30));
  DirtyBands bands;
  RowSpan spans[DirtyBands::kBandCount];
  CHECK(bands.diff(fb, spans) == 1);
  CHECK(spans[0].y == 0 && spans[0].h == kScreenH);

  bands.invalidate();
  CHECK(bands.diff(fb, spans) == 1);
  CHECK(spans[0].h == kScreenH);
}

void test_bands_report_only_changes() {
  Framebuffer fb{g_frame, kScreenW, kScreenH};
  fb.fill_rect(0, 0, kScreenW, kScreenH, 0);
  DirtyBands bands;
  bands.mark_shown(fb);
  RowSpan spans[DirtyBands::kBandCount];

  // Unchanged: only the round-robin band (band 0 first).
  int n = bands.diff(fb, spans);
  CHECK(n == 1 && spans[0].y == 0 && spans[0].h == DirtyBands::kBandRows);

  // Rows 100..117 touch bands 12, 13 and 14: one merged span. The round-robin band is 1.
  fb.fill_rect(50, 100, 10, 18, 0xFFFF);
  n = bands.diff(fb, spans);
  CHECK(n == 2);
  CHECK(spans[0].y == 8 && spans[0].h == 8);
  CHECK(spans[1].y == 96 && spans[1].h == 24);

  // Pushed now: nothing but the next round-robin band.
  n = bands.diff(fb, spans);
  CHECK(n == 1 && spans[0].y == 16);
}

void test_bands_catch_top_bit_flips() {
  // Two pixels whose red top bit flips: a plain xor-multiply hash would cancel these out.
  Framebuffer fb{g_frame, kScreenW, kScreenH};
  fb.fill_rect(0, 0, kScreenW, kScreenH, 0);
  DirtyBands bands;
  bands.mark_shown(fb);
  RowSpan spans[DirtyBands::kBandCount];
  bands.diff(fb, spans);  // move the round-robin band off band 20

  fb.set(1, 160, 0x8000);
  fb.set(3, 161, 0x8000);
  const int n = bands.diff(fb, spans);
  bool found = false;
  for (int i = 0; i < n; ++i) found |= spans[i].y <= 160 && spans[i].y + spans[i].h > 161;
  CHECK(found);
}

// Plays with the bot (clearing lines first, then topping out twice to cover the curtain and
// the title), renders every tick, pushes only the dirty spans to a stand-in panel and checks
// the panel always matches the frame. Reports what that costs on the wire.
void test_bands_keep_panel_exact_through_games() {
  Framebuffer fb{g_frame, kScreenW, kScreenH};
  Game game(7);
  MysteryNextWindow next;
  OracleSpeech speech;
  tools::GreedyBot bot;
  DirtyBands bands;
  RowSpan spans[DirtyBands::kBandCount];

  render(game, next, speech, fb);
  std::memcpy(g_panel, g_frame, sizeof(g_frame));
  bands.mark_shown(fb);

  long long total_rows = 0;
  int frames = 0, max_rows = 0, over_budget = 0, mismatches = 0, games = 0;
  GameState prev = game.state();
  for (int i = 0; i < 30000 && games < 2; ++i) {
    bot.set_reckless(i >= 10000);
    game.tick(bot.input(game));
    next.tick();
    speech.tick(game);
    if (prev != GameState::GameOver && game.state() == GameState::GameOver) ++games;
    prev = game.state();

    render(game, next, speech, fb);
    const int rows = push(spans, bands.diff(fb, spans));
    if (std::memcmp(g_panel, g_frame, sizeof(g_frame)) != 0) ++mismatches;
    total_rows += rows;
    max_rows = std::max(max_rows, rows);
    // 37.5 MHz SPI, 16 bits a pixel: a 60 Hz frame has room for ~73 rows.
    if (rows * kScreenW * 16 / 37.5e6 > 1.0 / 60) ++over_budget;
    ++frames;
  }
  CHECK(games == 2);
  CHECK(mismatches == 0);

  const double avg_rows = static_cast<double>(total_rows) / frames;
  const double avg_ms = avg_rows * kScreenW * 16 / 37.5e6 * 1000;
  std::printf("dirty bands: %d frames, avg %.1f rows (%.1f KB, %.2f ms at 37.5 MHz), max %d rows,"
              " %.1f%% of frames over a 60 Hz push budget\n",
              frames, avg_rows, avg_rows * kScreenW * 2 / 1024, avg_ms, max_rows,
              100.0 * over_budget / frames);
  CHECK(avg_ms < 8.0);  // well under the 16.7 ms frame
}

void test_debouncer_hides_bounce() {
  ButtonDebouncer d;
  const uint8_t red = pad_bit(kPadRed);
  uint64_t t = 1000000;
  CHECK(d.update(0, t) == 0);
  CHECK(d.update(red, t += 1000) == red);  // a press counts at once
  CHECK(d.update(0, t += 2000) == red);    // bounce, ignored
  CHECK(d.update(red, t += 2000) == red);
  CHECK(d.update(0, t += 2000) == red);
  t += ButtonDebouncer::kLockoutUs;  // released for real
  CHECK(d.update(0, t) == 0);
  CHECK(d.update(red, t += 1000) == 0);  // released bounce, ignored
  CHECK(d.update(red, t += ButtonDebouncer::kLockoutUs) == red);
}

void test_stick_hysteresis_and_dominance() {
  StickInput s;
  CHECK(s.update(0.4f, 0) == 0);
  CHECK(s.update(0.6f, 0) == kRight);
  CHECK(s.update(0.35f, 0) == kRight);  // between release and press: still held
  CHECK(s.update(0.2f, 0) == 0);
  CHECK(s.update(-0.7f, 0) == kLeft);
  CHECK(s.update(0.7f, 0) == kRight);  // flicked straight across

  StickInput d;
  CHECK(d.update(-0.6f, 0.6f) == kLeft);          // diagonal: moves, doesn't drop
  CHECK(d.update(-0.2f, 0.8f) == kDown);          // mostly down
  CHECK(d.update(-0.6f, 0.6f) == (kLeft | kDown));  // once dropping, sideways may join
  CHECK(d.update(0, 0.2f) == 0);
  CHECK(d.update(0, -0.6f) == kUp);
}

void test_pad_mapping() {
  PadInput p;
  p.arm(0);
  PadFrame f = p.update(pad_bit(kPadRed), 0, 0, GameState::Playing);
  CHECK(f.held == kRotateCW && !f.exit);
  f = p.update(pad_bit(kPadYellow), 0, 0, GameState::Playing);
  CHECK(f.held == kRotateCCW);
  f = p.update(pad_bit(kPadGreen), 0, 0, GameState::Playing);
  CHECK(f.held == kRotateCCW);
  f = p.update(pad_bit(kPadBlue), 0, 0, GameState::Playing);
  CHECK(f.held == kHardDrop);
  f = p.update(pad_bit(kPadStickClick), 0, 0, GameState::Playing);
  CHECK(f.held == kHardDrop);
  f = p.update(pad_bit(kPadWhite), 0, 0, GameState::Playing);
  CHECK(f.held == kStart);
  f = p.update(0, 0.9f, 0, GameState::Playing);
  CHECK(f.held == kRight);

  // On the title the diamond's top and bottom pick the mode, like a menu.
  f = p.update(pad_bit(kPadBlue), 0, 0, GameState::Title);
  CHECK(f.held & kUp);
  f = p.update(pad_bit(kPadYellow), 0, 0, GameState::Title);
  CHECK(f.held & kDown);
}

void test_black_pauses_then_exits() {
  PadInput p;
  p.arm(0);
  const uint8_t black = pad_bit(kPadBlack);
  PadFrame f = p.update(black, 0, 0, GameState::Playing);
  CHECK(f.held == kPause && !f.exit);
  f = p.update(black, 0, 0, GameState::Paused);  // still held after pausing: no exit
  CHECK(!f.exit);
  f = p.update(0, 0, 0, GameState::Paused);
  CHECK(!f.exit);
  f = p.update(black, 0, 0, GameState::Paused);
  CHECK(f.exit);

  PadInput t;
  t.arm(0);
  CHECK(t.update(black, 0, 0, GameState::Title).exit);
  PadInput o;
  o.arm(0);
  CHECK(o.update(black, 0, 0, GameState::GameOver).exit);
}

void test_launch_press_is_ignored() {
  // White is still down from the console's menu: no start until released and pressed again.
  PadInput p;
  const uint8_t white = pad_bit(kPadWhite);
  p.arm(white);
  CHECK(p.update(white, 0, 0, GameState::Title).held == 0);
  CHECK(p.update(0, 0, 0, GameState::Title).held == 0);
  CHECK(p.update(white, 0, 0, GameState::Title).held == kStart);

  PadInput b;
  b.arm(pad_bit(kPadBlack));
  CHECK(!b.update(pad_bit(kPadBlack), 0, 0, GameState::Title).exit);
}

// The pad drives a whole game: start from the title, play, game over, back to the title.
void test_pad_drives_game() {
  Game g(3);
  PadInput p;
  p.arm(0);
  auto press = [&](uint8_t buttons) {
    g.tick(p.update(buttons, 0, 0, g.state()).held);
    g.tick(p.update(0, 0, 0, g.state()).held);
  };
  press(pad_bit(kPadWhite));
  CHECK(g.state() == GameState::Playing);
  press(pad_bit(kPadBlack));
  CHECK(g.state() == GameState::Paused);
  press(pad_bit(kPadWhite));
  CHECK(g.state() == GameState::Playing);
  for (int i = 0; i < 20000 && g.state() == GameState::Playing; ++i) press(pad_bit(kPadBlue));
  CHECK(g.state() == GameState::GameOver);
  for (int i = 0; i < 2000 && g.state() == GameState::GameOver; ++i) press(pad_bit(kPadWhite));
  CHECK(g.state() == GameState::Title);
}

SavedRecords g_written;
int g_writes = 0;
void record_write(const SavedRecords& blob) {
  g_written = blob;
  ++g_writes;
}

void test_blob_storage_round_trip() {
  static_assert(sizeof(SavedRecords) == kModeCount * 4 * sizeof(uint32_t), "no padding");
  BlobStorage storage(record_write);
  {
    Game g(11, &storage);
    tools::GreedyBot bot;
    bot.set_reckless(true);
    for (int i = 0; i < 5000 && g.state() != GameState::GameOver; ++i) g.tick(bot.input(g));
    CHECK(g.state() == GameState::GameOver);
    CHECK(g_writes == 1);
    CHECK(g_written.modes[0].score == g.score() && g.score() > 0);
  }

  BlobStorage reloaded(nullptr);
  reloaded.load(g_written);
  Game again(12, &reloaded);
  CHECK(again.records().score == g_written.modes[0].score);
  CHECK(reloaded.load_records(kModeCount).score == 0);  // out of range: nothing

  reloaded.clear();
  Game fresh(13, &reloaded);
  CHECK(fresh.records().score == 0);
}

// --- Miyoo Mini -------------------------------------------------------------------------

using miyoo::MiyooInput;

uint16_t miyoo_held(int code, GameState state = GameState::Playing) {
  MiyooInput in;
  in.key_event(code, miyoo::kPress);
  return in.frame(state).held;
}

void test_miyoo_mapping() {
  CHECK(miyoo_held(miyoo::kKeyLeft) == kLeft);
  CHECK(miyoo_held(miyoo::kKeyRight) == kRight);
  CHECK(miyoo_held(miyoo::kKeyDown) == kDown);
  CHECK(miyoo_held(miyoo::kKeyUp) == kHardDrop);
  CHECK(miyoo_held(miyoo::kKeyUp, GameState::Title) == kUp);
  CHECK(miyoo_held(miyoo::kKeySpace) == kRotateCW);        // A
  CHECK(miyoo_held(miyoo::kKeyLeftCtrl) == kRotateCCW);    // B
  CHECK(miyoo_held(miyoo::kKeyLeftAlt) == kRotateCCW);     // Y
  CHECK(miyoo_held(miyoo::kKeyLeftShift) == kHardDrop);    // X
  CHECK(miyoo_held(miyoo::kKeyEnter) == kStart);
  CHECK(miyoo_held(miyoo::kKeyRightCtrl) == kPause);       // SELECT
  CHECK(miyoo_held(miyoo::kKeyE) == 0);                    // L1: unused

  MiyooInput in;
  in.key_event(miyoo::kKeyLeft, miyoo::kPress);
  in.key_event(miyoo::kKeySpace, miyoo::kPress);
  CHECK(in.frame(GameState::Playing).held == (kLeft | kRotateCW));
  in.key_event(miyoo::kKeyLeft, miyoo::kRepeat);  // the kernel's auto-repeat changes nothing
  in.key_event(miyoo::kKeySpace, miyoo::kRelease);
  CHECK(in.frame(GameState::Playing).held == kLeft);
  in.key_event(miyoo::kKeyLeft, miyoo::kRelease);
  CHECK(in.frame(GameState::Playing).held == 0);
}

void test_miyoo_up_keeps_its_role() {
  // Up held from the title into the game picks modes, it doesn't drop the first piece.
  MiyooInput in;
  in.key_event(miyoo::kKeyUp, miyoo::kPress);
  CHECK(in.frame(GameState::Title).held == kUp);
  CHECK(in.frame(GameState::Playing).held == kUp);
  in.key_event(miyoo::kKeyUp, miyoo::kRelease);
  CHECK(in.frame(GameState::Playing).held == 0);
  in.key_event(miyoo::kKeyUp, miyoo::kPress);
  CHECK(in.frame(GameState::Playing).held == kHardDrop);
  CHECK(in.frame(GameState::GameOver).held == kHardDrop);  // still the same press
}

void test_miyoo_quick_tap_counts_once() {
  MiyooInput in;
  in.key_event(miyoo::kKeySpace, miyoo::kPress);
  in.key_event(miyoo::kKeySpace, miyoo::kRelease);
  CHECK(in.frame(GameState::Playing).held == kRotateCW);
  CHECK(in.frame(GameState::Playing).held == 0);
}

void test_miyoo_menu_tap_exits_combo_does_not() {
  MiyooInput tap;
  tap.key_event(miyoo::kKeyEsc, miyoo::kPress);
  CHECK(!tap.frame(GameState::Playing).exit);  // exits on release, not press
  tap.key_event(miyoo::kKeyEsc, miyoo::kRepeat);
  tap.key_event(miyoo::kKeyEsc, miyoo::kRelease);
  CHECK(tap.frame(GameState::Playing).exit);
  CHECK(!tap.frame(GameState::Playing).exit);  // reported once

  constexpr int kVolumeUp = 115;  // MENU + volume: Onion's brightness
  MiyooInput combo;
  combo.key_event(miyoo::kKeyEsc, miyoo::kPress);
  combo.key_event(kVolumeUp, miyoo::kPress);
  combo.key_event(kVolumeUp, miyoo::kRelease);
  combo.key_event(miyoo::kKeyEsc, miyoo::kRelease);
  CHECK(!combo.frame(GameState::Playing).exit);

  MiyooInput stray;  // a release whose press came before the app started
  stray.key_event(miyoo::kKeyEsc, miyoo::kRelease);
  stray.key_event(miyoo::kKeyEnter, miyoo::kRelease);
  const miyoo::InputFrame f = stray.frame(GameState::Title);
  CHECK(!f.exit && f.held == 0);
}

void test_miyoo_r1_toggles_sound() {
  MiyooInput in;
  in.key_event(miyoo::kKeyT, miyoo::kPress);
  miyoo::InputFrame f = in.frame(GameState::Playing);
  CHECK(f.toggle_sound && f.held == 0);
  in.key_event(miyoo::kKeyT, miyoo::kRepeat);  // holding it toggles once
  CHECK(!in.frame(GameState::Playing).toggle_sound);
  in.key_event(miyoo::kKeyT, miyoo::kRelease);
  CHECK(!in.frame(GameState::Playing).toggle_sound);

  MiyooInput cpu;  // SELECT+START+R1 is Onion's CPU clock key
  cpu.key_event(miyoo::kKeyRightCtrl, miyoo::kPress);
  cpu.key_event(miyoo::kKeyEnter, miyoo::kPress);
  cpu.key_event(miyoo::kKeyT, miyoo::kPress);
  CHECK(!cpu.frame(GameState::Playing).toggle_sound);

  MiyooInput menu;  // a MENU combo, not a toggle, and not an exit either
  menu.key_event(miyoo::kKeyEsc, miyoo::kPress);
  menu.key_event(miyoo::kKeyT, miyoo::kPress);
  menu.key_event(miyoo::kKeyEsc, miyoo::kRelease);
  f = menu.frame(GameState::Playing);
  CHECK(!f.toggle_sound && !f.exit);
}

// The input drives a whole game: start, pause, play to game over, back to the title.
void test_miyoo_drives_game() {
  Game g(5);
  MiyooInput in;
  auto press = [&](int code) {
    in.key_event(code, miyoo::kPress);
    g.tick(in.frame(g.state()).held);
    in.key_event(code, miyoo::kRelease);
    g.tick(in.frame(g.state()).held);
  };
  press(miyoo::kKeyDown);  // title: next mode
  CHECK(g.mode() == GameMode::Rush);
  press(miyoo::kKeyUp);
  CHECK(g.mode() == GameMode::Mellow);
  press(miyoo::kKeyEnter);
  CHECK(g.state() == GameState::Playing);
  press(miyoo::kKeyRightCtrl);
  CHECK(g.state() == GameState::Paused);
  press(miyoo::kKeyEnter);
  CHECK(g.state() == GameState::Playing);
  for (int i = 0; i < 20000 && g.state() == GameState::Playing; ++i) press(miyoo::kKeyUp);
  CHECK(g.state() == GameState::GameOver);
  for (int i = 0; i < 2000 && g.state() == GameState::GameOver; ++i) press(miyoo::kKeyEnter);
  CHECK(g.state() == GameState::Title);
}

// The pause menu and help on the Miyoo's buttons. An Up held through the pause menu stays a
// menu Up after resuming: it doesn't hard-drop the piece.
void test_miyoo_pause_menu_and_help() {
  Game g(1);
  MiyooInput in;
  auto press = [&](int code) {
    in.key_event(code, miyoo::kPress);
    g.tick(in.frame(g.state()).held);
    in.key_event(code, miyoo::kRelease);
    g.tick(in.frame(g.state()).held);
  };
  press(miyoo::kKeyEnter);
  CHECK(g.state() == GameState::Playing);
  press(miyoo::kKeyRightCtrl);  // SELECT
  press(miyoo::kKeyDown);
  press(miyoo::kKeySpace);  // A
  CHECK(g.help_open());
  press(miyoo::kKeyRight);
  CHECK(g.help_page() == HelpPage::Modes);
  press(miyoo::kKeyLeftCtrl);  // B
  CHECK(!g.help_open());
  CHECK(g.state() == GameState::Paused);

  in.key_event(miyoo::kKeyUp, miyoo::kPress);  // held from here on
  g.tick(in.frame(g.state()).held);
  CHECK(g.pause_item() == PauseItem::Resume);  // Help -> Resume
  press(miyoo::kKeyRightCtrl);
  CHECK(g.state() == GameState::Playing);
  const int y = g.piece().y;
  for (int i = 0; i < 5; ++i) g.tick(in.frame(g.state()).held);
  CHECK(g.has_piece());
  CHECK(g.piece().y <= y + 1);  // gravity at most, no hard drop
  in.key_event(miyoo::kKeyUp, miyoo::kRelease);
  g.tick(in.frame(g.state()).held);

  press(miyoo::kKeyEnter);  // START pauses
  press(miyoo::kKeyUp);     // -> QUIT
  press(miyoo::kKeyEnter);
  CHECK(g.state() == GameState::Title);
}

// Every character on the Miyoo's CONTROLS page is in the font, and the rows fit their columns.
void test_miyoo_help_controls() {
  RenderOptions options;
  miyoo::set_help_controls(options);
  CHECK(options.control_count > 0);
  CHECK(options.control_count <= RenderOptions::kMaxControlRows);
  CHECK(options.help_hint != nullptr);

  static uint16_t a[8 * 8], b[8 * 8];
  Framebuffer fa{a, 8, 8}, fb{b, 8, 8};
  auto in_font = [&](char c) {
    if (c == ' ' || c == '?') return true;
    std::fill(a, a + 64, 0);
    std::fill(b, b + 64, 0);
    const char s[2] = {c, '\0'};
    draw_text(fa, 0, 0, s, 1);
    draw_text(fb, 0, 0, "?", 1);
    return !std::equal(a, a + 64, b);  // missing glyphs are drawn as '?'
  };
  auto all_in_font = [&](const char* s) {
    for (; *s; ++s)
      if (!in_font(*s)) return false;
    return true;
  };
  for (int i = 0; i < options.control_count; ++i) {
    CHECK(std::strlen(options.controls[i].buttons) <= 16);
    CHECK(std::strlen(options.controls[i].action) <= 28);
    CHECK(all_in_font(options.controls[i].buttons));
    CHECK(all_in_font(options.controls[i].action));
  }
  CHECK(text_width(options.help_hint) <= 276);
  CHECK(all_in_font(options.help_hint));
}

void test_miyoo_placement() {
  miyoo::Placement p = miyoo::place(750, 560);  // v4
  CHECK(p.scale == 2 && p.x == 55 && p.y == 40 && p.w == 640 && p.h == 480);
  p = miyoo::place(640, 480);  // v2, v3, Plus
  CHECK(p.scale == 2 && p.x == 0 && p.y == 0);
  p = miyoo::place(320, 240);
  CHECK(p.scale == 1 && p.x == 0 && p.y == 0);
  p = miyoo::place(1280, 720);
  CHECK(p.scale == 3 && p.x == 160 && p.y == 0);
}

void test_miyoo_pack() {
  miyoo::PixelFormat argb;  // the default: 32-bit ARGB, opaque
  CHECK(miyoo::pack(rgb(255, 255, 255), argb) == 0xFFFFFFFFu);
  CHECK(miyoo::pack(rgb(255, 0, 0), argb) == 0xFFFF0000u);
  CHECK(miyoo::pack(rgb(0, 255, 0), argb) == 0xFF00FF00u);
  CHECK(miyoo::pack(rgb(0, 0, 255), argb) == 0xFF0000FFu);
  CHECK(miyoo::pack(0, argb) == 0xFF000000u);

  miyoo::PixelFormat bgr = argb;  // channels swapped, no alpha
  bgr.r_off = 0;
  bgr.b_off = 16;
  bgr.a_len = 0;
  CHECK(miyoo::pack(rgb(255, 0, 0), bgr) == 0x000000FFu);

  miyoo::PixelFormat r565{2, 11, 5, 5, 6, 0, 5, 0, 0};
  const uint16_t c = rgb(200, 100, 50);
  CHECK(miyoo::pack(c, r565) == c);
}

// Draws a frame with marked corners into a 750x560 screen whose rows are padded to 752
// pixels, the right way up and turned around.
void test_miyoo_draw_frame() {
  constexpr int kW = 750, kH = 560, kStridePx = 752;
  constexpr uint32_t kUntouched = 0x12345678u;
  std::vector<uint32_t> mem(kStridePx * kH, kUntouched);
  miyoo::ScreenPage page{reinterpret_cast<uint8_t*>(mem.data()), kStridePx * 4, kW, kH,
                         miyoo::PixelFormat{}, false};

  Framebuffer fb{g_frame, kScreenW, kScreenH};
  fb.fill_rect(0, 0, kScreenW, kScreenH, rgb(0, 0, 0));
  fb.set(0, 0, rgb(255, 0, 0));
  fb.set(kScreenW - 1, kScreenH - 1, rgb(0, 0, 255));
  const uint32_t red = 0xFFFF0000u, blue = 0xFF0000FFu, black = 0xFF000000u;
  auto at = [&](int x, int y) { return mem[y * kStridePx + x]; };

  miyoo::draw_frame(fb, page);
  CHECK(at(55, 40) == red && at(56, 41) == red && at(57, 40) == black);
  CHECK(at(55 + 639, 40 + 479) == blue && at(55 + 638, 40 + 478) == blue);
  CHECK(at(54, 40) == kUntouched && at(55, 39) == kUntouched);  // the bars aren't drawn
  CHECK(at(55 + 640, 40) == kUntouched && at(55, 40 + 480) == kUntouched);
  CHECK(at(kW, 100) == kUntouched);  // nor the row padding

  std::fill(mem.begin(), mem.end(), kUntouched);
  page.rotate180 = true;
  miyoo::draw_frame(fb, page);
  CHECK(at(kW - 1 - 55, kH - 1 - 40) == red && at(kW - 1 - 56, kH - 1 - 41) == red);
  CHECK(at(kW - 1 - 694, kH - 1 - 519) == blue);
  CHECK(at(kW - 1 - 54, kH - 1 - 40) == kUntouched);
  CHECK(at(kW, 100) == kUntouched);

  miyoo::clear_page(page);
  CHECK(at(0, 0) == black && at(kW - 1, kH - 1) == black && at(kW, 0) == kUntouched);
}

void test_file_storage_round_trip() {
  const char* path = "zentris_test_records.txt";
  std::remove(path);
  {
    FileStorage fresh(path);
    CHECK(fresh.load_records(0).score == 0);
    fresh.save_records(1, Records{1200, 30, 3, 17});
    fresh.save_records(2, Records{5, 6, 7, 8});
  }
  FileStorage again(path);
  const Records r = again.load_records(1);
  CHECK(r.score == 1200 && r.lines == 30 && r.level == 3 && r.streak == 17);
  CHECK(again.load_records(2).streak == 8 && again.load_records(0).score == 0);
  CHECK(again.load_records(kModeCount).score == 0);

  // An old file with only a score per line still loads.
  if (std::FILE* f = std::fopen(path, "w")) {
    std::fputs("900\n", f);
    std::fclose(f);
  }
  FileStorage old(path);
  CHECK(old.load_records(0).score == 900 && old.load_records(0).lines == 0);
  std::remove(path);
}

constexpr uint64_t kMs = 1000000;

// Writes like a non-blocking /dev/dsp would: at most `limit` bytes.
int pump_write(miyoo::AudioPump& p, std::vector<uint8_t>& device, int limit, uint64_t now) {
  const int n = std::min(limit, p.pending_bytes());
  device.insert(device.end(), p.pending(), p.pending() + n);
  p.consumed(n, now);
  return n;
}

void test_audio_pump_tops_up_to_target() {
  miyoo::AudioPump p(48000, 2, 60);
  CHECK(p.frame_bytes() == 4 && p.target_frames() == 2880);
  miyoo::DspSpace space{65536, 65536};  // empty device
  CHECK(p.frames_wanted(&space, 0) == 2880);

  space.free_bytes = 65536 - 2000 * 4;  // 2000 frames still queued
  CHECK(p.frames_wanted(&space, 0) == 880);

  space.free_bytes = 65536 - 4000 * 4;  // more than the target: nothing
  CHECK(p.frames_wanted(&space, 0) == 0);

  space = {100 * 4, 1000 * 4};  // a device buffer smaller than the target: only what fits
  CHECK(p.frames_wanted(&space, 0) == 100);
}

void test_audio_pump_keeps_short_writes() {
  miyoo::AudioPump p(48000, 2, 60);
  std::vector<int16_t> mono(1000);
  for (int i = 0; i < 1000; ++i) mono[i] = static_cast<int16_t>(i * 7 - 3000);
  p.push(mono.data(), 1000);
  CHECK(p.pending_bytes() == 4000);

  std::vector<uint8_t> device;
  pump_write(p, device, 1501, 0);  // a short write, mid-frame
  CHECK(p.pending_bytes() == 2499);

  // What's pending counts as queued: an empty device wants only the rest.
  const miyoo::DspSpace space{65536 - 1501, 65536};
  const int want = p.frames_wanted(&space, 0);
  CHECK(want == 2880 - 375 - 624);  // 1501 bytes in the device, 2499 pending (624 whole frames)

  std::vector<int16_t> more(want, 5);
  p.push(more.data(), want);
  pump_write(p, device, 1 << 20, 0);
  CHECK(p.pending_bytes() == 0);

  // Every sample arrived in order, on both channels.
  CHECK(device.size() == static_cast<size_t>((1000 + want) * 4));
  bool ok = true;
  for (int i = 0; i < 1000 + want; ++i) {
    int16_t l, r;
    std::memcpy(&l, &device[i * 4], 2);
    std::memcpy(&r, &device[i * 4 + 2], 2);
    const int16_t expect = i < 1000 ? mono[i] : 5;
    ok = ok && l == expect && r == expect;
  }
  CHECK(ok);
}

void test_audio_pump_paces_by_clock() {
  miyoo::AudioPump p(48000, 1, 60);  // and mono
  CHECK(p.frame_bytes() == 2);
  std::vector<int16_t> mono(miyoo::AudioPump::kMaxFrames);
  std::vector<uint8_t> device;

  int n = p.frames_wanted(nullptr, 0);
  CHECK(n == 2880);
  p.push(mono.data(), n);
  pump_write(p, device, 1 << 20, 0);
  CHECK(p.frames_wanted(nullptr, 0) == 0);
  CHECK(p.frames_wanted(nullptr, 20 * kMs) == 960);  // 20 ms played

  // A long stall (or the device slept): back to one target's worth, not a flood.
  CHECK(p.frames_wanted(nullptr, 5000 * kMs) == 2880);

  // A device that takes less than offered: the rest waits, nothing more is rendered.
  n = p.frames_wanted(nullptr, 5000 * kMs);
  p.push(mono.data(), n);
  pump_write(p, device, 1000, 5000 * kMs);
  CHECK(p.pending_bytes() == 2 * 2880 - 1000);
  CHECK(p.frames_wanted(nullptr, 5000 * kMs) == 0);
}

}  // namespace

int main() {
  test_bands_first_diff_is_whole_frame();
  test_bands_report_only_changes();
  test_bands_catch_top_bit_flips();
  test_bands_keep_panel_exact_through_games();
  test_debouncer_hides_bounce();
  test_stick_hysteresis_and_dominance();
  test_pad_mapping();
  test_black_pauses_then_exits();
  test_launch_press_is_ignored();
  test_pad_drives_game();
  test_blob_storage_round_trip();
  test_miyoo_mapping();
  test_miyoo_up_keeps_its_role();
  test_miyoo_quick_tap_counts_once();
  test_miyoo_menu_tap_exits_combo_does_not();
  test_miyoo_r1_toggles_sound();
  test_miyoo_drives_game();
  test_miyoo_pause_menu_and_help();
  test_miyoo_help_controls();
  test_miyoo_placement();
  test_miyoo_pack();
  test_miyoo_draw_frame();
  test_file_storage_round_trip();
  test_audio_pump_tops_up_to_target();
  test_audio_pump_keeps_short_writes();
  test_audio_pump_paces_by_clock();
  if (g_failures == 0) std::printf("all tests passed\n");
  return g_failures == 0 ? 0 : 1;
}
