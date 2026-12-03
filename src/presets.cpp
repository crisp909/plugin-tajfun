// SPDX-License-Identifier: MIT
//
// Bundled presets (SPEC 8, Presets). Each lists only the values that differ from the defaults. Keys are stored by
// hosts: keep them once released, even if a preset is renamed.
#include "plugins.h"
#include "tajfun.h"

#include <cmath>
#include <cstring>
#include <new>

namespace tpl
{

namespace
{
double t(double seconds) // an envelope time, as the parameter stores it
{
    return std::cbrt((seconds - 0.001) / 9.999);
}
double sync(int division) // a synced rate (0 = 4 bars ... 6 = 1/8 ... 10 = 1/32)
{
    return division / 10.0;
}
} // namespace

const TajPreset kTajPresets[] = {
    {"deep-bass",
     "Deep Bass",
     {{kWave, 2}, {kOscMix, 0.4}, {kCutoff, 0.42}, {kReson, 0.3}, {kEgLevel, 0.5}, {kDrive, 0.35},
      {kFltD, t(0.25)}, {kFltS, 0}, {kAmpS, 1}, {kAmpR, t(0.08)}, {kFx1Type, 2}, {kFx1Gain, 0.35}, {kFx1Mix, 0.35}, {0, 0}}},
    {"acid-line",
     "Acid Line",
     {{kWave, 2}, {kOscMix, 0.0}, {kCutoff, 0.38}, {kReson, 0.78}, {kEgLevel, 0.6}, {kDrive, 0.5}, {kGlide, 0.25},
      {kFltD, t(0.18)}, {kFltS, 0}, {kFltVel, 0.8}, {kAmpS, 1}, {kAmpR, t(0.05)}, {kFx1Type, 2}, {kFx1Gain, 0.55}, {kFx1Mix, 0.5}, {kFx3Type, 0}, {kFx3P1, 0.7}, {kFx3P2, 0.5}, {kFx3P3, 0.35}, {kFx3P4, 0.35}, {kFx3Mix, 0.22}, {0, 0}}},
    {"fifth-lead",
     "Fifth Lead",
     {{kWave, 2}, {kTune2, 7}, {kCutoff, 0.6}, {kReson, 0.2}, {kEgLevel, 0.25}, {kGlide, 0.3}, {kAmpA, t(0.01)},
      {kAmpR, t(0.4)}, {modParam(0, kMfMode), 0}, {modParam(0, kMfDestA), kDestPitch}, {modParam(0, kMfLvlA), 0.05},
      {modParam(0, kMfSync), kSyncFree}, {modParam(0, kMfP1), 0.75}, {modParam(0, kMfP3), 0.75},
      {kFx2Type, 0}, {kFx2Mix, 0.4}, {kFx3Type, 2}, {kFx3P1, 0.1}, {kFx3P4, 0.45}, {kFx3Mix, 0.3}, {0, 0}}},
    {"fm-bell",
     "FM Bell",
     {{kWave, 0}, {kTune2, 19}, {kFmAmount, 0.5}, {kOscMix, 0.1}, {kCutoff, 0.82}, {kReson, 0.1}, {kEgLevel, 0.1},
      {kAmpD, t(1.4)}, {kAmpS, 0}, {kAmpR, t(1.2)}, {modParam(1, kMfMode), 1}, {modParam(1, kMfDestA), kDestFm},
      {modParam(1, kMfLvlA), 0.4}, {modParam(1, kMfP1), 0.08}, {modParam(1, kMfP2), 0.39}, {modParam(1, kMfP3), 0}, {kFx2Type, 1}, {kFx2Mix, 0.35}, {kFx3Type, 3}, {kFx3P2, 0.7}, {kFx3P4, 0.5}, {kFx3Mix, 0.35}, {0, 0}}},
    {"wobble",
     "Wobble",
     {{kWave, 5}, {kCutoff, 0.45}, {kReson, 0.55}, {kEgLevel, 0.1}, {kDrive, 0.45}, {kAmpS, 1},
      {modParam(0, kMfMode), 0}, {modParam(0, kMfDestA), kDestCutoff}, {modParam(0, kMfLvlA), 0.45},
      {modParam(0, kMfSync), kSyncBpmKey}, {modParam(0, kMfP1), sync(6)}, {modParam(0, kMfP2), 0},
      {kFx1Type, 0}, {kFx1Gain, 0.25}, {kFx1Mix, 0.3}, {kFx3Type, 1}, {kFx3P1, 0.5}, {kFx3P4, 0.3}, {kFx3Mix, 0.18}, {0, 0}}},
    {"step-riff",
     "Step Riff",
     {{kWave, 4}, {kTune2, 12}, {kCutoff, 0.52}, {kReson, 0.45}, {kEgLevel, 0.4}, {kFltD, t(0.15)}, {kFltS, 0.1},
      {kAmpS, 1}, {modParam(2, kMfMode), 3}, {modParam(2, kMfDestA), kDestPitch}, {modParam(2, kMfLvlA), 0.635},
      {modParam(2, kMfP1), 7.0 / 15}, {stepParam(2, 2), 1.0}, {stepParam(2, 4), 7.0 / 12}, {stepParam(2, 6), 10.0 / 12},
      {stepParam(2, 7), 1.0}, {kFx2Type, 3}, {kFx2P1, 0.62}, {kFx2P3, 0.5}, {kFx2Mix, 0.45}, {kFx3Type, 1}, {kFx3P1, 0.7}, {kFx3P4, 0.4}, {kFx3Mix, 0.25}, {0, 0}}},
    {"cloud-pad",
     "Cloud Pad",
     {{kWave, 1}, {kTune2, 12}, {kOscMix, 0.35}, {kCutoff, 0.62}, {kReson, 0.15}, {kEgLevel, 0.1},
      {kAmpA, t(0.6)}, {kAmpS, 1}, {kAmpR, t(1.5)}, {modParam(0, kMfMode), 0}, {modParam(0, kMfDestA), kDestCutoff},
      {modParam(0, kMfLvlA), 0.1}, {modParam(0, kMfSync), kSyncFree}, {modParam(0, kMfP1), 0.3}, {kFx2Type, 4}, {kFx2P1, 1.0}, {kFx2P2, 0.5}, {kFx2P3, 0.3}, {kFx2P4, 0.3}, {kFx2Mix, 0.25},
      {kFx3Type, 4}, {kFx3P1, 0.25}, {kFx3P2, 0.75}, {kFx3P3, 0.83}, {kFx3P4, 0.55}, {kFx3Mix, 0.6}, {0, 0}}},
};
const uint32_t kTajPresetCount = sizeof kTajPresets / sizeof kTajPresets[0];

namespace
{
const clap_preset_discovery_provider_descriptor_t kProvider = {CLAP_VERSION_INIT, "org.example.tajfun-presets",
                                                               "Tajfun presets", "Example"};

struct Provider
{
    clap_preset_discovery_provider_t clap;
    const clap_preset_discovery_indexer_t* indexer;
};

bool providerInit(const clap_preset_discovery_provider_t* p)
{
    const auto* indexer = static_cast<Provider*>(p->provider_data)->indexer;
    const clap_preset_discovery_location_t location = {CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT, "Tajfun",
                                                       CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr};
    return indexer->declare_location(indexer, &location);
}

void providerDestroy(const clap_preset_discovery_provider_t* p)
{
    delete static_cast<Provider*>(p->provider_data);
}

bool providerMetadata(const clap_preset_discovery_provider_t*, uint32_t kind, const char* location,
                      const clap_preset_discovery_metadata_receiver_t* receiver)
{
    if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN || location)
        return false;
    const clap_universal_plugin_id_t id = {"clap", kTajDescriptor.id};
    for (uint32_t i = 0; i < kTajPresetCount; ++i)
    {
        if (! receiver->begin_preset(receiver, kTajPresets[i].name, kTajPresets[i].key))
            break;
        receiver->add_plugin_id(receiver, &id);
        receiver->set_flags(receiver, CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT);
    }
    return true;
}

const void* providerExtension(const clap_preset_discovery_provider_t*, const char*)
{
    return nullptr;
}

uint32_t factoryCount(const clap_preset_discovery_factory_t*)
{
    return 1;
}

const clap_preset_discovery_provider_descriptor_t* factoryDescriptor(const clap_preset_discovery_factory_t*,
                                                                     uint32_t index)
{
    return index == 0 ? &kProvider : nullptr;
}

const clap_preset_discovery_provider_t* factoryCreate(const clap_preset_discovery_factory_t*,
                                                      const clap_preset_discovery_indexer_t* indexer, const char* id)
{
    if (! indexer || std::strcmp(id, kProvider.id) != 0)
        return nullptr;
    auto* p = new (std::nothrow) Provider{};
    if (! p)
        return nullptr;
    p->indexer = indexer;
    p->clap = {&kProvider, p, providerInit, providerDestroy, providerMetadata, providerExtension};
    return &p->clap;
}
} // namespace

const clap_preset_discovery_factory_t kPresetDiscoveryFactory = {factoryCount, factoryDescriptor, factoryCreate};

} // namespace tpl
