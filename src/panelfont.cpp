// SPDX-License-Identifier: MIT
#include "panelfont.h"

#include "gfx.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace tpl::panel
{

namespace
{
constexpr float GW = 4.6f, M = GW / 2; // glyph width and middle, in units (the cap height is 4)
constexpr int kMaxPts = 8, kMaxStrokes = 4;

struct Pt
{
    float x, y;
};
struct Stroke
{
    bool closed;
    int n;
    Pt p[kMaxPts];
};
struct Glyph
{
    char ch;
    float width;
    int n;
    Stroke s[kMaxStrokes];
};

constexpr Stroke stroke(bool closed, std::initializer_list<Pt> pts)
{
    Stroke s {closed, static_cast<int>(pts.size()), {}};
    int i = 0;
    for (const Pt& p : pts)
        s.p[i++] = p;
    return s;
}
#define OPEN(...) stroke(false, {__VA_ARGS__})
#define SHUT(...) stroke(true, {__VA_ARGS__})
#define G1(c, w, a) {c, w, 1, {a}}
#define G2(c, w, a, b) {c, w, 2, {a, b}}
#define G3(c, w, a, b, d) {c, w, 3, {a, b, d}}

const Glyph kGlyphs[] = {
    G2('A', GW, OPEN({0, 4}, {0, 0}, {GW, 0}, {GW, 4}), OPEN({0, 2.1f}, {GW, 2.1f})),
    G2('B', GW, OPEN({0, 4}, {0, 0}, {GW - 0.6f, 0}, {GW - 0.6f, 2}, {0, 2}), OPEN({0, 2}, {GW, 2}, {GW, 4}, {0, 4})),
    G1('C', GW, OPEN({GW, 0}, {0, 0}, {0, 4}, {GW, 4})),
    G2('D', GW, OPEN({0, 0}, {0, 4}), OPEN({0, 0}, {GW, 0}, {GW, 4}, {0, 4})),
    G2('E', GW, OPEN({GW, 0}, {0, 0}, {0, 4}, {GW, 4}), OPEN({0, 2}, {GW - 0.9f, 2})),
    G2('F', GW, OPEN({GW, 0}, {0, 0}, {0, 4}), OPEN({0, 2}, {GW - 0.9f, 2})),
    G1('G', GW, OPEN({GW, 0}, {0, 0}, {0, 4}, {GW, 4}, {GW, 2.1f}, {M, 2.1f})),
    G3('H', GW, OPEN({0, 0}, {0, 4}), OPEN({GW, 0}, {GW, 4}), OPEN({0, 2}, {GW, 2})),
    G1('I', 1.6f, OPEN({0.8f, 0}, {0.8f, 4})),
    G1('J', GW, OPEN({M - 0.6f, 0}, {GW, 0}, {GW, 4}, {0, 4}, {0, 2.6f})),
    G3('K', GW, OPEN({0, 0}, {0, 4}), OPEN({0, 2}, {M - 0.4f, 2}), OPEN({GW, 0}, {M - 0.4f, 2}, {GW, 4})),
    G1('L', GW, OPEN({0, 0}, {0, 4}, {GW, 4})),
    G2('M', GW, OPEN({0, 4}, {0, 0}, {GW, 0}, {GW, 4}), OPEN({M, 0}, {M, 2.8f})),
    G1('N', GW, OPEN({0, 4}, {0, 0}, {GW, 0}, {GW, 4})),
    G1('O', GW, SHUT({0, 0}, {GW, 0}, {GW, 4}, {0, 4})),
    G1('P', GW, OPEN({0, 4}, {0, 0}, {GW, 0}, {GW, 2.1f}, {0, 2.1f})),
    G2('Q', GW, SHUT({0, 0}, {GW, 0}, {GW, 4}, {0, 4}), OPEN({M, 2.6f}, {GW + 0.3f, 4.3f})),
    G2('R', GW, OPEN({0, 4}, {0, 0}, {GW, 0}, {GW, 2.1f}, {0, 2.1f}), OPEN({M, 2.1f}, {GW, 4})),
    G1('S', GW, OPEN({GW, 0}, {0, 0}, {0, 2}, {GW, 2}, {GW, 4}, {0, 4})),
    G2('T', GW, OPEN({0, 0}, {GW, 0}), OPEN({M, 0}, {M, 4})),
    G1('U', GW, OPEN({0, 0}, {0, 4}, {GW, 4}, {GW, 0})),
    G1('V', GW, OPEN({0, 0}, {0, 2.4f}, {M, 4}, {GW, 2.4f}, {GW, 0})),
    G2('W', GW, OPEN({0, 0}, {0, 4}, {GW, 4}, {GW, 0}), OPEN({M, 4}, {M, 1.2f})),
    G2('X', GW, OPEN({0, 0}, {GW, 4}), OPEN({GW, 0}, {0, 4})),
    G2('Y', GW, OPEN({0, 0}, {0, 2}, {GW, 2}), OPEN({GW, 0}, {GW, 4}, {0, 4})),
    G1('Z', GW, OPEN({0, 0}, {GW, 0}, {0, 4}, {GW, 4})),
    G1('0', GW, SHUT({0, 0}, {GW, 0}, {GW, 4}, {0, 4})),
    G1('1', 1.6f, OPEN({0.2f, 1.0f}, {1.3f, 0}, {1.3f, 4})),
    G1('2', GW, OPEN({0, 0}, {GW, 0}, {GW, 2}, {0, 2}, {0, 4}, {GW, 4})),
    G2('3', GW, OPEN({0, 0}, {GW, 0}, {GW, 4}, {0, 4}), OPEN({0.9f, 2}, {GW, 2})),
    G2('4', GW, OPEN({0, 0}, {0, 2.2f}, {GW, 2.2f}), OPEN({GW, 0}, {GW, 4})),
    G1('5', GW, OPEN({GW, 0}, {0, 0}, {0, 2}, {GW, 2}, {GW, 4}, {0, 4})),
    G1('6', GW, OPEN({GW, 0}, {0, 0}, {0, 4}, {GW, 4}, {GW, 2}, {0, 2})),
    G1('7', GW, OPEN({0, 0}, {GW, 0}, {GW, 4})),
    G2('8', GW, SHUT({0, 0}, {GW, 0}, {GW, 4}, {0, 4}), OPEN({0, 2}, {GW, 2})),
    G1('9', GW, OPEN({GW, 2}, {0, 2}, {0, 0}, {GW, 0}, {GW, 4}, {0, 4})),
    G2('+', GW, OPEN({0.4f, 2}, {GW - 0.4f, 2}), OPEN({M, 0.4f}, {M, 3.6f})),
    G1('-', GW, OPEN({0.6f, 2}, {GW - 0.6f, 2})),
    G1('/', 3.2f, OPEN({0.2f, 4}, {3.0f, 0})),
    G1('.', 1.2f, OPEN({0.6f, 3.6f}, {0.6f, 4})),
};
#undef OPEN
#undef SHUT
#undef G1
#undef G2
#undef G3

const Glyph* glyph(char ch)
{
    if (ch >= 'a' && ch <= 'z')
        ch = static_cast<char>(ch - 'a' + 'A');
    for (const Glyph& g : kGlyphs)
        if (g.ch == ch)
            return &g;
    return nullptr;
}
float advance(char ch)
{
    const Glyph* g = glyph(ch);
    return g ? g->width : 2.2f; // a space, or a letter the font lacks
}

struct Seg
{
    float x0, y0, x1, y1;
};
constexpr int kMaxSegs = 1024;

// One polyline with each inner corner rounded (radius `rad`), cut into short straight pieces.
void flatten(const Stroke& s, float ox, float oy, float k, float sx, float rad, Seg* segs, int& n)
{
    Pt p[kMaxPts];
    for (int i = 0; i < s.n; ++i)
        p[i] = {ox + s.p[i].x * k * sx, oy + s.p[i].y * k};
    Pt last {};
    bool have = false;
    auto to = [&](Pt q) {
        if (have && n < kMaxSegs)
            segs[n++] = {last.x, last.y, q.x, q.y};
        last = q;
        have = true;
    };
    auto corner = [&](Pt a, Pt v, Pt b) {
        const float l0 = std::hypot(v.x - a.x, v.y - a.y), l1 = std::hypot(b.x - v.x, b.y - v.y);
        const float r = std::min({rad, l0 / 2, l1 / 2});
        const Pt p0 = {v.x - (v.x - a.x) / l0 * r, v.y - (v.y - a.y) / l0 * r};
        const Pt p3 = {v.x + (b.x - v.x) / l1 * r, v.y + (b.y - v.y) / l1 * r};
        const Pt c1 = {p0.x + (v.x - p0.x) * 0.55f, p0.y + (v.y - p0.y) * 0.55f};
        const Pt c2 = {p3.x + (v.x - p3.x) * 0.55f, p3.y + (v.y - p3.y) * 0.55f};
        to(p0);
        for (int i = 1; i <= 5; ++i)
        {
            const float t = i / 5.0f, u = 1 - t;
            to({u * u * u * p0.x + 3 * u * u * t * c1.x + 3 * u * t * t * c2.x + t * t * t * p3.x,
                u * u * u * p0.y + 3 * u * u * t * c1.y + 3 * u * t * t * c2.y + t * t * t * p3.y});
        }
    };
    if (s.closed)
    {
        for (int i = 0; i <= s.n; ++i)
            corner(p[(i + s.n - 1) % s.n], p[i % s.n], p[(i + 1) % s.n]);
    }
    else
    {
        to(p[0]);
        for (int i = 1; i + 1 < s.n; ++i)
            corner(p[i - 1], p[i], p[i + 1]);
        to(p[s.n - 1]);
    }
}

// How much of the pixel row [y, y + 1) the stripes leave solid.
float rowCover(int y, const Stripes* st)
{
    if (! st || y + 1 <= st->from)
        return 1.0f;
    float cover = std::max(0.0f, std::min(st->from, y + 1.0f) - y); // the solid part above the stripes
    const float a = std::max(static_cast<float>(y), st->from), b = y + 1.0f;
    const int k0 = static_cast<int>(std::floor((a - st->from) / st->period));
    for (int k = k0; k <= k0 + 2; ++k)
    {
        const float s0 = st->from + k * st->period, s1 = s0 + st->on;
        cover += std::max(0.0f, std::min(b, s1) - std::max(a, s0));
    }
    return std::min(cover, 1.0f);
}
} // namespace

float textWidth(const char* s, float h, float gap)
{
    const float k = h / 4.0f;
    float w = 0;
    const size_t n = std::strlen(s);
    for (size_t i = 0; i < n; ++i)
        w += advance(s[i]) * k;
    return (w + (n > 1 ? gap * k * static_cast<float>(n - 1) : 0)) * gfx::circleX();
}

void text(Canvas& c, const char* s, float cx, float cy, float h, uint32_t argb, float weight, float gap,
          const Stripes* stripes)
{
    static Seg segs[kMaxSegs];
    int n = 0;
    const float k = h / 4.0f, sx = gfx::circleX();
    float x = cx - textWidth(s, h, gap) / 2;
    const float y = cy - h / 2;
    for (const char* p = s; *p; ++p)
    {
        if (const Glyph* g = glyph(*p))
            for (int i = 0; i < g->n; ++i)
                flatten(g->s[i], x, y, k, sx, k, segs, n);
        x += (advance(*p) + gap) * k * sx;
    }
    if (n == 0)
        return;
    const float half = h * weight * 0.5f;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int i = 0; i < n; ++i)
    {
        x0 = std::min({x0, segs[i].x0, segs[i].x1}), x1 = std::max({x1, segs[i].x0, segs[i].x1});
        y0 = std::min({y0, segs[i].y0, segs[i].y1}), y1 = std::max({y1, segs[i].y0, segs[i].y1});
    }
    const Rect& clip = c.clip();
    const int px0 = std::max(clip.x, static_cast<int>(std::floor(x0 - half)) - 1);
    const int py0 = std::max(clip.y, static_cast<int>(std::floor(y0 - half)) - 1);
    const int px1 = std::min(clip.x + clip.w - 1, static_cast<int>(std::ceil(x1 + half)) + 1);
    const int py1 = std::min(clip.y + clip.h - 1, static_cast<int>(std::ceil(y1 + half)) + 1);
    const uint32_t alpha = argb >> 24;
    for (int py = py0; py <= py1; ++py)
    {
        const float rc = rowCover(py, stripes);
        if (rc <= 0)
            continue;
        for (int px = px0; px <= px1; ++px)
        {
            const float qx = px + 0.5f, qy = py + 0.5f;
            float best = 1e9f;
            for (int i = 0; i < n; ++i)
            {
                const Seg& g = segs[i];
                if (std::fabs(qy - (g.y0 + g.y1) * 0.5f) > std::fabs(g.y1 - g.y0) * 0.5f + half + 1.5f)
                    continue;
                const float vx = g.x1 - g.x0, vy = g.y1 - g.y0, l2 = vx * vx + vy * vy;
                const float t = l2 > 0 ? std::clamp(((qx - g.x0) * vx + (qy - g.y0) * vy) / l2, 0.0f, 1.0f) : 0.0f;
                best = std::min(best, std::hypot(qx - g.x0 - vx * t, qy - g.y0 - vy * t));
            }
            const float a = std::clamp(0.5f - (best - half), 0.0f, 1.0f) * rc * static_cast<float>(alpha) / 255.0f;
            if (a > 0)
                c.blend(px, py, argb, static_cast<int>(a * 255.0f + 0.5f));
        }
    }
}

} // namespace tpl::panel
