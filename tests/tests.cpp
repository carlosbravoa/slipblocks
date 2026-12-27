// Checks the rules and every level of the pack: tests levels/levels.txt
#include "../core/solver.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>
using namespace slip;
static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { failures++; std::printf("FAILED %s:%d %s  ", __FILE__, __LINE__, #c); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static Level parse(const char* t) {
    std::vector<Level> v; std::string e;
    CHECK(readLevels(t, v, e), "%s", e.c_str());
    return v.empty() ? Level{} : v[0];
}

static void rules() {
    // b is in the way of a; the door is one cell too narrow for c.
    Level l = parse("level 1 time 9\nab.\n...\ncc.\ncolors 010\ndoor R 2 0 1 0 0\ndoor D 0 2 1 0 0\ndoor U 2 0 1 1 1\nend\n");
    State s = State::start(l);
    float x = 0, y = 0;
    CHECK(glide(l, s, 0, x, y, 2, 0) < 0 && x == 0, "stopped by b, at %g", x);
    CHECK(glide(l, s, 0, x, y, 0, 1) < 0 && y == 1, "down, at %g", y);
    CHECK(glide(l, s, 0, x, y, 2, 1) < 0 && x == 2, "right, at %g", x);
    CHECK(glide(l, s, 0, x, y, 2, 0) == 0, "out by the right door");
    CHECK(exitDoor(l, s, 0, 2, 0, 2) < 0, "c is too wide for the lower door");
    CHECK(exitDoor(l, s, 0, 1, 2, 0) < 0, "the upper door is still locked");
    s.gone = 1;
    CHECK(exitDoor(l, s, 0, 1, 2, 0) == 2, "and open once a block is out");
    // A gap one cell wide is found although the finger is a third of a cell off.
    Level g = parse("level 1 time 9\na..\n##.\n...\ncolors 0\ndoor L 0 2 1 0 0\nend\n");
    s = State::start(g); x = y = 0;
    glide(g, s, 0, x, y, 1.7f, 0); glide(g, s, 0, x, y, 1.7f, 2);
    CHECK(y == 2, "slipped into the gap, at %g %g", x, y);
    CHECK(glide(g, s, 0, x, y, 0, 2) == 0, "out by the left door");
    // An L keeps what stands in its corner from being swept through.
    Level c = parse("level 1 time 9\naa\nab\n..\ncolors 01\ndoor D 0 2 2 0 0\ndoor R 1 0 3 1 0\nend\n");
    s = State::start(c);
    CHECK(solve(c, 100, 3).solved, "b leaves first");
    std::vector<Level> v; std::string e;
    CHECK(!readLevels("level 1\naa\nend\nx", v, e), "bad text is refused");
}

// Plays the solution by dragging, as a finger would, and checks each move does what the solver says.
static bool replay(const Level& l, const Solution& sol, std::string& why) {
    State s = State::start(l);
    for (auto& m : sol.moves) {
        std::vector<int> from;
        auto r = reach(l, s.occupied(l, m.block), m.block, s.pos[m.block], &from);
        auto it = std::find(r.begin(), r.end(), m.to);
        if (it == r.end()) { why = "out of reach"; return false; }
        std::vector<int> path;
        for (int k = int(it - r.begin()); k >= 0; k = from[k]) path.push_back(r[k]);
        float x = float(path.back() % l.w), y = float(path.back() / l.w);
        int door = -1;
        for (auto p = path.rbegin(); p != path.rend() && door < 0; ++p) door = glide(l, s, m.block, x, y, float(*p % l.w), float(*p / l.w));
        if (door != m.door) { why = "wrong door"; return false; }
        if (door >= 0) { s.pos[m.block] = kGone; s.gone++; }
        else if (y * l.w + x != m.to) { why = "stuck on the way"; return false; }
        else s.pos[m.block] = (uint8_t)m.to;
    }
    if (s.gone != (int)l.blocks.size()) { why = "blocks remain"; return false; }
    return true;
}

int main(int argc, char** argv) {
    rules();
    std::ifstream f(argc > 1 ? argv[1] : "levels/levels.txt");
    std::stringstream ss; ss << f.rdbuf();
    std::vector<Level> pack; std::string e;
    CHECK(readLevels(ss.str(), pack, e), "%s", e.c_str());
    CHECK(!pack.empty(), "no levels");
    std::map<int, int> detours; int proven = 0;
    // The levels don't depend on each other: solve them on all cores, then check them in order.
    std::vector<Solution> sols(pack.size());
    std::vector<Feel> feels(pack.size());
    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    for (unsigned k = 0; k < std::max(1u, std::thread::hardware_concurrency()); k++)
        pool.emplace_back([&] { for (size_t i; (i = next++) < pack.size();) {
            sols[i] = solve(pack[i], kWidth, kMaxDetours);
            lookAt(pack[i], feels[i]); play(pack[i], sols[i], feels[i]);
        } });
    for (auto& t : pool) t.join();
    for (size_t i = 0; i < pack.size(); i++) {
        auto& l = pack[i];
        const Solution& s = sols[i];
        std::string why;
        CHECK(s.solved, "level %zu", i + 1);
        CHECK(replay(l, s, why), "level %zu: %s", i + 1, why.c_str());
        CHECK((int)s.moves.size() <= l.moveLimit && l.par == (int)s.moves.size(), "level %zu: %zu moves", i + 1, s.moves.size());
        int seen = 0;
        for (auto& d : l.doors) { // one door per color, no wider than its blocks need
            int need = 0;
            for (auto& b : l.blocks) if (b.color == d.color) need = std::max(need, d.horizontal() ? b.w : b.h);
            CHECK(need == d.len, "level %zu: door of color %d", i + 1, d.color);
            CHECK(!(seen >> d.color & 1), "level %zu: two doors of color %d", i + 1, d.color);
            seen |= 1 << d.color;
        }
        detours[s.detours]++; proven += s.proven;
    }
    // Players found an earlier pack all swipes and no thought: colors side by side, half the blocks
    // free from the start. Keep that from coming back.
    std::printf("levels    ready  cluster  detours  in a row  wander\n");
    const size_t ends[] = {0, 10, 25, 50, 100, 200, 350, 500};
    double before = 0;
    for (int k = 0; k < 7 && ends[k + 1] <= pack.size(); k++) {
        double ready = 0, cluster = 0, det = 0, stuck = 0, wander = 0, m = double(ends[k + 1] - ends[k]);
        for (size_t i = ends[k]; i < ends[k + 1]; i++) {
            ready += feels[i].ready / m; cluster += feels[i].cluster / m; det += sols[i].detours / m;
            stuck += feels[i].stuck / m; wander += feels[i].wander / m;
        }
        std::printf("%3zu-%-3zu  %5.0f%%  %7.2f  %7.1f  %8.1f  %6.0f\n", ends[k] + 1, ends[k + 1], 100 * ready, cluster, det, stuck, wander);
        CHECK(k == 0 || (ready < 0.25 && cluster < 1), "levels from %zu are too obvious", ends[k] + 1);
        CHECK(wander > before, "levels from %zu are no harder than those before", ends[k] + 1);
        before = wander;
    }
    std::printf("%zu levels, %d with a proven shortest solution. Detours:", pack.size(), proven);
    for (auto [d, n] : detours) std::printf(" %d:%d", d, n);
    std::printf("\nfailures: %d\n", failures);
    return failures != 0;
}
