// SPDX-License-Identifier: MIT
#include "tajfun.h"

#include "plugins.h"
#include "units.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>

namespace tpl
{

const char* const kWaveNames[kWaveModes] = {"FM", "TRI+TRI", "SAW+SAW", "SQR+SQR", "SQR+TRI", "SQR+SAW", "SAW+TRI"};
const char* const kModModeNames[kModModes] = {"LFO", "ENV", "RND", "STEP"};
const char* const kModDestNames[kModDests] = {"PITCH",  "CUTOFF",  "RESON",   "FM",      "TUNE 2", "OSC MIX",
                                              "VOLUME", "DRIVE",   "FX1 MIX", "FX2 MIX", "FX3 MIX", "HPF"};
const char* const kFx1Names[kFx1Types] = {"HARD CLIP", "FOLDBACK", "S-CURVE", "TRI CLIP", "SHRED", "BIT CRUSH"};
const char* const kFx2Names[kFx2Types] = {"CHORUS", "ENSEMBLE", "FLANGER", "PHASER", "PITCH"};
const char* const kFx3Names[kFx3Types] = {"DELAY", "PING PONG", "LARGE VERB", "SOFT VERB", "CLOUD"};

// Each FX2 / FX3 algorithm's four parameters: names and which are bipolar.
namespace
{
const char* const kFx2Labels[kFx2Types][4] = {{"DPT", "SPD", "WID", "FDB"}, {"DPT", "SPD", "WID", "FDB"},
                                              {"DPT", "SPD", "WID", "FDB"}, {"SPD", "WID", "FDB", "-"},
                                              {"SL", "SR", "DMP", "FDB"}};
const bool kFx2Bipolar[kFx2Types][4] = {{0, 0, 0, 1}, {0, 0, 0, 1}, {0, 0, 0, 1}, {1, 0, 0, 0}, {1, 1, 1, 0}};
const char* const kFx3Labels[kFx3Types][4] = {{"L", "R", "DMP", "FDB"}, {"TIME", "-", "DMP", "FDB"},
                                              {"PRE", "SIZE", "DMP", "FDB"}, {"PRE", "SIZE", "DMP", "FDB"},
                                              {"TUNE", "SIZE", "GRN", "FDB"}};
const bool kFx3Bipolar[kFx3Types][4] = {{0, 0, 1, 0}, {0, 0, 1, 0}, {0, 0, 1, 0}, {0, 0, 1, 0}, {0, 0, 1, 0}};
constexpr double kDelayBeats[kSyncDivisions] = {0.125, 1.0 / 6, 0.25, 1.0 / 3, 0.375, 0.5, 2.0 / 3, 0.75, 1, 1.5, 2};
const char* const kDelayNames[kSyncDivisions] = {"1/32", "1/16T", "1/16", "1/8T", "3/32", "1/8",
                                                 "1/4T", "3/16",  "1/4",  "3/8",  "1/2"};
} // namespace

const char* fxLabel(clap_id id, int type)
{
    if (id >= kFx2P1 && id <= kFx2P4)
        return kFx2Labels[std::clamp(type, 0, kFx2Types - 1)][id - kFx2P1];
    if (id >= kFx3P1 && id <= kFx3P4)
        return kFx3Labels[std::clamp(type, 0, kFx3Types - 1)][id - kFx3P1];
    switch (id)
    {
    case kFx1Cut: return "CUT";
    case kFx1Gain: return type == kCrusher ? "RATE" : "GAIN";
    case kFx1Level: return type == kCrusher ? "BITS" : "LVL";
    default: return "MIX";
    }
}

bool fxBipolar(clap_id id, int type)
{
    if (id >= kFx2P1 && id <= kFx2P4)
        return kFx2Bipolar[std::clamp(type, 0, kFx2Types - 1)][id - kFx2P1];
    if (id >= kFx3P1 && id <= kFx3P4)
        return kFx3Bipolar[std::clamp(type, 0, kFx3Types - 1)][id - kFx3P1];
    return false;
}
const char* const kSyncNames[kSyncDivisions] = {"4 BARS", "2 BARS", "1 BAR", "1/2",  "1/4", "1/4T",
                                                "1/8",    "1/8T",   "1/16",  "1/16T", "1/32"};

namespace
{
constexpr double kSyncBeats[kSyncDivisions] = {16, 8, 4, 2, 1, 2.0 / 3, 0.5, 1.0 / 3, 0.25, 1.0 / 6, 0.125};
const Shape kOsc1Shape[kWaveModes] = {Shape::Sine, Shape::Tri, Shape::Saw, Shape::Square,
                                      Shape::Square, Shape::Square, Shape::Saw};
const Shape kOsc2Shape[kWaveModes] = {Shape::Sine, Shape::Tri, Shape::Saw, Shape::Square,
                                      Shape::Tri, Shape::Saw, Shape::Tri};
constexpr uint32_t kControlFrames = 8; // modulators, pitch and cutoff: every 8 frames (5.5 kHz)
constexpr uint32_t kChokeFrames = 64;

// ---- Value mappings ---------------------------------------------------------------------------------------------
double envSeconds(double v) { return 0.001 + 9.999 * v * v * v; } // 1 ms .. 10 s
double envValue(double s) { return std::cbrt(std::max(0.0, (s - 0.001) / 9.999)); }
double timeMacro(double v) { return std::exp2(3.0 * v); } // x1/8 .. x8
double glideSeconds(double v) { return 2.0 * v * v * v; }
double freeHz(double v) { return 0.02 * std::exp2(11.0 * v); }     // 0.02 .. 41 Hz
double envModSeconds(double v) { return 0.005 + 4.995 * (1 - v) * (1 - v) * (1 - v); } // rate up: faster
int syncIndex(double v) { return std::clamp(static_cast<int>(v * (kSyncDivisions - 1) + 0.5), 0, kSyncDivisions - 1); }
int stepped(double v, int count) { return std::clamp(static_cast<int>(v + 0.5), 0, count - 1); }

void secondsText(double s, char* out, uint32_t size)
{
    if (s < 1)
        std::snprintf(out, size, "%.0f ms", s * 1000);
    else
        std::snprintf(out, size, "%.2f s", s);
}
void envTimeText(double v, char* out, uint32_t size) { secondsText(envSeconds(v), out, size); }
bool envTimeFromText(const char* t, double* out)
{
    double x;
    const char* unit;
    if (! units::number(t, x, unit))
        return false;
    *out = envValue((unit[0] == 's' || unit[0] == 'S') ? x : x / 1000);
    return true;
}
void glideText(double v, char* out, uint32_t size)
{
    if (v <= 0)
        std::snprintf(out, size, "Off");
    else
        secondsText(glideSeconds(v), out, size);
}
void semitoneText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%+.2f st", v); }
void bipolarText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%+.0f %%", v * 100); }
bool bipolarFromText(const char* t, double* out)
{
    double x;
    const char* unit;
    if (! units::number(t, x, unit))
        return false;
    *out = x / 100;
    return true;
}
void macroText(double v, char* out, uint32_t size) { std::snprintf(out, size, "x%.2f", timeMacro(v)); }
void mixText(double v, char* out, uint32_t size)
{
    std::snprintf(out, size, "%.0f/%.0f", (1 - v) * 100, v * 100);
}
template <int N> bool enumFromText(const char* const (&names)[N], const char* t, double* out)
{
    for (int i = 0; i < N; ++i)
        if (! strncasecmp(t, names[i], std::strlen(names[i])))
        {
            *out = i;
            return true;
        }
    char* end = nullptr;
    *out = std::strtod(t, &end);
    return end != t;
}
void waveText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kWaveNames[stepped(v, kWaveModes)]); }
bool waveFromText(const char* t, double* out) { return enumFromText(kWaveNames, t, out); }
void modeText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kModModeNames[stepped(v, kModModes)]); }
bool modeFromText(const char* t, double* out) { return enumFromText(kModModeNames, t, out); }
void destText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kModDestNames[stepped(v, kModDests)]); }
bool destFromText(const char* t, double* out) { return enumFromText(kModDestNames, t, out); }
const char* const kSyncWords[2] = {"Free", "Sync"};
void syncText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kSyncWords[stepped(v, 2)]); }
bool syncFromText(const char* t, double* out) { return enumFromText(kSyncWords, t, out); }
void fx1Text(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kFx1Names[stepped(v, kFx1Types)]); }
bool fx1FromText(const char* t, double* out) { return enumFromText(kFx1Names, t, out); }
void fx2Text(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kFx2Names[stepped(v, kFx2Types)]); }
bool fx2FromText(const char* t, double* out) { return enumFromText(kFx2Names, t, out); }
void fx3Text(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kFx3Names[stepped(v, kFx3Types)]); }
bool fx3FromText(const char* t, double* out) { return enumFromText(kFx3Names, t, out); }
double delaySeconds(double v) { return 0.01 * std::pow(100.0, v); } // 10 ms .. 1 s
int delayIndex(double v) { return std::clamp(static_cast<int>(v * (kSyncDivisions - 1) + 0.5), 0, kSyncDivisions - 1); }

constexpr uint32_t kAuto = CLAP_PARAM_IS_AUTOMATABLE;
constexpr uint32_t kEnum = kAuto | CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM;
using units::percentFromText;
using units::percentText;

#define TAJ_MOD_PARAMS(n, mode, dest)                                                                                   \
    {kM1Mode + (n - 1) * 6, "Mod " #n " mode", 0, kModModes - 1, mode, kEnum, modeText, modeFromText},                  \
        {kM1Rate + (n - 1) * 6, "Mod " #n " rate", 0, 1, 0.5, kAuto, percentText, percentFromText},                    \
        {kM1Amount + (n - 1) * 6, "Mod " #n " amount", -1, 1, 0, kAuto, bipolarText, bipolarFromText},                 \
        {kM1Shape + (n - 1) * 6, "Mod " #n " shape", 0, 1, 0, kAuto, percentText, percentFromText},                    \
        {kM1Dest + (n - 1) * 6, "Mod " #n " dest", 0, kModDests - 1, dest, kEnum, destText, destFromText},              \
        {kM1Sync + (n - 1) * 6, "Mod " #n " sync", 0, 1, 1, kEnum, syncText, syncFromText}

const ParamInfo kTajParams[kTajParamCount] = {
    {kWave, "Wave", 0, kWaveModes - 1, 2, kEnum, waveText, waveFromText},
    {kTune2, "Tune 2", 0, 24, 0, kAuto, semitoneText, nullptr},
    {kCutoff, "Cutoff", 0, 1, 0.6, kAuto, units::hzText, units::hzFromText},
    {kReson, "Reson", 0, 1, 0.25, kAuto, percentText, percentFromText},
    {kEgLevel, "EG level", -1, 1, 0.35, kAuto, bipolarText, bipolarFromText},
    {kVolume, "Volume", -48, 6, -8, kAuto, units::dbText, nullptr},

    {kOscMix, "Osc mix", 0, 1, 0.5, kAuto, mixText, nullptr},
    {kFmAmount, "FM amount", 0, 1, 0.4, kAuto, percentText, percentFromText},
    {kDrift, "Drift", 0, 1, 0.3, kAuto, percentText, percentFromText},
    {kGlide, "Glide", 0, 1, 0, kAuto, glideText, nullptr},
    {kKeyTrack, "Key track", 0, 1, 0.5, kAuto, percentText, percentFromText},
    {kDrive, "Drive", 0, 1, 0.2, kAuto, percentText, percentFromText},

    {kAmpA, "Amp attack", 0, 1, envValue(0.003), kAuto, envTimeText, envTimeFromText},
    {kAmpD, "Amp decay", 0, 1, envValue(0.5), kAuto, envTimeText, envTimeFromText},
    {kAmpS, "Amp sustain", 0, 1, 0.8, kAuto, percentText, percentFromText},
    {kAmpR, "Amp release", 0, 1, envValue(0.25), kAuto, envTimeText, envTimeFromText},
    {kAmpVel, "Amp velocity", 0, 1, 0.3, kAuto, percentText, percentFromText},
    {kAmpTime, "Amp time", -1, 1, 0, kAuto, macroText, nullptr},

    {kFltA, "Filter attack", 0, 1, envValue(0.002), kAuto, envTimeText, envTimeFromText},
    {kFltD, "Filter decay", 0, 1, envValue(0.35), kAuto, envTimeText, envTimeFromText},
    {kFltS, "Filter sustain", 0, 1, 0.2, kAuto, percentText, percentFromText},
    {kFltR, "Filter release", 0, 1, envValue(0.3), kAuto, envTimeText, envTimeFromText},
    {kFltVel, "Filter velocity", 0, 1, 0.4, kAuto, percentText, percentFromText},
    {kFltTime, "Filter time", -1, 1, 0, kAuto, macroText, nullptr},

    TAJ_MOD_PARAMS(1, 0, 1),
    TAJ_MOD_PARAMS(2, 1, 3),
    TAJ_MOD_PARAMS(3, 2, 0),

    {kFx1Type, "FX1 type", 0, kFx1Types - 1, kSCurve, kEnum, fx1Text, fx1FromText},
    {kFx1Cut, "FX1 high-pass", 0, 1, 0, kAuto, percentText, percentFromText},
    {kFx1Gain, "FX1 gain", 0, 1, 0.3, kAuto, percentText, percentFromText},
    {kFx1Level, "FX1 level", 0, 1, 0.7, kAuto, percentText, percentFromText},
    {kFx1Mix, "FX1 mix", 0, 1, 0, kAuto, percentText, percentFromText},
    {kFx2Type, "FX2 type", 0, kFx2Types - 1, kChorus, kEnum, fx2Text, fx2FromText},
    {kFx2P1, "FX2 param 1", 0, 1, 0.5, kAuto, percentText, percentFromText},
    {kFx2P2, "FX2 param 2", 0, 1, 0.3, kAuto, percentText, percentFromText},
    {kFx2P3, "FX2 param 3", 0, 1, 0.7, kAuto, percentText, percentFromText},
    {kFx2P4, "FX2 param 4", 0, 1, 0.5, kAuto, percentText, percentFromText},
    {kFx2Mix, "FX2 mix", 0, 1, 0, kAuto, percentText, percentFromText},
    {kFx3Type, "FX3 type", 0, kFx3Types - 1, kDelay, kEnum, fx3Text, fx3FromText},
    {kFx3P1, "FX3 param 1", 0, 1, 0.6, kAuto, percentText, percentFromText},
    {kFx3P2, "FX3 param 2", 0, 1, 0.5, kAuto, percentText, percentFromText},
    {kFx3P3, "FX3 param 3", 0, 1, 0.5, kAuto, percentText, percentFromText},
    {kFx3P4, "FX3 param 4", 0, 1, 0.4, kAuto, percentText, percentFromText},
    {kFx3Mix, "FX3 mix", 0, 1, 0, kAuto, percentText, percentFromText},
    {kFx3Sync, "FX3 sync", 0, 1, 1, kEnum, syncText, syncFromText},
};

constexpr clap_id kNone = CLAP_INVALID_ID;
#define TAJ_MOD_PAGE(n)                                                                                                 \
    {"Mod " #n,                                                                                                        \
     {modParam(n - 1, kMfMode), modParam(n - 1, kMfRate), modParam(n - 1, kMfAmount), modParam(n - 1, kMfShape),      \
      modParam(n - 1, kMfDest), modParam(n - 1, kMfSync), kNone, kNone}}
const RemotePage kTajPages[] = {
    {"Sound", {kWave, kTune2, kCutoff, kReson, kEgLevel, kVolume, kNone, kNone}},
    {"Voice", {kOscMix, kFmAmount, kDrift, kGlide, kKeyTrack, kDrive, kNone, kNone}},
    {"Amp EG", {kAmpA, kAmpD, kAmpS, kAmpR, kAmpVel, kAmpTime, kNone, kNone}},
    {"Filter EG", {kFltA, kFltD, kFltS, kFltR, kFltVel, kFltTime, kNone, kNone}},
    TAJ_MOD_PAGE(1),
    TAJ_MOD_PAGE(2),
    TAJ_MOD_PAGE(3),
    {"FX1", {kFx1Type, kFx1Cut, kFx1Gain, kFx1Level, kFx1Mix, kNone, kNone, kNone}},
    {"FX2", {kFx2Type, kFx2P1, kFx2P2, kFx2P3, kFx2P4, kFx2Mix, kNone, kNone}},
    {"FX3", {kFx3Type, kFx3P1, kFx3P2, kFx3P3, kFx3P4, kFx3Mix, kFx3Sync, kNone}},
};

const char* const kTajFeatures[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER,
                                    CLAP_PLUGIN_FEATURE_MONO, nullptr};
} // namespace

const clap_plugin_descriptor_t kTajDescriptor = {
    CLAP_VERSION_INIT, "org.example.tajfun", "Tajfun", "Example", "", "", "", "0.2.0",
    "A two-oscillator analog-style mono synth with a ladder filter and three modulators", kTajFeatures};

namespace
{
const PluginDef kTajDef = {&kTajDescriptor, kTajParams, paramCountOf(kTajParams), kTajPages,
                           sizeof kTajPages / sizeof kTajPages[0], false, 1};
} // namespace

Tajfun::Tajfun(const clap_host_t* host) : PluginBase(host, kTajDef) {}

const clap_plugin_t* createTajfun(const clap_host_t* host)
{
    auto* s = new (std::nothrow) Tajfun(host);
    return s ? s->clapPlugin() : nullptr;
}

// ---- Parameter texts that depend on other parameters -------------------------------------------------------------

bool Tajfun::paramText(uint32_t index, double v, char* out, uint32_t size) const
{
    const clap_id id = param(index).id;
    if (id >= kFx1Type)
        return fxText(id, v, out, size);
    if (id < kM1Mode)
        return false;
    const int m = (id - kM1Mode) / kModFields, field = (id - kM1Mode) % kModFields;
    const int mode = stepped(valueOf(modParam(m, kMfMode)), kModModes);
    const bool sync = valueOf(modParam(m, kMfSync)) >= 0.5f;
    if (field == kMfRate)
    {
        if (mode == Modulator::Env)
            secondsText(envModSeconds(v), out, size);
        else if (sync)
            std::snprintf(out, size, "%s", kSyncNames[syncIndex(v)]);
        else if (freeHz(v) < 1)
            std::snprintf(out, size, "%.2f Hz", freeHz(v));
        else
            std::snprintf(out, size, "%.1f Hz", freeHz(v));
        return true;
    }
    if (field == kMfShape)
    {
        switch (mode)
        {
        case Modulator::Lfo:
        {
            static const char* const names[4] = {"Sine", "Tri", "Saw", "Square"};
            const double x = v * 3;
            const int a = std::min(2, static_cast<int>(x));
            const double f = x - a;
            if (f < 0.05)
                std::snprintf(out, size, "%s", names[a]);
            else if (f > 0.95)
                std::snprintf(out, size, "%s", names[a + 1]);
            else
                std::snprintf(out, size, "%s>%s", names[a], names[a + 1]);
            return true;
        }
        case Modulator::Env:
            std::snprintf(out, size, "Curve %.0f %%", v * 100);
            return true;
        case Modulator::Random:
            std::snprintf(out, size, "Smooth %.0f %%", v * 100);
            return true;
        default:
            std::snprintf(out, size, "%d steps", 2 + static_cast<int>(v * 14 + 0.5));
            return true;
        }
    }
    return false;
}

bool Tajfun::fxText(clap_id id, double v, char* out, uint32_t size) const
{
    const auto bipolar = [&](double x) { return x * 2 - 1; };
    switch (id)
    {
    case kFx1Cut:
        if (v <= 0.001)
            std::snprintf(out, size, "Off");
        else
            units::hzText(v, out, size);
        return true;
    case kFx1Gain:
        if (stepped(valueOf(kFx1Type), kFx1Types) == kCrusher)
            std::snprintf(out, size, "%.1f kHz", sampleRate_ * std::exp2(-v * 7.0) / 1000.0);
        else
            std::snprintf(out, size, "+%.0f dB", v * 36);
        return true;
    case kFx1Level:
        if (stepped(valueOf(kFx1Type), kFx1Types) == kCrusher)
            std::snprintf(out, size, "%.0f bits", 1 + std::round(v * 15));
        else
            percentText(v, out, size);
        return true;
    case kFx2P1:
    case kFx2P2:
    case kFx2P3:
    case kFx2P4:
    {
        const int t = stepped(valueOf(kFx2Type), kFx2Types);
        const char* l = fxLabel(id, t);
        if (! std::strcmp(l, "-"))
            std::snprintf(out, size, "-");
        else if (! std::strcmp(l, "SPD") && t == kPhaser)
        {
            const double b = bipolar(v);
            std::snprintf(out, size, "%+.2f Hz", std::fabs(b) < 0.02 ? 0.0 : (b > 0 ? 1 : -1) * 0.03 * std::exp2(std::fabs(b) * 8));
        }
        else if (! std::strcmp(l, "SPD"))
            std::snprintf(out, size, "%.2f Hz", (t == kFlanger ? 0.02 : 0.05) * std::exp2(v * 8));
        else if (! std::strcmp(l, "SL") || ! std::strcmp(l, "SR"))
            std::snprintf(out, size, "%+.0f st", std::round(bipolar(v) * 12));
        else if (! std::strcmp(l, "DMP"))
        {
            const double b = bipolar(v);
            if (std::fabs(b) < 0.02)
                std::snprintf(out, size, "Off");
            else
                std::snprintf(out, size, "%s %.0f %%", b < 0 ? "LP" : "HP", std::fabs(b) * 100);
        }
        else if (fxBipolar(id, t))
            bipolarText(bipolar(v), out, size);
        else
            percentText(v, out, size);
        return true;
    }
    case kFx3P1:
    case kFx3P2:
    case kFx3P3:
    case kFx3P4:
    {
        const int t = stepped(valueOf(kFx3Type), kFx3Types);
        const char* l = fxLabel(id, t);
        const bool sync = valueOf(kFx3Sync) >= 0.5f;
        if (! std::strcmp(l, "-"))
            std::snprintf(out, size, "-");
        else if (! std::strcmp(l, "L") || ! std::strcmp(l, "R") || ! std::strcmp(l, "TIME"))
        {
            if (sync)
                std::snprintf(out, size, "%s", kDelayNames[delayIndex(v)]);
            else
                secondsText(delaySeconds(v), out, size);
        }
        else if (! std::strcmp(l, "DMP"))
        {
            const double b = bipolar(v);
            if (std::fabs(b) < 0.02)
                std::snprintf(out, size, "Off");
            else
                std::snprintf(out, size, "%s %.0f %%", b < 0 ? "LP" : "HP", std::fabs(b) * 100);
        }
        else if (! std::strcmp(l, "PRE"))
            std::snprintf(out, size, "%.0f ms", v * 250);
        else if (! std::strcmp(l, "FDB") && (t == kLargeVerb || t == kSoftVerb))
            std::snprintf(out, size, "%.1f s", 0.3 * std::exp2(v * 6));
        else if (! std::strcmp(l, "GRN"))
        {
            const int n = static_cast<int>(std::round(bipolar(v) * 12));
            if (n < 0)
                std::snprintf(out, size, "%d rev", -n);
            else
                std::snprintf(out, size, "%d", n);
        }
        else if (! std::strcmp(l, "TUNE"))
            std::snprintf(out, size, "+/-%.1f st", v * v * 12);
        else if (! std::strcmp(l, "SIZE") && t == kCloud)
            std::snprintf(out, size, "%.0f ms", 20 * std::exp2(v * 4.6));
        else
            percentText(v, out, size);
        return true;
    }
    default:
        return false;
    }
}

// ---- Activation and parameters ----------------------------------------------------------------------------------

bool Tajfun::onActivate(double sampleRate)
{
    const auto frames = static_cast<uint32_t>(sampleRate * 0.010);
    for (Ramp* r : {&cutoff_, &reson_, &volume_, &egLevel_, &oscMix_, &fm_, &drive_})
        r->setLength(frames);
    soften_.set(13000.0f, static_cast<float>(sampleRate));
    fx_.prepare(sampleRate);
    onReset();
    return true;
}

void Tajfun::onReset()
{
    cutoff_.snap(valueOf(kCutoff));
    reson_.snap(valueOf(kReson));
    volume_.snap(units::gain(valueOf(kVolume)));
    egLevel_.snap(valueOf(kEgLevel));
    oscMix_.snap(valueOf(kOscMix));
    fm_.snap(valueOf(kFmAmount));
    drive_.snap(valueOf(kDrive));
    updateEnvelopes();
    updateStatic();
    held_ = 0;
    voiceOn_ = choking_ = false;
    ampEnv_ = AdsrEnv{};
    fltEnv_ = AdsrEnv{};
    updateEnvelopes();
    ladder_.clear();
    soften_.z = 0;
    prevIn_ = 0;
    bend_ = 0;
    noteCount_ = 0;
    untilControl_ = 0;
    gate_.store(false, std::memory_order_relaxed);
    for (float& d : modDest_)
        d = 0;
    updateFx();
    fx_.clear();
    untilFx_ = 0;
    screenChanged();
}

void Tajfun::updateFx()
{
    FxSettings s;
    const auto bi = [](float v) { return v * 2 - 1; };
    s.type1 = stepped(valueOf(kFx1Type), kFx1Types);
    s.cut = valueOf(kFx1Cut);
    if (s.cut > 0.001f)
        s.cut = std::clamp(s.cut + modDest_[11] / 3.0f, 0.002f, 1.0f); // HPF: about +/-3 octaves per full amount
    s.gain = valueOf(kFx1Gain);
    s.level = valueOf(kFx1Level);
    s.mix1 = std::clamp(valueOf(kFx1Mix) + modDest_[8], 0.0f, 1.0f);
    s.type2 = stepped(valueOf(kFx2Type), kFx2Types);
    for (int i = 0; i < 4; ++i)
    {
        const clap_id id = kFx2P1 + i;
        s.p2[i] = fxBipolar(id, s.type2) ? bi(valueOf(id)) : valueOf(id);
    }
    s.mix2 = std::clamp(valueOf(kFx2Mix) + modDest_[9], 0.0f, 1.0f);
    s.type3 = stepped(valueOf(kFx3Type), kFx3Types);
    for (int i = 0; i < 4; ++i)
    {
        const clap_id id = kFx3P1 + i;
        s.p3[i] = fxBipolar(id, s.type3) ? bi(valueOf(id)) : valueOf(id);
    }
    s.mix3 = std::clamp(valueOf(kFx3Mix) + modDest_[10], 0.0f, 1.0f);
    const bool sync = valueOf(kFx3Sync) >= 0.5f;
    auto time = [&](float v) {
        const double sec = sync ? kDelayBeats[delayIndex(v)] * 60.0 / std::max(20.0, tempo_) : delaySeconds(v);
        return static_cast<float>(std::min(1.0, sec)); // as on the original: at most one second
    };
    s.timeL = time(valueOf(kFx3P1));
    s.timeR = time(valueOf(kFx3P2));
    fx_.set(s);
}

void Tajfun::updateEnvelopes()
{
    const float rate = static_cast<float>(sampleRate_);
    const double am = timeMacro(valueOf(kAmpTime)), fm = timeMacro(valueOf(kFltTime));
    ampEnv_.set(envSeconds(valueOf(kAmpA)) * am, envSeconds(valueOf(kAmpD)) * am, valueOf(kAmpS),
                envSeconds(valueOf(kAmpR)) * am, rate);
    fltEnv_.set(envSeconds(valueOf(kFltA)) * fm, envSeconds(valueOf(kFltD)) * fm, valueOf(kFltS),
                envSeconds(valueOf(kFltR)) * fm, rate);
}

void Tajfun::updateStatic()
{
    const double g = glideSeconds(valueOf(kGlide));
    // Per control tick, the pitch covers this share of the way to its target (an RC glide).
    glideCoef_ = g <= 0 ? 1.0f
                        : static_cast<float>(1.0 - std::exp(-3.0 * kControlFrames / (g * sampleRate_)));
}

void Tajfun::onParamChanged(uint32_t index, double v)
{
    const clap_id id = param(index).id;
    switch (id)
    {
    case kCutoff: cutoff_.setTarget(static_cast<float>(v)); break;
    case kReson: reson_.setTarget(static_cast<float>(v)); break;
    case kVolume: volume_.setTarget(units::gain(v)); break;
    case kEgLevel: egLevel_.setTarget(static_cast<float>(v)); break;
    case kOscMix: oscMix_.setTarget(static_cast<float>(v)); break;
    case kFmAmount: fm_.setTarget(static_cast<float>(v)); break;
    case kDrive: drive_.setTarget(static_cast<float>(v)); break;
    case kGlide: updateStatic(); break;
    default:
        if (id >= kAmpA && id <= kFltTime)
            updateEnvelopes();
        break;
    }
    screenChanged();
}

double Tajfun::modCycleSeconds(int m) const
{
    const double rate = valueOf(modParam(m, kMfRate));
    if (valueOf(modParam(m, kMfSync)) >= 0.5f)
        return kSyncBeats[syncIndex(rate)] * 60.0 / std::max(20.0, tempo_);
    return 1.0 / freeHz(rate);
}

// ---- Notes ------------------------------------------------------------------------------------------------------

namespace
{
bool matches(const clap_event_note_t& n, int16_t port, int16_t channel, int16_t key, int32_t id)
{
    return (n.port_index < 0 || n.port_index == port) && (n.channel < 0 || n.channel == channel) &&
           (n.key < 0 || n.key == key) && (n.note_id < 0 || n.note_id == id);
}
} // namespace

void Tajfun::endNote(const Note& n, uint32_t time, const clap_output_events_t* out)
{
    clap_event_note_t end{};
    end.header = {sizeof end, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_END, 0};
    end.port_index = n.port;
    end.channel = n.channel;
    end.key = n.key;
    end.note_id = n.noteId;
    out->try_push(out, &end.header);
}

void Tajfun::startNote(const Note& n, bool retrigger)
{
    const bool wasOn = voiceOn_;
    sounding_ = n;
    pitchTarget_ = n.key;
    if (! wasOn || glideCoef_ >= 1.0f)
        pitch_ = pitchTarget_;
    if (! retrigger)
        return;
    velocity_ = n.velocity;
    if (! wasOn)
    {
        // From silence: the "analog" wander and the modulators start from a state the note count picks, so the same
        // notes always give the same sound (sleep or not, SPEC 11).
        const uint32_t seed = ++noteCount_;
        drift1_.reset(seed * 3 + 1);
        drift2_.reset(seed * 3 + 2);
        Rng r;
        r.seed(seed);
        osc1_.phase = (r.bipolar() + 1) * 0.5f;
        osc2_.phase = (r.bipolar() + 1) * 0.5f;
        for (int m = 0; m < 3; ++m)
            mods_[m].reset(seed * 7 + m);
        ladder_.clear();
        prevIn_ = 0;
    }
    for (int m = 0; m < 3; ++m)
        mods_[m].trigger(stepped(valueOf(modParam(m, kMfMode)), kModModes));
    ampEnv_.gateOn();
    fltEnv_.gateOn();
    choking_ = false;
    chokeGain_ = 1;
    voiceOn_ = true;
    untilControl_ = 0; // the new pitch and cutoff at once
    gate_.store(true, std::memory_order_relaxed);
}

void Tajfun::noteOn(const clap_event_note_t& n, const clap_output_events_t* out)
{
    if (n.key < 0 || n.key > 127)
        return;
    const Note note{n.port_index, n.channel, n.key, n.note_id, static_cast<float>(n.velocity)};
    const bool legato = held_ > 0 && voiceOn_ && ! choking_;
    if (voiceOn_ && held_ == 0)
        endNote(sounding_, n.header.time, out); // a releasing note gives its voice to the new one
    if (held_ == kStack)
    {
        endNote(stack_[0], n.header.time, out); // the oldest held note, long silent, ends
        std::memmove(stack_, stack_ + 1, sizeof(Note) * (kStack - 1));
        --held_;
    }
    stack_[held_++] = note;
    startNote(note, ! legato);
}

void Tajfun::noteOff(const clap_event_note_t& n, bool choke, const clap_output_events_t* out)
{
    const uint32_t time = n.header.time;
    bool topGone = false;
    const int top = held_ - 1;
    int kept = 0;
    for (int i = 0; i < held_; ++i)
    {
        const Note& s = stack_[i];
        if (! matches(n, s.port, s.channel, s.key, s.noteId))
        {
            stack_[kept++] = s;
            continue;
        }
        if (i == top)
            topGone = true;
        else
            endNote(s, time, out); // held but silent: it ends now
    }
    held_ = kept;
    if (topGone)
    {
        if (held_ > 0)
        {
            endNote(sounding_, time, out);
            startNote(stack_[held_ - 1], false); // back to the previous held note, legato
            return;
        }
        if (choke)
        {
            choking_ = true;
            chokeStep_ = chokeGain_ / kChokeFrames;
        }
        else
        {
            ampEnv_.gateOff();
            fltEnv_.gateOff();
        }
        gate_.store(false, std::memory_order_relaxed);
        return;
    }
    // A choke for a note that is already releasing silences it too.
    if (choke && voiceOn_ && held_ == 0 && ! choking_ &&
        matches(n, sounding_.port, sounding_.channel, sounding_.key, sounding_.noteId))
    {
        choking_ = true;
        chokeStep_ = chokeGain_ / kChokeFrames;
    }
}

// ---- Processing -------------------------------------------------------------------------------------------------

clap_process_status Tajfun::onProcess(const clap_process_t* p)
{
    if (p->transport && (p->transport->flags & CLAP_TRANSPORT_HAS_TEMPO))
        tempo_ = p->transport->tempo;
    if (p->audio_outputs_count < 1 || p->audio_outputs[0].channel_count < 1 || ! p->audio_outputs[0].data32)
        return CLAP_PROCESS_ERROR;
    float* left = p->audio_outputs[0].data32[0];
    float* right = p->audio_outputs[0].channel_count > 1 ? p->audio_outputs[0].data32[1] : left;

    slices(
        p, [&](uint32_t from, uint32_t to) { render(left + from, right + from, to - from, from, p->out_events); },
        [&](const clap_event_header_t* e) { handle(e, p->out_events); });

    bool settled = true;
    for (const Ramp* r : {&cutoff_, &reson_, &volume_, &egLevel_, &oscMix_, &fm_, &drive_})
        settled = settled && r->settled();
    return ! voiceOn_ && fx_.idle() && settled ? CLAP_PROCESS_SLEEP : CLAP_PROCESS_CONTINUE;
}

void Tajfun::handle(const clap_event_header_t* e, const clap_output_events_t* out)
{
    if (paramEvent(e) || e->space_id != CLAP_CORE_EVENT_SPACE_ID)
        return;
    switch (e->type)
    {
    case CLAP_EVENT_NOTE_ON:
        noteOn(*reinterpret_cast<const clap_event_note_t*>(e), out);
        break;
    case CLAP_EVENT_NOTE_OFF:
        noteOff(*reinterpret_cast<const clap_event_note_t*>(e), false, out);
        break;
    case CLAP_EVENT_NOTE_CHOKE:
        noteOff(*reinterpret_cast<const clap_event_note_t*>(e), true, out);
        break;
    case CLAP_EVENT_NOTE_EXPRESSION:
    {
        const auto* x = reinterpret_cast<const clap_event_note_expression_t*>(e);
        if (x->expression_id == CLAP_NOTE_EXPRESSION_TUNING && (x->key < 0 || x->key == sounding_.key))
            bend_ = static_cast<float>(std::clamp(x->value, -48.0, 48.0));
        break;
    }
    case CLAP_EVENT_TRANSPORT:
    {
        const auto* t = reinterpret_cast<const clap_event_transport_t*>(e);
        if (t->flags & CLAP_TRANSPORT_HAS_TEMPO)
            tempo_ = t->tempo;
        break;
    }
    default:
        break;
    }
}

void Tajfun::control()
{
    const float rate = static_cast<float>(sampleRate_);
    const float ctrlRate = rate / kControlFrames;

    // The three modulators, summed per destination.
    float dest[kModDests] = {};
    for (int m = 0; m < 3; ++m)
    {
        const int mode = stepped(valueOf(modParam(m, kMfMode)), kModModes);
        const float amount = valueOf(modParam(m, kMfAmount));
        const float shape = valueOf(modParam(m, kMfShape));
        float cycle;
        if (mode == Modulator::Env)
            cycle = static_cast<float>(1.0 / (envModSeconds(valueOf(modParam(m, kMfRate))) * ctrlRate));
        else
            cycle = static_cast<float>(1.0 / (modCycleSeconds(m) * ctrlRate));
        const float v = mods_[m].tick(mode, cycle, shape, 1.0f / (0.002f * ctrlRate));
        dest[stepped(valueOf(modParam(m, kMfDest)), kModDests)] += v * amount;
    }

    for (int d = 0; d < kModDests; ++d)
        modDest_[d] = dest[d];

    // Pitch: glide, bend, modulation and the oscillators' wander.
    pitch_ += (pitchTarget_ - pitch_) * glideCoef_;
    const float drift = valueOf(kDrift);
    const float d1 = drift1_.tick(ctrlRate) * drift * 0.10f;
    const float d2 = drift2_.tick(ctrlRate) * drift * 0.14f + drift * 0.05f;
    const float p1 = pitch_ + bend_ + dest[0] * 12.0f + d1;
    const float p2 = pitch_ + bend_ + dest[0] * 12.0f + valueOf(kTune2) + dest[4] * 12.0f + d2;
    const auto step = [rate](float key) {
        return std::min(0.45f, 440.0f * std::exp2((key - 69.0f) / 12.0f) / rate);
    };
    step1_ = step(p1);
    step2_ = step(p2);

    mix_ = std::clamp(oscMix_.value() + dest[5], 0.0f, 1.0f);
    fmIndex_ = std::clamp(fm_.value() + dest[3], 0.0f, 1.0f) * 3.5f;
    driveGain_ = 0.7f * (1.0f + 4.0f * std::clamp(drive_.value() + dest[7], 0.0f, 1.0f));
    modVolume_ = std::max(0.0f, 1.0f + dest[6]);

    // Cutoff: the knob, the filter envelope (scaled by velocity), key tracking and modulation, in octaves.
    const float velScale = 1.0f - valueOf(kFltVel) * (1.0f - velocity_);
    const float octaves = egLevel_.value() * 6.0f * fltEnv_.value * velScale +
                          valueOf(kKeyTrack) * (pitch_ - 60.0f) / 12.0f + dest[1] * 5.0f;
    const float hz = static_cast<float>(units::hz(cutoff_.value())) * std::exp2(octaves);
    ladder_.tune(std::clamp(hz, 10.0f, 30000.0f), std::clamp(reson_.value() + dest[2], 0.0f, 1.0f), 2.0f * rate);
}

void Tajfun::render(float* left, float* right, uint32_t frames, uint32_t time, const clap_output_events_t* out)
{
    const int wave = stepped(valueOf(kWave), kWaveModes);
    const Shape s1 = kOsc1Shape[wave], s2 = kOsc2Shape[wave];
    const float ampVel = valueOf(kAmpVel);
    for (uint32_t i = 0; i < frames; ++i)
    {
        cutoff_.next();
        reson_.next();
        egLevel_.next();
        oscMix_.next();
        fm_.next();
        drive_.next();
        const float volume = volume_.next();
        if (! voiceOn_)
        {
            // The effects' tails go on after the voice; once they have died the chain is idle and costs nothing.
            float l = 0, r = 0;
            if (! fx_.idle())
            {
                if (untilFx_ == 0)
                    untilFx_ = kControlFrames, updateFx();
                --untilFx_;
                fx_.run(0.0f, l, r);
                if (fx_.idle())
                    untilFx_ = 0;
            }
            left[i] = softClip(l);
            right[i] = softClip(r);
            continue;
        }
        if (untilControl_ == 0)
        {
            untilControl_ = kControlFrames;
            control();
        }
        --untilControl_;

        const float amp = ampEnv_.run();
        fltEnv_.run();

        float x;
        if (wave == 0)
        {
            // FM: oscillator 2 (a sine, Tune 2 above) bends the pitch of oscillator 1; Osc mix lets it be heard too.
            const float m = osc2_.run(Shape::Sine, step2_);
            const float c = osc1_.run(Shape::Sine, step1_ * (1.0f + fmIndex_ * m));
            x = c * (1.0f - mix_) + m * mix_ * 0.7f;
        }
        else
        {
            const float a = osc1_.run(s1, step1_), b = osc2_.run(s2, step2_);
            x = a * (1.0f - mix_) + b * mix_;
        }
        x = soften_.run(x) * driveGain_;

        // The ladder at twice the rate: the halfway sample by linear interpolation, the output averaged back.
        const float y0 = ladder_.run(0.5f * (prevIn_ + x));
        const float y1 = ladder_.run(x);
        prevIn_ = x;
        const float f = 0.5f * (y0 + y1);

        const float velGain = 1.0f - ampVel * (1.0f - velocity_);
        float y = f * amp * velGain * volume * modVolume_ * 1.6f;
        if (choking_)
        {
            chokeGain_ = std::max(0.0f, chokeGain_ - chokeStep_);
            y *= chokeGain_;
        }
        if (untilFx_ == 0)
            untilFx_ = kControlFrames, updateFx();
        --untilFx_;
        float l, r;
        if (! fx_.run(y, l, r))
        {
            l = r = 0;
            untilFx_ = 0;
        }
        left[i] = softClip(l);
        right[i] = softClip(r);

        if (ampEnv_.stage == AdsrEnv::Idle || (choking_ && chokeGain_ <= 0.0f))
        {
            voiceOn_ = false;
            choking_ = false;
            ampEnv_ = AdsrEnv{};
            fltEnv_ = AdsrEnv{};
            updateEnvelopes();
            ladder_.clear();
            soften_.z = 0;
            prevIn_ = 0;
            held_ = 0; // a choke may have left none; a finished release had none
            endNote(sounding_, time + i, out);
            gate_.store(false, std::memory_order_relaxed);
            screenChanged();
        }
    }
}

// ---- Extensions -------------------------------------------------------------------------------------------------

namespace
{
Tajfun& taj(const clap_plugin_t* p)
{
    return static_cast<Tajfun&>(*PluginBase::from(p));
}
uint32_t notePortCount(const clap_plugin_t*, bool input)
{
    return input ? 1 : 0;
}
bool notePort(const clap_plugin_t*, uint32_t index, bool input, clap_note_port_info_t* info)
{
    if (! input || index != 0)
        return false;
    *info = {};
    info->id = 0;
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP;
    info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    std::snprintf(info->name, sizeof info->name, "Notes");
    return true;
}
const clap_plugin_note_ports_t kNotePorts = {notePortCount, notePort};

bool presetFromLocation(const clap_plugin_t* p, uint32_t kind, const char* location, const char* key)
{
    if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN || location || ! key)
        return false;
    return taj(p).loadPreset(key);
}
const clap_plugin_preset_load_t kPresetLoad = {presetFromLocation};
} // namespace

bool Tajfun::loadPreset(const char* key)
{
    for (uint32_t i = 0; i < kTajPresetCount; ++i)
        if (! std::strcmp(kTajPresets[i].key, key))
        {
            double values[kTajParamCount];
            for (uint32_t k = 0; k < kTajParamCount; ++k)
                values[k] = param(k).def;
            for (const auto& v : kTajPresets[i].values)
            {
                if (v.id == 0)
                    break;
                values[tajIndex(v.id)] = v.v;
            }
            setAllFromMain(values);
            if (hostParams_)
                hostParams_->rescan(host_, CLAP_PARAM_RESCAN_VALUES);
            if (hostPresetLoad_)
                hostPresetLoad_->loaded(host_, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key);
            return true;
        }
    if (hostPresetLoad_)
        hostPresetLoad_->on_error(host_, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key, 0, "no such preset");
    return false;
}

const void* Tajfun::onExtension(const char* id)
{
    if (! std::strcmp(id, CLAP_EXT_NOTE_PORTS))
        return &kNotePorts;
    if (! std::strcmp(id, CLAP_EXT_PRESET_LOAD) || ! std::strcmp(id, CLAP_EXT_PRESET_LOAD_COMPAT))
        return &kPresetLoad;
    if (! std::strcmp(id, SIXTEEN_EXT_SCREEN))
        return &TajScreen::kVersion2;
    if (! std::strcmp(id, SIXTEEN_EXT_SCREEN_V1))
        return &TajScreen::kVersion1;
    return nullptr;
}

} // namespace tpl
