// Everything the oracle says. Edit freely: uppercase letters, digits and . , ! ? : ' - /
// Each line must wrap into 3 lines of at most 10 characters (the tests check this).

#include "core/oracle_speech.h"

namespace zentris {
namespace {

constexpr const char* kStartLines[] = {
    "BREATHE IN.",
    "THE STACK AWAITS.",
    "I WILL PROVIDE.",
    "TRUST THE PIECES.",
};

constexpr const char* kAsForeseenLines[] = {
    "AS FORESEEN.",
    "JUST AS I PLANNED.",
    "YOU SEE IT TOO.",
    "OBVIOUSLY.",
    "MMHM.",
    "WE ARE ONE.",
};

constexpr const char* kBoldLines[] = {
    "BOLD.",
    "NOT MY PLAN. BETTER.",
    "YOU DEFY FATE.",
    "HM. CURIOUS.",
};

constexpr const char* kStreakBrokenLines[] = {
    "THAT HOLE WAS NOT IN THE PLAN.",
    "A HOLE. HOW HUMAN.",
    "EVEN I DID NOT SEE THAT.",
    "BREATHE OUT.",
};

constexpr const char* kLevelUpLines[] = {
    "FASTER NOW.",
    "THE RIVER QUICKENS.",
    "DEEPER.",
    "LEVEL UP. I KNEW IT.",
};

constexpr const char* kFourLineClearLines[] = {
    "I SAW THIS COMING.",
    "FOUR. AS THE STARS SAID.",
    "BEAUTIFUL.",
    "IT IS WRITTEN.",
};

constexpr const char* kGameOverLines[] = {
    "AS ALWAYS, IT ENDS.",
    "AGAIN, THEN?",
    "THE STACK RETURNS TO DUST.",
    "REST NOW.",
};

// NO MERCY: the oracle deals the worst piece it can, and enjoys it.
constexpr const char* kSpiteStartLines[] = {
    "NO MERCY.",
    "YOU WILL NOT LIKE THIS.",
    "I KNOW WHAT YOU NEED. NO.",
    "LET US BEGIN, MORTAL.",
};

constexpr const char* kSpiteAsForeseenLines[] = {
    "FINE. TAKE IT.",
    "YOU FOUND THE ONLY WAY.",
    "LUCKY.",
    "HMPF.",
};

constexpr const char* kSpiteBoldLines[] = {
    "WHAT?!",
    "HOW? HOW?!",
    "THAT WAS NOT ALLOWED.",
    "I DID NOT SEE THAT.",
};

constexpr const char* kSpiteStreakBrokenLines[] = {
    "A HOLE. GOOD.",
    "THERE IT IS.",
    "DIG DEEPER.",
    "AS I PLANNED.",
};

constexpr const char* kSpiteFourLineClearLines[] = {
    "FOUR?! WHO LET THAT HAPPEN?",
    "I WILL NOT FORGET THIS.",
    "A FLUKE.",
};

constexpr const char* kSpiteGameOverLines[] = {
    "AS I INTENDED.",
    "THE STACK WINS. I WIN.",
    "AGAIN? I INSIST.",
    "MERCY? NO.",
    "EVIL? YES.",
};

template <int N>
constexpr LineSet set_of(const char* const (&lines)[N]) {
  return {lines, N};
}

}  // namespace

LineSet oracle_lines(GameEvent event, GameMode mode) {
  if (mode == GameMode::NoMercy) {
    switch (event) {
      case GameEvent::Start: return set_of(kSpiteStartLines);
      case GameEvent::AsForeseen: return set_of(kSpiteAsForeseenLines);
      case GameEvent::Bold: return set_of(kSpiteBoldLines);
      case GameEvent::StreakBroken: return set_of(kSpiteStreakBrokenLines);
      case GameEvent::FourLines: return set_of(kSpiteFourLineClearLines);
      case GameEvent::GameOver: return set_of(kSpiteGameOverLines);
      default: break;  // level ups sound the same
    }
  }
  switch (event) {
    case GameEvent::Start: return set_of(kStartLines);
    case GameEvent::AsForeseen: return set_of(kAsForeseenLines);
    case GameEvent::Bold: return set_of(kBoldLines);
    case GameEvent::StreakBroken: return set_of(kStreakBrokenLines);
    case GameEvent::LevelUp: return set_of(kLevelUpLines);
    case GameEvent::FourLines: return set_of(kFourLineClearLines);
    case GameEvent::GameOver: return set_of(kGameOverLines);
    case GameEvent::None: break;
  }
  return {nullptr, 0};
}

}  // namespace zentris
