// SPDX-License-Identifier: MIT
//
// Tajfun's page, laid out like a hardware panel. Left, the "analog" part: fixed knobs for the filter, a big WAVE
// selector with TUNE 2, and the amp. Right, the "digital" part: a display that shows the parameter last touched or
// turned, page buttons, and five or six sliders whose meaning follows the page (envelopes, voice, modulators).
//
// Each knob, the selector, the display, the page buttons and the sliders are separate elements with rectangles that
// never overlap. render repaints only the elements whose content changed and reports their rectangles (SPEC 9).
#include "gfx.h"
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
// The cool palette: lime for the oscillators, sky blue for filter, amp and modulation, on dark graphite.
constexpr uint32_t kGround = 0xFF0E1216, kPanel = 0xFF22282F, kInk = 0xFFEEF1F3, kDim = 0xFF8C96A0,
                   kLime = 0xFFC6E05A, kSky = 0xFF6FB6F0, kScreen = 0xFF07090B, kUnlit = 0xFF3A4048,
                   kWell = 0xFF39414A, kCapRim = 0xFF0E1114, kCap = 0xFFB9C0C6, kCapHi = 0xFFD5DADE,
                   kPointer = 0xFF15191D, kTrack = 0xFF07090B;
constexpr int kBaseW = 780, kBaseH = 285, kExtraH = 15; // 285 is the standard's canvas; up to 15 more if given

struct KnobSpec
{
    TajScreen::Element e;
    clap_id id;
    int cx, cy, r;
    const char* label;
    bool bipolar;
    bool lime;
    Rect rect;
};
// Positions on the 780 x 285 canvas; open() scales them to the canvas the host gives.
const KnobSpec kKnobs[] = {
    // Arranged as on the hardware panel: EG level, reso and the big cutoff down the left; WAVE with TUNE 2 under it
    // in the middle; volume, amp time and the big filter time down the right; the F / A switch beside them.
    // The rectangle is worked out in open() from the ring and the label.
    {TajScreen::kEgLvlKnob, kEgLevel, 91, 43, 30, "EG LVL", true, false, {}},
    {TajScreen::kResonKnob, kReson, 37, 129, 28, "RESON", false, false, {}},
    {TajScreen::kCutoffKnob, kCutoff, 111, 219, 44, "CUTOFF", false, false, {}},
    {TajScreen::kTuneKnob, kTune2, 231, 217, 26, "TUNE 2", false, true, {}},
    {TajScreen::kVolumeKnob, kVolume, 370, 43, 30, "VOLUME", false, false, {}},
    {TajScreen::kAmpTKnob, kAmpTime, 426, 130, 28, "AMP T", true, false, {}},
    {TajScreen::kFiltTKnob, kFltTime, 350, 220, 44, "FILT T", true, false, {}},
};
constexpr int kWaveCx = 231, kWaveCy0 = 103, kWaveR = 58; // wcy()0: on a 285-pixel canvas
const Rect kWaveRect = {132, 4, 200, 152};
const Rect kToggleRect = {428, 196, 58, 60};
const Rect kDisplayRect = {502, 10, 266, 92};
const Rect kTabsRect = {492, 110, 286, 28}; // the right card's full width: as much room per tab as there is
const Rect kSlidersRect = {494, 144, 282, 141};
const Rect kWaveLabelRect = {195, 156, 72, 18}; // under the selector, above TUNE 2
const Rect kLeftMarkRect = {0, 0, 486, 5};      // the bar that shows which half is selected
const Rect kRightMarkRect = {490, 0, 290, 5};
constexpr int kSplitX = 488;                    // touches left of this belong to the left half
// Eight tabs: the five pages, then the FX page once per slot.
constexpr int kTabCount = 8;
const char* const kTabNames[kTabCount] = {"ENV", "OSC", "MOD1", "MOD2", "MOD3", "FX1", "FX2", "FX3"};
// The tab labels: the 5 x 7 font with its columns 2, 1, 1, 1, 2 pixels wide and rows 2 high, so "MOD1" fits a
// 35-pixel tab at the height of the other labels.
constexpr int kTabCols[5] = {2, 1, 1, 1, 2};

int tw(const char* s, int scale)
{
    return static_cast<int>(std::strlen(s)) * 6 * scale - scale;
}
void centred(Canvas& c, int cx, int y, const char* s, int scale, uint32_t colour)
{
    c.text(cx - tw(s, scale) / 2, y, s, scale, colour);
}

// An arc of the knob's 270 degrees, from fraction t0 to t1: a smooth ring with square ends, like a printed collar.
void arc(Canvas& c, int cx, int cy, int r, double t0, double t1, uint32_t colour, int thickness)
{
    if (t1 - t0 < 1e-4)
        return;
    gfx::arc(c, static_cast<float>(cx), static_cast<float>(cy), static_cast<float>(r), static_cast<float>(thickness),
             gfx::knobAngle(static_cast<float>(t0)), gfx::knobAngle(static_cast<float>(t1)), colour, false);
}

// The metal cap: rim, face, highlight and a pointer, all anti-aliased.
void cap(Canvas& c, int cx, int cy, int r, double v)
{
    const float x = static_cast<float>(cx), y = static_cast<float>(cy), rr = static_cast<float>(r);
    gfx::disc(c, x, y, rr, kCapRim);
    gfx::disc(c, x, y, rr - 4, kCap);
    gfx::disc(c, x - (rr - 4) / 4 * gfx::circleX(), y - (rr - 4) / 4, (rr - 4) / 2, kCapHi);
    const float a = gfx::knobAngle(static_cast<float>(v));
    const float sx = gfx::circleX(); // round on the panel: x positions on a circle are squeezed like the circle
    gfx::capsule(c, x + (rr - 14) * std::cos(a) * 0.3f * sx, y + (rr - 14) * std::sin(a) * 0.3f, x + (rr - 6) * std::cos(a) * sx,
                 y + (rr - 6) * std::sin(a), 3.0f, kPointer);
}

// A 2-pixel anti-aliased stroke, for the small drawings (wave icons, the envelope sketch).
void ln(Canvas& c, int x0, int y0, int x1, int y1, uint32_t colour, int width = 2)
{
    gfx::capsule(c, x0 + 0.5f, y0 + 0.5f, x1 + 0.5f, y1 + 0.5f, static_cast<float>(width), colour);
}

// The WAVE selector's seven little icons, 26 x 14.
void waveIcon(Canvas& c, int x, int y, int k, uint32_t col)
{
    const int w = 26, h = 14, m = x + w / 2;
    switch (k)
    {
    case 0: // the letters FM, as smooth strokes (not pixels), two thirds of the icons' size
    {
        const float ox = x + 4.5f, oy = y + 2.5f, k = 0.67f;
        auto st = [&](float x0, float y0, float x1, float y1) {
            gfx::capsule(c, ox + x0 * k, oy + y0 * k, ox + x1 * k, oy + y1 * k, 2.0f, col);
        };
        st(2, 1, 2, 14), st(2, 1, 10, 1), st(2, 7.5f, 8.5f, 7.5f);                         // F
        st(14, 14, 14, 1), st(14, 1, 19.5f, 10), st(19.5f, 10, 25, 1), st(25, 1, 25, 14); // M
        break;
    }
    case 1: // triangle + triangle
        ln(c, x, y + h, x + 6, y, col, 2), ln(c, x + 6, y, x + 13, y + h, col, 2);
        ln(c, x + 13, y + h, x + 19, y, col, 2), ln(c, x + 19, y, x + 26, y + h, col, 2);
        break;
    case 2: // saw + saw
        ln(c, x, y + h, x + 13, y, col, 2), ln(c, x + 13, y, x + 13, y + h, col, 2);
        ln(c, x + 13, y + h, x + 26, y, col, 2), ln(c, x + 26, y, x + 26, y + h, col, 2);
        break;
    case 3: // square + square
        ln(c, x, y + h, x, y, col, 2), ln(c, x, y, m, y, col, 2);
        ln(c, m, y, m, y + h, col, 2), ln(c, m, y + h, x + w, y + h, col, 2);
        break;
    case 4: // square + triangle
        ln(c, x, y + h, x, y, col, 2), ln(c, x, y, x + 10, y, col, 2), ln(c, x + 10, y, x + 10, y + h, col, 2);
        ln(c, x + 12, y + h, x + 19, y, col, 2), ln(c, x + 19, y, x + 26, y + h, col, 2);
        break;
    case 5: // square + saw
        ln(c, x, y + h, x, y, col, 2), ln(c, x, y, x + 10, y, col, 2), ln(c, x + 10, y, x + 10, y + h, col, 2);
        ln(c, x + 13, y + h, x + 26, y, col, 2), ln(c, x + 26, y, x + 26, y + h, col, 2);
        break;
    default: // saw + triangle
        ln(c, x, y + h, x + 13, y, col, 2), ln(c, x + 13, y, x + 13, y + h, col, 2);
        ln(c, x + 13, y + h, x + 19, y, col, 2), ln(c, x + 19, y, x + 26, y + h, col, 2);
        break;
    }
}

uint32_t mixColour(uint32_t a, uint32_t b, float t)
{
    auto ch = [&](int sh) {
        return static_cast<uint32_t>(((a >> sh) & 255) * (1.0f - t) + ((b >> sh) & 255) * t + 0.5f) << sh;
    };
    return 0xFF000000u | ch(16) | ch(8) | ch(0);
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
    trackH_ = 100 + extra;
    for (const auto& k : kKnobs)
    {
        // The ring and the label. Neighbours' rectangles may overlap: each knob erases only its own shapes.
        const int half = std::max(k.r + 5, tw(k.label, 2) / 2 + 3);
        rect_[k.e] = {k.cx - half, (k.cy + dy_[k.e]) - k.r - 5, 2 * half, 2 * k.r + 10 + 20};
    }
    rect_[kWaveSel] = kWaveRect;
    rect_[kEgToggle] = kToggleRect;
    rect_[kEgToggle].y += dy_[kEgToggle];
    rect_[kWaveSel].y += dy_[kWaveSel];
    rect_[kDisplay] = kDisplayRect;
    rect_[kTabs] = kTabsRect;
    rect_[kSliders] = kSlidersRect;
    rect_[kWaveLabel] = kWaveLabelRect;
    rect_[kWaveLabel].y += dy_[kWaveSel];
    rect_[kSliders].h += extra;
    rect_[kLeftMark] = kLeftMarkRect;
    rect_[kRightMark] = kRightMarkRect;
    valid_ = false;
    endDrag();
    synth_.suggestPage(remotePageIndex()); // the encoders follow the half shown as selected
    synth_.screenRendered();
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

Rect TajScreen::sliderTrack(int i, int count) const
{
    const Rect& r = rect_[kSliders];
    const int colW = r.w / count;
    const int cx = r.x + colW * i + colW / 2;
    return {cx - 16, r.y + 8, 32, trackH_ + 4}; // the touch column of one slider (the track is its middle)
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
        c.fill({0, 0, c.width(), c.height()}, kGround);
        c.fill({0, 0, 486, c.height()}, kPanel);
        c.fill({490, 0, kBaseW - 490, c.height()}, kPanel);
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

void TajScreen::drawKnob(Canvas& c, Element e, clap_id id, const char* label, bool bipolar, uint32_t colour)
{
    for (const auto& k : kKnobs)
    {
        if (k.e != e)
            continue;
        const double v = normal(id);
        const int ring = k.r;
        const int lw = tw(label, 2);
        gfx::disc(c, k.cx, (k.cy + dy_[k.e]), ring + 5, kPanel); // erase our own ring and cap, and nothing around them
        c.fill({k.cx - lw / 2 - 2, (k.cy + dy_[k.e]) + ring + 4, lw + 4, 17}, kPanel);
        arc(c, k.cx, (k.cy + dy_[k.e]), ring, 0, 1, kUnlit, 7);
        if (bipolar)
            arc(c, k.cx, (k.cy + dy_[k.e]), ring, std::min(v, 0.5), std::max(v, 0.5), colour, 7);
        else if (v > 0.001)
            arc(c, k.cx, (k.cy + dy_[k.e]), ring, 0, v, colour, 7);
        cap(c, k.cx, (k.cy + dy_[k.e]), ring - 8, v);
        if (dragId_ == id)
            c.outline({k.cx - ring - 6, (k.cy + dy_[k.e]) - ring - 6, 2 * ring + 12, 2 * ring + 12}, kWell, 1);
        centred(c, k.cx, (k.cy + dy_[k.e]) + ring + 5, label, 2, colour);
    }
}

void TajScreen::draw(Canvas& c, Element e)
{
    const Rect r = rect_[e];
    if (e >= kEgToggle && e != kWaveLabel) // elements with a panel of their own; knobs and WAVE erase just themselves
        c.fill(r, kPanel);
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
            drawKnob(c, e, k.id, k.label, k.bipolar, k.lime ? kLime : kSky);
            return;
        }
    switch (e)
    {
    case kWaveSel:
    {
        // WAVE fades between positions: each segment (and icon) is lit as much as its position sounds.
        const double pos = synth_.value(tajIndex(kWave));
        auto weight = [&](int i) { return static_cast<float>(std::max(0.0, 1.0 - std::fabs(pos - i))); };
        gfx::disc(c, kWaveCx, wcy(), kWaveR + 8, kPanel); // erase only the ring, the cap and the icons
        for (int i = 0; i < kWaveModes; ++i)
        {
            const double ang = M_PI * 0.75 + M_PI * 1.5 * (i + 0.5) / kWaveModes;
            c.fill({kWaveCx + static_cast<int>((kWaveR + 24) * std::cos(ang) * gfx::circleX()) - 15,
                    wcy() + static_cast<int>((kWaveR + 22) * std::sin(ang)) - 9, 31, 19},
                   kPanel);
        }
        for (int i = 0; i < kWaveModes; ++i)
        {
            const double t0 = static_cast<double>(i) / kWaveModes + 0.012, t1 = static_cast<double>(i + 1) / kWaveModes - 0.012;
            const uint32_t ring = mixColour(kWell, kLime, weight(i));
            arc(c, kWaveCx, wcy(), kWaveR, t0, t1, ring, 12);
            arc(c, kWaveCx, wcy(), kWaveR - 5, t0, t1, ring, 4);
            const double ang = M_PI * 0.75 + M_PI * 1.5 * (i + 0.5) / kWaveModes;
            waveIcon(c, kWaveCx + static_cast<int>((kWaveR + 24) * std::cos(ang) * gfx::circleX()) - 13,
                     wcy() + static_cast<int>((kWaveR + 22) * std::sin(ang)) - 7, i, mixColour(kDim, kLime, weight(i)));
        }
        gfx::disc(c, kWaveCx, wcy(), kWaveR - 14, kCapRim);
        gfx::disc(c, kWaveCx, wcy(), kWaveR - 19, kCap);
        gfx::disc(c, kWaveCx - 8 * gfx::circleX(), wcy() - 8, (kWaveR - 19) / 2.0f, kCapHi);
        const double ang = M_PI * 0.75 + M_PI * 1.5 * (pos + 0.5) / kWaveModes;
        gfx::capsule(c, kWaveCx + 10 * std::cos(ang) * gfx::circleX(), wcy() + 10 * std::sin(ang),
                     kWaveCx + (kWaveR - 23) * std::cos(ang) * gfx::circleX(),
                     wcy() + (kWaveR - 23) * std::sin(ang), 4.0f, kPointer);
        break;
    }
    case kWaveLabel:
        c.fill({kWaveCx - tw("WAVE", 2) / 2 - 3, wcy() + kWaveR - 4, tw("WAVE", 2) + 6, 18}, kPanel);
        // Just under the selector's cap, close as the other knobs' labels sit to theirs.
        centred(c, kWaveCx, wcy() + kWaveR - 3, "WAVE", 2, kLime);
        break;
    case kLeftMark:
    case kRightMark:
        if ((e == kLeftMark) == (section_ == kLeft))
            gfx::capsule(c, r.x + 14.0f, r.y + 2.0f, r.x + r.w - 14.0f, r.y + 2.0f, 4.0f, kInk);
        break;
    case kEgToggle:
    {
        gfx::disc(c, r.x + 8.5f, r.y + 16.5f, 7, editAmp_ ? kUnlit : kSky);
        c.text(r.x + 20, r.y + 10, "F", 2, editAmp_ ? kDim : kInk);
        gfx::disc(c, r.x + 8.5f, r.y + 44.5f, 7, editAmp_ ? kSky : kUnlit);
        c.text(r.x + 20, r.y + 38, "A", 2, editAmp_ ? kInk : kDim);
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
        break;
    }
    case kTabs:
    {
        const int current = page_ == kPgFx ? kPgFx + fxSlot_ : page_;
        for (int i = 0; i < kTabCount; ++i)
        {
            const int x0 = r.x + i * r.w / kTabCount, x1 = r.x + (i + 1) * r.w / kTabCount - 1;
            const Rect t = {x0, r.y, x1 - x0, r.h};
            const bool on = i == current;
            c.fill(t, on ? kLime : kUnlit);
            const int w = Canvas::textColumnsWidth(kTabNames[i], kTabCols, 1);
            c.textColumns(t.x + (t.w - w + 1) / 2, t.y + 7, kTabNames[i], kTabCols, 2, 1, on ? kScreen : kDim);
        }
        break;
    }
    case kSliders:
    {
        Slider s[6];
        const int n = sliders(s);
        for (int i = 0; i < n; ++i)
        {
            const Rect col = sliderTrack(i, n);
            const int cx = col.x + col.w / 2, top = col.y + 2, h = trackH_;
            if (! std::strcmp(s[i].label, "-"))
            {
                // A parameter this algorithm does not use (Ping Pong has one time for both sides, the phaser three
                // controls): an empty, dim track, and no handle to drag.
                c.fill({cx - 1, top, 2, h}, kUnlit);
                continue;
            }
            const double v = normal(s[i].id);
            const bool lit = dragId_ == s[i].id || focus_ == s[i].id;
            c.fill({cx - 3, top, 6, h}, kTrack);
            const ParamInfo& p = synth_.param(tajIndex(s[i].id));
            const int fxType =
                s[i].id > kFx3Type ? static_cast<int>(synth_.value(tajIndex(kFx3Type)) + 0.5)
                                   : static_cast<int>(synth_.value(tajIndex(kFx2Type)) + 0.5);
            if (p.min < 0 || fxBipolar(s[i].id, fxType)) // bipolar: the ladder grows from the middle
            {
                const int mid = top + h / 2, y = top + h - static_cast<int>(h * v);
                for (int yy = std::min(mid, y); yy <= std::max(mid, y); yy += 6)
                    c.fill({cx - 15, yy, 30, 2}, lit ? kSky : kUnlit);
            }
            else
                for (int yy = top + h - 4; yy > top + h - static_cast<int>(h * v); yy -= 6)
                    c.fill({cx - 15, yy, 30, 2}, lit ? kSky : kUnlit);
            const int ky = top + h - static_cast<int>(h * v);
            c.fill({cx - 13, ky - 8, 26, 16}, kCapRim);
            c.fill({cx - 13, ky - 1, 26, 3}, kInk);
            centred(c, cx, top + h + 12, s[i].label, 2, lit ? kSky : kDim);
        }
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
    if (d > kWaveR + 40)
        return -1;
    if (onIcon)
        *onIcon = d > kWaveR + 8;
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
                const Rect col = sliderTrack(i, n);
                const double v = 1.0 - double(y - col.y - 2) / double(trackH_);
                setNormal(id, v, PluginBase::Gesture::Begin);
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
                setNormal(dragId_, 1.0 - double(y - sliderTrack(i, n).y - 2) / double(trackH_), PluginBase::Gesture::None);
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
        const int lw = tw(k.label, 2);
        const bool onLabel = std::abs(dx) <= lw / 2 + 4 && dy >= k.r && dy <= k.r + 22;
        if ((d <= (k.r + 10) * (k.r + 10) || onLabel) && d < bestD)
            best = &k, bestD = d;
    }
    if (best)
    {
        beginDrag(best->id, x, y, false);
        return true;
    }
    if (rect_[kWaveSel].contains(x, y))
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
        const int i = std::clamp((x - rect_[kTabs].x) * kTabCount / rect_[kTabs].w, 0, kTabCount - 1);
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
        const int colW = rect_[kSliders].w / n;
        const int i = std::clamp((x - rect_[kSliders].x) / colW, 0, n - 1);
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

