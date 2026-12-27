#include "app.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
using namespace slip;

static const unsigned kPalette[kColors] = {0xFF3347, 0x1F7BFF, 0x2FCB4A, 0xFFC70F, 0xA848FF, 0xFF7F11, 0x18D3E6, 0xFF6FBF, 0x9A5B34, 0xF3F4FF};
static const Color kInk = rgb(0xFFFFFF), kEdge = rgb(0x1E1760), kDim = rgb(0xC9D3FF), kGo = rgb(0x35CF4B), kBlue = rgb(0x2E8BFF),
                   kSoft = rgb(0x7A5CF5), kPanel = rgb(0x5B45D6), kGold = rgb(0xFFC928), kFrame = rgb(0x6F63F2), kFloor = rgb(0x241F5C), kFloorAlt = rgb(0x2B2669);
static Color tone(int c) { return rgb(kPalette[c]); }
static Color darker(Color c, float t) { return mix(c, {.05f, 0, .18f, c.a}, t); } // shadows lean to violet
static Color lighter(Color c, float t) { return mix(c, {1, 1, 1, c.a}, t); }
static const Color kWhite{1, 1, 1, 1}, kBlack{0, 0, 0, 1};
static float popIn(float t) { t = std::clamp(t, 0.f, 1.f) - 1; return 1 + 2.7f * t * t * t + 1.7f * t * t; } // overshoots a little

// ---- progress ----

static std::string savePath() {
    char* p = SDL_GetPrefPath("Slipblocks", "Slipblocks");
    std::string s = p ? std::string(p) + "progress.txt" : "";
    SDL_free(p);
    return s;
}

bool App::init(const std::vector<Level>& pack, bool persistent) {
    levels = &pack; persist = persistent;
    for (auto& b : best) b.assign(pack.size(), 0);
    fastest.assign(pack.size(), 0);
    packId = 2166136261u;
    for (auto& l : pack) for (unsigned char c : writeLevel(l, 0)) packId = (packId ^ c) * 16777619u;
    if (persist) load();
    pageNo = (unlocked[mode] - 1) / 25;
    snd.open();
    return !pack.empty();
}
void App::quit() { save(); snd.close(); }

void App::load() {
    size_t n = 0;
    void* p = SDL_LoadFile(savePath().c_str(), &n);
    if (!p) return;
    std::istringstream in(std::string((char*)p, n));
    SDL_free(p);
    std::string key;
    unsigned madeOn = 0;
    while (in >> key) {
        if (key == "sound") in >> snd.on;
        else if (key == "symbols") in >> symbols;
        else if (key == "mode") { int m = 0; in >> m; mode = m ? Moves : Timed; }
        else if (key == "pack") in >> madeOn;
        else if (key == "seconds") { // level:time pairs up to a dash
            std::string s; int n; float t;
            while (in >> s && s != "-")
                if (SDL_sscanf(s.c_str(), "%d:%f", &n, &t) == 2 && madeOn == packId && n >= 1 && n <= (int)fastest.size()) fastest[n - 1] = t;
        }
        else if (key == "timed" || key == "moves") {
            int m = key == "moves", un = 1; std::string s;
            in >> un >> s;
            unlocked[m] = std::clamp(un, 1, (int)levels->size());
            for (size_t i = 0; i < s.size() && i < best[m].size(); i++) best[m][i] = (uint8_t)std::clamp(s[i] - '0', 0, 3);
        }
    }
}
void App::save() {
    if (!persist) return;
    std::ostringstream o;
    o << "sound " << snd.on << "\nsymbols " << symbols << "\nmode " << int(mode) << "\n";
    for (int m = 0; m < 2; m++) {
        o << (m ? "moves " : "timed ") << unlocked[m] << ' ';
        for (auto b : best[m]) o << int(b);
        o << "\n";
    }
    o << "pack " << packId << "\nseconds";
    for (size_t i = 0; i < fastest.size(); i++) if (fastest[i] > 0) o << ' ' << i + 1 << ':' << fastest[i];
    o << " -\n";
    std::string s = o.str();
    if (!SDL_SaveFile(savePath().c_str(), s.data(), s.size())) SDL_Log("Could not save progress: %s", SDL_GetError());
}

// ---- play ----

void App::start(int n, Mode m) {
    number = std::clamp(n, 0, (int)levels->size() - 1);
    mode = m; lv = &(*levels)[number];
    st = State::start(*lv);
    shown.clear();
    for (auto& b : lv->blocks) shown.push_back({(float)b.x, (float)b.y});
    doorPulse.assign(lv->doors.size(), 0);
    leaving.clear(); bits.clear(); confetti.clear(); flashes.clear(); intro = 0; shake = 0;
    held = -1; moves = 0; left = (float)lv->seconds; running = false; endT = 0; lastTick = 0;
    screen = Screen::Play;
    layout();
}

void App::layout() {
    float sw = (float)safe.w, sh = (float)safe.h;
    u = std::min(sw, sh * 0.62f) / 100;
    if (!lv) return;
    float top = 28 * u, bottom = 23 * u; // the clock; the hint and the buttons
    cell = std::min({(100 * u - 18 * u) / lv->w, (sh - top - bottom) / (lv->h + 1.2f), 17 * u});
    bx = safe.x + (sw - cell * lv->w) / 2;
    by = safe.y + top + (sh - top - bottom - cell * lv->h) / 2;
}

SDL_FPoint App::cellPoint(int i, float x, float y) const {
    auto c = lv->blocks[i].cells[0];
    return {bx + (x + c.x + .5f) * cell, by + (y + c.y + .5f) * cell};
}

void App::press(float x, float y) {
    for (int i = (int)buttons.size() - 1; i >= 0; i--) {
        auto& r = buttons[i].r;
        if (x < r.x || y < r.y || x > r.x + r.w || y > r.y + r.h) continue;
        auto act = buttons[i].act;
        snd.play(Sfx::Tap);
        buttons.clear(); // laid out again by the next frame
        act();
        return;
    }
    if (screen != Screen::Play || held >= 0) return;
    float cx = (x - bx) / cell, cy = (y - by) / cell;
    // The cell under the finger, or failing that the nearest one within reach of a fat thumb.
    float bestD = 0.45f;
    for (size_t i = 0; i < lv->blocks.size(); i++) {
        if (st.pos[i] == kGone) continue;
        int px = st.pos[i] % lv->w, py = st.pos[i] / lv->w;
        for (auto c : lv->blocks[i].cells) {
            float dx = std::max({px + c.x - cx, 0.f, cx - (px + c.x + 1)}), dy = std::max({py + c.y - cy, 0.f, cy - (py + c.y + 1)});
            float d = std::hypot(dx, dy);
            if (d < bestD) { bestD = d; held = (int)i; }
        }
    }
    if (held < 0) return;
    heldFrom = st.pos[held];
    shown[held] = {float(heldFrom % lv->w), float(heldFrom / lv->w)};
    grabX = cx - shown[held].x; grabY = cy - shown[held].y;
    running = true;
    snd.play(Sfx::Pick);
    drag(x, y);
}

void App::drag(float x, float y) {
    if (screen != Screen::Play || held < 0) return;
    auto& p = shown[held];
    int door = glide(*lv, st, held, p.x, p.y, (x - bx) / cell - grabX, (y - by) / cell - grabY);
    if (door >= 0) { int b = held; held = -1; moves++; leave(b, door, p.x, p.y); }
}

void App::release() { if (held >= 0) finishDrag(); }

void App::finishDrag() {
    int b = held; held = -1;
    int x = (int)std::lround(shown[b].x), y = (int)std::lround(shown[b].y);
    st.pos[b] = uint8_t(y * lv->w + x);
    if (st.pos[b] != heldFrom) moves++;
    snd.play(Sfx::Drop);
    int door = exitDoor(*lv, st, st.occupied(*lv, b), b, x, y);
    if (door >= 0) { if (st.pos[b] == heldFrom) moves++; leave(b, door, (float)x, (float)y); return; }
    if (mode == Moves && moves >= lv->moveLimit) lose();
}

void App::leave(int b, int door, float x, float y) {
    int before = st.gone;
    st.pos[b] = kGone; st.gone++;
    leaving.push_back({b, door, x, y, 0});
    snd.play(Sfx::Exit, 1 + 0.03f * std::min(st.gone, 16));
    bool opened = false;
    for (size_t i = 0; i < lv->doors.size(); i++)
        if (lv->doors[i].lock > before) { doorPulse[i] = 1; opened |= doorOpen(lv->doors[i], st.gone); }
    if (opened) snd.play(Sfx::Unlock);
    auto& d = lv->doors[door];
    auto& bl = lv->blocks[b];
    flashes.push_back({door, 0, false});
    for (size_t i = 0; i < lv->doors.size(); i++)
        if (lv->doors[i].lock == st.gone && lv->doors[i].lock > 0) flashes.push_back({(int)i, 0, true});
    shake = 1;
    for (int i = 0, n = 14 + 7 * (int)bl.cells.size(); i < n; i++) { // crumbs of the block, thrown out of the door
        float t = SDL_randf();
        float px = d.horizontal() ? x + t * bl.w : d.x + (d.side == Right ? 1.4f : -.4f), py = d.horizontal() ? d.y + (d.side == Down ? 1.4f : -.4f) : y + t * bl.h;
        float s = 2 + 7 * SDL_randf(), side = 6 * (SDL_randf() - .5f);
        bits.push_back({px, py, kDx[d.side] * s + (d.horizontal() ? side : 0), kDy[d.side] * s + (d.horizontal() ? 0 : side), -.25f * SDL_randf(),
                        .06f + .11f * SDL_randf(), lighter(tone(bl.color), .35f * SDL_randf()), 6 * SDL_randf(), 14 * (SDL_randf() - .5f)});
    }
    if (st.gone == (int)lv->blocks.size()) win();
    else if (mode == Moves && moves >= lv->moveLimit) lose();
}

int App::stars() const {
    if (mode == Moves) return moves <= lv->par ? 3 : moves <= lv->par + std::max(1, (lv->moveLimit - lv->par) / 2) ? 2 : 1;
    float t = left / lv->seconds;
    return t >= .5f ? 3 : t >= .25f ? 2 : 1;
}
void App::win() {
    screen = Screen::Won; endT = 0; earned = stars();
    best[mode][number] = std::max<uint8_t>(best[mode][number], (uint8_t)earned);
    float used = lv->seconds - left;
    if (mode == Timed && (fastest[number] <= 0 || used < fastest[number])) fastest[number] = used;
    unlocked[mode] = std::max(unlocked[mode], std::min(number + 2, (int)levels->size()));
    for (int i = 0; i < 110; i++) {
        float side = i % 2 ? 1.f : -1.f;
        confetti.push_back({50 - side * 52, 95 + 20 * SDL_randf(), side * (18 + 62 * SDL_randf()), -(95 + 95 * SDL_randf()), -.3f * SDL_randf(),
                            1 + 1.1f * SDL_randf(), tone(SDL_rand(8)), 6 * SDL_randf(), 12 * (SDL_randf() - .5f)});
    }
    save(); snd.play(Sfx::Win);
}
void App::lose() { screen = Screen::Lost; endT = 0; held = -1; snd.play(Sfx::Lose); }

void App::event(const SDL_Event& e) {
    switch (e.type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN: if (e.button.button == SDL_BUTTON_LEFT) press(e.button.x, e.button.y); break;
    case SDL_EVENT_MOUSE_MOTION: drag(e.motion.x, e.motion.y); break;
    case SDL_EVENT_MOUSE_BUTTON_UP: if (e.button.button == SDL_BUTTON_LEFT) release(); break;
    case SDL_EVENT_WINDOW_FOCUS_LOST: case SDL_EVENT_WILL_ENTER_BACKGROUND:
        release();
        if (screen == Screen::Play && running) screen = Screen::Paused;
        save();
        break;
    case SDL_EVENT_KEY_DOWN:
        if (e.key.repeat) break;
        if (e.key.key == SDLK_R && screen != Screen::Home) start(number, mode);
        else if (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_AC_BACK) {
            if (screen == Screen::Play) { release(); if (screen == Screen::Play) screen = Screen::Paused; }
            else if (screen == Screen::Paused) screen = Screen::Play;
            else screen = Screen::Home;
        } else if ((e.key.key == SDLK_RETURN || e.key.key == SDLK_SPACE) && screen == Screen::Won) start(number + 1, mode);
        break;
    }
}

void App::update(float dt) {
    clock += dt; endT += dt;
    if (screen == Screen::Play && mode == Timed && running) {
        left -= dt;
        if (left <= 10 && (int)std::ceil(left) != lastTick) { lastTick = (int)std::ceil(left); if (lastTick > 0) snd.play(Sfx::Tick); }
        if (left <= 0) { left = 0; lose(); }
    }
    for (auto& l : leaving) l.t += dt * 4;
    std::erase_if(leaving, [](auto& l) { return l.t >= 1; });
    for (auto& b : bits) { b.t += dt * 1.5f; b.x += b.vx * dt; b.y += b.vy * dt; b.vy += 13 * dt; b.turn += b.spin * dt; }
    for (auto& b : confetti) { b.t += dt * .4f; b.x += b.vx * dt; b.y += b.vy * dt; b.vx *= std::exp(-dt * .9f); b.vy = std::min(b.vy + 130 * dt, 38.f); b.turn += b.spin * dt; }
    std::erase_if(confetti, [](auto& b) { return b.t >= 1; });
    for (auto& f : flashes) f.t += dt * (f.unlock ? 1.6f : 2.6f);
    std::erase_if(flashes, [](auto& f) { return f.t >= 1; });
    intro = std::min(1.f, intro + dt * 1.8f);
    shake = std::max(0.f, shake - dt * 5);
    std::erase_if(bits, [](auto& b) { return b.t >= 1; });
    for (auto& p : doorPulse) p = std::max(0.f, p - dt * 2.5f);
    float k = 1 - std::exp(-dt * 28);
    for (size_t i = 0; i < shown.size(); i++) { // settle into the cell after a drag
        if ((int)i == held || st.pos[i] == kGone) continue;
        shown[i].x += (st.pos[i] % lv->w - shown[i].x) * k;
        shown[i].y += (st.pos[i] / lv->w - shown[i].y) * k;
    }
}

// ---- drawing ----

// A raised candy button: shadow, thick side, face with a light top and a gloss band.
static void candy(Draw& d, float x, float y, float w, float h, Color c, float thick) {
    float r = std::min(w, h) * .3f, e = thick * .28f;
    d.rect(x - e, y + thick * .9f, w + 2 * e, h + thick * .7f, r, fade(kBlack, .22f * c.a));
    d.rect(x, y, w, h + thick, r, darker(c, .45f));
    d.rect(x, y, w, h, r, down(lighter(c, .55f), lighter(c, .08f), y, h));
    d.rect(x + e, y + e * 1.4f, w - 2 * e, h - 2.2f * e, r - e, down(lighter(c, .16f), darker(c, .12f), y, h));
    d.rect(x + r * .55f, y + e * 2.2f, w - r * 1.1f, h * .3f, h * .15f, down(fade(kWhite, .42f * c.a), fade(kWhite, .06f * c.a), y + e * 2, h * .32f));
}

void App::button(Draw& d, float cx, float cy, float w, float h, const std::string& s, Color c, std::function<void()> act, float size) {
    candy(d, cx - w / 2, cy - h / 2, w, h, c, 1.5f * u);
    if (size <= 0) size = std::min(h * .38f, (w * .8f) / std::max(1.f, Draw::textWidth(s, 1)));
    d.title(s, cx, cy, size, kInk, darker(c, .55f));
    if (act) buttons.push_back({{cx - w / 2, cy - h / 2, w, h}, std::move(act)});
}

void App::symbol(Draw& d, int c, float x, float y, float r, Color k) {
    float w = r * .42f;
    auto ngon = [&](int n, float turn) {
        std::vector<SDL_FPoint> p;
        for (int i = 0; i < n; i++) { float a = turn + 2 * SDL_PI_F * i / n; p.push_back({x + r * std::cos(a), y + r * std::sin(a)}); }
        d.poly(p, k);
    };
    switch (c) {
    case 0: d.circle(x, y, r * .85f, k); break;
    case 1: ngon(4, SDL_PI_F / 4); break;
    case 2: ngon(3, -SDL_PI_F / 2); break;
    case 3: ngon(4, 0); break;
    case 4: d.line(x - r * .8f, y, x + r * .8f, y, w, k); d.line(x, y - r * .8f, x, y + r * .8f, w, k); break;
    case 5: d.line(x - r * .6f, y - r * .6f, x + r * .6f, y + r * .6f, w, k); d.line(x + r * .6f, y - r * .6f, x - r * .6f, y + r * .6f, w, k); break;
    case 6: d.line(x - r * .8f, y, x + r * .8f, y, w * 1.2f, k); break;
    case 7: ngon(3, SDL_PI_F / 2); break;
    case 8: d.line(x, y - r * .8f, x, y + r * .8f, w * 1.2f, k); break;
    case 9: d.line(x - r * .45f, y - r * .7f, x - r * .45f, y + r * .7f, w, k); d.line(x + r * .45f, y - r * .7f, x + r * .45f, y + r * .7f, w, k); break;
    }
}

// Light comes from above: the lower edge of every block shows its side.
void App::drawBlock(Draw& d, const Block& b, float x, float y, float lift, float scale) {
    if (scale <= 0) return;
    const float cs = cell * scale;
    float ox = bx + (x + b.w * .5f) * cell - b.w * .5f * cs, oy = by + (y + b.h * .5f) * cell - b.h * .5f * cs - lift * cs * .14f;
    auto has = [&](int cx, int cy) { for (auto c : b.cells) if (c.x == cx && c.y == cy) return true; return false; };
    // The cells joined into one piece: a tile each, bridges between neighbors, a plug in every 2x2.
    auto body = [&](float side, float top, float bottom, float dy, const Paint& c) {
        float g = side * cs, t = top * cs, m = bottom * cs, r = cs * std::max(.06f, .21f - side * .6f);
        for (auto k : b.cells) {
            float px = ox + k.x * cs, py = oy + k.y * cs + dy;
            d.rect(px + g, py + t, cs - 2 * g, cs - t - m, r, c);
            bool e = has(k.x + 1, k.y), s = has(k.x, k.y + 1);
            if (e) d.rect(px + cs / 2, py + t, cs, cs - t - m, 0, c);
            if (s) d.rect(px + g, py + cs / 2, cs - 2 * g, cs, 0, c);
            if (e && s && has(k.x + 1, k.y + 1)) d.rect(px + cs / 2, py + cs / 2, cs, cs, 0, c);
        }
    };
    auto shadow = [&](float dy, float alpha) {
        const float g = .05f * cs;
        for (auto k : b.cells) {
            float l = has(k.x - 1, k.y) ? 0 : g, r = has(k.x + 1, k.y) ? 0 : g, t = has(k.x, k.y - 1) ? 0 : g;
            d.rect(ox + k.x * cs + l, oy + k.y * cs + t + dy, cs - l - r, cs - t, 0, fade(kBlack, alpha));
        }
    };
    const Color c = tone(b.color);
    const float full = b.h * cs;
    if (lift > 0) {
        shadow(cs * .32f, .3f);
        body(-.045f, -.045f, -.045f, 0, fade(kWhite, .95f));
    } else shadow(cs * .06f, .35f);
    body(.015f, .015f, .015f, 0, down(darker(c, .42f), darker(c, .55f), oy, full));
    body(.03f, .02f, .13f, 0, down(lighter(c, .62f), lighter(c, .22f), oy, full));
    body(.075f, .07f, .165f, 0, down(lighter(c, .12f), darker(c, .1f), oy, full));
    for (auto k : b.cells) {
        float px = ox + (k.x + .5f) * cs, py = oy + (k.y + .455f) * cs, r = cs * .25f;
        if (!has(k.x, k.y - 1)) // gloss along the upper edges
            d.rect(ox + (k.x + (has(k.x - 1, k.y) ? 0 : .13f)) * cs, oy + (k.y + .085f) * cs, cs * (1 - (has(k.x - 1, k.y) ? 0 : .13f) - (has(k.x + 1, k.y) ? 0 : .13f)), cs * .055f, 0, fade(kWhite, .38f));
        d.circle(px, py + cs * .1f, r * 1.1f, fade(darker(c, .75f), .32f));                      // its shadow
        d.circle(px, py + cs * .05f, r, darker(c, .36f));                                        // the stud's side
        d.circle(px, py - cs * .015f, r, down(lighter(c, .7f), lighter(c, .15f), py - r, 2 * r)); // rim
        d.circle(px, py - cs * .012f, r * .87f, down(lighter(c, .34f), darker(c, .04f), py - r, 2 * r));
        d.rect(px - r * .5f, py - r * .74f, r, r * .34f, r * .17f, fade(kWhite, .5f));
        if (symbols) symbol(d, b.color, px, py + cs * .02f, cs * .13f, darker(c, .72f));
    }
}

void App::drawDoor(Draw& d, int i) {
    const Door& o = lv->doors[i];
    const bool open = doorOpen(o, st.gone);
    const bool wanted = open && held >= 0 && lv->blocks[held].color == o.color;
    float t = cell * .42f, pulse = doorPulse[i], g = cell * .02f;
    float x = bx + o.x * cell, y = by + o.y * cell, w = o.len * cell, h = t;
    if (o.horizontal()) { y = o.side == Up ? y - t : y + cell; x += g; w -= 2 * g; }
    else { h = w; w = t; x = o.side == Left ? x - t : x + cell; y += g; h -= 2 * g; }
    float e = pulse * cell * .07f + (wanted ? cell * (.03f + .02f * std::sin(clock * 9)) : 0);
    x -= e; y -= e; w += 2 * e; h += 2 * e;
    Color c = open ? tone(o.color) : rgb(0x9CA6C9);
    float r = cell * .1f, side = cell * .07f;
    d.rect(x - side * .4f, y + side * .6f, w + side * .8f, h + side * .9f, r, fade(kBlack, .3f));
    d.rect(x, y, w, h + side * .6f, r, darker(c, .48f));
    d.rect(x, y, w, h - side * .5f, r, down(lighter(c, .65f), lighter(c, .2f), y, h));
    d.rect(x + side * .5f, y + side * .5f, w - side, h - side * 1.6f, r * .7f, down(lighter(c, .14f + pulse * .5f), darker(c, .14f), y, h));
    if (!open) { // riveted steel
        for (int k = 0; k < 4; k++) d.circle(x + (k % 2 ? w - side * 1.7f : side * 1.7f), y + (k / 2 ? h - side * 2.3f : side * 1.7f), side * .55f, down(kWhite, darker(c, .3f), y, h));
        return;
    }
    if (symbols) {
        for (int k = 0; k < o.len; k++)
            symbol(d, o.color, o.horizontal() ? bx + (o.x + k + .5f) * cell : x + w / 2, o.horizontal() ? y + h / 2 - side * .3f : by + (o.y + k + .5f) * cell, cell * .13f, darker(c, .72f));
        return;
    }
    float bob = cell * .03f * std::sin(clock * 4), fx = (float)kDx[o.side], fy = (float)kDy[o.side], z = cell * .125f;
    float ax = x + w / 2 + fx * bob, ay = y + h / 2 - side * .3f + fy * bob;
    auto arrow = [&](float dy, Color k) {
        d.poly({{ax + fx * z, ay + fy * z + dy}, {ax - fx * z * .7f - fy * z * 1.35f, ay - fy * z * .7f + fx * z * 1.35f + dy}, {ax - fx * z * .7f + fy * z * 1.35f, ay - fy * z * .7f - fx * z * 1.35f + dy}}, k);
    };
    if (o.color == 9) arrow(0, rgb(0x6A6FA8)); // white on white would not show
    else { arrow(cell * .035f, darker(c, .6f)); arrow(0, kWhite); }
}

void App::drawCount(Draw& d, int i) {
    const Door& o = lv->doors[i];
    if (doorOpen(o, st.gone)) return;
    float half = o.len * .5f, out = .21f;
    float cx = o.horizontal() ? o.x + half : o.side == Left ? o.x - out : o.x + 1 + out;
    float cy = o.horizontal() ? (o.side == Up ? o.y - out : o.y + 1 + out) : o.y + half;
    cx = bx + cx * cell; cy = by + cy * cell;
    float r = cell * (.27f + .1f * doorPulse[i]);
    d.circle(cx, cy + r * .22f, r * 1.16f, fade(kBlack, .35f));
    d.circle(cx, cy, r * 1.16f, kEdge);
    d.circle(cx, cy, r, down(kWhite, rgb(0xC3CCF2), cy - r, 2 * r));
    std::string s = std::to_string(o.lock - st.gone);
    d.text(s, cx, cy, r * (s.size() > 1 ? .8f : 1.05f), kEdge, .25f);
}

void App::cube(Draw& d, float x, float y, float r, float turn, Color c) {
    auto quad = [&](float k, float dy) {
        std::vector<SDL_FPoint> p;
        for (int i = 0; i < 4; i++) { float a = turn + i * SDL_PI_F / 2; p.push_back({x + r * k * std::cos(a), y + dy + r * k * std::sin(a)}); }
        return p;
    };
    d.poly(quad(1.3f, r * .4f), darker(c, .45f));
    d.poly(quad(1.3f, 0), down(lighter(c, .5f), c, y - r, 2 * r));
}

void App::drawBoard(Draw& d) {
    const float keepX = bx, keepY = by;
    bx += std::sin(clock * 70) * shake * shake * cell * .035f; by += std::cos(clock * 83) * shake * shake * cell * .035f;
    const float top = by - cell, all = (lv->h + 2) * cell;
    auto cells = [&](float grow, float dy, float r, const Paint& c) {
        for (int y = 0; y < lv->h; y++) for (int x = 0; x < lv->w; x++)
            if (lv->isFloor(x, y)) d.rect(bx + x * cell - grow, by + y * cell - grow + dy, cell + 2 * grow, cell + 2 * grow, r, c);
    };
    // Pillars and slots one cell wide are solid frame: too narrow to look through.
    auto solid = [&](int x, int y) {
        return !lv->isFloor(x, y) && ((lv->isFloor(x - 1, y) && lv->isFloor(x + 1, y)) || (lv->isFloor(x, y - 1) && lv->isFloor(x, y + 1)));
    };
    auto frame = [&](float grow, float dy, float r, const Paint& c) {
        cells(grow, dy, r, c);
        for (int y = 0; y < lv->h; y++) for (int x = 0; x < lv->w; x++)
            if (solid(x, y)) d.rect(bx + x * cell - grow, by + y * cell - grow + dy, cell + 2 * grow, cell + 2 * grow, r, c);
    };
    // A raised frame around a sunken floor.
    frame(cell * .42f, cell * .17f, cell * .3f, down(darker(kFrame, .5f), darker(kFrame, .62f), top, all));
    frame(cell * .42f, 0, cell * .3f, down(lighter(kFrame, .6f), lighter(kFrame, .3f), top, all));
    frame(cell * .375f, cell * .015f, cell * .26f, down(lighter(kFrame, .12f), darker(kFrame, .16f), top, all));
    cells(cell * .07f, -cell * .02f, cell * .1f, darker(kFrame, .5f));
    cells(cell * .035f, 0, cell * .07f, kFloor);
    for (int y = 0; y < lv->h; y++) for (int x = 0; x < lv->w; x++) {
        if (!lv->isFloor(x, y)) continue;
        float px = bx + x * cell, py = by + y * cell;
        d.rect(px + cell * .04f, py + cell * .04f, cell * .92f, cell * .92f, cell * .13f, (x + y) % 2 ? kFloor : kFloorAlt);
        d.circle(px + cell * .5f, py + cell * .5f, cell * .2f, fade(kBlack, .16f)); // sockets
        d.circle(px + cell * .5f, py + cell * .525f, cell * .18f, fade(kWhite, .05f));
        if (!lv->isFloor(x, y - 1)) d.rect(px, py, cell, cell * .34f, 0, down(fade(kBlack, .42f), fade(kBlack, 0), py, cell * .34f));
        if (!lv->isFloor(x - 1, y)) d.rect(px, py, cell * .2f, cell, 0, Paint(fade(kBlack, .25f), fade(kBlack, 0), px, 0, px + cell * .2f, 0));
    }
    for (size_t i = 0; i < lv->doors.size(); i++) drawDoor(d, (int)i);

    for (auto& l : leaving) { // slides out, cut off at the door line
        const Door& o = lv->doors[l.door];
        const Block& b = lv->blocks[l.block];
        float ease = l.t * l.t * (3 - 2 * l.t), far = (o.horizontal() ? b.h : b.w) + .3f;
        SDL_FRect r{0, 0, (float)W, (float)H};
        if (o.side == Up) { r.y = by + o.y * cell; r.h = H - r.y; }
        if (o.side == Down) r.h = by + (o.y + 1) * cell;
        if (o.side == Left) { r.x = bx + o.x * cell; r.w = W - r.x; }
        if (o.side == Right) r.w = bx + (o.x + 1) * cell;
        d.clip(&r);
        drawBlock(d, b, l.x + kDx[o.side] * far * ease, l.y + kDy[o.side] * far * ease, 0);
        d.clip(nullptr);
    }
    for (size_t i = 0; i < lv->blocks.size(); i++)
        if ((int)i != held && st.pos[i] != kGone) {
            float late = .5f * (lv->blocks[i].x + lv->blocks[i].y) / (lv->w + lv->h); // dealt from the upper left
            drawBlock(d, lv->blocks[i], shown[i].x, shown[i].y, 0, intro >= 1 ? 1 : popIn((intro - late) * 2));
        }
    for (size_t i = 0; i < lv->doors.size(); i++) drawCount(d, (int)i);
    if (held >= 0) drawBlock(d, lv->blocks[held], shown[held].x, shown[held].y, 1);
    drawLights(d);
    for (auto& b : bits) {
        float k = std::min(1.f, 2 * (1 - b.t));
        cube(d, bx + b.x * cell, by + b.y * cell, b.size * cell * k, b.turn, b.c);
    }
    bx = keepX; by = keepY;
}

void App::drawLights(Draw& d) {
    if (flashes.empty()) return;
    d.light(true);
    for (auto& f : flashes) {
        const Door& o = lv->doors[f.door];
        float a = (1 - f.t) * (1 - f.t), len = o.len * cell, fx = (float)kDx[o.side], fy = (float)kDy[o.side];
        float cx = bx + (o.x + .5f + (o.horizontal() ? (o.len - 1) * .5f : 0) + fx * .7f) * cell;
        float cy = by + (o.y + .5f + (o.horizontal() ? 0 : (o.len - 1) * .5f) + fy * .7f) * cell;
        Color c = lighter(tone(o.color), .25f);
        d.glow(cx, cy, len * .5f + cell * (.8f + f.t), fade(c, .8f * a));
        if (f.unlock) { // sparks in a ring
            for (int i = 0; i < 12; i++) {
                float g = i * SDL_PI_F / 6, r0 = cell * (.4f + 1.3f * f.t), r1 = r0 + cell * .35f * (1 - f.t);
                d.line(cx + r0 * std::cos(g), cy + r0 * std::sin(g), cx + r1 * std::cos(g), cy + r1 * std::sin(g), cell * .08f, fade(kWhite, a));
            }
            continue;
        }
        // A beam that widens on its way out.
        float reach = cell * 2.4f, h0 = len * .46f, h1 = len * .46f + cell * .7f;
        SDL_FPoint p[4] = {{cx - fy * h0, cy + fx * h0}, {cx + fy * h0, cy - fx * h0}, {cx + fx * reach + fy * h1, cy + fy * reach - fx * h1}, {cx + fx * reach - fy * h1, cy + fy * reach + fx * h1}};
        d.poly({p[0], p[1], p[2], p[3]}, Paint(fade(c, .75f * a), fade(c, 0), cx, cy, cx + fx * reach, cy + fy * reach));
    }
    d.light(false);
}

void App::drawBackground(Draw& d) {
    const float w = (float)W, h = (float)H;
    d.rect(-2, -2, w + 4, h * .55f + 3, 0, down(rgb(0x35B6FF), rgb(0x5A6BFA), 0, h * .55f));
    d.rect(-2, h * .55f, w + 4, h * .45f + 4, 0, down(rgb(0x5A6BFA), rgb(0x7B35DC), h * .55f, h * .45f));
    d.light(true);
    for (int i = 0; i < 12; i++) { // slow bubbles of light
        float k = i * .618034f, x = std::fmod(k, 1.f) * w, sp = .012f + .01f * std::fmod(k * 7, 1.f);
        float y = h * (1.15f - 1.3f * std::fmod(std::fmod(k * 3.7f, 1.f) + clock * sp, 1.f)), r = u * (5 + 11 * std::fmod(k * 5.3f, 1.f));
        d.circle(x + 3 * u * std::sin(clock * .3f + i), y, r, fade(kWhite, .045f));
    }
    d.glow(w / 2, h * .42f, h * .5f, {.35f, .45f, .9f, .28f});
    d.light(false);
}

static std::string mmss(float t) {
    int s = (int)std::ceil(t);
    return std::to_string(s / 60) + ":" + (s % 60 < 10 ? "0" : "") + std::to_string(s % 60);
}

void App::drawHud(Draw& d) {
    float cx = safe.x + safe.w / 2.f, y = safe.y + 8 * u;
    d.title("LEVEL " + std::to_string(number + 1), cx, y - u, 5 * u, kInk, kEdge);
    bool hard = number + 1 > 10 && (number + 1) % 10 == 0;
    std::string s = mode == Timed ? mmss(left) : std::to_string(std::max(0, lv->moveLimit - moves));
    bool low = mode == Timed ? left <= 10 : lv->moveLimit - moves <= 3;
    float yy = y + 13 * u;
    yy -= 2 * u;
    float beat = low && running ? .6f * u * std::max(0.f, std::sin(clock * 9)) : 0;
    d.rect(cx - 16 * u - beat, yy - 5 * u - beat, 32 * u + 2 * beat, 10 * u + 2 * beat, 4.6f * u, lighter(kFrame, .35f));
    d.rect(cx - 15.2f * u - beat, yy - 4.2f * u - beat, 30.4f * u + 2 * beat, 8.4f * u + 2 * beat, 4 * u, low ? down(rgb(0xC81E3C), rgb(0xFF4A55), yy - 4 * u, 8 * u) : down(rgb(0x1B1552), rgb(0x322A85), yy - 4 * u, 8 * u));
    if (mode == Timed) { // a small clock whose hand follows the time
        float kx = cx - 9.2f * u, a = -SDL_PI_F / 2 - 2 * SDL_PI_F * left / lv->seconds;
        d.circle(kx, yy, 2.5f * u, kGold); d.circle(kx, yy, 1.8f * u, kWhite);
        d.line(kx, yy, kx + 1.2f * u * std::cos(a), yy + 1.2f * u * std::sin(a), .55f * u, kEdge);
        d.text(s, cx + 3 * u, yy, 4.6f * u, kInk, .24f);
    } else { d.text(s, cx - 7 * u, yy, 4.6f * u, kInk, .24f); d.text("MOVES", cx + 5 * u, yy, 2.3f * u, kDim, .22f); }
    if (hard) {
        d.rect(cx - 7.5f * u, yy + 4 * u, 15 * u, 5 * u, 2.3f * u, darker(rgb(0xFF3347), .4f));
        d.rect(cx - 7.5f * u, yy + 4 * u, 15 * u, 4.4f * u, 2.2f * u, down(rgb(0xFF6B6B), rgb(0xE8203C), yy + 4 * u, 4.4f * u));
        d.text("HARD", cx, yy + 6.2f * u, 2.3f * u, kInk, .24f);
    }
    button(d, cx - 41 * u, y, 11 * u, 10 * u, "<", kSoft, [this] { openHome(number / 25); }, 4 * u);
    button(d, cx + 41 * u, y, 11 * u, 10 * u, "", kSoft, [this] { if (screen == Screen::Play) { release(); if (screen == Screen::Play) screen = Screen::Paused; } });
    d.line(cx + 39.3f * u, y - 1.8f * u, cx + 39.3f * u, y + 1.8f * u, 1.4f * u, kWhite);
    d.line(cx + 42.7f * u, y - 1.8f * u, cx + 42.7f * u, y + 1.8f * u, 1.4f * u, kInk);

    float by2 = safe.y + safe.h - 8 * u;
    button(d, cx - 23 * u, by2, 40 * u, 10 * u, "RESTART", kSoft, [this] { start(number, mode); }, 3.2f * u);
    button(d, cx + 23 * u, by2, 40 * u, 10 * u, symbols ? "SYMBOLS ON" : "SYMBOLS OFF", symbols ? kBlue : kSoft, [this] { symbols = !symbols; save(); }, 3.2f * u);
    if (number == 0 && moves == 0 && screen == Screen::Play)
        d.text("DRAG EACH BLOCK TO ITS COLOR", cx, by2 - 10.5f * u, 3 * u, kInk, .22f);
    else if (screen == Screen::Play && moves == 0) {
        for (auto& o : lv->doors) if (o.lock > 0) { d.text("GRAY DOORS COUNT BLOCKS OUT", cx, by2 - 10.5f * u, 3 * u, kInk, .22f); break; }
    }
}

static void star(Draw& d, float x, float y, float r, const Paint& c) {
    for (int i = 0; i < 5; i++) {
        float a = -SDL_PI_F / 2 + i * 2 * SDL_PI_F / 5, s = SDL_PI_F / 5;
        d.poly({{x + r * std::cos(a), y + r * std::sin(a)}, {x + r * .5f * std::cos(a + s), y + r * .5f * std::sin(a + s)}, {x, y}, {x + r * .5f * std::cos(a - s), y + r * .5f * std::sin(a - s)}}, c);
    }
    d.circle(x, y, r * .3f, c);
}

void App::drawOverlay(Draw& d) {
    if (screen == Screen::Play) return;
    float delay = screen == Screen::Paused ? 0 : .35f, a = std::clamp((endT - delay) * 5, 0.f, 1.f);
    if (screen == Screen::Paused) a = 1;
    if (a <= 0) return;
    buttons.clear(); // only the panel takes taps
    d.rect(0, 0, (float)W, (float)H, 0, fade(rgb(0x140A45), .66f * a));
    if (a < 1) return;
    float cx = safe.x + safe.w / 2.f, cy = safe.y + safe.h / 2.f;
    if (screen == Screen::Won) { // turning rays behind the panel
        d.light(true);
        for (int i = 0; i < 12; i++) {
            float g = clock * .25f + i * SDL_PI_F / 6, r = 95 * u, w = .13f;
            d.poly({{cx, cy}, {cx + r * std::cos(g - w), cy + r * std::sin(g - w)}, {cx + r * std::cos(g + w), cy + r * std::sin(g + w)}}, Paint(rgb(0x8F7BFF, .42f), rgb(0x8F7BFF, 0), cx, cy, cx + r * std::cos(g), cy + r * std::sin(g)));
        }
        d.light(false);
    }
    // Confetti flies behind the panel, so it never hides the text.
    for (auto& b : confetti) cube(d, cx + (b.x - 50) * u, cy + (b.y - 50) * u, b.size * u * std::min(1.f, 4 * (1 - b.t)), b.turn, b.c);
    d.rect(cx - 41.5f * u, cy - 36 * u, 83 * u, 76.5f * u, 8.5f * u, fade(kBlack, .3f));
    d.rect(cx - 41 * u, cy - 37 * u, 82 * u, 76 * u, 8 * u, darker(kPanel, .5f));
    d.rect(cx - 41 * u, cy - 37 * u, 82 * u, 74 * u, 8 * u, down(lighter(kPanel, .6f), lighter(kPanel, .25f), cy - 37 * u, 74 * u));
    d.rect(cx - 39.8f * u, cy - 35.8f * u, 79.6f * u, 71.6f * u, 7 * u, down(rgb(0x7D68F5), rgb(0x4A35BE), cy - 36 * u, 72 * u));
    auto again = [this] { start(number, mode); };
    auto home = [this] { openHome(number / 25); };
    if (screen == Screen::Won) {
        d.title("CLEARED!", cx, cy - 25 * u, 7 * u, kInk, kEdge);
        for (int i = 0; i < 3; i++) {
            float x = cx + (i - 1) * 21 * u, y = cy - 7.5f * u - (i == 1 ? 2.5f * u : 0), k = popIn((endT - .55f - i * .22f) * 4);
            star(d, x, y + .8f * u, 9.4f * u, rgb(0x33238F)); star(d, x, y, 8 * u, rgb(0x2A1D78));
            if (i >= earned || endT < .55f + i * .22f) continue;
            d.light(true); d.glow(x, y, 17 * u * k, {.5f, .36f, .08f, .8f}); d.light(false);
            star(d, x, y + 1.1f * u, 9.4f * u * k, rgb(0xB35A00)); star(d, x, y, 9.4f * u * k, rgb(0xFFF0A0)); star(d, x, y + .2f * u, 7.9f * u * k, down(rgb(0xFFDB3B), rgb(0xFFA914), y - 8 * u, 15 * u));
        }
        d.text(mode == Timed ? mmss(left) + " LEFT" : std::to_string(moves) + " MOVES, BEST " + std::to_string(std::min(lv->par, moves)), cx, cy + 6 * u, 3 * u, kInk, .22f);
        if (number + 1 < (int)levels->size()) button(d, cx, cy + 16 * u, 60 * u, 12 * u, "NEXT", kGo, [this] { start(number + 1, mode); }, 4.4f * u);
        button(d, cx - 16 * u, cy + 29 * u, 28 * u, 9 * u, "AGAIN", kSoft, again, 3 * u);
        button(d, cx + 16 * u, cy + 29 * u, 28 * u, 9 * u, "LEVELS", kSoft, home, 3 * u);
    } else if (screen == Screen::Lost) {
        d.title(mode == Timed ? "TIME'S UP" : "NO MOVES", cx, cy - 23 * u, 7 * u, kInk, kEdge);
        int n = (int)lv->blocks.size() - st.gone;
        d.text(std::to_string(n) + (n == 1 ? " BLOCK LEFT" : " BLOCKS LEFT"), cx, cy - 9 * u, 3.6f * u, kInk, .22f);
        button(d, cx, cy + 8 * u, 60 * u, 12 * u, "TRY AGAIN", kGo, again, 4.4f * u);
        button(d, cx, cy + 24 * u, 60 * u, 10 * u, "LEVELS", kSoft, home, 3.4f * u);
    } else {
        d.title("PAUSED", cx, cy - 25 * u, 7 * u, kInk, kEdge);
        button(d, cx, cy - 9 * u, 60 * u, 12 * u, "RESUME", kGo, [this] { screen = Screen::Play; }, 4.4f * u);
        button(d, cx, cy + 6 * u, 60 * u, 10 * u, snd.on ? "SOUND ON" : "SOUND OFF", kSoft, [this] { snd.on = !snd.on; save(); }, 3.4f * u);
        button(d, cx, cy + 20 * u, 60 * u, 10 * u, "LEVELS", kSoft, home, 3.4f * u);
    }
}

void App::drawHome(Draw& d) {
    float cx = safe.x + safe.w / 2.f, y = safe.y + 13 * u;
    const std::string name = "SLIPBLOCKS"; // each letter on a brick of its own
    for (size_t i = 0; i < name.size(); i++) {
        float lx = cx + (i - 4.5f) * 9.5f * u, ly = y + .9f * u * std::sin(clock * 2.2f + i * .6f);
        candy(d, lx - 4.5f * u, ly - 6 * u, 9 * u, 12 * u, tone((int[]){0, 5, 3, 2, 6, 1, 4, 7, 0, 5}[i]), 1.5f * u);
        d.title(name.substr(i, 1), lx, ly, 5.6f * u, kInk, darker(tone((int[]){0, 5, 3, 2, 6, 1, 4, 7, 0, 5}[i]), .55f));
    }
    y += 16 * u;
    auto tab = [&](Mode m, float x, const char* s) {
        button(d, x, y, 42 * u, 11 * u, s, mode == m ? kBlue : kSoft, [this, m] { mode = m; pageNo = (unlocked[m] - 1) / 25; save(); }, 3.4f * u);
    };
    tab(Timed, cx - 23 * u, "TIMED"); tab(Moves, cx + 23 * u, "MOVES");
    y += 15 * u;
    int total = (int)levels->size(), pages = (total + 24) / 25;
    pageNo = std::clamp(pageNo, 0, pages - 1);
    float room = safe.y + safe.h - 17 * u - y, step = std::min(18 * u, room / 5);
    for (int i = 0; i < 25 && pageNo * 25 + i < total; i++) {
        int n = pageNo * 25 + i;
        float x = cx + (i % 5 - 2) * 18 * u, yy = y + (i / 5 + .5f) * step, s = std::min(15.5f * u, step * .88f);
        bool openLevel = n < unlocked[mode], hard = n >= 10 && (n + 1) % 10 == 0;
        Color c = !openLevel ? rgb(0x5148B8) : n == unlocked[mode] - 1 ? kGo : hard ? rgb(0xFF4658) : kBlue;
        if (openLevel) {
            float grow = n == unlocked[mode] - 1 ? .5f * u * (1 + std::sin(clock * 4)) : 0;
            candy(d, x - s / 2 - grow, yy - s / 2 - grow, s + 2 * grow, s + 2 * grow, c, 1.3f * u);
            d.title(std::to_string(n + 1), x, yy - s * .1f, s * .28f, kInk, darker(c, .55f));
        } else {
            d.rect(x - s / 2, yy - s / 2, s, s, s * .28f, fade(kEdge, .3f));
            d.text(std::to_string(n + 1), x, yy, s * .28f, rgb(0xA9B4FF), .22f);
        }
        if (openLevel) {
            for (int k = 0; k < 3; k++) star(d, x + (k - 1) * s * .26f, yy + s * .28f, s * .12f, k < best[mode][n] ? Paint(kGold) : Paint(darker(c, .45f)));
            buttons.push_back({{x - s / 2, yy - s / 2, s, s}, [this, n] { start(n, mode); }});
        }
    }
    float yb = safe.y + safe.h - 9 * u;
    if (pageNo > 0) button(d, cx - 36 * u, yb, 18 * u, 11 * u, "<", kSoft, [this] { pageNo--; }, 4 * u);
    if (pageNo < pages - 1) button(d, cx + 36 * u, yb, 18 * u, 11 * u, ">", kSoft, [this] { pageNo++; }, 4 * u);
    d.text(std::to_string(pageNo * 25 + 1) + " - " + std::to_string(std::min(total, pageNo * 25 + 25)), cx, yb, 3.4f * u, kInk, .22f);
}

void App::render(SDL_Renderer* r, int w, int h, SDL_Rect s) {
    W = w; H = h; safe = s;
    layout();
    buttons.clear();
    Draw d(r);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    drawBackground(d);
    if (screen == Screen::Home) drawHome(d);
    else {
        drawBoard(d); drawHud(d);
        if (screen == Screen::Play && mode == Timed && running && left <= 10) { // the edges redden with each second
            float a = .5f * (left - std::floor(left)), e = 14 * u;
            Color c = rgb(0xFF1430, a), z = rgb(0xFF1430, 0);
            d.rect(0, 0, e, (float)H, 0, Paint(c, z, 0, 0, e, 0)); d.rect(W - e, 0, e, (float)H, 0, Paint(c, z, (float)W, 0, W - e, 0));
            d.rect(0, 0, (float)W, e, 0, down(c, z, 0, e)); d.rect(0, H - e, (float)W, e, 0, down(z, c, H - e, e));
        }
        drawOverlay(d);
    }
    d.flush();
}

void App::renderIcon(SDL_Renderer* r, int size) {
    std::vector<Level> one; std::string err;
    readLevels("level 1\naab\nacb\n.cc\ncolors 063\ndoor R 2 0 2 3 0\nend\n", one, err);
    levels = &one;
    W = H = size; safe = {0, 0, size, size};
    start(0, Timed);
    intro = 1; clock = 0;
    cell = size / 3.7f; bx = by = (size - 3 * cell) / 2; // the frame runs off the edges: iOS rounds the corners
    Draw d(r);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    drawBackground(d);
    drawBoard(d);
    d.flush();
    levels = nullptr; lv = nullptr;
}
