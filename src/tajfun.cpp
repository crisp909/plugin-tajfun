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
const char* const kModDestNames[kModDests] = {
    "PITCH",   "CUTOFF",  "RESON",   "FM",      "CV2",     "OSC MIX", "VCA",     "DRIVE",   "FX1 MIX", "FX2 MIX",
    "FX3 MIX", "HPF",     "CV1",     "WAVE",    "FFM",     "EG LVL",  "FLT T",   "AMP T",   "M1 RATE", "M2 RATE",
    "M3 RATE", "M1 LVL",  "M2 LVL",  "M3 LVL",  "FX1 GAIN", "FX2 P1", "FX2 P2",  "FX3 P1",  "FX3 FDB", "---"};
const char* const kLfoWaveNames[kLfoWaves] = {"TRI", "SQUARE", "PULSE", "TRAPEZ", "CHAOS"};
const char* const kSyncModeNames[kSyncModes] = {"FREE", "KEY", "BPM", "BPM KEY"};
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
                                              {"TUN", "SIZE", "GRN", "FDB"}};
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
// TIME: -1 makes the envelope 10 times slower, +1 six times faster (as on the original).
double timeMacro(double v) { return v < 0 ? std::pow(10.0, -v) : std::pow(6.0, -v); }
double glideSeconds(double v) { return 2.0 * v * v * v; }
double freeHz(double v) { return 0.02 * std::exp2(11.0 * v); }     // 0.02 .. 41 Hz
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
void macroText(double v, char* out, uint32_t size)
{
    const double m = timeMacro(v);
    if (m >= 1)
        std::snprintf(out, size, "%.1fx slower", m);
    else
        std::snprintf(out, size, "%.1fx faster", 1 / m);
}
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
void waveText(double v, char* out, uint32_t size)
{
    // WAVE fades between neighbouring positions: "SAW+SAW>SQR+SQR 40%" between two of them.
    const int a = std::clamp(static_cast<int>(v), 0, kWaveModes - 1);
    const double f = v - a;
    if (f < 0.02 || a == kWaveModes - 1)
        std::snprintf(out, size, "%s", kWaveNames[a]);
    else if (f > 0.98)
        std::snprintf(out, size, "%s", kWaveNames[a + 1]);
    else
        std::snprintf(out, size, "%s>%s %.0f%%", kWaveNames[a], kWaveNames[a + 1], f * 100);
}
bool waveFromText(const char* t, double* out) { return enumFromText(kWaveNames, t, out); }
void modeText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kModModeNames[stepped(v, kModModes)]); }
bool modeFromText(const char* t, double* out) { return enumFromText(kModModeNames, t, out); }
void destText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kModDestNames[stepped(v, kModDests)]); }
bool destFromText(const char* t, double* out) { return enumFromText(kModDestNames, t, out); }
const char* const kSyncWords[2] = {"Free", "Sync"};
void syncText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kSyncWords[stepped(v, 2)]); }
void syncModeText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kSyncModeNames[stepped(v, kSyncModes)]); }
bool syncModeFromText(const char* t, double* out) { return enumFromText(kSyncModeNames, t, out); }
void centsText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%+.0f cents", v); }
const char* const kOnOff[2] = {"Off", "On"};
void onOffText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kOnOff[stepped(v, 2)]); }
bool onOffFromText(const char* t, double* out) { return enumFromText(kOnOff, t, out); }
const char* const kGlideModes[2] = {"On", "Auto"};
void glideModeText(double v, char* out, uint32_t size) { std::snprintf(out, size, "%s", kGlideModes[stepped(v, 2)]); }
bool glideModeFromText(const char* t, double* out) { return enumFromText(kGlideModes, t, out); }
// A pitch route's level: 0..0.9 semitones over the first 30 %, then 1..24 (as on the original).
double pitchSemis(double lvl)
{
    const double a = std::fabs(lvl);
    const double st = a <= 0.3 ? a / 0.3 * 0.9 : 1.0 + (a - 0.3) / 0.7 * 23.0;
    return lvl < 0 ? -st : st;
}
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
    {modParam(n - 1, kMfMode), "Mod " #n " mode", 0, kModModes - 1, mode, kEnum, modeText, modeFromText},               \
        {modParam(n - 1, kMfP1), "Mod " #n " P1", 0, 1, 0.5, kAuto, percentText, percentFromText},                    \
        {modParam(n - 1, kMfLvlA), "Mod " #n " A level", -1, 1, 0, kAuto, bipolarText, bipolarFromText},               \
        {modParam(n - 1, kMfP2), "Mod " #n " P2", 0, 1, 0, kAuto, percentText, percentFromText},                      \
        {modParam(n - 1, kMfDestA), "Mod " #n " A dest", 0, kModDests - 1, dest, kEnum, destText, destFromText},       \
        {modParam(n - 1, kMfSync), "Mod " #n " sync", 0, kSyncModes - 1, kSyncBpmKey, kEnum, syncModeText,             \
         syncModeFromText}
#define TAJ_MOD_EXT(n)                                                                                                  \
    {modParam(n - 1, kMfP3), "Mod " #n " P3", 0, 1, 0.5, kAuto, percentText, percentFromText},                        \
        {modParam(n - 1, kMfDestB), "Mod " #n " B dest", 0, kModDests - 1, kDestOff, kEnum, destText, destFromText},   \
        {modParam(n - 1, kMfLvlB), "Mod " #n " B level", -1, 1, 0, kAuto, bipolarText, bipolarFromText},               \
        {modParam(n - 1, kMfDestC), "Mod " #n " C dest", 0, kModDests - 1, kDestOff, kEnum, destText, destFromText},   \
        {modParam(n - 1, kMfLvlC), "Mod " #n " C level", -1, 1, 0, kAuto, bipolarText, bipolarFromText}
constexpr uint32_t kHiddenAuto = kAuto | CLAP_PARAM_IS_HIDDEN;
#define TAJ_STEP(n, i) {stepParam(n - 1, i), "Mod " #n " step " #i, -1, 1, 0, kHiddenAuto, bipolarText, bipolarFromText}
#define TAJ_STEPS(n)                                                                                                    \
    TAJ_STEP(n, 0), TAJ_STEP(n, 1), TAJ_STEP(n, 2), TAJ_STEP(n, 3), TAJ_STEP(n, 4), TAJ_STEP(n, 5), TAJ_STEP(n, 6),    \
        TAJ_STEP(n, 7), TAJ_STEP(n, 8), TAJ_STEP(n, 9), TAJ_STEP(n, 10), TAJ_STEP(n, 11), TAJ_STEP(n, 12),               \
        TAJ_STEP(n, 13), TAJ_STEP(n, 14), TAJ_STEP(n, 15)

const ParamInfo kTajParams[kTajParamCount] = {
    {kWave, "Wave", 0, kWaveModes - 1, 2, kAuto, waveText, waveFromText}, // fades between the seven positions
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

    {kFfm, "VCF FFM", 0, 1, 0, kAuto, percentText, percentFromText},
    {kMasterTune, "Master tune", -100, 100, 0, kAuto, centsText, nullptr},
    {kLegato, "Legato", 0, 1, 1, kEnum, onOffText, onOffFromText},
    {kGlideMode, "Glide mode", 0, 1, 0, kEnum, glideModeText, glideModeFromText},
    TAJ_MOD_EXT(1),
    TAJ_MOD_EXT(2),
    TAJ_MOD_EXT(3),
    TAJ_STEPS(1),
    TAJ_STEPS(2),
    TAJ_STEPS(3),
};

constexpr clap_id kNone = CLAP_INVALID_ID;
#define TAJ_MOD_PAGE(n)                                                                                                 \
    {"Mod " #n,                                                                                                        \
     {modParam(n - 1, kMfMode), modParam(n - 1, kMfP1), modParam(n - 1, kMfP2), modParam(n - 1, kMfP3),                \
      modParam(n - 1, kMfDestA), modParam(n - 1, kMfLvlA), modParam(n - 1, kMfDestB), modParam(n - 1, kMfLvlB)}}
const RemotePage kTajPages[] = {
    {"Sound", {kWave, kTune2, kCutoff, kReson, kEgLevel, kVolume, kNone, kNone}},
    {"Voice", {kOscMix, kFmAmount, kFfm, kGlide, kKeyTrack, kDrive, kDrift, kMasterTune}},
    {"Amp EG", {kAmpA, kAmpD, kAmpS, kAmpR, kAmpVel, kAmpTime, kNone, kNone}},
    {"Filter EG", {kFltA, kFltD, kFltS, kFltR, kFltVel, kFltTime, kNone, kNone}},
    TAJ_MOD_PAGE(1),
    TAJ_MOD_PAGE(2),
    TAJ_MOD_PAGE(3),
    {"FX1", {kFx1Type, kFx1Cut, kFx1Gain, kFx1Level, kFx1Mix, kNone, kNone, kNone}},
    {"FX2", {kFx2Type, kFx2P1, kFx2P2, kFx2P3, kFx2P4, kFx2Mix, kNone, kNone}},
    {"FX3", {kFx3Type, kFx3P1, kFx3P2, kFx3P3, kFx3P4, kFx3Mix, kFx3Sync, kNone}}, // FX2/3: see remotePageParams
};

const char* const kTajFeatures[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER,
                                    CLAP_PLUGIN_FEATURE_MONO, nullptr};
} // namespace

const clap_plugin_descriptor_t kTajDescriptor = {
    CLAP_VERSION_INIT, "org.example.tajfun", "Tajfun", "crisp909", "https://github.com/crisp909/plugin-tajfun", "", "", "0.3.2",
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

bool modFieldOf(clap_id id, int& m, int& field)
{
    if (id >= kM1Mode && id < kM1Mode + 18)
    {
        m = static_cast<int>(id - kM1Mode) / 6, field = static_cast<int>(id - kM1Mode) % 6;
        return true;
    }
    if (id >= kModExt && id < kModExt + 15)
    {
        m = static_cast<int>(id - kModExt) / 5, field = 6 + static_cast<int>(id - kModExt) % 5;
        return true;
    }
    return false;
}

const char* modSourceLabel(int mode, int p) // the source's parameters as the original names them
{
    static const char* const labels[kModModes][3] = {
        {"RATE", "WAVE", "FADE"}, {"A", "D/R", "S"}, {"RATE", "LAG", "PROB"}, {"LEN", "STEP", "VAL"}};
    return labels[std::clamp(mode, 0, kModModes - 1)][std::clamp(p, 0, 2)];
}

bool Tajfun::paramText(uint32_t index, double v, char* out, uint32_t size) const
{
    const clap_id id = param(index).id;
    if (id >= kStep && id <= kLastParam)
        return false; // bipolarText
    if (id >= kFx1Type && id <= kFx3Sync)
        return fxText(id, v, out, size);
    int m, field;
    if (! modFieldOf(id, m, field))
        return false;
    const int mode = stepped(valueOf(modParam(m, kMfMode)), kModModes);
    const int sync = stepped(valueOf(modParam(m, kMfSync)), kSyncModes);
    const bool bpm = sync == kSyncBpm || sync == kSyncBpmKey;
    if (field == kMfLvlA || field == kMfLvlB || field == kMfLvlC)
    {
        const int route = field == kMfLvlA ? 0 : field == kMfLvlB ? 1 : 2;
        const int dest = stepped(valueOf(routeDest(m, route)), kModDests);
        if (dest == kDestPitch || dest == kDestCv1 || dest == kDestTune2)
            std::snprintf(out, size, std::fabs(pitchSemis(v)) >= 1 ? "%+.1f st" : "%+.2f st", pitchSemis(v));
        else
            bipolarText(v, out, size);
        return true;
    }
    if (field != kMfP1 && field != kMfP2 && field != kMfP3)
        return false;
    const int p = field == kMfP1 ? 0 : field == kMfP2 ? 1 : 2;
    switch (mode)
    {
    case Modulator::Lfo:
    case Modulator::Random:
        if (p == 0)
        {
            if (bpm)
                std::snprintf(out, size, "%s", kSyncNames[syncIndex(v)]);
            else if (freeHz(v) < 1)
                std::snprintf(out, size, "%.2f Hz", freeHz(v));
            else
                std::snprintf(out, size, "%.1f Hz", freeHz(v));
        }
        else if (mode == Modulator::Lfo && p == 1)
            std::snprintf(out, size, "%s", kLfoWaveNames[std::clamp(static_cast<int>(v * 4 + 0.5), 0, kLfoWaves - 1)]);
        else if (mode == Modulator::Lfo)
        {
            const double f = v * 2 - 1;
            if (f <= -0.98)
                std::snprintf(out, size, "One shot");
            else if (std::fabs(f) < 0.02)
                std::snprintf(out, size, "Off");
            else
                std::snprintf(out, size, "%s %.1f s", f > 0 ? "In" : "Out", std::fabs(f) * 5);
        }
        else
            percentText(v, out, size); // LAG, PROB
        return true;
    case Modulator::Env:
        if (p == 2)
            percentText(v, out, size);
        else
            secondsText(envSeconds(v), out, size);
        return true;
    default: // STEP
        if (p == 0)
            std::snprintf(out, size, "%d steps", 1 + static_cast<int>(v * 15 + 0.5));
        else if (p == 1)
            std::snprintf(out, size, "Step %d", 1 + static_cast<int>(v * 15 + 0.5));
        else
            std::snprintf(out, size, "-");
        return true;
    }
}

int Tajfun::fxControls(int slot, clap_id out[8], bool withSync) const
{
    const clap_id type = slot == 1 ? kFx2Type : kFx3Type;
    const int t = slot == 1 ? stepped(valueOf(kFx2Type), kFx2Types) : stepped(valueOf(kFx3Type), kFx3Types);
    int n = 0;
    out[n++] = type;
    for (clap_id id = type + 1; id <= type + 4; ++id)
        if (std::strcmp(fxLabel(id, t), "-") != 0) // only what this algorithm uses: the rest move left
            out[n++] = id;
    out[n++] = type + 5; // mix
    if (withSync && slot == 2 && (t == kDelay || t == kPingPong))
        out[n++] = kFx3Sync;
    for (int k = n; k < 8; ++k)
        out[k] = CLAP_INVALID_ID;
    return n;
}

void Tajfun::remotePageParams(uint32_t index, clap_id params[8]) const
{
    if (index == 8 || index == 9) // FX2, FX3: as the page on the screen
        fxControls(index == 8 ? 1 : 2, params, true);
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
        else if (! std::strcmp(l, "TUN"))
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
        s.cut = std::clamp(s.cut + modDest_[kDestHpf] / 3.0f, 0.002f, 1.0f); // HPF: about +/-3 octaves per full amount
    s.gain = std::clamp(valueOf(kFx1Gain) + modDest_[kDestFx1Gain], 0.0f, 1.0f);
    s.level = valueOf(kFx1Level);
    s.mix1 = std::clamp(valueOf(kFx1Mix) + modDest_[kDestFx1Mix], 0.0f, 1.0f);
    s.type2 = stepped(valueOf(kFx2Type), kFx2Types);
    for (int i = 0; i < 4; ++i)
    {
        const clap_id id = kFx2P1 + i;
        float v = valueOf(id);
        if (i == 0)
            v += modDest_[kDestFx2P1];
        if (i == 1)
            v += modDest_[kDestFx2P2];
        v = std::clamp(v, 0.0f, 1.0f);
        s.p2[i] = fxBipolar(id, s.type2) ? bi(v) : v;
    }
    s.mix2 = std::clamp(valueOf(kFx2Mix) + modDest_[kDestFx2Mix], 0.0f, 1.0f);
    s.type3 = stepped(valueOf(kFx3Type), kFx3Types);
    for (int i = 0; i < 4; ++i)
    {
        const clap_id id = kFx3P1 + i;
        float v = valueOf(id);
        if (i == 0)
            v += modDest_[kDestFx3P1];
        if (i == 3)
            v += modDest_[kDestFx3P4];
        v = std::clamp(v, 0.0f, 1.0f);
        s.p3[i] = fxBipolar(id, s.type3) ? bi(v) : v;
    }
    s.mix3 = std::clamp(valueOf(kFx3Mix) + modDest_[kDestFx3Mix], 0.0f, 1.0f);
    const bool sync = valueOf(kFx3Sync) >= 0.5f;
    auto time = [&](float v) {
        const double sec = sync ? kDelayBeats[delayIndex(v)] * 60.0 / std::max(20.0, tempo_) : delaySeconds(v);
        return static_cast<float>(std::min(1.0, sec)); // as on the original: at most one second
    };
    s.timeL = time(std::clamp(valueOf(kFx3P1) + modDest_[kDestFx3P1], 0.0f, 1.0f));
    s.timeR = time(valueOf(kFx3P2));
    fx_.set(s);
}

void Tajfun::updateEnvelopes()
{
    const float rate = static_cast<float>(sampleRate_);
    const double am = timeMacro(std::clamp(valueOf(kAmpTime) + ampTimeMod_, -1.0f, 1.0f));
    const double fm = timeMacro(std::clamp(valueOf(kFltTime) + fltTimeMod_, -1.0f, 1.0f));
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
    case kFx2Type:
    case kFx3Type: remotePagesChanged(); break; // the FX pages show what the new algorithm uses
    default:
        if (id >= kAmpA && id <= kFltTime)
            updateEnvelopes();
        break;
    }
    screenChanged();
}

double Tajfun::modCycleSeconds(int m) const
{
    const double rate = valueOf(modParam(m, kMfP1));
    const int sync = stepped(valueOf(modParam(m, kMfSync)), kSyncModes);
    if (sync == kSyncBpm || sync == kSyncBpmKey)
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

void Tajfun::startNote(const Note& n, bool overlap)
{
    const bool wasOn = voiceOn_;
    const bool legato = overlap && valueOf(kLegato) >= 0.5f;
    const bool glideAuto = valueOf(kGlideMode) >= 0.5f;
    sounding_ = n;
    pitchTarget_ = n.key;
    // Glide ON: from the last pitch whenever the voice still sounds; AUTO: only between overlapping notes.
    const bool glide = glideCoef_ < 1.0f && wasOn && (! glideAuto || overlap);
    if (! glide)
        pitch_ = pitchTarget_;
    if (legato)
        return; // the envelopes and modulators carry on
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
        {
            mods_[m].reset(seed * 7 + m);
            modRateMod_[m] = modLevelMod_[m] = 0;
        }
        ladder_.clear();
        prevIn_ = 0;
    }
    for (int m = 0; m < 3; ++m)
    {
        const int sync = stepped(valueOf(modParam(m, kMfSync)), kSyncModes);
        mods_[m].trigger(sync == kSyncKey || sync == kSyncBpmKey);
    }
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
    const bool overlap = held_ > 0 && voiceOn_ && ! choking_;
    if (voiceOn_ && held_ == 0)
        endNote(sounding_, n.header.time, out); // a releasing note gives its voice to the new one
    if (held_ == kStack)
    {
        endNote(stack_[0], n.header.time, out); // the oldest held note, long silent, ends
        std::memmove(stack_, stack_ + 1, sizeof(Note) * (kStack - 1));
        --held_;
    }
    stack_[held_++] = note;
    startNote(note, overlap);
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
            startNote(stack_[held_ - 1], true); // back to the previous held note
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
            for (auto& mod : mods_)
                mod.release(); // a modulator in ENV mode releases with the note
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

    // The three modulators, each with up to three routes, summed per destination. A modulator's rate and level can
    // be modulated by the others (and itself): those use the values from the tick before.
    float dest[kModDests] = {};
    const double sixteenth = 0.25 * 60.0 / std::max(20.0, tempo_);
    for (int m = 0; m < 3; ++m)
    {
        Modulator::In in;
        in.mode = stepped(valueOf(modParam(m, kMfMode)), kModModes);
        in.p1 = valueOf(modParam(m, kMfP1));
        in.p2 = valueOf(modParam(m, kMfP2));
        in.p3 = valueOf(modParam(m, kMfP3));
        in.tick = 1.0f / ctrlRate;
        const double seconds = in.mode == Modulator::Step ? sixteenth : modCycleSeconds(m); // STEP: one per 1/16
        in.cycle = static_cast<float>(std::exp2(4.0 * modRateMod_[m]) / (seconds * ctrlRate));
        float steps[kSteps];
        for (int i = 0; i < kSteps; ++i)
            steps[i] = modStep(m, i);
        in.steps = steps;
        const float v = mods_[m].run(in) * std::clamp(1.0f + modLevelMod_[m], 0.0f, 2.0f);
        for (int r = 0; r < 3; ++r)
        {
            const int d = stepped(valueOf(routeDest(m, r)), kModDests);
            if (d == kDestOff)
                continue;
            const float lvl = valueOf(routeLevel(m, r));
            const bool pitch = d == kDestPitch || d == kDestCv1 || d == kDestTune2;
            dest[d] += v * (pitch ? static_cast<float>(pitchSemis(lvl)) : lvl);
        }
    }
    for (int m = 0; m < 3; ++m)
    {
        modRateMod_[m] = dest[kDestM1Rate + m];
        modLevelMod_[m] = dest[kDestM1Level + m];
    }
    for (int d = 0; d < kModDests; ++d)
        modDest_[d] = dest[d];

    // Pitch: glide, bend, master tune, modulation (in semitones) and the oscillators' wander.
    pitch_ += (pitchTarget_ - pitch_) * glideCoef_;
    const float drift = valueOf(kDrift);
    const float d1 = drift1_.tick(ctrlRate) * drift * 0.10f;
    const float d2 = drift2_.tick(ctrlRate) * drift * 0.14f + drift * 0.05f;
    const float base = pitch_ + bend_ + valueOf(kMasterTune) / 100.0f + dest[kDestPitch];
    const float p1 = base + dest[kDestCv1] + d1;
    const float p2 = base + valueOf(kTune2) + dest[kDestTune2] + d2;
    const auto step = [rate](float key) {
        return std::min(0.45f, 440.0f * std::exp2((key - 69.0f) / 12.0f) / rate);
    };
    step1_ = step(p1);
    step2_ = step(p2);

    wavePos_ = std::clamp(valueOf(kWave) + dest[kDestWave] * (kWaveModes - 1), 0.0f, float(kWaveModes - 1));
    mix_ = std::clamp(oscMix_.value() + dest[kDestOscMix], 0.0f, 1.0f);
    fmIndex_ = std::clamp(fm_.value() + dest[kDestFm], 0.0f, 1.0f) * 3.5f;
    driveGain_ = 0.7f * (1.0f + 4.0f * std::clamp(drive_.value() + dest[kDestDrive], 0.0f, 1.0f));
    modVolume_ = std::max(0.0f, 1.0f + dest[kDestVca]);
    ffmOct_ = std::clamp(valueOf(kFfm) + dest[kDestFfm], 0.0f, 1.0f) * 3.0f; // up to +/-3 octaves

    // The envelopes' TIME, when modulated: their rates are worked out again (only when it moved).
    if (std::fabs(dest[kDestAmpTime] - ampTimeMod_) > 0.002f || std::fabs(dest[kDestFltTime] - fltTimeMod_) > 0.002f)
    {
        ampTimeMod_ = dest[kDestAmpTime];
        fltTimeMod_ = dest[kDestFltTime];
        updateEnvelopes();
    }

    // Cutoff: the knob, the filter envelope (scaled by velocity), key tracking and modulation, in octaves.
    const float velScale = 1.0f - valueOf(kFltVel) * (1.0f - velocity_);
    const float eg = egLevel_.value() + dest[kDestEgLevel];
    const float octaves = eg * 6.0f * fltEnv_.value * velScale + valueOf(kKeyTrack) * (pitch_ - 60.0f) / 12.0f +
                          dest[kDestCutoff] * 5.0f;
    baseHz_ = std::clamp(static_cast<float>(units::hz(cutoff_.value())) * std::exp2(octaves), 10.0f, 30000.0f);
    ladder_.tune(baseHz_, std::clamp(reson_.value() + dest[kDestReson], 0.0f, 1.0f), 2.0f * rate);
}

void Tajfun::render(float* left, float* right, uint32_t frames, uint32_t time, const clap_output_events_t* out)
{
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

        // WAVE fades between two neighbouring positions, both drawn from the same two oscillators. At position 0
        // (FM) oscillator 2, a sine Tune 2 above, bends oscillator 1's pitch; the bend fades out towards position 1.
        const int wa = std::min(static_cast<int>(wavePos_), kWaveModes - 1);
        const int wb = std::min(wa + 1, kWaveModes - 1);
        const float wf = wavePos_ - static_cast<float>(wa);
        const float t1 = osc1_.phase, t2 = osc2_.phase;
        const float mod = Osc::sine(t2);
        const float dt1 = step1_ * (1.0f + fmIndex_ * mod * (wa == 0 ? 1.0f - wf : 0.0f));
        auto position = [&](int w) {
            if (w == 0)
                return Osc::sine(t1) * (1.0f - mix_) + mod * mix_ * 0.7f;
            return Osc::shape(kOsc1Shape[w], t1, dt1) * (1.0f - mix_) + Osc::shape(kOsc2Shape[w], t2, step2_) * mix_;
        };
        float x = position(wa);
        if (wf > 0.001f && wb != wa)
            x += (position(wb) - x) * wf;
        osc1_.advance(dt1);
        osc2_.advance(step2_);
        x = soften_.run(x) * driveGain_;

        // VCF FFM: oscillator 2's triangle swings the cutoff, at audio rate.
        if (ffmOct_ > 0.0f)
            ladder_.setCutoff(baseHz_ * fastExp2(ffmOct_ * (1.0f - 4.0f * std::fabs(t2 - 0.5f))),
                              2.0f * static_cast<float>(sampleRate_));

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
