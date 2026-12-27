#pragma once
#include "../core/solver.hpp"
#include "draw.hpp"
#include "sound.hpp"
#include <functional>

enum Mode { Timed, Moves };
enum class Screen { Home, Play, Won, Lost, Paused };

class App {
public:
    bool init(const std::vector<slip::Level>& pack, bool persistent);
    void quit();
    void event(const SDL_Event& e); // coordinates already in pixels
    void update(float dt);
    void render(SDL_Renderer* r, int w, int h, SDL_Rect safe);

    void renderIcon(SDL_Renderer* r, int size); // the app icon, a small board of its own

    void start(int level, Mode m);
    void press(float x, float y);
    void drag(float x, float y);
    void release();
    // For the bot: where on screen a block's grab point is when its box stands at a cell.
    SDL_FPoint cellPoint(int block, float x, float y) const;

    const slip::State& state() const { return st; }
    const slip::Level& level() const { return *lv; }
    Screen screen = Screen::Home;
    int moves = 0;
    void openHome(int page) { screen = Screen::Home; pageNo = page; }
    void setSymbols(bool on) { symbols = on; }

private:
    struct Button { SDL_FRect r; std::function<void()> act; };
    struct Leaving { int block, door; float x, y, t; };
    struct Bit { float x, y, vx, vy, t, size; Color c; float turn = 0, spin = 0; };
    struct Flash { int door; float t; bool unlock; };

    void layout();
    void load();
    void save();
    void leave(int block, int door, float x, float y);
    void finishDrag();
    void win();
    void lose();
    int stars() const;
    void button(Draw& d, float cx, float cy, float w, float h, const std::string& label, Color c, std::function<void()> act, float textSize = 0);
    void drawHome(Draw& d);
    void drawBoard(Draw& d);
    void drawHud(Draw& d);
    void drawOverlay(Draw& d);
    void drawDoor(Draw& d, int i);
    void drawCount(Draw& d, int i);
    void drawBlock(Draw& d, const slip::Block& b, float x, float y, float lift, float scale = 1);
    void drawBackground(Draw& d);
    void drawLights(Draw& d);
    void cube(Draw& d, float x, float y, float r, float turn, Color c);
    void symbol(Draw& d, int color, float x, float y, float r, Color c);

    const std::vector<slip::Level>* levels = nullptr;
    const slip::Level* lv = nullptr;
    int number = 0;
    Mode mode = Timed;
    slip::State st;
    std::vector<SDL_FPoint> shown; // where each block is drawn, in cells
    std::vector<float> doorPulse;
    std::vector<Leaving> leaving;
    std::vector<Bit> bits, confetti; // in cells; in screen units
    std::vector<Flash> flashes;
    float intro = 1, shake = 0;
    std::vector<Button> buttons;
    int held = -1, heldFrom = 0;
    float grabX = 0, grabY = 0;
    float left = 0, clock = 0, endT = 0;
    bool running = false;
    int lastTick = 0, earned = 0, pageNo = 0;

    int unlocked[2] = {1, 1};
    std::vector<uint8_t> best[2];
    unsigned packId = 0; // recorded times only mean something for the levels they were made on
    std::vector<float> fastest; // seconds used in timed mode, 0: none yet
    bool symbols = false, persist = false;

    int W = 720, H = 1280;
    SDL_Rect safe{0, 0, 720, 1280};
    float u = 1; // screen unit: 1/100 of the width used
    float cell = 1, bx = 0, by = 0;
    Sound snd;
};
