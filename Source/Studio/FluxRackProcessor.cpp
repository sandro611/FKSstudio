#include "FluxRackProcessor.h"
#include "FluxRackEditor.h"
#include "../CoreEffects.h"
#include <algorithm>
#include <cmath>

namespace studio::fluxrack
{
namespace
{
constexpr int effectCount = 8;
const juce::StringArray ids { "grainOn", "phaserOn", "runciterOn", "delayOn", "reverbOn", "flangerOn", "modOn", "echoOn" };
const juce::StringArray names { "Grain Pitch", "Phaser", "Runciter", "Delay", "Reverb", "Flanger", "Modulation", "Echo" };
struct LocalSpec { const char* id; const char* name; float lo; float hi; float initial; };
const LocalSpec localSpecs[effectCount][2] = {
    { { "grainPitch", "Pitch", -12.0f, 12.0f, 0.0f }, { "grainSize", "Size ms", 30.0f, 250.0f, 90.0f } },
    { { "phaserRate", "Rate Hz", 0.05f, 8.0f, 1.0f }, { "phaserDepth", "Depth", 0.0f, 1.0f, 0.7f } },
    { { "drive", "Drive", 1.0f, 15.0f, 7.3f }, { "ringAmount", "Ring", 0.0f, 1.0f, 0.35f } },
    { { "delayTime", "Time ms", 30.0f, 1200.0f, 360.0f }, { "delayFeedback", "Feedback", 0.0f, 0.92f, 0.38f } },
    { { "reverbDecay", "Decay", 0.0f, 0.95f, 0.72f }, { "reverbDamp", "Damping", 0.0f, 1.0f, 0.5f } },
    { { "flangerRate", "Rate Hz", 0.05f, 8.0f, 0.7f }, { "flangerDepth", "Depth", 0.0f, 1.0f, 0.55f } },
    { { "modRate", "Rate Hz", 0.05f, 8.0f, 1.0f }, { "modDepth", "Depth", 0.0f, 1.0f, 0.55f } },
    { { "echoTime", "Time ms", 30.0f, 1200.0f, 450.0f }, { "echoFeedback", "Feedback", 0.0f, 0.92f, 0.45f } }
};
} // namespace

FluxRackAudioProcessor::FluxRackAudioProcessor()
    : AudioPluginInstance(BusesProperties()
                              .withInput("Input", juce::AudioChannelSet::stereo(), true)
                              .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", createParameterLayout())
{
}

void FluxRackAudioProcessor::fillInPluginDescription(juce::PluginDescription& desc) const
{
    if (const auto* info = studio::findCoreEffect("core_fluxrack"))
    {
        desc = studio::makeCoreEffectDescription(*info);
        return;
    }

    desc.name = "FluxRack";
    desc.descriptiveName = "8-module serial multi-FX (grain, phaser, drive/ring, delay, reverb, flange, mod, echo).";
    desc.pluginFormatName = studio::coreEffectFormatName;
    desc.category = "Multi-Effects";
    desc.manufacturerName = studio::coreEffectManufacturer;
    desc.version = "1.0.0";
    desc.fileOrIdentifier = "core_fluxrack";
    desc.uniqueId = 0x464B0505;
    desc.deprecatedUid = 0x464B0505;
    desc.isInstrument = false;
    desc.numInputChannels = 2;
    desc.numOutputChannels = 2;
}

FluxRackAudioProcessor::APVTS::ParameterLayout FluxRackAudioProcessor::createParameterLayout()
{
    APVTS::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterFloat>("masterMix", "Master Mix", juce::NormalisableRange<float>(0.0f, 1.0f), 1.0f));
    for (int i = 0; i < effectCount; ++i)
    {
        layout.add(std::make_unique<juce::AudioParameterBool>(ids[i], names[i] + " On", i == 0 || i == 3 || i == 7));
        layout.add(std::make_unique<juce::AudioParameterFloat>("wet" + juce::String(i), names[i] + " Mix", juce::NormalisableRange<float>(0.0f, 1.0f), 0.35f));
        for (int j = 0; j < 2; ++j)
        {
            const auto& spec = localSpecs[i][j];
            layout.add(std::make_unique<juce::AudioParameterFloat>(spec.id, names[i] + " " + spec.name,
                juce::NormalisableRange<float>(spec.lo, spec.hi), spec.initial));
        }
    }
    layout.add(std::make_unique<juce::AudioParameterBool>("delaySync", "Delay Sync", false));
    layout.add(std::make_unique<juce::AudioParameterChoice>("delayDivision", "Delay Division", juce::StringArray { "1/4", "1/8", "1/16", "2/4" }, 0));
    layout.add(std::make_unique<juce::AudioParameterBool>("echoSync", "Echo Sync", false));
    layout.add(std::make_unique<juce::AudioParameterChoice>("echoDivision", "Echo Division", juce::StringArray { "1/4", "1/8", "1/16", "2/4" }, 0));
    layout.add(std::make_unique<juce::AudioParameterFloat>("pitch", "Global Pitch Offset", juce::NormalisableRange<float>(-12.0f, 12.0f, 0.01f), 7.0f));
    layout.add(std::make_unique<juce::AudioParameterFloat>("grain", "Global Grain Scale", juce::NormalisableRange<float>(30.0f, 250.0f, 1.0f), 90.0f));
    layout.add(std::make_unique<juce::AudioParameterFloat>("rate", "Global Mod Rate", juce::NormalisableRange<float>(0.05f, 8.0f, 0.01f), 0.3f));
    layout.add(std::make_unique<juce::AudioParameterFloat>("depth", "Global Mod Depth", juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f));
    layout.add(std::make_unique<juce::AudioParameterFloat>("time", "Global Time Scale", juce::NormalisableRange<float>(30.0f, 1200.0f, 1.0f), 360.0f));
    layout.add(std::make_unique<juce::AudioParameterFloat>("feedback", "Global Feedback Scale", juce::NormalisableRange<float>(0.0f, 0.92f), 0.38f));
    layout.add(std::make_unique<juce::AudioParameterFloat>("tone", "Global Tone", juce::NormalisableRange<float>(0.0f, 1.0f), 0.55f));
    return layout;
}

bool FluxRackAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    return (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo())
        && in == layouts.getMainOutputChannelSet();
}

void FluxRackAudioProcessor::prepareToPlay(double sampleRate, int)
{
    sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    const auto size = static_cast<size_t>(std::max(4096.0, sr * 6.5));
    for (auto& effect : rings)
        for (auto& channel : effect)
            channel.assign(size, 0.0f);
    write.fill(0);
    for (auto& ch : phaserState)
        ch.fill(0.0f);
    reverbFilter.fill(0.0f);
}

float FluxRackAudioProcessor::read(const std::vector<float>& ring, float delaySamples) const noexcept
{
    if (ring.empty())
        return 0.0f;
    const float size = static_cast<float>(ring.size());
    float pos = static_cast<float>(write[0]) - juce::jlimit(1.0f, size - 2.0f, delaySamples);
    while (pos < 0.0f)
        pos += size;
    const int a = static_cast<int>(pos) % static_cast<int>(ring.size());
    const int b = (a + 1) % static_cast<int>(ring.size());
    const float frac = pos - std::floor(pos);
    return ring[static_cast<size_t>(a)] * (1.0f - frac) + ring[static_cast<size_t>(b)] * frac;
}

void FluxRackAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (rings[0][0].empty())
        return;

    const int channels = std::min(2, buffer.getNumChannels());
    const int n = buffer.getNumSamples();
    auto val = [this](const char* id) { return parameters.getRawParameterValue(id)->load(); };
    const float master = val("masterMix");
    const float pitchOffset = val("pitch");
    const float grainScale = val("grain") / 90.0f;
    const float globalRate = val("rate");
    const float globalDepth = val("depth");
    const float timeScale = val("time") / 360.0f;
    const float feedbackScale = val("feedback") / 0.38f;
    const float tone = val("tone");

    std::array<float, effectCount> wet{};
    std::array<bool, effectCount> enabled{};
    std::array<std::array<float, 2>, effectCount> local{};
    for (int i = 0; i < effectCount; ++i)
    {
        wet[static_cast<size_t>(i)] = val(("wet" + juce::String(i)).toRawUTF8());
        enabled[static_cast<size_t>(i)] = val(ids[i].toRawUTF8()) > 0.5f;
        for (int j = 0; j < 2; ++j)
            local[static_cast<size_t>(i)][static_cast<size_t>(j)] = val(localSpecs[i][j].id);
    }

    const float grainLen = std::max(64.0f, local[0][1] * grainScale * static_cast<float>(sr) / 1000.0f);
    const float pitchRatio = std::pow(2.0f, (pitchOffset + local[0][0]) / 12.0f);

    double hostBpm = 120.0;
    if (auto* playHead = getPlayHead())
    {
        if (const auto position = playHead->getPosition())
        {
            if (const auto bpm = position->getBpm())
                hostBpm = juce::jlimit(20.0, 400.0, *bpm);
        }
    }

    const std::array<float, 4> beatFractions { 1.0f, 0.5f, 0.25f, 2.0f };
    const int delayDivision = juce::jlimit(0, 3, static_cast<int>(std::round(val("delayDivision"))));
    const int echoDivision = juce::jlimit(0, 3, static_cast<int>(std::round(val("echoDivision"))));
    const float dlySamps = val("delaySync") > 0.5f
        ? static_cast<float>(60.0 * sr / hostBpm) * beatFractions[static_cast<size_t>(delayDivision)]
        : local[3][0] * timeScale * static_cast<float>(sr) / 1000.0f;
    const float echoSamps = val("echoSync") > 0.5f
        ? static_cast<float>(60.0 * sr / hostBpm) * beatFractions[static_cast<size_t>(echoDivision)]
        : local[7][0] * timeScale * static_cast<float>(sr) / 1000.0f;

    for (int s = 0; s < n; ++s)
    {
        const int w = write[0];
        const float phaserPhase = static_cast<float>(w) * local[1][0] * globalRate / static_cast<float>(sr) * juce::MathConstants<float>::twoPi;
        const float flangePhase = static_cast<float>(w) * local[5][0] * globalRate / static_cast<float>(sr) * juce::MathConstants<float>::twoPi;
        const float modPhase = static_cast<float>(w) * local[6][0] * globalRate / static_cast<float>(sr) * juce::MathConstants<float>::twoPi;
        const std::array<float, 2> echoTap { read(rings[7][0], echoSamps), read(rings[7][1], echoSamps) };

        for (int ch = 0; ch < channels; ++ch)
        {
            const float x = buffer.getSample(ch, s);
            float y = x;
            auto blend = [](float dry, float fx, float mix) { return dry + (fx - dry) * mix; };

            auto& grain = rings[0][static_cast<size_t>(ch)];
            grain[static_cast<size_t>(w)] = y;
            if (enabled[0])
            {
                const float p = std::fmod(static_cast<float>(w), grainLen) / grainLen;
                const float p2 = std::fmod(p + 0.5f, 1.0f);
                const float d1 = std::max(2.0f, grainLen * (1.0f - p));
                const float d2 = std::max(2.0f, grainLen * (1.0f - p2));
                const float g1 = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * p);
                const float g2 = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * p2);
                const float shifted = (read(grain, d1 * pitchRatio) * g1 + read(grain, d2 * pitchRatio) * g2) / std::max(0.25f, g1 + g2);
                y = blend(y, shifted, wet[0]);
            }
            if (enabled[1])
            {
                float z = y;
                const float a = 0.15f + 0.72f * (0.5f + 0.5f * std::sin(phaserPhase));
                for (auto& state : phaserState[static_cast<size_t>(ch)])
                {
                    const float out = -a * z + state;
                    state = z + a * out;
                    z = out;
                }
                y = blend(y, z, wet[1]);
            }
            if (enabled[2])
            {
                const float drive = local[2][0] * (0.5f + tone);
                const float ringAmount = local[2][1];
                const float driven = std::tanh(y * drive) / std::max(0.5f, std::tanh(drive));
                const float ringMod = y * ((1.0f - ringAmount) + ringAmount * std::sin(phaserPhase * 0.73f + ch * 0.4f));
                y = blend(y, blend(driven, ringMod, ringAmount), wet[2]);
            }
            if (enabled[3])
            {
                auto& d = rings[3][static_cast<size_t>(ch)];
                const float tap = read(d, dlySamps);
                d[static_cast<size_t>(w)] = y + tap * juce::jlimit(0.0f, 0.95f, local[3][1] * feedbackScale);
                y = blend(y, tap, wet[3]);
            }
            if (enabled[4])
            {
                auto& r = rings[4][static_cast<size_t>(ch)];
                const float a = read(r, static_cast<float>(sr) * 0.0297f);
                const float b = read(r, static_cast<float>(sr) * 0.0371f);
                const float c = read(r, static_cast<float>(sr) * 0.0411f);
                const float d = read(r, static_cast<float>(sr) * 0.0533f);
                const float raw = (a + b + c + d) * 0.25f;
                const float damp = juce::jlimit(0.0f, 1.0f, local[4][1] * (0.5f + tone));
                reverbFilter[static_cast<size_t>(ch)] += (0.03f + 0.92f * (1.0f - damp)) * (raw - reverbFilter[static_cast<size_t>(ch)]);
                const float tail = reverbFilter[static_cast<size_t>(ch)];
                r[static_cast<size_t>(w)] = y + tail * local[4][0];
                y = blend(y, tail, wet[4]);
            }
            if (enabled[5])
            {
                auto& f = rings[5][static_cast<size_t>(ch)];
                f[static_cast<size_t>(w)] = y;
                const float depth = local[5][1] * globalDepth;
                const float mod = (1.0f + (0.5f + 0.5f * std::sin(flangePhase)) * depth * 9.0f);
                y = blend(y, read(f, 2.0f + mod * 0.001f * static_cast<float>(sr)), wet[5]);
            }
            if (enabled[6])
            {
                auto& m = rings[6][static_cast<size_t>(ch)];
                m[static_cast<size_t>(w)] = y;
                const float depth = local[6][1] * globalDepth;
                const float amount = (0.5f + 0.5f * std::sin(modPhase + ch * 0.2f)) * depth;
                const float chorus = read(m, (14.0f + 18.0f * amount) * static_cast<float>(sr) / 1000.0f);
                y = blend(y, 0.5f * (y + chorus), wet[6]);
            }
            if (enabled[7])
            {
                auto& e = rings[7][static_cast<size_t>(ch)];
                const float tap = echoTap[static_cast<size_t>(ch)];
                const int other = channels == 2 ? 1 - ch : ch;
                const float cross = echoTap[static_cast<size_t>(other)];
                e[static_cast<size_t>(w)] = y + (channels == 2 ? cross : tap) * juce::jlimit(0.0f, 0.95f, local[7][1] * feedbackScale);
                y = blend(y, tap, wet[7]);
            }

            buffer.setSample(ch, s, x + (y - x) * master);
        }

        write[0] = (w + 1) % static_cast<int>(rings[0][0].size());
        for (int i = 1; i < effectCount; ++i)
            write[static_cast<size_t>(i)] = write[0];
    }
}

juce::AudioProcessorEditor* FluxRackAudioProcessor::createEditor()
{
    return new FluxRackAudioProcessorEditor(*this);
}

void FluxRackAudioProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    auto state = parameters.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, dest);
}

void FluxRackAudioProcessor::setStateInformation(const void* data, int size)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, size));
    if (xml && xml->hasTagName(parameters.state.getType()))
        parameters.replaceState(juce::ValueTree::fromXml(*xml));
}
} // namespace studio::fluxrack
