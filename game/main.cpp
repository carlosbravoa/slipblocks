#define SDL_MAIN_USE_CALLBACKS 1
#include "app.hpp"
#include "pack.hpp"
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <cstdlib>

// Options for development:
//   --level N [--moves]      straight into a level
//   --page N                 the level list at a page
//   --symbols                a sign on every color
//   --solve K                make the first K moves of the level's solution, by dragging
//   --snapshot F.bmp         save a picture and quit (nothing is saved to the progress file)
//   --after S                seconds between the last move and the picture
//   --log-clicks             say where clicks arrive
//   --hold                   with a block picked up
//   --bench                  time spent preparing a frame, then quit
//   --icon F.png             draw the app icon and quit
//   --mac-icon F.png         the same with the rounded shape and margins of Mac icons
//   --size WxH               window size
struct Host {
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    App app;
    std::vector<slip::Level> pack;
    Uint64 last = 0;
    std::string snapshot;
    int frames = 0;
    float after = 1.6f;
    bool logClicks = false, down = false; // down: the left button, on a Mac
};

static void view(Host& h, int& w, int& ht, SDL_Rect& safe) {
    SDL_GetRenderOutputSize(h.ren, &w, &ht);
    safe = {0, 0, w, ht};
    SDL_Rect a; int ww = 0, wh = 0;
    if (SDL_GetWindowSafeArea(h.win, &a) && SDL_GetWindowSize(h.win, &ww, &wh) && ww > 0 && wh > 0) {
        float kx = float(w) / ww, ky = float(ht) / wh;
        safe = {int(a.x * kx), int(a.y * ky), int(a.w * kx), int(a.h * ky)};
    }
}

// Sends a pointer event the way the system would: in window coordinates, converted on arrival.
static void point(Host& h, Uint32 type, SDL_FPoint px) {
    SDL_Event e{};
    float x, y;
    SDL_RenderCoordinatesToWindow(h.ren, px.x, px.y, &x, &y);
    e.type = type;
    if (type == SDL_EVENT_MOUSE_MOTION) { e.motion.windowID = SDL_GetWindowID(h.win); e.motion.x = x; e.motion.y = y; }
    else { e.button.windowID = SDL_GetWindowID(h.win); e.button.button = SDL_BUTTON_LEFT; e.button.x = x; e.button.y = y; }
    SDL_ConvertEventToRenderCoordinates(h.ren, &e);
    h.app.event(e);
}

static void play(Host& h, int count) {
    App& app = h.app;
    auto sol = slip::solve(app.level(), slip::kWidth, slip::kMaxDetours);
    for (int i = 0; i < count && i < (int)sol.moves.size(); i++) {
        auto m = sol.moves[i];
        std::vector<int> from;
        int w = app.level().w;
        auto r = slip::reach(app.level(), app.state().occupied(app.level(), m.block), m.block, app.state().pos[m.block], &from);
        std::vector<int> path;
        for (int k = int(std::find(r.begin(), r.end(), m.to) - r.begin()); k >= 0; k = from[k]) path.push_back(r[k]);
        auto at = [&](int c) { return app.cellPoint(m.block, float(c % w), float(c / w)); };
        auto p = at(path.back()); point(h, SDL_EVENT_MOUSE_BUTTON_DOWN, p);
        for (auto it = path.rbegin(); it != path.rend(); ++it) { p = at(*it); point(h, SDL_EVENT_MOUSE_MOTION, p); }
        point(h, SDL_EVENT_MOUSE_BUTTON_UP, p);
        if (i + 1 < count) for (int k = 0; k < 40; k++) app.update(1 / 60.f);
    }
}

// 824 of 1024 pixels, corners rounded, the rest transparent.
static SDL_Surface* macShape(SDL_Surface* full) {
    const int size = 1024, inner = 824;
    const float r = 185, half = inner / 2.f;
    SDL_Surface* small = SDL_ScaleSurface(full, inner, inner, SDL_SCALEMODE_LINEAR);
    SDL_Surface* out = SDL_CreateSurface(size, size, SDL_PIXELFORMAT_RGBA32);
    if (!small || !out) return nullptr;
    for (int y = 0; y < inner; y++) for (int x = 0; x < inner; x++) {
        Uint8 cr, cg, cb;
        SDL_ReadSurfacePixel(small, x, y, &cr, &cg, &cb, nullptr);
        float dx = std::max(0.f, SDL_fabsf(x + .5f - half) - (half - r)), dy = std::max(0.f, SDL_fabsf(y + .5f - half) - (half - r));
        float a = std::clamp(r + .5f - SDL_sqrtf(dx * dx + dy * dy), 0.f, 1.f);
        SDL_WriteSurfacePixel(out, x + (size - inner) / 2, y + (size - inner) / 2, cr, cg, cb, Uint8(a * 255));
    }
    return out;
}

SDL_AppResult SDL_AppInit(void** state, int argc, char** argv) {
    auto* h = new Host; *state = h;
    int level = 0, page = -1, solve = 0, w = 540, ht = 1000;
    bool moves = false, symbols = false, hold = false, bench = false;
    std::string icon;
    bool macIcon = false;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto val = [&] { return i + 1 < argc ? argv[++i] : "0"; };
        if (a == "--level") level = std::atoi(val());
        else if (a == "--page") page = std::atoi(val());
        else if (a == "--moves") moves = true;
        else if (a == "--symbols") symbols = true;
        else if (a == "--solve") solve = std::atoi(val());
        else if (a == "--snapshot") h->snapshot = val();
        else if (a == "--after") h->after = (float)std::atof(val());
        else if (a == "--icon") icon = val();
        else if (a == "--mac-icon") { icon = val(); macIcon = true; }
        else if (a == "--bench") bench = true;
        else if (a == "--hold") hold = true;
        else if (a == "--log-clicks") h->logClicks = true;
        else if (a == "--size") SDL_sscanf(val(), "%dx%d", &w, &ht);
    }
    if (!icon.empty()) {
        SDL_Window* win; SDL_Renderer* ren;
        if (!SDL_Init(SDL_INIT_VIDEO) || !SDL_CreateWindowAndRenderer("icon", 64, 64, SDL_WINDOW_HIDDEN, &win, &ren)) return SDL_APP_FAILURE;
        SDL_SetRenderTarget(ren, SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, 2048, 2048));
        h->app.renderIcon(ren, 2048);
        SDL_Surface* big = SDL_RenderReadPixels(ren, nullptr);
        SDL_Surface* s = big ? SDL_ScaleSurface(big, 1024, 1024, SDL_SCALEMODE_LINEAR) : nullptr;
        if (s && macIcon) s = macShape(s);
        if (!s || !SDL_SavePNG(s, icon.c_str())) { SDL_Log("Icon: %s", SDL_GetError()); return SDL_APP_FAILURE; }
        return SDL_APP_SUCCESS;
    }
    std::string err;
    if (!slip::readLevels(packText(), h->pack, err)) { SDL_Log("Level pack: %s", err.c_str()); return SDL_APP_FAILURE; }
    SDL_SetAppMetadata("Slipblocks", VERSION, "dev.slipblocks.game");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "Portrait PortraitUpsideDown");
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1"); // the click that brings the window forward counts too
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        if (!SDL_Init(SDL_INIT_VIDEO)) { SDL_Log("SDL: %s", SDL_GetError()); return SDL_APP_FAILURE; }
    }
    SDL_WindowFlags f = SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE;
    if (!h->snapshot.empty()) f |= SDL_WINDOW_HIDDEN;
#ifdef SDL_PLATFORM_IOS
    f |= SDL_WINDOW_BORDERLESS;
#endif
    if (!SDL_CreateWindowAndRenderer("Slipblocks", w, ht, f, &h->win, &h->ren)) { SDL_Log("SDL: %s", SDL_GetError()); return SDL_APP_FAILURE; }
    SDL_SetWindowMinimumSize(h->win, 320, 520);
    SDL_SetRenderVSync(h->ren, 1);
    if (!h->app.init(h->pack, h->snapshot.empty())) return SDL_APP_FAILURE;
    if (symbols) h->app.setSymbols(true);
    int pw, ph; SDL_Rect safe;
    view(*h, pw, ph, safe);
    if (level > 0) h->app.start(level - 1, moves ? Moves : Timed);
    if (page > 0) h->app.openHome(page - 1);
    h->app.render(h->ren, pw, ph, safe);
    if (level > 0 && solve > 0) play(*h, solve);
    if (level > 0 && hold)
        for (int i = (int)h->pack[level - 1].blocks.size() / 2; i >= 0; i--)
            if (int c = h->app.state().pos[i]; c != slip::kGone) { point(*h, SDL_EVENT_MOUSE_BUTTON_DOWN, h->app.cellPoint(i, float(c % h->pack[level - 1].w), float(c / h->pack[level - 1].w))); break; }
    if (bench) {
        Uint64 t0 = SDL_GetTicksNS();
        for (int i = 0; i < 300; i++) { h->app.update(1 / 60.f); h->app.render(h->ren, pw, ph, safe); SDL_FlushRenderer(h->ren); }
        SDL_Log("%.2f ms per frame", (SDL_GetTicksNS() - t0) / 300e6);
        return SDL_APP_SUCCESS;
    }
    h->last = SDL_GetTicksNS();
    return SDL_APP_CONTINUE;
}

#ifdef SDL_PLATFORM_MACOS
// SDL puts a click where it last saw the mouse move, and it can miss moves. This asks where the pointer is.
static SDL_FPoint pointer(Host& h) {
    float x, y; int wx = 0, wy = 0;
    SDL_GetGlobalMouseState(&x, &y);
    SDL_GetWindowPosition(h.win, &wx, &wy);
    return {x - wx, y - wy};
}
static void follow(Host& h) { // a held block goes where the pointer is, reported or not
    auto p = pointer(h);
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.windowID = SDL_GetWindowID(h.win); e.motion.x = p.x; e.motion.y = p.y;
    SDL_ConvertEventToRenderCoordinates(h.ren, &e);
    h.app.event(e);
}
#endif

SDL_AppResult SDL_AppEvent(void* state, SDL_Event* e) {
    auto* h = (Host*)state;
    if (e->type == SDL_EVENT_QUIT) return SDL_APP_SUCCESS;
#ifdef SDL_PLATFORM_MACOS
    if (e->type == SDL_EVENT_MOUSE_MOTION && e->motion.which != SDL_TOUCH_MOUSEID) return SDL_APP_CONTINUE; // see `follow`
    if ((e->type == SDL_EVENT_MOUSE_BUTTON_DOWN || e->type == SDL_EVENT_MOUSE_BUTTON_UP) && e->button.which != SDL_TOUCH_MOUSEID) {
        auto p = pointer(*h);
        if (h->logClicks) SDL_Log("%s: SDL %.0f,%.0f pointer %.0f,%.0f button %d", e->button.down ? "press" : "release", e->button.x, e->button.y, p.x, p.y, e->button.button);
        e->button.x = p.x; e->button.y = p.y;
        if (e->button.button == SDL_BUTTON_LEFT) {
            h->down = e->button.down;
            if (!h->down && h->snapshot.empty()) follow(*h); // the last stretch before letting go
        }
    }
#endif
    SDL_ConvertEventToRenderCoordinates(h->ren, e); // to pixels; touches arrive as mouse events
    if (h->snapshot.empty()) h->app.event(*e);
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* state) {
    auto* h = (Host*)state;
    Uint64 now = SDL_GetTicksNS();
    float dt = std::min(0.05f, (now - h->last) / 1e9f);
    h->last = now;
    int w, ht; SDL_Rect safe;
    view(*h, w, ht, safe);
#ifdef SDL_PLATFORM_MACOS
    if (h->down && h->snapshot.empty()) follow(*h);
#endif
    if (h->snapshot.empty()) h->app.update(dt);
    else if (h->frames == 0) for (float t = 0; t < h->after; t += 1 / 60.f) h->app.update(1 / 60.f);
    h->app.render(h->ren, w, ht, safe);
    if (!h->snapshot.empty() && ++h->frames == 2) {
        SDL_Surface* s = SDL_RenderReadPixels(h->ren, nullptr);
        SDL_Log("%d moves, %d blocks left", h->app.moves, h->app.screen == Screen::Home ? 0 : (int)h->app.level().blocks.size() - h->app.state().gone);
        bool ok = s && SDL_SaveBMP(s, h->snapshot.c_str());
        if (!ok) SDL_Log("Snapshot: %s", SDL_GetError());
        SDL_DestroySurface(s);
        return ok ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
    }
    SDL_RenderPresent(h->ren);
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* state, SDL_AppResult) {
    auto* h = (Host*)state;
    if (!h) return;
    h->app.quit();
    if (h->ren) SDL_DestroyRenderer(h->ren);
    if (h->win) SDL_DestroyWindow(h->win);
    delete h;
}
