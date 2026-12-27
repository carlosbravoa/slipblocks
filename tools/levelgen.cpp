// Makes the level pack: levelgen [count] [out-file] [seed]
// Same arguments, same pack. For each level it draws many random boards of the size and colors that
// its place in the game asks for, solves them, and keeps the one closest to the difficulty wanted.
// Boards are built backwards: from an empty one, each block comes in through its own door and is
// packed away, and now and then one already there is shifted. Played in reverse that is a solution,
// so the search starts from boards that work. Those are then changed step by step - colors swapped,
// blocks and doors moved - towards what makes a person think: colors mixed, little that can leave at
// once, and several detours in a row before anything can. More blocks alone only make more swipes.
#include "../core/solver.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <thread>

using namespace slip;

struct Rng { // own generator: the standard distributions differ between platforms
    uint64_t s;
    uint64_t next() { s += 0x9E3779B97F4A7C15ull; uint64_t z = s; z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull; return z ^ (z >> 31); }
    int range(int a, int b) { return a + int(next() % uint64_t(b - a + 1)); }
    bool chance(int percent) { return range(0, 99) < percent; }
    template <class T> void shuffle(std::vector<T>& v) { for (size_t i = v.size(); i > 1; i--) std::swap(v[i - 1], v[next() % i]); }
};

struct Plan { int w, h, colors, locks, shapes, outline, shifts; double fill, target; };

static double lerp(double a, double b, double t) { return a + (b - a) * t; }

// Depends on the level's number alone, so a longer pack only adds levels at the end.
static Plan planFor(int n, Rng& r) {
    double e = 1 - std::exp(-(n - 1) / 40.0);
    Plan p;
    p.w = std::clamp((int)std::lround(lerp(4, 7, e)) + r.range(-1, 0), 4, 7);
    p.h = std::clamp((int)std::lround(lerp(5, 9, e)) + r.range(-1, 0), 5, 9);
    p.colors = std::clamp((int)std::lround(lerp(2.6, 7, e) + n / 200.0) + (n > 20 ? r.range(-1, 0) : 0), 2, kColors);
    p.fill = lerp(0.64, 0.78, e) + 0.01 * r.range(-4, 4);
    p.shifts = n < 6 ? 0 : (int)std::lround(lerp(25, 85, e)); // chance in percent before each block
    p.locks = n < 12 ? 0 : n == 12 ? 1 : r.chance(60) ? r.range(1, 1 + (int)std::lround(2 * e)) : 0;
    p.shapes = n < 3 ? 6 : n < 8 ? 10 : n < 16 ? 16 : 100;
    p.outline = n < 5 ? 0 : r.chance(85) ? r.range(1, 10) : 0;
    p.target = 6 + 50 * (1 - std::exp(-(n - 1) / 16.0)) + 45.0 * n / (n + 250.0);
    if (n > 10) p.target *= n % 10 == 0 ? 1.2 : n % 5 == 0 ? 1.1 : n % 10 == 1 ? 0.75 : 0.95; // hard, then a rest
    return p;
}

static const std::vector<std::vector<std::string>> kShapes = {
    {"x"}, {"xx"}, {"x","x"}, {"xx","xx"}, {"xxx"}, {"x","x","x"},
    {"xx","x."}, {"xx",".x"}, {"x.","xx"}, {".x","xx"},
    {"xxx","x.."}, {"xxx","..x"}, {"x.","x.","xx"}, {".x",".x","xx"}, {"xxx",".x."}, {"x.","xx","x."},
    {".xx","xx."}, {"x.","xx",".x"}, {"xxx","xxx"}, {"xx","xx","xx"}, {".x.","xxx",".x."}, {"x.x","xxx"}, {".x.","xxx"}, {"xxx","x..","x.."},
};

static Mask outline(int kind, int w, int h, Rng& r) {
    std::vector<std::string> g(h, std::string(w, '.'));
    auto cut = [&](int x, int y, int cw, int ch) {
        for (int j = y; j < y + ch; j++) for (int i = x; i < x + cw; i++) if (i >= 0 && j >= 0 && i < w && j < h) g[j][i] = '#';
    };
    int a = r.range(1, std::max(1, w / 3)), b = r.range(1, std::max(1, h / 3));
    switch (kind) {
    case 1: cut(0, 0, a, b); cut(w - a, 0, a, b); cut(0, h - b, a, b); cut(w - a, h - b, a, b); break; // plus
    case 2: cut(w - w / 2, 0, w / 2, h / 2); break;                                                  // L
    case 3: cut(0, h - h / 2, a, h / 2); cut(w - a, h - h / 2, a, h / 2); break;                     // T
    case 4: { int cw = w % 2 ? 1 : 2; cut((w - cw) / 2, 0, cw, h / 3); break; }                       // U
    case 5: { int cw = w % 2 ? 1 : 2; cut((w - cw) / 2, 0, cw, h / 4); cut((w - cw) / 2, h - h / 4, cw, h / 4); break; } // H
    case 6: { int cw = w % 2 ? 1 : 2, ch = h % 2 ? 1 : 2; cut((w - cw) / 2, (h - ch) / 2, cw, ch); break; } // ring
    case 7: cut(0, 0, a, b); cut(w - a, h - b, a, b); break;                                         // Z
    case 8: for (int i = 0; i < std::min(w, h) / 2; i++) cut(0, i, std::min(w, h) / 2 - i, 1); break; // slanted corner
    case 9: { int m = h / 2 - 1; cut(0, m, 1, 2); cut(w - 1, m, 1, 2); break; }                       // waist
    case 10: for (int k = r.range(1, 3); k > 0; k--) cut(r.range(1, w - 2), r.range(1, h - 2), 1, 1); break; // pillars
    }
    if (r.chance(50)) for (auto& row : g) std::reverse(row.begin(), row.end());
    if (r.chance(50)) std::reverse(g.begin(), g.end());
    Mask m = 0;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (g[y][x] == '.') m |= Mask(1) << (y * w + x);
    return m;
}

static bool connected(const Level& l) {
    Level t = l; Block one; one.cells = {{0, 0}}; t.blocks = {one}; t.finish();
    int cells = 0, first = -1;
    for (int i = 0; i < l.w * l.h; i++) if (l.floor >> i & 1) { cells++; if (first < 0) first = i; }
    return first >= 0 && (int)reach(t, 0, 0, first).size() == cells;
}

static bool draw(const Plan& p, Rng& r, Level& l) {
    l = Level{}; l.w = p.w; l.h = p.h;
    l.floor = outline(p.outline, l.w, l.h, r);
    if (!connected(l)) return false;

    // Doors: one per color.
    Mask used[4] = {};
    std::vector<int> colors(kColors), want;
    for (int i = 0; i < kColors; i++) colors[i] = i;
    r.shuffle(colors);
    for (int i = 0; i < p.colors; i++) want.push_back(colors[i]);
    for (int c : want) {
        bool placed = false;
        for (int tries = 0; tries < 60 && !placed; tries++) {
            Door d; d.side = r.range(0, 3); d.color = c;
            d.len = tries < 30 ? r.range(2, 3) : r.range(1, 2);
            d.x = r.range(0, l.w - 1); d.y = r.range(0, l.h - 1);
            Mask m = 0; bool ok = true;
            for (int i = 0; i < d.len && ok; i++) {
                int x = d.x + (d.horizontal() ? i : 0), y = d.y + (d.horizontal() ? 0 : i);
                ok = l.isFloor(x, y);
                for (int k = 1; ok && k < 12; k++) if (l.isFloor(x + kDx[d.side] * k, y + kDy[d.side] * k)) ok = false;
                if (ok) m |= Mask(1) << (y * l.w + x);
            }
            if (!ok || (m & used[d.side])) continue;
            used[d.side] |= m; l.doors.push_back(d); placed = true;
        }
        if (!placed) return false;
    }

    // Colors behind a locked door come in early, so that they leave late.
    std::vector<Door*> lockable;
    for (auto& d : l.doors) lockable.push_back(&d);
    r.shuffle(lockable);
    lockable.resize(std::min(p.locks, (int)lockable.size() - 1));
    auto locked = [&](int c) { for (auto d : lockable) if (d->color == c) return true; return false; };

    int floorCells = 0, filled = 0;
    for (int i = 0; i < l.w * l.h; i++) floorCells += int(l.floor >> i & 1);
    const int want2 = (int)std::lround(p.fill * floorCells);
    std::vector<int> pos, lastOf(kColors, -1);
    auto occupied = [&](int except) {
        Mask m = 0;
        for (int i = 0; i < (int)pos.size(); i++) if (i != except) m |= l.blocks[i].mask << pos[i];
        return m;
    };
    // How snugly a block sits: its edges that touch a wall or another block.
    auto snug = [&](const Block& b, int at, Mask occ) {
        int n = 0;
        for (auto c : b.cells) for (int k = 0; k < 4; k++) {
            int x = at % l.w + c.x + kDx[k], y = at / l.w + c.y + kDy[k];
            n += !l.isFloor(x, y) || (occ >> (y * l.w + x) & 1);
        }
        return n;
    };
    for (int misses = 0; filled < want2 && misses < 250 && (int)pos.size() < kMaxBlocks;) {
        if (!pos.empty() && r.chance(p.shifts)) { // a detour, seen backwards
            int i = r.range(0, (int)pos.size() - 1);
            auto to = reach(l, occupied(i), i, pos[i]);
            pos[i] = to[r.range(0, (int)to.size() - 1)];
        }
        const int k = (int)pos.size();
        std::vector<int> open; // colors that may come in now, those still missing first
        for (int pass = 0; pass < 2 && open.empty(); pass++)
            for (int i = 0; i < p.colors; i++) {
                int c = colors[i];
                if (pass == 0 ? lastOf[c] < 0 : !locked(c) || filled < want2 * 45 / 100) open.push_back(c);
            }
        if (open.empty()) break;
        // Locked colors first among the missing ones.
        std::stable_sort(open.begin(), open.end(), [&](int a, int b) { return lastOf[a] < 0 && lastOf[b] < 0 && locked(a) > locked(b); });
        int c = lastOf[open[0]] < 0 && locked(open[0]) ? open[0] : open[r.range(0, (int)open.size() - 1)];
        const Door* door = nullptr;
        for (auto& d : l.doors) if (d.color == c) door = &d;
        auto& sh = kShapes[r.range(0, std::min(p.shapes, (int)kShapes.size()) - 1)];
        misses++;
        int size = 0;
        for (auto& row : sh) size += (int)std::count(row.begin(), row.end(), 'x');
        if (size < 3 && misses < 80 && !r.chance(size == 1 ? 12 : 45)) continue; // few small ones
        Block b; b.color = c; b.h = (int)sh.size(); b.w = (int)sh[0].size();
        int across = door->horizontal() ? b.w : b.h;
        if (across > door->len || (lastOf[c] < 0 && across != door->len) || b.w > l.w || b.h > l.h) continue;
        for (int y = 0; y < b.h; y++) for (int x = 0; x < b.w; x++) if (sh[y][x] == 'x') b.cells.push_back({x, y});
        if (filled + (int)b.cells.size() > want2 + 1) continue;
        l.blocks.push_back(b); l.finish();
        const Mask occ = occupied(-1);
        State any; // no lock counts yet
        std::vector<int> spots; std::vector<char> seen(l.w * l.h, 0);
        for (int at = 0; at < l.w * l.h; at++) {
            int x = at % l.w, y = at / l.w;
            if (seen[at] || !fits(l, occ, k, x, y) || exitDoor(l, any, occ, k, x, y) < 0) continue;
            for (int q : reach(l, occ, k, at)) if (!seen[q]) { seen[q] = 1; spots.push_back(q); }
        }
        double best = -1; int at = -1;
        for (int q : spots) {
            int x = q % l.w, y = q / l.w;
            double far = door->horizontal() ? std::abs(y - door->y) / double(l.h) : std::abs(x - door->x) / double(l.w);
            double v = snug(l.blocks[k], q, occ) / double(4 * b.cells.size()) + 0.35 * far + 0.01 * r.range(0, 25);
            if (exitDoor(l, any, occ, k, x, y) >= 0) v -= 0.5; // rather not right at its door
            if (v > best) { best = v; at = q; }
        }
        if (at < 0) { l.blocks.pop_back(); continue; }
        pos.push_back(at); lastOf[c] = k; filled += (int)b.cells.size(); misses = 0;
    }
    for (int i = 0; i < p.colors; i++) if (lastOf[colors[i]] < 0) return false;
    if (filled < want2 * 96 / 100) return false;
    int ready = 0; // blocks that a tap would send out
    State now; for (int q : pos) now.pos.push_back((uint8_t)q);
    const int count = (int)pos.size();
    for (auto d : lockable) { // at most as many as leave before the first of this color
        int most = count - 1 - lastOf[d->color];
        if (most > 0) d->lock = r.range((most + 1) / 2, most);
    }
    for (int i = 0; i < count; i++) {
        l.blocks[i].x = pos[i] % l.w; l.blocks[i].y = pos[i] / l.w;
        ready += exitDoor(l, now, now.occupied(l, i), i, l.blocks[i].x, l.blocks[i].y) >= 0;
    }
    return ready <= 1 + count / 8 && l.validate().empty();
}

struct Rated { Level level; Solution sol; Feel feel; double score = 0, cost = 1e9; };

static double rate(const Solution& s, const Feel& f) {
    return 4.5 * std::log2(1 + f.wander) + 3.0 * s.detours + 3.0 * f.stuck;
}

// How far a level is from what is wanted. Gives up early, before the slow part, when over `limit`.
static bool judge(Rated& c, const Plan& p, double limit) {
    lookAt(c.level, c.feel);
    double want = std::max(0.0, 0.8 - p.target / 60); // share of blocks that may leave at once
    double looks = 25 * std::max(0.0, c.feel.ready - want) + 6 * std::max(0.0, c.feel.cluster - 0.8);
    if (looks >= limit) return false;
    c.sol = solve(c.level, 24, 12);
    if (!c.sol.solved) return false;
    play(c.level, c.sol, c.feel);
    c.score = rate(c.sol, c.feel);
    c.cost = looks + std::fabs(c.score - p.target);
    return c.cost < limit;
}

// Makes the doors as wide as their blocks need; false when one doesn't fit there.
static bool fitDoors(Level& l) {
    Mask used[4] = {};
    for (auto& d : l.doors) {
        d.len = 0;
        for (auto& b : l.blocks) if (b.color == d.color) d.len = std::max(d.len, d.horizontal() ? b.w : b.h);
        if (!d.len) return false;
        for (int i = 0; i < d.len; i++) {
            int x = d.x + (d.horizontal() ? i : 0), y = d.y + (d.horizontal() ? 0 : i);
            if (!l.isFloor(x, y) || (used[d.side] >> (y * l.w + x) & 1)) return false;
            used[d.side] |= Mask(1) << (y * l.w + x);
        }
    }
    return true;
}

static bool change(Level& l, Rng& r) {
    const int nb = (int)l.blocks.size();
    int i = r.range(0, nb - 1), j = r.range(0, nb - 1), what = r.range(0, 9);
    Block &a = l.blocks[i], &b = l.blocks[j];
    if (what < 4) {
        if (a.color == b.color) return false;
        std::swap(a.color, b.color);
    } else if (what < 7) { // somewhere else, wherever it fits
        State s = State::start(l);
        Mask occ = s.occupied(l, i);
        std::vector<int> free;
        for (int q = 0; q < l.w * l.h; q++) if (q != s.pos[i] && fits(l, occ, i, q % l.w, q / l.w)) free.push_back(q);
        if (free.empty()) return false;
        int q = free[r.range(0, (int)free.size() - 1)];
        a.x = q % l.w; a.y = q / l.w;
    } else if (what < 9) {
        Door& d = l.doors[r.range(0, (int)l.doors.size() - 1)];
        d.side = r.range(0, 3); d.x = r.range(0, l.w - 1); d.y = r.range(0, l.h - 1);
    } else { // two blocks trade places
        if (i == j) return false;
        std::swap(a.x, b.x); std::swap(a.y, b.y);
    }
    if (!fitDoors(l) || !l.validate().empty()) return false;
    State s = State::start(l);
    for (int k = 0; k < nb; k++) // nothing starts right at its open door
        if (exitDoor(l, s, s.occupied(l, k), k, l.blocks[k].x, l.blocks[k].y) >= 0 && r.chance(80)) return false;
    return true;
}

static Level make(int n, uint64_t seed) {
    Rng r{seed * 1000003ull + uint64_t(n) * 7919ull};
    Rated best;
    double target = 0;
    for (int round = 0; round < 3 && best.cost > 0.06 * target + 0.5; round++) {
        Rated cur;
        Plan p{};
        for (int tries = 0, found = 0; tries < 3000 && found < 6; tries++) {
            Plan q = planFor(n, r);
            Rated c;
            if (!draw(q, r, c.level)) continue;
            found++;
            if (judge(c, q, cur.cost)) { cur = c; p = q; }
        }
        if (cur.level.blocks.empty()) continue;
        target = p.target;
        Rated top = cur;
        for (int step = 0, looked = 0; step < 4000 && looked < 400 && top.cost > 0.04 * target + 0.3; step++) {
            Rated c; c.level = cur.level;
            if (!change(c.level, r)) continue;
            looked++;
            double slack = 3.0 * (1 - looked / 400.0) * r.range(0, 100) / 100; // may get a bit worse at first
            if (!judge(c, p, cur.cost + slack + 1e-9)) continue;
            cur = c;
            if (cur.cost < top.cost) top = cur;
        }
        if (top.cost < best.cost) best = top;
    }
    Level& l = best.level;
    if (l.blocks.empty()) return l;
    Solution s = solve(l, kWidth, kMaxDetours); // a closer look at the one that stays
    play(l, s, best.feel);
    l.par = (int)s.moves.size(); l.proven = s.proven;
    l.score = (int)std::lround(rate(s, best.feel) * 10);
    double ease = std::exp(-(n - 1) / 25.0); // 1 at the start, fading out
    double secs = (8 + 1.4 * l.blocks.size() + 6.0 * s.detours + 4.0 * best.feel.stuck) * (1 + 0.3 * ease);
    l.seconds = std::max(20, (int)std::ceil(secs / 5) * 5);
    l.moveLimit = l.par + std::max(2, (int)std::lround(l.par * lerp(0.2, 0.35, ease)));
    return l;
}

int main(int argc, char** argv) {
    int count = argc > 1 ? std::atoi(argv[1]) : 500;
    std::string path = argc > 2 ? argv[2] : "levels/levels.txt";
    uint64_t seed = argc > 3 ? std::strtoull(argv[3], nullptr, 10) : 1;
    std::vector<Level> pack(count);
    std::atomic<int> next{0}, done{0};
    std::vector<std::thread> pool;
    for (unsigned k = 0; k < std::max(1u, std::thread::hardware_concurrency()); k++)
        pool.emplace_back([&] {
            for (int i; (i = next++) < count;) {
                pack[i] = make(i + 1, seed);
                int d = ++done;
                if (d % 25 == 0) std::fprintf(stderr, "%d/%d\n", d, count);
            }
        });
    for (auto& t : pool) t.join();
    std::ofstream out(path);
    out << "; Made by tools/levelgen " << count << " (seed " << seed << "). '#' is outside the board, letters are blocks.\n"
        << "; colors: one digit per block, a first. door: side, first cell x y, length, color, lock count.\n";
    std::set<std::string> seen;
    for (int i = 0; i < count; i++) {
        if (pack[i].blocks.empty()) { std::fprintf(stderr, "level %d: nothing solvable found\n", i + 1); return 1; }
        if (!seen.insert(writeLevel(pack[i], 0)).second) { std::fprintf(stderr, "level %d repeats another\n", i + 1); return 1; }
        out << writeLevel(pack[i], i + 1);
    }
}
