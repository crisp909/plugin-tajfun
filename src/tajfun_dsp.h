// SPDX-License-Identifier: MIT
//
// Tajfun's sound building blocks. Everything advances one frame (or one control tick) at a time, so the output does
// not depend on how the host splits the audio into blocks (SPEC 3, Audio).
#pragma once

#include "dsp.h"

#include <algorithm>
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

// 2^x for audio-rate modulation, about 0.01 % off: the integer part in the float's exponent, a cubic for the rest.
inline float fastExp2(float x)
{
    x = std::clamp(x, -60.0f, 60.0f);
    const float fl = std::floor(x), f = x - fl;
    const float p = 1.0f + f * (0.6960656421f + f * (0.2244943771f + f * 0.0794402760f));
    return std::ldexp(p, static_cast<int>(fl));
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
        const float y = shape(s, phase, dt);
        advance(dt);
        return y;
    }
    void advance(float dt)
    {
        phase += dt;
        while (phase >= 1.0f)
            phase -= 1.0f;
        while (phase < 0.0f)
            phase += 1.0f;
    }
    // A shape at phase t without moving: WAVE renders two neighbouring positions from the same oscillators.
    static float shape(Shape s, float t, float dt)
    {
        dt = std::fabs(dt) < 1e-6f ? 1e-6f : std::fabs(dt);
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
        setCutoff(cutoffHz, rate2x);
        k = 4.15f * resonance;         // self-oscillates from about 0.97
        comp = 1.0f + 0.45f * k;       // gives back some of the bass that the resonance takes away
    }
    // The cutoff alone, cheap enough to call every frame (VCF FFM): tan by a rational approximation.
    void setCutoff(float cutoffHz, float rate2x)
    {
        const float x = kPi * std::clamp(cutoffHz, 10.0f, 0.42f * rate2x) / rate2x; // < 1.32
        const float x2 = x * x;
        const float g = x * (15.0f - x2) / (15.0f - 6.0f * x2); // tan, within 1.5 % up to 1.32
        G = g / (1.0f + g);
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
//
// Run at control rate. The caller works out "cycle" (the share of a cycle per tick) from the rate and the sync mode,
// and restarts the modulator on a note when the sync mode says so.
struct Modulator
{
    enum Mode : uint8_t
    {
        Lfo,
        Env,
        Random,
        Step
    };
    float phase = 0, out = 0, target = 0;
    // LFO: fade time since the note, one-shot done, chaos saw's per-cycle depth and speed
    float fadeT = 0, chaosDepth = 1, chaosSpeed = 1;
    bool done = false;
    // ENV
    float env = 0;
    uint8_t envStage = 0; // 0 idle, 1 attack, 2 decay / sustain, 3 release
    int step = 0;
    Rng rng;

    void reset(uint32_t seed)
    {
        phase = out = target = env = fadeT = 0;
        chaosDepth = chaosSpeed = 1;
        done = false;
        envStage = 0;
        step = 0;
        rng.seed(seed);
    }
    // A new note (not legato). restart: the sync mode restarts the cycle (KEY, BPM KEY).
    void trigger(bool restart)
    {
        if (restart)
            phase = 0;
        step = 0;
        fadeT = 0;
        done = false;
        envStage = 1;
    }
    void release()
    {
        if (envStage == 1 || envStage == 2)
            envStage = 3;
    }

    struct In
    {
        int mode;
        float cycle;        // share of a cycle (LFO, RND) or of a step (STEP) per tick
        float p1, p2, p3;   // the source's three parameters, 0..1
        const float* steps; // STEP: 16 values, -1..1
        float tick;         // seconds per tick
    };

    float run(const In& in)
    {
        switch (in.mode)
        {
        case Env:
        {
            // A, D/R, S: rises linearly, falls exponentially to the sustain, releases when the note does.
            const float a = 0.001f + 9.999f * in.p1 * in.p1 * in.p1;
            const float dr = 0.001f + 9.999f * in.p2 * in.p2 * in.p2;
            const float k = 1.0f - std::exp(-3.0f * in.tick / dr);
            if (envStage == 1)
            {
                env += in.tick / a;
                if (env >= 1.0f)
                    env = 1.0f, envStage = 2;
            }
            else if (envStage == 2)
                env += (in.p3 - env) * k;
            else if (envStage == 3)
            {
                env -= env * k;
                if (env < 1e-4f)
                    env = 0, envStage = 0;
            }
            out = env;
            break;
        }
        case Random:
        {
            phase += in.cycle;
            if (phase >= 1.0f)
            {
                phase -= std::floor(phase);
                // PROB: the chance that this cycle brings a new value.
                if ((rng.bipolar() * 0.5f + 0.5f) < in.p3)
                    target = rng.bipolar();
            }
            // LAG: how long the slide to the new value takes, up to a whole cycle.
            const float lag = in.p2 * in.p2;
            if (lag < 1e-3f)
                out = target;
            else
                out += (target - out) * std::min(1.0f, in.cycle * 4.0f / lag);
            break;
        }
        case Step:
        {
            const int len = 1 + static_cast<int>(in.p1 * (16 - 1) + 0.5f);
            phase += in.cycle;
            if (phase >= 1.0f)
            {
                phase -= std::floor(phase);
                step = (step + 1) % len;
            }
            if (step >= len)
                step = 0;
            out = in.steps[step];
            break;
        }
        default: // LFO
        {
            if (done)
            {
                out = 0;
                break;
            }
            phase += in.cycle * chaosSpeed;
            if (phase >= 1.0f)
            {
                phase -= std::floor(phase);
                // The chaos saw changes its height and speed every cycle.
                chaosDepth = 0.45f + 0.55f * (rng.bipolar() * 0.5f + 0.5f);
                chaosSpeed = 0.6f + 0.8f * (rng.bipolar() * 0.5f + 0.5f);
                const float fade = in.p3 * 2.0f - 1.0f;
                if (fade <= -0.98f) // FADE -100: one cycle, then silent until the next note
                {
                    done = true;
                    out = 0;
                    break;
                }
            }
            const float t = phase;
            const float tri = 1.0f - 4.0f * std::fabs(t - 0.5f); // -1 at 0, +1 at 0.5
            float v;
            switch (static_cast<int>(in.p2 * 4.0f + 0.5f))
            {
            case 1: v = t < 0.5f ? 1.0f : -1.0f; break;                    // square
            case 2: v = t < 0.25f ? 1.0f : -1.0f; break;                   // 25 % pulse
            case 3: v = std::clamp(tri * 2.0f, -1.0f, 1.0f); break;        // trapezoid
            case 4: v = (1.0f - 2.0f * t) * chaosDepth; break;             // chaos saw
            default: v = tri; break;                                       // triangle
            }
            // FADE: positive fades in over up to 5 s from the note, negative fades out.
            const float fade = in.p3 * 2.0f - 1.0f;
            fadeT += in.tick;
            float g = 1.0f;
            if (fade > 0.02f)
                g = std::min(1.0f, fadeT / (fade * 5.0f));
            else if (fade < -0.02f && fade > -0.98f)
                g = std::max(0.0f, 1.0f - fadeT / (-fade * 5.0f));
            out = v * g;
            break;
        }
        }
        return out;
    }
};

} // namespace tpl
