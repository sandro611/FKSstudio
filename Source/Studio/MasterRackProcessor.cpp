#include "MasterRackProcessor.h"
#include "MasterRackEditor.h"
#include "CoreEffects.h"
#include <cmath>
#include <algorithm>

namespace studio::masterrack
{
namespace
{
inline float loadParam(const juce::AudioProcessorValueTreeState& apvts, const char* id, float fallback) noexcept
{
    if (auto* v = apvts.getRawParameterValue(id))
        return v->load(std::memory_order_relaxed);
    return fallback;
}

inline bool loadBool(const juce::AudioProcessorValueTreeState& apvts, const char* id, bool fallback) noexcept
{
    return loadParam(apvts, id, fallback ? 1.0f : 0.0f) >= 0.5f;
}

inline int loadInt(const juce::AudioProcessorValueTreeState& apvts, const char* id, int fallback) noexcept
{
    return static_cast<int>(std::lround(loadParam(apvts, id, static_cast<float>(fallback))));
}

inline float dbToLin(float db) noexcept
{
    return std::pow(10.0f, db * 0.05f);
}

inline float linToDb(float lin) noexcept
{
    return 20.0f * std::log10(std::max(1.0e-6f, lin));
}

// Catmull-Rom cubic Hermite evaluation at fractional t in [0, 1] between x1 and x2.
inline float hermite4(float x0, float x1, float x2, float x3, float t) noexcept
{
    const float c0 = x1;
    const float c1 = 0.5f * (x2 - x0);
    const float c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
    const float c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

static const CoreEffectInfo kMasterRackInfo {
    "core_masterrack",
    "MasterRack",
    "Multi-Effects",
    "1-2-3 mastering desk: Volume & Foundation tilt, calibrated Tone Stack, Resonance Cuts, De-Esser, THD, 4-mode Bus Comp, M/S Mono Maker & Enhance, 4x True-Peak Limiter with Turbo, ITU LUFS-S/I metering, and A/B loudness match.",
    0x464B0509
};
} // namespace

MasterRackAudioProcessor::MasterRackAudioProcessor()
    : juce::AudioPluginInstance(BusesProperties()
                                    .withInput("Input", juce::AudioChannelSet::stereo(), true)
                                    .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "MASTER_RACK_STATE", createParameterLayout())
{
    for (auto& g : bandGrDb)
        g.store(0.0f, std::memory_order_relaxed);
}

void MasterRackAudioProcessor::fillInPluginDescription(juce::PluginDescription& desc) const
{
    desc = makeCoreEffectDescription(kMasterRackInfo);
}

bool MasterRackAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

MasterRackAudioProcessor::APVTS::ParameterLayout MasterRackAudioProcessor::createParameterLayout()
{
    using APF = juce::AudioParameterFloat;
    using APB = juce::AudioParameterBool;
    using APC = juce::AudioParameterChoice;
    using PID = juce::ParameterID;
    using Range = juce::NormalisableRange<float>;

    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    // Reference controls
    p.push_back(std::make_unique<APB>(PID { "bypass", 1 }, "Bypass", false));
    p.push_back(std::make_unique<APB>(PID { "bypassMatch", 1 }, "A/B Match", true));
    p.push_back(std::make_unique<APB>(PID { "monoCheck", 1 }, "Mono Check", false));

    // 1. Input Volume, Foundation Tilt EQ & THD
    p.push_back(std::make_unique<APF>(PID { "inVolumeDb", 1 }, "Volume", Range(-12.0f, 18.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "foundation", 1 }, "Foundation", Range(-100.0f, 100.0f, 1.0f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "thdAmount", 1 }, "THD", Range(0.0f, 100.0f, 1.0f), 12.0f));

    // 2. Calibrated Tone Stack (Bass/Mid/Treble +-3 dB, Presence +-6 dB)
    p.push_back(std::make_unique<APF>(PID { "toneBassDb", 1 }, "Bass", Range(-3.0f, 3.0f, 0.05f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "toneMidDb", 1 }, "Mid", Range(-3.0f, 3.0f, 0.05f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "toneTrebleDb", 1 }, "Treble", Range(-3.0f, 3.0f, 0.05f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "tonePresDb", 1 }, "Presence", Range(-6.0f, 6.0f, 0.1f), 0.0f));

    // 3. Resonance Filters, De-Esser & M/S
    p.push_back(std::make_unique<APC>(PID { "resLowMode", 1 }, "Low Res",
                                      juce::StringArray { "Off", "160 Hz", "315 Hz" }, 0));
    p.push_back(std::make_unique<APC>(PID { "resHighMode", 1 }, "High Res",
                                      juce::StringArray { "Off", "3.15 kHz", "6.67 kHz" }, 0));
    p.push_back(std::make_unique<APF>(PID { "deEsser", 1 }, "De-Esser", Range(0.0f, 100.0f, 1.0f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "monoBelowHz", 1 }, "Mono Maker", Range(20.0f, 300.0f, 1.0f, 0.5f), 110.0f));
    p.push_back(std::make_unique<APF>(PID { "stereoEnhance", 1 }, "Stereo Enhance", Range(0.0f, 100.0f, 1.0f), 0.0f));

    // 4. 4-Mode Bus Glue Compressor (1=Firm .. 4=Soft, Link, 86-100% Mix)
    p.push_back(std::make_unique<APB>(PID { "glueOn", 1 }, "Comp On", true));
    p.push_back(std::make_unique<APC>(PID { "compMode", 1 }, "Comp Mode",
                                      juce::StringArray { "Mode 1 (Firm)", "Mode 2 (Balanced)", "Mode 3 (Gentle)", "Mode 4 (Soft)" }, 1));
    p.push_back(std::make_unique<APB>(PID { "compLink", 1 }, "Comp Link", true));
    p.push_back(std::make_unique<APF>(PID { "compMix", 1 }, "Comp Mix", Range(86.0f, 100.0f, 0.5f), 93.0f));

    // 5. 4x True-Peak Look-Ahead Brickwall Limiter + Turbo
    p.push_back(std::make_unique<APB>(PID { "limOn", 1 }, "Limiter On", true));
    p.push_back(std::make_unique<APB>(PID { "limTurbo", 1 }, "Turbo", false));
    p.push_back(std::make_unique<APF>(PID { "limCeilingDb", 1 }, "Ceiling", Range(-6.0f, -0.1f, 0.05f), -1.0f));
    p.push_back(std::make_unique<APF>(PID { "limReleaseMs", 1 }, "Release", Range(10.0f, 500.0f, 1.0f, 0.5f), 90.0f));

    // Legacy IDs kept registered so older .fks project states deserialize cleanly
    p.push_back(std::make_unique<APB>(PID { "subEqOn", 1 }, "Sub EQ On", true));
    p.push_back(std::make_unique<APF>(PID { "subHpfHz", 1 }, "HPF Freq", Range(20.0f, 200.0f, 1.0f, 0.45f), 28.0f));
    p.push_back(std::make_unique<APF>(PID { "subLpfHz", 1 }, "LPF Freq", Range(8000.0f, 22000.0f, 10.0f, 0.55f), 20000.0f));
    p.push_back(std::make_unique<APF>(PID { "subNotchHz", 1 }, "Cut Freq", Range(60.0f, 800.0f, 1.0f, 0.5f), 250.0f));
    p.push_back(std::make_unique<APF>(PID { "subNotchDb", 1 }, "Cut Gain", Range(-12.0f, 0.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "subNotchQ", 1 }, "Cut Q", Range(0.5f, 8.0f, 0.05f, 0.5f), 1.5f));
    p.push_back(std::make_unique<APB>(PID { "msEqOn", 1 }, "M/S EQ On", true));
    p.push_back(std::make_unique<APF>(PID { "msMidLowDb", 1 }, "Mid Low", Range(-6.0f, 6.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "msMidHighDb", 1 }, "Mid Presence", Range(-6.0f, 6.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "msSideAirDb", 1 }, "Side Air", Range(-6.0f, 6.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "msWidth", 1 }, "Stereo Width", Range(0.0f, 2.0f, 0.01f), 1.0f));
    p.push_back(std::make_unique<APF>(PID { "glueThreshDb", 1 }, "Glue Thresh", Range(-36.0f, 0.0f, 0.1f), -12.0f));
    p.push_back(std::make_unique<APF>(PID { "glueRatio", 1 }, "Glue Ratio", Range(1.2f, 10.0f, 0.1f), 2.0f));
    p.push_back(std::make_unique<APF>(PID { "glueAttackMs", 1 }, "Glue Attack", Range(0.5f, 100.0f, 0.5f, 0.45f), 18.0f));
    p.push_back(std::make_unique<APF>(PID { "glueReleaseMs", 1 }, "Glue Release", Range(20.0f, 800.0f, 1.0f, 0.5f), 180.0f));
    p.push_back(std::make_unique<APF>(PID { "glueMakeupDb", 1 }, "Glue Makeup", Range(0.0f, 12.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "glueMix", 1 }, "Glue Mix", Range(0.0f, 1.0f, 0.01f), 0.75f));
    p.push_back(std::make_unique<APF>(PID { "limDriveDb", 1 }, "Limiter Input", Range(0.0f, 18.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APB>(PID { "satOn", 1 }, "Tape Sat On", false));
    p.push_back(std::make_unique<APF>(PID { "satDriveDb", 1 }, "Sat Drive", Range(0.0f, 18.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "satWarmth", 1 }, "Sat Warmth", Range(0.0f, 1.0f, 0.01f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "satToneHz", 1 }, "Sat Tone", Range(2000.0f, 20000.0f, 10.0f, 0.5f), 14000.0f));
    p.push_back(std::make_unique<APF>(PID { "satMix", 1 }, "Sat Mix", Range(0.0f, 1.0f, 0.01f), 0.0f));
    p.push_back(std::make_unique<APB>(PID { "mbOn", 1 }, "Multiband On", false));
    p.push_back(std::make_unique<APF>(PID { "mbXover1", 1 }, "Crossover 1", Range(60.0f, 500.0f, 1.0f, 0.5f), 140.0f));
    p.push_back(std::make_unique<APF>(PID { "mbXover2", 1 }, "Crossover 2", Range(1000.0f, 8000.0f, 10.0f, 0.5f), 3500.0f));
    const char* bandIds[3] = { "Low", "Mid", "High" };
    for (int b = 0; b < 3; ++b)
    {
        const juce::String pre = juce::String("mb") + bandIds[b];
        const juce::String lbl = juce::String(bandIds[b]) + " ";
        p.push_back(std::make_unique<APB>(PID { pre + "Bypass", 1 }, lbl + "Bypass", false));
        p.push_back(std::make_unique<APF>(PID { pre + "ThreshDb", 1 }, lbl + "Thresh", Range(-36.0f, 0.0f, 0.1f), -10.0f));
        p.push_back(std::make_unique<APF>(PID { pre + "Ratio", 1 }, lbl + "Ratio", Range(1.2f, 8.0f, 0.1f), 2.0f));
        p.push_back(std::make_unique<APF>(PID { pre + "GainDb", 1 }, lbl + "Gain", Range(-6.0f, 6.0f, 0.1f), 0.0f));
    }

    return { p.begin(), p.end() };
}

void MasterRackAudioProcessor::resetAllDefaults()
{
    for (auto* param : getParameters())
    {
        if (param != nullptr)
            param->setValueNotifyingHost(param->getDefaultValue());
    }
    resetMeters();
}

void MasterRackAudioProcessor::resetMeters() noexcept
{
    resetMetersRequested.store(true, std::memory_order_relaxed);
    truePeakMaxHold.store(0.0f, std::memory_order_relaxed);
    integratedLufs.store(-70.0f, std::memory_order_relaxed);
    dynamicRangeDb.store(12.0f, std::memory_order_relaxed);
}

float MasterRackAudioProcessor::estimateTruePeak4x(float x0, float x1, float x2, float x3) noexcept
{
    float p = std::max(std::abs(x1), std::abs(x2));
    p = std::max(p, std::abs(hermite4(x0, x1, x2, x3, 0.25f)));
    p = std::max(p, std::abs(hermite4(x0, x1, x2, x3, 0.50f)));
    p = std::max(p, std::abs(hermite4(x0, x1, x2, x3, 0.75f)));
    return p;
}

void MasterRackAudioProcessor::updateKWeightingCoefficients(double sampleRate)
{
    // Stage 1: ITU-R BS.1770-4 pre-filter high-shelf (+4 dB around 1681.97 Hz)
    const double f0 = 1681.974450955533;
    const double G = 3.999843853973347;
    const double Q = 0.7071752369554196;
    const double K = std::tan(juce::MathConstants<double>::pi * f0 / sampleRate);
    const double Vh = std::pow(10.0, G / 20.0);
    const double Vb = std::pow(Vh, 0.4996667741545416);
    const double a0 = 1.0 + K / Q + K * K;
    const double b0 = (Vh + Vb * K / Q + K * K) / a0;
    const double b1 = 2.0 * (K * K - Vh) / a0;
    const double b2 = (Vh - Vb * K / Q + K * K) / a0;
    const double a1 = 2.0 * (K * K - 1.0) / a0;
    const double a2 = (1.0 - K / Q + K * K) / a0;
    auto shelf = new juce::dsp::IIR::Coefficients<float>(
        static_cast<float>(b0), static_cast<float>(b1), static_cast<float>(b2),
        1.0f, static_cast<float>(a1), static_cast<float>(a2));
    kwShelfL.coefficients = shelf;
    kwShelfR.coefficients = shelf;

    // Stage 2: ITU-R BS.1770-4 RLB weighting high-pass (~38.135 Hz)
    const double f0r = 38.13547087602444;
    const double Qr = 0.5003270373238773;
    const double Kr = std::tan(juce::MathConstants<double>::pi * f0r / sampleRate);
    const double a0r = 1.0 + Kr / Qr + Kr * Kr;
    const double a1r = 2.0 * (Kr * Kr - 1.0) / a0r;
    const double a2r = (1.0 - Kr / Qr + Kr * Kr) / a0r;
    auto rlb = new juce::dsp::IIR::Coefficients<float>(
        1.0f, -2.0f, 1.0f,
        1.0f, static_cast<float>(a1r), static_cast<float>(a2r));
    kwRlbL.coefficients = rlb;
    kwRlbR.coefficients = rlb;
}

void MasterRackAudioProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/)
{
    sr = std::max(8000.0, sampleRate);
    const int lookahead = std::max(32, static_cast<int>(sr * 0.005)); // 5 ms transparent look-ahead
    limLookahead = lookahead;

    limDelayL.assign(static_cast<size_t>(lookahead), 0.0f);
    limDelayR.assign(static_cast<size_t>(lookahead), 0.0f);
    limWindowDequeGain.assign(static_cast<size_t>(lookahead + 4), 1.0f);
    limWindowDequeIdx.assign(static_cast<size_t>(lookahead + 4), 0);
    limAvgRing.assign(static_cast<size_t>(lookahead), 1.0f);
    limAvgWrite = 0;
    limAvgSum = static_cast<double>(lookahead);
    limWrite = 0;
    limSampleCounter = 0;
    limDequeHead = limDequeTail = 0;
    limSmoothGain = 1.0f;
    limSlowRelGain = 1.0f;
    limHoldCounter = 0.0f;
    limAttackAvg = 1.0f;
    tpPreHistL.fill(0.0f);
    tpPreHistR.fill(0.0f);
    tpPostHistL.fill(0.0f);
    tpPostHistR.fill(0.0f);

    abDryDelayL.assign(static_cast<size_t>(lookahead), 0.0f);
    abDryDelayR.assign(static_cast<size_t>(lookahead), 0.0f);
    abDryWrite = 0;
    abDryMeanSq = 1.0e-9f;
    abWetMeanSq = 1.0e-9f;
    abMatchGain = 1.0f;

    compEnvSqL = compEnvSqR = 0.0f;
    compGrSmoothL = compGrSmoothR = 0.0f;
    deEssEnv = 0.0f;
    deEssGrSmooth = 0.0f;
    lastDeEssGrDb = -99.0f;

    scopeRing.fill(0.0f);
    scopeWrite.store(0, std::memory_order_relaxed);
    lufsShortMeanSq = 1.0e-12f;
    lufsIntSum = 0.0;
    lufsIntCount = 0.0;
    drPeakHold = 1.0e-5f;
    drRmsSq = 1.0e-9f;
    corrLL = corrRR = corrLR = 1.0e-9f;
    truePeakMaxHold.store(0.0f, std::memory_order_relaxed);

    lastTilt = lastBassDb = lastMidDb = lastTrebleDb = lastPresDb = 999.0f;
    lastResLowMode = lastResHighMode = -1;
    lastMonoHz = -1.0f;

    tiltLowL.reset(); tiltLowR.reset(); tiltHighL.reset(); tiltHighR.reset();
    bassL.reset(); bassR.reset(); midL.reset(); midR.reset();
    trebleL.reset(); trebleR.reset(); presenceL.reset(); presenceR.reset();
    resLowL.reset(); resLowR.reset(); resHighL.reset(); resHighR.reset();
    deEssDetL.reset(); deEssDetR.reset(); deEssDynL.reset(); deEssDynR.reset();
    compScHpfL.reset(); compScHpfR.reset();
    sideMonoHpf.reset(); sideEnhanceHpf.reset();
    kwShelfL.reset(); kwShelfR.reset(); kwRlbL.reset(); kwRlbR.reset();

    constexpr float kBwQ = 0.70710678f;
    auto scCoeff = juce::dsp::IIR::Coefficients<float>::makeHighPass(sr, static_cast<float>(std::min(120.0, sr * 0.4)), kBwQ);
    compScHpfL.coefficients = scCoeff;
    compScHpfR.coefficients = scCoeff;

    auto enhCoeff = juce::dsp::IIR::Coefficients<float>::makeHighPass(sr, static_cast<float>(std::min(250.0, sr * 0.4)), kBwQ);
    sideEnhanceHpf.coefficients = enhCoeff;

    auto deDetCoeff = juce::dsp::IIR::Coefficients<float>::makeBandPass(sr, static_cast<float>(std::min(7200.0, sr * 0.42)), 1.4f);
    deEssDetL.coefficients = deDetCoeff;
    deEssDetR.coefficients = deDetCoeff;

    auto deDynCoeff = juce::dsp::IIR::Coefficients<float>::makePeakFilter(sr, static_cast<float>(std::min(7200.0, sr * 0.42)), 1.8f, 1.0f);
    deEssDynL.coefficients = deDynCoeff;
    deEssDynR.coefficients = deDynCoeff;

    updateKWeightingCoefficients(sr);
    setLatencySamples(lookahead);
    updateFilters(sr);
}

void MasterRackAudioProcessor::updateFilters(double sampleRate)
{
    const float maxFreq = static_cast<float>(sampleRate * 0.46);
    constexpr float kBwQ = 0.70710678f;

    // Foundation Tilt EQ around 650 Hz (positive = bass-heavy, negative = treble-forward)
    const float tilt = std::clamp(loadParam(apvts, "foundation", 0.0f), -100.0f, 100.0f);
    if (std::abs(tilt - lastTilt) > 0.25f)
    {
        const float db = (tilt / 100.0f) * 4.5f;
        auto loC = juce::dsp::IIR::Coefficients<float>::makeLowShelf(sampleRate, std::min(650.0f, maxFreq), 0.65f, dbToLin(db));
        auto hiC = juce::dsp::IIR::Coefficients<float>::makeHighShelf(sampleRate, std::min(650.0f, maxFreq), 0.65f, dbToLin(-db));
        tiltLowL.coefficients = loC; tiltLowR.coefficients = loC;
        tiltHighL.coefficients = hiC; tiltHighR.coefficients = hiC;
        lastTilt = tilt;
    }

    // Calibrated Tone Stack
    const float bDb = std::clamp(loadParam(apvts, "toneBassDb", 0.0f), -3.0f, 3.0f);
    if (std::abs(bDb - lastBassDb) > 0.02f)
    {
        auto c = juce::dsp::IIR::Coefficients<float>::makeLowShelf(sampleRate, std::min(90.0f, maxFreq), kBwQ, dbToLin(bDb));
        bassL.coefficients = c; bassR.coefficients = c;
        lastBassDb = bDb;
    }
    const float mDb = std::clamp(loadParam(apvts, "toneMidDb", 0.0f), -3.0f, 3.0f);
    if (std::abs(mDb - lastMidDb) > 0.02f)
    {
        auto c = juce::dsp::IIR::Coefficients<float>::makePeakFilter(sampleRate, std::min(700.0f, maxFreq), 0.65f, dbToLin(mDb));
        midL.coefficients = c; midR.coefficients = c;
        lastMidDb = mDb;
    }
    const float tDb = std::clamp(loadParam(apvts, "toneTrebleDb", 0.0f), -3.0f, 3.0f);
    if (std::abs(tDb - lastTrebleDb) > 0.02f)
    {
        auto c = juce::dsp::IIR::Coefficients<float>::makeHighShelf(sampleRate, std::min(6500.0f, maxFreq), kBwQ, dbToLin(tDb));
        trebleL.coefficients = c; trebleR.coefficients = c;
        lastTrebleDb = tDb;
    }
    const float pDb = std::clamp(loadParam(apvts, "tonePresDb", 0.0f), -6.0f, 6.0f);
    if (std::abs(pDb - lastPresDb) > 0.02f)
    {
        auto c = juce::dsp::IIR::Coefficients<float>::makePeakFilter(sampleRate, std::min(3200.0f, maxFreq), 0.85f, dbToLin(pDb));
        presenceL.coefficients = c; presenceR.coefficients = c;
        lastPresDb = pDb;
    }

    // Resonance notch filters
    const int rlMode = std::clamp(loadInt(apvts, "resLowMode", 0), 0, 2);
    if (rlMode != lastResLowMode)
    {
        const float hz = rlMode == 1 ? 160.0f : (rlMode == 2 ? 315.0f : 160.0f);
        const float gain = rlMode == 0 ? 1.0f : dbToLin(-3.5f);
        auto c = juce::dsp::IIR::Coefficients<float>::makePeakFilter(sampleRate, std::min(hz, maxFreq), 3.2f, gain);
        resLowL.coefficients = c; resLowR.coefficients = c;
        lastResLowMode = rlMode;
    }
    const int rhMode = std::clamp(loadInt(apvts, "resHighMode", 0), 0, 2);
    if (rhMode != lastResHighMode)
    {
        const float hz = rhMode == 1 ? 3150.0f : (rhMode == 2 ? 6666.0f : 3150.0f);
        const float gain = rhMode == 0 ? 1.0f : dbToLin(-3.0f);
        auto c = juce::dsp::IIR::Coefficients<float>::makePeakFilter(sampleRate, std::min(hz, maxFreq), 3.6f, gain);
        resHighL.coefficients = c; resHighR.coefficients = c;
        lastResHighMode = rhMode;
    }

    // M/S Mono Maker (20-300 Hz)
    const float monoHz = std::clamp(loadParam(apvts, "monoBelowHz", 110.0f), 20.0f, std::min(300.0f, maxFreq));
    if (std::abs(monoHz - lastMonoHz) > 0.5f)
    {
        sideMonoHpf.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighPass(sampleRate, monoHz, kBwQ);
        lastMonoHz = monoHz;
    }
}

void MasterRackAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || numSamples <= 0)
        return;

    if (resetMetersRequested.exchange(false, std::memory_order_relaxed))
    {
        lufsIntSum = 0.0;
        lufsIntCount = 0.0;
        drPeakHold = 1.0e-5f;
        drRmsSq = 1.0e-9f;
        truePeakMaxHold.store(0.0f, std::memory_order_relaxed);
    }

    updateFilters(sr);

    const bool bypass = loadBool(apvts, "bypass", false);
    const bool bypassMatch = loadBool(apvts, "bypassMatch", true);
    const bool monoCheck = loadBool(apvts, "monoCheck", false);

    const float inVolGain = dbToLin(std::clamp(loadParam(apvts, "inVolumeDb", 0.0f), -12.0f, 18.0f));
    const float thdAmt = std::clamp(loadParam(apvts, "thdAmount", 12.0f) * 0.01f, 0.0f, 1.0f);
    const float deEssAmt = std::clamp(loadParam(apvts, "deEsser", 0.0f) * 0.01f, 0.0f, 1.0f);
    const float enhanceAmt = std::clamp(loadParam(apvts, "stereoEnhance", 0.0f) * 0.01f, 0.0f, 1.0f);
    const int rlMode = std::clamp(loadInt(apvts, "resLowMode", 0), 0, 2);
    const int rhMode = std::clamp(loadInt(apvts, "resHighMode", 0), 0, 2);

    // 4-mode Bus Glue Compressor profiles (1 = Firm .. 4 = Soft)
    const bool glueOn = loadBool(apvts, "glueOn", true);
    const int compMode = std::clamp(loadInt(apvts, "compMode", 1), 0, 3);
    const bool compLink = loadBool(apvts, "compLink", true);
    const float compMix = std::clamp(loadParam(apvts, "compMix", 93.0f) * 0.01f, 0.86f, 1.0f);

    static constexpr float kModeThresh[4] = { -16.0f, -13.0f, -10.0f, -7.5f };
    static constexpr float kModeRatio[4]  = {   3.2f,   2.2f,   1.7f,  1.4f };
    static constexpr float kModeAttMs[4]  = {  12.0f,  20.0f,  28.0f, 38.0f };
    static constexpr float kModeRelMs[4]  = { 120.0f, 180.0f, 250.0f, 340.0f };

    const float compThresh = kModeThresh[compMode];
    const float compRatio = kModeRatio[compMode];
    const float compAttCoeff = std::exp(-1.0f / static_cast<float>(sr * kModeAttMs[compMode] * 0.001f));
    const float compRelCoeff = std::exp(-1.0f / static_cast<float>(sr * kModeRelMs[compMode] * 0.001f));
    const float compEnvAtt = std::exp(-1.0f / static_cast<float>(sr * 0.010));
    const float compEnvRel = std::exp(-1.0f / static_cast<float>(sr * 0.140));

    // Limiter (+1 dB default boost, +2 dB Turbo boost)
    const bool limOn = loadBool(apvts, "limOn", true);
    const bool limTurbo = loadBool(apvts, "limTurbo", false);
    const float limDrive = dbToLin(limTurbo ? 2.0f : 1.0f);
    const float limCeiling = dbToLin(std::clamp(loadParam(apvts, "limCeilingDb", -1.0f), -6.0f, -0.1f));
    const float limRelMs = std::max(10.0f, loadParam(apvts, "limReleaseMs", 90.0f));
    const float limFastRelCoeff = std::exp(-1.0f / static_cast<float>(sr * limRelMs * 0.0006f));
    const float limSlowRelCoeff = std::exp(-1.0f / static_cast<float>(sr * limRelMs * 0.0028f));
    const int limLen = static_cast<int>(limDelayL.size());
    const float limHoldSamples = static_cast<float>(sr * 0.006);

    const float deAttCoeff = std::exp(-1.0f / static_cast<float>(sr * 0.002));
    const float deRelCoeff = std::exp(-1.0f / static_cast<float>(sr * 0.075));
    const float deGrAttCoeff = std::exp(-1.0f / static_cast<float>(sr * 0.003));
    const float deGrRelCoeff = std::exp(-1.0f / static_cast<float>(sr * 0.090));

    float* chL = buffer.getWritePointer(0);
    float* chR = buffer.getWritePointer(1);

    float blockPeakL = 0.0f, blockPeakR = 0.0f;
    float blockTpL = 0.0f, blockTpR = 0.0f;
    float maxCompGr = 0.0f, maxDeEssGr = 0.0f, maxLimGr = 0.0f;
    int sw = scopeWrite.load(std::memory_order_relaxed);

    const float lufsShortAlpha = 1.0f - std::exp(-1.0f / static_cast<float>(sr * 3.0));
    const float drRmsAlpha = 1.0f - std::exp(-1.0f / static_cast<float>(sr * 3.0));
    const float drPeakDecay = std::exp(-1.0f / static_cast<float>(sr * 3.0));
    const float corrAlpha = 1.0f - std::exp(-1.0f / static_cast<float>(sr * 0.25));
    const float abAlpha = 1.0f - std::exp(-1.0f / static_cast<float>(sr * 0.6));
    const float abGainAlpha = 1.0f - std::exp(-1.0f / static_cast<float>(sr * 0.08));
    constexpr float kAbsGateMeanSq = 1.0e-7f;
    const float deFreq = static_cast<float>(std::min(7200.0, sr * 0.42));

    auto calcSoftKneeGr = [](float envDb, float threshDb, float ratio) noexcept -> float
    {
        constexpr float kKneeDbLocal = 6.0f;
        const float over = envDb - threshDb;
        const float slope = 1.0f - 1.0f / ratio;
        if (over >= kKneeDbLocal * 0.5f)
            return over * slope;
        if (over > -kKneeDbLocal * 0.5f)
        {
            const float t = (over + kKneeDbLocal * 0.5f) / kKneeDbLocal;
            return (0.5f * kKneeDbLocal * t * t) * slope;
        }
        return 0.0f;
    };

    for (int i = 0; i < numSamples; ++i)
    {
        const float rawInL = chL[i];
        const float rawInR = chR[i];

        // Latency-aligned dry signal for click-free A/B loudness-matched bypass
        float dryAlignedL = rawInL;
        float dryAlignedR = rawInR;
        if (!abDryDelayL.empty() && limLen > 0)
        {
            dryAlignedL = abDryDelayL[static_cast<size_t>(abDryWrite)];
            dryAlignedR = abDryDelayR[static_cast<size_t>(abDryWrite)];
            abDryDelayL[static_cast<size_t>(abDryWrite)] = rawInL;
            abDryDelayR[static_cast<size_t>(abDryWrite)] = rawInR;
            if (++abDryWrite >= limLen)
                abDryWrite = 0;
        }

        // 1. Input Volume + Foundation Tilt EQ
        float l = rawInL * inVolGain;
        float r = rawInR * inVolGain;

        l = tiltHighL.processSample(tiltLowL.processSample(l));
        r = tiltHighR.processSample(tiltLowR.processSample(r));

        // 2. Calibrated Tone Stack
        l = presenceL.processSample(trebleL.processSample(midL.processSample(bassL.processSample(l))));
        r = presenceR.processSample(trebleR.processSample(midR.processSample(bassR.processSample(r))));

        // 3. Resonance Notch Filters
        if (rlMode > 0)
        {
            l = resLowL.processSample(l);
            r = resLowR.processSample(r);
        }
        if (rhMode > 0)
        {
            l = resHighL.processSample(l);
            r = resHighR.processSample(r);
        }

        // 4. De-Esser (before stereo enhance so harsh highs don't spit)
        if (deEssAmt > 0.005f)
        {
            const float det = std::max(std::abs(deEssDetL.processSample(l)),
                                       std::abs(deEssDetR.processSample(r)));
            const float dc = det > deEssEnv ? deAttCoeff : deRelCoeff;
            deEssEnv = dc * deEssEnv + (1.0f - dc) * det;
            const float detDb = linToDb(deEssEnv);
            const float thresh = -10.0f - deEssAmt * 22.0f;
            const float targetGr = detDb > thresh ? std::min(9.0f, (detDb - thresh) * (0.45f + 0.35f * deEssAmt)) : 0.0f;
            const float gc = targetGr > deEssGrSmooth ? deGrAttCoeff : deGrRelCoeff;
            deEssGrSmooth = gc * deEssGrSmooth + (1.0f - gc) * targetGr;
            maxDeEssGr = std::max(maxDeEssGr, deEssGrSmooth);

            if ((i & 31) == 0 && std::abs(deEssGrSmooth - lastDeEssGrDb) > 0.15f)
            {
                auto c = juce::dsp::IIR::Coefficients<float>::makePeakFilter(sr, deFreq, 1.8f, dbToLin(-deEssGrSmooth));
                deEssDynL.coefficients = c;
                deEssDynR.coefficients = c;
                lastDeEssGrDb = deEssGrSmooth;
            }
            l = deEssDynL.processSample(l);
            r = deEssDynR.processSample(r);
        }
        else
        {
            deEssGrSmooth *= 0.999f;
        }

        // 5. Subtle THD harmonic density (shaves sharp micro-transients before comp/limiter)
        if (thdAmt > 0.005f)
        {
            const float drive = 1.0f + thdAmt * 1.6f;
            const float bias = thdAmt * 0.035f; // gentle even harmonics
            const float norm = 1.0f / std::tanh(drive);
            const float wl = (std::tanh(l * drive + bias) - std::tanh(bias)) * norm;
            const float wr = (std::tanh(r * drive + bias) - std::tanh(bias)) * norm;
            const float mix = thdAmt * 0.55f;
            l = l * (1.0f - mix) + wl * mix;
            r = r * (1.0f - mix) + wr * mix;
        }

        // 6. 4-Mode Bus Glue Compressor (120 Hz SC-HPF, Link/Dual-Mono, 86-100% Mix)
        if (glueOn)
        {
            const float scL = compScHpfL.processSample(l);
            const float scR = compScHpfR.processSample(r);
            const float dryL = l, dryR = r;

            if (compLink)
            {
                const float sq = 0.5f * (scL * scL + scR * scR);
                const float ec = sq > compEnvSqL ? compEnvAtt : compEnvRel;
                compEnvSqL = ec * compEnvSqL + (1.0f - ec) * sq;
                compEnvSqR = compEnvSqL;
                const float envDb = linToDb(std::sqrt(std::max(1.0e-12f, compEnvSqL)));
                const float targetGr = calcSoftKneeGr(envDb, compThresh, compRatio);
                const float gc = targetGr > compGrSmoothL ? compAttCoeff : compRelCoeff;
                compGrSmoothL = gc * compGrSmoothL + (1.0f - gc) * targetGr;
                compGrSmoothR = compGrSmoothL;
                const float g = dbToLin(-compGrSmoothL);
                l = dryL * (1.0f - compMix) + (dryL * g) * compMix;
                r = dryR * (1.0f - compMix) + (dryR * g) * compMix;
                maxCompGr = std::max(maxCompGr, compGrSmoothL);
            }
            else
            {
                const float sqL = scL * scL;
                const float sqR = scR * scR;
                compEnvSqL = (sqL > compEnvSqL ? compEnvAtt : compEnvRel) * compEnvSqL
                           + (1.0f - (sqL > compEnvSqL ? compEnvAtt : compEnvRel)) * sqL;
                compEnvSqR = (sqR > compEnvSqR ? compEnvAtt : compEnvRel) * compEnvSqR
                           + (1.0f - (sqR > compEnvSqR ? compEnvAtt : compEnvRel)) * sqR;
                const float tGrL = calcSoftKneeGr(linToDb(std::sqrt(std::max(1.0e-12f, compEnvSqL))), compThresh, compRatio);
                const float tGrR = calcSoftKneeGr(linToDb(std::sqrt(std::max(1.0e-12f, compEnvSqR))), compThresh, compRatio);
                compGrSmoothL = (tGrL > compGrSmoothL ? compAttCoeff : compRelCoeff) * compGrSmoothL
                              + (1.0f - (tGrL > compGrSmoothL ? compAttCoeff : compRelCoeff)) * tGrL;
                compGrSmoothR = (tGrR > compGrSmoothR ? compAttCoeff : compRelCoeff) * compGrSmoothR
                              + (1.0f - (tGrR > compGrSmoothR ? compAttCoeff : compRelCoeff)) * tGrR;
                l = dryL * (1.0f - compMix) + (dryL * dbToLin(-compGrSmoothL)) * compMix;
                r = dryR * (1.0f - compMix) + (dryR * dbToLin(-compGrSmoothR)) * compMix;
                maxCompGr = std::max(maxCompGr, std::max(compGrSmoothL, compGrSmoothR));
            }
        }

        // 7. M/S Mono Maker (20-300 Hz) + Frequency-Conscious Stereo Enhance (>250 Hz)
        {
            const float mid = 0.5f * (l + r);
            float side = 0.5f * (l - r);
            side = sideMonoHpf.processSample(side);
            if (enhanceAmt > 0.005f)
            {
                const float sideHigh = sideEnhanceHpf.processSample(side);
                side += sideHigh * (enhanceAmt * 0.65f);
            }
            l = mid + side;
            r = mid - side;
        }

        // 8. 4x Oversampled True-Peak Look-Ahead Brickwall Limiter (+1 dB default / +2 dB Turbo)
        if (limOn && limLen > 0 && !limAvgRing.empty())
        {
            const float dl = l * limDrive;
            const float dr = r * limDrive;

            tpPreHistL[0] = tpPreHistL[1]; tpPreHistL[1] = tpPreHistL[2]; tpPreHistL[2] = tpPreHistL[3]; tpPreHistL[3] = dl;
            tpPreHistR[0] = tpPreHistR[1]; tpPreHistR[1] = tpPreHistR[2]; tpPreHistR[2] = tpPreHistR[3]; tpPreHistR[3] = dr;
            const float tpIn = std::max(
                estimateTruePeak4x(tpPreHistL[0], tpPreHistL[1], tpPreHistL[2], tpPreHistL[3]),
                estimateTruePeak4x(tpPreHistR[0], tpPreHistR[1], tpPreHistR[2], tpPreHistR[3]));
            const float reqGain = tpIn > limCeiling ? (limCeiling / std::max(1.0e-6f, tpIn)) : 1.0f;

            const int dqCap = static_cast<int>(limWindowDequeGain.size());
            while (limDequeHead != limDequeTail)
            {
                const int back = (limDequeTail - 1 + dqCap) % dqCap;
                if (limWindowDequeGain[static_cast<size_t>(back)] >= reqGain)
                    limDequeTail = back;
                else
                    break;
            }
            limWindowDequeGain[static_cast<size_t>(limDequeTail)] = reqGain;
            limWindowDequeIdx[static_cast<size_t>(limDequeTail)] = limSampleCounter;
            limDequeTail = (limDequeTail + 1) % dqCap;

            const int expireBefore = limSampleCounter - limLen + 1;
            while (limDequeHead != limDequeTail && limWindowDequeIdx[static_cast<size_t>(limDequeHead)] < expireBefore)
                limDequeHead = (limDequeHead + 1) % dqCap;

            const float winMinGain = (limDequeHead != limDequeTail)
                                         ? limWindowDequeGain[static_cast<size_t>(limDequeHead)]
                                         : 1.0f;

            if (winMinGain < limSmoothGain)
            {
                limSmoothGain = winMinGain;
                limSlowRelGain = std::min(limSlowRelGain, winMinGain);
                limHoldCounter = limHoldSamples;
            }
            else if (limHoldCounter > 0.0f)
            {
                limHoldCounter -= 1.0f;
            }
            else
            {
                limSlowRelGain = limSlowRelCoeff * limSlowRelGain + (1.0f - limSlowRelCoeff) * winMinGain;
                const float targetRel = std::min(winMinGain, limSlowRelGain);
                limSmoothGain = limFastRelCoeff * limSmoothGain + (1.0f - limFastRelCoeff) * targetRel;
            }

            const float oldAvg = limAvgRing[static_cast<size_t>(limAvgWrite)];
            limAvgRing[static_cast<size_t>(limAvgWrite)] = limSmoothGain;
            limAvgSum += static_cast<double>(limSmoothGain) - static_cast<double>(oldAvg);
            if (limAvgSum < 0.0)
                limAvgSum = 0.0;
            if (++limAvgWrite >= limLen)
                limAvgWrite = 0;
            limAttackAvg = std::clamp(static_cast<float>(limAvgSum / static_cast<double>(limLen)), 0.001f, 1.0f);

            const float delayedL = limDelayL[static_cast<size_t>(limWrite)];
            const float delayedR = limDelayR[static_cast<size_t>(limWrite)];
            limDelayL[static_cast<size_t>(limWrite)] = dl;
            limDelayR[static_cast<size_t>(limWrite)] = dr;
            if (++limWrite >= limLen)
                limWrite = 0;
            ++limSampleCounter;

            l = std::clamp(delayedL * limAttackAvg, -limCeiling, limCeiling);
            r = std::clamp(delayedR * limAttackAvg, -limCeiling, limCeiling);
            maxLimGr = std::max(maxLimGr, -linToDb(limAttackAvg));
        }
        else if (limLen > 0)
        {
            const float delayedL = limDelayL[static_cast<size_t>(limWrite)];
            const float delayedR = limDelayR[static_cast<size_t>(limWrite)];
            limDelayL[static_cast<size_t>(limWrite)] = l;
            limDelayR[static_cast<size_t>(limWrite)] = r;
            if (++limWrite >= limLen)
                limWrite = 0;
            l = delayedL;
            r = delayedR;
        }

        // A/B Loudness-Matched Bypass (compares dry vs wet at equal perceived RMS)
        const float drySq = 0.5f * (dryAlignedL * dryAlignedL + dryAlignedR * dryAlignedR);
        const float wetSq = 0.5f * (l * l + r * r);
        abDryMeanSq += abAlpha * (drySq - abDryMeanSq);
        abWetMeanSq += abAlpha * (wetSq - abWetMeanSq);
        float targetMatch = 1.0f;
        if (abDryMeanSq > 1.0e-7f && abWetMeanSq > 1.0e-7f)
            targetMatch = std::clamp(std::sqrt(abWetMeanSq / abDryMeanSq), 0.25f, 4.0f);
        abMatchGain += abGainAlpha * (targetMatch - abMatchGain);

        if (bypass)
        {
            const float mg = bypassMatch ? abMatchGain : 1.0f;
            l = dryAlignedL * mg;
            r = dryAlignedR * mg;
        }

        if (!std::isfinite(l)) l = 0.0f;
        if (!std::isfinite(r)) r = 0.0f;

        // Non-Destructive ITU-R BS.1770-4 Metering, DR & True Peak Readout
        const float curPeak = std::max(std::abs(l), std::abs(r));
        blockPeakL = std::max(blockPeakL, std::abs(l));
        blockPeakR = std::max(blockPeakR, std::abs(r));
        drPeakHold = std::max(curPeak, drPeakHold * drPeakDecay);
        drRmsSq += drRmsAlpha * (0.5f * (l * l + r * r) - drRmsSq);

        tpPostHistL[0] = tpPostHistL[1]; tpPostHistL[1] = tpPostHistL[2]; tpPostHistL[2] = tpPostHistL[3]; tpPostHistL[3] = l;
        tpPostHistR[0] = tpPostHistR[1]; tpPostHistR[1] = tpPostHistR[2]; tpPostHistR[2] = tpPostHistR[3]; tpPostHistR[3] = r;
        blockTpL = std::max(blockTpL, estimateTruePeak4x(tpPostHistL[0], tpPostHistL[1], tpPostHistL[2], tpPostHistL[3]));
        blockTpR = std::max(blockTpR, estimateTruePeak4x(tpPostHistR[0], tpPostHistR[1], tpPostHistR[2], tpPostHistR[3]));

        const float kwL = kwRlbL.processSample(kwShelfL.processSample(l));
        const float kwR = kwRlbR.processSample(kwShelfR.processSample(r));
        const float kwPower = kwL * kwL + kwR * kwR;
        lufsShortMeanSq += lufsShortAlpha * (kwPower - lufsShortMeanSq);
        if (kwPower > kAbsGateMeanSq)
        {
            lufsIntSum += static_cast<double>(kwPower);
            lufsIntCount += 1.0;
        }

        corrLL += corrAlpha * (l * l - corrLL);
        corrRR += corrAlpha * (r * r - corrRR);
        corrLR += corrAlpha * (l * r - corrLR);

        const float monoSample = 0.5f * (l + r);
        scopeRing[static_cast<size_t>(sw)] = monoSample;
        sw = (sw + 1) % kScopeSize;

        if (monoCheck)
        {
            l = monoSample;
            r = monoSample;
        }

        chL[i] = l;
        chR[i] = r;
    }

    scopeWrite.store(sw, std::memory_order_release);
    peakL.store(blockPeakL, std::memory_order_relaxed);
    peakR.store(blockPeakR, std::memory_order_relaxed);
    truePeakL.store(blockTpL, std::memory_order_relaxed);
    truePeakR.store(blockTpR, std::memory_order_relaxed);
    const float prevHold = truePeakMaxHold.load(std::memory_order_relaxed);
    const float curTpMax = std::max(blockTpL, blockTpR);
    if (curTpMax > prevHold)
        truePeakMaxHold.store(curTpMax, std::memory_order_relaxed);

    const float drDb = std::clamp(linToDb(drPeakHold) - linToDb(std::sqrt(std::max(1.0e-12f, drRmsSq))), 0.0f, 30.0f);
    dynamicRangeDb.store(drDb, std::memory_order_relaxed);

    shortTermLufs.store(std::clamp(-0.691f + 10.0f * std::log10(std::max(1.0e-12f, lufsShortMeanSq)), -70.0f, 6.0f),
                        std::memory_order_relaxed);
    if (lufsIntCount > 100.0)
    {
        const double intMean = lufsIntSum / lufsIntCount;
        integratedLufs.store(std::clamp(static_cast<float>(-0.691 + 10.0 * std::log10(std::max(1.0e-12, intMean))), -70.0f, 6.0f),
                             std::memory_order_relaxed);
    }

    const float denom = std::sqrt(std::max(1.0e-12f, corrLL * corrRR));
    correlation.store(std::clamp(corrLR / denom, -1.0f, 1.0f), std::memory_order_relaxed);
    glueGrDb.store(maxCompGr, std::memory_order_relaxed);
    deEssGrDb.store(maxDeEssGr, std::memory_order_relaxed);
    limiterGrDb.store(maxLimGr, std::memory_order_relaxed);
    matchGainDb.store(linToDb(abMatchGain), std::memory_order_relaxed);
    for (int b = 0; b < kNumBands; ++b)
        bandGrDb[static_cast<size_t>(b)].store(0.0f, std::memory_order_relaxed);
}

void MasterRackAudioProcessor::copyScope(float* dest, int numSamples) const noexcept
{
    if (dest == nullptr || numSamples <= 0)
        return;
    const int n = std::min(numSamples, kScopeSize);
    const int end = scopeWrite.load(std::memory_order_acquire);
    int idx = (end - n + kScopeSize) % kScopeSize;
    for (int i = 0; i < n; ++i)
    {
        dest[i] = scopeRing[static_cast<size_t>(idx)];
        idx = (idx + 1) % kScopeSize;
    }
}

juce::AudioProcessorEditor* MasterRackAudioProcessor::createEditor()
{
    return new MasterRackAudioProcessorEditor(*this);
}

void MasterRackAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void MasterRackAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType()))
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
}
} // namespace studio::masterrack
