// SPDX-License-Identifier: MIT
#include "gfx.h"

#include <algorithm>
#include <cmath>

namespace tpl::gfx
{

namespace
{
constexpr float kTwoPi = 6.28318531f;
float gSx = 1.0f; // horizontal scale of round shapes: 1 / pixel aspect

int coverage(float d) // d: signed distance from the edge, negative inside
{
    const float a = 0.5f - d;
    return a <= 0 ? 0 : a >= 1 ? 255 : static_cast<int>(a * 255.0f + 0.5f);
}
// A colour's alpha (0xAA in 0xAARRGGBB) scales its coverage: translucent shapes blend over what is there.
int alphaOf(int cov, uint32_t argb)
{
    const uint32_t a = argb >> 24;
    return a >= 255 ? cov : static_cast<int>((cov * a + 127) / 255);
}

// The pixel box around a shape, clipped.
struct Box
{
    int x0, y0, x1, y1;
};
Box box(const Canvas& c, float x0, float y0, float x1, float y1)
{
    const Rect& k = c.clip();
    return {std::max(k.x, static_cast<int>(std::floor(x0)) - 1), std::max(k.y, static_cast<int>(std::floor(y0)) - 1),
            std::min(k.x + k.w - 1, static_cast<int>(std::ceil(x1)) + 1),
            std::min(k.y + k.h - 1, static_cast<int>(std::ceil(y1)) + 1)};
}
} // namespace

void setPixelAspect(float widthOverHeight)
{
    gSx = widthOverHeight > 0.5f && widthOverHeight < 2.0f ? 1.0f / widthOverHeight : 1.0f;
}
float pixelAspect()
{
    return 1.0f / gSx;
}
float circleX()
{
    return gSx;
}

// Round shapes are worked out in "circle space", where x is divided by gSx; the distance there, scaled back by the
// smaller of the two axes' scales, is a good enough edge distance in pixels for the anti-aliasing.
void disc(Canvas& c, float cx, float cy, float r, uint32_t argb)
{
    const Box b = box(c, cx - r * gSx, cy - r, cx + r * gSx, cy + r);
    const float k = std::min(gSx, 1.0f);
    for (int y = b.y0; y <= b.y1; ++y)
        for (int x = b.x0; x <= b.x1; ++x)
        {
            const float dx = (x + 0.5f - cx) / gSx, dy = y + 0.5f - cy;
            c.blend(x, y, argb, alphaOf(coverage((std::sqrt(dx * dx + dy * dy) - r) * k), argb));
        }
}

void arc(Canvas& c, float cx, float cy, float r, float width, float a0, float a1, uint32_t argb, bool roundEnds)
{
    if (a1 <= a0)
        return;
    const float half = width * 0.5f, outer = r + half;
    const float span = a1 - a0;
    const float ex0 = r * std::cos(a0), ey0 = cy + r * std::sin(a0); // ends in circle space (x relative to cx)
    const float ex1 = r * std::cos(a1), ey1 = cy + r * std::sin(a1);
    const Box b = box(c, cx - outer * gSx, cy - outer, cx + outer * gSx, cy + outer);
    const float k = std::min(gSx, 1.0f);
    for (int y = b.y0; y <= b.y1; ++y)
        for (int x = b.x0; x <= b.x1; ++x)
        {
            const float dx = (x + 0.5f - cx) / gSx, dy = y + 0.5f - cy;
            const float dist = std::sqrt(dx * dx + dy * dy);
            if (dist > outer + 1 || dist < r - half - 1)
                continue;
            float ang = std::atan2(dy, dx) - a0;
            ang -= kTwoPi * std::floor(ang / kTwoPi);
            float d;
            if (ang <= span)
                d = std::fabs(dist - r) - half;
            else if (roundEnds)
            {
                const float d0 = std::hypot(dx - ex0, y + 0.5f - ey0);
                const float d1 = std::hypot(dx - ex1, y + 0.5f - ey1);
                d = std::min(d0, d1) - half;
            }
            else
            {
                // Square ends: distance past the nearer end along the circle, kept sharp but smooth.
                const float past = std::min(ang - span, kTwoPi - ang) * dist;
                d = std::max(std::fabs(dist - r) - half, past);
            }
            c.blend(x, y, argb, alphaOf(coverage(d * k), argb));
        }
}

void capsule(Canvas& c, float x0, float y0, float x1, float y1, float width, uint32_t argb)
{
    const float half = width * 0.5f;
    const Box b = box(c, std::min(x0, x1) - half, std::min(y0, y1) - half, std::max(x0, x1) + half,
                      std::max(y0, y1) + half);
    const float vx = x1 - x0, vy = y1 - y0, len2 = vx * vx + vy * vy;
    for (int y = b.y0; y <= b.y1; ++y)
        for (int x = b.x0; x <= b.x1; ++x)
        {
            const float px = x + 0.5f - x0, py = y + 0.5f - y0;
            const float t = len2 > 0 ? std::clamp((px * vx + py * vy) / len2, 0.0f, 1.0f) : 0.0f;
            c.blend(x, y, argb, alphaOf(coverage(std::hypot(px - vx * t, py - vy * t) - half), argb));
        }
}

void roundRect(Canvas& c, float x, float y, float w, float h, float radius, uint32_t argb)
{
    radius = std::min(radius, std::min(w, h) * 0.5f);
    const Box b = box(c, x, y, x + w, y + h);
    const float cx = x + w * 0.5f, cy = y + h * 0.5f, hx = w * 0.5f - radius, hy = h * 0.5f - radius;
    for (int py = b.y0; py <= b.y1; ++py)
        for (int px = b.x0; px <= b.x1; ++px)
        {
            const float qx = std::fabs(px + 0.5f - cx) - hx, qy = std::fabs(py + 0.5f - cy) - hy;
            const float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
            const float d = std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - radius;
            c.blend(px, py, argb, alphaOf(coverage(d), argb));
        }
}

void roundRectV(Canvas& c, float x, float y, float w, float h, float radius, uint32_t top, uint32_t bottom)
{
    radius = std::min(radius, std::min(w, h) * 0.5f);
    const Box b = box(c, x, y, x + w, y + h);
    const float cx = x + w * 0.5f, cy = y + h * 0.5f, hx = w * 0.5f - radius, hy = h * 0.5f - radius;
    for (int py = b.y0; py <= b.y1; ++py)
    {
        const uint32_t col = mix(top, bottom, std::clamp((py + 0.5f - y) / h, 0.0f, 1.0f));
        for (int px = b.x0; px <= b.x1; ++px)
        {
            const float qx = std::fabs(px + 0.5f - cx) - hx, qy = std::fabs(py + 0.5f - cy) - hy;
            const float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
            const float d = std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - radius;
            c.blend(px, py, col, alphaOf(coverage(d), col));
        }
    }
}

void shadow(Canvas& c, float cx, float cy, float r, float spread, float alpha)
{
    const float outer = r + spread;
    const Box b = box(c, cx - outer * gSx, cy - outer, cx + outer * gSx, cy + outer);
    for (int y = b.y0; y <= b.y1; ++y)
        for (int x = b.x0; x <= b.x1; ++x)
        {
            const float dx = (x + 0.5f - cx) / gSx, dy = y + 0.5f - cy;
            const float t = (std::sqrt(dx * dx + dy * dy) - (r - spread)) / (2 * spread); // 0 inside .. 1 at the edge
            const float a = alpha * (1.0f - std::clamp(t, 0.0f, 1.0f));
            c.blend(x, y, 0xFF000000u, static_cast<int>(a * 255.0f + 0.5f));
        }
}

uint32_t mix(uint32_t a, uint32_t b, float t)
{
    auto ch = [&](int sh) {
        return static_cast<uint32_t>(((a >> sh) & 255) * (1.0f - t) + ((b >> sh) & 255) * t + 0.5f) << sh;
    };
    return ch(24) | ch(16) | ch(8) | ch(0);
}

} // namespace tpl::gfx
