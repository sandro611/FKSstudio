#include "NeverSamplerProcessor.h"
#include "NeverSamplerEditor.h"
#include "CoreInstruments.h"

#include <cmath>

namespace studio::neversampler
{
namespace
{
constexpr double kPi = 3.14159265358979323846;

inline float softLimit(float x) noexcept
{
    const float ax = std::abs(x);
    if (ax <= 0.90f)
        return x;
    const float excess = (ax - 0.90f) / 0.10f;
    const float limited = 0.90f + 0.10f * std::tanh(excess);
    return x >= 0.0f ? limited : -limited;
}

inline float noteToGainRatio(float semitones) noexcept
{
    return std::pow(2.0f, semitones / 12.0f);
}
} // namespace

void NeverSamplerProcessor::SvfState::setCoeffs(double sampleRate, float cutoffHz, float reso01) noexcept
{
    const double sr = juce::jmax(8000.0, sampleRate);
    const double fc = juce::jlimit(30.0, sr * 0.44, static_cast<double>(cutoffHz));
    const double q = 0.70710678 + static_cast<double>(juce::jlimit(0.0f, 1.0f, reso01)) * 9.0;

    g = static_cast<float>(std::tan(kPi * fc / sr));
    k = static_cast<float>(1.0 / q);
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

void NeverSamplerProcessor::SvfState::processSample(int mode, float& l, float& r) noexcept
{
    if (mode == static_cast<int>(FilterMode::Off))
        return;

    const float v3L = l - ic2L;
    const float v1L = a1 * ic1L + a2 * v3L;
    const float v2L = ic2L + a2 * ic1L + a3 * v3L;
    ic1L = 2.0f * v1L - ic1L;
    ic2L = 2.0f * v2L - ic2L;

    const float v3R = r - ic2R;
    const float v1R = a1 * ic1R + a2 * v3R;
    const float v2R = ic2R + a2 * ic1R + a3 * v3R;
    ic1R = 2.0f * v1R - ic1R;
    ic2R = 2.0f * v2R - ic2R;

    switch (static_cast<FilterMode>(mode))
    {
        case FilterMode::LowPass:
            l = v2L;
            r = v2R;
            break;
        case FilterMode::HighPass:
            l = l - k * v1L - v2L;
            r = r - k * v1R - v2R;
            break;
        case FilterMode::BandPass:
            l = v1L;
            r = v1R;
            break;
        case FilterMode::Off:
        default:
            break;
    }
}

void NeverSamplerProcessor::makeLowShelf(BiquadState& bq, double sampleRate, double freqHz, double gainDb) noexcept
{
    if (std::abs(gainDb) < 0.01)
    {
        bq.b0 = 1.0f; bq.b1 = 0.0f; bq.b2 = 0.0f;
        bq.a1 = 0.0f; bq.a2 = 0.0f;
        return;
    }

    const double sr = juce::jmax(8000.0, sampleRate);
    const double fc = juce::jlimit(20.0, sr * 0.45, freqHz);
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * fc / sr;
    const double cosW = std::cos(w0);
    const double sinW = std::sin(w0);
    const double alpha = sinW * 0.70710678;
    const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

    const double b0 = A * ((A + 1.0) - (A - 1.0) * cosW + twoSqrtAAlpha);
    const double b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cosW);
    const double b2 = A * ((A + 1.0) - (A - 1.0) * cosW - twoSqrtAAlpha);
    const double a0 = (A + 1.0) + (A - 1.0) * cosW + twoSqrtAAlpha;
    const double a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cosW);
    const double a2 = (A + 1.0) + (A - 1.0) * cosW - twoSqrtAAlpha;

    const double invA0 = 1.0 / a0;
    bq.b0 = static_cast<float>(b0 * invA0);
    bq.b1 = static_cast<float>(b1 * invA0);
    bq.b2 = static_cast<float>(b2 * invA0);
    bq.a1 = static_cast<float>(a1 * invA0);
    bq.a2 = static_cast<float>(a2 * invA0);
}

void NeverSamplerProcessor::makeHighShelf(BiquadState& bq, double sampleRate, double freqHz, double gainDb) noexcept
{
    if (std::abs(gainDb) < 0.01)
    {
        bq.b0 = 1.0f; bq.b1 = 0.0f; bq.b2 = 0.0f;
        bq.a1 = 0.0f; bq.a2 = 0.0f;
        return;
    }

    const double sr = juce::jmax(8000.0, sampleRate);
    const double fc = juce::jlimit(20.0, sr * 0.45, freqHz);
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * fc / sr;
    const double cosW = std::cos(w0);
    const double sinW = std::sin(w0);
    const double alpha = sinW * 0.70710678;
    const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

    const double b0 = A * ((A + 1.0) + (A - 1.0) * cosW + twoSqrtAAlpha);
    const double b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cosW);
    const double b2 = A * ((A + 1.0) + (A - 1.0) * cosW - twoSqrtAAlpha);
    const double a0 = (A + 1.0) - (A - 1.0) * cosW + twoSqrtAAlpha;
    const double a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cosW);
    const double a2 = (A + 1.0) - (A - 1.0) * cosW - twoSqrtAAlpha;

    const double invA0 = 1.0 / a0;
    bq.b0 = static_cast<float>(b0 * invA0);
    bq.b1 = static_cast<float>(b1 * invA0);
    bq.b2 = static_cast<float>(b2 * invA0);
    bq.a1 = static_cast<float>(a1 * invA0);
    bq.a2 = static_cast<float>(a2 * invA0);
}

void NeverSamplerProcessor::makePeakEq(BiquadState& bq, double sampleRate, double freqHz, double q, double gainDb) noexcept
{
    if (std::abs(gainDb) < 0.01)
    {
        bq.b0 = 1.0f; bq.b1 = 0.0f; bq.b2 = 0.0f;
        bq.a1 = 0.0f; bq.a2 = 0.0f;
        return;
    }

    const double sr = juce::jmax(8000.0, sampleRate);
    const double fc = juce::jlimit(20.0, sr * 0.45, freqHz);
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * fc / sr;
    const double cosW = std::cos(w0);
    const double sinW = std::sin(w0);
    const double alpha = sinW / (2.0 * juce::jmax(0.1, q));

    const double b0 = 1.0 + alpha * A;
    const double b1 = -2.0 * cosW;
    const double b2 = 1.0 - alpha * A;
    const double a0 = 1.0 + alpha / A;
    const double a1 = -2.0 * cosW;
    const double a2 = 1.0 - alpha / A;

    const double invA0 = 1.0 / a0;
    bq.b0 = static_cast<float>(b0 * invA0);
    bq.b1 = static_cast<float>(b1 * invA0);
    bq.b2 = static_cast<float>(b2 * invA0);
    bq.a1 = static_cast<float>(a1 * invA0);
    bq.a2 = static_cast<float>(a2 * invA0);
}

NeverSamplerProcessor::NeverSamplerProcessor()
    : juce::AudioPluginInstance(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    formatManager.registerBasicFormats();
    for (auto& peak : padPeaks)
        peak.store(0.0f, std::memory_order_relaxed);
}

NeverSamplerProcessor::~NeverSamplerProcessor()
{
    for (auto& v : voices)
    {
        v.active = false;
        v.sample.reset();
    }
    retiredSamples.clear();
}

void NeverSamplerProcessor::fillInPluginDescription(juce::PluginDescription& desc) const
{
    if (const auto* info = findCoreInstrument("core.neversampler"))
    {
        desc = makeCoreInstrumentDescription(*info);
        return;
    }

    desc.name = "NeverSampler";
    desc.descriptiveName = "16-pad MPC-style sampler with per-pad ADSR, resonant filter, and 3-band EQ";
    desc.pluginFormatName = coreInstrumentFormatName;
    desc.category = "Sampler";
    desc.manufacturerName = coreInstrumentManufacturer;
    desc.version = "1.0.0";
    desc.fileOrIdentifier = "core.neversampler";
    desc.uniqueId = 0x464B5305;
    desc.deprecatedUid = 0x464B5305;
    desc.isInstrument = true;
    desc.numInputChannels = 0;
    desc.numOutputChannels = 2;
}

void NeverSamplerProcessor::prepareToPlay(double sampleRate, int)
{
    currentSampleRate = juce::jmax(8000.0, sampleRate);
    for (auto& v : voices)
    {
        v.svf.reset();
        v.eqLow.reset();
        v.eqMid.reset();
        v.eqHigh.reset();
    }
}

void NeverSamplerProcessor::releaseResources()
{
}

bool NeverSamplerProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

bool NeverSamplerProcessor::loadSampleForPad(int padIndex, const juce::File& file)
{
    if (padIndex < 0 || padIndex >= numPads || !file.existsAsFile())
        return false;

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    const int numChannels = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));
    const juce::int64 maxLen = static_cast<juce::int64>(reader->sampleRate * 60.0); // cap 60s per pad
    const int numSamples = static_cast<int>(juce::jmin(reader->lengthInSamples, maxLen));

    auto loaded = std::make_shared<PadSample>();
    loaded->buffer.setSize(numChannels, numSamples, false, true, false);
    reader->read(&loaded->buffer, 0, numSamples, 0, true, numChannels > 1);
    loaded->sampleRate = juce::jmax(8000.0, reader->sampleRate);
    loaded->filePath = file.getFullPathName();
    loaded->displayName = file.getFileNameWithoutExtension();

    std::shared_ptr<const PadSample> oldSample;
    {
        const juce::SpinLock::ScopedLockType sl(sampleLock);
        oldSample = std::move(padSamples[static_cast<size_t>(padIndex)]);
        padSamples[static_cast<size_t>(padIndex)] = std::move(loaded);
    }

    if (oldSample != nullptr)
        retireSample(std::move(oldSample));

    return true;
}

void NeverSamplerProcessor::clearPadSample(int padIndex)
{
    if (padIndex < 0 || padIndex >= numPads)
        return;

    std::shared_ptr<const PadSample> oldSample;
    {
        const juce::SpinLock::ScopedLockType sl(sampleLock);
        oldSample = std::move(padSamples[static_cast<size_t>(padIndex)]);
    }

    if (oldSample != nullptr)
        retireSample(std::move(oldSample));
}

std::shared_ptr<const PadSample> NeverSamplerProcessor::getPadSample(int padIndex) const
{
    if (padIndex < 0 || padIndex >= numPads)
        return nullptr;

    const juce::SpinLock::ScopedLockType sl(sampleLock);
    return padSamples[static_cast<size_t>(padIndex)];
}

juce::String NeverSamplerProcessor::getPadSampleName(int padIndex) const
{
    const auto s = getPadSample(padIndex);
    return s != nullptr ? s->displayName : juce::String();
}

juce::String NeverSamplerProcessor::getPadSamplePath(int padIndex) const
{
    const auto s = getPadSample(padIndex);
    return s != nullptr ? s->filePath : juce::String();
}

void NeverSamplerProcessor::retireSample(std::shared_ptr<const PadSample> s)
{
    if (s == nullptr)
        return;
    const juce::SpinLock::ScopedLockType sl(retiredLock);
    retiredSamples.push_back(std::move(s));
}

void NeverSamplerProcessor::reapRetiredSamples()
{
    std::vector<std::shared_ptr<const PadSample>> toDrop;
    {
        const juce::SpinLock::ScopedLockType sl(retiredLock);
        if (!retiredSamples.empty())
            toDrop.swap(retiredSamples);
    }
    toDrop.clear();
}

PadParams NeverSamplerProcessor::getPadParams(int padIndex) const
{
    PadParams p;
    if (padIndex < 0 || padIndex >= numPads)
        return p;

    const auto& ap = atomicParams[static_cast<size_t>(padIndex)];
    p.gain = ap.gain.load(std::memory_order_relaxed);
    p.pan = ap.pan.load(std::memory_order_relaxed);
    p.pitchSemis = ap.pitchSemis.load(std::memory_order_relaxed);
    p.trimStart = ap.trimStart.load(std::memory_order_relaxed);
    p.trimEnd = ap.trimEnd.load(std::memory_order_relaxed);
    p.reverse = ap.reverse.load(std::memory_order_relaxed);
    p.oneShot = ap.oneShot.load(std::memory_order_relaxed);
    p.chokeGroup = ap.chokeGroup.load(std::memory_order_relaxed);
    p.muted = ap.muted.load(std::memory_order_relaxed);
    p.soloed = ap.soloed.load(std::memory_order_relaxed);

    p.attackSec = ap.attackSec.load(std::memory_order_relaxed);
    p.decaySec = ap.decaySec.load(std::memory_order_relaxed);
    p.sustain = ap.sustain.load(std::memory_order_relaxed);
    p.releaseSec = ap.releaseSec.load(std::memory_order_relaxed);

    p.filterMode = ap.filterMode.load(std::memory_order_relaxed);
    p.filterCutoffHz = ap.filterCutoffHz.load(std::memory_order_relaxed);
    p.filterReso = ap.filterReso.load(std::memory_order_relaxed);

    p.eqLowDb = ap.eqLowDb.load(std::memory_order_relaxed);
    p.eqMidDb = ap.eqMidDb.load(std::memory_order_relaxed);
    p.eqHighDb = ap.eqHighDb.load(std::memory_order_relaxed);
    return p;
}

void NeverSamplerProcessor::setPadParams(int padIndex, const PadParams& p)
{
    if (padIndex < 0 || padIndex >= numPads)
        return;

    auto& ap = atomicParams[static_cast<size_t>(padIndex)];
    const float tStart = juce::jlimit(0.0f, 0.98f, p.trimStart);
    const float tEnd = juce::jlimit(tStart + 0.01f, 1.0f, p.trimEnd);

    ap.gain.store(juce::jlimit(0.0f, 1.5f, p.gain), std::memory_order_relaxed);
    ap.pan.store(juce::jlimit(-1.0f, 1.0f, p.pan), std::memory_order_relaxed);
    ap.pitchSemis.store(juce::jlimit(-24.0f, 24.0f, p.pitchSemis), std::memory_order_relaxed);
    ap.trimStart.store(tStart, std::memory_order_relaxed);
    ap.trimEnd.store(tEnd, std::memory_order_relaxed);
    ap.reverse.store(p.reverse, std::memory_order_relaxed);
    ap.oneShot.store(p.oneShot, std::memory_order_relaxed);
    ap.chokeGroup.store(juce::jlimit(0, 4, p.chokeGroup), std::memory_order_relaxed);
    ap.muted.store(p.muted, std::memory_order_relaxed);
    ap.soloed.store(p.soloed, std::memory_order_relaxed);

    ap.attackSec.store(juce::jlimit(0.001f, 2.0f, p.attackSec), std::memory_order_relaxed);
    ap.decaySec.store(juce::jlimit(0.005f, 3.0f, p.decaySec), std::memory_order_relaxed);
    ap.sustain.store(juce::jlimit(0.0f, 1.0f, p.sustain), std::memory_order_relaxed);
    ap.releaseSec.store(juce::jlimit(0.005f, 3.0f, p.releaseSec), std::memory_order_relaxed);

    ap.filterMode.store(juce::jlimit(0, 3, p.filterMode), std::memory_order_relaxed);
    ap.filterCutoffHz.store(juce::jlimit(40.0f, 18000.0f, p.filterCutoffHz), std::memory_order_relaxed);
    ap.filterReso.store(juce::jlimit(0.0f, 1.0f, p.filterReso), std::memory_order_relaxed);

    ap.eqLowDb.store(juce::jlimit(-12.0f, 12.0f, p.eqLowDb), std::memory_order_relaxed);
    ap.eqMidDb.store(juce::jlimit(-12.0f, 12.0f, p.eqMidDb), std::memory_order_relaxed);
    ap.eqHighDb.store(juce::jlimit(-12.0f, 12.0f, p.eqHighDb), std::memory_order_relaxed);
}

void NeverSamplerProcessor::triggerPadFromUi(int padIndex, float velocity01)
{
    if (padIndex < 0 || padIndex >= numPads)
        return;

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    uiFifo.prepareToWrite(1, start1, size1, start2, size2);
    if (size1 > 0)
    {
        uiEvents[static_cast<size_t>(start1)] = { padIndex, true, juce::jlimit(0.1f, 1.0f, velocity01) };
        uiFifo.finishedWrite(1);
    }
}

void NeverSamplerProcessor::releasePadFromUi(int padIndex)
{
    if (padIndex < 0 || padIndex >= numPads)
        return;

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    uiFifo.prepareToWrite(1, start1, size1, start2, size2);
    if (size1 > 0)
    {
        uiEvents[static_cast<size_t>(start1)] = { padIndex, false, 0.0f };
        uiFifo.finishedWrite(1);
    }
}

float NeverSamplerProcessor::getPadPeak(int padIndex) const noexcept
{
    if (padIndex < 0 || padIndex >= numPads)
        return 0.0f;
    return padPeaks[static_cast<size_t>(padIndex)].load(std::memory_order_relaxed);
}

juce::String NeverSamplerProcessor::getPadNoteName(int padIndex)
{
    return juce::MidiMessage::getMidiNoteName(baseMidiNote + padIndex, true, true, 3);
}

void NeverSamplerProcessor::updateVoiceEqAndFilter(Voice& v, const PadParams& p) noexcept
{
    v.svf.setCoeffs(currentSampleRate, p.filterCutoffHz, p.filterReso);
    makeLowShelf(v.eqLow, currentSampleRate, 120.0, static_cast<double>(p.eqLowDb));
    makePeakEq(v.eqMid, currentSampleRate, 1000.0, 1.0, static_cast<double>(p.eqMidDb));
    makeHighShelf(v.eqHigh, currentSampleRate, 6500.0, static_cast<double>(p.eqHighDb));
}

void NeverSamplerProcessor::applyChokeGroup(int chokeGroup, int triggeringPad)
{
    if (chokeGroup <= 0)
        return;

    const float fastFadeRate = 1.0f / static_cast<float>(juce::jmax(1.0, currentSampleRate * 0.008));
    for (auto& v : voices)
    {
        if (v.active && v.chokeGroup == chokeGroup && v.padIndex != triggeringPad)
        {
            v.chokeFade = true;
            v.envStage = EnvStage::Release;
            v.releaseRate = juce::jmax(v.releaseRate, fastFadeRate);
        }
    }
}

void NeverSamplerProcessor::startVoice(int padIndex, float velocity01)
{
    if (padIndex < 0 || padIndex >= numPads)
        return;

    std::shared_ptr<const PadSample> sample;
    {
        const juce::SpinLock::ScopedLockType sl(sampleLock);
        sample = padSamples[static_cast<size_t>(padIndex)];
    }

    if (sample == nullptr || sample->buffer.getNumSamples() <= 1)
        return;

    const PadParams p = getPadParams(padIndex);
    applyChokeGroup(p.chokeGroup, padIndex);

    // Pick free voice or steal oldest
    Voice* target = nullptr;
    uint64_t oldestAge = UINT64_MAX;
    for (auto& v : voices)
    {
        if (!v.active)
        {
            target = &v;
            break;
        }
        if (v.age < oldestAge)
        {
            oldestAge = v.age;
            target = &v;
        }
    }

    if (target == nullptr)
        return;

    if (target->sample != nullptr)
        retireSample(std::move(target->sample));

    const double totalFrames = static_cast<double>(sample->buffer.getNumSamples());
    const double sPos = juce::jlimit(0.0, totalFrames - 2.0, static_cast<double>(p.trimStart) * (totalFrames - 1.0));
    const double ePos = juce::jlimit(sPos + 1.0, totalFrames - 1.0, static_cast<double>(p.trimEnd) * (totalFrames - 1.0));
    const double pitchRatio = static_cast<double>(noteToGainRatio(p.pitchSemis));

    target->active = true;
    target->padIndex = padIndex;
    target->chokeGroup = p.chokeGroup;
    target->oneShot = p.oneShot;
    target->reverse = p.reverse;
    target->startPosition = sPos;
    target->endPosition = ePos;
    target->position = p.reverse ? ePos : sPos;
    target->step = (sample->sampleRate / currentSampleRate) * pitchRatio;
    target->velocity = juce::jlimit(0.05f, 1.0f, velocity01);
    target->age = ++voiceAgeCounter;
    target->chokeFade = false;

    target->attackRate = 1.0f / static_cast<float>(juce::jmax(1.0, currentSampleRate * static_cast<double>(p.attackSec)));
    target->decayRate = 1.0f / static_cast<float>(juce::jmax(1.0, currentSampleRate * static_cast<double>(p.decaySec)));
    target->sustainLevel = p.sustain;
    target->releaseRate = 1.0f / static_cast<float>(juce::jmax(1.0, currentSampleRate * static_cast<double>(p.releaseSec)));
    target->envStage = EnvStage::Attack;
    target->envLevel = 0.0f;

    target->svf.reset();
    target->eqLow.reset();
    target->eqMid.reset();
    target->eqHigh.reset();
    updateVoiceEqAndFilter(*target, p);

    target->sample = std::move(sample);
}

void NeverSamplerProcessor::releasePadVoices(int padIndex)
{
    const PadParams p = getPadParams(padIndex);
    if (p.oneShot)
        return;

    const float relRate = 1.0f / static_cast<float>(juce::jmax(1.0, currentSampleRate * static_cast<double>(p.releaseSec)));
    for (auto& v : voices)
    {
        if (v.active && v.padIndex == padIndex && !v.oneShot && v.envStage != EnvStage::Release)
        {
            v.envStage = EnvStage::Release;
            v.releaseRate = relRate;
        }
    }
}

void NeverSamplerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    if (buffer.getNumChannels() < 2 || numSamples <= 0)
        return;

    // Drain UI pad triggers
    {
        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        uiFifo.prepareToRead(uiFifo.getNumReady(), start1, size1, start2, size2);
        for (int i = 0; i < size1; ++i)
        {
            const auto& ev = uiEvents[static_cast<size_t>(start1 + i)];
            if (ev.isNoteOn)
                startVoice(ev.padIndex, ev.velocity);
            else
                releasePadVoices(ev.padIndex);
        }
        for (int i = 0; i < size2; ++i)
        {
            const auto& ev = uiEvents[static_cast<size_t>(start2 + i)];
            if (ev.isNoteOn)
                startVoice(ev.padIndex, ev.velocity);
            else
                releasePadVoices(ev.padIndex);
        }
        uiFifo.finishedRead(size1 + size2);
    }

    // Handle MIDI input
    for (const auto metadata : midi)
    {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn())
        {
            const int pad = msg.getNoteNumber() - baseMidiNote;
            if (pad >= 0 && pad < numPads)
                startVoice(pad, msg.getFloatVelocity());
        }
        else if (msg.isNoteOff())
        {
            const int pad = msg.getNoteNumber() - baseMidiNote;
            if (pad >= 0 && pad < numPads)
                releasePadVoices(pad);
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            const float fastFade = 1.0f / static_cast<float>(juce::jmax(1.0, currentSampleRate * 0.01));
            for (auto& v : voices)
            {
                if (v.active)
                {
                    v.envStage = EnvStage::Release;
                    v.releaseRate = fastFade;
                }
            }
        }
    }

    // Check solo state once per block
    bool anySolo = false;
    std::array<PadParams, numPads> blockParams;
    for (int i = 0; i < numPads; ++i)
    {
        blockParams[static_cast<size_t>(i)] = getPadParams(i);
        if (blockParams[static_cast<size_t>(i)].soloed)
            anySolo = true;
    }

    std::array<float, numPads> blockPadPeaks {};
    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getWritePointer(1);

    for (auto& v : voices)
    {
        if (!v.active || v.sample == nullptr)
            continue;

        const auto padIdx = static_cast<size_t>(v.padIndex);
        const auto& p = blockParams[padIdx];
        const bool audible = anySolo ? p.soloed : !p.muted;

        // Live-update filter/EQ coefficients once per block
        updateVoiceEqAndFilter(v, p);
        v.step = (v.sample->sampleRate / currentSampleRate) * static_cast<double>(noteToGainRatio(p.pitchSemis));

        const float angle = (p.pan + 1.0f) * 0.25f * static_cast<float>(kPi);
        const float panL = std::cos(angle);
        const float panR = std::sin(angle);
        const float voiceGain = p.gain * v.velocity * (audible ? 1.0f : 0.0f);

        const auto& src = v.sample->buffer;
        const int srcCh = src.getNumChannels();
        const int srcLen = src.getNumSamples();
        const float* srcL = src.getReadPointer(0);
        const float* srcR = srcCh > 1 ? src.getReadPointer(1) : srcL;

        float vPeak = 0.0f;

        for (int s = 0; s < numSamples; ++s)
        {
            if (v.position < v.startPosition || v.position > v.endPosition)
            {
                v.active = false;
                break;
            }

            const int i0 = juce::jlimit(0, srcLen - 1, static_cast<int>(v.position));
            const int i1 = juce::jmin(srcLen - 1, i0 + 1);
            const float frac = static_cast<float>(v.position - static_cast<double>(i0));

            float sl = srcL[i0] + (srcL[i1] - srcL[i0]) * frac;
            float sr = srcR[i0] + (srcR[i1] - srcR[i0]) * frac;

            // Advance envelope
            switch (v.envStage)
            {
                case EnvStage::Attack:
                    v.envLevel += v.attackRate;
                    if (v.envLevel >= 1.0f)
                    {
                        v.envLevel = 1.0f;
                        v.envStage = EnvStage::Decay;
                    }
                    break;
                case EnvStage::Decay:
                    v.envLevel -= (v.envLevel - v.sustainLevel) * juce::jmin(1.0f, v.decayRate * 4.5f);
                    if (std::abs(v.envLevel - v.sustainLevel) < 0.001f)
                    {
                        v.envLevel = v.sustainLevel;
                        v.envStage = EnvStage::Sustain;
                    }
                    break;
                case EnvStage::Sustain:
                    v.envLevel = v.sustainLevel;
                    break;
                case EnvStage::Release:
                    v.envLevel -= v.releaseRate;
                    if (v.envLevel <= 0.0005f)
                    {
                        v.envLevel = 0.0f;
                        v.active = false;
                    }
                    break;
                case EnvStage::Idle:
                default:
                    v.envLevel = 0.0f;
                    v.active = false;
                    break;
            }

            if (!v.active)
                break;

            // Filter -> 3-band EQ
            v.svf.processSample(p.filterMode, sl, sr);
            v.eqLow.processSample(sl, sr);
            v.eqMid.processSample(sl, sr);
            v.eqHigh.processSample(sl, sr);

            const float envGain = v.envLevel * voiceGain;
            const float outSampleL = sl * envGain * panL;
            const float outSampleR = sr * envGain * panR;

            outL[s] += outSampleL;
            outR[s] += outSampleR;

            const float mag = juce::jmax(std::abs(outSampleL), std::abs(outSampleR));
            if (mag > vPeak)
                vPeak = mag;

            v.position += v.reverse ? -v.step : v.step;
        }

        if (vPeak > blockPadPeaks[padIdx])
            blockPadPeaks[padIdx] = vPeak;

        if (!v.active && v.sample != nullptr)
            retireSample(std::move(v.sample));
    }

    // Master gain + soft limiter + metering
    const float mGain = masterGain.load(std::memory_order_relaxed);
    float pkL = 0.0f;
    float pkR = 0.0f;
    for (int s = 0; s < numSamples; ++s)
    {
        const float l = softLimit(outL[s] * mGain);
        const float r = softLimit(outR[s] * mGain);
        outL[s] = l;
        outR[s] = r;
        const float al = std::abs(l);
        const float ar = std::abs(r);
        if (al > pkL) pkL = al;
        if (ar > pkR) pkR = ar;
    }

    for (size_t i = 0; i < static_cast<size_t>(numPads); ++i)
    {
        const float prev = padPeaks[i].load(std::memory_order_relaxed);
        const float decayed = prev * 0.85f;
        padPeaks[i].store(juce::jmax(blockPadPeaks[i], decayed), std::memory_order_relaxed);
    }

    const float prevL = masterPeakL.load(std::memory_order_relaxed) * 0.86f;
    const float prevR = masterPeakR.load(std::memory_order_relaxed) * 0.86f;
    masterPeakL.store(juce::jmax(pkL, prevL), std::memory_order_relaxed);
    masterPeakR.store(juce::jmax(pkR, prevR), std::memory_order_relaxed);
}

juce::AudioProcessorEditor* NeverSamplerProcessor::createEditor()
{
    return createNeverSamplerEditor(*this);
}

void NeverSamplerProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    juce::XmlElement root("NeverSamplerState");
    root.setAttribute("version", 1);
    root.setAttribute("masterGain", static_cast<double>(getMasterGain()));
    root.setAttribute("selectedPad", getSelectedPad());

    for (int i = 0; i < numPads; ++i)
    {
        const PadParams p = getPadParams(i);
        auto* padXml = root.createNewChildElement("Pad");
        padXml->setAttribute("index", i);
        padXml->setAttribute("samplePath", getPadSamplePath(i));
        padXml->setAttribute("gain", static_cast<double>(p.gain));
        padXml->setAttribute("pan", static_cast<double>(p.pan));
        padXml->setAttribute("pitchSemis", static_cast<double>(p.pitchSemis));
        padXml->setAttribute("trimStart", static_cast<double>(p.trimStart));
        padXml->setAttribute("trimEnd", static_cast<double>(p.trimEnd));
        padXml->setAttribute("reverse", p.reverse);
        padXml->setAttribute("oneShot", p.oneShot);
        padXml->setAttribute("chokeGroup", p.chokeGroup);
        padXml->setAttribute("muted", p.muted);
        padXml->setAttribute("soloed", p.soloed);
        padXml->setAttribute("attackSec", static_cast<double>(p.attackSec));
        padXml->setAttribute("decaySec", static_cast<double>(p.decaySec));
        padXml->setAttribute("sustain", static_cast<double>(p.sustain));
        padXml->setAttribute("releaseSec", static_cast<double>(p.releaseSec));
        padXml->setAttribute("filterMode", p.filterMode);
        padXml->setAttribute("filterCutoffHz", static_cast<double>(p.filterCutoffHz));
        padXml->setAttribute("filterReso", static_cast<double>(p.filterReso));
        padXml->setAttribute("eqLowDb", static_cast<double>(p.eqLowDb));
        padXml->setAttribute("eqMidDb", static_cast<double>(p.eqMidDb));
        padXml->setAttribute("eqHighDb", static_cast<double>(p.eqHighDb));
    }

    copyXmlToBinary(root, destData);
}

bool NeverSamplerProcessor::saveKitToFile(const juce::File& kitFile, int& samplesSavedOut) const
{
    samplesSavedOut = 0;
    const juce::File targetFile = kitFile.hasFileExtension(".fkskit")
        ? kitFile
        : kitFile.withFileExtension(".fkskit");

    const juce::File parentDir = targetFile.getParentDirectory();
    if (!parentDir.exists() && !parentDir.createDirectory())
        return false;

    const juce::String kitBaseName = targetFile.getFileNameWithoutExtension().trim();
    if (kitBaseName.isEmpty())
        return false;

    const juce::String samplesDirName = kitBaseName + "_samples";
    const juce::File samplesDir = parentDir.getChildFile(samplesDirName);

    juce::XmlElement root("NeverSamplerKit");
    root.setAttribute("version", 1);
    root.setAttribute("name", kitBaseName);
    root.setAttribute("masterGain", static_cast<double>(getMasterGain()));
    root.setAttribute("selectedPad", getSelectedPad());

    for (int i = 0; i < numPads; ++i)
    {
        const PadParams p = getPadParams(i);
        auto* padXml = root.createNewChildElement("Pad");
        padXml->setAttribute("index", i);

        juce::String relativeSamplePath;
        const auto sample = getPadSample(i);
        if (sample != nullptr && sample->buffer.getNumSamples() > 0)
        {
            if (!samplesDir.exists() && !samplesDir.createDirectory())
                return false;

            const juce::String safeName = juce::File::createLegalFileName(
                sample->displayName.isNotEmpty() ? sample->displayName : ("pad_" + juce::String(i + 1)));
            const juce::File srcFile(sample->filePath);
            const juce::String padPrefix = juce::String::formatted("P%02d_", i + 1);

            if (srcFile.existsAsFile())
            {
                const juce::String ext = srcFile.getFileExtension().isNotEmpty()
                    ? srcFile.getFileExtension()
                    : juce::String(".wav");
                const juce::File destFile = samplesDir.getChildFile(padPrefix + safeName + ext);
                if (srcFile == destFile || srcFile.copyFileTo(destFile))
                {
                    relativeSamplePath = samplesDirName + "/" + destFile.getFileName();
                    ++samplesSavedOut;
                }
            }
            else
            {
                // Fallback: write in-memory buffer as 24-bit WAV
                const juce::File destFile = samplesDir.getChildFile(padPrefix + safeName + ".wav");
                juce::WavAudioFormat wavFormat;
                std::unique_ptr<juce::FileOutputStream> outStream(destFile.createOutputStream());
                if (outStream != nullptr)
                {
                    std::unique_ptr<juce::AudioFormatWriter> writer(
                        wavFormat.createWriterFor(outStream.get(),
                                                  sample->sampleRate,
                                                  static_cast<unsigned int>(sample->buffer.getNumChannels()),
                                                  24,
                                                  {},
                                                  0));
                    if (writer != nullptr)
                    {
                        outStream.release();
                        writer->writeFromAudioSampleBuffer(sample->buffer, 0, sample->buffer.getNumSamples());
                        relativeSamplePath = samplesDirName + "/" + destFile.getFileName();
                        ++samplesSavedOut;
                    }
                }
            }
        }

        padXml->setAttribute("relativeSamplePath", relativeSamplePath);
        padXml->setAttribute("gain", static_cast<double>(p.gain));
        padXml->setAttribute("pan", static_cast<double>(p.pan));
        padXml->setAttribute("pitchSemis", static_cast<double>(p.pitchSemis));
        padXml->setAttribute("trimStart", static_cast<double>(p.trimStart));
        padXml->setAttribute("trimEnd", static_cast<double>(p.trimEnd));
        padXml->setAttribute("reverse", p.reverse);
        padXml->setAttribute("oneShot", p.oneShot);
        padXml->setAttribute("chokeGroup", p.chokeGroup);
        padXml->setAttribute("muted", p.muted);
        padXml->setAttribute("soloed", p.soloed);
        padXml->setAttribute("attackSec", static_cast<double>(p.attackSec));
        padXml->setAttribute("decaySec", static_cast<double>(p.decaySec));
        padXml->setAttribute("sustain", static_cast<double>(p.sustain));
        padXml->setAttribute("releaseSec", static_cast<double>(p.releaseSec));
        padXml->setAttribute("filterMode", p.filterMode);
        padXml->setAttribute("filterCutoffHz", static_cast<double>(p.filterCutoffHz));
        padXml->setAttribute("filterReso", static_cast<double>(p.filterReso));
        padXml->setAttribute("eqLowDb", static_cast<double>(p.eqLowDb));
        padXml->setAttribute("eqMidDb", static_cast<double>(p.eqMidDb));
        padXml->setAttribute("eqHighDb", static_cast<double>(p.eqHighDb));
    }

    return root.writeTo(targetFile);
}

bool NeverSamplerProcessor::loadKitFromFile(const juce::File& kitFile, int& samplesLoadedOut)
{
    samplesLoadedOut = 0;
    if (!kitFile.existsAsFile())
        return false;

    std::unique_ptr<juce::XmlElement> root(juce::XmlDocument::parse(kitFile));
    if (root == nullptr || !root->hasTagName("NeverSamplerKit"))
        return false;

    const juce::File parentDir = kitFile.getParentDirectory();
    setMasterGain(static_cast<float>(root->getDoubleAttribute("masterGain", 0.85)));
    setSelectedPad(root->getIntAttribute("selectedPad", 0));

    for (int i = 0; i < numPads; ++i)
        clearPadSample(i);

    for (auto* padXml : root->getChildWithTagNameIterator("Pad"))
    {
        const int i = padXml->getIntAttribute("index", -1);
        if (i < 0 || i >= numPads)
            continue;

        PadParams p;
        p.gain = static_cast<float>(padXml->getDoubleAttribute("gain", 0.85));
        p.pan = static_cast<float>(padXml->getDoubleAttribute("pan", 0.0));
        p.pitchSemis = static_cast<float>(padXml->getDoubleAttribute("pitchSemis", 0.0));
        p.trimStart = static_cast<float>(padXml->getDoubleAttribute("trimStart", 0.0));
        p.trimEnd = static_cast<float>(padXml->getDoubleAttribute("trimEnd", 1.0));
        p.reverse = padXml->getBoolAttribute("reverse", false);
        p.oneShot = padXml->getBoolAttribute("oneShot", true);
        p.chokeGroup = padXml->getIntAttribute("chokeGroup", 0);
        p.muted = padXml->getBoolAttribute("muted", false);
        p.soloed = padXml->getBoolAttribute("soloed", false);
        p.attackSec = static_cast<float>(padXml->getDoubleAttribute("attackSec", 0.002));
        p.decaySec = static_cast<float>(padXml->getDoubleAttribute("decaySec", 0.12));
        p.sustain = static_cast<float>(padXml->getDoubleAttribute("sustain", 1.0));
        p.releaseSec = static_cast<float>(padXml->getDoubleAttribute("releaseSec", 0.08));
        p.filterMode = padXml->getIntAttribute("filterMode", 0);
        p.filterCutoffHz = static_cast<float>(padXml->getDoubleAttribute("filterCutoffHz", 18000.0));
        p.filterReso = static_cast<float>(padXml->getDoubleAttribute("filterReso", 0.15));
        p.eqLowDb = static_cast<float>(padXml->getDoubleAttribute("eqLowDb", 0.0));
        p.eqMidDb = static_cast<float>(padXml->getDoubleAttribute("eqMidDb", 0.0));
        p.eqHighDb = static_cast<float>(padXml->getDoubleAttribute("eqHighDb", 0.0));
        setPadParams(i, p);

        const juce::String relPath = padXml->getStringAttribute("relativeSamplePath");
        if (relPath.isNotEmpty())
        {
            const juce::File resolved = parentDir.getChildFile(relPath);
            if (resolved.existsAsFile() && loadSampleForPad(i, resolved))
                ++samplesLoadedOut;
        }
    }

    return true;
}

void NeverSamplerProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> root(getXmlFromBinary(data, sizeInBytes));
    if (root == nullptr || !root->hasTagName("NeverSamplerState"))
        return;

    setMasterGain(static_cast<float>(root->getDoubleAttribute("masterGain", 0.85)));
    setSelectedPad(root->getIntAttribute("selectedPad", 0));

    for (auto* padXml : root->getChildWithTagNameIterator("Pad"))
    {
        const int i = padXml->getIntAttribute("index", -1);
        if (i < 0 || i >= numPads)
            continue;

        PadParams p;
        p.gain = static_cast<float>(padXml->getDoubleAttribute("gain", 0.85));
        p.pan = static_cast<float>(padXml->getDoubleAttribute("pan", 0.0));
        p.pitchSemis = static_cast<float>(padXml->getDoubleAttribute("pitchSemis", 0.0));
        p.trimStart = static_cast<float>(padXml->getDoubleAttribute("trimStart", 0.0));
        p.trimEnd = static_cast<float>(padXml->getDoubleAttribute("trimEnd", 1.0));
        p.reverse = padXml->getBoolAttribute("reverse", false);
        p.oneShot = padXml->getBoolAttribute("oneShot", true);
        p.chokeGroup = padXml->getIntAttribute("chokeGroup", 0);
        p.muted = padXml->getBoolAttribute("muted", false);
        p.soloed = padXml->getBoolAttribute("soloed", false);
        p.attackSec = static_cast<float>(padXml->getDoubleAttribute("attackSec", 0.002));
        p.decaySec = static_cast<float>(padXml->getDoubleAttribute("decaySec", 0.12));
        p.sustain = static_cast<float>(padXml->getDoubleAttribute("sustain", 1.0));
        p.releaseSec = static_cast<float>(padXml->getDoubleAttribute("releaseSec", 0.08));
        p.filterMode = padXml->getIntAttribute("filterMode", 0);
        p.filterCutoffHz = static_cast<float>(padXml->getDoubleAttribute("filterCutoffHz", 18000.0));
        p.filterReso = static_cast<float>(padXml->getDoubleAttribute("filterReso", 0.15));
        p.eqLowDb = static_cast<float>(padXml->getDoubleAttribute("eqLowDb", 0.0));
        p.eqMidDb = static_cast<float>(padXml->getDoubleAttribute("eqMidDb", 0.0));
        p.eqHighDb = static_cast<float>(padXml->getDoubleAttribute("eqHighDb", 0.0));
        setPadParams(i, p);

        const juce::String path = padXml->getStringAttribute("samplePath");
        if (path.isNotEmpty())
        {
            const juce::File f(path);
            if (f.existsAsFile())
                loadSampleForPad(i, f);
        }
        else
        {
            clearPadSample(i);
        }
    }
}
} // namespace studio::neversampler
