// SPDX-License-Identifier: MIT
#include "tajfun_fx.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace tpl
{

namespace
{
constexpr float kQuiet = 7.6e-6f; // about -102 dBFS
constexpr float kTwoPi = 2.0f * kPi;

uint32_t pow2Above(uint32_t n)
{
    uint32_t p = 1;
    while (p < n)
        p <<= 1;
    return p;
}

// 4 + 4 second-order allpasses whose outputs are 90 degrees apart over the audio band (Olli Niemitalo's design).
constexpr float kHilA[4] = {0.6923878f, 0.9360654322959f, 0.9882295226860f, 0.9987488452737f};
constexpr float kHilB[4] = {0.4021921162426f, 0.8561710882420f, 0.9722909545651f, 0.9952884791278f};

// Feedback-delay-network line lengths at 44.1 kHz (mutually prime), for the size 1.0.
constexpr float kLineBase[8] = {1031, 1327, 1523, 1801, 2053, 2311, 2579, 2903};
constexpr float kDiffBase[4] = {142, 107, 379, 277};
constexpr float kMaxSize = 1.6f;
constexpr float kCloudFeed = 0.75f; // at FEED 100 % the cloud hangs for tens of seconds but dies

float bip(float v) // a -1..1 parameter's dead centre
{
    return std::fabs(v) < 0.02f ? 0.0f : v;
}
} // namespace

// ---- Delay line -------------------------------------------------------------------------------------------------

void Delay::allocate(uint32_t frames)
{
    const uint32_t n = pow2Above(frames + 4);
    buf_.assign(n, 0.0f);
    mask_ = n - 1;
    pos_ = 0;
}

void Delay::clear()
{
    std::fill(buf_.begin(), buf_.end(), 0.0f);
    pos_ = 0;
}

void FxChain::Hilbert::run(float x, float& i, float& q)
{
    float a = x, b = x;
    for (int k = 0; k < 4; ++k)
    {
        const float ya0 = kHilA[k] * (a + ya[k][1]) - xa[k][1];
        xa[k][1] = xa[k][0], xa[k][0] = a;
        ya[k][1] = ya[k][0], ya[k][0] = ya0;
        a = ya0;
        const float yb0 = kHilB[k] * (b + yb[k][1]) - xb[k][1];
        xb[k][1] = xb[k][0], xb[k][0] = b;
        yb[k][1] = yb[k][0], yb[k][0] = yb0;
        b = yb0;
    }
    i = a;
    q = delayB; // path B one frame later
    delayB = b;
}

// ---- Setup ------------------------------------------------------------------------------------------------------

void FxChain::prepare(double sampleRate)
{
    rate_ = static_cast<float>(sampleRate);
    const float k = rate_ / 44100.0f;
    smooth_ = 1.0f - std::exp(-1.0f / (0.02f * rate_));
    d2L_.allocate(static_cast<uint32_t>(0.12f * rate_));
    d2R_.allocate(static_cast<uint32_t>(0.12f * rate_));
    d3L_.allocate(static_cast<uint32_t>(1.02f * rate_));
    d3R_.allocate(static_cast<uint32_t>(1.02f * rate_));
    pre_.allocate(static_cast<uint32_t>(0.26f * rate_));
    for (int i = 0; i < kLines; ++i)
        line_[i].allocate(static_cast<uint32_t>(kLineBase[i] * kMaxSize * k + 32));
    for (int i = 0; i < 4; ++i)
        diff_[i].allocate(static_cast<uint32_t>(kDiffBase[i] * kMaxSize * k + 8));
    cloudBuf_.allocate(static_cast<uint32_t>(2.2f * rate_));
    quietLimit_ = static_cast<uint32_t>(2.3f * rate_); // longer than any buffer: silence this long means empty
    antiAlias_.set(15000.0f, rate_);
    fbHpL_.set(40.0f, rate_);
    fbHpR_.set(40.0f, rate_);
    clear();
}

void FxChain::clear()
{
    for (Delay* d : {&d2L_, &d2R_, &d3L_, &d3R_, &pre_, &cloudBuf_})
        d->clear();
    for (auto& l : line_)
        l.clear();
    for (auto& d : diff_)
        d.clear();
    hpS1_ = hpS2_ = 0;
    crushHold_ = crushPhase_ = prevIn_ = dcX_ = dcY_ = 0;
    antiAlias_.z = 0;
    lfoPhase_ = fb2L_ = fb2R_ = 0;
    hilL_ = Hilbert{};
    hilR_ = Hilbert{};
    shiftPhase_ = pitchPhaseL_ = pitchPhaseR_ = 0;
    fbHpL_.z = fbHpR_.z = 0;
    for (OnePole* p : {&damp2LpL_, &damp2LpR_, &damp2HpL_, &damp2HpR_, &damp3LpL_, &damp3LpR_, &damp3HpL_, &damp3HpR_})
        p->z = 0;
    for (int i = 0; i < kLines; ++i)
        lineLp_[i].z = lineHp_[i].z = 0;
    verbLfo_ = 0;
    for (auto& g : grains_)
        g = Grain{};
    untilGrain_ = 0;
    cloudFb_ = 0;
    rng_.seed(12345);
    mix1_ = s_.mix1, mix2_ = s_.mix2, mix3_ = s_.mix3;
    tL_ = s_.timeL * rate_, tR_ = s_.timeR * rate_;
    for (int i = 0; i < kLines; ++i)
        lineLen_[i] = kLineBase[i] * (0.5f + s_.p3[1] * 1.1f) * rate_ / 44100.0f;
    idle_ = true;
    quiet_ = 0;
}

// A bipolar DAMP (-1..1): negative darkens (low-pass), positive thins (high-pass).
static void setDamp(OnePole& lp, OnePole& hp, float v, float rate)
{
    v = bip(v);
    lp.set(v < 0 ? 18000.0f * std::exp2(v * 5.0f) : 20000.0f, rate);
    hp.set(v > 0 ? 20.0f * std::exp2(v * 7.0f) : 5.0f, rate);
}
static float damp(OnePole& lp, OnePole& hp, float x)
{
    const float l = lp.run(x);
    return l - hp.run(l);
}

void FxChain::set(const FxSettings& s)
{
    s_ = s;
    // FX1: the high-pass (TPT state-variable, mild resonance) and the drive.
    if (s.cut > 0.001f)
    {
        const float fc = std::min(20.0f * std::pow(1000.0f, s.cut), 0.45f * rate_);
        hpG_ = std::tan(kPi * fc / rate_);
        hpK_ = 1.1f;
    }
    preGain_ = std::pow(10.0f, s.gain * 36.0f / 20.0f);
    crushStep_ = std::exp2(-s.gain * 7.0f);
    crushLevels_ = std::exp2(std::round(s.level * 15.0f)); // 1 .. 16 bits
    // FX2 damping (pitch shifter)
    setDamp(damp2LpL_, damp2HpL_, s.p2[2], rate_);
    setDamp(damp2LpR_, damp2HpR_, s.p2[2], rate_);
    // FX3 damping and, for the reverbs, decay per line.
    setDamp(damp3LpL_, damp3HpL_, s.p3[2], rate_);
    setDamp(damp3LpR_, damp3HpR_, s.p3[2], rate_);
    if (s.type3 == kLargeVerb || s.type3 == kSoftVerb)
    {
        const float t60 = 0.3f * std::exp2(s.p3[3] * 6.0f);
        const float size = 0.5f + s.p3[1] * 1.1f;
        for (int i = 0; i < kLines; ++i)
        {
            const float len = kLineBase[i] * size * rate_ / 44100.0f;
            lineGain_[i] = std::pow(10.0f, -3.0f * len / (t60 * rate_));
            setDamp(lineLp_[i], lineHp_[i], s.p3[2], rate_);
        }
    }
}

// ---- Running ----------------------------------------------------------------------------------------------------

bool FxChain::run(float in, float& outL, float& outR)
{
    if (idle_)
    {
        if (in == 0.0f)
        {
            outL = outR = 0;
            return false;
        }
        idle_ = false;
        quiet_ = 0;
    }
    mix1_ += (s_.mix1 - mix1_) * smooth_;
    mix2_ += (s_.mix2 - mix2_) * smooth_;
    mix3_ += (s_.mix3 - mix3_) * smooth_;

    const float x = fx1(in);
    float l, r;
    fx2(x, x, l, r);
    fx3(l, r, outL, outR);

    if (std::fabs(in) < kQuiet && std::fabs(outL) < kQuiet && std::fabs(outR) < kQuiet)
    {
        if (++quiet_ > quietLimit_)
        {
            clear(); // every tail has died: start over from the clean state
            outL = outR = 0;
        }
    }
    else
        quiet_ = 0;
    return true;
}

float FxChain::fx1(float x)
{
    if (s_.cut > 0.001f)
    {
        const float g = hpG_, k = hpK_;
        const float hp = (x - (g + k) * hpS1_ - hpS2_) / (1.0f + g * (g + k));
        const float v1 = g * hp, bp = v1 + hpS1_;
        hpS1_ = bp + v1;
        const float v2 = g * bp, lp = v2 + hpS2_;
        hpS2_ = lp + v2;
        x = hp;
    }
    if (mix1_ < 1e-4f && s_.mix1 <= 0)
    {
        prevIn_ = x;
        return x;
    }
    float wet;
    if (s_.type1 == kCrusher)
    {
        crushPhase_ += crushStep_;
        if (crushPhase_ >= 1.0f)
        {
            crushPhase_ -= 1.0f;
            crushHold_ = std::round(x * crushLevels_) / crushLevels_;
        }
        wet = crushHold_;
    }
    else
    {
        auto shape = [this](float v) {
            switch (s_.type1)
            {
            case kHardClip: return std::clamp(v, -1.0f, 1.0f);
            case kFoldback:
            {
                float t = (v + 1.0f) * 0.25f;
                t -= std::floor(t);
                return 1.0f - 4.0f * std::fabs(t - 0.5f) ;
            }
            case kTriClip: return std::sin(std::clamp(v, -24.0f, 24.0f) * (kPi * 0.5f)); // a smooth fold
            case kShred:
            {
                const float sq = std::clamp(v * 3.0f, -1.0f, 1.0f);
                const float oct = 2.0f * std::min(std::fabs(v), 1.0f) - 1.0f; // rectified: an octave up
                return 0.55f * sq + 0.45f * oct;
            }
            default: return softClip(v); // S-curve
            }
        };
        // Twice the rate: the halfway sample by interpolation, the two results averaged and smoothed.
        const float a = shape(0.5f * (prevIn_ + x) * preGain_), b = shape(x * preGain_);
        wet = antiAlias_.run(0.5f * (a + b)) * s_.level * 0.4f; // LVL 70 % is about as loud as the dry sound
        // Asymmetric shapes leave a DC offset; a gentle high-pass at ~10 Hz takes it out.
        const float dc = wet - dcX_ + 0.9986f * dcY_;
        dcX_ = wet, dcY_ = dc;
        wet = dc;
    }
    prevIn_ = x;
    return x + (wet - x) * mix1_;
}

void FxChain::fx2(float l, float r, float& ol, float& or_)
{
    if (mix2_ < 1e-4f && s_.mix2 <= 0)
    {
        ol = l, or_ = r;
        return;
    }
    const float depth = s_.p2[0], speed = s_.p2[1], width = s_.p2[2], feed = bip(s_.p2[3]);
    float wl = 0, wr = 0;
    switch (s_.type2)
    {
    case kChorus:
    case kEnsemble:
    case kFlanger:
    {
        const float hz = s_.type2 == kFlanger ? 0.02f * std::exp2(speed * 8.0f) : 0.05f * std::exp2(speed * 8.0f);
        lfoPhase_ += hz / rate_;
        lfoPhase_ -= std::floor(lfoPhase_);
        const float ms = rate_ * 0.001f;
        auto tri = [](float p) { p -= std::floor(p); return Osc::sine(p); };
        if (s_.type2 == kEnsemble)
        {
            // Three taps a third of a cycle apart, plus a faster shimmer: a string-ensemble chorus.
            const float vib = Osc::sine(lfoPhase_ * 7.3f - std::floor(lfoPhase_ * 7.3f)) * 0.25f * ms * depth;
            for (int k = 0; k < 3; ++k)
            {
                const float pl = lfoPhase_ + k / 3.0f, pr = pl + width / 6.0f;
                wl += d2L_.read(10.0f * ms + (2.0f + 4.0f * depth) * ms * tri(pl) + vib);
                wr += d2R_.read(10.0f * ms + (2.0f + 4.0f * depth) * ms * tri(pr) - vib);
            }
            wl *= 0.45f, wr *= 0.45f;
        }
        else
        {
            const float base = s_.type2 == kFlanger ? 0.4f * ms : 12.0f * ms;
            const float range = s_.type2 == kFlanger ? 5.0f * ms * depth : 7.0f * ms * depth;
            const float ml = 0.5f + 0.5f * tri(lfoPhase_), mr = 0.5f + 0.5f * tri(lfoPhase_ + 0.5f * width);
            wl = d2L_.read(base + range * ml);
            wr = d2R_.read(base + range * mr);
        }
        const float fb = feed * (s_.type2 == kFlanger ? 0.88f : 0.7f);
        d2L_.write(l + wl * fb);
        d2R_.write(r + wr * fb);
        const float norm = 1.0f - 0.45f * std::fabs(fb); // resonant settings get louder: keep them level
        wl *= norm, wr *= norm;
        break;
    }
    case kPhaser:
    {
        // A frequency shifter with feedback: added to the dry sound, its notches glide forever (a barber pole).
        const float v = bip(s_.p2[0]);
        const float hz = v == 0 ? 0 : (v > 0 ? 1.0f : -1.0f) * 0.03f * std::exp2(std::fabs(v) * 8.0f);
        shiftPhase_ += hz / rate_;
        shiftPhase_ -= std::floor(shiftPhase_);
        const float fbk = std::clamp(s_.p2[2], 0.0f, 1.0f) * 0.72f;
        float il, ql, ir, qr;
        // The loop is high-passed (the shifter is not 90 degrees near DC) and saturated, so it can ring but never run away.
        const float inL = l + softClip(fb2L_ - fbHpL_.run(fb2L_)) * fbk;
        const float inR = r + softClip(fb2R_ - fbHpR_.run(fb2R_)) * fbk;
        hilL_.run(inL, il, ql);
        hilR_.run(inR, ir, qr);
        // I cos - Q sin, with the cheap parabolic cycle: Osc::sine(p) is -cos(2 pi p), and at p - 1/4 it is -sin.
        const float pb = shiftPhase_ + s_.p2[1] * 0.5f;
        auto cyc = [](float p) { return Osc::sine(p - std::floor(p)); };
        wl = ql * cyc(shiftPhase_ - 0.25f) - il * cyc(shiftPhase_);
        wr = qr * cyc(pb - 0.25f) - ir * cyc(pb);
        fb2L_ = wl, fb2R_ = wr;
        break;
    }
    default: // kPitch: two read heads crossfading through a short buffer, per channel
    {
        const float semL = std::round(bip(s_.p2[0]) * 12.0f);
        const float semR = std::round(bip(s_.p2[1]) * 12.0f);
        const float win = 0.06f * rate_;
        auto head = [&](Delay& d, float& phase, float semis) {
            const float ratio = std::exp2(semis / 12.0f);
            phase += (1.0f - ratio) / win;
            phase -= std::floor(phase);
            const float p2 = phase + 0.5f - std::floor(phase + 0.5f);
            return d.read(2.0f + phase * win) * 4.0f * phase * (1.0f - phase) + d.read(2.0f + p2 * win) * 4.0f * p2 * (1.0f - p2);
        };
        wl = damp(damp2LpL_, damp2HpL_, head(d2L_, pitchPhaseL_, semL));
        wr = damp(damp2LpR_, damp2HpR_, head(d2R_, pitchPhaseR_, semR));
        const float fb = std::clamp(s_.p2[3], 0.0f, 1.0f) * 0.85f;
        d2L_.write(l + wl * fb);
        d2R_.write(r + wr * fb);
        break;
    }
    }
    ol = l + (wl - l) * mix2_;
    or_ = r + (wr - r) * mix2_;
}

void FxChain::fx3(float l, float r, float& ol, float& or_)
{
    if (mix3_ < 1e-4f && s_.mix3 <= 0)
    {
        ol = l, or_ = r;
        return;
    }
    float wl = 0, wr = 0;
    switch (s_.type3)
    {
    case kDelay:
    case kPingPong:
    {
        const float k = 1.0f / (0.05f * rate_); // delay times glide over ~50 ms: no clicks, a little tape bend
        tL_ += (s_.timeL * rate_ - tL_) * k;
        tR_ += ((s_.type3 == kPingPong ? s_.timeL : s_.timeR) * rate_ - tR_) * k;
        wl = d3L_.read(tL_);
        wr = d3R_.read(tR_);
        const float feed = std::clamp(s_.p3[3], 0.0f, 1.0f) * 0.98f;
        const float dl = damp(damp3LpL_, damp3HpL_, wl), dr = damp(damp3LpR_, damp3HpR_, wr);
        if (s_.type3 == kDelay)
        {
            d3L_.write(l + dl * feed);
            d3R_.write(r + dr * feed);
        }
        else
        {
            d3L_.write(0.5f * (l + r) + dr * feed); // left starts, then they hand the echo across
            d3R_.write(dl);
        }
        break;
    }
    case kLargeVerb:
        verb(l, r, wl, wr, 8);
        break;
    case kSoftVerb:
        verb(l, r, wl, wr, 4);
        break;
    default:
        cloud(l, r, wl, wr);
        break;
    }
    ol = l + (wl - l) * mix3_;
    or_ = r + (wr - r) * mix3_;
}

void FxChain::verb(float l, float r, float& ol, float& or_, int lines)
{
    const float k = rate_ / 44100.0f;
    // Pre-delay up to 250 ms.
    pre_.write(0.5f * (l + r));
    float x = pre_.read(1.0f + s_.p3[0] * 0.25f * rate_) * 0.35f;
    // Input diffusion: allpasses smear the attack.
    const float size = 0.5f + s_.p3[1] * 1.1f;
    for (int i = 0; i < (lines == 8 ? 4 : 2); ++i)
    {
        const float d = kDiffBase[i] * size * k;
        const float delayed = diff_[i].read(d);
        const float v = x - 0.7f * delayed;
        diff_[i].write(v);
        x = delayed + 0.7f * v;
    }
    // The network: lines read (two of them gently modulated), damped, mixed (Hadamard / Householder), fed back.
    verbLfo_ += 0.8f / rate_;
    verbLfo_ -= std::floor(verbLfo_);
    float y[kLines];
    for (int i = 0; i < lines; ++i)
    {
        const float target = kLineBase[i] * size * k;
        lineLen_[i] += (target - lineLen_[i]) * 0.0005f;
        float d = lineLen_[i];
        if (i == 0 || i == 3)
            d += 6.0f * k * Osc::sine(verbLfo_ + i * 0.25f);
        y[i] = damp(lineLp_[i], lineHp_[i], line_[i].read(d)) * lineGain_[i];
    }
    float m[kLines];
    if (lines == 8)
    {
        // Fast Walsh-Hadamard transform, scaled to keep energy.
        for (int i = 0; i < 8; ++i)
            m[i] = y[i];
        for (int len = 1; len < 8; len <<= 1)
            for (int i = 0; i < 8; i += len << 1)
                for (int j = i; j < i + len; ++j)
                {
                    const float a = m[j], b = m[j + len];
                    m[j] = a + b, m[j + len] = a - b;
                }
        for (int i = 0; i < 8; ++i)
            m[i] *= 0.35355339f;
    }
    else
    {
        const float s = 0.5f * (y[0] + y[1] + y[2] + y[3]);
        for (int i = 0; i < 4; ++i)
            m[i] = y[i] - s;
    }
    for (int i = 0; i < lines; ++i)
        line_[i].write(m[i] + ((i & 1) ? -x : x));
    float a = 0, b = 0;
    for (int i = 0; i < lines; ++i)
        (i & 1 ? b : a) += y[i];
    const float g = lines == 8 ? 0.9f : 1.1f;
    ol = a * g;
    or_ = b * g;
}

void FxChain::cloud(float l, float r, float& ol, float& or_)
{
    const float fb = std::clamp(s_.p3[3], 0.0f, 1.0f) * kCloudFeed;
    cloudBuf_.write(0.5f * (l + r) + cloudFb_ * fb);
    const int signedCount = static_cast<int>(std::round(bip(s_.p3[2]) * 12.0f));
    const int count = std::abs(signedCount);
    const float len = 0.02f * std::exp2(s_.p3[1] * 4.6f) * rate_; // 20 ms .. 0.5 s
    const float spread = s_.p3[0] * s_.p3[0] * 12.0f;             // semitones of random detune
    if (count > 0)
    {
        if (untilGrain_ == 0)
        {
            for (auto& g : grains_)
                if (! g.on)
                {
                    const float semis = rng_.bipolar() * spread;
                    float step = std::exp2(semis / 12.0f);
                    if (signedCount < 0)
                        step = -step; // backwards
                    // Delay at the start: far enough back that the grain never reads past "now" or the oldest sample.
                    const float travel = len * (1.0f - step); // how much the delay grows over the grain
                    const float lo = std::max(4.0f, -travel + 4.0f);
                    const float hi = static_cast<float>(cloudBuf_.size()) - 8.0f - std::max(0.0f, travel);
                    const float span = std::min(hi - lo, 1.2f * rate_);
                    g.pos = lo + (rng_.bipolar() * 0.5f + 0.5f) * std::max(0.0f, span);
                    g.step = 1.0f - step;
                    g.age = 0;
                    g.len = len;
                    const float pan = rng_.bipolar();
                    g.panL = std::sqrt(0.5f * (1.0f - pan)), g.panR = std::sqrt(0.5f * (1.0f + pan));
                    g.on = true;
                    break;
                }
            const float every = len / count;
            untilGrain_ = static_cast<uint32_t>(every * (0.6f + 0.4f * (rng_.bipolar() + 1.0f))) + 1;
        }
        --untilGrain_;
    }
    float a = 0, b = 0;
    for (auto& g : grains_)
    {
        if (! g.on)
            continue;
        const float t = g.age / g.len;
        const float w = 4.0f * t * (1.0f - t); // a parabola, close to a sine half-cycle
        const float s = cloudBuf_.read(g.pos) * w * w;
        a += s * g.panL, b += s * g.panR;
        g.pos += g.step;
        if (++g.age >= g.len)
            g.on = false;
    }
    const float gain = 1.6f / std::max(1.0f, count * 0.45f); // overlapping grains add up coherently
    ol = a * gain;
    or_ = b * gain;
    cloudFb_ = 0.5f * (ol + or_);
}

} // namespace tpl
