// SPDX-License-Identifier: MIT
//
// Drawing into the host's canvas: 32-bit 0xAARRGGBB pixels, rows `stride` pixels apart (SPEC 9, The plug-in's
// screen). Every call is clipped, first to the canvas and then to the clip rectangle, so a panel drawn with its own
// rectangle as the clip never touches a pixel outside it. That is what makes the dirty rectangles of version 2 honest.
#pragma once

#include <cstdint>

namespace tpl
{

struct Rect
{
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    bool empty() const { return w <= 0 || h <= 0; }
    Rect intersect(const Rect& o) const;
    Rect unite(const Rect& o) const;
};

class Canvas
{
  public:
    Canvas(uint32_t* pixels, int width, int height, int stride);
    int width() const { return w_; }
    int height() const { return h_; }
    void setClip(const Rect& r) { clip_ = r.intersect({0, 0, w_, h_}); }

    void fill(const Rect& r, uint32_t argb);
    void outline(const Rect& r, uint32_t argb, int thickness = 2);
    void line(int x0, int y0, int x1, int y1, uint32_t argb, int thickness = 2);
    void disc(int cx, int cy, int radius, uint32_t argb);
    // One pixel mixed toward argb by coverage (0..255), inside the clip. For the anti-aliased shapes in gfx.h.
    void blend(int x, int y, uint32_t argb, int coverage)
    {
        if (coverage <= 0 || ! clip_.contains(x, y))
            return;
        uint32_t& d = px_[y * stride_ + x];
        if (coverage >= 255)
        {
            d = argb | 0xFF000000u;
            return;
        }
        const uint32_t a = static_cast<uint32_t>(coverage), b = 255 - a;
        const uint32_t r = (((argb >> 16) & 255) * a + ((d >> 16) & 255) * b) / 255;
        const uint32_t g = (((argb >> 8) & 255) * a + ((d >> 8) & 255) * b) / 255;
        const uint32_t bl = ((argb & 255) * a + (d & 255) * b) / 255;
        d = 0xFF000000u | (r << 16) | (g << 8) | bl;
    }
    const Rect& clip() const { return clip_; }
    // Copies the rectangle r from an image of the same size (rows srcStride pixels apart), inside the clip.
    void copyFrom(const uint32_t* src, int srcStride, const Rect& r);
    // Text in the template's own 5 x 7 pixel font, each font pixel drawn as scale x scale. Returns the x after it.
    int text(int x, int y, const char* s, int scale, uint32_t argb);
    // Text with each of the font's five columns given its own width in pixels (rows rowScale high), for labels
    // that must be narrower than scale 2 but as tall; gap is the space between letters.
    int textColumns(int x, int y, const char* s, const int cols[5], int rowScale, int gap, uint32_t argb);
    static int textColumnsWidth(const char* s, const int cols[5], int gap);
    static int textHeight(int scale) { return 7 * scale; }

  private:
    uint32_t* px_;
    int w_, h_, stride_;
    Rect clip_;
};

} // namespace tpl
