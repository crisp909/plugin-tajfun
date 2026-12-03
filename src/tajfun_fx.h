// SPDX-License-Identifier: MIT
//
// Tajfun's effects: three slots in a row, one algorithm active in each, after the layout of the Typhon's FX section.
//   FX1  a 2-pole high-pass filter, then a distortion: hard clip, foldback, S-curve, triangle (sine) clip, shred,
//        bit crusher (GAIN: sample rate, LVL: bits)
//   FX2  chorus, ensemble, flanger, barber-pole phaser (a Bode frequency shifter with feedback), pitch shifter
//   FX3  stereo delay, ping-pong, large reverb, soft reverb, cloud (granular) reverb
// The algorithms are our own, made to behave like their descriptions; they are not the original code.
//
// Everything runs one frame at a time. When the input has been silent long enough for every tail to have died, the
// chain clears itself and stops advancing (idle): so the sound never depends on whether the host let the plug-in
// sleep or kept calling process (SPEC 11).
#pragma once

#include "tajfun_dsp.h"

#include <cstdint>
#include <vector>

namespace tpl
{

enum Fx1Type : uint8_t { kHardClip, kFoldback, kSCurve, kTriClip, kShred, kCrusher, kFx1Types };
enum Fx2Type : uint8_t { kChorus, kEnsemble, kFlanger, kPhaser, kPitch, kFx2Types };
enum Fx3Type : uint8_t { kDelay, kPingPong, kLargeVerb, kSoftVerb, kCloud, kFx3Types };

// The effect settings, in the parameters' own 0..1 (or -1..1) terms; FxChain maps them.
struct FxSettings
{
    int type1 = kSCurve;
    float cut = 0, gain = 0.3f, level = 0.7f, mix1 = 0;
    int type2 = kChorus;
    // Per algorithm (FxChain's code says which); the bipolar ones are already -1..1.
    float p2[4] = {0.5f, 0.3f, 0.7f, 0};
    float mix2 = 0;
    int type3 = kDelay;
    float p3[4] = {0.5f, 0.5f, 0, 0.4f};
    float mix3 = 0;
    // Delay times in seconds, already resolved from free or synced values by the caller.
    float timeL = 0.3f, timeR = 0.4f;
};

class Delay
{
  public:
    void allocate(uint32_t frames);
    void clear();
    void write(float x)
    {
        buf_[pos_] = x;
        pos_ = (pos_ + 1) & mask_;
    }
    // A delayed sample, d frames ago (1 = the last one written), linearly interpolated.
    float read(float d) const
    {
        const float dd = d < 1.0f ? 1.0f : d;
        const int i = static_cast<int>(dd);
        const float f = dd - i;
        const float a = buf_[(pos_ - i) & mask_], b = buf_[(pos_ - i - 1) & mask_];
        return a + (b - a) * f;
    }
    float at(uint32_t i) const { return buf_[(pos_ - i) & mask_]; }
    uint32_t size() const { return mask_ + 1; }

  private:
    std::vector<float> buf_;
    uint32_t pos_ = 0, mask_ = 0;
};

class FxChain
{
  public:
    void prepare(double sampleRate); // main thread (activate): allocates every buffer
    void clear();                    // back to silence and the starting state
    void set(const FxSettings& s);   // control rate
    // One frame: mono in, stereo out. Returns false when idle (out = 0 and nothing advanced).
    bool run(float in, float& outL, float& outR);
    bool idle() const { return idle_; }

  private:
    float fx1(float x);
    void fx2(float l, float r, float& ol, float& or_);
    void fx3(float l, float r, float& ol, float& or_);
    void verb(float l, float r, float& ol, float& or_, int lines);
    void cloud(float l, float r, float& ol, float& or_);

    float rate_ = 44100;
    FxSettings s_;
    bool idle_ = true;
    uint32_t quiet_ = 0, quietLimit_ = 0;
    Rng rng_;

    // Smoothed controls.
    float mix1_ = 0, mix2_ = 0, mix3_ = 0, smooth_ = 0.002f;

    // FX1
    float hpS1_ = 0, hpS2_ = 0, hpG_ = 0, hpK_ = 1.4f;
    float preGain_ = 1, crushHold_ = 0, crushPhase_ = 0, crushStep_ = 1, crushLevels_ = 32768, prevIn_ = 0, dcX_ = 0, dcY_ = 0;
    OnePole antiAlias_;

    // FX2
    Delay d2L_, d2R_;
    float lfoPhase_ = 0, fb2L_ = 0, fb2R_ = 0, mod2Delay_ = 0;
    struct Hilbert
    {
        float xa[4][2] = {}, ya[4][2] = {}, xb[4][2] = {}, yb[4][2] = {}, delayB = 0;
        void run(float x, float& i, float& q);
    } hilL_, hilR_;
    float shiftPhase_ = 0;
    OnePole fbHpL_, fbHpR_; // low-passes whose difference from the input high-passes the phaser loop
    float pitchPhaseL_ = 0, pitchPhaseR_ = 0;
    OnePole damp2LpL_, damp2LpR_, damp2HpL_, damp2HpR_;

    // FX3
    Delay d3L_, d3R_, pre_;
    float tL_ = 0, tR_ = 0;
    OnePole damp3LpL_, damp3LpR_, damp3HpL_, damp3HpR_;
    static constexpr int kLines = 8;
    Delay line_[kLines], diff_[4];
    OnePole lineLp_[kLines], lineHp_[kLines];
    float lineLen_[kLines] = {}, lineGain_[kLines] = {}, verbLfo_ = 0;
    // Cloud
    Delay cloudBuf_;
    struct Grain
    {
        float pos = 0, step = 1, age = 0, len = 0, panL = 0.7f, panR = 0.7f;
        bool on = false;
    } grains_[12];
    uint32_t untilGrain_ = 0;
    float cloudFb_ = 0;
};

} // namespace tpl
