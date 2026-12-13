// SPDX-License-Identifier: MIT
//
// Tajfun's page, laid out like a hardware panel. Left, the "analog" part: fixed knobs for the filter, a big WAVE
// selector with TUNE 2, and the amp. Right, the "digital" part: a display that shows the parameter last touched or
// turned, page buttons, and five or six sliders whose meaning follows the page (envelopes, voice, modulators).
//
// The look follows the hardware: a matte plate with printed bands and lettering, black fluted knobs with turned
// aluminium caps, a logo over the display, grey rubber keys and black slider caps with a red bar. Everything that
// does not move is drawn once, when the page opens, into a background image (renderBackground).
//
// Each knob, the selector, the display, the page buttons and the sliders are separate elements with rectangles that
// never overlap. An element repaints by copying its rectangle back from the background and drawing what moves (the
// value line and notch of a knob, a slider's cap); render reports only the rectangles that changed (SPEC 9).
#include "gfx.h"
#include "panelfont.h"
#include "subtitle.h"
#include "tajfun.h"
#include "units.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace tpl
{

namespace
{
// The cool palette: lime for the oscillators, sky blue for filter, amp and modulation, on a matte graphite plate.
constexpr uint32_t kInk = 0xFFEEF1F3, kDim = 0xFF8C96A0, kLime = 0xFFC6E05A, kSky = 0xFF6FB6F0, kPrint = 0xFF79BDF0,
                   kScreen = 0xFF07090B, kUnlit = 0xFF3A4048, kKeyInk = 0xFF1D2024, kNotch = 0xFFF7F9FC;
constexpr int kBaseW = 780, kBaseH = 285, kExtraH = 15; // 285 is the standard's canvas; up to 15 more if given

struct KnobSpec
{
    TajScreen::Element e;
    clap_id id;
    int cx, cy, r;
    const char* label;
    bool bipolar;
    bool lime;
    bool big;   // CUTOFF and FILT T: a thinner band and a fine scale outside it
    bool split; // AMP T and FILT T: the band parted at the middle
};
// Positions on the 780 x 285 canvas; open() moves them down on a taller one.
const KnobSpec kKnobs[] = {
    // Arranged as on the hardware panel: EG level, reso and the big cutoff down the left; WAVE with TUNE 2 under it
    // in the middle; volume, amp time and the big filter time down the right; the F / A switch beside them.
    {TajScreen::kEgLvlKnob, kEgLevel, 91, 43, 30, "EG LVL", true, false, false, false},
    {TajScreen::kResonKnob, kReson, 37, 129, 28, "RESON", false, false, false, false},
    {TajScreen::kCutoffKnob, kCutoff, 111, 219, 44, "CUTOFF", false, false, true, false},
    {TajScreen::kTuneKnob, kTune2, 231, 217, 26, "TUNE 2", false, true, false, false},
    {TajScreen::kVolumeKnob, kVolume, 370, 43, 30, "VOLUME", false, false, false, false},
    {TajScreen::kAmpTKnob, kAmpTime, 426, 130, 28, "AMP T", true, false, false, true},
    {TajScreen::kFiltTKnob, kFltTime, 350, 220, 44, "FILT T", true, false, true, true},
};
// A knob's printed band and body.
float bandWidth(const KnobSpec& k) { return k.r * (k.big ? 0.26f : 0.30f); }
float skirtRadius(const KnobSpec& k) { return k.r - bandWidth(k) + 1; }
constexpr float kCapShare = 0.70f; // the aluminium cap's radius, of the skirt's

constexpr int kWaveCx = 231, kWaveCy0 = 103; // wcy(): on a 285-pixel canvas
constexpr float kWaveBand = 48, kWaveBandW = 14, kWaveIconR = 67, kWaveSkirt = 40, kWaveCap = 26.4f;
const Rect kWaveRect = {132, 4, 200, 152}; // where a touch works the selector
const Rect kToggleRect = {428, 196, 58, 60};
const Rect kLeftMarkRect = {0, 0, 486, 5}; // the bar that shows which half is selected
const Rect kRightMarkRect = {490, 0, 290, 5};
constexpr int kSplitX = 488;               // touches left of this belong to the left half
constexpr int kRightX = 492, kRightW = 286, kDisplayX = 502, kDisplayW = 266, kDisplayH = 92, kLogoCx = 636;
constexpr int kSliderCx = 635, kSliderGap = 50; // the sliders: centred under the display, this far apart
// The sliders' second look, kept for going back to: an LED ladder beside each slot instead of the printed stripes,
// lit up to the cap (sky blue on the slider being moved), and caps with a white line instead of the red bar.
constexpr bool kLadderSliders = false;
// Eight tabs: the five pages, then the FX page once per slot.
constexpr int kTabCount = 8, kTabGap = 2, kKeyH = 24;
const char* const kTabNames[kTabCount] = {"ENV", "OSC", "MOD1", "MOD2", "MOD3", "FX1", "FX2", "FX3"};
// The tab labels: the 5 x 7 font with its columns 2, 1, 1, 1, 2 pixels wide and rows 2 high, so "MOD1" fits a
// 34-pixel key at the height of the display's text.
constexpr int kTabCols[5] = {2, 1, 1, 1, 2};
constexpr float kPI = 3.14159265f;

int tw(const char* s, int scale)
{
    return static_cast<int>(std::strlen(s)) * 6 * scale - scale;
}
void centred(Canvas& c, int cx, int y, const char* s, int scale, uint32_t colour)
{
    c.text(cx - tw(s, scale) / 2, y, s, scale, colour);
}
float keyWidth()
{
    return (kRightW - (kTabCount - 1) * kTabGap) / static_cast<float>(kTabCount);
}

// A 2-pixel anti-aliased stroke, for the small drawings (wave icons, the envelope sketch).
void ln(Canvas& c, float x0, float y0, float x1, float y1, uint32_t colour, float width = 2)
{
    gfx::capsule(c, x0 + 0.5f, y0 + 0.5f, x1 + 0.5f, y1 + 0.5f, width, colour);
}

// A printed band of the knob scale, from fraction t0 to t1, with square ends.
void band(Canvas& c, float cx, float cy, float r, float width, float t0, float t1, uint32_t colour)
{
    if (t1 - t0 > 1e-4f)
        gfx::arc(c, cx, cy, r, width, gfx::knobAngle(t0), gfx::knobAngle(t1), colour, false);
}

// A soft light: colour at `alpha` in the middle, fading out at radius r.
void glow(Canvas& c, float cx, float cy, float r, uint32_t colour, float alpha)
{
    const float sx = gfx::circleX();
    for (int y = static_cast<int>(cy - r); y <= static_cast<int>(cy + r) + 1; ++y)
        for (int x = static_cast<int>(cx - r * sx); x <= static_cast<int>(cx + r * sx) + 1; ++x)
        {
            const float dx = (x + 0.5f - cx) / sx, dy = y + 0.5f - cy, d = std::sqrt(dx * dx + dy * dy);
            if (d < r)
                c.blend(x, y, colour, static_cast<int>(alpha * (1 - d / r) * 255));
        }
}

// The black plastic skirt with seven flutes, lit from the top left.
void skirt(Canvas& c, float cx, float cy, float r)
{
    const float sx = gfx::circleX();
    gfx::shadow(c, cx + 1.5f * sx, cy + 3.5f, r, 6, 0.75f);
    const float fx = cx - r * 0.35f * sx, fy = cy - r * 0.4f; // the gradient's focus
    for (int y = static_cast<int>(cy - r) - 1; y <= static_cast<int>(cy + r) + 1; ++y)
        for (int x = static_cast<int>(cx - r * sx) - 1; x <= static_cast<int>(cx + r * sx) + 1; ++x)
        {
            const float dx = (x + 0.5f - cx) / sx, dy = y + 0.5f - cy;
            const float d = std::sqrt(dx * dx + dy * dy), a = std::atan2(dy, dx);
            const float fl = std::max(0.0f, std::cos(7 * (a + 0.3f)));
            const float edge = r * (1 - 0.075f * fl * fl * fl);
            const float cov = std::clamp(0.5f - (d - edge), 0.0f, 1.0f);
            if (cov <= 0)
                continue;
            const float gx = (x + 0.5f - fx) / sx, gy = y + 0.5f - fy;
            const float t = std::sqrt(gx * gx + gy * gy) / (r * 1.05f);
            uint32_t col = t < 0.6f ? gfx::mix(0xFF2C2F33, 0xFF141517, t / 0.6f)
                                    : gfx::mix(0xFF141517, 0xFF070708, std::min(1.0f, (t - 0.6f) / 0.4f));
            if (d > edge - 1.0f) // the dark edge
                col = gfx::mix(col, 0xFF000000, 0.8f * std::clamp(d - edge + 1.0f, 0.0f, 1.0f));
            c.blend(x, y, col, static_cast<int>(cov * 255));
        }
    gfx::arc(c, cx, cy, r * 0.93f, 1.1f, 195 * kPI / 180, 295 * kPI / 180, 0x33FFFFFF);
    for (int k = 0; k < 7; ++k)
    {
        const float a = -0.3f + 2 * kPI * k / 7;
        const float lit = 0.5f + 0.5f * std::cos(a + 125 * kPI / 180);
        const uint32_t alpha = static_cast<uint32_t>((0.08f + 0.22f * lit) * 255) << 24;
        gfx::arc(c, cx + std::cos(a) * r * 0.86f * sx, cy + std::sin(a) * r * 0.86f, r * 0.12f, 1.0f, a + 1.2f,
                 a + 2.4f, alpha | 0x00FFFFFF);
    }
}

// The turned aluminium cap: light to dark across, with the cross-shaped sheen of a lathe-turned face, fine grooves
// and a chamfered edge.
void machinedCap(Canvas& c, float cx, float cy, float r)
{
    const float sx = gfx::circleX();
    gfx::shadow(c, cx + 0.4f * sx, cy + 1.0f, r, 2, 0.6f);
    const float a0 = -55 * kPI / 180;
    for (int y = static_cast<int>(cy - r) - 1; y <= static_cast<int>(cy + r) + 1; ++y)
        for (int x = static_cast<int>(cx - r * sx) - 1; x <= static_cast<int>(cx + r * sx) + 1; ++x)
        {
            const float dx = (x + 0.5f - cx) / sx, dy = y + 0.5f - cy, d = std::sqrt(dx * dx + dy * dy);
            const float cov = std::clamp(0.5f - (d - r), 0.0f, 1.0f);
            if (cov <= 0)
                continue;
            uint32_t col = gfx::mix(0xFFF1F3F5, 0xFF8D949B, std::clamp((dx + dy) / (4 * r) + 0.5f, 0.0f, 1.0f));
            const float m = std::cos(2 * (std::atan2(dy, dx) - a0));
            col = m > 0 ? gfx::mix(col, 0xFFFFFFFF, 0.42f * m) : gfx::mix(col, 0xFF000000, 0.34f * -m);
            c.blend(x, y, col, static_cast<int>(cov * 255));
        }
    for (float f : {0.35f, 0.55f, 0.75f})
        gfx::arc(c, cx, cy, r * f, 0.5f, 0, 2 * kPI - 0.001f, 0x12000000);
    gfx::arc(c, cx, cy, r - 0.6f, 1.2f, 150 * kPI / 180, 330 * kPI / 180, 0x59000000);
    gfx::arc(c, cx, cy, r - 0.6f, 1.2f, -30 * kPI / 180, 150 * kPI / 180, 0x1F000000);
    gfx::arc(c, cx, cy, r - 1.4f, 1.2f, 190 * kPI / 180, 290 * kPI / 180, 0x8CFFFFFF);
}

// The white notch on a knob's skirt, at angle a.
void notch(Canvas& c, float cx, float cy, float r0, float r1, float a, float width)
{
    const float sx = gfx::circleX();
    gfx::capsule(c, cx + r0 * std::cos(a) * sx, cy + r0 * std::sin(a), cx + r1 * std::cos(a) * sx, cy + r1 * std::sin(a),
                 width, kNotch);
}

// The WAVE selector's seven little icons, about 16 x 9, centred on (x, y).
void waveIcon(Canvas& c, float x, float y, int k, uint32_t col)
{
    if (k == 0)
    {
        panel::text(c, "FM", x, y, 6.5f, col, 0.24f);
        return;
    }
    const float s = gfx::circleX() * 0.62f, w = 26 * s, h = 14 * 0.62f, x0 = x - w / 2, y0 = y - h / 2, lw = 1.7f;
    auto L = [&](float ax, float ay, float bx, float by) { gfx::capsule(c, x0 + ax * s, y0 + ay * 0.62f, x0 + bx * s, y0 + by * 0.62f, lw, col); };
    switch (k)
    {
    case 1: L(0, 14, 6, 0), L(6, 0, 13, 14), L(13, 14, 19, 0), L(19, 0, 26, 14); break;   // triangle + triangle
    case 2: L(0, 14, 13, 0), L(13, 0, 13, 14), L(13, 14, 26, 0), L(26, 0, 26, 14); break; // saw + saw
    case 3: L(0, 14, 0, 0), L(0, 0, 13, 0), L(13, 0, 13, 14), L(13, 14, 26, 14); break;   // square + square
    case 4: L(0, 14, 0, 0), L(0, 0, 10, 0), L(10, 0, 10, 14), L(12, 14, 19, 0), L(19, 0, 26, 14); break;
    case 5: L(0, 14, 0, 0), L(0, 0, 10, 0), L(10, 0, 10, 14), L(13, 14, 26, 0), L(26, 0, 26, 14); break;
    default: L(0, 14, 13, 0), L(13, 0, 13, 14), L(13, 14, 19, 0), L(19, 0, 26, 14); break; // saw + triangle
    }
    (void)w;
    (void)h;
}
float waveAngle(double pos) // the selector's angle for a WAVE position (0..6)
{
    return static_cast<float>(M_PI * 0.75 + M_PI * 1.5 * (pos + 0.5) / kWaveModes);
}

// A cheap hash for the plate's grain.
uint32_t grain(uint32_t x, uint32_t y)
{
    uint32_t h = x * 374761393u + y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

// The modulator (0..2) a parameter belongs to, or -1.
int modOf(clap_id id)
{
    if (id >= kM1Mode && id < kM1Mode + 18)
        return static_cast<int>(id - kM1Mode) / 6;
    if (id >= kModExt && id < kModExt + 15)
        return static_cast<int>(id - kModExt) / 5;
    if (id >= kStep && id <= kLastParam)
        return static_cast<int>(id - kStep) / kSteps;
    return -1;
}

uint64_t mixHash(uint64_t h, uint64_t v)
{
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    return h;
}
uint64_t mixHash(uint64_t h, double v)
{
    uint64_t bits;
    std::memcpy(&bits, &v, sizeof bits);
    return mixHash(h, bits);
}

void upper(char* s)
{
    for (; *s; ++s)
        if (*s >= 'a' && *s <= 'z')
            *s = static_cast<char>(*s - 'a' + 'A');
}
} // namespace

// The shape of the panel's pixels (width / height). The SP-16's 7-inch 800 x 480 panel has pixels about 7 % wider
// than tall (a photo of the page measured 1.04-1.10), so round shapes are drawn narrower to look round there. On a
// desktop build (tests, previews) pixels are square, unless TAJFUN_PIXEL_ASPECT says otherwise.
float panelPixelAspect()
{
#if defined(__arm__)
    return 1.07f;
#else
    const char* e = std::getenv("TAJFUN_PIXEL_ASPECT");
    return e ? static_cast<float>(std::atof(e)) : 1.0f;
#endif
}

// ---- Layout -----------------------------------------------------------------------------------------------------

void TajScreen::open(int width, int height)
{
    width_ = width;
    height_ = height;
    gfx::setPixelAspect(panelPixelAspect());
    // Drawn for 780 x 285; given more height (up to kExtraH), the rows spread out and the sliders grow. A smaller
    // canvas would cut the page, so it simply starts at the top left.
    const int extra = std::clamp(height - kBaseH, 0, kExtraH);
    for (int& d : dy_)
        d = 0;
    dy_[kEgLvlKnob] = dy_[kVolumeKnob] = extra / 5;            // top row
    dy_[kWaveSel] = extra / 3;                                 // the selector and its label
    dy_[kResonKnob] = dy_[kAmpTKnob] = extra / 2;              // middle row
    dy_[kCutoffKnob] = dy_[kTuneKnob] = dy_[kFiltTKnob] = dy_[kEgToggle] = extra; // bottom row
    const float sx = gfx::circleX();
    for (const auto& k : kKnobs)
    {
        // What moves: the value line in the band and the notch on the skirt, both inside the band.
        const int cy = k.cy + dy_[k.e], hw = static_cast<int>(std::ceil((k.r + 2) * sx));
        rect_[k.e] = {k.cx - hw, cy - k.r - 2, 2 * hw + 1, 2 * k.r + 5};
    }
    {
        const int hw = static_cast<int>(std::ceil((kWaveSkirt + 1) * sx));
        rect_[kWaveSel] = {kWaveCx - hw, wcy() - static_cast<int>(kWaveSkirt) - 1, 2 * hw + 1, 2 * static_cast<int>(kWaveSkirt) + 3};
    }
    waveTouch_ = kWaveRect;
    waveTouch_.y += dy_[kWaveSel];
    rect_[kEgToggle] = kToggleRect;
    rect_[kEgToggle].y += dy_[kEgToggle];
    // The right half: the logo at the top, then the display, the keys and the sliders, spread over the height given.
    logoY_ = 21;
    const int dispY = 46 + extra * 4 / kExtraH, tabsY = 142 + extra * 8 / kExtraH;
    sTop_ = 183 + extra * 8 / kExtraH;
    sBot_ = 256 + extra * 12 / kExtraH;
    sLabelY_ = sBot_ + 20;
    rect_[kDisplay] = {kDisplayX, dispY, kDisplayW, kDisplayH};
    rect_[kTabs] = {kRightX, tabsY, kRightW, kKeyH + 4};
    rect_[kSliders] = {kRightX + 2, sTop_ - 14, kRightW - 4, sLabelY_ + 8 - (sTop_ - 14)};
    rect_[kWaveLabel] = {}; // printed on the panel
    rect_[kLeftMark] = kLeftMarkRect;
    rect_[kRightMark] = kRightMarkRect;
    renderBackground();
    valid_ = false;
    endDrag();
    synth_.suggestPage(remotePageIndex()); // the encoders follow the half shown as selected
    synth_.screenRendered();
}

// Everything that does not move, drawn once: the plate, the print, the knobs' bodies, the logo.
void TajScreen::renderBackground()
{
    const int W = width_, H = height_;
    bg_.assign(static_cast<size_t>(W) * static_cast<size_t>(H), 0xFF000000u);
    Canvas c(bg_.data(), W, H, W);
    const float sx = gfx::circleX();

    // A matte, powder-coated plate: a little lighter at the top left, darker at the edges, with a fine grain.
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            uint32_t col = gfx::mix(0xFF33373C, 0xFF272A2E, (x / float(W) + y / float(H)) * 0.5f);
            const float dx = x - W * 0.45f, dy = y - H * 0.45f;
            const float v = std::clamp((std::sqrt(dx * dx + dy * dy) - 80) / 480.0f, 0.0f, 1.0f) * 0.28f;
            col = gfx::mix(col, 0xFF000000, v);
            const int n = static_cast<int>(grain(x, y) & 15) - 8; // -8 .. 7
            auto ch = [&](int sh) { return static_cast<uint32_t>(std::clamp(int((col >> sh) & 255) + n / 2, 0, 255)) << sh; };
            bg_[static_cast<size_t>(y) * W + x] = 0xFF000000u | ch(16) | ch(8) | ch(0);
        }
    // Where the halves meet: a fine printed rule.
    c.fill({488, 14, 1, H - 28}, 0xFF1C1E21);
    // Black screws in the corners.
    for (const auto& p : {std::pair{7, 8}, std::pair{773, 8}, std::pair{7, H - 8}, std::pair{773, H - 8}})
    {
        const float x = static_cast<float>(p.first), y = static_cast<float>(p.second);
        gfx::shadow(c, x + 0.5f, y + 1.0f, 3.6f, 2, 0.6f);
        gfx::disc(c, x, y, 3.6f, 0xFF1A1C1F);
        gfx::disc(c, x - 0.9f * sx, y - 0.9f, 2.0f, 0x664A4E53);
        gfx::capsule(c, x - 2.3f, y, x + 2.3f, y, 1.1f, 0xE6000000);
        gfx::capsule(c, x, y - 2.3f, x, y + 2.3f, 1.1f, 0xE6000000);
    }

    // The knobs: band, scale, legends, label, then the skirt and cap.
    for (const auto& k : kKnobs)
    {
        const float cx = static_cast<float>(k.cx), cy = static_cast<float>(k.cy + dy_[k.e]), r = static_cast<float>(k.r);
        const uint32_t ink = k.lime ? kLime : kPrint;
        const float bw = bandWidth(k);
        if (k.big)
            band(c, cx, cy, r + 4.5f, 1.6f, 0, 1, ink);
        if (k.split)
        {
            band(c, cx, cy, r - bw / 2, bw, 0, 0.5f - 0.035f / (1.5f * kPI), ink);
            band(c, cx, cy, r - bw / 2, bw, 0.5f + 0.035f / (1.5f * kPI), 1, ink);
        }
        else
            band(c, cx, cy, r - bw / 2, bw, 0, 1, ink);
        const float a0 = gfx::knobAngle(0), a1 = gfx::knobAngle(1);
        const float ex0 = cx + std::cos(a0) * (r + 2) * sx, ey0 = cy + std::sin(a0) * (r + 2);
        const float ex1 = cx + std::cos(a1) * (r + 2) * sx, ey1 = cy + std::sin(a1) * (r + 2);
        auto small = [&](const char* t, float x, float y) { panel::text(c, t, x, y, 4.7f, ink, 0.26f); };
        if (k.e == kCutoffKnob)
            small("20", ex0 - 9 * sx, ey0 + 4), small("20K", ex1 + 10 * sx, ey1 + 4), small("750", cx, cy - r - 11);
        if (k.e == kTuneKnob)
            small("0", ex0 - 4 * sx, ey0 + 4), small("+2", ex1 + 6 * sx, ey1 + 4), small("+1", cx, cy - r - 7);
        if (k.split)
            small("-", ex0 - 3 * sx, ey0 + 3), small("+", ex1 + 3 * sx, ey1 + 3);
        const float lw = panel::textWidth(k.label, 8.3f);
        panel::text(c, k.label, std::max(cx, lw / 2 + 5), cy + r + 13, 8.3f, ink);
        const float sk = skirtRadius(k);
        skirt(c, cx, cy, sk);
        machinedCap(c, cx, cy, sk * kCapShare);
    }

    // WAVE: seven printed segments, the icons outside them, the big knob, the label.
    {
        const float cx = kWaveCx, cy = static_cast<float>(wcy());
        for (int i = 0; i < kWaveModes; ++i)
        {
            band(c, cx, cy, kWaveBand, kWaveBandW, i / float(kWaveModes) + 0.006f, (i + 1) / float(kWaveModes) - 0.006f, kLime);
            const float a = waveAngle(i);
            waveIcon(c, cx + std::cos(a) * kWaveIconR * sx, cy + std::sin(a) * kWaveIconR, i, kLime);
        }
        skirt(c, cx, cy, kWaveSkirt);
        machinedCap(c, cx, cy, kWaveCap);
        panel::text(c, "WAVE", cx, cy + 62, 8.3f, kLime);
    }

    // The F / A switch's letters.
    {
        const Rect& t = rect_[kEgToggle];
        panel::text(c, "F", t.x + 24.0f, t.y + 16.0f, 8.3f, kPrint);
        panel::text(c, "A", t.x + 24.0f, t.y + 44.0f, 8.3f, kPrint);
    }

    // The logo: wide square letters, solid at the top and striped below, and a brush-script line under them.
    {
        const float lh = 19, ly = static_cast<float>(logoY_);
        panel::Stripes st;
        st.from = ly + 1.2f;
        panel::text(c, "TAJFUN", kLogoCx, ly, lh, kLime, 0.30f, 1.6f, &st);
        // The script line: an outline in black, then the letters, squeezed like everything round.
        const int w = static_cast<int>(subtitle::kWidth * sx + 0.5f);
        const int x0 = static_cast<int>(kLogoCx - w / 2.0f + 14 * sx), y0 = static_cast<int>(ly + lh / 2 + 11) - subtitle::kBaseline;
        for (int y = 0; y < subtitle::kHeight; ++y)
            for (int x = 0; x < w; ++x)
            {
                const float fx = x / sx;
                const int i0 = std::min(static_cast<int>(fx), subtitle::kWidth - 1), i1 = std::min(i0 + 1, subtitle::kWidth - 1);
                const float f = fx - i0;
                auto at = [&](const uint8_t* m) { return m[y * subtitle::kWidth + i0] * (1 - f) + m[y * subtitle::kWidth + i1] * f; };
                c.blend(x0 + x, y0 + y, 0xFF000000, static_cast<int>(at(subtitle::kOutline) * 0.55f));
                c.blend(x0 + x, y0 + y, kPrint, static_cast<int>(at(subtitle::kFill)));
            }
    }

    // A shadow under the display's glass.
    const Rect& d = rect_[kDisplay];
    gfx::roundRect(c, d.x - 2.0f, d.y + 4.0f, d.w + 4.0f, d.h - 8.0f, 2, 0x99000000);
}

int TajScreen::selectedStep(int m) const
{
    return std::clamp(static_cast<int>(synth_.value(tajIndex(modParam(m, kMfP2))) * 15 + 0.5), 0, kSteps - 1);
}

int TajScreen::wcy() const
{
    return kWaveCy0 + dy_[kWaveSel];
}

uint32_t TajScreen::remotePageIndex() const
{
    // Remote pages: 0 Sound, 1 Voice, 2 Amp EG, 3 Filter EG, 4..6 Mod 1..3 (tajfun.cpp).
    if (section_ == kLeft)
        return 0;
    switch (page_)
    {
    case kPgEnv: return editAmp_ ? 2 : 3;
    case kPgVoice: return 1;
    case kPgFx: return 7 + static_cast<uint32_t>(fxSlot_);
    default: return 4 + static_cast<uint32_t>(page_ - kPgMod1);
    }
}

void TajScreen::select(Section s)
{
    if (section_ == s)
        return;
    section_ = s;
    synth_.suggestPage(remotePageIndex());
}

void TajScreen::showPage(Page p)
{
    page_ = p;
    focus_ = 0;
    synth_.suggestPage(remotePageIndex());
}

int TajScreen::sliders(Slider* out) const
{
    switch (page_)
    {
    case kPgEnv:
    {
        const clap_id base = editAmp_ ? kAmpA : kFltA;
        const char* names[5] = {"ATK", "DEC", "SUS", "REL", "VEL"};
        for (int i = 0; i < 5; ++i)
            out[i] = {base + static_cast<clap_id>(i), names[i]};
        return 5;
    }
    case kPgVoice:
        out[0] = {kOscMix, "MIX"};
        out[1] = {kFmAmount, "FM"};
        out[2] = {kFfm, "FFM"};
        out[3] = {kGlide, "GLD"};
        out[4] = {kKeyTrack, "KEY"};
        out[5] = {kDrive, "DRV"};
        return 6;
    case kPgFx:
    {
        if (fxSlot_ == 0)
        {
            const int t = static_cast<int>(synth_.value(tajIndex(kFx1Type)) + 0.5);
            out[0] = {kFx1Type, "TYPE"};
            out[1] = {kFx1Cut, "CUT"};
            out[2] = {kFx1Gain, fxLabel(kFx1Gain, t)};
            out[3] = {kFx1Level, fxLabel(kFx1Level, t)};
            out[4] = {kFx1Mix, "MIX"};
            return 5;
        }
        // The type, the parameters this algorithm uses (moved left), the mix: five or six sliders.
        const clap_id base = fxSlot_ == 1 ? kFx2Type : kFx3Type;
        const int t = static_cast<int>(synth_.value(tajIndex(base)) + 0.5);
        clap_id ids[8];
        const int n = synth_.fxControls(fxSlot_, ids, false);
        for (int i = 0; i < n; ++i)
            out[i] = {ids[i], ids[i] == base ? "TYP" : ids[i] == base + 5 ? "MIX" : fxLabel(ids[i], t)};
        return n;
    }
    default:
    {
        // The source's three parameters, then the selected route's DEST and LVL. In STEP mode the third slider is
        // VAL: the value of the step the second one picks.
        const int m = page_ - kPgMod1;
        const int mode = static_cast<int>(synth_.value(tajIndex(modParam(m, kMfMode))) + 0.5);
        out[0] = {modParam(m, kMfP1), modSourceLabel(mode, 0)};
        out[1] = {modParam(m, kMfP2), modSourceLabel(mode, 1)};
        out[2] = {mode == Modulator::Step ? stepParam(m, selectedStep(m)) : modParam(m, kMfP3), modSourceLabel(mode, 2)};
        out[3] = {routeDest(m, route_[m]), "DEST"};
        out[4] = {routeLevel(m, route_[m]), "LVL"};
        return 5;
    }
    }
}

int TajScreen::sliderX(int i, int count) const
{
    return kSliderCx + static_cast<int>(std::lround((i - (count - 1) / 2.0) * kSliderGap));
}

double TajScreen::normal(clap_id id) const
{
    const ParamInfo& p = synth_.param(tajIndex(id));
    return (synth_.value(tajIndex(id)) - p.min) / (p.max - p.min);
}

void TajScreen::setNormal(clap_id id, double n, PluginBase::Gesture g)
{
    const ParamInfo& p = synth_.param(tajIndex(id));
    n = std::clamp(n, 0.0, 1.0);
    double v = p.min + n * (p.max - p.min);
    if (p.flags & CLAP_PARAM_IS_STEPPED)
        v = std::round(v);
    synth_.editFromScreen(tajIndex(id), v, g);
}

void TajScreen::focus(clap_id id)
{
    focus_ = id;
}

// ---- What each element shows ------------------------------------------------------------------------------------

uint64_t TajScreen::signature(Element e) const
{
    uint64_t h = 1469598103934665603ull + static_cast<uint64_t>(e);
    auto val = [&](clap_id id) { h = mixHash(h, synth_.value(tajIndex(id))); };
    for (const auto& k : kKnobs)
        if (k.e == e)
        {
            val(k.id);
            return mixHash(h, static_cast<uint64_t>(dragId_ == k.id));
        }
    switch (e)
    {
    case kWaveSel:
        val(kWave);
        return mixHash(h, static_cast<uint64_t>(dragWave_));
    case kEgToggle:
        return mixHash(h, static_cast<uint64_t>(editAmp_));
    case kTabs:
        return mixHash(h, static_cast<uint64_t>(page_ * 4 + fxSlot_));
    case kLeftMark:
    case kRightMark:
    case kWaveLabel:
        return mixHash(h, static_cast<uint64_t>(section_));
    case kDisplay:
    {
        h = mixHash(h, static_cast<uint64_t>(page_ * 4 + editAmp_ * 2 + synth_.gate()));
        h = mixHash(h, static_cast<uint64_t>(focus_));
        if (focus_)
            val(focus_);
        if (page_ >= kPgMod1 && page_ <= kPgMod3)
        {
            const int m = page_ - kPgMod1;
            for (int f = 0; f < static_cast<int>(kModFields); ++f)
                val(modParam(m, f));
            for (int i = 0; i < kSteps; ++i)
                val(stepParam(m, i));
            h = mixHash(h, static_cast<uint64_t>(route_[m] + 7));
        }
        if (page_ == kPgVoice)
            for (clap_id id : {kWave, kLegato, kGlideMode})
                val(id);
        if (page_ == kPgFx)
        {
            h = mixHash(h, static_cast<uint64_t>(fxSlot_));
            for (clap_id id = kFx1Type; id <= kLastParam; ++id)
                val(id);
        }
        if (page_ == kPgEnv)
            for (clap_id id = editAmp_ ? kAmpA : kFltA, k = 0; k < 6; ++k)
                val(id + k);
        return h;
    }
    case kSliders:
    {
        Slider s[6];
        const int n = sliders(s);
        h = mixHash(h, static_cast<uint64_t>(page_ * 2 + editAmp_ + fxSlot_ * 64));
        if (page_ >= kPgMod1 && page_ <= kPgMod3)
            val(modParam(page_ - kPgMod1, kMfMode)); // the labels follow the mode
        for (int i = 0; i < n; ++i)
            h = mixHash(h, static_cast<uint64_t>(s[i].label[0] * 256 + s[i].label[1]));
        for (int i = 0; i < n; ++i)
            val(s[i].id);
        return mixHash(h, static_cast<uint64_t>(dragId_));
    }
    default:
        return h;
    }
}

// ---- Painting ---------------------------------------------------------------------------------------------------

uint32_t TajScreen::paint(Canvas& c, bool full, sixteen_screen_rect_t* dirty, uint32_t maxDirty)
{
    synth_.screenRendered();
    if (maxDirty == 0)
    {
        if (full)
            valid_ = false;
        return 0;
    }
    if (c.width() != width_ || c.height() != height_)
        open(c.width(), c.height());

    // A parameter that changed from outside (an encoder, automation, a preset) is shown in the display.
    int changed = 0;
    clap_id first = 0;
    for (uint32_t i = 0; i < kTajParamCount; ++i)
    {
        const double v = synth_.value(i);
        if (haveLast_ && v != lastValues_[i])
        {
            if (! changed++)
                first = synth_.param(i).id;
        }
        lastValues_[i] = v;
    }
    if (haveLast_ && changed > 0 && ! dragId_ && ! dragWave_)
        focus_ = changed <= 2 ? first : 0;
    haveLast_ = true;

    full = full || ! valid_;
    if (full)
    {
        c.setClip({0, 0, c.width(), c.height()});
        c.copyFrom(bg_.data(), width_, {0, 0, c.width(), c.height()});
    }
    Rect painted[kElements];
    uint32_t count = 0;
    for (int i = 0; i < kElements; ++i)
    {
        const auto e = static_cast<Element>(i);
        const uint64_t sig = signature(e);
        if (! full && sig == shown_[i])
            continue;
        const Rect r = rect_[i].intersect({0, 0, c.width(), c.height()});
        shown_[i] = sig;
        if (r.empty())
            continue;
        c.setClip(r);
        draw(c, e);
        painted[count++] = r;
    }
    valid_ = true;

    auto out = [](const Rect& r) {
        return sixteen_screen_rect_t{static_cast<int16_t>(r.x), static_cast<int16_t>(r.y),
                                     static_cast<uint16_t>(r.w), static_cast<uint16_t>(r.h)};
    };
    if (full)
    {
        dirty[0] = out({0, 0, c.width(), c.height()});
        return 1;
    }
    if (count > maxDirty)
    {
        Rect all;
        for (uint32_t i = 0; i < count; ++i)
            all = all.unite(painted[i]);
        dirty[0] = out(all);
        return 1;
    }
    for (uint32_t i = 0; i < count; ++i)
        dirty[i] = out(painted[i]);
    return count;
}

void TajScreen::drawKnob(Canvas& c, Element e, clap_id id, bool bipolar)
{
    for (const auto& k : kKnobs)
    {
        if (k.e != e)
            continue;
        const float v = static_cast<float>(normal(id));
        const float cx = static_cast<float>(k.cx), cy = static_cast<float>(k.cy + dy_[k.e]);
        const float bw = bandWidth(k), sk = skirtRadius(k);
        // The value as a white line along the band (from the middle on a bipolar knob), and the notch.
        const uint32_t line = dragId_ == id ? 0xFFFFFFFF : 0xD9FFFFFF;
        if (bipolar)
            band(c, cx, cy, k.r - bw / 2, 2.6f, std::min(v, 0.5f), std::max(v, 0.5f), line);
        else
            band(c, cx, cy, k.r - bw / 2, 2.6f, 0, v, line);
        notch(c, cx, cy, sk * kCapShare + 2.0f, sk - 2.2f, gfx::knobAngle(v), std::max(2.0f, sk * 0.09f));
    }
}

void TajScreen::draw(Canvas& c, Element e)
{
    const Rect r = rect_[e];
    c.copyFrom(bg_.data(), width_, r); // everything printed under the element; then what moves
    char a[96], b[48];
    auto text = [&](clap_id id, char* out, uint32_t size) {
        const uint32_t i = tajIndex(id);
        const double v = synth_.value(i);
        if (! synth_.paramText(i, v, out, size))
        {
            const ParamInfo& p = synth_.param(i);
            if (p.toText)
                p.toText(v, out, size);
            else
                std::snprintf(out, size, "%g", v);
        }
        upper(out);
    };
    for (const auto& k : kKnobs)
        if (k.e == e)
        {
            drawKnob(c, e, k.id, k.bipolar);
            return;
        }
    switch (e)
    {
    case kWaveSel:
    {
        // WAVE fades between positions: the notch points between two icons while it does.
        const double pos = synth_.value(tajIndex(kWave));
        notch(c, kWaveCx, static_cast<float>(wcy()), kWaveCap + 2.5f, kWaveSkirt - 2.5f, waveAngle(pos), dragWave_ ? 3.6f : 3.2f);
        break;
    }
    case kWaveLabel:
        break; // printed on the panel
    case kLeftMark:
    case kRightMark:
        if ((e == kLeftMark) == (section_ == kLeft))
            gfx::capsule(c, r.x + 16.0f, r.y + 2.0f, r.x + r.w - 16.0f, r.y + 2.0f, 2.5f, 0xE6FFFFFF);
        break;
    case kEgToggle:
    {
        // Two lights: a ring when off, lit and glowing when on.
        for (int i = 0; i < 2; ++i)
        {
            const bool on = (i == 1) == editAmp_;
            const float x = r.x + 10.0f, y = r.y + 16.0f + 28.0f * i;
            if (on)
            {
                glow(c, x, y, 12, kSky, 0.5f);
                gfx::disc(c, x, y, 5, kPrint);
                gfx::disc(c, x - 1.3f * gfx::circleX(), y - 1.5f, 1.6f, 0x99FFFFFF);
            }
            else
                gfx::arc(c, x, y, 4.4f, 1.6f, 0, 2 * kPI - 0.001f, kPrint);
        }
        break;
    }
    case kDisplay:
    {
        c.fill(r, kScreen);
        c.fill({r.x, r.y, r.w, 6}, kLime);
        c.fill({r.x, r.y + r.h - 6, r.w, 6}, kLime);
        const bool modPage = page_ >= kPgMod1 && page_ <= kPgMod3;
        const int m = page_ - kPgMod1;
        const bool focusOnPage = (modPage && modOf(focus_) == m) || (page_ == kPgFx && focus_ >= kFx1Type && focus_ <= kFx3Sync);
        // A parameter's name for the display: the FX ones as the algorithm names them.
        auto nameOf = [&](clap_id id, char* out, uint32_t size) {
            if (id > kFx1Type && id <= kFx3Sync && id != kFx2Type && id != kFx3Type && id != kFx3Sync)
            {
                const clap_id typeId = id < kFx2Type ? kFx1Type : id < kFx3Type ? kFx2Type : kFx3Type;
                const int slot = id < kFx2Type ? 1 : id < kFx3Type ? 2 : 3;
                std::snprintf(out, size, "FX%d %s", slot,
                              fxLabel(id, static_cast<int>(synth_.value(tajIndex(typeId)) + 0.5)));
            }
            else
                std::snprintf(out, size, "%s", synth_.param(tajIndex(id)).name);
            upper(out);
        };
        if (page_ == kPgFx)
        {
            const clap_id typeId = fxSlot_ == 0 ? kFx1Type : fxSlot_ == 1 ? kFx2Type : kFx3Type;
            text(typeId, a, sizeof a);
            c.text(r.x + 12, r.y + 18, a, 2, kDim);
            // The parameter last touched in this slot, or its mix.
            const clap_id first = typeId, last = fxSlot_ == 0 ? kFx1Mix : fxSlot_ == 1 ? kFx2Mix : kFx3Sync;
            const clap_id mixId = last == kFx3Sync ? kFx3Mix : last;
            clap_id shown = focus_ >= first && focus_ <= last ? focus_ : mixId;
            if (shown != first && ! std::strcmp(fxLabel(shown, static_cast<int>(synth_.value(tajIndex(typeId)) + 0.5)), "-"))
                shown = mixId; // a parameter this algorithm does not use: show the mix instead of "- -"
            nameOf(shown, a, sizeof a);
            const char* cap = std::strchr(a, ' ') && shown != first ? std::strchr(a, ' ') + 1 : a;
            c.text(r.x + 12, r.y + 48, cap, 2, kDim);
            text(shown, b, sizeof b);
            c.text(r.x + 12 + tw(cap, 2) + 12, r.y + 44, b, 3, kInk);
            const int t3 = static_cast<int>(synth_.value(tajIndex(kFx3Type)) + 0.5);
            if (fxSlot_ == 2 && (t3 == kDelay || t3 == kPingPong))
            {
                const bool sync = synth_.value(tajIndex(kFx3Sync)) >= 0.5;
                const Rect chip = {r.x + r.w - 68, r.y + 64, 56, 18};
                c.fill(chip, sync ? kLime : kUnlit);
                centred(c, chip.x + chip.w / 2, chip.y + 2, sync ? "SYNC" : "FREE", 2, sync ? kScreen : kDim);
            }
        }
        else if (focus_ && ! focusOnPage)
        {
            nameOf(focus_, a, sizeof a);
            c.text(r.x + 12, r.y + 18, a, 2, kDim);
            text(focus_, b, sizeof b);
            c.text(r.x + 12, r.y + 44, b, 3, kInk);
        }
        else if (modPage)
        {
            // Header: "< LFO >" (tap the left or right of it to change the source) and the sync mode (tap: next).
            const int mode = static_cast<int>(synth_.value(tajIndex(modParam(m, kMfMode))) + 0.5);
            text(modParam(m, kMfMode), b, sizeof b);
            std::snprintf(a, sizeof a, "< %s >", b);
            c.text(r.x + 12, r.y + 12, a, 2, kInk);
            if (mode == Modulator::Lfo || mode == Modulator::Random)
            {
                text(modParam(m, kMfSync), b, sizeof b);
                const Rect chip = {r.x + r.w - 92, r.y + 9, 80, 20};
                c.fill(chip, kLime);
                centred(c, chip.x + chip.w / 2, chip.y + 3, b, 2, kScreen);
            }
            auto route = [&](int k, int y, bool showLetter) {
                const int d = static_cast<int>(synth_.value(tajIndex(routeDest(m, k))) + 0.5);
                const bool sel = k == route_[m];
                char l[2] = {static_cast<char>('A' + k), 0};
                if (showLetter && sel)
                    c.fill({r.x + 6, y - 2, r.w - 12, 17}, 0xFF1D2A36);
                c.text(r.x + 12, y + 1, l, 2, sel ? kSky : kDim);
                c.text(r.x + 34, y + 1, kModDestNames[std::clamp(d, 0, kModDests - 1)], 2,
                       d == kDestOff ? kUnlit : (sel ? kInk : kDim));
                if (d != kDestOff)
                {
                    text(routeLevel(m, k), b, sizeof b);
                    if (char* pc = std::strstr(b, " %"))
                        *pc = 0; // "+45" reads as a percentage here
                    c.text(r.x + r.w - 12 - tw(b, 2), y + 1, b, 2, sel ? kInk : kDim);
                }
            };
            if (mode == Modulator::Step)
            {
                // The steps as bars: the active ones lit, the one being edited framed; then the selected route.
                const int len = 1 + static_cast<int>(synth_.value(tajIndex(modParam(m, kMfP1))) * 15 + 0.5);
                const int sel = selectedStep(m);
                for (int i = 0; i < kSteps; ++i)
                {
                    const int x = r.x + 12 + i * 15, mid = r.y + 51, half = 15;
                    const double v = synth_.value(tajIndex(stepParam(m, i)));
                    c.fill({x, r.y + 36, 12, 31}, 0xFF12171C);
                    c.fill({x, mid, 12, 1}, 0xFF2A3440);
                    if (i < len)
                    {
                        const int hh = static_cast<int>(std::fabs(v) * half + 0.5);
                        c.fill({x, v >= 0 ? mid - hh : mid + 1, 12, hh}, i == sel ? kSky : 0xFF4B6E8C);
                    }
                    if (i == sel)
                        c.outline({x - 2, r.y + 34, 16, 35}, kInk, 1);
                }
                route(route_[m], r.y + 70, false);
            }
            else
                for (int k = 0; k < 3; ++k)
                    route(k, r.y + 32 + k * 17, true);
        }
        else if (page_ == kPgVoice)
        {
            c.text(r.x + 12, r.y + 12, "VOICE", 2, kDim);
            text(kWave, b, sizeof b);
            const int scale = tw(b, 3) <= r.w - 24 ? 3 : 2;
            c.text(r.x + 12, r.y + (scale == 3 ? 34 : 38), b, scale, kInk);
            const bool legato = synth_.value(tajIndex(kLegato)) >= 0.5;
            const bool autoGlide = synth_.value(tajIndex(kGlideMode)) >= 0.5;
            const Rect c1 = {r.x + 12, r.y + 64, 80, 18}, c2 = {r.x + 98, r.y + 64, 128, 18};
            c.fill(c1, legato ? kLime : kUnlit);
            centred(c, c1.x + c1.w / 2, c1.y + 2, "LEGATO", 2, legato ? kScreen : kDim);
            c.fill(c2, autoGlide ? kLime : kUnlit);
            centred(c, c2.x + c2.w / 2, c2.y + 2, "GLIDE AUTO", 2, autoGlide ? kScreen : kDim);
        }
        else
        {
            c.text(r.x + 12, r.y + 18, page_ == kPgEnv ? (editAmp_ ? "AMP EG" : "FILTER EG") : "VOICE", 2, kDim);
            if (page_ == kPgEnv)
            {
                // The envelope's shape, as wide as its times on a log scale.
                const clap_id base = editAmp_ ? kAmpA : kFltA;
                auto w = [&](clap_id id) { return 8 + static_cast<int>(synth_.value(tajIndex(id)) * 60); };
                const int x0 = r.x + 12, bottom = r.y + r.h - 14, top = r.y + 40;
                const int s = bottom - static_cast<int>(synth_.value(tajIndex(base + 2)) * (bottom - top));
                const int x1 = x0 + w(base), x2 = x1 + w(base + 1), x3 = x2 + 50, x4 = x3 + w(base + 3);
                ln(c, x0, bottom, x1, top, kSky, 3);
                ln(c, x1, top, x2, s, kSky, 3);
                ln(c, x2, s, x3, s, kSky, 3);
                ln(c, x3, s, x4, bottom, kSky, 3);
            }
            else
            {
                text(kWave, b, sizeof b);
                c.text(r.x + 12, r.y + 44, b, 3, kInk);
            }
        }
        if (synth_.gate())
            gfx::disc(c, r.x + r.w - 13.5f, r.y + r.h - 19.5f, 5, kLime); // a note is held
        // The glass: a faint reflection across the top left.
        const float gw = r.w * 0.4f, gh = static_cast<float>(r.h), g2 = gw * gw + gh * gh;
        for (int y = r.y + 6; y < r.y + r.h - 6; ++y)
            for (int x = r.x; x < r.x + r.w; ++x)
            {
                const float px = static_cast<float>(x - r.x), py = static_cast<float>(y - r.y);
                if (px > r.w * 0.5f - py / r.h * r.w * 0.22f)
                    break;
                const float t = (px * gw + py * gh) / g2;
                if (t < 1)
                    c.blend(x, y, 0xFFFFFFFF, static_cast<int>(20 * (1 - t)));
            }
        break;
    }
    case kTabs:
    {
        // Grey rubber keys like the panel's buttons; the chosen one lit lime.
        const int current = page_ == kPgFx ? kPgFx + fxSlot_ : page_;
        const float kw = keyWidth();
        for (int i = 0; i < kTabCount; ++i)
        {
            const float x = r.x + i * (kw + kTabGap), y = r.y + 2.0f;
            const bool on = i == current;
            if (on)
                gfx::roundRect(c, x - 2, y - 2, kw + 3, kKeyH + 4.0f, 6, 0x1FC6E05A);
            gfx::roundRect(c, x + 0.5f, y + 2, kw - 1, static_cast<float>(kKeyH), 4, 0x8C000000);
            gfx::roundRectV(c, x + 0.5f, y, kw - 1, static_cast<float>(kKeyH), 4, on ? 0xFFD6E97C : 0xFFB9BDC1,
                            on ? 0xFF9FBD38 : 0xFF8B9095);
            gfx::roundRectV(c, x + 1.5f, y + 1, kw - 3, kKeyH * 0.5f, 3, 0x38FFFFFF, 0x00FFFFFF);
            const int w = Canvas::textColumnsWidth(kTabNames[i], kTabCols, 1);
            c.textColumns(static_cast<int>(std::lround(x + (kw - w) / 2)), static_cast<int>(y) + (kKeyH - 14) / 2,
                          kTabNames[i], kTabCols, 2, 1, kKeyInk);
        }
        break;
    }
    case kSliders:
    {
        // Thin black slots over printed stripes; black caps with a red bar across.
        Slider s[6];
        const int n = sliders(s);
        const int xl = sliderX(0, n) - 13, xr = sliderX(n - 1, n) + 13;
        if (! kLadderSliders)
        {
            for (int y = sBot_ - 33; y < sBot_; y += 3)
                for (int x = xl; x < xr; ++x)
                    c.blend(x, y, kPrint, 115);
            c.fill({xl, sBot_ + 2, xr - xl, 1}, kPrint);
            for (int x = xl; x < xr; ++x)
                c.blend(x, sBot_ + 3, kPrint, 150);
        }
        for (int i = 0; i < n; ++i)
        {
            const float sx = static_cast<float>(sliderX(i, n));
            const float top = static_cast<float>(sTop_), bot = static_cast<float>(sBot_);
            const bool unused = ! std::strcmp(s[i].label, "-");
            // A parameter this algorithm does not use (Ping Pong has one time for both sides, the phaser three
            // controls): an empty, dim slot, and no cap to drag.
            gfx::roundRect(c, sx - 3, top - 8.5f, 6, bot - top + 15, 2.5f, 0x14FFFFFF);
            gfx::roundRect(c, sx - 2.5f, top - 8, 5, bot - top + 14, 2, unused ? 0x73050508 : 0xFF050508);
            if (unused)
                continue;
            const double v = normal(s[i].id);
            const bool lit = dragId_ == s[i].id || focus_ == s[i].id;
            const float yv = bot - static_cast<float>((bot - top) * v);
            if (kLadderSliders)
                for (float yy = bot; yy >= top; yy -= 4)
                {
                    const bool on = yy >= yv + 9;
                    for (float lx : {sx - 13, sx + 4})
                    {
                        if (on && lit)
                            gfx::roundRect(c, lx - 1.5f, yy - 3, 12, 6, 2, 0x296FB6F0);
                        if (on)
                            gfx::roundRectV(c, lx, yy - 1.2f, 9, 2.4f, 0.8f, lit ? 0xFFFFFFFF : 0xFFC3CAD0, lit ? kSky : 0xFF9AA3AB);
                        else
                            gfx::roundRect(c, lx, yy - 1.2f, 9, 2.4f, 0.8f, 0xFF1F2124);
                    }
                }
            const float cw = 24, ch = 12, x0 = sx - cw / 2, y0 = yv - ch / 2;
            gfx::roundRect(c, x0 + 1, y0 + 3, cw, ch, 2, 0x99000000);
            gfx::roundRect(c, x0, y0, cw, ch, 2, 0xFF3A3E43);
            gfx::roundRectV(c, x0 + 0.5f, y0 + 0.5f, cw - 1, ch - 1, 1.8f, 0xFF2A2D31, 0xFF060607);
            gfx::capsule(c, x0 + 2, y0 + 1.5f, x0 + cw - 2, y0 + 1.5f, 1, 0x29FFFFFF);
            if (kLadderSliders)
            {
                gfx::capsule(c, x0 + 3, yv, x0 + cw - 3, yv, 2.2f, lit ? kSky : 0xFFF5F7F9);
                continue;
            }
            gfx::roundRect(c, sx - 10, yv - 2.8f, 20, 5.6f, 1.5f, 0xD9000000);
            gfx::roundRectV(c, sx - 9, yv - 1.8f, 18, 3.6f, 1.2f, lit ? 0xFFFFB09A : 0xFFFF7A5E, lit ? 0xFFD02414 : 0xFFA1140C);
            gfx::capsule(c, sx - 7, yv - 1.0f, sx + 7, yv - 1.0f, 0.8f, 0x8CFFE6D9);
        }
        for (int i = 0; i < n; ++i)
            if (std::strcmp(s[i].label, "-") != 0)
                panel::text(c, s[i].label, static_cast<float>(sliderX(i, n)), static_cast<float>(sLabelY_), 7.6f,
                            dragId_ == s[i].id || focus_ == s[i].id ? kInk : kPrint);
        break;
    }
    default:
        break;
    }
}

// ---- Input ------------------------------------------------------------------------------------------------------

double TajScreen::waveAt(int32_t x, int32_t y, bool* onIcon) const
{
    const double dx = (x - kWaveCx) / gfx::circleX(), dy = y - wcy();
    const double d = std::sqrt(dx * dx + dy * dy);
    if (d > kWaveIconR + 22)
        return -1;
    if (onIcon)
        *onIcon = d > kWaveBand + kWaveBandW / 2 + 3;
    double ang = std::atan2(dy, dx) - M_PI * 0.75; // 0 at the selector's start
    while (ang < 0)
        ang += 2 * M_PI;
    const double t = ang / (M_PI * 1.5);
    if (t > 1.0)
        return t < 1.165 ? kWaveModes - 1 : 0; // the gap at the bottom: the nearest end
    // A segment's middle (where its icon is) is the position itself; between two middles, a fade.
    return std::clamp(t * kWaveModes - 0.5, 0.0, double(kWaveModes - 1));
}

void TajScreen::beginDrag(clap_id id, int32_t x, int32_t y, bool absolute)
{
    dragId_ = id;
    dragAbsolute_ = absolute;
    dragY0_ = y;
    dragStart_ = normal(id);
    focus(id);
    if (absolute)
    {
        Slider s[6];
        const int n = sliders(s);
        for (int i = 0; i < n; ++i)
            if (s[i].id == id)
            {
                setNormal(id, double(sBot_ - y) / double(sBot_ - sTop_), PluginBase::Gesture::Begin);
                return;
            }
    }
    setNormal(id, dragStart_, PluginBase::Gesture::Begin);
}

void TajScreen::dragTo(int32_t x, int32_t y)
{
    if (dragWave_)
    {
        const double w = waveAt(x, y, nullptr);
        if (w >= 0)
            synth_.editFromScreen(tajIndex(kWave), w, PluginBase::Gesture::None);
        return;
    }
    if (! dragId_)
        return;
    if (dragAbsolute_)
    {
        Slider s[6];
        const int n = sliders(s);
        for (int i = 0; i < n; ++i)
            if (s[i].id == dragId_)
                setNormal(dragId_, double(sBot_ - y) / double(sBot_ - sTop_), PluginBase::Gesture::None);
        return;
    }
    // A knob: up turns it up, 160 pixels for the whole range.
    setNormal(dragId_, dragStart_ + double(dragY0_ - y) / 160.0, PluginBase::Gesture::None);
}

void TajScreen::endDrag()
{
    if (dragWave_)
    {
        dragWave_ = false;
        synth_.editFromScreen(tajIndex(kWave), synth_.value(tajIndex(kWave)), PluginBase::Gesture::End);
    }
    if (dragId_)
    {
        const clap_id id = dragId_;
        dragId_ = 0;
        synth_.editFromScreen(tajIndex(id), synth_.value(tajIndex(id)), PluginBase::Gesture::End);
    }
}

bool TajScreen::touch(int32_t phase, int32_t x, int32_t y)
{
    using G = PluginBase::Gesture;
    if (phase == SIXTEEN_TOUCH_MOVE)
    {
        if (! dragId_ && ! dragWave_)
            return false;
        dragTo(x, y);
        return true;
    }
    if (phase == SIXTEEN_TOUCH_UP)
    {
        if (! dragId_ && ! dragWave_)
            return false;
        dragTo(x, y);
        endDrag();
        return true;
    }
    if (phase != SIXTEEN_TOUCH_DOWN)
        return false;
    endDrag(); // a lost UP: end the old drag first
    // A touch selects the half it lands in (the F / A switch belongs to the envelopes, on the right).
    select(x < kSplitX && ! rect_[kEgToggle].contains(x, y) ? kLeft : kRight);

    // Knobs: the nearest whose ring or label is under the finger (their rectangles may overlap).
    const KnobSpec* best = nullptr;
    int bestD = 1 << 30;
    for (const auto& k : kKnobs)
    {
        const int dx = static_cast<int>((x - k.cx) / gfx::circleX()), dy = y - (k.cy + dy_[k.e]), d = dx * dx + dy * dy;
        const int lw = static_cast<int>(panel::textWidth(k.label, 8.3f));
        const bool onLabel = std::abs(dx) <= lw / 2 + 4 && dy >= k.r && dy <= k.r + 22;
        if ((d <= (k.r + 10) * (k.r + 10) || onLabel) && d < bestD)
            best = &k, bestD = d;
    }
    if (best)
    {
        beginDrag(best->id, x, y, false);
        return true;
    }
    if (waveTouch_.contains(x, y))
    {
        bool onIcon = false;
        double w = waveAt(x, y, &onIcon);
        if (w < 0)
            return false;
        if (onIcon)
            w = std::round(w); // a tap on an icon picks that wave exactly; a drag on the ring fades
        dragWave_ = true;
        focus(kWave);
        synth_.editFromScreen(tajIndex(kWave), w, G::Begin);
        return true;
    }
    if (rect_[kEgToggle].contains(x, y))
    {
        editAmp_ = ! editAmp_;
        showPage(kPgEnv);
        return true;
    }
    if (rect_[kTabs].contains(x, y))
    {
        const int i = std::clamp(static_cast<int>((x - rect_[kTabs].x) / (keyWidth() + kTabGap)), 0, kTabCount - 1);
        if (i >= kPgFx)
            fxSlot_ = i - kPgFx;
        showPage(static_cast<Page>(std::min(i, static_cast<int>(kPgFx))));
        return true;
    }
    if (rect_[kDisplay].contains(x, y) && page_ == kPgFx)
    {
        const Rect& r = rect_[kDisplay];
        const int t3 = static_cast<int>(synth_.value(tajIndex(kFx3Type)) + 0.5);
        if (fxSlot_ == 2 && (t3 == kDelay || t3 == kPingPong) && y >= r.y + 56 && x >= r.x + r.w - 76)
        {
            synth_.editFromScreen(tajIndex(kFx3Sync), synth_.value(tajIndex(kFx3Sync)) >= 0.5 ? 0 : 1, G::Single);
            return true;
        }
        return true;
    }
    if (rect_[kDisplay].contains(x, y) && page_ >= kPgMod1 && page_ <= kPgMod3)
    {
        const Rect& r = rect_[kDisplay];
        const int m = page_ - kPgMod1;
        const clap_id modeId = modParam(m, kMfMode);
        const int mode = static_cast<int>(synth_.value(tajIndex(modeId)) + 0.5);
        if (y < r.y + 30)
        {
            if (x >= r.x + r.w - 96) // the sync mode: FREE, KEY, BPM, BPM KEY
            {
                if (mode != Modulator::Lfo && mode != Modulator::Random)
                    return true;
                const clap_id id = modParam(m, kMfSync);
                const int next = (static_cast<int>(synth_.value(tajIndex(id)) + 0.5) + 1) % kSyncModes;
                synth_.editFromScreen(tajIndex(id), next, G::Single);
            }
            else // "< LFO >": the left of it steps back, the right forward
            {
                const int step = x < r.x + 40 ? -1 : 1;
                synth_.editFromScreen(tajIndex(modeId), (mode + step + kModModes) % kModModes, G::Single);
            }
            focus_ = 0;
            return true;
        }
        if (mode == Modulator::Step)
        {
            if (y < r.y + 68 && x >= r.x + 10 && x < r.x + 12 + kSteps * 15) // a bar: edit that step
            {
                const int i = std::clamp((x - r.x - 12) / 15, 0, kSteps - 1);
                synth_.editFromScreen(tajIndex(modParam(m, kMfP2)), i / 15.0, G::Single);
            }
            else if (y >= r.y + 68) // the route line: the next route
                route_[m] = (route_[m] + 1) % 3;
        }
        else if (y >= r.y + 30)
            route_[m] = std::clamp((y - (r.y + 30)) / 17, 0, 2);
        focus_ = 0;
        return true;
    }
    if (rect_[kDisplay].contains(x, y) && page_ == kPgVoice)
    {
        const Rect& r = rect_[kDisplay];
        if (y >= r.y + 60)
        {
            if (x < r.x + 95)
                synth_.editFromScreen(tajIndex(kLegato), synth_.value(tajIndex(kLegato)) >= 0.5 ? 0 : 1, G::Single);
            else if (x < r.x + 230)
                synth_.editFromScreen(tajIndex(kGlideMode), synth_.value(tajIndex(kGlideMode)) >= 0.5 ? 0 : 1,
                                      G::Single);
        }
        return true;
    }
    if (rect_[kSliders].contains(x, y))
    {
        Slider s[6];
        const int n = sliders(s);
        const int i = std::clamp(static_cast<int>(std::lround((x - kSliderCx) / double(kSliderGap) + (n - 1) / 2.0)), 0, n - 1);
        if (! std::strcmp(s[i].label, "-"))
            return true; // unused here: nothing to move
        beginDrag(s[i].id, x, y, true);
        return true;
    }
    return true; // the background of a half: the touch selected it
}

bool TajScreen::selectorTurn(int32_t delta)
{
    if (section_ == kRight)
    {
        // Right half: the big knob steps through ENV, OSC, M1-M3, FX1, FX2, FX3, and the encoders follow.
        const int step = delta > 0 ? 1 : delta < 0 ? -1 : 0;
        const int now = page_ == kPgFx ? kPgFx + fxSlot_ : page_;
        const int next = std::clamp(now + step, 0, kPgFx + 2);
        if (next == now)
            return false;
        if (next >= kPgFx)
            fxSlot_ = next - kPgFx;
        showPage(static_cast<Page>(std::min(next, static_cast<int>(kPgFx))));
        return true;
    }
    // Left half: the big knob turns WAVE, like the selector on the panel.
    const uint32_t i = tajIndex(kWave);
    const double now = synth_.value(i);
    // Tenths of a position per click: ten clicks from one wave to the next, through the fade.
    const double next =
        std::clamp(std::round((now + (delta > 0 ? 0.1 : delta < 0 ? -0.1 : 0)) * 10) / 10, 0.0, double(kWaveModes - 1));
    if (next == now)
        return false;
    focus(kWave);
    synth_.editFromScreen(i, next, PluginBase::Gesture::Single);
    return true;
}

bool TajScreen::selectorPush()
{
    select(section_ == kLeft ? kRight : kLeft); // the push switches halves
    return true;
}

bool TajScreen::knobs(uint32_t ids[6], char* tab, uint32_t tabSize) const
{
    const RemotePage& p = synth_.remotePage(remotePageIndex());
    clap_id all[8];
    synth_.pageParams(remotePageIndex(), all);
    for (int i = 0; i < 6; ++i)
        ids[i] = all[i];
    std::snprintf(tab, tabSize, "%s", p.name);
    return true;
}

// ---- The two versions of the extension --------------------------------------------------------------------------

namespace
{
TajScreen& screenOf(const void* plugin)
{
    return static_cast<Tajfun*>(PluginBase::from(plugin))->screen();
}
bool preferredSize(const void*, uint16_t* w, uint16_t* h)
{
    *w = kBaseW;
    *h = kBaseH + kExtraH; // a host that allows it gives the extra rows (freesp16's PLUGIN page); others 285
    return true;
}
void open2(const void* p, uint16_t w, uint16_t h)
{
    screenOf(p).open(w, h);
}
void close2(const void* p)
{
    screenOf(p).close();
}
uint32_t render2(const void* p, const sixteen_screen_surface_t* s, bool full, sixteen_screen_rect_t* dirty,
                 uint32_t max)
{
    Canvas c(s->pixels, s->width, s->height, s->stride);
    return screenOf(p).paint(c, full, dirty, max);
}
bool touch2(const void* p, int32_t phase, int32_t x, int32_t y)
{
    return screenOf(p).touch(phase, x, y);
}
bool turn2(const void* p, int32_t delta)
{
    return screenOf(p).selectorTurn(delta);
}
bool push2(const void* p)
{
    return screenOf(p).selectorPush();
}
void open1(const void* p)
{
    screenOf(p).open(SIXTEEN_SCREEN_V1_WIDTH, SIXTEEN_SCREEN_V1_HEIGHT);
}
bool render1(const void* p, const sixteen_screen_surface_v1_t* s, bool full)
{
    Canvas c(s->pixels, s->width, s->height, s->stride);
    sixteen_screen_rect_t dirty[SIXTEEN_SCREEN_MAX_DIRTY];
    return screenOf(p).paint(c, full, dirty, SIXTEEN_SCREEN_MAX_DIRTY) > 0;
}
bool push1(const void* p)
{
    return screenOf(p).selectorPush();
}
bool knobs1(const void* p, uint32_t ids[SIXTEEN_SCREEN_V1_KNOB_COUNT], char tab[SIXTEEN_SCREEN_V1_TAB_NAME_SIZE])
{
    return screenOf(p).knobs(ids, tab, SIXTEEN_SCREEN_V1_TAB_NAME_SIZE);
}
} // namespace

const sixteen_plugin_screen_t TajScreen::kVersion2 = {sizeof(sixteen_plugin_screen_t),
                                                      SIXTEEN_SCREEN_VERSION,
                                                      preferredSize,
                                                      open2,
                                                      close2,
                                                      render2,
                                                      touch2,
                                                      turn2,
                                                      push2};

const sixteen_plugin_screen_v1_t TajScreen::kVersion1 = {open1, close2, render1, touch2, turn2, push1, knobs1};

} // namespace tpl

