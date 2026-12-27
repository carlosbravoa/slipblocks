// Rules of the game. No SDL and no I/O here: the app, the solver and the generator all share this.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace slip {

using Mask = unsigned __int128; // one bit per cell, index y*w+x
constexpr int kMaxCells = 128;
constexpr int kMaxBlocks = 40;
constexpr int kColors = 10;
constexpr uint8_t kGone = 255;

enum Side { Up, Right, Down, Left };
constexpr int kDx[4] = {0, 1, 0, -1};
constexpr int kDy[4] = {-1, 0, 1, 0};

struct Cell { int x, y; };

struct Block {
    int color = 0;
    int x = 0, y = 0;        // start position of the bounding box
    int w = 1, h = 1;        // bounding box
    std::vector<Cell> cells; // relative to the bounding box
    Mask mask = 0;           // the cells with the box at (0,0); filled by Level::finish
};

// A door sits on the outer side of `len` floor cells that start at (x,y) and run right or down.
// While `lock` blocks have not left yet it is closed and does not show its color.
struct Door {
    int side = Up, x = 0, y = 0, len = 1, color = 0, lock = 0;
    bool horizontal() const { return side == Up || side == Down; }
};

struct Level {
    int w = 0, h = 0;
    Mask floor = 0;
    std::vector<Block> blocks;
    std::vector<Door> doors;
    int seconds = 60;    // limit in timed mode
    int par = 0;         // moves in the best solution found
    bool proven = false; // par is known to be the minimum
    int moveLimit = 0;   // limit in moves mode
    int score = 0;       // difficulty estimate, times ten

    bool isFloor(int x, int y) const {
        return x >= 0 && y >= 0 && x < w && y < h && (floor >> (y * w + x) & 1);
    }
    void finish();                       // computes the block masks
    std::string validate() const;        // empty when well formed
};

struct State {
    std::vector<uint8_t> pos; // cell index of each box's corner, or kGone
    int gone = 0;
    static State start(const Level&);
    Mask occupied(const Level&, int except = -1) const;
    bool operator==(const State& o) const { return pos == o.pos; }
};

bool fits(const Level&, Mask occ, int block, int x, int y);
bool doorOpen(const Door& d, int gone);
// The door that `block`, standing at (x,y), can leave through now; -1 if none.
int exitDoor(const Level&, const State&, Mask occWithout, int block, int x, int y);

// Moves a dragged block from (px,py) towards (tx,ty) through free space, sliding along whatever
// is in the way. Positions are in cells and may be fractional. Stops when it touches a door it can
// leave through and returns that door, else -1.
int glide(const Level&, const State&, int block, float& px, float& py, float tx, float ty);

std::string writeLevel(const Level&, int number);
bool readLevels(const std::string& text, std::vector<Level>& out, std::string& error);

} // namespace slip
