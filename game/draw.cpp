#include "draw.hpp"
#include <algorithm>
#include <cmath>

void Draw::flush() {
    if (!idx.empty()) SDL_RenderGeometry(ren, nullptr, v.data(), (int)v.size(), idx.data(), (int)idx.size());
    v.clear(); idx.clear();
}

void Draw::clip(const SDL_FRect* r) {
    flush();
    if (!r) { SDL_SetRenderClipRect(ren, nullptr); return; }
    SDL_Rect q{(int)std::floor(r->x), (int)std::floor(r->y), (int)std::ceil(r->w), (int)std::ceil(r->h)};
    SDL_SetRenderClipRect(ren, &q);
}

Color Paint::at(float x, float y) const {
    float dx = x1 - x0, dy = y1 - y0, l = dx * dx + dy * dy;
    return l > 0 ? mix(a, b, std::clamp(((x - x0) * dx + (y - y0) * dy) / l, 0.f, 1.f)) : a;
}

void Draw::light(bool on) {
    flush();
    SDL_SetRenderDrawBlendMode(ren, on ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
}

void Draw::glow(float x, float y, float r, Color c) {
    const int n = 28;
    int base = (int)v.size();
    v.push_back({{x, y}, {c.r, c.g, c.b, c.a}, {0, 0}});
    const float at[3] = {.33f, .66f, 1}, al[3] = {.45f, .12f, 0};
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < n; i++) {
            float a = 2 * SDL_PI_F * i / n;
            v.push_back({{x + r * at[k] * std::cos(a), y + r * at[k] * std::sin(a)}, {c.r, c.g, c.b, c.a * al[k]}, {0, 0}});
        }
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        idx.insert(idx.end(), {base, base + 1 + i, base + 1 + j});
        for (int k = 0; k < 2; k++) {
            int o = base + 1 + k * n;
            idx.insert(idx.end(), {o + i, o + n + i, o + j, o + j, o + n + i, o + n + j});
        }
    }
}

// Clockwise on screen. A one pixel rim fades out, which smooths the edge.
void Draw::poly(const std::vector<SDL_FPoint>& p, const Paint& c) {
    int n = (int)p.size(), base = (int)v.size();
    if (n < 3 || (c.a.a <= 0 && c.b.a <= 0)) return;
    for (int i = 0; i < n; i++) {
        SDL_FPoint a = p[(i + n - 1) % n], b = p[i], d = p[(i + 1) % n];
        auto normal = [](SDL_FPoint s, SDL_FPoint e) {
            float x = e.y - s.y, y = s.x - e.x, l = std::hypot(x, y);
            return l > 1e-5f ? SDL_FPoint{x / l, y / l} : SDL_FPoint{0, 0};
        };
        SDL_FPoint n1 = normal(a, b), n2 = normal(b, d);
        float x = n1.x + n2.x, y = n1.y + n2.y, l = std::max(0.2f, (x * x + y * y) / 2);
        x /= l; y /= l;
        Color k = c.at(b.x, b.y);
        SDL_FColor in{k.r, k.g, k.b, k.a}, out{k.r, k.g, k.b, 0};
        v.push_back({{b.x - x * .5f, b.y - y * .5f}, in, {0, 0}});
        v.push_back({{b.x + x * .5f, b.y + y * .5f}, out, {0, 0}});
    }
    for (int i = 2; i < n; i++) idx.insert(idx.end(), {base, base + 2 * (i - 1), base + 2 * i});
    for (int i = 0; i < n; i++) {
        int a = base + 2 * i, b = base + 2 * ((i + 1) % n);
        idx.insert(idx.end(), {a, a + 1, b, b, a + 1, b + 1});
    }
}

void Draw::rect(float x, float y, float w, float h, float r, const Paint& c) {
    r = std::min({r, w / 2, h / 2});
    std::vector<SDL_FPoint> p;
    if (r <= 0.5f) p = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
    else {
        int n = std::clamp((int)(r / 2), 3, 14);
        const float cx[4] = {x + r, x + w - r, x + w - r, x + r}, cy[4] = {y + r, y + r, y + h - r, y + h - r};
        for (int k = 0; k < 4; k++)
            for (int i = 0; i <= n; i++) {
                float a = SDL_PI_F * (1 + k * .5f + .5f * i / n);
                SDL_FPoint q{cx[k] + r * std::cos(a), cy[k] + r * std::sin(a)};
                if (p.empty() || std::hypot(p.back().x - q.x, p.back().y - q.y) > .05f) p.push_back(q);
            }
        if (std::hypot(p.back().x - p[0].x, p.back().y - p[0].y) <= .05f) p.pop_back();
    }
    poly(p, c);
}

void Draw::circle(float x, float y, float r, const Paint& c) { rect(x - r, y - r, 2 * r, 2 * r, r, c); }

void Draw::line(float x0, float y0, float x1, float y1, float w, Color c) {
    float a = std::atan2(y1 - y0, x1 - x0), r = w / 2;
    int n = std::clamp((int)r, 4, 12);
    std::vector<SDL_FPoint> p;
    for (int i = 0; i <= n; i++) { float t = a - SDL_PI_F / 2 + SDL_PI_F * i / n; p.push_back({x1 + r * std::cos(t), y1 + r * std::sin(t)}); }
    for (int i = 0; i <= n; i++) { float t = a + SDL_PI_F / 2 + SDL_PI_F * i / n; p.push_back({x0 + r * std::cos(t), y0 + r * std::sin(t)}); }
    poly(p, c);
}

// Each glyph: strokes separated by spaces, points as two digits on a grid 4 wide and 6 high.
static const char* glyph(char c) {
    switch (c) {
    case 'A': return "0602204246 0444"; case 'B': return "0600304142330333 334445360600"; case 'C': return "4130100105163645";
    case 'D': return "00304145360600"; case 'E': return "40000646 0333"; case 'F': return "400006 0333";
    case 'G': return "41301001051636454323"; case 'H': return "0006 4046 0343"; case 'I': return "2026";
    case 'J': return "4045361605"; case 'K': return "0006 4003 1246"; case 'L': return "000646";
    case 'M': return "0600234046"; case 'N': return "06004640"; case 'O': return "103041453616050110";
    case 'P': return "0600304142330333"; case 'Q': return "103041453616050110 2446"; case 'R': return "0600304142330333 2346";
    case 'S': return "4130100102134445361605"; case 'T': return "0040 2026"; case 'U': return "000516364540";
    case 'V': return "002640"; case 'W': return "0016233640"; case 'X': return "0046 4006"; case 'Y': return "002340 2326";
    case 'Z': return "00400646"; case '0': return "103041453616050110"; case '1': return "112026 1636";
    case '2': return "01103041420646"; case '3': return "0110304142331333 334445361605"; case '4': return "3630044444";
    case '5': return "4000023243453606"; case '6': return "3010010516364544331304"; case '7': return "004016";
    case '8': return "1030414233130405163645443313020110"; case '9': return "0516364541301001021343";
    case '-': return "0343"; case '+': return "0343 2125"; case '!': return "2023 2626"; case '.': return "2626";
    case ':': return "2222 2525"; case '/': return "0640"; case '\'': return "2021"; case ',': return "2516";
    case '?': return "0110304142232324 2626"; case '<': return "300336"; case '>': return "104316"; case '%': return "0640 0101 4545";
    }
    return "";
}
static bool narrow(char c) { return c == 'I' || c == '!' || c == '.' || c == ':' || c == '\'' || c == ',' || c == ' '; }
static float advance(char c) { return (narrow(c) ? 2.6f : 5.8f) / 6; }

float Draw::textWidth(const std::string& s, float size) {
    float w = 0;
    for (char c : s) w += advance(c) * size;
    return w - (s.empty() ? 0 : 1.8f / 6 * size);
}

void Draw::text(const std::string& s, float x, float y, float size, Color c, float weight) {
    x -= textWidth(s, size) / 2; y -= size / 2;
    float u = size / 6;
    for (char ch : s) {
        float off = narrow(ch) ? -1.6f * u : 0;
        const char* g = glyph(ch);
        while (*g) {
            bool first = true; float px = 0, py = 0;
            for (; *g && *g != ' '; g += 2) {
                float qx = x + off + (g[0] - '0') * u, qy = y + (g[1] - '0') * u;
                if (!first) line(px, py, qx, qy, size * weight, c);
                px = qx; py = qy; first = false;
            }
            if (*g) g++;
        }
        x += advance(ch) * size;
    }
}

void Draw::title(const std::string& s, float x, float y, float size, Color c, Color edge) {
    text(s, x, y + size * .1f, size, edge, .44f);
    text(s, x, y, size, edge, .44f);
    text(s, x, y, size, c, .24f);
}
