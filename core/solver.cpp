#include "solver.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace slip {

std::vector<int> reach(const Level& l, Mask occ, int i, int start, std::vector<int>* from) {
    std::vector<int> q{start};
    if (from) *from = {-1};
    Mask seen = Mask(1) << start;
    for (size_t k = 0; k < q.size(); k++) {
        int x = q[k] % l.w, y = q[k] / l.w;
        for (int d = 0; d < 4; d++) {
            int nx = x + kDx[d], ny = y + kDy[d];
            if (nx < 0 || ny < 0 || nx >= l.w || ny >= l.h) continue;
            int n = ny * l.w + nx;
            if ((seen >> n & 1) || !fits(l, occ, i, nx, ny)) continue;
            seen |= Mask(1) << n;
            q.push_back(n);
            if (from) from->push_back((int)k);
        }
    }
    return q;
}

namespace {
struct Node {
    State s;
    int parent = -1;
    int freedom = 0;
    int waves = 0;
    std::vector<Move> moves; // since the parent
};

// Takes out all that can leave, until nothing can. Leaves `freedom` = positions within reach.
void drain(const Level& l, Node& n) {
    for (;;) {
        n.freedom = 0;
        bool any = false;
        for (int i = 0; i < (int)l.blocks.size(); i++) {
            if (n.s.pos[i] == kGone) continue;
            Mask occ = n.s.occupied(l, i);
            auto r = reach(l, occ, i, n.s.pos[i]);
            n.freedom += (int)r.size() - 1;
            for (int p : r) {
                int d = exitDoor(l, n.s, occ, i, p % l.w, p / l.w);
                if (d < 0) continue;
                n.moves.push_back({i, p, d});
                n.s.pos[i] = kGone;
                n.s.gone++;
                any = true;
                break;
            }
        }
        if (!any) return;
        n.waves++;
    }
}

struct Hash {
    size_t operator()(const std::vector<uint8_t>& v) const {
        uint64_t h = 1469598103934665603ull;
        for (auto b : v) h = (h ^ b) * 1099511628211ull;
        return size_t(h ^ (h >> 29));
    }
};
} // namespace

Solution solve(const Level& l, int width, int maxDetours) {
    Solution out;
    const int nb = (int)l.blocks.size();
    // Twins (same shape and color) are interchangeable: states that only swap them are the same.
    std::vector<int> twin(nb, -1);
    for (int i = 0; i < nb; i++)
        for (int j = i - 1; j >= 0; j--)
            if (l.blocks[i].mask == l.blocks[j].mask && l.blocks[i].color == l.blocks[j].color) { twin[i] = j; break; }
    auto key = [&](const State& s) {
        auto k = s.pos;
        for (int i = 0; i < nb; i++)
            for (int j = i; twin[j] >= 0 && k[j] < k[twin[j]]; j = twin[j]) std::swap(k[j], k[twin[j]]);
        return k;
    };

    std::vector<std::vector<Node>> layers(1);
    std::unordered_set<std::vector<uint8_t>, Hash> seen;
    Node root; root.s = State::start(l);
    drain(l, root);
    seen.insert(key(root.s));
    layers[0].push_back(std::move(root));
    bool cut = false;
    for (int depth = 0;; depth++) {
        auto& cur = layers[depth];
        for (int k = 0; k < (int)cur.size(); k++) {
            if (cur[k].s.gone != nb) continue;
            out.solved = true; out.proven = !cut; out.detours = depth;
            std::vector<const Node*> path;
            for (int d = depth, i = k; d >= 0; d--) { path.push_back(&layers[d][i]); i = layers[d][i].parent; }
            for (auto it = path.rbegin(); it != path.rend(); ++it) {
                out.waves += (*it)->waves;
                out.moves.insert(out.moves.end(), (*it)->moves.begin(), (*it)->moves.end());
            }
            return out;
        }
        if (depth == maxDetours) return out;
        std::vector<Node> next;
        bool done = false;
        for (int k = 0; k < (int)cur.size() && !done; k++)
            for (int i = 0; i < nb && !done; i++) {
                const State& s = cur[k].s;
                if (s.pos[i] == kGone) continue;
                auto r = reach(l, s.occupied(l, i), i, s.pos[i]);
                for (size_t q = 1; q < r.size(); q++) {
                    Node n; n.s = s; n.parent = k;
                    n.s.pos[i] = (uint8_t)r[q];
                    if (!seen.insert(key(n.s)).second) continue;
                    n.moves.push_back({i, r[q], -1});
                    drain(l, n);
                    if (n.s.gone != s.gone && !seen.insert(key(n.s)).second) continue;
                    done = n.s.gone == nb;
                    next.push_back(std::move(n));
                    if (done) break;
                }
            }
        if (next.empty()) return out;
        if ((int)next.size() > width && !done) {
            cut = true;
            std::stable_sort(next.begin(), next.end(), [](const Node& a, const Node& b) {
                return a.s.gone != b.s.gone ? a.s.gone > b.s.gone : a.freedom > b.freedom;
            });
            next.resize(width);
        }
        layers.push_back(std::move(next));
    }
}

void lookAt(const Level& l, Feel& f) {
    const int nb = (int)l.blocks.size();
    std::vector<int> own(l.w * l.h, -1), per(kColors, 0);
    for (int i = 0; i < nb; i++) {
        auto& b = l.blocks[i];
        per[b.color]++;
        for (auto c : b.cells) own[(b.y + c.y) * l.w + b.x + c.x] = i;
    }
    int same = 0, all = 0;
    for (int y = 0; y < l.h; y++) for (int x = 0; x < l.w; x++) for (int k : {Right, Down}) {
        int nx = x + kDx[k], ny = y + kDy[k];
        if (nx >= l.w || ny >= l.h) continue;
        int a = own[y * l.w + x], b = own[ny * l.w + nx];
        if (a < 0 || b < 0 || a == b) continue;
        all++; same += l.blocks[a].color == l.blocks[b].color;
    }
    double chance = 0;
    for (int c : per) chance += c * (c - 1.0);
    chance /= std::max(1.0, nb * (nb - 1.0));
    f.cluster = chance > 0 && all ? double(same) / all / chance : 1;
    Node n; n.s = State::start(l);
    drain(l, n);
    f.ready = double(n.s.gone) / nb;
}

void play(const Level& l, const Solution& sol, Feel& f) {
    f.stuck = 0;
    int run = 0;
    for (auto& m : sol.moves) { run = m.door < 0 ? run + 1 : 0; f.stuck = std::max(f.stuck, run); }
    uint64_t seed = 77;
    auto rnd = [&](size_t n) { seed = seed * 6364136223846793005ull + 1442695040888963407ull; return size_t(seed >> 33) % n; };
    const int nb = (int)l.blocks.size(), kRuns = 10;
    Node first; first.s = State::start(l);
    drain(l, first);
    double sum = 0;
    for (int k = 0; k < kRuns; k++) {
        Node n = first;
        int steps = 0, last = -1;
        while (n.s.gone < nb && steps < kWanderMax) {
            steps++;
            bool moved = false;
            for (int tries = 0; tries < 60 && !moved; tries++) { // any block but the one just moved
                int i = (int)rnd(nb);
                if (n.s.pos[i] == kGone || (i == last && tries < 40)) continue;
                auto r = reach(l, n.s.occupied(l, i), i, n.s.pos[i]);
                if (r.size() < 2) continue;
                n.s.pos[i] = (uint8_t)r[1 + rnd(r.size() - 1)];
                last = i; moved = true;
            }
            n.moves.clear();
            drain(l, n);
        }
        sum += std::log(1.0 + steps);
    }
    f.wander = std::exp(sum / kRuns) - 1;
}

} // namespace slip
