#pragma once
#include "board.hpp"

namespace slip {

struct Move { int block, to, door; }; // to: cell index; door: -1 when the block stays on the board

struct Solution {
    bool solved = false;
    bool proven = false; // no solution has fewer moves
    int detours = 0;     // moves that do not take a block out; moves = blocks + detours
    int waves = 0;       // rounds of "take out everything that can leave now"
    std::vector<Move> moves;
};

// A block leaving never hurts: it frees space and counts locks down. So every block that can leave
// is taken out at once, and only the number of detours is searched, one more per layer. A layer is
// cut to the `width` most promising states, which keeps the solution valid but not proven shortest.
constexpr int kWidth = 600, kMaxDetours = 16; // how hard the pack's levels are looked at
Solution solve(const Level&, int width, int maxDetours);

// How a level feels to a person, as opposed to how long its solution is.
struct Feel {
    double cluster = 1; // how often neighbors share a color; 1 is what a random mix gives
    double ready = 0;   // share of the blocks that can be taken out before any detour
    double wander = 0;  // detours a player needs who takes out what can leave and else shifts at random
    int stuck = 0;      // most detours in a row in the solution, with nothing leaving in between
};
constexpr int kWanderMax = 400;
void lookAt(const Level&, Feel&);                  // cluster and ready: cheap
void play(const Level&, const Solution&, Feel&);   // wander and stuck

// Whole positions a block can be dragged to, its own first. `from` gets each one's predecessor.
std::vector<int> reach(const Level&, Mask occWithout, int block, int start, std::vector<int>* from = nullptr);

} // namespace slip
