#pragma once

#include <climits>
#include <cstdint>

#include "core/board.h"
#include "core/pieces.h"

namespace zentris {

// Where a piece ends up when dropped straight down, and how good that is.
struct Placement {
  int rot = 0, x = 0, y = 0;
  int lines = 0;
  int new_holes = 0;    // empty cells newly covered (after any cleared lines are removed)
  int deepest = -1;     // lowest board row the piece reaches; larger is deeper
  int score = INT_MIN;  // board heuristic; INT_MIN: no reachable placement

  bool valid() const { return score != INT_MIN; }
};

struct OracleChoice {
  PieceType type;
  Placement target;  // the spot the oracle had in mind (kept secret from the player)
};

int count_holes(const Board& board);

// Board heuristic: rewards cleared lines, punishes stack height, holes and bumpiness.
int evaluate_board(const Board& board, int lines);

// Scores `type` resting at (rot, x, y). `holes_before` is count_holes(board).
Placement evaluate_placement(const Board& board, PieceType type, int rot, int x, int y,
                             int holes_before);

// Best straight-drop placement for `type`, reached from the spawn position by rotating and
// then sliding along the spawn row. Ranked by: most lines cleared, fewest new holes,
// deepest reach (fills the lowest gap), then the heuristic.
Placement best_placement(const Board& board, PieceType type);

// Picks the piece the player needs: the one whose best placement ranks highest, i.e. it
// clears the most lines, or failing that fills the lowest gap without creating a hole.
// `random_bits` picks among equally ranked pieces; for line clears, only those whose
// heuristic is close to the best count as equal.
OracleChoice choose_piece(const Board& board, uint32_t random_bits);

// --- NO MERCY mode ---

// Best spot (by the board heuristic) for `type` among every spot it can lock in when played
// from the spawn: moves, soft drops and rotations with SRS wall kicks, so tucks and spins
// count. Timing is ignored (some tucks can't be done in time at high gravity). Invalid if the
// piece can't even spawn.
Placement best_reachable_placement(const Board& board, PieceType type);

// Deals one of the two pieces whose best reachable spot is worst for the player, at random.
// `banned_type` (a PieceType index, or -1) is left out: the caller passes the piece that was
// just dealt twice in a row. The target is that piece's best spot.
OracleChoice choose_worst_piece(const Board& board, uint32_t random_bits, int banned_type);

// --- ZERO EFFORT mode ---

constexpr int kPlanRows = 4;  // rows a cycle fills before its 4-line clear
// The most pieces one cycle takes: the stack beside the well, then the final I.
constexpr int kMaxPlanSteps = (kBoardW - 1) * kPlanRows / 4 + 1;

// Plans the pieces for ZERO EFFORT: each cycle fills the bottom four rows except one well
// column (picked at random), then an I drops into the well and clears all four. Every piece
// lands flush, so no piece ever leaves a hole. The plan is kept between pieces and only
// redone when the board no longer looks the way the plan expects (a piece went elsewhere).
class FourLinePlanner {
 public:
  // Forgets the current plan (a new game).
  void reset();

  // Picks the next piece and its spot. Returns false when the board can't become a 4-line
  // clear any more (blocks above the bottom four rows, a hole, no free column for a well);
  // the caller then falls back to choose_piece(). It is asked again at the next spawn.
  bool next(const Board& board, uint32_t random_bits, OracleChoice& choice);

  // The current well column, or -1 without a plan. For tests.
  int well() const { return well_; }
  // Search steps the last replan took. For tests (the budget keeps it cheap on the Pico).
  int last_search_nodes() const { return last_nodes_; }

 private:
  struct Step {
    PieceType type;
    int8_t rot, x;  // the landing row follows from dropping it on the board
  };

  bool replan(const Board& board, uint32_t random_bits);

  Step steps_[kMaxPlanSteps] = {};
  int count_ = 0;
  int pos_ = 0;
  int well_ = -1;
  int8_t expected_[kBoardW] = {};  // column heights the plan expects before steps_[pos_]
  int last_nodes_ = 0;
};

}  // namespace zentris
