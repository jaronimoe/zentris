// Note names and pitches for the chip synthesizer.
#pragma once

namespace chip {

// "C4" = 60, "A4" = 69, "Bb3" = 58, "F#5" = 78 (MIDI numbers). Returns -1 if `text` doesn't
// start with a note; otherwise stores the number of characters read in `consumed` (if given).
int parse_note(const char* text, int* consumed = nullptr);

// Frequency of a (possibly fractional) MIDI note, A4 = 440 Hz.
float note_hz(float note);

}  // namespace chip
