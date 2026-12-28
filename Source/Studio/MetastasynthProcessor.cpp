#include "MetastasynthProcessor.h"
#include "MetastasynthEditor.h"
#include "CoreInstruments.h"
#include <cmath>

namespace studio::metastasynth
{
namespace
{
constexpr double kTwoPi = 6.28318530717958647692;
constexpr double kPi    = 3.14159265358979323846;

inline float polyBlep(double t, double dt) noexcept
{
    if (t < dt)
    {
        const double x = t / dt;
        return static_cast<float>(x + x - x * x - 1.0);
    }
    if (t > 1.0 - dt)
    {
        const double x = (t - 1.0) / dt;
        return static_cast<float>(x * x + x + x + 1.0);
    }
    return 0.0f;
}

inline float renderOsc(int wave, double phase, double dt) noexcept
{
    switch (wave)
    {
        case 0: // Sine
            return static_cast<float>(std::sin(phase * kTwoPi));
        case 1: // Triangle
            return static_cast<float>(phase < 0.5 ? (4.0 * phase - 1.0) : (3.0 - 4.0 * phase));
        case 2: // PolyBLEP Saw
            return static_cast<float>(2.0 * phase - 1.0) - polyBlep(phase, dt);
        case 3: // PolyBLEP Square
        default:
        {
            float v = phase < 0.5 ? 1.0f : -1.0f;
            v += polyBlep(phase, dt);
            double p2 = phase + 0.5;
            if (p2 >= 1.0) p2 -= 1.0;
            v -= polyBlep(p2, dt);
            return v;
        }
    }
}

inline float cleanLimit(float x) noexcept
{
    const float ax = std::abs(x);
    if (ax <= 0.85f)
        return x;
    const float over = ax - 0.85f;
    const float limited = 0.85f + 0.15f * std::tanh(over / 0.15f);
    return x < 0.0f ? -limited : limited;
}

struct SynthPreset
{
    const char* name;
    int oscAWave, oscBWave, oscBOct;
    float oscBDet, oscMix;
    int filtType;
    float cutoff, res, filtEnv, pitchEnv;
    float ampA, ampD, ampS, ampR;
    float modA, modD, modS, modR;
    int lfoWave;
    float lfoRate, lfoPitch, lfoFilt, lfoAmp;
    bool chorusOn;
    float chorusLvl;
    bool reverbOn;
    float reverbLvl;
    float master;
};

static const SynthPreset kPresets[MetastasynthProcessor::numPresets] = {
    {
        "Init Saw",
        2, 2, 0,   7.0f, 0.45f,
        0, 6200.0f, 0.18f, 0.25f, 0.0f,
        0.008f, 0.25f, 0.78f, 0.22f,
        0.010f, 0.30f, 0.20f, 0.20f,
        0, 2.2f, 0.0f, 0.0f, 0.0f,
        false, 0.25f, false, 0.20f, 0.72f
    },
    {
        "Warm Pad",
        2, 1, 0,  14.0f, 0.55f,
        0, 1450.0f, 0.24f, 0.38f, 0.0f,
        0.420f, 0.85f, 0.82f, 1.15f,
        0.550f, 1.10f, 0.45f, 0.90f,
        0, 0.45f, 0.12f, 0.22f, 0.08f,
        true, 0.48f, true, 0.46f, 0.68f
    },
    {
        "Acid Lead",
        2, 3, -1,  4.0f, 0.32f,
        0, 680.0f, 0.74f, 0.78f, 0.0f,
        0.003f, 0.16f, 0.42f, 0.12f,
        0.003f, 0.18f, 0.12f, 0.10f,
        0, 5.5f, 0.08f, 0.10f, 0.0f,
        false, 0.18f, true, 0.18f, 0.70f
    },
    {
        "Sub Bass",
        0, 1, -1,  2.0f, 0.28f,
        0, 380.0f, 0.12f, 0.35f, 6.0f,
        0.004f, 0.20f, 0.75f, 0.14f,
        0.002f, 0.09f, 0.00f, 0.08f,
        0, 1.0f, 0.0f, 0.0f, 0.0f,
        false, 0.0f, false, 0.0f, 0.84f
    },
    {
        "Glass Pluck",
        1, 0, 1,   9.0f, 0.58f,
        0, 2600.0f, 0.32f, 0.58f, 0.0f,
        0.002f, 0.34f, 0.08f, 0.36f,
        0.002f, 0.26f, 0.05f, 0.28f,
        0, 3.2f, 0.05f, 0.10f, 0.0f,
        true, 0.34f, true, 0.38f, 0.74f
    },
    {
        "Dream Chorus",
        2, 3, 1,  18.0f, 0.46f,
        0, 2100.0f, 0.28f, 0.44f, 0.0f,
        0.180f, 0.65f, 0.76f, 0.95f,
        0.240f, 0.80f, 0.30f, 0.75f,
        1, 0.75f, 0.15f, 0.26f, 0.10f,
        true, 0.62f, true, 0.52f, 0.66f
    }
};
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout MetastasynthProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    StringArray oscWaves { "Sine", "Triangle", "Saw", "Square" };
    StringArray filtTypes { "Low-Pass", "High-Pass", "Band-Pass" };
    StringArray lfoWaves { "Sine", "Triangle", "Saw", "Square", "S&H" };

    const auto& d = kPresets[0];

    p.push_back(std::make_unique<AudioParameterChoice>(ParameterID { "oscA_wave", 1 }, "Osc A Wave", oscWaves, d.oscAWave));
    p.push_back(std::make_unique<AudioParameterChoice>(ParameterID { "oscB_wave", 1 }, "Osc B Wave", oscWaves, d.oscBWave));
    p.push_back(std::make_unique<AudioParameterInt>(ParameterID { "oscB_oct", 1 }, "B Octave", -2, 2, d.oscBOct));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "oscB_det", 1 }, "B Detune",
        NormalisableRange<float>(-50.0f, 50.0f, 0.1f), d.oscBDet));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "osc_mix", 1 }, "Osc Mix",
        NormalisableRange<float>(0.0f, 1.0f), d.oscMix));

    p.push_back(std::make_unique<AudioParameterChoice>(ParameterID { "filt_type", 1 }, "Filter Type", filtTypes, d.filtType));
    auto cutRange = NormalisableRange<float>(40.0f, 18000.0f, 1.0f, 0.30f);
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "cutoff", 1 }, "Cutoff", cutRange, d.cutoff));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "resonance", 1 }, "Resonance",
        NormalisableRange<float>(0.0f, 0.94f), d.res));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "filt_env", 1 }, "Filt Env",
        NormalisableRange<float>(-1.0f, 1.0f), d.filtEnv));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "pitch_env", 1 }, "Pitch Env",
        NormalisableRange<float>(-24.0f, 24.0f, 0.1f), d.pitchEnv));

    auto envTime = NormalisableRange<float>(0.001f, 3.0f, 0.001f, 0.35f);
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "amp_a", 1 }, "Amp Attack", envTime, d.ampA));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "amp_d", 1 }, "Amp Decay", envTime, d.ampD));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "amp_s", 1 }, "Amp Sustain",
        NormalisableRange<float>(0.0f, 1.0f), d.ampS));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "amp_r", 1 }, "Amp Release", envTime, d.ampR));

    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "mod_a", 1 }, "Mod Attack", envTime, d.modA));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "mod_d", 1 }, "Mod Decay", envTime, d.modD));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "mod_s", 1 }, "Mod Sustain",
        NormalisableRange<float>(0.0f, 1.0f), d.modS));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "mod_r", 1 }, "Mod Release", envTime, d.modR));

    p.push_back(std::make_unique<AudioParameterChoice>(ParameterID { "lfo_wave", 1 }, "LFO Wave", lfoWaves, d.lfoWave));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "lfo_rate", 1 }, "LFO Rate",
        NormalisableRange<float>(0.05f, 20.0f, 0.01f, 0.38f), d.lfoRate));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "lfo_pitch", 1 }, "LFO Pitch",
        NormalisableRange<float>(0.0f, 12.0f, 0.01f), d.lfoPitch));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "lfo_filt", 1 }, "LFO Filt",
        NormalisableRange<float>(0.0f, 1.0f), d.lfoFilt));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "lfo_amp", 1 }, "LFO Amp",
        NormalisableRange<float>(0.0f, 1.0f), d.lfoAmp));

    p.push_back(std::make_unique<AudioParameterBool>(ParameterID { "chorus_on", 1 }, "Chorus", d.chorusOn));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "chorus_lvl", 1 }, "Chorus Level",
        NormalisableRange<float>(0.0f, 1.0f), d.chorusLvl));
    p.push_back(std::make_unique<AudioParameterBool>(ParameterID { "reverb_on", 1 }, "Reverb", d.reverbOn));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "reverb_lvl", 1 }, "Reverb Level",
        NormalisableRange<float>(0.0f, 1.0f), d.reverbLvl));
    p.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "master", 1 }, "Master",
        NormalisableRange<float>(0.0f, 1.5f), d.master));

    return { std::make_move_iterator(p.begin()), std::make_move_iterator(p.end()) };
}

MetastasynthProcessor::MetastasynthProcessor()
    : AudioPluginInstance(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "FKS_METASTASYNTH_STATE", createLayout())
{
    pOscAWave  = apvts.getRawParameterValue("oscA_wave");
    pOscBWave  = apvts.getRawParameterValue("oscB_wave");
    pOscBOct   = apvts.getRawParameterValue("oscB_oct");
    pOscBDet   = apvts.getRawParameterValue("oscB_det");
    pOscMix    = apvts.getRawParameterValue("osc_mix");
    pFiltType  = apvts.getRawParameterValue("filt_type");
    pCutoff    = apvts.getRawParameterValue("cutoff");
    pRes       = apvts.getRawParameterValue("resonance");
    pFiltEnv   = apvts.getRawParameterValue("filt_env");
    pPitchEnv  = apvts.getRawParameterValue("pitch_env");
    pAmpA      = apvts.getRawParameterValue("amp_a");
    pAmpD      = apvts.getRawParameterValue("amp_d");
    pAmpS      = apvts.getRawParameterValue("amp_s");
    pAmpR      = apvts.getRawParameterValue("amp_r");
    pModA      = apvts.getRawParameterValue("mod_a");
    pModD      = apvts.getRawParameterValue("mod_d");
    pModS      = apvts.getRawParameterValue("mod_s");
    pModR      = apvts.getRawParameterValue("mod_r");
    pLfoWave   = apvts.getRawParameterValue("lfo_wave");
    pLfoRate   = apvts.getRawParameterValue("lfo_rate");
    pLfoPitch  = apvts.getRawParameterValue("lfo_pitch");
    pLfoFilt   = apvts.getRawParameterValue("lfo_filt");
    pLfoAmp    = apvts.getRawParameterValue("lfo_amp");
    pChorusOn  = apvts.getRawParameterValue("chorus_on");
    pChorusLvl = apvts.getRawParameterValue("chorus_lvl");
    pReverbOn  = apvts.getRawParameterValue("reverb_on");
    pReverbLvl = apvts.getRawParameterValue("reverb_lvl");
    pMaster    = apvts.getRawParameterValue("master");
}

void MetastasynthProcessor::fillInPluginDescription(juce::PluginDescription& desc) const
{
    if (const auto* info = findCoreInstrument("core.metastasynth"))
    {
        desc = makeCoreInstrumentDescription(*info);
        return;
    }
    desc.name = "Metastasynth";
    desc.descriptiveName = "12-voice polyphonic dual-oscillator synth with TPT filter, LFO, Chorus, and Reverb";
    desc.pluginFormatName = coreInstrumentFormatName;
    desc.category = "Synths";
    desc.manufacturerName = coreInstrumentManufacturer;
    desc.version = "1.0.0";
    desc.fileOrIdentifier = "core.metastasynth";
    desc.uniqueId = 0x464B5304;
    desc.deprecatedUid = 0x464B5304;
    desc.isInstrument = true;
    desc.numInputChannels = 0;
    desc.numOutputChannels = 2;
}

void MetastasynthProcessor::prepareToPlay(double sampleRate, int)
{
    currentSampleRate = sampleRate > 1000.0 ? sampleRate : 44100.0;
    for (auto& v : voices)
    {
        v.active = false;
        v.midiNote = -1;
        v.ampEnv.reset();
        v.modEnv.reset();
        v.ic1eq = v.ic2eq = 0.0f;
    }
    chorusL.fill(0.0f);
    chorusR.fill(0.0f);
    chorusWritePos = 0;
    chorusPhase = 0.0;
    reverb.setSampleRate(currentSampleRate);
    reverb.reset();
    reverbParams.roomSize = 0.62f;
    reverbParams.damping = 0.48f;
    reverbParams.width = 0.90f;
    reverbParams.freezeMode = 0.0f;
    reverb.setParameters(reverbParams);
}

bool MetastasynthProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

const juce::String MetastasynthProcessor::getProgramName(int index)
{
    return kPresets[juce::jlimit(0, numPresets - 1, index)].name;
}

void MetastasynthProcessor::applyPreset(int presetIndex)
{
    const int idx = juce::jlimit(0, numPresets - 1, presetIndex);
    currentPreset.store(idx);
    const auto& pr = kPresets[idx];

    auto setP = [this](const juce::String& id, float v)
    {
        if (auto* param = apvts.getParameter(id))
            param->setValueNotifyingHost(param->convertTo0to1(v));
    };

    setP("oscA_wave",  static_cast<float>(pr.oscAWave));
    setP("oscB_wave",  static_cast<float>(pr.oscBWave));
    setP("oscB_oct",   static_cast<float>(pr.oscBOct));
    setP("oscB_det",   pr.oscBDet);
    setP("osc_mix",    pr.oscMix);
    setP("filt_type",  static_cast<float>(pr.filtType));
    setP("cutoff",     pr.cutoff);
    setP("resonance",  pr.res);
    setP("filt_env",   pr.filtEnv);
    setP("pitch_env",  pr.pitchEnv);
    setP("amp_a",      pr.ampA);
    setP("amp_d",      pr.ampD);
    setP("amp_s",      pr.ampS);
    setP("amp_r",      pr.ampR);
    setP("mod_a",      pr.modA);
    setP("mod_d",      pr.modD);
    setP("mod_s",      pr.modS);
    setP("mod_r",      pr.modR);
    setP("lfo_wave",   static_cast<float>(pr.lfoWave));
    setP("lfo_rate",   pr.lfoRate);
    setP("lfo_pitch",  pr.lfoPitch);
    setP("lfo_filt",   pr.lfoFilt);
    setP("lfo_amp",    pr.lfoAmp);
    setP("chorus_on",  pr.chorusOn ? 1.0f : 0.0f);
    setP("chorus_lvl", pr.chorusLvl);
    setP("reverb_on",  pr.reverbOn ? 1.0f : 0.0f);
    setP("reverb_lvl", pr.reverbLvl);
    setP("master",     pr.master);
}

void MetastasynthProcessor::randomizePatch()
{
    auto& rng = juce::Random::getSystemRandom();
    auto setP = [this](const juce::String& id, float v)
    {
        if (auto* param = apvts.getParameter(id))
            param->setValueNotifyingHost(param->convertTo0to1(v));
    };
    auto rr = [&rng](float lo, float hi) { return lo + rng.nextFloat() * (hi - lo); };

    setP("oscA_wave",  static_cast<float>(rng.nextInt(4)));
    setP("oscB_wave",  static_cast<float>(rng.nextInt(4)));
    setP("oscB_oct",   static_cast<float>(rng.nextInt(3) - 1));
    setP("oscB_det",   rr(-20.0f, 20.0f));
    setP("osc_mix",    rr(0.15f, 0.85f));
    setP("filt_type",  0.0f);
    setP("cutoff",     rr(400.0f, 9000.0f));
    setP("resonance",  rr(0.08f, 0.65f));
    setP("filt_env",   rr(-0.3f, 0.75f));
    setP("pitch_env",  rr(0.0f, 2.0f));
    setP("amp_a",      rr(0.004f, 0.35f));
    setP("amp_d",      rr(0.10f, 0.70f));
    setP("amp_s",      rr(0.20f, 0.90f));
    setP("amp_r",      rr(0.10f, 0.85f));
    setP("mod_a",      rr(0.004f, 0.30f));
    setP("mod_d",      rr(0.08f, 0.65f));
    setP("mod_s",      rr(0.05f, 0.60f));
    setP("mod_r",      rr(0.08f, 0.60f));
    setP("lfo_wave",   static_cast<float>(rng.nextInt(4)));
    setP("lfo_rate",   rr(0.3f, 6.0f));
    setP("lfo_pitch",  rr(0.0f, 0.25f));
    setP("lfo_filt",   rr(0.0f, 0.35f));
    setP("lfo_amp",    rr(0.0f, 0.15f));
    setP("chorus_on",  rng.nextBool() ? 1.0f : 0.0f);
    setP("chorus_lvl", rr(0.15f, 0.55f));
    setP("reverb_on",  rng.nextBool() ? 1.0f : 0.0f);
    setP("reverb_lvl", rr(0.15f, 0.48f));
}

void MetastasynthProcessor::triggerUiNoteOn(int midiNote, float velocity01)
{
    pendingUiVel.store(juce::jlimit(0.05f, 1.0f, velocity01), std::memory_order_relaxed);
    pendingUiNoteOn.store(juce::jlimit(0, 127, midiNote), std::memory_order_relaxed);
}

void MetastasynthProcessor::triggerUiNoteOff(int midiNote)
{
    pendingUiNoteOff.store(juce::jlimit(0, 127, midiNote), std::memory_order_relaxed);
}

void MetastasynthProcessor::noteOn(int midiNote, float velocity01)
{
    int targetIdx = -1;
    // Reuse same note if already playing
    for (int i = 0; i < maxVoices; ++i)
    {
        if (voices[static_cast<size_t>(i)].active && voices[static_cast<size_t>(i)].midiNote == midiNote)
        {
            targetIdx = i;
            break;
        }
    }
    // Otherwise pick first inactive voice
    if (targetIdx < 0)
    {
        for (int i = 0; i < maxVoices; ++i)
        {
            if (!voices[static_cast<size_t>(i)].active)
            {
                targetIdx = i;
                break;
            }
        }
    }
    // Otherwise steal oldest voice
    if (targetIdx < 0)
    {
        targetIdx = 0;
        uint64_t oldest = voices[0].ageOrder;
        for (int i = 1; i < maxVoices; ++i)
        {
            if (voices[static_cast<size_t>(i)].ageOrder < oldest)
            {
                oldest = voices[static_cast<size_t>(i)].ageOrder;
                targetIdx = i;
            }
        }
    }

    auto& v = voices[static_cast<size_t>(targetIdx)];
    v.active = true;
    v.midiNote = midiNote;
    v.velocity = juce::jlimit(0.05f, 1.0f, velocity01);
    v.ageOrder = ++noteCounter;
    v.phaseA = 0.0;
    v.phaseB = 0.0;
    v.ic1eq = v.ic2eq = 0.0f;
    v.ampEnv.noteOn();
    v.modEnv.noteOn();
}

void MetastasynthProcessor::noteOff(int midiNote)
{
    for (auto& v : voices)
    {
        if (v.active && v.midiNote == midiNote)
        {
            v.ampEnv.noteOff();
            v.modEnv.noteOff();
        }
    }
}

void MetastasynthProcessor::allNotesOff()
{
    for (auto& v : voices)
    {
        v.ampEnv.noteOff();
        v.modEnv.noteOff();
    }
}

void MetastasynthProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() < 1)
        return;

    const int uiOff = pendingUiNoteOff.exchange(-1, std::memory_order_relaxed);
    if (uiOff >= 0) noteOff(uiOff);
    const int uiOn = pendingUiNoteOn.exchange(-1, std::memory_order_relaxed);
    if (uiOn >= 0) noteOn(uiOn, pendingUiVel.load(std::memory_order_relaxed));

    const int oscAWave  = static_cast<int>(std::lround(pOscAWave->load()));
    const int oscBWave  = static_cast<int>(std::lround(pOscBWave->load()));
    const int oscBOct   = static_cast<int>(std::lround(pOscBOct->load()));
    const float oscBDet = pOscBDet->load();
    const float oscMix  = pOscMix->load();
    const int filtType  = static_cast<int>(std::lround(pFiltType->load()));
    const float baseCut = pCutoff->load();
    const float res     = juce::jlimit(0.0f, 0.94f, pRes->load());
    const float filtEnv = pFiltEnv->load();
    const float pEnvAmt = pPitchEnv->load();
    const float ampA    = pAmpA->load();
    const float ampD    = pAmpD->load();
    const float ampS    = pAmpS->load();
    const float ampR    = pAmpR->load();
    const float modA    = pModA->load();
    const float modD    = pModD->load();
    const float modS    = pModS->load();
    const float modR    = pModR->load();
    const int lfoWave   = static_cast<int>(std::lround(pLfoWave->load()));
    const float lfoRate = pLfoRate->load();
    const float lfoP    = pLfoPitch->load();
    const float lfoF    = pLfoFilt->load();
    const float lfoA    = pLfoAmp->load();
    const bool chOn     = pChorusOn->load() > 0.5f;
    const float chLvl   = pChorusLvl->load();
    const bool rvOn     = pReverbOn->load() > 0.5f;
    const float rvLvl   = pReverbLvl->load();
    const float master  = pMaster->load();

    const float k = 2.0f - 2.0f * res * 0.94f;
    const double detRatio = std::pow(2.0, (static_cast<double>(oscBOct) * 12.0 + static_cast<double>(oscBDet) * 0.01) / 12.0);
    const double sr = currentSampleRate;
    const double invSr = 1.0 / sr;

    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;

    auto midiIt = midi.cbegin();
    const auto midiEnd = midi.cend();

    for (int s = 0; s < numSamples; ++s)
    {
        while (midiIt != midiEnd && (*midiIt).samplePosition <= s)
        {
            const auto msg = (*midiIt).getMessage();
            if (msg.isNoteOn() && msg.getVelocity() > 0)
                noteOn(msg.getNoteNumber(), msg.getFloatVelocity());
            else if (msg.isNoteOff() || (msg.isNoteOn() && msg.getVelocity() == 0))
                noteOff(msg.getNoteNumber());
            else if (msg.isAllNotesOff() || msg.isAllSoundOff())
                allNotesOff();
            ++midiIt;
        }

        // Advance global LFO
        const double prevLfoPhase = lfoPhase;
        lfoPhase += static_cast<double>(lfoRate) * invSr;
        if (lfoPhase >= 1.0)
        {
            lfoPhase -= 1.0;
            uint32_t x = rngState;
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            rngState = x;
            lfoShValue = static_cast<float>(static_cast<int32_t>(x)) * (1.0f / 2147483648.0f);
        }
        float lfo = 0.0f;
        switch (lfoWave)
        {
            case 0: lfo = static_cast<float>(std::sin(lfoPhase * kTwoPi)); break;
            case 1: lfo = static_cast<float>(lfoPhase < 0.5 ? (4.0 * lfoPhase - 1.0) : (3.0 - 4.0 * lfoPhase)); break;
            case 2: lfo = static_cast<float>(2.0 * lfoPhase - 1.0); break;
            case 3: lfo = lfoPhase < 0.5 ? 1.0f : -1.0f; break;
            case 4:
            default:
                juce::ignoreUnused(prevLfoPhase);
                lfo = lfoShValue;
                break;
        }

        const float ampLfoMul = 1.0f - lfoA * 0.45f * (0.5f - 0.5f * lfo);
        float sum = 0.0f;

        for (auto& v : voices)
        {
            if (!v.active)
                continue;

            const float aEnv = v.ampEnv.next(ampA, ampD, ampS, ampR, sr);
            const float mEnv = v.modEnv.next(modA, modD, modS, modR, sr);
            if (v.ampEnv.stage == AdsrState::Stage::idle)
            {
                v.active = false;
                continue;
            }

            const double semiShift = static_cast<double>(pEnvAmt * mEnv + lfoP * lfo);
            const double freqA = 440.0 * std::pow(2.0, (static_cast<double>(v.midiNote - 69) + semiShift) / 12.0);
            const double freqB = freqA * detRatio;
            const double dtA = juce::jlimit(1.0e-6, 0.45, freqA * invSr);
            const double dtB = juce::jlimit(1.0e-6, 0.45, freqB * invSr);

            v.phaseA += dtA; if (v.phaseA >= 1.0) v.phaseA -= 1.0;
            v.phaseB += dtB; if (v.phaseB >= 1.0) v.phaseB -= 1.0;

            const float sA = renderOsc(oscAWave, v.phaseA, dtA);
            const float sB = renderOsc(oscBWave, v.phaseB, dtB);
            const float raw = (sA * (1.0f - oscMix) + sB * oscMix) * 0.35f;

            // TPT SVF Filter with envelope + LFO modulation
            const float modOct = filtEnv * mEnv * 4.5f + lfoF * lfo * 3.0f;
            const float cutHz = juce::jlimit(40.0f, static_cast<float>(sr * 0.44),
                                             baseCut * std::pow(2.0f, modOct));
            const float g = std::tan(static_cast<float>(kPi) * cutHz * static_cast<float>(invSr));
            const float a1 = 1.0f / (1.0f + g * (g + k));
            const float a2 = g * a1;
            const float a3 = g * a2;
            const float v3 = raw - v.ic2eq;
            const float v1 = a1 * v.ic1eq + a2 * v3;
            const float v2 = v.ic2eq + a2 * v.ic1eq + a3 * v3;
            v.ic1eq = 2.0f * v1 - v.ic1eq;
            v.ic2eq = 2.0f * v2 - v.ic2eq;

            float filtOut = v2; // LP
            if (filtType == 1) filtOut = raw - k * v1 - v2; // HP
            else if (filtType == 2) filtOut = v1;           // BP

            sum += filtOut * aEnv * v.velocity * ampLfoMul;
        }

        float sigL = sum;
        float sigR = sum;

        // Stereo Chorus
        if (chOn && chLvl > 0.005f)
        {
            chorusPhase += 0.85 * invSr;
            if (chorusPhase >= 1.0) chorusPhase -= 1.0;
            const float lfoL = static_cast<float>(std::sin(chorusPhase * kTwoPi));
            const float lfoR = static_cast<float>(std::cos(chorusPhase * kTwoPi));

            const float delayBase = static_cast<float>(0.014 * sr);
            const float depth = static_cast<float>(0.004 * sr);

            auto readDelay = [](const std::array<float, chorusBufSize>& buf, int wp, float dSamp) -> float
            {
                float rp = static_cast<float>(wp) - dSamp;
                while (rp < 0.0f) rp += static_cast<float>(chorusBufSize);
                const int i0 = static_cast<int>(rp) % chorusBufSize;
                const int i1 = (i0 + 1) % chorusBufSize;
                const float frac = rp - std::floor(rp);
                return buf[static_cast<size_t>(i0)] * (1.0f - frac) + buf[static_cast<size_t>(i1)] * frac;
            };

            chorusL[static_cast<size_t>(chorusWritePos)] = sigL;
            chorusR[static_cast<size_t>(chorusWritePos)] = sigR;
            const float wetL = readDelay(chorusL, chorusWritePos, delayBase + lfoL * depth);
            const float wetR = readDelay(chorusR, chorusWritePos, delayBase + lfoR * depth);
            chorusWritePos = (chorusWritePos + 1) % chorusBufSize;

            sigL = sigL * (1.0f - chLvl * 0.4f) + wetL * chLvl * 0.6f;
            sigR = sigR * (1.0f - chLvl * 0.4f) + wetR * chLvl * 0.6f;
        }

        outL[s] = sigL;
        if (outR != nullptr) outR[s] = sigR;
    }

    // Stereo Reverb
    if (rvOn && rvLvl > 0.005f)
    {
        reverbParams.wetLevel = rvLvl * 0.65f;
        reverbParams.dryLevel = 1.0f - rvLvl * 0.25f;
        reverb.setParameters(reverbParams);
        if (outR != nullptr)
            reverb.processStereo(outL, outR, numSamples);
        else
            reverb.processMono(outL, numSamples);
    }

    // Master gain + transparent safety ceiling
    for (int s = 0; s < numSamples; ++s)
    {
        outL[s] = cleanLimit(outL[s] * master);
        if (outR != nullptr)
            outR[s] = cleanLimit(outR[s] * master);
    }
}

juce::AudioProcessorEditor* MetastasynthProcessor::createEditor()
{
    return createMetastasynthEditor(*this);
}

void MetastasynthProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void MetastasynthProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType()))
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
}
} // namespace studio::metastasynth
