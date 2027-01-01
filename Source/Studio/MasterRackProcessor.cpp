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

inline float dbToLin(float db) noexcept
{
    return std::pow(10.0f, db * 0.05f);
}

inline float linToDb(float lin) noexcept
{
    return 20.0f * std::log10(std::max(1.0e-6f, lin));
}

static const CoreEffectInfo kMasterRackInfo {
    "core_masterrack",
    "MasterRack",
    "Multi-Effects",
    "7-stage mastering chain: Filtering EQ, Tape Saturation, Glue Comp, Dynamic Multiband, Mid-Side EQ, Brickwall Limiter, and Metering.",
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
    using PID = juce::ParameterID;
    using Range = juce::NormalisableRange<float>;

    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    // Master bypass & non-destructive reference mono check
    p.push_back(std::make_unique<APB>(PID { "bypass", 1 }, "Bypass", false));
    p.push_back(std::make_unique<APB>(PID { "monoCheck", 1 }, "Mono Check", false));

    // Stage 1: Subtractive / Filtering EQ
    p.push_back(std::make_unique<APB>(PID { "subEqOn", 1 }, "Sub EQ On", true));
    p.push_back(std::make_unique<APF>(PID { "subHpfHz", 1 }, "HPF Freq", Range(20.0f, 200.0f, 1.0f, 0.45f), 30.0f));
    p.push_back(std::make_unique<APF>(PID { "subLpfHz", 1 }, "LPF Freq", Range(8000.0f, 22000.0f, 10.0f, 0.55f), 20000.0f));
    p.push_back(std::make_unique<APF>(PID { "subNotchHz", 1 }, "Cut Freq", Range(60.0f, 800.0f, 1.0f, 0.5f), 250.0f));
    p.push_back(std::make_unique<APF>(PID { "subNotchDb", 1 }, "Cut Gain", Range(-12.0f, 0.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "subNotchQ", 1 }, "Cut Q", Range(0.5f, 8.0f, 0.05f, 0.5f), 1.5f));

    // Stage 2: Saturation / Tape Color
    p.push_back(std::make_unique<APB>(PID { "satOn", 1 }, "Tape Sat On", false));
    p.push_back(std::make_unique<APF>(PID { "satDriveDb", 1 }, "Sat Drive", Range(0.0f, 18.0f, 0.1f), 2.0f));
    p.push_back(std::make_unique<APF>(PID { "satWarmth", 1 }, "Sat Warmth", Range(0.0f, 1.0f, 0.01f), 0.15f));
    p.push_back(std::make_unique<APF>(PID { "satToneHz", 1 }, "Sat Tone", Range(2000.0f, 20000.0f, 10.0f, 0.5f), 14000.0f));
    p.push_back(std::make_unique<APF>(PID { "satMix", 1 }, "Sat Mix", Range(0.0f, 1.0f, 0.01f), 0.25f));

    // Stage 3: Glue Compression
    p.push_back(std::make_unique<APB>(PID { "glueOn", 1 }, "Glue Comp On", true));
    p.push_back(std::make_unique<APF>(PID { "glueThreshDb", 1 }, "Glue Thresh", Range(-36.0f, 0.0f, 0.1f), -12.0f));
    p.push_back(std::make_unique<APF>(PID { "glueRatio", 1 }, "Glue Ratio", Range(1.5f, 10.0f, 0.1f), 2.0f));
    p.push_back(std::make_unique<APF>(PID { "glueAttackMs", 1 }, "Glue Attack", Range(0.5f, 100.0f, 0.5f, 0.45f), 15.0f));
    p.push_back(std::make_unique<APF>(PID { "glueReleaseMs", 1 }, "Glue Release", Range(20.0f, 800.0f, 1.0f, 0.5f), 180.0f));
    p.push_back(std::make_unique<APF>(PID { "glueMakeupDb", 1 }, "Glue Makeup", Range(0.0f, 12.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "glueMix", 1 }, "Glue Mix", Range(0.0f, 1.0f, 0.01f), 0.65f));

    // Stage 4: Dynamic EQ / Multiband (3-band)
    p.push_back(std::make_unique<APB>(PID { "mbOn", 1 }, "Multiband On", true));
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

    // Stage 5: Additive / Mid-Side EQ
    p.push_back(std::make_unique<APB>(PID { "msEqOn", 1 }, "M/S EQ On", true));
    p.push_back(std::make_unique<APF>(PID { "monoBelowHz", 1 }, "Mono Below", Range(20.0f, 300.0f, 1.0f, 0.5f), 110.0f));
    p.push_back(std::make_unique<APF>(PID { "msMidLowDb", 1 }, "Mid Low", Range(-6.0f, 6.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "msMidHighDb", 1 }, "Mid Presence", Range(-6.0f, 6.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "msSideAirDb", 1 }, "Side Air", Range(-6.0f, 6.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "msWidth", 1 }, "Stereo Width", Range(0.0f, 2.0f, 0.01f), 1.0f));

    // Stage 6: Brickwall Limiter
    p.push_back(std::make_unique<APB>(PID { "limOn", 1 }, "Limiter On", true));
    p.push_back(std::make_unique<APF>(PID { "limDriveDb", 1 }, "Limiter Input", Range(0.0f, 18.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<APF>(PID { "limCeilingDb", 1 }, "Limiter Ceiling", Range(-6.0f, -0.1f, 0.05f), -1.0f));
    p.push_back(std::make_unique<APF>(PID { "limReleaseMs", 1 }, "Limiter Release", Range(10.0f, 500.0f, 1.0f, 0.5f), 80.0f));

    return { p.begin(), p.end() };
}

void MasterRackAudioProcessor::resetAllDefaults()
{
    for (auto* param : getParameters())
    {
        if (param != nullptr)
            param->setValueNotifyingHost(param->getDefaultValue());
    }
}

void MasterRackAudioProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/)
{
    sr = std::max(8000.0, sampleRate);
    const int lookahead = std::max(16, static_cast<int>(sr * 0.002)); // 2 ms look-ahead
    limDelayL.assign(static_cast<size_t>(lookahead), 0.0f);
    limDelayR.assign(static_cast<size_t>(lookahead), 0.0f);
    limWrite = 0;
    limEnv = 1.0f;
    glueEnv = 0.0f;
    mbEnv.fill(0.0f);
    scopeRing.fill(0.0f);
    scopeWrite.store(0, std::memory_order_relaxed);
    kWeightState1 = 0.0f;
    lufsMeanSq = 1.0e-12f;
    corrLL = corrRR = corrLR = 1.0e-9f;

    lastHpfHz = lastLpfHz = lastNotchHz = lastNotchQ = lastSatToneHz = lastX1 = lastX2 = lastMonoHz = -1.0f;
    lastNotchDb = lastMidLowDb = lastMidHighDb = lastSideAirDb = 999.0f;

    hpfL.reset(); hpfR.reset();
    lpfL.reset(); lpfR.reset();
    notchL.reset(); notchR.reset();
    satToneL.reset(); satToneR.reset();
    mbLowLpL.reset(); mbLowLpR.reset(); mbLowHpL.reset(); mbLowHpR.reset();
    mbHighLpL.reset(); mbHighLpR.reset(); mbHighHpL.reset(); mbHighHpR.reset();
    sideHpf.reset(); midLowShelf.reset(); midHighBell.reset(); sideAirShelf.reset();

    setLatencySamples(lookahead);
    updateFilters(sr);
}

void MasterRackAudioProcessor::updateFilters(double sampleRate)
{
    const float maxFreq = static_cast<float>(sampleRate * 0.46);

    const float hpfHz = std::clamp(loadParam(apvts, "subHpfHz", 30.0f), 20.0f, std::min(200.0f, maxFreq));
    if (std::abs(hpfHz - lastHpfHz) > 0.05f)
    {
        auto c = juce::dsp::IIR::Coefficients<float>::makeHighPass(sampleRate, hpfHz, 0.707f);
        hpfL.coefficients = c; hpfR.coefficients = c;
        lastHpfHz = hpfHz;
    }

    const float lpfHz = std::clamp(loadParam(apvts, "subLpfHz", 20000.0f), 4000.0f, maxFreq);
    if (std::abs(lpfHz - lastLpfHz) > 1.0f)
    {
        auto c = juce::dsp::IIR::Coefficients<float>::makeLowPass(sampleRate, lpfHz, 0.707f);
        lpfL.coefficients = c; lpfR.coefficients = c;
        lastLpfHz = lpfHz;
    }

    const float nHz = std::clamp(loadParam(apvts, "subNotchHz", 250.0f), 60.0f, std::min(800.0f, maxFreq));
    const float nDb = loadParam(apvts, "subNotchDb", 0.0f);
    const float nQ = std::clamp(loadParam(apvts, "subNotchQ", 1.5f), 0.5f, 8.0f);
    if (std::abs(nHz - lastNotchHz) > 0.5f || std::abs(nDb - lastNotchDb) > 0.02f || std::abs(nQ - lastNotchQ) > 0.02f)
    {
        auto c = juce::dsp::IIR::Coefficients<float>::makePeakFilter(sampleRate, nHz, nQ, dbToLin(nDb));
        notchL.coefficients = c; notchR.coefficients = c;
        lastNotchHz = nHz; lastNotchDb = nDb; lastNotchQ = nQ;
    }

    const float satTone = std::clamp(loadParam(apvts, "satToneHz", 14000.0f), 1500.0f, maxFreq);
    if (std::abs(satTone - lastSatToneHz) > 1.0f)
    {
        auto c = juce::dsp::IIR::Coefficients<float>::makeLowPass(sampleRate, satTone, 0.707f);
        satToneL.coefficients = c; satToneR.coefficients = c;
        lastSatToneHz = satTone;
    }

    const float x1 = std::clamp(loadParam(apvts, "mbXover1", 140.0f), 50.0f, std::min(800.0f, maxFreq));
    if (std::abs(x1 - lastX1) > 0.5f)
    {
        auto lp = juce::dsp::IIR::Coefficients<float>::makeLowPass(sampleRate, x1, 0.707f);
        auto hp = juce::dsp::IIR::Coefficients<float>::makeHighPass(sampleRate, x1, 0.707f);
        mbLowLpL.coefficients = lp; mbLowLpR.coefficients = lp;
        mbLowHpL.coefficients = hp; mbLowHpR.coefficients = hp;
        lastX1 = x1;
    }

    const float x2 = std::clamp(loadParam(apvts, "mbXover2", 3500.0f), x1 + 200.0f, std::min(12000.0f, maxFreq));
    if (std::abs(x2 - lastX2) > 1.0f)
    {
        auto lp = juce::dsp::IIR::Coefficients<float>::makeLowPass(sampleRate, x2, 0.707f);
        auto hp = juce::dsp::IIR::Coefficients<float>::makeHighPass(sampleRate, x2, 0.707f);
        mbHighLpL.coefficients = lp; mbHighLpR.coefficients = lp;
        mbHighHpL.coefficients = hp; mbHighHpR.coefficients = hp;
        lastX2 = x2;
    }

    const float monoHz = std::clamp(loadParam(apvts, "monoBelowHz", 110.0f), 20.0f, std::min(400.0f, maxFreq));
    if (std::abs(monoHz - lastMonoHz) > 0.5f)
    {
        sideHpf.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighPass(sampleRate, monoHz, 0.707f);
        lastMonoHz = monoHz;
    }

    const float mlDb = loadParam(apvts, "msMidLowDb", 0.0f);
    if (std::abs(mlDb - lastMidLowDb) > 0.02f)
    {
        midLowShelf.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowShelf(sampleRate, 120.0f, 0.707f, dbToLin(mlDb));
        lastMidLowDb = mlDb;
    }

    const float mhDb = loadParam(apvts, "msMidHighDb", 0.0f);
    if (std::abs(mhDb - lastMidHighDb) > 0.02f)
    {
        midHighBell.coefficients = juce::dsp::IIR::Coefficients<float>::makePeakFilter(sampleRate, 3000.0f, 0.9f, dbToLin(mhDb));
        lastMidHighDb = mhDb;
    }

    const float saDb = loadParam(apvts, "msSideAirDb", 0.0f);
    if (std::abs(saDb - lastSideAirDb) > 0.02f)
    {
        sideAirShelf.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighShelf(sampleRate, 10000.0f, 0.707f, dbToLin(saDb));
        lastSideAirDb = saDb;
    }
}

void MasterRackAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || numSamples <= 0)
        return;

    updateFilters(sr);

    const bool bypass = loadBool(apvts, "bypass", false);
    const bool monoCheck = loadBool(apvts, "monoCheck", false);
    const bool subEqOn = loadBool(apvts, "subEqOn", true);
    const bool satOn = loadBool(apvts, "satOn", false);
    const bool glueOn = loadBool(apvts, "glueOn", true);
    const bool mbOn = loadBool(apvts, "mbOn", true);
    const bool msEqOn = loadBool(apvts, "msEqOn", true);
    const bool limOn = loadBool(apvts, "limOn", true);

    const float notchDb = loadParam(apvts, "subNotchDb", 0.0f);
    const float satDrive = dbToLin(loadParam(apvts, "satDriveDb", 2.0f));
    const float satWarmth = loadParam(apvts, "satWarmth", 0.15f);
    const float satMix = loadParam(apvts, "satMix", 0.25f);

    const float glueThresh = loadParam(apvts, "glueThreshDb", -12.0f);
    const float glueRatio = std::max(1.0f, loadParam(apvts, "glueRatio", 2.0f));
    const float glueAttCoeff = std::exp(-1.0f / static_cast<float>(sr * std::max(0.0005f, loadParam(apvts, "glueAttackMs", 15.0f) * 0.001f)));
    const float glueRelCoeff = std::exp(-1.0f / static_cast<float>(sr * std::max(0.01f, loadParam(apvts, "glueReleaseMs", 180.0f) * 0.001f)));
    const float glueMakeup = dbToLin(loadParam(apvts, "glueMakeupDb", 0.0f));
    const float glueMix = loadParam(apvts, "glueMix", 0.65f);

    const bool mbByp[3] = {
        loadBool(apvts, "mbLowBypass", false),
        loadBool(apvts, "mbMidBypass", false),
        loadBool(apvts, "mbHighBypass", false)
    };
    const float mbThresh[3] = {
        loadParam(apvts, "mbLowThreshDb", -10.0f),
        loadParam(apvts, "mbMidThreshDb", -10.0f),
        loadParam(apvts, "mbHighThreshDb", -10.0f)
    };
    const float mbRatio[3] = {
        std::max(1.0f, loadParam(apvts, "mbLowRatio", 2.0f)),
        std::max(1.0f, loadParam(apvts, "mbMidRatio", 2.0f)),
        std::max(1.0f, loadParam(apvts, "mbHighRatio", 2.0f))
    };
    const float mbGain[3] = {
        dbToLin(loadParam(apvts, "mbLowGainDb", 0.0f)),
        dbToLin(loadParam(apvts, "mbMidGainDb", 0.0f)),
        dbToLin(loadParam(apvts, "mbHighGainDb", 0.0f))
    };
    const float mbAtt[3] = {
        std::exp(-1.0f / static_cast<float>(sr * 0.020)),
        std::exp(-1.0f / static_cast<float>(sr * 0.010)),
        std::exp(-1.0f / static_cast<float>(sr * 0.004))
    };
    const float mbRel[3] = {
        std::exp(-1.0f / static_cast<float>(sr * 0.180)),
        std::exp(-1.0f / static_cast<float>(sr * 0.120)),
        std::exp(-1.0f / static_cast<float>(sr * 0.080))
    };

    const float msWidth = loadParam(apvts, "msWidth", 1.0f);
    const float limDrive = dbToLin(loadParam(apvts, "limDriveDb", 0.0f));
    const float limCeiling = dbToLin(loadParam(apvts, "limCeilingDb", -1.0f));
    const float limRelCoeff = std::exp(-1.0f / static_cast<float>(sr * std::max(0.01f, loadParam(apvts, "limReleaseMs", 80.0f) * 0.001f)));
    const int limLen = static_cast<int>(limDelayL.size());

    float* chL = buffer.getWritePointer(0);
    float* chR = buffer.getWritePointer(1);

    float blockPeakL = 0.0f, blockPeakR = 0.0f;
    float maxGlueGr = 0.0f, maxLimGr = 0.0f;
    float maxBandGr[3] = { 0.0f, 0.0f, 0.0f };
    int sw = scopeWrite.load(std::memory_order_relaxed);

    const float lufsAlpha = 1.0f - std::exp(-1.0f / static_cast<float>(sr * 0.4));
    const float corrAlpha = 1.0f - std::exp(-1.0f / static_cast<float>(sr * 0.25));

    for (int i = 0; i < numSamples; ++i)
    {
        float l = chL[i];
        float r = chR[i];

        if (!bypass)
        {
            // 1. Subtractive / Filtering EQ
            if (subEqOn)
            {
                l = hpfL.processSample(l);
                r = hpfR.processSample(r);
                l = lpfL.processSample(l);
                r = lpfR.processSample(r);
                if (std::abs(notchDb) > 0.05f)
                {
                    l = notchL.processSample(l);
                    r = notchR.processSample(r);
                }
            }

            // 2. Saturation / Tape Color
            if (satOn && satMix > 0.001f)
            {
                const float dryL = l, dryR = r;
                const float bias = satWarmth * 0.18f;
                float wl = std::tanh(l * satDrive + bias) - std::tanh(bias);
                float wr = std::tanh(r * satDrive + bias) - std::tanh(bias);
                const float norm = 1.0f / std::max(0.25f, std::tanh(satDrive));
                wl = satToneL.processSample(wl * norm);
                wr = satToneR.processSample(wr * norm);
                l = dryL * (1.0f - satMix) + wl * satMix;
                r = dryR * (1.0f - satMix) + wr * satMix;
            }

            // 3. Glue Compression (stereo-linked)
            if (glueOn)
            {
                const float det = std::max(std::abs(l), std::abs(r));
                const float c = det > glueEnv ? glueAttCoeff : glueRelCoeff;
                glueEnv = c * glueEnv + (1.0f - c) * det;
                const float envDb = linToDb(glueEnv);
                float grDb = 0.0f;
                if (envDb > glueThresh)
                    grDb = (envDb - glueThresh) * (1.0f - 1.0f / glueRatio);
                maxGlueGr = std::max(maxGlueGr, grDb);
                const float g = dbToLin(-grDb) * glueMakeup;
                const float cl = l * g;
                const float cr = r * g;
                l = l * (1.0f - glueMix) + cl * glueMix;
                r = r * (1.0f - glueMix) + cr * glueMix;
            }

            // 4. Dynamic EQ / 3-Band Multiband
            if (mbOn)
            {
                const float lowL = mbLowLpL.processSample(l);
                const float lowR = mbLowLpR.processSample(r);
                const float restL = mbLowHpL.processSample(l);
                const float restR = mbLowHpR.processSample(r);
                const float midL = mbHighLpL.processSample(restL);
                const float midR = mbHighLpR.processSample(restR);
                const float highL = mbHighHpL.processSample(restL);
                const float highR = mbHighHpR.processSample(restR);

                float bL[3] = { lowL, midL, highL };
                float bR[3] = { lowR, midR, highR };
                float outL = 0.0f, outR = 0.0f;

                for (int b = 0; b < 3; ++b)
                {
                    if (!mbByp[b])
                    {
                        const float det = std::max(std::abs(bL[b]), std::abs(bR[b]));
                        const float c = det > mbEnv[static_cast<size_t>(b)] ? mbAtt[b] : mbRel[b];
                        mbEnv[static_cast<size_t>(b)] = c * mbEnv[static_cast<size_t>(b)] + (1.0f - c) * det;
                        const float envDb = linToDb(mbEnv[static_cast<size_t>(b)]);
                        float grDb = 0.0f;
                        if (envDb > mbThresh[b])
                            grDb = (envDb - mbThresh[b]) * (1.0f - 1.0f / mbRatio[b]);
                        maxBandGr[b] = std::max(maxBandGr[b], grDb);
                        const float g = dbToLin(-grDb) * mbGain[b];
                        bL[b] *= g;
                        bR[b] *= g;
                    }
                    outL += bL[b];
                    outR += bR[b];
                }
                l = outL;
                r = outR;
            }

            // 5. Additive / Mid-Side EQ & Low Mono Maker
            if (msEqOn)
            {
                float mid = 0.5f * (l + r);
                float side = 0.5f * (l - r);
                side = sideHpf.processSample(side);
                mid = midLowShelf.processSample(mid);
                mid = midHighBell.processSample(mid);
                side = sideAirShelf.processSample(side) * msWidth;
                l = mid + side;
                r = mid - side;
            }

            // 6. Brickwall Limiter (2 ms look-ahead)
            if (limOn && limLen > 0)
            {
                const float dl = l * limDrive;
                const float dr = r * limDrive;
                const float peakIn = std::max(std::abs(dl), std::abs(dr));
                const float targetGain = peakIn > limCeiling ? (limCeiling / std::max(1.0e-6f, peakIn)) : 1.0f;
                if (targetGain < limEnv)
                    limEnv = targetGain;
                else
                    limEnv = limRelCoeff * limEnv + (1.0f - limRelCoeff) * targetGain;

                const float delayedL = limDelayL[static_cast<size_t>(limWrite)];
                const float delayedR = limDelayR[static_cast<size_t>(limWrite)];
                limDelayL[static_cast<size_t>(limWrite)] = dl;
                limDelayR[static_cast<size_t>(limWrite)] = dr;
                if (++limWrite >= limLen)
                    limWrite = 0;

                l = std::clamp(delayedL * limEnv, -limCeiling, limCeiling);
                r = std::clamp(delayedR * limEnv, -limCeiling, limCeiling);
                maxLimGr = std::max(maxLimGr, -linToDb(limEnv));
            }
        }

        // Scrub non-finite safety
        if (!std::isfinite(l)) l = 0.0f;
        if (!std::isfinite(r)) r = 0.0f;

        // 7. Non-destructive Metering & Reference
        const float monoSample = 0.5f * (l + r);
        blockPeakL = std::max(blockPeakL, std::abs(l));
        blockPeakR = std::max(blockPeakR, std::abs(r));

        // Approximate K-weighted loudness energy
        const float hp = monoSample - kWeightState1;
        kWeightState1 = 0.994f * kWeightState1 + 0.006f * monoSample;
        lufsMeanSq += lufsAlpha * (hp * hp - lufsMeanSq);

        corrLL += corrAlpha * (l * l - corrLL);
        corrRR += corrAlpha * (r * r - corrRR);
        corrLR += corrAlpha * (l * r - corrLR);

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
    shortTermLufs.store(std::clamp(-0.691f + 10.0f * std::log10(std::max(1.0e-12f, lufsMeanSq)), -60.0f, 6.0f),
                        std::memory_order_relaxed);
    const float denom = std::sqrt(std::max(1.0e-12f, corrLL * corrRR));
    correlation.store(std::clamp(corrLR / denom, -1.0f, 1.0f), std::memory_order_relaxed);
    glueGrDb.store(maxGlueGr, std::memory_order_relaxed);
    limiterGrDb.store(maxLimGr, std::memory_order_relaxed);
    for (int b = 0; b < kNumBands; ++b)
        bandGrDb[static_cast<size_t>(b)].store(maxBandGr[b], std::memory_order_relaxed);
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
