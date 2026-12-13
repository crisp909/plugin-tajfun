// SPDX-License-Identifier: MIT
//
// Tajfun: a monophonic two-oscillator synthesizer with a 24 dB low-pass ladder filter, two envelopes with "time"
// macros and three modulators, after the layout and voice of a classic desktop analog mono synth. Its own page on
// the SP-16 screen is laid out like a hardware panel.
#pragma once

#include "canvas.h"
#include "plugin_base.h"
#include "tajfun_dsp.h"
#include "tajfun_fx.h"

#include <sixteen/screen-v1.h>
#include <vector>

namespace tpl
{

// Parameter ids. Never renumber: projects and presets store them. The order is also the order a host without
// clap.remote-controls pages through six at a time, so each run of six is one encoder page.
enum TajParam : clap_id
{
    // SOUND
    kWave = 1,
    kTune2,
    kCutoff,
    kReson,
    kEgLevel,
    kVolume,
    // VOICE
    kOscMix,
    kFmAmount,
    kDrift,
    kGlide,
    kKeyTrack,
    kDrive,
    // AMP EG
    kAmpA,
    kAmpD,
    kAmpS,
    kAmpR,
    kAmpVel,
    kAmpTime,
    // FILTER EG
    kFltA,
    kFltD,
    kFltS,
    kFltR,
    kFltVel,
    kFltTime,
    // MOD 1..3, six each, in this order
    kM1Mode,
    kM1Rate,
    kM1Amount,
    kM1Shape,
    kM1Dest,
    kM1Sync,
    kM2Mode,
    kM3Mode = kM2Mode + 6,
    // FX1: high-pass and distortion
    kFx1Type = kM3Mode + 6,
    kFx1Cut,
    kFx1Gain,
    kFx1Level,
    kFx1Mix,
    // FX2: modulation and pitch; P1..P4 mean what the algorithm says (fxLabel)
    kFx2Type,
    kFx2P1,
    kFx2P2,
    kFx2P3,
    kFx2P4,
    kFx2Mix,
    // FX3: delays and reverbs
    kFx3Type,
    kFx3P1,
    kFx3P2,
    kFx3P3,
    kFx3P4,
    kFx3Mix,
    kFx3Sync,
    // Added in 0.3: the voice's set-up (as on the original's SET page) ...
    kFfm,        // VCO 2's triangle on the filter's cutoff
    kMasterTune, // -100 .. +100 cents
    kLegato,     // on: a note over a held one does not restart the envelopes
    kGlideMode,  // ON: always; AUTO: only between overlapping notes
    // ... each modulator's third source parameter and routes B and C (five each, see modParam) ...
    kModExt,
    // ... and each modulator's 16 step values (STEP mode), hidden from hosts' lists
    kStep = kModExt + 15,
    kLastParam = kStep + 47
};
constexpr uint32_t kTajParamCount = kLastParam;
constexpr uint32_t kModFields = 11; // see ModField
constexpr int kSteps = 16;
inline uint32_t tajIndex(clap_id id)
{
    return id - 1;
}
// A modulator's fields. The first six keep the ids they had before 0.3 (the old rate, amount, shape and destination
// became P1, route A's level, P2 and route A's destination); the rest are in the kModExt block.
enum ModField
{
    kMfMode,  // LFO, ENV, RND, STEP
    kMfP1,    // LFO / RND: rate; ENV: attack; STEP: length
    kMfLvlA,  // route A: amount (-1 .. 1)
    kMfP2,    // LFO: wave; ENV: decay / release; RND: lag; STEP: the step being edited
    kMfDestA, // route A: destination
    kMfSync,  // FREE, KEY, BPM, BPM KEY
    kMfP3,    // LFO: fade; ENV: sustain; RND: probability; STEP: unused (VAL edits the step itself)
    kMfDestB,
    kMfLvlB,
    kMfDestC,
    kMfLvlC
};
inline clap_id modParam(int mod, int field)
{
    return field < 6 ? kM1Mode + mod * 6 + field : kModExt + mod * 5 + (field - 6);
}
inline clap_id routeDest(int mod, int route)
{
    return modParam(mod, route == 0 ? kMfDestA : route == 1 ? kMfDestB : kMfDestC);
}
inline clap_id routeLevel(int mod, int route)
{
    return modParam(mod, route == 0 ? kMfLvlA : route == 1 ? kMfLvlB : kMfLvlC);
}
inline clap_id stepParam(int mod, int step)
{
    return kStep + mod * kSteps + step;
}

constexpr int kWaveModes = 7;
extern const char* const kWaveNames[kWaveModes];
constexpr int kModModes = 4;
extern const char* const kModModeNames[kModModes];
// Destinations: the first twelve keep their old numbers; kDestOff is "none".
enum ModDest
{
    kDestPitch, kDestCutoff, kDestReson, kDestFm, kDestTune2, kDestOscMix, kDestVca, kDestDrive, kDestFx1Mix,
    kDestFx2Mix, kDestFx3Mix, kDestHpf, kDestCv1, kDestWave, kDestFfm, kDestEgLevel, kDestFltTime, kDestAmpTime,
    kDestM1Rate, kDestM2Rate, kDestM3Rate, kDestM1Level, kDestM2Level, kDestM3Level, kDestFx1Gain, kDestFx2P1,
    kDestFx2P2, kDestFx3P1, kDestFx3P4, kDestOff
};
constexpr int kModDests = kDestOff + 1;
enum LfoWave
{
    kLfoTri, kLfoSquare, kLfoPulse, kLfoTrapez, kLfoChaos, kLfoWaves
};
extern const char* const kLfoWaveNames[kLfoWaves];
enum SyncMode
{
    kSyncFree, kSyncKey, kSyncBpm, kSyncBpmKey, kSyncModes
};
extern const char* const kSyncModeNames[kSyncModes];
extern const char* const kModDestNames[kModDests];
constexpr int kSyncDivisions = 11;
extern const char* const kSyncNames[kSyncDivisions];
extern const char* const kFx1Names[kFx1Types];
extern const char* const kFx2Names[kFx2Types];
extern const char* const kFx3Names[kFx3Types];
// What an FX parameter is called for the slot's current algorithm ("-" when unused), and whether it is bipolar
// (its middle is zero).
const char* fxLabel(clap_id id, int type);
const char* modSourceLabel(int mode, int p); // a modulator source's parameter p (0..2) as the original names it
bool fxBipolar(clap_id id, int type);

struct TajPreset
{
    const char* key;
    const char* name;
    struct Value
    {
        clap_id id;
        double v;
    } values[kTajParamCount]; // only the ones that differ from the defaults; ends with id 0
};
extern const TajPreset kTajPresets[];
extern const uint32_t kTajPresetCount;

class Tajfun;

// The page. Every call on the main thread.
class TajScreen
{
  public:
    explicit TajScreen(Tajfun& synth) : synth_(synth) {}
    void open(int width, int height);
    void close() { endDrag(); }
    uint32_t paint(Canvas& c, bool full, sixteen_screen_rect_t* dirty, uint32_t maxDirty);
    bool touch(int32_t phase, int32_t x, int32_t y);
    bool selectorTurn(int32_t delta);
    bool selectorPush();
    bool knobs(uint32_t ids[6], char* tab, uint32_t tabSize) const; // version 1 hosts: the encoders' six ids

    static const sixteen_plugin_screen_t kVersion2;
    static const sixteen_plugin_screen_v1_t kVersion1;

    enum Page
    {
        kPgEnv,
        kPgVoice,
        kPgMod1,
        kPgMod2,
        kPgMod3,
        kPgFx,
        kPages
    };
    // The page's elements; each is repainted on its own when what it shows changes.
    // The two halves of the page. The selected one decides what the encoders and the big knob do: left, the Sound
    // page and WAVE; right, the page of the tab and switching tabs.
    enum Section
    {
        kLeft,
        kRight
    };
    enum Element
    {
        kEgLvlKnob,
        kResonKnob,
        kCutoffKnob,
        kWaveSel,
        kTuneKnob,
        kVolumeKnob,
        kAmpTKnob,
        kFiltTKnob,
        kEgToggle,
        kDisplay,
        kTabs,
        kSliders,
        kWaveLabel,
        kLeftMark,
        kRightMark,
        kElements
    };

  private:
    struct Slider
    {
        clap_id id;
        const char* label;
    };
    int sliders(Slider* out) const; // the sliders of the current page
    uint64_t signature(Element e) const;
    void draw(Canvas& c, Element e);
    void drawKnob(Canvas& c, Element e, clap_id id, bool bipolar);
    void renderBackground(); // everything printed on the panel, and the knobs' bodies, into bg_
    int sliderX(int i, int count) const;
    void beginDrag(clap_id id, int32_t x, int32_t y, bool absolute);
    void dragTo(int32_t x, int32_t y);
    void endDrag();
    void focus(clap_id id);
    double normal(clap_id id) const;                  // the value as 0..1 of its range
    void setNormal(clap_id id, double n, PluginBase::Gesture g);
    double waveAt(int32_t x, int32_t y, bool* onIcon) const; // WAVE (0..6) under a point, or -1
    int selectedStep(int m) const;                           // STEP mode: the step VAL edits
    Rect sliderTrack(int i, int count) const;
    int wcy() const; // the WAVE selector's centre y on this canvas
    uint32_t remotePageIndex() const; // the remote-controls page for the selected section and tab
    void select(Section s);
    void showPage(Page p);

    Tajfun& synth_;
    int width_ = 0, height_ = 0;
    Rect rect_[kElements];
    uint64_t shown_[kElements] = {};
    bool valid_ = false;
    int dy_[kElements] = {}; // how far each element moves down on a canvas taller than 285
    std::vector<uint32_t> bg_; // the panel without anything that moves: elements repaint over a copy of it
    Rect waveTouch_;           // where a touch works the WAVE selector (its icons included)
    int sTop_ = 191, sBot_ = 268, sLabelY_ = 288; // the sliders' travel (top and bottom y) and labels
    int logoY_ = 21;
    Page page_ = kPgEnv;
    Section section_ = kLeft;
    bool editAmp_ = true;
    int route_[3] = {0, 0, 0}; // per modulator: the route (A, B, C) DEST and LVL edit
    int fxSlot_ = 0;            // the FX tab edits FX1, FX2 or FX3       // the ENV page's sliders edit the amp (true) or the filter (false) envelope
    clap_id focus_ = 0;         // the parameter the display shows; 0: the page's title
    double lastValues_[kTajParamCount] = {};
    bool haveLast_ = false;
    // A drag in progress.
    clap_id dragId_ = 0;
    bool dragAbsolute_ = false, dragWave_ = false;
    int32_t dragY0_ = 0;
    double dragStart_ = 0;
};

class Tajfun final : public PluginBase
{
  public:
    explicit Tajfun(const clap_host_t* host);
    TajScreen& screen() { return screen_; }
    bool loadPreset(const char* key);
    bool gate() const { return gate_.load(std::memory_order_relaxed); }
    float valueOf(TajParam id) const { return static_cast<float>(value(tajIndex(id))); }
    float valueOf(clap_id id) const { return static_cast<float>(value(tajIndex(id))); }
    bool paramText(uint32_t index, double value, char* out, uint32_t size) const override;
    void remotePageParams(uint32_t index, clap_id params[8]) const override;
    // FX2 / FX3 (slot 1 / 2): the type, the parameters the chosen algorithm uses, the mix; withSync adds FX3's sync
    // for the delays. Returns how many.
    int fxControls(int slot, clap_id out[8], bool withSync) const;

  protected:
    bool onActivate(double sampleRate) override;
    void onReset() override;
    clap_process_status onProcess(const clap_process_t* p) override;
    const void* onExtension(const char* id) override;
    void onParamChanged(uint32_t index, double value) override;

  private:
    struct Note
    {
        int16_t port, channel, key;
        int32_t noteId;
        float velocity;
    };
    void handle(const clap_event_header_t* e, const clap_output_events_t* out);
    void noteOn(const clap_event_note_t& n, const clap_output_events_t* out);
    void noteOff(const clap_event_note_t& n, bool choke, const clap_output_events_t* out);
    void endNote(const Note& n, uint32_t time, const clap_output_events_t* out);
    void startNote(const Note& n, bool overlap); // overlap: another note is held (legato, glide AUTO)
    void render(float* left, float* right, uint32_t frames, uint32_t time, const clap_output_events_t* out);
    void control();       // control-rate update: modulators, pitch, cutoff
    void updateEnvelopes();
    float modStep(int m, int i) const { return valueOf(stepParam(m, i)); }
    void updateStatic();
    double modCycleSeconds(int m) const;
    void updateFx();
    bool fxText(clap_id id, double value, char* out, uint32_t size) const;

    // Held notes, oldest first; the last one plays (last-note priority).
    static constexpr int kStack = 16;
    Note stack_[kStack];
    int held_ = 0;
    Note sounding_{};      // the note the voice plays or releases
    bool voiceOn_ = false; // the voice sounds (held, releasing or choking)
    bool choking_ = false;
    uint32_t noteCount_ = 0;

    // Voice.
    Osc osc1_, osc2_;
    Drift drift1_, drift2_;
    Ladder ladder_;
    OnePole soften_;
    AdsrEnv ampEnv_, fltEnv_;
    Modulator mods_[3];
    float pitch_ = 60, pitchTarget_ = 60, glideCoef_ = 1; // in semitones (MIDI key)
    float bend_ = 0;
    float velocity_ = 1;
    float step1_ = 0, step2_ = 0, fmIndex_ = 0, mix_ = 0.5f, driveGain_ = 1, modVolume_ = 1;
    float chokeGain_ = 1, chokeStep_ = 0;
    uint32_t untilControl_ = 0;
    float prevIn_ = 0;
    Ramp cutoff_, reson_, volume_, egLevel_, oscMix_, fm_, drive_;
    double tempo_ = 120;
    FxChain fx_;
    float modDest_[kModDests] = {};
    float modRateMod_[3] = {}, modLevelMod_[3] = {}; // the modulators' rates and levels, as modulated last tick
    float wavePos_ = 2;                               // WAVE with its modulation, 0 .. 6
    float ffmOct_ = 0, baseHz_ = 1000;                // VCF FFM depth (octaves) and the cutoff it swings around
    float ampTimeMod_ = 0, fltTimeMod_ = 0;           // TIME modulation the envelopes were last set with
    uint32_t untilFx_ = 0;
    std::atomic<bool> gate_{false};
    TajScreen screen_{*this};
};

} // namespace tpl
