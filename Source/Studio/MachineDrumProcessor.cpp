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
    PresetVoice v[MachineDrumProcessor::numVoices];
    float crush, drive, tone, master;
};

// 5 built-in Machinedrum-inspired kits
// Order: Kick (TRX-BD), Snare (TRX-SD), Clap (TRX-CP), CH (EFM-HH), OH (EFM-OH), Perc (EFM-PC)
static const KitPreset kPresets[5] = {
    {
        "TRX Classic",
        {
            { 0.36f, 0.48f, 0.45f, 0.22f, 0.92f,  0.00f },
            { 0.50f, 0.38f, 0.62f, 0.18f, 0.78f,  0.00f },
            { 0.52f, 0.44f, 0.58f, 0.16f, 0.72f, -0.06f },
            { 0.56f, 0.16f, 0.65f, 0.08f, 0.62f,  0.14f },
            { 0.52f, 0.56f, 0.68f, 0.10f, 0.64f,  0.18f },
            { 0.48f, 0.34f, 0.55f, 0.15f, 0.70f, -0.18f }
        },
        0.08f, 0.14f, 0.78f, 0.84f
    },
    {
        "Industrial 12-Bit",
        {
            { 0.28f, 0.64f, 0.68f, 0.62f, 0.96f,  0.00f },
            { 0.40f, 0.52f, 0.76f, 0.54f, 0.82f, -0.04f },
            { 0.38f, 0.58f, 0.72f, 0.48f, 0.76f,  0.06f },
            { 0.42f, 0.20f, 0.80f, 0.35f, 0.60f,  0.22f },
            { 0.36f, 0.70f, 0.82f, 0.42f, 0.66f,  0.26f },
            { 0.32f, 0.46f, 0.86f, 0.55f, 0.74f, -0.25f }
        },
        0.46f, 0.52f, 0.64f, 0.80f
    },
    {
        "Minimal Click",
        {
            { 0.42f, 0.26f, 0.30f, 0.08f, 0.88f,  0.00f },
            { 0.68f, 0.18f, 0.44f, 0.06f, 0.70f,  0.04f },
            { 0.66f, 0.22f, 0.40f, 0.05f, 0.62f, -0.08f },
            { 0.74f, 0.08f, 0.72f, 0.04f, 0.58f,  0.20f },
            { 0.68f, 0.30f, 0.76f, 0.06f, 0.56f,  0.24f },
            { 0.64f, 0.16f, 0.78f, 0.08f, 0.68f, -0.20f }
        },
        0.04f, 0.06f, 0.88f, 0.86f
    },
    {
        "Acid Electro",
        {
            { 0.32f, 0.60f, 0.58f, 0.32f, 0.94f,  0.00f },
            { 0.56f, 0.40f, 0.74f, 0.28f, 0.80f,  0.00f },
            { 0.58f, 0.48f, 0.66f, 0.24f, 0.74f,  0.08f },
            { 0.62f, 0.14f, 0.78f, 0.18f, 0.66f, -0.18f },
            { 0.58f, 0.52f, 0.80f, 0.20f, 0.68f, -0.16f },
            { 0.54f, 0.30f, 0.90f, 0.30f, 0.72f,  0.24f }
        },
        0.18f, 0.28f, 0.82f, 0.82f
    },
    {
        "Deep Dub",
        {
            { 0.22f, 0.76f, 0.22f, 0.18f, 0.94f,  0.00f },
            { 0.34f, 0.46f, 0.42f, 0.14f, 0.70f, -0.05f },
            { 0.36f, 0.54f, 0.38f, 0.12f, 0.66f,  0.05f },
            { 0.44f, 0.18f, 0.48f, 0.06f, 0.52f,  0.16f },
            { 0.40f, 0.64f, 0.50f, 0.08f, 0.54f,  0.20f },
            { 0.30f, 0.60f, 0.64f, 0.22f, 0.68f, -0.22f }
        },
        0.12f, 0.24f, 0.46f, 0.86f
    }
};

inline float softClip(float x)
{
    return std::tanh(x);
}
} // namespace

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
        vParams[static_cast<size_t>(i)].pitch = apvts.getRawParameterValue(paramId(i, "pitch"));
        vParams[static_cast<size_t>(i)].decay = apvts.getRawParameterValue(paramId(i, "decay"));
        vParams[static_cast<size_t>(i)].tone  = apvts.getRawParameterValue(paramId(i, "tone"));
        vParams[static_cast<size_t>(i)].drive = apvts.getRawParameterValue(paramId(i, "drive"));
        vParams[static_cast<size_t>(i)].level = apvts.getRawParameterValue(paramId(i, "level"));
        vParams[static_cast<size_t>(i)].pan   = apvts.getRawParameterValue(paramId(i, "pan"));
        vParams[static_cast<size_t>(i)].mute  = apvts.getRawParameterValue(paramId(i, "mute"));
        voices[static_cast<size_t>(i)].rng = 0x13579BDFu ^ (static_cast<uint32_t>(i + 1) * 0x9E3779B9u);
        triggerCounts[static_cast<size_t>(i)].store(0u);
        pendingUiTriggerVel[static_cast<size_t>(i)].store(0.0f);
    }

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
    desc.descriptiveName = "6-voice Machinedrum-inspired percussion synthesizer with 12-bit crush and drive";
    desc.pluginFormatName = coreInstrumentFormatName;
    desc.category = "MIDI & Drums";
    desc.manufacturerName = coreInstrumentManufacturer;
    desc.version = "1.0.0";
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
        vs.lp = vs.bp = vs.hp = 0.0f;
    }
    crushHoldL = crushHoldR = 0.0f;
    crushCounter = 0.0;
    masterLpL = masterLpR = 0.0f;
}

bool MachineDrumProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

const juce::String MachineDrumProcessor::getProgramName(int index)
{
    return kPresets[juce::jlimit(0, 4, index)].name;
}

void MachineDrumProcessor::applyPreset(int presetIndex)
{
    const int idx = juce::jlimit(0, 4, presetIndex);
    currentPreset.store(idx);
    const auto& pr = kPresets[idx];

    auto setParam = [this](const juce::String& id, float value)
    {
        if (auto* param = apvts.getParameter(id))
            param->setValueNotifyingHost(param->convertTo0to1(value));
    };

    for (int i = 0; i < numVoices; ++i)
    {
        setParam(paramId(i, "pitch"), pr.v[i].pitch);
        setParam(paramId(i, "decay"), pr.v[i].decay);
        setParam(paramId(i, "tone"),  pr.v[i].tone);
        setParam(paramId(i, "drive"), pr.v[i].drive);
        setParam(paramId(i, "level"), pr.v[i].level);
        setParam(paramId(i, "pan"),   pr.v[i].pan);
        setParam(paramId(i, "mute"),  0.0f);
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

    // Musical bounds per machine so randomized kits stay usable
    setParam(paramId(0, "pitch"), randRange(0.20f, 0.50f));
    setParam(paramId(0, "decay"), randRange(0.28f, 0.72f));
    setParam(paramId(0, "tone"),  randRange(0.25f, 0.78f));
    setParam(paramId(0, "drive"), randRange(0.08f, 0.58f));

    for (int i = 1; i < numVoices; ++i)
    {
        setParam(paramId(i, "pitch"), randRange(0.28f, 0.80f));
        setParam(paramId(i, "decay"), (i == 3) ? randRange(0.08f, 0.28f) : randRange(0.18f, 0.72f));
        setParam(paramId(i, "tone"),  randRange(0.32f, 0.92f));
        setParam(paramId(i, "drive"), randRange(0.05f, 0.52f));
    }

    setParam("m_crush", randRange(0.0f, 0.45f));
    setParam("m_drive", randRange(0.08f, 0.48f));
    setParam("m_tone",  randRange(0.45f, 0.92f));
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
    vs.lp = vs.bp = vs.hp = 0.0f;

    // Closed hat (3) chokes Open hat (4)
    if (v == 3 && voices[4].active)
        voices[4].choking = true;

    triggerCounts[static_cast<size_t>(v)].fetch_add(1u);
}

float MachineDrumProcessor::renderVoiceSample(int v, double sr)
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
        case 0: // TRX-BD: punchy pitch-envelope kick with click transient
        {
            const double baseFreq = 32.0 + pitch * 78.0;            // 32..110 Hz
            const double sweepAmt = 140.0 + tone * 320.0;           // pitch snap depth
            const double pDecay   = 0.018 + (1.0 - tone) * 0.045;
            const double aDecay   = 0.055 + decay * 0.95;

            vs.pitchEnv *= std::exp(-dt / pDecay);
            vs.env      *= std::exp(-dt / aDecay);

            const double freq = baseFreq + sweepAmt * vs.pitchEnv;
            vs.phase += freq * dt;
            if (vs.phase >= 1.0) vs.phase -= 1.0;

            float body = static_cast<float>(std::sin(vs.phase * kTwoPi));
            float click = (vs.age < 0.0045) ? (vs.nextNoise() * tone * static_cast<float>(1.0 - vs.age / 0.0045) * 0.65f) : 0.0f;
            sample = (body + click) * static_cast<float>(vs.env);
            break;
        }
        case 1: // TRX-SD: dual-shell tonal body + snappy bandpass noise
        {
            const double baseFreq = 120.0 + pitch * 190.0;
            const double pDecay   = 0.025;
            const double bodyDec  = 0.045 + decay * 0.24;
            const double noiseDec = 0.055 + decay * 0.55;

            vs.pitchEnv *= std::exp(-dt / pDecay);
            const double bodyEnv  = std::exp(-vs.age / bodyDec);
            const double noiseEnv = std::exp(-vs.age / noiseDec);
            vs.env = juce::jmax(bodyEnv, noiseEnv);

            const double f1 = baseFreq + 90.0 * vs.pitchEnv;
            const double f2 = f1 * 1.51;
            vs.phase  += f1 * dt;
            vs.phase2 += f2 * dt;
            if (vs.phase >= 1.0)  vs.phase -= 1.0;
            if (vs.phase2 >= 1.0) vs.phase2 -= 1.0;

            const float shell = static_cast<float>(0.6 * std::sin(vs.phase * kTwoPi) + 0.4 * std::sin(vs.phase2 * kTwoPi))
                                * static_cast<float>(bodyEnv);
            const float n = vs.nextNoise();
            const float cutoff = juce::jlimit(0.05f, 0.85f, 0.16f + tone * 0.58f);
            vs.lp += cutoff * (n - vs.lp);
            vs.hp = n - vs.lp;
            const float snareNoise = vs.hp * static_cast<float>(noiseEnv);

            sample = shell * (0.95f - tone * 0.5f) + snareNoise * (0.35f + tone * 0.75f);
            break;
        }
        case 2: // TRX-CP: 4-burst multi-tap bandpass clap + tail
        {
            const double tailDec = 0.075 + decay * 0.58;
            double clapEnv = 0.0;
            if (vs.age < 0.042)
            {
                const double local = std::fmod(vs.age, 0.011);
                clapEnv = std::exp(-local / 0.0042) * 0.95;
            }
            else
            {
                clapEnv = std::exp(-(vs.age - 0.042) / tailDec) * 0.82;
            }
            vs.env = clapEnv;

            const float n = vs.nextNoise();
            const float f = juce::jlimit(0.06f, 0.65f, 0.12f + pitch * 0.36f);
            const float q = 0.35f + (1.0f - tone) * 0.52f;
            vs.lp += f * (n - vs.lp);
            vs.bp += f * (n - vs.lp - q * vs.bp);
            sample = vs.bp * static_cast<float>(clapEnv) * 1.45f;
            break;
        }
        case 3: // EFM-HH: 6-oscillator metallic closed hat
        case 4: // EFM-OH: 6-oscillator metallic open hat
        {
            static constexpr double ratios[6] = { 1.0, 1.342, 1.231, 1.653, 1.952, 2.152 };
            const bool isOpen = (v == 4);
            const double baseFreq = (isOpen ? 235.0 : 285.0) + pitch * 260.0;
            const double aDecay = isOpen ? (0.14 + decay * 1.05) : (0.022 + decay * 0.18);
            vs.env *= std::exp(-dt / aDecay);

            float metal = 0.0f;
            for (int o = 0; o < 6; ++o)
            {
                vs.metalPhase[static_cast<size_t>(o)] += (baseFreq * ratios[o]) * dt;
                if (vs.metalPhase[static_cast<size_t>(o)] >= 1.0)
                    vs.metalPhase[static_cast<size_t>(o)] -= 1.0;
                metal += (vs.metalPhase[static_cast<size_t>(o)] < 0.5) ? 1.0f : -1.0f;
            }
            metal *= (1.0f / 6.0f);
            const float noiseMix = vs.nextNoise() * 0.38f;
            const float raw = metal * 0.72f + noiseMix;

            const float hpCut = juce::jlimit(0.10f, 0.85f, 0.25f + tone * 0.50f);
            vs.lp += hpCut * (raw - vs.lp);
            vs.hp = raw - vs.lp;
            sample = vs.hp * static_cast<float>(vs.env) * (isOpen ? 0.92f : 0.88f);
            break;
        }
        case 5: // EFM-PC: 2-op FM percussion / rim / tom / metallic hit
        default:
        {
            const double baseFreq = 90.0 + pitch * 520.0;
            const double modRatio = 1.0 + std::floor(tone * 5.0) * 0.73 + tone * 0.41;
            const double fmDecay  = 0.020 + decay * 0.22;
            const double aDecay   = 0.045 + decay * 0.68;

            vs.pitchEnv *= std::exp(-dt / fmDecay);
            vs.env      *= std::exp(-dt / aDecay);

            const double carFreq = baseFreq + baseFreq * 1.4 * vs.pitchEnv * (0.4 + tone * 0.6);
            const double modFreq = carFreq * modRatio;
            vs.phase  += carFreq * dt;
            vs.phase2 += modFreq * dt;
            if (vs.phase >= 1.0)  vs.phase -= 1.0;
            if (vs.phase2 >= 1.0) vs.phase2 -= 1.0;

            const double modIndex = (0.8 + tone * 6.5) * vs.pitchEnv;
            const double modSig = std::sin(vs.phase2 * kTwoPi) * modIndex;
            sample = static_cast<float>(std::sin(vs.phase * kTwoPi + modSig) * vs.env);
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

    if (drive > 0.01f)
        sample = softClip(sample * (1.0f + drive * 6.0f)) / (1.0f + drive * 0.35f);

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

    const float crush  = pCrush->load();
    const float mDrive = pDrive->load();
    const float mTone  = pTone->load();
    const float master = pMaster->load();

    // Sample-rate & bit-depth crush parameters (authentic 12-bit/lo-fi MD vibe)
    const double holdSamples = 1.0 + crush * 14.0;
    const float bitSteps = std::pow(2.0f, 16.0f - crush * 12.0f); // 16-bit down to 4-bit
    const float lpAlpha  = juce::jlimit(0.06f, 1.0f, 0.08f + mTone * mTone * 0.92f);
    const float driveGain = 1.0f + mDrive * 4.5f;

    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;

    auto mapMidiNoteToVoice = [](int note) -> int
    {
        for (int v = 0; v < numVoices; ++v)
            if (defaultNotes[v] == note)
                return v;
        // Friendly fallback: wrap other notes into the 6 machines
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
            if (vp.mute->load() > 0.5f)
            {
                // Still advance envelope so unmuting later is clean
                (void) renderVoiceSample(v, currentSampleRate);
                continue;
            }
            const float sig = renderVoiceSample(v, currentSampleRate) * vp.level->load();
            const float pan = juce::jlimit(-1.0f, 1.0f, vp.pan->load());
            const float angle = (pan + 1.0f) * 0.7853981633974483f; // pi/4
            sumL += sig * std::cos(angle);
            sumR += sig * std::sin(angle);
        }

        // Global Machinedrum Master Grit (crush + drive + tone)
        if (crush > 0.01f)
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

        if (mDrive > 0.01f)
        {
            sumL = softClip(sumL * driveGain) / (1.0f + mDrive * 0.25f);
            sumR = softClip(sumR * driveGain) / (1.0f + mDrive * 0.25f);
        }

        masterLpL += lpAlpha * (sumL - masterLpL);
        masterLpR += lpAlpha * (sumR - masterLpR);

        const float finL = masterLpL * master;
        const float finR = masterLpR * master;

        outL[s] = finL;
        if (outR != nullptr)
            outR[s] = finR;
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
