#include "board.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

namespace slip {

void Level::finish() {
    for (auto& b : blocks) {
        b.mask = 0;
        for (auto c : b.cells) b.mask |= Mask(1) << (c.y * w + c.x);
    }
}

std::string Level::validate() const {
    if (w < 1 || h < 1 || w * h > kMaxCells) return "bad board size";
    if (blocks.empty() || (int)blocks.size() > kMaxBlocks) return "bad block count";
    Mask occ = 0;
    for (size_t i = 0; i < blocks.size(); i++) {
        if (!fits(*this, occ, (int)i, blocks[i].x, blocks[i].y)) return "block " + std::to_string(i) + " overlaps";
        if (blocks[i].color < 0 || blocks[i].color >= kColors) return "bad block color";
        occ |= blocks[i].mask << (blocks[i].y * w + blocks[i].x);
    }
    for (auto& d : doors) {
        if (d.len < 1 || d.side < 0 || d.side > 3 || d.color < 0 || d.color >= kColors) return "bad door";
        for (int i = 0; i < d.len; i++) {
            int x = d.x + (d.horizontal() ? i : 0), y = d.y + (d.horizontal() ? 0 : i);
            if (!isFloor(x, y)) return "door off the board";
            for (int k = 1; k <= std::max(w, h); k++)
                if (isFloor(x + kDx[d.side] * k, y + kDy[d.side] * k)) return "door does not face outside";
        }
    }
    return "";
}

State State::start(const Level& l) {
    State s;
    for (auto& b : l.blocks) s.pos.push_back(uint8_t(b.y * l.w + b.x));
    return s;
}

Mask State::occupied(const Level& l, int except) const {
    Mask m = 0;
    for (size_t i = 0; i < pos.size(); i++)
        if (pos[i] != kGone && (int)i != except) m |= l.blocks[i].mask << pos[i];
    return m;
}

bool fits(const Level& l, Mask occ, int i, int x, int y) {
    const Block& b = l.blocks[i];
    if (x < 0 || y < 0 || x + b.w > l.w || y + b.h > l.h) return false;
    Mask m = b.mask << (y * l.w + x);
    return !(m & ~l.floor) && !(m & occ);
}

bool doorOpen(const Door& d, int gone) { return gone >= d.lock; }

int exitDoor(const Level& l, const State& s, Mask occ, int i, int x, int y) {
    const Block& b = l.blocks[i];
    for (size_t k = 0; k < l.doors.size(); k++) {
        const Door& d = l.doors[k];
        if (d.color != b.color || !doorOpen(d, s.gone)) continue;
        if (d.horizontal()) {
            if (x < d.x || x + b.w > d.x + d.len) continue;
            if ((d.side == Up ? y : y + b.h - 1) != d.y) continue;
        } else {
            if (y < d.y || y + b.h > d.y + d.len) continue;
            if ((d.side == Left ? x : x + b.w - 1) != d.x) continue;
        }
        // Everything between each cell and the door must be free.
        bool clear = true;
        for (auto c : b.cells) {
            int cx = x + c.x, cy = y + c.y;
            while (clear) {
                if (!l.isFloor(cx, cy) || (occ >> (cy * l.w + cx) & 1)) clear = false;
                if (d.horizontal() ? cy == d.y : cx == d.x) break;
                cx += kDx[d.side]; cy += kDy[d.side];
            }
        }
        if (clear) return (int)k;
    }
    return -1;
}

// A fractional position is free when every whole position around it is.
static bool freeAt(const Level& l, Mask occ, int i, float x, float y) {
    int x0 = (int)std::floor(x), x1 = (int)std::ceil(x), y0 = (int)std::floor(y), y1 = (int)std::ceil(y);
    for (int yy = y0; yy <= y1; yy++)
        for (int xx = x0; xx <= x1; xx++)
            if (!fits(l, occ, i, xx, yy)) return false;
    return true;
}

static float stepTo(float from, float to, float step) {
    if (std::fabs(to - from) <= step) return to;
    return from + (to > from ? step : -step);
}

int glide(const Level& l, const State& s, int i, float& px, float& py, float tx, float ty) {
    const Mask occ = s.occupied(l, i);
    const float kStep = 0.0625f; // exact in binary, so whole positions are hit exactly
    const float kSnap = 0.45f;   // how far off a gap may be and still be found
    auto snap = [&](float v) { return std::round(v / kStep) * kStep; };
    px = snap(px); py = snap(py);
    tx = snap(std::clamp(tx, -1.f, float(l.w))); ty = snap(std::clamp(ty, -1.f, float(l.h)));

    auto tryAxis = [&](bool horizontal, bool mayNudge) {
        float &a = horizontal ? px : py, &b = horizontal ? py : px;
        float ta = horizontal ? tx : ty;
        if (a == ta) return false;
        float na = stepTo(a, ta, kStep);
        auto ok = [&](float along, float across) {
            return horizontal ? freeAt(l, occ, i, along, across) : freeAt(l, occ, i, across, along);
        };
        if (ok(na, b)) { a = na; return true; }
        // Blocked: if lining up with the grid would let it through, nudge it that way.
        if (!mayNudge) return false;
        float r = std::round(b);
        if (r != b && std::fabs(r - b) <= kSnap && std::fabs(ta - a) >= 0.25f && ok(na, r)) {
            b = stepTo(b, r, kStep);
            return true;
        }
        return false;
    };
    for (int n = 0; n < 1000; n++) {
        if (px == std::round(px) && py == std::round(py)) {
            int d = exitDoor(l, s, occ, i, (int)px, (int)py);
            if (d >= 0) return d;
        }
        float ox = px, oy = py;
        // Only the longer way to go may nudge, or the two axes would undo each other's nudges.
        bool h = std::fabs(tx - px) >= std::fabs(ty - py);
        bool moved = tryAxis(h, true);
        bool nudged = moved && (h ? py != oy : px != ox);
        if (!nudged) moved |= tryAxis(!h, false);
        if (!moved || (px == ox && py == oy)) break;
    }
    return -1;
}

static char idChar(int i) { return char(i < 26 ? 'a' + i : 'A' + i - 26); }

std::string writeLevel(const Level& l, int number) {
    std::ostringstream o;
    o << "level " << number << " time " << l.seconds << " par " << l.par << " proven " << l.proven
      << " limit " << l.moveLimit << " score " << l.score << "\n";
    std::vector<std::string> g(l.h, std::string(l.w, '#'));
    for (int y = 0; y < l.h; y++)
        for (int x = 0; x < l.w; x++)
            if (l.isFloor(x, y)) g[y][x] = '.';
    std::string colors;
    for (size_t i = 0; i < l.blocks.size(); i++) {
        auto& b = l.blocks[i];
        for (auto c : b.cells) g[b.y + c.y][b.x + c.x] = idChar((int)i);
        colors += char('0' + b.color);
    }
    for (auto& r : g) o << r << "\n";
    o << "colors " << colors << "\n";
    for (auto& d : l.doors)
        o << "door " << "URDL"[d.side] << ' ' << d.x << ' ' << d.y << ' ' << d.len << ' ' << d.color << ' ' << d.lock << "\n";
    o << "end\n";
    return o.str();
}

bool readLevels(const std::string& text, std::vector<Level>& out, std::string& error) {
    std::istringstream in(text);
    std::string line;
    int lineNo = 0;
    auto fail = [&](const std::string& m) { error = "line " + std::to_string(lineNo) + ": " + m; return false; };
    Level l;
    std::vector<std::string> rows;
    std::string colors;
    bool open = false;
    while (std::getline(in, line)) {
        lineNo++;
        if (line.empty() || line[0] == ';') continue;
        std::istringstream ls(line);
        std::string word;
        ls >> word;
        if (word == "level") {
            l = Level{}; rows.clear(); colors.clear(); open = true;
            int number; std::string key; int v;
            ls >> number;
            while (ls >> key >> v) {
                if (key == "time") l.seconds = v;
                else if (key == "par") l.par = v;
                else if (key == "proven") l.proven = v != 0;
                else if (key == "limit") l.moveLimit = v;
                else if (key == "score") l.score = v;
                else return fail("unknown key " + key);
            }
        } else if (!open) {
            return fail("text outside a level");
        } else if (word == "colors") {
            ls >> colors;
        } else if (word == "door") {
            Door d; char s = 0;
            if (!(ls >> s >> d.x >> d.y >> d.len >> d.color >> d.lock)) return fail("bad door");
            const char* sides = "URDL";
            const char* p = std::strchr(sides, s);
            if (!p || !*p) return fail("bad door side");
            d.side = int(p - sides);
            l.doors.push_back(d);
        } else if (word == "end") {
            open = false;
            l.h = (int)rows.size(); l.w = rows.empty() ? 0 : (int)rows[0].size();
            if (l.w * l.h < 1 || l.w * l.h > kMaxCells) return fail("bad board size");
            for (auto& r : rows) if ((int)r.size() != l.w) return fail("rows differ in length");
            for (int y = 0; y < l.h; y++)
                for (int x = 0; x < l.w; x++)
                    if (rows[y][x] != '#') l.floor |= Mask(1) << (y * l.w + x);
            for (size_t i = 0; i < colors.size(); i++) {
                Block b; b.color = colors[i] - '0';
                int x1 = -1, y1 = -1; b.x = l.w; b.y = l.h;
                std::vector<Cell> at;
                for (int y = 0; y < l.h; y++)
                    for (int x = 0; x < l.w; x++)
                        if (rows[y][x] == idChar((int)i)) {
                            at.push_back({x, y});
                            b.x = std::min(b.x, x); b.y = std::min(b.y, y);
                            x1 = std::max(x1, x); y1 = std::max(y1, y);
                        }
                if (at.empty()) return fail("a color without its block");
                for (auto c : at) b.cells.push_back({c.x - b.x, c.y - b.y});
                b.w = x1 - b.x + 1; b.h = y1 - b.y + 1;
                l.blocks.push_back(b);
            }
            l.finish();
            std::string e = l.validate();
            if (!e.empty()) return fail(e);
            out.push_back(l);
        } else rows.push_back(line);
    }
    if (open) return fail("level without end");
    return true;
}

} // namespace slip
