// Shapes and text made of triangles, with soft edges. No image or font files.
#pragma once
#include <SDL3/SDL.h>
#include <string>
#include <vector>

struct Color { float r, g, b, a = 1; };
inline Color rgb(unsigned v, float a = 1) { return {(v >> 16 & 255) / 255.f, (v >> 8 & 255) / 255.f, (v & 255) / 255.f, a}; }
inline Color mix(Color a, Color b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t}; }
inline Color fade(Color c, float a) { c.a *= a; return c; }

// One color, or two blended along the line from (x0,y0) to (x1,y1).
struct Paint {
    Color a, b; float x0 = 0, y0 = 0, x1 = 0, y1 = 1;
    Paint(Color c) : a(c), b(c) {}
    Paint(Color c0, Color c1, float ax, float ay, float bx, float by) : a(c0), b(c1), x0(ax), y0(ay), x1(bx), y1(by) {}
    Color at(float x, float y) const;
};
inline Paint down(Color top, Color bottom, float y, float h) { return {top, bottom, 0, y, 0, y + h}; }

class Draw {
public:
    explicit Draw(SDL_Renderer* r) : ren(r) {}
    void flush();
    void clip(const SDL_FRect* r); // null: everything
    void poly(const std::vector<SDL_FPoint>& convex, const Paint& c);
    void rect(float x, float y, float w, float h, float radius, const Paint& c);
    void circle(float x, float y, float r, const Paint& c);
    void glow(float x, float y, float r, Color c); // brightest in the middle, gone at r
    void light(bool on);                           // colors add to what is below
    void line(float x0, float y0, float x1, float y1, float width, Color c); // round ends
    // Capital letters, digits and some signs. `size` is the letter height; x is the middle.
    void text(const std::string& s, float x, float y, float size, Color c, float weight = 0.17f);
    void title(const std::string& s, float x, float y, float size, Color c, Color edge); // bold, outlined, raised
    static float textWidth(const std::string& s, float size);
private:
    SDL_Renderer* ren;
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
};
