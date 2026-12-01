#pragma once

#include <cstdint>

#include "core/game.h"
#include "core/render.h"

namespace zentris::miyoo {

// The Linux key codes the Miyoo Mini's buttons send on /dev/input/event0 (from Onion's
// keymap_hw.h). Numbers, not <linux/input.h> names, so the mapping builds and is tested on
// the host too.
enum KeyCode : uint16_t {
  kKeyEsc = 1,          // MENU
  kKeyBackspace = 14,   // R2
  kKeyTab = 15,         // L2
  kKeyE = 18,           // L1
  kKeyT = 20,           // R1
  kKeyEnter = 28,       // START
  kKeyLeftCtrl = 29,    // B
  kKeyLeftShift = 42,   // X
  kKeyLeftAlt = 56,     // Y
  kKeySpace = 57,       // A
  kKeyRightCtrl = 97,   // SELECT
  kKeyUp = 103,
  kKeyLeft = 105,
  kKeyRight = 106,
  kKeyDown = 108,
};

// Value of an EV_KEY event.
enum KeyValue : int { kRelease = 0, kPress = 1, kRepeat = 2 };

struct InputFrame {
  uint16_t held = 0;  // Actions to hold for the game's next ticks
  bool exit = false;  // leave the game, back to Onion
  bool toggle_sound = false;  // R1 was pressed: sound on/off
};

// Zentris's controls on the Miyoo Mini:
//   D-pad left/right  move (the game auto-repeats)
//   D-pad down        soft drop; on the title, next mode
//   D-pad up          hard drop while playing; on the title, previous mode
//   A                 rotate clockwise
//   B, Y              rotate counter-clockwise
//   X                 hard drop
//   START             start / pause; in menus, choose (A too)
//   SELECT            pause, and resume from the pause menu
//   R1                sound on/off (not while SELECT+START are held: SELECT+START+R1 is
//                     Onion's CPU clock key)
//   MENU              tapped on its own: exit. Held with other keys it stays Onion's
//                     (MENU + volume sets the brightness, MENU + power takes a screenshot),
//                     so those combos never quit the game.
// Fills in the help screen's CONTROLS page with the list above.
void set_help_controls(RenderOptions& options);

class MiyooInput {
 public:
  // Feed every EV_KEY event, in order.
  void key_event(int code, int value);

  // Call once per pass, after the pass's events, with the game's state as of now.
  // Up's role is fixed when it is pressed: an Up still held from the title or the pause
  // screen doesn't hard-drop the first piece.
  InputFrame frame(GameState state);

 private:
  uint16_t down_ = 0;       // buttons held now (bits in miyoo_input.cpp)
  uint16_t tapped_ = 0;     // pressed since the previous frame()
  uint16_t prev_down_ = 0;  // as frame() last saw them
  bool up_drops_ = false;   // the held Up was pressed while playing
  bool menu_down_ = false;
  bool menu_alone_ = false;  // no other key went down while MENU was held
  bool exit_ = false;
  bool toggle_sound_ = false;
};

}  // namespace zentris::miyoo
