#include "CoreInstruments.h"
#include "SliceScramblerProcessor.h"
#include "BeatToMidiProcessor.h"
#include "MachineDrumProcessor.h"
#include "MetastasynthProcessor.h"
#include "NeverSamplerProcessor.h"

namespace studio
{
const std::vector<CoreInstrumentInfo>& getCoreInstrumentCatalog()
{
    static const std::vector<CoreInstrumentInfo> catalog {
        {
            "core.slicescrambler",
            "SliceScrambler",
            "Sampler",
            "Sample slicer, scrambler, per-slice FX and tempo-synced arpeggiator",
            0x464B5301
        },
        {
            "core.beattomidi",
            "Beat to MIDI",
            "MIDI & Drums",
            "Drum loop onset analyzer, tempo detector and MIDI exporter",
            0x464B5302
        },
        {
            "core.mechdrum",
            "MechDRUM",
            "MIDI & Drums",
            "6-voice Machinedrum-inspired percussion synthesizer with 12-bit crush and drive",
            0x464B5303
        },
        {
            "core.metastasynth",
            "Metastasynth",
            "Synths",
            "12-voice polyphonic dual-oscillator synth with TPT filter, LFO, Chorus, and Reverb",
            0x464B5304
        },
        {
            "core.neversampler",
            "NeverSampler",
            "Sampler",
            "16-pad MPC-style sampler with per-pad ADSR, resonant filter, and 3-band EQ",
            0x464B5305
        }
    };
    return catalog;
}

const std::vector<const char*>& getCoreInstrumentCategories()
{
    static const std::vector<const char*> cats {
        "Sampler",
        "MIDI & Drums",
        "Synths"
    };
    return cats;
}

const CoreInstrumentInfo* findCoreInstrument(const juce::String& nameOrId)
{
    const auto& catalog = getCoreInstrumentCatalog();
    for (const auto& info : catalog)
    {
        if (nameOrId.equalsIgnoreCase(info.id) || nameOrId.equalsIgnoreCase(info.name))
            return &info;
    }
    return nullptr;
}

bool isCoreInstrumentDescription(const juce::PluginDescription& desc)
{
    return desc.pluginFormatName == coreInstrumentFormatName;
}

juce::PluginDescription makeCoreInstrumentDescription(const CoreInstrumentInfo& info)
{
    juce::PluginDescription desc;
    desc.name = info.name;
    desc.descriptiveName = info.summary;
    desc.pluginFormatName = coreInstrumentFormatName;
    desc.category = info.category;
    desc.manufacturerName = coreInstrumentManufacturer;
    desc.version = "1.0.0";
    desc.fileOrIdentifier = info.id;
    desc.uniqueId = info.uniqueId;
    desc.deprecatedUid = info.uniqueId;
    desc.isInstrument = true;
    desc.numInputChannels = 0;
    desc.numOutputChannels = 2;
    return desc;
}

std::unique_ptr<juce::AudioPluginInstance> createCoreInstrumentInstance(const juce::String& nameOrId)
{
    const auto* info = findCoreInstrument(nameOrId);
    if (info == nullptr)
        return nullptr;

    if (juce::String(info->id) == "core.slicescrambler")
        return std::make_unique<slicescr::SliceScramblerAudioProcessor>();
    if (juce::String(info->id) == "core.beattomidi")
        return std::make_unique<beattomidi::BeatToMidiProcessor>();
    if (juce::String(info->id) == "core.mechdrum" || juce::String(info->id) == "core.machinedrum")
        return std::make_unique<machinedrum::MachineDrumProcessor>();
    if (juce::String(info->id) == "core.metastasynth")
        return std::make_unique<metastasynth::MetastasynthProcessor>();
    if (juce::String(info->id) == "core.neversampler")
        return std::make_unique<neversampler::NeverSamplerProcessor>();

    return nullptr;
}
} // namespace studio
