// SPDX-License-Identifier: MIT
//
// Tajfun's sound building blocks. Everything advances one frame (or one control tick) at a time, so the output does
// not depend on how the host splits the audio into blocks (SPEC 3, Audio).
#pragma once

#include "dsp.h"

#include <cmath>
#include <cstdint>

namespace tpl
{

// A small deterministic random source (xorshift32). Seeded per note, never from the clock, so that the same notes
// give the same sound whether or not the host let the plug-in sleep in between.
struct Rng
{
    uint32_t s = 0x9E3779B9u;
    void seed(uint32_t v) { s = v * 2654435761u ^ 0x5bd1e995u; if (! s) s = 1; }
    uint32_t next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    float bipolar() { return static_cast<float>(next() >> 8) * (2.0f / 16777216.0f) - 1.0f; }
};

// A soft saturator, close to tanh for |x| < 3 and cheap: the "analog" in the filter and the drive.
inline float softClip(float x)
{
    if (x > 3.0f)
        return 1.0f;
    if (x < -3.0f)
        return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// ---- Oscillators ------------------------------------------------------------------------------------------------

enum class Shape : uint8_t
{
    Tri,
    Saw,
    Square,
    Sine
};

// PolyBLAMP: rounds the corners of a triangle the way PolyBLEP rounds the jumps of a saw.
inline float polyBlamp(float t, float dt)
{
    if (t < dt)
    {
        t = t / dt - 1.0f;
        return -1.0f / 3.0f * t * t * t;
    }
    if (t > 1.0f - dt)
    {
        t = (t - 1.0f) / dt + 1.0f;
        return 1.0f / 3.0f * t * t * t;
    }
    return 0.0f;
}

struct Osc
{
    float phase = 0;
    // One sample of the shape at the current phase, then advance by dt (cycles per frame, 0 < dt < 0.5).
    float run(Shape s, float dt)
    {
        const float t = phase;
        float y;
        switch (s)
        {
        case Shape::Saw:
            y = 2.0f * t - 1.0f - polyBlep(t, dt);
            break;
        case Shape::Square:
        {
            // A touch off 50 %, as analog squares are: a little even-harmonic colour.
            const float pw = 0.48f;
            float t2 = t + (1.0f - pw);
            if (t2 >= 1.0f)
                t2 -= 1.0f;
            y = (t < pw ? 1.0f : -1.0f) + polyBlep(t, dt) - polyBlep(t2, dt);
            break;
        }
        case Shape::Sine:
            y = sine(t);
            break;
        default: // Tri
        {
            y = 4.0f * std::fabs(t - 0.5f) - 1.0f; // +1 at t = 0, -1 at 0.5
            float t2 = t + 0.5f;
            if (t2 >= 1.0f)
                t2 -= 1.0f;
            y -= 4.0f * dt * (polyBlamp(t, dt) - polyBlamp(t2, dt));
            break;
        }
        }
        phase += dt;
        while (phase >= 1.0f)
            phase -= 1.0f;
        while (phase < 0.0f)
            phase += 1.0f;
        return y;
    }
    // A parabolic sine, cheap and smooth enough for a modulator.
    static float sine(float t)
    {
        const float x = t < 0.5f ? t * 4.0f - 1.0f : 3.0f - t * 4.0f; // triangle -1..1
        return x * (1.5f - 0.5f * x * x);                             // shaped toward a sine
    }
};

// Slow, small, random pitch wander of an analog oscillator, in semitones. Updated at control rate.
struct Drift
{
    Rng rng;
    float value = 0, target = 0;
    uint32_t until = 0;
    void reset(uint32_t seed)
    {
        rng.seed(seed);
        value = target = rng.bipolar() * 0.5f;
        until = 0;
    }
    float tick(float controlRate)
    {
        if (until == 0)
        {
            target = rng.bipolar();
            until = static_cast<uint32_t>(controlRate * (0.15f + 0.35f * (rng.bipolar() + 1.0f)));
        }
        --until;
        value += (target - value) * (3.0f / controlRate);
        return value;
    }
};

struct OnePole
{
    float a = 1, z = 0;
    void set(float hz, float rate) { a = 1.0f - std::exp(-2.0f * kPi * hz / rate); }
    float run(float x) { return z += a * (x - z); }
};

// ---- The filter: a 24 dB/oct transistor-ladder-style low-pass ------------------------------------------------------
//
// Four one-pole stages in the zero-delay-feedback form, with the feedback loop solved linearly and the stage input
// saturated: the resonance thickens and compresses instead of shrieking, and the input drive makes it growl. Run at
// twice the sample rate (the caller does the 2x).
struct Ladder
{
    float s[4] = {0, 0, 0, 0};
    float G = 0, k = 0, comp = 1;
    void tune(float cutoffHz, float resonance, float rate2x)
    {
        const float fc = std::min(cutoffHz, 0.42f * rate2x);
        const float g = std::tan(kPi * fc / rate2x);
        G = g / (1.0f + g);
        k = 4.15f * resonance;         // self-oscillates from about 0.97
        comp = 1.0f + 0.45f * k;       // gives back some of the bass that the resonance takes away
    }
    float run(float x)
    {
        const float G2 = G * G, G4 = G2 * G2;
        const float b0 = (1 - G) * s[0], b1 = (1 - G) * s[1], b2 = (1 - G) * s[2], b3 = (1 - G) * s[3];
        const float S = G2 * G * b0 + G2 * b1 + G * b2 + b3;
        const float y4est = (G4 * x * comp + S) / (1.0f + k * G4);
        float u = softClip(x * comp - k * y4est);
        for (int i = 0; i < 4; ++i)
        {
            const float v = (u - s[i]) * G;
            const float y = v + s[i];
            s[i] = y + v;
            u = i == 0 ? softClip(y * 1.05f) * 0.952f : y; // the first stage colours a little more
        }
        return u;
    }
    bool quiet() const
    {
        return std::fabs(s[0]) + std::fabs(s[1]) + std::fabs(s[2]) + std::fabs(s[3]) < 1e-7f;
    }
    void clear() { s[0] = s[1] = s[2] = s[3] = 0; }
};

// ---- Envelopes --------------------------------------------------------------------------------------------------
//
// Analog-style ADSR: RC curves. The attack aims past 1 so it rises fast to the top; decay and release fall
// exponentially. Times are "how long the stage takes" to the ear.
struct AdsrEnv
{
    enum Stage : uint8_t
    {
        Idle,
        Attack,
        Decay,
        Release
    };
    Stage stage = Idle;
    float value = 0, sustain = 0.5f;
    float ca = 1, cd = 1, cr = 1;
    static float coef(float seconds, float divisor, float rate)
    {
        return 1.0f - std::exp(-divisor / std::max(1.0f, seconds * rate));
    }
    void set(float a, float d, float s, float r, float rate)
    {
        ca = coef(a, 1.466f, rate); // 0 -> 1 when aiming at 1.3
        cd = coef(d, 3.0f, rate);
        cr = coef(r, 3.0f, rate);
        sustain = s;
    }
    void gateOn() { stage = Attack; }
    void gateOff()
    {
        if (stage != Idle)
            stage = Release;
    }
    float run()
    {
        switch (stage)
        {
        case Attack:
            value += (1.3f - value) * ca;
            if (value >= 1.0f)
                value = 1.0f, stage = Decay;
            break;
        case Decay:
            value += (sustain - value) * cd;
            break;
        case Release:
            value -= value * cr;
            if (value < 1e-4f)
                value = 0, stage = Idle;
            break;
        default:
            break;
        }
        return value;
    }
};

// ---- Modulators: LFO, envelope, random, step ----------------------------------------------------------------------
struct Modulator
{
    enum Mode : uint8_t
    {
        Lfo,
        Env,
        Random,
        Step
    };
    float phase = 0, out = 0, env = 0, from = 0, to = 0;
    int step = 0;
    Rng rng;
    float pattern[16];

    void reset(uint32_t seed)
    {
        phase = 0;
        env = 0;
        step = 0;
        rng.seed(seed);
        for (float& p : pattern)
            p = std::round(rng.bipolar() * 6.0f) / 6.0f; // 13 levels, musical for pitch
        from = to = 0;
        out = 0;
    }
    void trigger(int mode)
    {
        phase = 0;
        step = 0;
        if (mode == Env)
            env = 0, from = 1; // from = 1: in the attack
        if (mode == Random)
            from = to, to = rng.bipolar();
    }
    // One control tick. cycle: phase advance per tick (a whole cycle is 1); shape 0..1.
    float tick(int mode, float cycle, float shape, float attackStep)
    {
        switch (mode)
        {
        case Env:
        {
            if (from > 0.5f)
            {
                env += attackStep;
                if (env >= 1.0f)
                    env = 1.0f, from = 0;
            }
            else
            {
                // cycle here is the decay's share per tick; shape bends it from linear to exponential.
                const float lin = env - cycle;
                const float ex = env * (1.0f - 4.0f * cycle);
                env = std::max(0.0f, lin + (ex - lin) * shape);
            }
            out = env;
            break;
        }
        case Random:
        {
            phase += cycle;
            if (phase >= 1.0f)
            {
                phase -= std::floor(phase);
                from = to;
                to = rng.bipolar();
            }
            // shape 0: steps (sample and hold); 1: glides over the whole cycle.
            const float glide = std::max(1e-3f, shape);
            const float t = std::min(1.0f, phase / glide);
            out = from + (to - from) * t;
            break;
        }
        case Step:
        {
            phase += cycle;
            const int steps = 2 + static_cast<int>(shape * 14.0f + 0.5f);
            if (phase >= 1.0f)
            {
                phase -= std::floor(phase);
                step = (step + 1) % steps;
            }
            if (step >= steps)
                step = 0;
            out = pattern[step];
            break;
        }
        default: // LFO: sine -> triangle -> saw -> square as the shape turns
        {
            phase += cycle;
            phase -= std::floor(phase);
            const float t = phase;
            const float sine = Osc::sine(t);
            const float tri = 4.0f * std::fabs(t - 0.5f) - 1.0f;
            const float saw = 1.0f - 2.0f * t;
            const float sq = t < 0.5f ? 1.0f : -1.0f;
            const float x = shape * 3.0f;
            if (x < 1.0f)
                out = sine + (tri - sine) * x;
            else if (x < 2.0f)
                out = tri + (saw - tri) * (x - 1.0f);
            else
                out = saw + (sq - saw) * (x - 2.0f);
            break;
        }
        }
        return out;
    }
};

} // namespace tpl
