#include "platform/miyoo/miyoo_input.h"

namespace zentris::miyoo {

namespace {

// The buttons the game uses, as bits of MiyooInput's masks.
enum Button : uint8_t { kBtnUp, kBtnDown, kBtnLeft, kBtnRight, kBtnA, kBtnB, kBtnX, kBtnY,
                        kBtnStart, kBtnSelect, kButtonCount };
static_assert(kButtonCount <= 16, "buttons must fit a uint16_t mask");

// Button for a key code, or -1 for keys the game doesn't use.
int button_for(int code) {
  switch (code) {
    case kKeyUp: return kBtnUp;
    case kKeyDown: return kBtnDown;
    case kKeyLeft: return kBtnLeft;
    case kKeyRight: return kBtnRight;
    case kKeySpace: return kBtnA;
    case kKeyLeftCtrl: return kBtnB;
    case kKeyLeftShift: return kBtnX;
    case kKeyLeftAlt: return kBtnY;
    case kKeyEnter: return kBtnStart;
    case kKeyRightCtrl: return kBtnSelect;
    default: return -1;
  }
}

constexpr uint16_t bit(int b) { return static_cast<uint16_t>(1u << b); }

constexpr ControlHelp kControls[] = {
    {"D-PAD LEFT/RIGHT", "MOVE"},
    {"D-PAD DOWN", "SOFT DROP"},
    {"X, D-PAD UP", "HARD DROP"},
    {"A", "ROTATE CLOCKWISE"},
    {"B, Y", "ROTATE COUNTER-CLOCKWISE"},
    {"START", "START, PAUSE"},
    {"SELECT", "PAUSE, RESUME"},
    {"R1", "SOUND ON/OFF"},
    {"MENU", "BACK TO ONION"},
    {"IN MENUS", "D-PAD, THEN START OR A"},
};

}  // namespace

void set_help_controls(RenderOptions& options) {
  options.controls = kControls;
  options.control_count = static_cast<int>(sizeof(kControls) / sizeof(kControls[0]));
  options.help_hint = "LEFT/RIGHT: PAGE    START OR B: BACK";
}

void MiyooInput::key_event(int code, int value) {
  if (value == kRepeat) return;  // the game does its own auto-repeat
  const bool pressed = value == kPress;

  if (code == kKeyEsc) {
    if (pressed) {
      menu_down_ = true;
      menu_alone_ = true;
    } else if (menu_down_) {
      menu_down_ = false;
      if (menu_alone_) exit_ = true;
    }
    return;
  }
  if (pressed && menu_down_) menu_alone_ = false;  // a MENU combo (any key, even volume)

  if (code == kKeyT) {
    const uint16_t onion_combo = bit(kBtnSelect) | bit(kBtnStart);
    if (pressed && !menu_down_ && (down_ & onion_combo) != onion_combo) toggle_sound_ = true;
    return;
  }

  const int b = button_for(code);
  if (b < 0) return;
  if (pressed) {
    down_ |= bit(b);
    tapped_ |= bit(b);
  } else {
    down_ &= static_cast<uint16_t>(~bit(b));
  }
}

InputFrame MiyooInput::frame(GameState state) {
  // A press released again before this pass still counts for one pass.
  const uint16_t down = down_ | tapped_;
  tapped_ = 0;
  const uint16_t newly = down & ~prev_down_;
  prev_down_ = down;
  if (newly & bit(kBtnUp)) up_drops_ = state == GameState::Playing;

  InputFrame f;
  if (down & bit(kBtnLeft)) f.held |= kLeft;
  if (down & bit(kBtnRight)) f.held |= kRight;
  if (down & bit(kBtnDown)) f.held |= kDown;
  if (down & bit(kBtnUp)) f.held |= up_drops_ ? kHardDrop : kUp;
  if (down & bit(kBtnA)) f.held |= kRotateCW;
  if (down & (bit(kBtnB) | bit(kBtnY))) f.held |= kRotateCCW;
  if (down & bit(kBtnX)) f.held |= kHardDrop;
  if (down & bit(kBtnStart)) f.held |= kStart;
  if (down & bit(kBtnSelect)) f.held |= kPause;

  f.exit = exit_;
  exit_ = false;
  f.toggle_sound = toggle_sound_;
  toggle_sound_ = false;
  return f;
}

}  // namespace zentris::miyoo
