#include "MachineDrumProcessor.h"
#include "MachineDrumEditor.h"
#include "CoreInstruments.h"
#include <cmath>

namespace studio::machinedrum
{
namespace
{
constexpr double kTwoPi = 6.28318530717958647692;

struct PresetVoice
{
    float pitch, decay, tone, drive, level, pan;
};

struct KitPreset
{
    const char* name;
    int mode;
    PresetVoice v[MachineDrumProcessor::numVoices];
    float crush, drive, tone, master;
};

// 6 built-in kits tuned for clean headroom by default (zero crush/drive on clean/808/909 kits).
// Order: Kick, Snare, Clap, CH, OH, Perc
static const KitPreset kPresets[MachineDrumProcessor::numPresets] = {
    {
        "TR-808 Clean",
        MachineDrumProcessor::Mode808,
        {
            { 0.34f, 0.62f, 0.36f, 0.00f, 0.80f,  0.00f },
            { 0.48f, 0.42f, 0.56f, 0.00f, 0.70f,  0.00f },
            { 0.50f, 0.48f, 0.54f, 0.00f, 0.66f, -0.05f },
            { 0.52f, 0.14f, 0.66f, 0.00f, 0.56f,  0.14f },
            { 0.50f, 0.54f, 0.68f, 0.00f, 0.58f,  0.18f },
            { 0.46f, 0.38f, 0.50f, 0.00f, 0.62f, -0.16f }
        },
        0.00f, 0.00f, 1.00f, 0.82f
    },
    {
        "TR-909 Punch",
        MachineDrumProcessor::Mode909,
        {
            { 0.38f, 0.44f, 0.58f, 0.00f, 0.82f,  0.00f },
            { 0.54f, 0.34f, 0.68f, 0.00f, 0.72f,  0.00f },
            { 0.56f, 0.42f, 0.66f, 0.00f, 0.66f,  0.06f },
            { 0.58f, 0.12f, 0.74f, 0.00f, 0.56f, -0.14f },
            { 0.54f, 0.50f, 0.76f, 0.00f, 0.58f, -0.18f },
            { 0.52f, 0.28f, 0.62f, 0.00f, 0.64f,  0.18f }
        },
        0.00f, 0.00f, 1.00f, 0.82f
    },
    {
        "TRX Classic",
        MachineDrumProcessor::ModeClean,
        {
            { 0.36f, 0.48f, 0.45f, 0.00f, 0.80f,  0.00f },
            { 0.50f, 0.36f, 0.60f, 0.00f, 0.70f,  0.00f },
            { 0.52f, 0.42f, 0.58f, 0.00f, 0.64f, -0.06f },
            { 0.56f, 0.15f, 0.65f, 0.00f, 0.56f,  0.14f },
            { 0.52f, 0.52f, 0.68f, 0.00f, 0.58f,  0.18f },
            { 0.48f, 0.32f, 0.52f, 0.00f, 0.62f, -0.18f }
        },
        0.00f, 0.00f, 0.96f, 0.82f
    },
    {
        "Minimal Click",
        MachineDrumProcessor::ModeClean,
        {
            { 0.44f, 0.24f, 0.30f, 0.00f, 0.78f,  0.00f },
            { 0.68f, 0.16f, 0.44f, 0.00f, 0.64f,  0.04f },
            { 0.66f, 0.20f, 0.40f, 0.00f, 0.58f, -0.08f },
            { 0.74f, 0.08f, 0.72f, 0.00f, 0.54f,  0.20f },
            { 0.68f, 0.28f, 0.76f, 0.00f, 0.52f,  0.24f },
            { 0.64f, 0.14f, 0.74f, 0.00f, 0.62f, -0.20f }
        },
        0.00f, 0.00f, 0.98f, 0.84f
    },
    {
        "Deep Dub 808",
        MachineDrumProcessor::Mode808,
        {
            { 0.22f, 0.80f, 0.22f, 0.04f, 0.82f,  0.00f },
            { 0.34f, 0.44f, 0.40f, 0.02f, 0.64f, -0.05f },
            { 0.36f, 0.52f, 0.36f, 0.02f, 0.60f,  0.05f },
            { 0.44f, 0.16f, 0.48f, 0.00f, 0.48f,  0.16f },
            { 0.40f, 0.62f, 0.50f, 0.00f, 0.50f,  0.20f },
            { 0.30f, 0.56f, 0.54f, 0.04f, 0.60f, -0.22f }
        },
        0.00f, 0.04f, 0.78f, 0.82f
    },
    {
        "Industrial 12-Bit",
        MachineDrumProcessor::ModeGrit,
        {
            { 0.28f, 0.60f, 0.66f, 0.38f, 0.84f,  0.00f },
            { 0.40f, 0.48f, 0.74f, 0.32f, 0.72f, -0.04f },
            { 0.38f, 0.54f, 0.70f, 0.28f, 0.68f,  0.06f },
            { 0.42f, 0.18f, 0.78f, 0.20f, 0.54f,  0.22f },
            { 0.36f, 0.66f, 0.80f, 0.24f, 0.58f,  0.26f },
            { 0.32f, 0.44f, 0.82f, 0.34f, 0.66f, -0.25f }
        },
        0.28f, 0.32f, 0.76f, 0.78f
    }
};

inline float gentleClip(float x)
{
    return std::tanh(x);
}

// Transparent safety ceiling: completely linear up to +-0.85, gentle knee above.
inline float cleanLimit(float x)
{
    const float ax = std::abs(x);
    if (ax <= 0.85f)
        return x;
    const float over = ax - 0.85f;
    const float limited = 0.85f + 0.15f * std::tanh(over / 0.15f);
    return x < 0.0f ? -limited : limited;
}

} // namespace

const char* MachineDrumProcessor::getMachineBadge(int mode, int voiceIndex)
{
    static constexpr const char* kBadges[numEngineModes][numVoices] = {
        { "808-BD", "808-SD", "808-CP", "808-CH", "808-OH", "808-CB" },
        { "909-BD", "909-SD", "909-CP", "909-CH", "909-OH", "909-RM" },
        { "TRX-BD", "TRX-SD", "TRX-CP", "CLN-CH", "CLN-OH", "FM-PC"  },
        { "GRT-BD", "GRT-SD", "GRT-CP", "GRT-CH", "GRT-OH", "GRT-PC" }
    };
    const int m = juce::jlimit(0, numEngineModes - 1, mode);
    const int v = juce::jlimit(0, numVoices - 1, voiceIndex);
    return kBadges[m][v];
}

juce::String MachineDrumProcessor::paramId(int voiceIndex, const char* name)
{
    return "v" + juce::String(voiceIndex) + "_" + juce::String(name);
}

juce::AudioProcessorValueTreeState::ParameterLayout MachineDrumProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    auto unitRange = [] { return NormalisableRange<float>(0.0f, 1.0f); };
    auto panRange  = [] { return NormalisableRange<float>(-1.0f, 1.0f); };

    const auto& def = kPresets[0];

    StringArray modes;
    for (int m = 0; m < numEngineModes; ++m)
        modes.add(engineModeNames[m]);
    p.push_back(std::make_unique<AudioParameterChoice>(
        ParameterID { "engine_mode", 1 }, "Engine Mode", modes, def.mode));

    for (int i = 0; i < numVoices; ++i)
    {
        const String prefix = String(voiceNames[i]) + " ";
        p.push_back(std::make_unique<AudioParameterFloat>(
            ParameterID { paramId(i, "pitch"), 1 }, prefix + "Pitch", unitRange(), def.v[i].pitch));
        p.push_back(std::make_unique<AudioParameterFloat>(
            ParameterID { paramId(i, "decay"), 1 }, prefix + "Decay", unitRange(), def.v[i].decay));
        p.push_back(std::make_unique<AudioParameterFloat>(
            ParameterID { paramId(i, "tone"), 1 },  prefix + "Tone",  unitRange(), def.v[i].tone));
        p.push_back(std::make_unique<AudioParameterFloat>(
            ParameterID { paramId(i, "drive"), 1 }, prefix + "Drive", unitRange(), def.v[i].drive));
        p.push_back(std::make_unique<AudioParameterFloat>(
            ParameterID { paramId(i, "level"), 1 }, prefix + "Level", unitRange(), def.v[i].level));
        p.push_back(std::make_unique<AudioParameterFloat>(
            ParameterID { paramId(i, "pan"), 1 },   prefix + "Pan",   panRange(),  def.v[i].pan));
        p.push_back(std::make_unique<AudioParameterBool>(
            ParameterID { paramId(i, "mute"), 1 },  prefix + "Mute",  false));
        p.push_back(std::make_unique<AudioParameterBool>(
            ParameterID { paramId(i, "solo"), 1 },  prefix + "Solo",  false));
    }

    p.push_back(std::make_unique<AudioParameterFloat>(
        ParameterID { "m_crush", 1 },  "Bitcrush",     unitRange(), def.crush));
    p.push_back(std::make_unique<AudioParameterFloat>(
        ParameterID { "m_drive", 1 },  "Master Drive", unitRange(), def.drive));
    p.push_back(std::make_unique<AudioParameterFloat>(
        ParameterID { "m_tone", 1 },   "Master Tone",  unitRange(), def.tone));
    p.push_back(std::make_unique<AudioParameterFloat>(
        ParameterID { "m_master", 1 }, "Master Level", unitRange(), def.master));

    return { std::make_move_iterator(p.begin()), std::make_move_iterator(p.end()) };
}

MachineDrumProcessor::MachineDrumProcessor()
    : AudioPluginInstance(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "FKS_MACHINE_STATE", createLayout())
{
    for (int i = 0; i < numVoices; ++i)
    {
        auto& vp = vParams[static_cast<size_t>(i)];
        vp.pitch = apvts.getRawParameterValue(paramId(i, "pitch"));
        vp.decay = apvts.getRawParameterValue(paramId(i, "decay"));
        vp.tone  = apvts.getRawParameterValue(paramId(i, "tone"));
        vp.drive = apvts.getRawParameterValue(paramId(i, "drive"));
        vp.level = apvts.getRawParameterValue(paramId(i, "level"));
        vp.pan   = apvts.getRawParameterValue(paramId(i, "pan"));
        vp.mute  = apvts.getRawParameterValue(paramId(i, "mute"));
        vp.solo  = apvts.getRawParameterValue(paramId(i, "solo"));
        voices[static_cast<size_t>(i)].rng = 0x13579BDFu ^ (static_cast<uint32_t>(i + 1) * 0x9E3779B9u);
        triggerCounts[static_cast<size_t>(i)].store(0u);
        pendingUiTriggerVel[static_cast<size_t>(i)].store(0.0f);
    }

    pMode   = apvts.getRawParameterValue("engine_mode");
    pCrush  = apvts.getRawParameterValue("m_crush");
    pDrive  = apvts.getRawParameterValue("m_drive");
    pTone   = apvts.getRawParameterValue("m_tone");
    pMaster = apvts.getRawParameterValue("m_master");
}

void MachineDrumProcessor::fillInPluginDescription(juce::PluginDescription& desc) const
{
    if (const auto* info = findCoreInstrument("core.mechdrum"))
    {
        desc = makeCoreInstrumentDescription(*info);
        return;
    }
    desc.name = "MechDRUM";
    desc.descriptiveName = "6-voice clean drum synthesizer with TR-808, TR-909, TRX Clean, and MD Grit engines";
    desc.pluginFormatName = coreInstrumentFormatName;
    desc.category = "MIDI & Drums";
    desc.manufacturerName = coreInstrumentManufacturer;
    desc.version = "2.0.0";
    desc.fileOrIdentifier = "core.mechdrum";
    desc.uniqueId = 0x464B5303;
    desc.deprecatedUid = 0x464B5303;
    desc.isInstrument = true;
    desc.numInputChannels = 0;
    desc.numOutputChannels = 2;
}

void MachineDrumProcessor::prepareToPlay(double sampleRate, int)
{
    currentSampleRate = sampleRate > 1000.0 ? sampleRate : 44100.0;
    for (auto& vs : voices)
    {
        vs.active = false;
        vs.env = 0.0;
        vs.pitchEnv = 0.0;
        vs.chokeGain = 1.0;
        vs.choking = false;
        vs.lp = vs.bp = vs.hp = vs.lp2 = 0.0f;
    }
    crushHoldL = crushHoldR = 0.0f;
    crushCounter = 0.0;
    masterLpL = masterLpR = 0.0f;
}

bool MachineDrumProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

int MachineDrumProcessor::getEngineMode() const
{
    if (pMode == nullptr)
        return Mode808;
    return juce::jlimit(0, numEngineModes - 1, static_cast<int>(std::lround(pMode->load())));
}

const juce::String MachineDrumProcessor::getProgramName(int index)
{
    return kPresets[juce::jlimit(0, numPresets - 1, index)].name;
}

void MachineDrumProcessor::applyPreset(int presetIndex)
{
    const int idx = juce::jlimit(0, numPresets - 1, presetIndex);
    currentPreset.store(idx);
    const auto& pr = kPresets[idx];

    auto setParam = [this](const juce::String& id, float value)
    {
        if (auto* param = apvts.getParameter(id))
            param->setValueNotifyingHost(param->convertTo0to1(value));
    };

    setParam("engine_mode", static_cast<float>(pr.mode));
    for (int i = 0; i < numVoices; ++i)
    {
        setParam(paramId(i, "pitch"), pr.v[i].pitch);
        setParam(paramId(i, "decay"), pr.v[i].decay);
        setParam(paramId(i, "tone"),  pr.v[i].tone);
        setParam(paramId(i, "drive"), pr.v[i].drive);
        setParam(paramId(i, "level"), pr.v[i].level);
        setParam(paramId(i, "pan"),   pr.v[i].pan);
        setParam(paramId(i, "mute"),  0.0f);
        setParam(paramId(i, "solo"),  0.0f);
    }
    setParam("m_crush",  pr.crush);
    setParam("m_drive",  pr.drive);
    setParam("m_tone",   pr.tone);
    setParam("m_master", pr.master);
}

void MachineDrumProcessor::randomizeKit()
{
    auto& rng = juce::Random::getSystemRandom();
    auto setParam = [this](const juce::String& id, float value)
    {
        if (auto* param = apvts.getParameter(id))
            param->setValueNotifyingHost(param->convertTo0to1(value));
    };
    auto randRange = [&rng](float lo, float hi)
    {
        return lo + rng.nextFloat() * (hi - lo);
    };

    // Clean musical bounds so randomized kits stay punchy and undistorted
    setParam(paramId(0, "pitch"), randRange(0.22f, 0.50f));
    setParam(paramId(0, "decay"), randRange(0.28f, 0.72f));
    setParam(paramId(0, "tone"),  randRange(0.25f, 0.74f));
    setParam(paramId(0, "drive"), randRange(0.00f, 0.16f));

    for (int i = 1; i < numVoices; ++i)
    {
        setParam(paramId(i, "pitch"), randRange(0.30f, 0.78f));
        setParam(paramId(i, "decay"), (i == 3) ? randRange(0.08f, 0.24f) : randRange(0.18f, 0.68f));
        setParam(paramId(i, "tone"),  randRange(0.36f, 0.88f));
        setParam(paramId(i, "drive"), randRange(0.00f, 0.14f));
    }

    setParam("m_crush", randRange(0.00f, 0.08f));
    setParam("m_drive", randRange(0.00f, 0.12f));
    setParam("m_tone",  randRange(0.70f, 1.00f));
}

void MachineDrumProcessor::triggerVoiceFromUi(int voiceIndex, float velocity01)
{
    if (voiceIndex < 0 || voiceIndex >= numVoices)
        return;
    pendingUiTriggerVel[static_cast<size_t>(voiceIndex)].store(juce::jlimit(0.05f, 1.0f, velocity01));
}

uint32_t MachineDrumProcessor::getTriggerCount(int voiceIndex) const
{
    if (voiceIndex < 0 || voiceIndex >= numVoices)
        return 0u;
    return triggerCounts[static_cast<size_t>(voiceIndex)].load();
}

void MachineDrumProcessor::triggerVoice(int v, float velocity01)
{
    if (v < 0 || v >= numVoices)
        return;

    auto& vs = voices[static_cast<size_t>(v)];
    vs.active = true;
    vs.age = 0.0;
    vs.phase = 0.0;
    vs.phase2 = 0.0;
    vs.env = 1.0;
    vs.pitchEnv = 1.0;
    vs.chokeGain = 1.0;
    vs.choking = false;
    vs.vel = juce::jlimit(0.05f, 1.0f, velocity01);
    vs.lp = vs.bp = vs.hp = vs.lp2 = 0.0f;

    // Closed hat (3) chokes Open hat (4)
    if (v == 3 && voices[4].active)
        voices[4].choking = true;

    triggerCounts[static_cast<size_t>(v)].fetch_add(1u);
}

float MachineDrumProcessor::renderVoiceSample(int v, int mode, double sr)
{
    auto& vs = voices[static_cast<size_t>(v)];
    if (!vs.active)
        return 0.0f;

    const auto& vp = vParams[static_cast<size_t>(v)];
    const float pitch = vp.pitch->load();
    const float decay = vp.decay->load();
    const float tone  = vp.tone->load();
    const float drive = vp.drive->load();
    const double dt = 1.0 / sr;

    float sample = 0.0f;

    switch (v)
    {
        case 0: // KICK
        {
            if (mode == Mode808)
            {
                // TR-808: warm booming sine sub with gentle short pitch drop
                const double baseFreq = 36.0 + pitch * 40.0;
                const double sweepAmt = 85.0 + tone * 140.0;
                const double pDecay   = 0.022 + (1.0 - tone) * 0.025;
                const double aDecay   = 0.14 + decay * 1.35;

                vs.pitchEnv *= std::exp(-dt / pDecay);
                vs.env      *= std::exp(-dt / aDecay);

                const double freq = baseFreq + sweepAmt * vs.pitchEnv;
                vs.phase += freq * dt;
                if (vs.phase >= 1.0) vs.phase -= 1.0;

                const float body = static_cast<float>(std::sin(vs.phase * kTwoPi));
                const float click = (vs.age < 0.0025)
                    ? static_cast<float>((1.0 - vs.age / 0.0025) * tone * 0.28)
                    : 0.0f;
                sample = (body * 0.90f + click) * static_cast<float>(vs.env);
            }
            else if (mode == Mode909)
            {
                // TR-909: tight punchy kick with faster sweep and crisp beater transient
                const double baseFreq = 42.0 + pitch * 52.0;
                const double sweepAmt = 170.0 + tone * 260.0;
                const double pDecay   = 0.011 + (1.0 - tone) * 0.018;
                const double aDecay   = 0.075 + decay * 0.72;

                vs.pitchEnv *= std::exp(-dt / pDecay);
                vs.env      *= std::exp(-dt / aDecay);

                const double freq = baseFreq + sweepAmt * vs.pitchEnv;
                vs.phase += freq * dt;
                if (vs.phase >= 1.0) vs.phase -= 1.0;

                const float body = static_cast<float>(std::sin(vs.phase * kTwoPi));
                const float punchHarm = static_cast<float>(std::sin(vs.phase * kTwoPi * 2.0) * vs.pitchEnv * 0.20);
                const float beater = (vs.age < 0.0038)
                    ? (vs.nextNoise() * tone * static_cast<float>(1.0 - vs.age / 0.0038) * 0.36f)
                    : 0.0f;
                sample = (body * 0.85f + punchHarm + beater) * static_cast<float>(vs.env);
            }
            else
            {
                // TRX Clean / MD Grit: balanced punchy synth kick
                const double baseFreq = 34.0 + pitch * 72.0;
                const double sweepAmt = (mode == ModeGrit ? 180.0 : 130.0) + tone * 260.0;
                const double pDecay   = 0.018 + (1.0 - tone) * 0.040;
                const double aDecay   = 0.060 + decay * 0.90;

                vs.pitchEnv *= std::exp(-dt / pDecay);
                vs.env      *= std::exp(-dt / aDecay);

                const double freq = baseFreq + sweepAmt * vs.pitchEnv;
                vs.phase += freq * dt;
                if (vs.phase >= 1.0) vs.phase -= 1.0;

                const float body = static_cast<float>(std::sin(vs.phase * kTwoPi));
                const float click = (vs.age < 0.0040)
                    ? (vs.nextNoise() * tone * static_cast<float>(1.0 - vs.age / 0.0040) * (mode == ModeGrit ? 0.55f : 0.30f))
                    : 0.0f;
                sample = (body * 0.88f + click) * static_cast<float>(vs.env);
            }
            break;
        }
        case 1: // SNARE
        {
            const bool is808 = (mode == Mode808);
            const bool is909 = (mode == Mode909);
            const double baseFreq = is808 ? (150.0 + pitch * 140.0)
                                  : is909 ? (165.0 + pitch * 170.0)
                                          : (125.0 + pitch * 185.0);
            const double pDecay   = is909 ? 0.018 : 0.025;
            const double bodyDec  = is808 ? (0.055 + decay * 0.16)
                                  : is909 ? (0.040 + decay * 0.18)
                                          : (0.045 + decay * 0.22);
            const double noiseDec = is808 ? (0.065 + decay * 0.38)
                                  : is909 ? (0.080 + decay * 0.42)
                                          : (0.055 + decay * 0.50);

            vs.pitchEnv *= std::exp(-dt / pDecay);
            const double bodyEnv  = std::exp(-vs.age / bodyDec);
            const double noiseEnv = std::exp(-vs.age / noiseDec);
            vs.env = juce::jmax(bodyEnv, noiseEnv);

            const double f1 = baseFreq + (is909 ? 110.0 : 75.0) * vs.pitchEnv;
            const double f2 = f1 * (is808 ? 1.85 : is909 ? 1.48 : 1.51);
            vs.phase  += f1 * dt;
            vs.phase2 += f2 * dt;
            if (vs.phase >= 1.0)  vs.phase -= 1.0;
            if (vs.phase2 >= 1.0) vs.phase2 -= 1.0;

            const float shell = static_cast<float>(0.65 * std::sin(vs.phase * kTwoPi) + 0.35 * std::sin(vs.phase2 * kTwoPi))
                                * static_cast<float>(bodyEnv);
            const float n = vs.nextNoise();
            const float cutoff = is808 ? juce::jlimit(0.08f, 0.72f, 0.16f + tone * 0.45f)
                                       : juce::jlimit(0.08f, 0.88f, 0.20f + tone * 0.60f);
            vs.lp += cutoff * (n - vs.lp);
            vs.hp = n - vs.lp;
            const float snareNoise = vs.hp * static_cast<float>(noiseEnv);

            const float bodyMix  = (is808 ? 0.82f : 0.72f) - tone * 0.35f;
            const float noiseMix = (is909 ? 0.44f : 0.32f) + tone * (is909 ? 0.56f : 0.48f);
            sample = (shell * bodyMix + snareNoise * noiseMix) * 0.78f;
            break;
        }
        case 2: // CLAP
        {
            const bool is808 = (mode == Mode808);
            const bool is909 = (mode == Mode909);
            const int burstCount = is808 ? 3 : 4;
            const double burstStep = is808 ? 0.010 : 0.0085;
            const double burstEnd = static_cast<double>(burstCount) * burstStep;
            const double tailDec = (is909 ? 0.095 : 0.075) + decay * 0.52;

            double clapEnv = 0.0;
            if (vs.age < burstEnd)
            {
                const double local = std::fmod(vs.age, burstStep);
                clapEnv = std::exp(-local / (is808 ? 0.0040 : 0.0032)) * 0.90;
            }
            else
            {
                clapEnv = std::exp(-(vs.age - burstEnd) / tailDec) * (is909 ? 0.78 : 0.72);
            }
            vs.env = clapEnv;

            const float n = vs.nextNoise();
            const float f = juce::jlimit(0.08f, 0.68f, (is909 ? 0.16f : 0.12f) + pitch * 0.36f);
            const float q = 0.38f + (1.0f - tone) * 0.45f;
            vs.lp += f * (n - vs.lp);
            vs.bp += f * (n - vs.lp - q * vs.bp);
            sample = vs.bp * static_cast<float>(clapEnv) * (is909 ? 1.15f : 1.05f);
            break;
        }
        case 3: // CLOSED HAT
        case 4: // OPEN HAT
        {
            const bool isOpen = (v == 4);
            const bool is808 = (mode == Mode808);
            const bool is909 = (mode == Mode909);

            // Authentic TR-808 6-oscillator ratios (205.3, 304.4, 369.6, 522.7, 540.0, 800.0 Hz normalized)
            static constexpr double ratios808[6] = { 1.000, 1.483, 1.800, 2.546, 2.630, 3.897 };
            static constexpr double ratiosStd[6] = { 1.000, 1.342, 1.231, 1.653, 1.952, 2.152 };
            const double* ratios = is808 ? ratios808 : ratiosStd;

            const double baseFreq = (is808 ? (isOpen ? 205.3 : 225.0)
                                   : is909 ? (isOpen ? 260.0 : 320.0)
                                           : (isOpen ? 235.0 : 285.0))
                                    + pitch * (is808 ? 160.0 : 240.0);
            const double aDecay = isOpen
                ? ((is808 ? 0.16 : 0.14) + decay * 0.95)
                : ((is909 ? 0.018 : 0.022) + decay * 0.16);
            vs.env *= std::exp(-dt / aDecay);

            float metal = 0.0f;
            for (int o = 0; o < 6; ++o)
            {
                vs.metalPhase[static_cast<size_t>(o)] += (baseFreq * ratios[o]) * dt;
                if (vs.metalPhase[static_cast<size_t>(o)] >= 1.0)
                    vs.metalPhase[static_cast<size_t>(o)] -= 1.0;
                // Slightly softer wave for clean modes avoids harsh aliasing
                const double ph = vs.metalPhase[static_cast<size_t>(o)];
                if (mode == ModeGrit)
                    metal += (ph < 0.5) ? 1.0f : -1.0f;
                else
                    metal += static_cast<float>(std::sin(ph * kTwoPi) * 0.72 + ((ph < 0.5) ? 0.28 : -0.28));
            }
            metal *= (1.0f / 6.0f);

            const float noiseMix = vs.nextNoise() * (is909 ? 0.48f : is808 ? 0.18f : 0.30f);
            const float raw = metal * (is909 ? 0.58f : 0.78f) + noiseMix;

            const float hpCut = juce::jlimit(0.14f, 0.88f, (is909 ? 0.32f : 0.26f) + tone * 0.46f);
            vs.lp += hpCut * (raw - vs.lp);
            vs.hp = raw - vs.lp;
            // Gentle top smoothing on non-grit modes to tame digital fizz
            if (mode != ModeGrit)
            {
                vs.lp2 += 0.68f * (vs.hp - vs.lp2);
                sample = vs.lp2 * static_cast<float>(vs.env) * (isOpen ? 0.78f : 0.74f);
            }
            else
            {
                sample = vs.hp * static_cast<float>(vs.env) * (isOpen ? 0.80f : 0.76f);
            }
            break;
        }
        case 5: // PERC (808 Cowbell / 909 Rimshot / Clean FM Perc)
        default:
        {
            if (mode == Mode808)
            {
                // Classic TR-808 dual-oscillator cowbell (540 Hz & 800 Hz ratio)
                const double f1 = 420.0 + pitch * 260.0;
                const double f2 = f1 * (800.0 / 540.0);
                const double aDecay = 0.055 + decay * 0.52;
                vs.env *= std::exp(-dt / aDecay);

                vs.phase  += f1 * dt;
                vs.phase2 += f2 * dt;
                if (vs.phase >= 1.0)  vs.phase -= 1.0;
                if (vs.phase2 >= 1.0) vs.phase2 -= 1.0;

                const float sq1 = static_cast<float>(std::sin(vs.phase * kTwoPi) * 0.65 + (vs.phase < 0.5 ? 0.35 : -0.35));
                const float sq2 = static_cast<float>(std::sin(vs.phase2 * kTwoPi) * 0.65 + (vs.phase2 < 0.5 ? 0.35 : -0.35));
                const float raw = (sq1 + sq2) * 0.5f;
                const float f = juce::jlimit(0.10f, 0.70f, 0.16f + tone * 0.36f);
                vs.lp += f * (raw - vs.lp);
                vs.bp += f * (raw - vs.lp - 0.35f * vs.bp);
                sample = vs.bp * static_cast<float>(vs.env) * 0.82f;
            }
            else if (mode == Mode909)
            {
                // TR-909 punchy rimshot / tom transient
                const double baseFreq = 180.0 + pitch * 420.0;
                const double pDecay   = 0.008 + tone * 0.015;
                const double aDecay   = 0.025 + decay * 0.28;
                vs.pitchEnv *= std::exp(-dt / pDecay);
                vs.env      *= std::exp(-dt / aDecay);

                const double f1 = baseFreq + baseFreq * 1.15 * vs.pitchEnv;
                const double f2 = f1 * 2.13;
                vs.phase  += f1 * dt;
                vs.phase2 += f2 * dt;
                if (vs.phase >= 1.0)  vs.phase -= 1.0;
                if (vs.phase2 >= 1.0) vs.phase2 -= 1.0;

                const float body = static_cast<float>(0.62 * std::sin(vs.phase * kTwoPi) + 0.38 * std::sin(vs.phase2 * kTwoPi));
                const float tick = (vs.age < 0.003) ? (vs.nextNoise() * tone * 0.35f) : 0.0f;
                sample = (body * 0.82f + tick) * static_cast<float>(vs.env);
            }
            else
            {
                // Clean 2-op FM perc (or grittier in MD Grit mode)
                const double baseFreq = 95.0 + pitch * 480.0;
                const double modRatio = 1.0 + std::floor(tone * 4.0) * 0.73 + tone * 0.41;
                const double fmDecay  = 0.020 + decay * 0.20;
                const double aDecay   = 0.045 + decay * 0.62;

                vs.pitchEnv *= std::exp(-dt / fmDecay);
                vs.env      *= std::exp(-dt / aDecay);

                const double carFreq = baseFreq + baseFreq * 1.2 * vs.pitchEnv * (0.4 + tone * 0.6);
                const double modFreq = carFreq * modRatio;
                vs.phase  += carFreq * dt;
                vs.phase2 += modFreq * dt;
                if (vs.phase >= 1.0)  vs.phase -= 1.0;
                if (vs.phase2 >= 1.0) vs.phase2 -= 1.0;

                const double maxIdx = (mode == ModeGrit) ? 5.5 : 2.6;
                const double modIndex = (0.5 + tone * maxIdx) * vs.pitchEnv;
                const double modSig = std::sin(vs.phase2 * kTwoPi) * modIndex;
                sample = static_cast<float>(std::sin(vs.phase * kTwoPi + modSig) * vs.env) * 0.84f;
            }
            break;
        }
    }

    vs.age += dt;

    if (vs.choking)
    {
        vs.chokeGain -= dt / 0.0035; // smooth ~3.5 ms choke fade
        if (vs.chokeGain <= 0.0)
        {
            vs.chokeGain = 0.0;
            vs.active = false;
            return 0.0f;
        }
        sample *= static_cast<float>(vs.chokeGain);
    }

    // Gentler, cleaner per-voice drive curve
    if (drive > 0.005f)
        sample = gentleClip(sample * (1.0f + drive * 2.5f)) / (1.0f + drive * 0.45f);

    if (vs.env < 1.0e-4 && vs.age > 0.05)
        vs.active = false;

    return sample * vs.vel;
}

void MachineDrumProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() < 1)
        return;

    // Drain any lock-free UI audition triggers
    for (int v = 0; v < numVoices; ++v)
    {
        const float pending = pendingUiTriggerVel[static_cast<size_t>(v)].exchange(0.0f);
        if (pending > 0.0f)
            triggerVoice(v, pending);
    }

    const int mode     = getEngineMode();
    const float crush  = pCrush->load();
    const float mDrive = pDrive->load();
    const float mTone  = pTone->load();
    const float master = pMaster->load();

    bool anySolo = false;
    for (int v = 0; v < numVoices; ++v)
    {
        if (vParams[static_cast<size_t>(v)].solo->load() > 0.5f)
        {
            anySolo = true;
            break;
        }
    }

    const double holdSamples = 1.0 + crush * 14.0;
    const float bitSteps = std::pow(2.0f, 16.0f - crush * 12.0f); // 16-bit down to 4-bit
    const float lpAlpha  = juce::jlimit(0.08f, 1.0f, 0.08f + mTone * mTone * 0.92f);
    const float driveGain = 1.0f + mDrive * 2.2f;

    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;

    auto mapMidiNoteToVoice = [](int note) -> int
    {
        for (int v = 0; v < numVoices; ++v)
            if (defaultNotes[v] == note)
                return v;
        return ((note % numVoices) + numVoices) % numVoices;
    };

    auto midiIt = midi.cbegin();
    const auto midiEnd = midi.cend();

    for (int s = 0; s < numSamples; ++s)
    {
        while (midiIt != midiEnd && (*midiIt).samplePosition <= s)
        {
            const auto msg = (*midiIt).getMessage();
            if (msg.isNoteOn())
                triggerVoice(mapMidiNoteToVoice(msg.getNoteNumber()), msg.getFloatVelocity());
            else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            {
                for (auto& vs : voices)
                    vs.choking = true;
            }
            ++midiIt;
        }

        float sumL = 0.0f;
        float sumR = 0.0f;
        for (int v = 0; v < numVoices; ++v)
        {
            const auto& vp = vParams[static_cast<size_t>(v)];
            const bool muted  = vp.mute->load() > 0.5f;
            const bool soloed = vp.solo->load() > 0.5f;
            const float sigRaw = renderVoiceSample(v, mode, currentSampleRate);

            if (muted || (anySolo && !soloed))
                continue;

            const float sig = sigRaw * vp.level->load();
            const float pan = juce::jlimit(-1.0f, 1.0f, vp.pan->load());
            const float angle = (pan + 1.0f) * 0.7853981633974483f; // pi/4
            sumL += sig * std::cos(angle);
            sumR += sig * std::sin(angle);
        }

        // Optional Master Crush (completely bypassed at 0)
        if (crush > 0.005f)
        {
            crushCounter += 1.0;
            if (crushCounter >= holdSamples)
            {
                crushCounter -= holdSamples;
                crushHoldL = std::round(sumL * bitSteps) / bitSteps;
                crushHoldR = std::round(sumR * bitSteps) / bitSteps;
            }
            sumL = crushHoldL;
            sumR = crushHoldR;
        }

        // Optional Master Drive (completely bypassed at 0)
        if (mDrive > 0.005f)
        {
            sumL = gentleClip(sumL * driveGain) / (1.0f + mDrive * 0.35f);
            sumR = gentleClip(sumR * driveGain) / (1.0f + mDrive * 0.35f);
        }

        if (mTone < 0.995f)
        {
            masterLpL += lpAlpha * (sumL - masterLpL);
            masterLpR += lpAlpha * (sumR - masterLpR);
            sumL = masterLpL;
            sumR = masterLpR;
        }

        outL[s] = cleanLimit(sumL * master);
        if (outR != nullptr)
            outR[s] = cleanLimit(sumR * master);
    }
}

juce::AudioProcessorEditor* MachineDrumProcessor::createEditor()
{
    return createMachineDrumEditor(*this);
}

void MachineDrumProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void MachineDrumProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType()))
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
}
} // namespace studio::machinedrum
