#include "core/oracle.h"

#include <cstring>

namespace zentris {
namespace {

// When lines can be cleared, equally ranked pieces only tie if their heuristic is this close
// to the best one, which weeds out clears that leave a tower. Kept below one hole's penalty.
constexpr int kClearTieMargin = 250;

bool reachable(const Board& board, PieceType type, int rot, int x) {
  const int step = x < kSpawnX ? -1 : 1;
  for (int cx = kSpawnX;; cx += step) {
    if (!board.fits(type, rot, cx, kSpawnY)) return false;
    if (cx == x) return true;
  }
}

// Ranks by every criterion except the heuristic score.
bool same_rank(const Placement& a, const Placement& b) {
  return a.lines == b.lines && a.new_holes == b.new_holes && a.deepest == b.deepest;
}

bool better(const Placement& a, const Placement& b) {
  if (a.lines != b.lines) return a.lines > b.lines;
  if (a.new_holes != b.new_holes) return a.new_holes < b.new_holes;
  if (a.deepest != b.deepest) return a.deepest > b.deepest;
  return a.score > b.score;
}

}  // namespace

int count_holes(const Board& board) {
  int holes = 0;
  for (int x = 0; x < kBoardW; ++x) {
    bool covered = false;
    for (int y = 0; y < kBoardH; ++y) {
      if (board.at(x, y)) covered = true;
      else if (covered) ++holes;
    }
  }
  return holes;
}

int evaluate_board(const Board& board, int lines) {
  int heights[kBoardW] = {};
  for (int x = 0; x < kBoardW; ++x) {
    for (int y = 0; y < kBoardH; ++y) {
      if (board.at(x, y)) {
        heights[x] = kBoardH - y;
        break;
      }
    }
  }
  int aggregate = 0;
  int bumpiness = 0;
  for (int x = 0; x < kBoardW; ++x) {
    aggregate += heights[x];
    if (x + 1 < kBoardW) {
      const int d = heights[x] - heights[x + 1];
      bumpiness += d < 0 ? -d : d;
    }
  }
  return lines * 760 - aggregate * 51 - count_holes(board) * 356 - bumpiness * 184;
}

Placement evaluate_placement(const Board& board, PieceType type, int rot, int x, int y,
                             int holes_before) {
  Placement p{rot, x, y};
  for (const Cell& c : piece_cells(type, rot))
    if (y + c.y > p.deepest) p.deepest = y + c.y;

  Board after = board;
  after.place(type, rot, x, y);
  int rows[kMaxClearRows];
  p.lines = after.find_full_rows(rows);
  after.remove_rows(rows, p.lines);
  const int holes = count_holes(after) - holes_before;
  p.new_holes = holes > 0 ? holes : 0;
  p.score = evaluate_board(after, p.lines);
  return p;
}

Placement best_placement(const Board& board, PieceType type) {
  const int holes_before = count_holes(board);
  Placement best;
  const int rotations = type == PieceType::O ? 1 : 4;
  for (int rot = 0; rot < rotations; ++rot) {
    for (int x = -2; x < kBoardW; ++x) {
      if (!reachable(board, type, rot, x)) continue;
      int y = kSpawnY;
      while (board.fits(type, rot, x, y + 1)) ++y;
      const Placement p = evaluate_placement(board, type, rot, x, y, holes_before);
      if (!best.valid() || better(p, best)) best = p;
    }
  }
  return best;
}

OracleChoice choose_piece(const Board& board, uint32_t random_bits) {
  Placement best[kPieceCount];
  int top = -1;
  for (int t = 0; t < kPieceCount; ++t) {
    best[t] = best_placement(board, static_cast<PieceType>(t));
    if (best[t].valid() && (top < 0 || better(best[t], best[top]))) top = t;
  }

  // Nothing fits anywhere: hand out anything, the spawn will top out.
  if (top < 0) return {PieceType::I, Placement{}};

  // Without a clear, every piece that fills the lowest gap equally cleanly is fair game.
  const int min_score = best[top].lines > 0 ? best[top].score - kClearTieMargin : INT_MIN;
  PieceType candidates[kPieceCount];
  int count = 0;
  for (int t = 0; t < kPieceCount; ++t) {
    if (best[t].valid() && same_rank(best[t], best[top]) && best[t].score >= min_score)
      candidates[count++] = static_cast<PieceType>(t);
  }

  const PieceType type = candidates[random_bits % static_cast<uint32_t>(count)];
  return {type, best[static_cast<int>(type)]};
}

}  // namespace zentris

// --- NO MERCY mode ---

namespace zentris {
namespace {

// Every position a piece can be in while it fits the board: x from -2 (a standing I's
// column is 2 cells into its box) to the last column, y from -2 (a flat I after a kick up)
// to the last row.
constexpr int kXSpan = kBoardW + 2;
constexpr int kYSpan = kBoardH + 2;
constexpr int kStates = 4 * kXSpan * kYSpan;

// Breadth-first search buffers. Static rather than on the Pico's small stack.
uint8_t g_seen[(kStates + 7) / 8];
uint16_t g_queue[kStates];

int state_index(int rot, int x, int y) { return (rot * kXSpan + x + 2) * kYSpan + y + 2; }

}  // namespace

Placement best_reachable_placement(const Board& board, PieceType type) {
  Placement best;
  if (!board.fits(type, 0, kSpawnX, kSpawnY)) return best;
  const int holes_before = count_holes(board);
  std::memset(g_seen, 0, sizeof(g_seen));
  int head = 0;
  int tail = 0;
  const auto visit = [&](int rot, int x, int y) {
    if (!board.fits(type, rot, x, y)) return false;
    const int index = state_index(rot, x, y);
    if (g_seen[index >> 3] & (1 << (index & 7))) return true;
    g_seen[index >> 3] |= static_cast<uint8_t>(1 << (index & 7));
    g_queue[tail++] = static_cast<uint16_t>(index);
    return true;
  };
  visit(0, kSpawnX, kSpawnY);
  while (head < tail) {
    const int index = g_queue[head++];
    const int y = index % kYSpan - 2;
    const int x = index / kYSpan % kXSpan - 2;
    const int rot = index / kYSpan / kXSpan;
    if (!visit(rot, x, y + 1)) {  // resting on something: it can lock here
      const Placement p = evaluate_placement(board, type, rot, x, y, holes_before);
      if (!best.valid() || p.score > best.score) best = p;
    }
    visit(rot, x - 1, y);
    visit(rot, x + 1, y);
    for (int dir = -1; dir <= 1; dir += 2) {
      const int to = (rot + dir) & 3;
      for (int i = 0; i < kick_count(type); ++i) {
        const Kick k = kick(type, rot, dir, i);
        if (visit(to, x + k.dx, y + k.dy)) break;  // the game takes the first kick that fits
      }
    }
  }
  return best;
}

OracleChoice choose_worst_piece(const Board& board, uint32_t random_bits, int banned_type) {
  Placement best[kPieceCount];
  int worst = -1;
  int second = -1;
  // Ties go to whichever piece comes first from a random start.
  const int start = static_cast<int>(random_bits % kPieceCount);
  for (int i = 0; i < kPieceCount; ++i) {
    const int t = (start + i) % kPieceCount;
    if (t == banned_type) continue;
    best[t] = best_reachable_placement(board, static_cast<PieceType>(t));
    if (worst < 0 || best[t].score < best[worst].score) {
      second = worst;
      worst = t;
    } else if (second < 0 || best[t].score < best[second].score) {
      second = t;
    }
  }
  const int pick = second >= 0 && ((random_bits >> 8) & 1) ? second : worst;
  return {static_cast<PieceType>(pick), best[pick]};
}

}  // namespace zentris

// --- ZERO EFFORT mode ---

namespace zentris {
namespace {

// Filled rows per column within the bottom four. The well counts as full, so nothing lands
// in it until the final I.
struct Heights {
  int8_t h[kBoardW];
};

// A distinct way a piece can land flush on the stack, read column by column from its left:
// how far the column's lowest cell sits above the piece's lowest cell, and how many cells it
// adds there (a tetromino's cells in one column are always stacked without a gap).
struct DropShape {
  PieceType type;
  int8_t rot;
  int8_t left;   // the shape's first column within the piece's bounding box
  int8_t width;
  int8_t lift[4];
  int8_t cells[4];
};

// I, S and Z look the same in two rotations and O in all four: 19 distinct shapes.
constexpr int kMaxShapes = 19;

struct ShapeTable {
  DropShape shapes[kMaxShapes] = {};
  int count = 0;
  int first[kPieceCount] = {};  // each type's shapes sit together, from first[type]
  int of_type[kPieceCount] = {};

  ShapeTable() {
    for (int t = 0; t < kPieceCount; ++t) {
      first[t] = count;
      for (int rot = 0; rot < 4; ++rot) {
        const Shape& cells = piece_cells(static_cast<PieceType>(t), rot);
        int min_x = 4, max_x = -1, max_y = -1;
        for (const Cell& c : cells) {
          if (c.x < min_x) min_x = c.x;
          if (c.x > max_x) max_x = c.x;
          if (c.y > max_y) max_y = c.y;
        }
        DropShape d{static_cast<PieceType>(t), static_cast<int8_t>(rot),
                    static_cast<int8_t>(min_x), static_cast<int8_t>(max_x - min_x + 1), {}, {}};
        for (int j = 0; j < d.width; ++j) {
          int top = 4, bottom = -1;
          for (const Cell& c : cells) {
            if (c.x != min_x + j) continue;
            if (c.y < top) top = c.y;
            if (c.y > bottom) bottom = c.y;
          }
          d.lift[j] = static_cast<int8_t>(max_y - bottom);
          d.cells[j] = static_cast<int8_t>(bottom - top + 1);
        }
        bool duplicate = false;
        for (int i = 0; i < count && !duplicate; ++i) {
          const DropShape& o = shapes[i];
          duplicate = o.type == d.type && o.width == d.width &&
                      std::memcmp(o.lift, d.lift, sizeof(d.lift)) == 0 &&
                      std::memcmp(o.cells, d.cells, sizeof(d.cells)) == 0;
        }
        if (!duplicate && count < kMaxShapes) shapes[count++] = d;
      }
      of_type[t] = count - first[t];
    }
  }
};

const ShapeTable& shape_table() {
  static const ShapeTable table;
  return table;
}

// True if `d` placed with its first column at `col` lands flush (every column of it rests
// on the stack) and stays within the bottom four rows.
bool lands_flush(const Heights& s, const DropShape& d, int col) {
  if (col < 0 || col + d.width > kBoardW) return false;
  const int base = s.h[col] - d.lift[0];
  if (base < 0) return false;
  for (int j = 0; j < d.width; ++j) {
    const int h = s.h[col + j];
    if (h - d.lift[j] != base || h + d.cells[j] > kPlanRows) return false;
  }
  return true;
}

// Columns at full height split the stack into parts no piece can span. Each part has to need
// a multiple of four cells, or it can never be filled.
bool parts_fillable(const Heights& s) {
  int need = 0;
  for (int x = 0; x <= kBoardW; ++x) {
    if (x == kBoardW || s.h[x] == kPlanRows) {
      if (need % 4 != 0) return false;
      need = 0;
    } else {
      need += kPlanRows - s.h[x];
    }
  }
  return true;
}

// Reads the column heights for a cycle with its well at `well`. Fails if a block sits in the
// well, above the bottom four rows, or over a gap.
bool read_heights(const Board& board, int well, Heights& s) {
  for (int y = 0; y < kBoardH - kPlanRows; ++y)
    for (int x = 0; x < kBoardW; ++x)
      if (board.at(x, y)) return false;
  for (int x = 0; x < kBoardW; ++x) {
    int height = 0;
    bool gap = false;
    for (int r = 0; r < kPlanRows; ++r) {
      if (board.at(x, kBoardH - 1 - r)) {
        if (gap) return false;
        height = r + 1;
      } else {
        gap = true;
      }
    }
    if (x == well && height > 0) return false;
    s.h[x] = static_cast<int8_t>(x == well ? kPlanRows : height);
  }
  return true;
}

bool board_empty(const Board& board) {
  for (int y = 0; y < kBoardH; ++y)
    for (int x = 0; x < kBoardW; ++x)
      if (board.at(x, y)) return false;
  return true;
}

// Search steps one replan may take per well. Plans from a reachable board take a few dozen;
// the cap bounds the time spent proving a board can't be finished (a few ms on the Pico).
constexpr int kSearchBudget = 3000;

// Positions already shown to be dead ends, so the search doesn't explore them again. A
// position is its column heights read as a base-5 number (under 10 million). Whether it can
// be finished depends on nothing else (a well blocks like a full column), so entries stay
// valid across replans and games. Direct-mapped: a collision just replaces the older entry.
// Static rather than on the Pico's small stack.
class DeadEnds {
 public:
  DeadEnds() { std::memset(keys_, 0xFF, sizeof(keys_)); }
  bool contains(uint32_t key) const { return keys_[slot(key)] == key; }
  void add(uint32_t key) { keys_[slot(key)] = key; }

  static uint32_t key(const Heights& s) {
    uint32_t k = 0;
    for (int x = 0; x < kBoardW; ++x) k = k * (kPlanRows + 1) + static_cast<uint32_t>(s.h[x]);
    return k;
  }

 private:
  static int slot(uint32_t key) { return static_cast<int>((key * 2654435761u) >> 23); }
  uint32_t keys_[512];
};

DeadEnds g_dead_ends;

// Depth-first search for a sequence of flush drops that brings every column to full height.
// Tries the moves in a random order, so cycles vary.
// Kept free of large locals: the Pico's stack is small.
class PlanSearch {
 public:
  explicit PlanSearch(uint32_t seed) : rng_(seed ? seed : 0x2545F491u) {}

  bool run(Heights& s, int depth) {
    int low = -1;
    for (int x = 0; x < kBoardW; ++x)
      if (s.h[x] < kPlanRows && (low < 0 || s.h[x] < s.h[low])) low = x;
    if (low < 0) {
      length = depth;
      return true;
    }
    if (depth >= kMaxPlanSteps - 1 || ++nodes > kSearchBudget) return false;
    const uint32_t key = DeadEnds::key(s);
    if (g_dead_ends.contains(key)) return false;

    // Piece types in random order, each as likely to come first whatever its number of
    // shapes. The I goes last, so it only fills the stack where nothing else fits and stays
    // the piece that finishes the cycle.
    static_assert(static_cast<int>(PieceType::I) == 0, "order[] lists the types after I");
    const ShapeTable& table = shape_table();
    int8_t order[kPieceCount - 1];
    for (int i = 0; i < kPieceCount - 1; ++i) order[i] = static_cast<int8_t>(i + 1);
    for (int i = kPieceCount - 2; i > 0; --i) {
      const int j = static_cast<int>(next() % static_cast<uint32_t>(i + 1));
      const int8_t t = order[i];
      order[i] = order[j];
      order[j] = t;
    }
    for (int pass = 0; pass < 2; ++pass) {  // moves covering the lowest column first
      for (int i = 0; i < kPieceCount; ++i) {
        const int type = i < kPieceCount - 1 ? order[i] : static_cast<int>(PieceType::I);
        const int shapes = table.of_type[type];
        const int rot_offset = static_cast<int>(next() % static_cast<uint32_t>(shapes));
        for (int r = 0; r < shapes; ++r) {
          const int index = table.first[type] + (rot_offset + r) % shapes;
          const DropShape& d = table.shapes[index];
          const int col_offset = static_cast<int>(next() % kBoardW);
          for (int k = 0; k < kBoardW; ++k) {
            const int col = (col_offset + k) % kBoardW;
            const bool covers_low = low >= col && low < col + d.width;
            if (covers_low != (pass == 0) || !lands_flush(s, d, col)) continue;
            for (int j = 0; j < d.width; ++j) s.h[col + j] += d.cells[j];
            const bool found = parts_fillable(s) && run(s, depth + 1);
            for (int j = 0; j < d.width; ++j) s.h[col + j] -= d.cells[j];
            if (found) {
              shape[depth] = static_cast<uint8_t>(index);
              column[depth] = static_cast<int8_t>(col);
              return true;
            }
            if (nodes > kSearchBudget) return false;
          }
        }
      }
    }
    g_dead_ends.add(key);
    return false;
  }

  uint8_t shape[kMaxPlanSteps] = {};
  int8_t column[kMaxPlanSteps] = {};
  int length = 0;
  int nodes = 0;

 private:
  uint32_t next() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
  }

  uint32_t rng_;
};

}  // namespace

void FourLinePlanner::reset() {
  count_ = 0;
  pos_ = 0;
  well_ = -1;
}

bool FourLinePlanner::replan(const Board& board, uint32_t random_bits) {
  const bool empty = board_empty(board);
  PlanSearch search(random_bits);
  last_nodes_ = 0;
  // Mid-cycle the current well comes first; a new cycle starts at a random column.
  const int start = static_cast<int>((random_bits >> 8) % kBoardW);
  const int keep = empty ? -1 : well_;
  for (int i = -1; i < kBoardW; ++i) {
    const int well = i < 0 ? keep : (start + i) % kBoardW;
    if (well < 0 || (i >= 0 && well == keep)) continue;
    Heights s;
    if (!read_heights(board, well, s)) continue;
    std::memcpy(expected_, s.h, sizeof(expected_));
    search.nodes = 0;
    const bool found = search.run(s, 0);
    last_nodes_ += search.nodes;
    count_ = 0;
    if (found) {
      const ShapeTable& table = shape_table();
      for (int k = 0; k < search.length; ++k) {
        const DropShape& d = table.shapes[search.shape[k]];
        steps_[count_++] = {d.type, d.rot, static_cast<int8_t>(search.column[k] - d.left)};
      }
    } else if (empty) {
      // The search ran out of steps (it shouldn't from an empty board): fill each side of
      // the well with stacks of O pieces, plus a standing I wherever a width is odd.
      int col = 0;
      while (col < kBoardW) {
        int width = 0;
        while (col + width < kBoardW && col + width != well) ++width;
        while (width > 0) {
          if (width == 1 || width == 3) {
            steps_[count_++] = {PieceType::I, 1, static_cast<int8_t>(col - 2)};
            col += 1;
            width -= 1;
          } else {
            steps_[count_++] = {PieceType::O, 0, static_cast<int8_t>(col - 1)};
            steps_[count_++] = {PieceType::O, 0, static_cast<int8_t>(col - 1)};
            col += 2;
            width -= 2;
          }
        }
        if (col == well) ++col;
      }
    } else {
      continue;
    }
    steps_[count_++] = {PieceType::I, 1, static_cast<int8_t>(well - 2)};  // the 4-line clear
    pos_ = 0;
    well_ = well;
    return true;
  }
  reset();
  return false;
}

bool FourLinePlanner::next(const Board& board, uint32_t random_bits, OracleChoice& choice) {
  Heights now;
  const bool on_plan = well_ >= 0 && pos_ < count_ && read_heights(board, well_, now) &&
                       std::memcmp(now.h, expected_, sizeof(expected_)) == 0;
  if (!on_plan && !replan(board, random_bits)) return false;

  const Step& step = steps_[pos_++];
  if (!board.fits(step.type, step.rot, step.x, kSpawnY)) {
    reset();
    return false;
  }
  int y = kSpawnY;
  while (board.fits(step.type, step.rot, step.x, y + 1)) ++y;
  choice.type = step.type;
  choice.target = evaluate_placement(board, step.type, step.rot, step.x, y, count_holes(board));

  // What the board should look like when the next piece spawns.
  for (const Cell& c : piece_cells(step.type, step.rot)) {
    const int col = step.x + c.x;
    const int height = kBoardH - (y + c.y);
    if (col != well_ && height > expected_[col]) expected_[col] = static_cast<int8_t>(height);
  }
  return true;
}

}  // namespace zentris
