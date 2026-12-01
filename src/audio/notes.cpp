#include "audio/notes.h"

#include <cmath>

namespace chip {

int parse_note(const char* text, int* consumed) {
  static const int kPitchClass[7] = {9, 11, 0, 2, 4, 5, 7};  // A B C D E F G
  int i = 0;
  if (text[i] < 'A' || text[i] > 'G') return -1;
  int pc = kPitchClass[text[i] - 'A'];
  ++i;
  if (text[i] == '#') {
    ++pc;
    ++i;
  } else if (text[i] == 'b') {
    --pc;
    ++i;
  }
  if (text[i] < '0' || text[i] > '9') return -1;
  const int octave = text[i] - '0';
  ++i;
  if (consumed) *consumed = i;
  return (octave + 1) * 12 + pc;
}

float note_hz(float note) { return 440.0f * std::exp2((note - 69.0f) / 12.0f); }

}  // namespace chip
