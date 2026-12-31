#include "DustyDeckEngine.h"
#include "../TrackerEngine.h"
#include "StemSeparatorDSP.h"
#include "DustyDeckAnalyzer.h"

#include <algorithm>
#include <cmath>

namespace studio
{
struct DustyDeckStretchPool
{
    ft::StretchTables tables;
    std::array<std::unique_ptr<ft::StretchEngine>, 5> engines;

    void prepare()
    {
        tables.prepare();
        if (engines[0] == nullptr)
        {
            engines[0] = std::make_unique<ft::Stretcher>();
            engines[1] = std::make_unique<ft::WsolaStretcher>();
            engines[2] = std::make_unique<ft::PaulOriginalStretcher>();
            engines[3] = std::make_unique<ft::GranularStretcher>();
            engines[4] = std::make_unique<ft::EsolaStretcher>();
        }
        for (auto& e : engines)
            if (e != nullptr && !e->isAllocated())
                e->allocate();
    }

    ft::StretchEngine* getEngine(int mode) const noexcept
    {
        const int idx = mode - 1;
        if (idx >= 0 && idx < 5)
            return engines[static_cast<size_t>(idx)].get();
        return nullptr;
    }

    void stopAll() noexcept
    {
        for (auto& e : engines)
            if (e != nullptr)
                e->stop();
    }
};

DustyDeckEngine::DeckState::DeckState()
{
    for (auto& c : cueSamples)
        c.store(-1.0, std::memory_order_relaxed);
}

DustyDeckEngine::DeckState::~DeckState() = default;

namespace
{
constexpr double kPi = 3.14159265358979323846;

float eqNormToDb(float norm) noexcept
{
    const float n = juce::jlimit(0.0f, 1.0f, norm);
    if (n <= 0.5f)
        return (n * 2.0f - 1.0f) * 24.0f;
    return (n - 0.5f) * 2.0f * 12.0f;
}
} // namespace

void DustyDeckBiquad::setLowShelf(double sr, double freq, double gainDb) noexcept
{
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * juce::jlimit(20.0, sr * 0.45, freq) / sr;
    const double cosW = std::cos(w0);
    const double sinW = std::sin(w0);
    const double alpha = sinW * 0.5 * std::sqrt(2.0);
    const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

    const double a0 = (A + 1.0) + (A - 1.0) * cosW + twoSqrtAAlpha;
    b0 = static_cast<float>((A * ((A + 1.0) - (A - 1.0) * cosW + twoSqrtAAlpha)) / a0);
    b1 = static_cast<float>((2.0 * A * ((A - 1.0) - (A + 1.0) * cosW)) / a0);
    b2 = static_cast<float>((A * ((A + 1.0) - (A - 1.0) * cosW - twoSqrtAAlpha)) / a0);
    a1 = static_cast<float>((-2.0 * ((A - 1.0) + (A + 1.0) * cosW)) / a0);
    a2 = static_cast<float>(((A + 1.0) + (A - 1.0) * cosW - twoSqrtAAlpha) / a0);
}

void DustyDeckBiquad::setHighShelf(double sr, double freq, double gainDb) noexcept
{
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * juce::jlimit(20.0, sr * 0.45, freq) / sr;
    const double cosW = std::cos(w0);
    const double sinW = std::sin(w0);
    const double alpha = sinW * 0.5 * std::sqrt(2.0);
    const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

    const double a0 = (A + 1.0) - (A - 1.0) * cosW + twoSqrtAAlpha;
    b0 = static_cast<float>((A * ((A + 1.0) + (A - 1.0) * cosW + twoSqrtAAlpha)) / a0);
    b1 = static_cast<float>((-2.0 * A * ((A - 1.0) + (A + 1.0) * cosW)) / a0);
    b2 = static_cast<float>((A * ((A + 1.0) + (A - 1.0) * cosW - twoSqrtAAlpha)) / a0);
    a1 = static_cast<float>((2.0 * ((A - 1.0) - (A + 1.0) * cosW)) / a0);
    a2 = static_cast<float>(((A + 1.0) - (A - 1.0) * cosW - twoSqrtAAlpha) / a0);
}

void DustyDeckBiquad::setPeaking(double sr, double freq, double q, double gainDb) noexcept
{
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * juce::jlimit(20.0, sr * 0.45, freq) / sr;
    const double cosW = std::cos(w0);
    const double sinW = std::sin(w0);
    const double alpha = sinW / (2.0 * q);

    const double a0 = 1.0 + alpha / A;
    b0 = static_cast<float>((1.0 + alpha * A) / a0);
    b1 = static_cast<float>((-2.0 * cosW) / a0);
    b2 = static_cast<float>((1.0 - alpha * A) / a0);
    a1 = static_cast<float>((-2.0 * cosW) / a0);
    a2 = static_cast<float>((1.0 - alpha / A) / a0);
}

void DustyDeckBiquad::setLowPass(double sr, double freq, double q) noexcept
{
    const double w0 = 2.0 * kPi * juce::jlimit(25.0, sr * 0.46, freq) / sr;
    const double cosW = std::cos(w0);
    const double sinW = std::sin(w0);
    const double alpha = sinW / (2.0 * q);
    const double a0 = 1.0 + alpha;
    b0 = static_cast<float>(((1.0 - cosW) * 0.5) / a0);
    b1 = static_cast<float>((1.0 - cosW) / a0);
    b2 = b0;
    a1 = static_cast<float>((-2.0 * cosW) / a0);
    a2 = static_cast<float>((1.0 - alpha) / a0);
}

void DustyDeckBiquad::setHighPass(double sr, double freq, double q) noexcept
{
    const double w0 = 2.0 * kPi * juce::jlimit(20.0, sr * 0.46, freq) / sr;
    const double cosW = std::cos(w0);
    const double sinW = std::sin(w0);
    const double alpha = sinW / (2.0 * q);
    const double a0 = 1.0 + alpha;
    b0 = static_cast<float>(((1.0 + cosW) * 0.5) / a0);
    b1 = static_cast<float>(-(1.0 + cosW) / a0);
    b2 = b0;
    a1 = static_cast<float>((-2.0 * cosW) / a0);
    a2 = static_cast<float>((1.0 - alpha) / a0);
}

//==============================================================================
DustyDeckEngine::DustyDeckEngine()
{
    for (auto& d : decks)
        d.stretchPool = std::make_unique<DustyDeckStretchPool>();
    prepare(44100.0, 512);
}

DustyDeckEngine::~DustyDeckEngine()
{
    juce::String ignored;
    stopRecording(ignored);
    recordThread.stopThread(1500);
    release();
}

void DustyDeckEngine::prepare(double sampleRate, int)
{
    hostSampleRate = sampleRate > 8000.0 ? sampleRate : 44100.0;
    const size_t maxDelay = static_cast<size_t>(hostSampleRate * 2.0) + 64;
    const size_t c1 = static_cast<size_t>(hostSampleRate * 0.031) + 16;
    const size_t c2 = static_cast<size_t>(hostSampleRate * 0.043) + 16;
    const size_t maxBeatRepeat = static_cast<size_t>(hostSampleRate * 2.0) + 64;

    for (auto& d : decks)
    {
        d.delayL.assign(maxDelay, 0.0f);
        d.delayR.assign(maxDelay, 0.0f);
        d.delayWrite = 0;

        d.combL1.assign(c1, 0.0f);
        d.combR1.assign(c1, 0.0f);
        d.combL2.assign(c2, 0.0f);
        d.combR2.assign(c2, 0.0f);
        d.combPos1 = 0;
        d.combPos2 = 0;
        d.revLpL = 0.0f;
        d.revLpR = 0.0f;

        d.beatRepeatL.assign(maxBeatRepeat, 0.0f);
        d.beatRepeatR.assign(maxBeatRepeat, 0.0f);
        d.beatRepeatWrite = 0;
        d.beatRepeatRead = 0;
        d.beatRepeatLen = 0;
        d.beatRepeatStart = 0;
        d.beatRepeatEnd = 0;
        d.beatRepeatWasActive = false;
        d.beatRepeatMix = 0.0f;

        for (size_t c = 0; c < 2; ++c)
        {
            d.lowShelf[c].reset();
            d.midPeak[c].reset();
            d.highShelf[c].reset();
            d.biFilter[c].reset();
        }
        d.lastEqLow = -1.0f;
        d.lastEqMid = -1.0f;
        d.lastEqHigh = -1.0f;
        d.lastFilter = -99.0f;
        d.gritCounter = 0;
        d.gritHoldL = 0.0f;
        d.gritHoldR = 0.0f;
        if (d.stretchPool != nullptr)
            d.stretchPool->prepare();
        d.stretchDirty.store(true, std::memory_order_relaxed);
    }
}

void DustyDeckEngine::release()
{
}

void DustyDeckEngine::updatePeakAtomic(std::atomic<float>& target, float value) noexcept
{
    float prev = target.load(std::memory_order_relaxed);
    while (value > prev && !target.compare_exchange_weak(prev, value, std::memory_order_relaxed))
    {
    }
}

std::vector<float> DustyDeckEngine::buildOverview(const juce::AudioBuffer<float>& buf, int numBins)
{
    const int n = buf.getNumSamples();
    const int ch = buf.getNumChannels();
    if (n <= 0 || ch <= 0 || numBins <= 0)
        return {};
    std::vector<float> peaks(static_cast<size_t>(numBins), 0.0f);
    const double step = static_cast<double>(n) / static_cast<double>(numBins);
    float globalMax = 0.001f;
    for (int b = 0; b < numBins; ++b)
    {
        const int s0 = juce::jlimit(0, n - 1, static_cast<int>(b * step));
        const int s1 = juce::jlimit(s0 + 1, n, static_cast<int>((b + 1) * step));
        float m = 0.0f;
        const int stride = juce::jmax(1, (s1 - s0) / 64);
        for (int i = s0; i < s1; i += stride)
        {
            float v = std::abs(buf.getSample(0, i));
            if (ch > 1)
                v = juce::jmax(v, std::abs(buf.getSample(1, i)));
            if (v > m)
                m = v;
        }
        peaks[static_cast<size_t>(b)] = m;
        if (m > globalMax)
            globalMax = m;
    }
    const float inv = 1.0f / globalMax;
    for (auto& p : peaks)
        p *= inv;
    return peaks;
}

namespace
{
// Uses the built-in StemSeparatorDSP (LR4 24 dB/oct + transient isolation)
// to extract a clean kick-drum onset envelope at ~200 Hz.
std::vector<float> buildKickOnsetEnvelope(const juce::AudioBuffer<float>& buf, double sr, int startSample, int numSamples, double& outEnvRate)
{
    const int hop = juce::jmax(1, static_cast<int>(sr / 200.0));
    outEnvRate = sr / static_cast<double>(hop);
    const int envLen = numSamples / hop;
    if (envLen < 100)
        return {};

    stems::StemSeparatorDSP sep;
    sep.prepare(sr);
    stems::LR4Filter kickLp;
    kickLp.setLowPass(sr, 140.0);

    std::vector<float> kickEnv(static_cast<size_t>(envLen), 0.0f);
    std::vector<float> drumEnv(static_cast<size_t>(envLen), 0.0f);
    std::array<float, stems::kNumStems> sL {}, sR {};

    const int nTotal = buf.getNumSamples();
    const int ch = buf.getNumChannels();
    const float* lPtr = buf.getReadPointer(0);
    const float* rPtr = (ch > 1) ? buf.getReadPointer(1) : lPtr;

    double kickTotal = 0.0;
    double drumTotal = 0.0;

    for (int e = 0; e < envLen; ++e)
    {
        const int p = startSample + e * hop;
        const int cnt = juce::jmin(hop, nTotal - p);
        float kSum = 0.0f;
        float dSum = 0.0f;
        for (int i = 0; i < cnt; ++i)
        {
            sep.splitFrame(lPtr[p + i], rPtr[p + i], 0.85f, sL, sR);
            const float dMono = 0.5f * (sL[stems::StemDrums] + sR[stems::StemDrums]);
            const float kMono = kickLp.process(dMono);
            kSum += kMono * kMono;
            dSum += dMono * dMono;
        }
        const float inv = 1.0f / static_cast<float>(juce::jmax(1, cnt));
        const float kr = std::sqrt(kSum * inv);
        const float dr = std::sqrt(dSum * inv);
        kickEnv[static_cast<size_t>(e)] = kr;
        drumEnv[static_cast<size_t>(e)] = dr;
        kickTotal += static_cast<double>(kr);
        drumTotal += static_cast<double>(dr);
    }

    // Prefer isolated kick-band envelope; fall back to full drum stem if track has minimal sub kick
    const bool useKick = (kickTotal > drumTotal * 0.12 && kickTotal > 1.0e-4);
    const auto& srcEnv = useKick ? kickEnv : drumEnv;

    // Positive first-difference onset strength (sharpens kick attack, ignores sustain)
    // Subtract slow local floor so sustained synth pads don't create false peaks
    std::vector<float> onset(static_cast<size_t>(envLen), 0.0f);
    double sumOn = 0.0;
    for (int e = 1; e < envLen; ++e)
    {
        const float diff = srcEnv[static_cast<size_t>(e)] - srcEnv[static_cast<size_t>(e - 1)];
        const float v = (diff > 0.0f) ? diff : 0.0f;
        onset[static_cast<size_t>(e)] = v;
        sumOn += static_cast<double>(v);
    }
    const float floorVal = static_cast<float>((sumOn / static_cast<double>(juce::jmax(1, envLen))) * 0.35);
    for (int e = 1; e < envLen; ++e)
    {
        const float v = onset[static_cast<size_t>(e)] - floorVal;
        onset[static_cast<size_t>(e)] = (v > 0.0f) ? v : 0.0f;
    }
    return onset;
}

static int pickBestKickWindowStart(const juce::AudioBuffer<float>& buf, double sr, int winLen)
{
    const int n = buf.getNumSamples();
    if (n <= winLen + static_cast<int>(sr * 10.0))
        return 0;
    // Sample 3 candidate windows (15%, 35%, 55%) and pick the one with strongest low-end RMS
    // so quiet intros or ambient breakdowns never hijack BPM or beat-grid detection.
    const int ch = buf.getNumChannels();
    const float* lPtr = buf.getReadPointer(0);
    const float* rPtr = (ch > 1) ? buf.getReadPointer(1) : lPtr;
    const float aLp = static_cast<float>(1.0 - std::exp(-2.0 * 3.14159265358979323846 * 150.0 / juce::jmax(8000.0, sr)));
    const int cands[3] = {
        juce::jlimit(0, n - winLen, static_cast<int>(n * 0.15)),
        juce::jlimit(0, n - winLen, static_cast<int>(n * 0.35)),
        juce::jlimit(0, n - winLen, static_cast<int>(n * 0.55)),
    };
    int bestStart = cands[0];
    double bestE = -1.0;
    for (int c = 0; c < 3; ++c)
    {
        const int s0 = cands[c];
        const int step = juce::jmax(1, winLen / 20000);
        double sumSq = 0.0;
        float lp = 0.0f;
        const float aEff = static_cast<float>(1.0 - std::pow(1.0 - aLp, step));
        for (int s = s0; s < s0 + winLen; s += step)
        {
            const float x = 0.5f * (lPtr[s] + rPtr[s]);
            lp += aEff * (x - lp);
            sumSq += static_cast<double>(lp * lp);
        }
        if (sumSq > bestE)
        {
            bestE = sumSq;
            bestStart = s0;
        }
    }
    return bestStart;
}
} // namespace

double DustyDeckEngine::estimateBpm(const juce::AudioBuffer<float>& buf, double sr)
{
    const int n = buf.getNumSamples();
    if (n < static_cast<int>(sr * 2.0) || sr < 8000.0)
        return 120.0;

    // Pick the highest-energy kick window (up to 90 s) via StemSeparatorDSP kick isolation
    const int maxLen = juce::jmin(n, static_cast<int>(sr * 90.0));
    const int start = pickBestKickWindowStart(buf, sr, maxLen);
    double envRate = 200.0;
    const auto onset = buildKickOnsetEnvelope(buf, sr, start, maxLen, envRate);
    const int envLen = static_cast<int>(onset.size());
    if (envLen < 400)
        return 120.0;

    // Mean-center onset envelope to remove DC positive autocorrelation bias toward short lags
    double meanOn = 0.0;
    for (int i = 0; i < envLen; ++i)
        meanOn += static_cast<double>(onset[static_cast<size_t>(i)]);
    meanOn /= static_cast<double>(envLen);
    std::vector<double> zm(static_cast<size_t>(envLen), 0.0);
    for (int i = 0; i < envLen; ++i)
        zm[static_cast<size_t>(i)] = static_cast<double>(onset[static_cast<size_t>(i)]) - meanOn;

    const int minLag = juce::jmax(2, static_cast<int>(envRate * 60.0 / 180.0));
    const int maxLag = juce::jmin(envLen / 4, static_cast<int>(envRate * 60.0 / 70.0));
    if (maxLag <= minLag)
        return 120.0;

    // Zero-mean kick autocorrelation reinforced with 2x/3x/4x bar-multiple energy
    std::vector<double> rawCorr(static_cast<size_t>(maxLag + 1), 0.0);
    for (int lag = minLag; lag <= maxLag; ++lag)
    {
        double corr = 0.0;
        const int limit = envLen - lag;
        for (int i = 0; i < limit; ++i)
            corr += zm[static_cast<size_t>(i)] * zm[static_cast<size_t>(i + lag)];
        rawCorr[static_cast<size_t>(lag)] = corr / static_cast<double>(juce::jmax(1, limit));
    }

    std::vector<double> scores(static_cast<size_t>(maxLag + 1), 0.0);
    double bestScore = -1.0;
    int bestLag = minLag;
    for (int lag = minLag; lag <= maxLag; ++lag)
    {
        double comb = rawCorr[static_cast<size_t>(lag)];
        if (lag * 2 <= maxLag) comb += 0.48 * rawCorr[static_cast<size_t>(lag * 2)];
        if (lag * 3 <= maxLag) comb += 0.14 * rawCorr[static_cast<size_t>(lag * 3)];
        if (lag * 4 <= maxLag) comb += 0.28 * rawCorr[static_cast<size_t>(lag * 4)];
        if (comb <= 0.0)
            continue;
        // Smooth log-Gaussian DJ tempo prior centered at 124 BPM (eliminates octave step jumps)
        const double candBpm = 60.0 * envRate / static_cast<double>(lag);
        const double logDist = std::log2(candBpm / 124.0) / 0.48;
        const double prior = 0.65 + 0.35 * std::exp(-0.5 * logDist * logDist);
        const double sc = comb * prior;
        scores[static_cast<size_t>(lag)] = sc;
        if (sc > bestScore)
        {
            bestScore = sc;
            bestLag = lag;
        }
    }

    if (bestScore <= 1.0e-8 || bestLag <= 0)
        return 120.0;

    // Parabolic sub-sample interpolation around bestLag for < 0.05 BPM precision
    double exactLag = static_cast<double>(bestLag);
    if (bestLag > minLag && bestLag < maxLag)
    {
        const double y0 = scores[static_cast<size_t>(bestLag - 1)];
        const double y1 = scores[static_cast<size_t>(bestLag)];
        const double y2 = scores[static_cast<size_t>(bestLag + 1)];
        const double denom = (y0 - 2.0 * y1 + y2);
        if (std::abs(denom) > 1.0e-12)
            exactLag += juce::jlimit(-0.5, 0.5, 0.5 * (y0 - y2) / denom);
    }

    double bpm = 60.0 * envRate / juce::jmax(1.0, exactLag);
    while (bpm < 76.0) bpm *= 2.0;
    while (bpm > 168.0) bpm *= 0.5;
    return std::round(bpm * 100.0) / 100.0;
}

double DustyDeckEngine::estimateBeatOffset(const juce::AudioBuffer<float>& buf, double sr, double bpm)
{
    const int n = buf.getNumSamples();
    if (bpm < 40.0 || sr < 8000.0 || n < static_cast<int>(sr * 2.0))
        return 0.0;

    // Lock beat grid onto the highest kick-energy section instead of a fixed 25% offset
    const int maxLen = juce::jmin(n, static_cast<int>(sr * 60.0));
    const int startSample = pickBestKickWindowStart(buf, sr, maxLen);
    const int safeLen = juce::jmin(maxLen, n - startSample);
    double envRate = 200.0;
    const auto onset = buildKickOnsetEnvelope(buf, sr, startSample, safeLen, envRate);
    const int envLen = static_cast<int>(onset.size());
    if (envLen < 200)
        return 0.0;

    const double beatBins = (60.0 / bpm) * envRate;
    const int numPhases = juce::jlimit(32, 256, static_cast<int>(std::round(beatBins)));
    std::vector<double> phaseScores(static_cast<size_t>(numPhases), 0.0);
    double bestEnergy = -1.0;
    int bestPhase = 0;

    for (int ph = 0; ph < numPhases; ++ph)
    {
        double eSum = 0.0;
        const double startBin = (static_cast<double>(ph) / static_cast<double>(numPhases)) * beatBins;
        for (double b = startBin; b < static_cast<double>(envLen - 1); b += beatBins)
        {
            const int idx = static_cast<int>(std::round(b));
            if (idx > 0 && idx < envLen)
            {
                // Narrow 3-bin kernel centers tightly on kick attack transient
                eSum += onset[static_cast<size_t>(idx)]
                      + 0.5f * onset[static_cast<size_t>(idx - 1)]
                      + 0.5f * onset[static_cast<size_t>(juce::jmin(envLen - 1, idx + 1))];
            }
        }
        phaseScores[static_cast<size_t>(ph)] = eSum;
        if (eSum > bestEnergy)
        {
            bestEnergy = eSum;
            bestPhase = ph;
        }
    }

    // Circular parabolic interpolation around bestPhase for sub-millisecond kick alignment
    double exactPhase = static_cast<double>(bestPhase);
    if (numPhases >= 4 && bestEnergy > 1.0e-8)
    {
        const double y0 = phaseScores[static_cast<size_t>((bestPhase + numPhases - 1) % numPhases)];
        const double y1 = phaseScores[static_cast<size_t>(bestPhase)];
        const double y2 = phaseScores[static_cast<size_t>((bestPhase + 1) % numPhases)];
        const double denom = (y0 - 2.0 * y1 + y2);
        if (std::abs(denom) > 1.0e-12)
            exactPhase += juce::jlimit(-0.5, 0.5, 0.5 * (y0 - y2) / denom);
    }

    const double beatSamples = (60.0 / bpm) * sr;
    const double rawOffset = static_cast<double>(startSample)
                           + (exactPhase / static_cast<double>(numPhases)) * beatSamples;
    // Wrap modulo beatSamples back to the start of the track
    double wrapped = std::fmod(rawOffset, beatSamples);
    if (wrapped < 0.0) wrapped += beatSamples;
    return wrapped;
}

double DustyDeckEngine::analyzeFileBpm(const juce::File& file)
{
    if (!file.existsAsFile())
        return 0.0;
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return 0.0;

    // High-accuracy default: analyze up to 120 seconds so kick-isolated detection covers the main body past intros
    const juce::int64 maxAnalyze = static_cast<juce::int64>(reader->sampleRate * 120.0);
    const juce::int64 readSamples = std::min<juce::int64>(reader->lengthInSamples, maxAnalyze);
    if (readSamples < static_cast<juce::int64>(reader->sampleRate * 0.5))
        return 0.0;

    juce::AudioBuffer<float> buf(2, static_cast<int>(readSamples));
    const bool stereo = reader->numChannels > 1;
    reader->read(&buf, 0, static_cast<int>(readSamples), 0, true, stereo);
    if (!stereo)
        buf.copyFrom(1, 0, buf, 0, 0, static_cast<int>(readSamples));
    return estimateBpm(buf, reader->sampleRate);
}

bool DustyDeckEngine::startPreview(const juce::File& file, double& outBpm, juce::String& errorOut)
{
    outBpm = 0.0;
    if (!file.existsAsFile())
    {
        errorOut = "File not found.";
        return false;
    }

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
    {
        errorOut = "Unsupported or empty audio file.";
        return false;
    }

    // Cap single preview buffer at 5 minutes to stay responsive and light on RAM
    const juce::int64 maxSamples = static_cast<juce::int64>(reader->sampleRate * 300.0);
    const juce::int64 loadSamples = std::min<juce::int64>(reader->lengthInSamples, maxSamples);

    auto data = std::make_shared<DustyDeckAudioData>();
    data->sampleRate = reader->sampleRate;
    data->numSamples = loadSamples;
    data->durationSeconds = static_cast<double>(loadSamples) / juce::jmax(1.0, reader->sampleRate);
    data->trackName = file.getFileNameWithoutExtension();
    data->fullPath = file.getFullPathName();
    data->buffer.setSize(2, static_cast<int>(loadSamples));
    const bool stereo = reader->numChannels > 1;
    reader->read(&data->buffer, 0, static_cast<int>(loadSamples), 0, true, stereo);
    if (!stereo)
        data->buffer.copyFrom(1, 0, data->buffer, 0, 0, static_cast<int>(loadSamples));

    data->detectedBpm = estimateBpm(data->buffer, data->sampleRate);
    data->beatOffsetSample = estimateBeatOffset(data->buffer, data->sampleRate, data->detectedBpm);
    outBpm = data->detectedBpm;

    {
        const juce::SpinLock::ScopedLockType lock(previewLock);
        previewAudio = std::move(data);
        previewPath = file.getFullPathName();
        previewPos.store(0.0, std::memory_order_relaxed);
        previewPlaying.store(true, std::memory_order_relaxed);
    }
    return true;
}

void DustyDeckEngine::stopPreview()
{
    previewPlaying.store(false, std::memory_order_relaxed);
    previewPos.store(0.0, std::memory_order_relaxed);
    const juce::SpinLock::ScopedLockType lock(previewLock);
    previewPath.clear();
}

juce::String DustyDeckEngine::getPreviewFilePath() const
{
    const juce::SpinLock::ScopedTryLockType lock(const_cast<juce::SpinLock&>(previewLock));
    return lock.isLocked() ? previewPath : juce::String();
}

bool DustyDeckEngine::loadTrack(int deck, const juce::File& file, juce::String& errorOut)
{
    if (deck < 0 || deck >= kNumDecks)
    {
        errorOut = "Invalid deck index.";
        return false;
    }
    if (!file.existsAsFile())
    {
        errorOut = "File not found.";
        return false;
    }

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
    {
        errorOut = "Unsupported or empty audio file.";
        return false;
    }

    // Cap single DJ track buffer at 12 minutes to guard RAM.
    const juce::int64 maxSamples = static_cast<juce::int64>(reader->sampleRate * 720.0);
    const juce::int64 loadSamples = std::min<juce::int64>(reader->lengthInSamples, maxSamples);

    auto data = std::make_shared<DustyDeckAudioData>();
    data->sampleRate = reader->sampleRate;
    data->numSamples = loadSamples;
    data->durationSeconds = static_cast<double>(loadSamples) / juce::jmax(1.0, reader->sampleRate);
    data->trackName = file.getFileNameWithoutExtension();
    data->fullPath = file.getFullPathName();
    data->buffer.setSize(2, static_cast<int>(loadSamples));
    const bool stereo = reader->numChannels > 1;
    reader->read(&data->buffer, 0, static_cast<int>(loadSamples), 0, true, stereo);
    if (!stereo)
        data->buffer.copyFrom(1, 0, data->buffer, 0, 0, static_cast<int>(loadSamples));

    data->detectedBpm = estimateBpm(data->buffer, data->sampleRate);
    data->beatOffsetSample = estimateBeatOffset(data->buffer, data->sampleRate, data->detectedBpm);
    {
        const auto analysis = dd_analysis::analyzeTrackStructure(data->buffer, data->sampleRate, data->detectedBpm, data->beatOffsetSample);
        data->keyName = analysis.key.keyName;
        data->camelotCode = analysis.key.camelotCode;
        data->phraseNorms = analysis.phraseNorms;
    }
    data->overviewPeaks = buildOverview(data->buffer, 180);
    {
        const int numBins = 180;
        data->overviewBands.assign(static_cast<size_t>(numBins), DustyDeckBandPeak{});
        const int total = data->buffer.getNumSamples();
        if (total > 0)
        {
            const float* lPtr = data->buffer.getReadPointer(0);
            const float* rPtr = data->buffer.getReadPointer(data->buffer.getNumChannels() > 1 ? 1 : 0);
            const double sr = juce::jmax(8000.0, data->sampleRate);
            // Two lightweight 1-pole crossovers split LOW (<250 Hz), MID (250-2500 Hz), HIGH (>2500 Hz)
            // Run crossover on a contiguous 512-sample window per bin at native SR (avoids aliasing)
            const float aLow = static_cast<float>(1.0 - std::exp(-2.0 * kPi * 250.0 / sr));
            const float aHigh = static_cast<float>(1.0 - std::exp(-2.0 * kPi * 2500.0 / sr));
            const int samplesPerBin = juce::jmax(1, total / numBins);
            const int winSamples = juce::jmin(samplesPerBin, 2048);
            float maxL = 0.02f, maxM = 0.02f, maxH = 0.02f;
            for (int b = 0; b < numBins; ++b)
            {
                const int s0 = b * samplesPerBin;
                const int s1 = (b == numBins - 1) ? total : juce::jmin(total, s0 + winSamples);
                float lpLow = 0.0f;
                float lpHigh = 0.0f;
                double sumL = 0.0, sumM = 0.0, sumH = 0.0;
                int cnt = 0;
                for (int s = s0; s < s1; ++s)
                {
                    const float x = 0.5f * (lPtr[s] + rPtr[s]);
                    lpLow += aLow * (x - lpLow);
                    lpHigh += aHigh * (x - lpHigh);
                    const float lo = lpLow;
                    const float md = lpHigh - lpLow;
                    const float hi = x - lpHigh;
                    sumL += static_cast<double>(lo * lo);
                    sumM += static_cast<double>(md * md);
                    sumH += static_cast<double>(hi * hi);
                    ++cnt;
                }
                const float invC = (cnt > 0) ? (1.0f / static_cast<float>(cnt)) : 0.0f;
                const float pkL = std::sqrt(static_cast<float>(sumL) * invC);
                const float pkM = std::sqrt(static_cast<float>(sumM) * invC);
                const float pkH = std::sqrt(static_cast<float>(sumH) * invC);
                data->overviewBands[static_cast<size_t>(b)] = { pkL, pkM, pkH };
                if (pkL > maxL) maxL = pkL;
                if (pkM > maxM) maxM = pkM;
                if (pkH > maxH) maxH = pkH;
            }
            const float invL = 1.0f / maxL;
            const float invM = 1.0f / maxM;
            const float invH = 1.0f / maxH;
            for (auto& bp : data->overviewBands)
            {
                bp.low  = juce::jlimit(0.0f, 1.0f, bp.low  * invL * 0.96f);
                bp.mid  = juce::jlimit(0.0f, 1.0f, bp.mid  * invM * 0.80f);
                bp.high = juce::jlimit(0.0f, 1.0f, bp.high * invH * 0.58f);
            }
        }
    }

    auto& d = decks[static_cast<size_t>(deck)];
    d.playing.store(false, std::memory_order_relaxed);
    d.playhead.store(0.0, std::memory_order_relaxed);
    d.mainCueSample.store(0.0, std::memory_order_relaxed);
    d.loopActive.store(false, std::memory_order_relaxed);
    d.loopInSample.store(0.0, std::memory_order_relaxed);
    d.loopOutSample.store(0.0, std::memory_order_relaxed);
    d.detectedBpm.store(data->detectedBpm, std::memory_order_relaxed);
    d.beatOffsetSample.store(data->beatOffsetSample, std::memory_order_relaxed);
    d.tempoRatio.store(1.0f, std::memory_order_relaxed);
    d.stretchDirty.store(true, std::memory_order_relaxed);
    d.beatRepeatActive.store(false, std::memory_order_relaxed);
    d.beatRepeatWasActive = false;
    d.beatRepeatMix = 0.0f;
    d.beatRepeatWrite = 0;
    std::fill(d.delayL.begin(), d.delayL.end(), 0.0f);
    std::fill(d.delayR.begin(), d.delayR.end(), 0.0f);
    std::fill(d.combL1.begin(), d.combL1.end(), 0.0f);
    std::fill(d.combR1.begin(), d.combR1.end(), 0.0f);
    std::fill(d.combL2.begin(), d.combL2.end(), 0.0f);
    std::fill(d.combR2.begin(), d.combR2.end(), 0.0f);
    std::fill(d.beatRepeatL.begin(), d.beatRepeatL.end(), 0.0f);
    std::fill(d.beatRepeatR.begin(), d.beatRepeatR.end(), 0.0f);
    for (auto& c : d.cueSamples)
        c.store(-1.0, std::memory_order_relaxed);

    const double loadedBpm = data->detectedBpm;
    {
        const juce::SpinLock::ScopedLockType lock(d.dataLock);
        d.audio = std::move(data);
    }
    d.syncLocked.store(false, std::memory_order_relaxed);
    {
        const int md = masterDeck.load(std::memory_order_relaxed);
        if (md >= 0 && md < kNumDecks)
        {
            if (md == deck)
                syncAllDecks(loadedBpm);
            else
                syncDeckToMaster(deck, loadedBpm);
        }
    }
    return true;
}

void DustyDeckEngine::ejectTrack(int deck)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    d.playing.store(false, std::memory_order_relaxed);
    d.playhead.store(0.0, std::memory_order_relaxed);
    d.loopActive.store(false, std::memory_order_relaxed);
    for (auto& c : d.cueSamples)
        c.store(-1.0, std::memory_order_relaxed);
    const juce::SpinLock::ScopedLockType lock(d.dataLock);
    d.audio.reset();
}

void DustyDeckEngine::setPlaying(int deck, bool shouldPlay)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    decks[static_cast<size_t>(deck)].playing.store(shouldPlay, std::memory_order_relaxed);
}

bool DustyDeckEngine::isPlaying(int deck) const
{
    return (deck >= 0 && deck < kNumDecks) && decks[static_cast<size_t>(deck)].playing.load(std::memory_order_relaxed);
}

void DustyDeckEngine::togglePlay(int deck)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    d.playing.store(!d.playing.load(std::memory_order_relaxed), std::memory_order_relaxed);
}

void DustyDeckEngine::seekNormalized(int deck, double normPos)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    const juce::SpinLock::ScopedTryLockType lock(d.dataLock);
    if (!lock.isLocked() || d.audio == nullptr)
        return;
    const double n = juce::jlimit(0.0, 1.0, normPos);
    d.playhead.store(n * static_cast<double>(std::max<juce::int64>(0, d.audio->numSamples - 1)), std::memory_order_relaxed);
    d.stretchDirty.store(true, std::memory_order_relaxed);
}

void DustyDeckEngine::setMainCue(int deck)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    d.mainCueSample.store(d.playhead.load(std::memory_order_relaxed), std::memory_order_relaxed);
}

void DustyDeckEngine::triggerMainCue(int deck)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    if (d.playing.load(std::memory_order_relaxed))
    {
        d.playing.store(false, std::memory_order_relaxed);
        d.playhead.store(d.mainCueSample.load(std::memory_order_relaxed), std::memory_order_relaxed);
        d.stretchDirty.store(true, std::memory_order_relaxed);
    }
    else
    {
        d.mainCueSample.store(d.playhead.load(std::memory_order_relaxed), std::memory_order_relaxed);
    }
}

void DustyDeckEngine::triggerHotCue(int deck, int cueIdx)
{
    if (deck < 0 || deck >= kNumDecks || cueIdx < 0 || cueIdx >= kNumHotCues)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    const double pos = d.cueSamples[static_cast<size_t>(cueIdx)].load(std::memory_order_relaxed);
    if (pos < 0.0)
        d.cueSamples[static_cast<size_t>(cueIdx)].store(d.playhead.load(std::memory_order_relaxed), std::memory_order_relaxed);
    else
    {
        d.playhead.store(pos, std::memory_order_relaxed);
        d.stretchDirty.store(true, std::memory_order_relaxed);
    }
}

void DustyDeckEngine::clearHotCue(int deck, int cueIdx)
{
    if (deck < 0 || deck >= kNumDecks || cueIdx < 0 || cueIdx >= kNumHotCues)
        return;
    decks[static_cast<size_t>(deck)].cueSamples[static_cast<size_t>(cueIdx)].store(-1.0, std::memory_order_relaxed);
}

void DustyDeckEngine::clearAllHotCues(int deck)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    for (auto& c : decks[static_cast<size_t>(deck)].cueSamples)
        c.store(-1.0, std::memory_order_relaxed);
}

void DustyDeckEngine::setLoopIn(int deck)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    d.loopInSample.store(d.playhead.load(std::memory_order_relaxed), std::memory_order_relaxed);
}

void DustyDeckEngine::setLoopOut(int deck)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    const double cur = d.playhead.load(std::memory_order_relaxed);
    const double inP = d.loopInSample.load(std::memory_order_relaxed);
    if (cur > inP + 1024.0)
    {
        d.loopOutSample.store(cur, std::memory_order_relaxed);
        d.loopActive.store(true, std::memory_order_relaxed);
        d.stretchDirty.store(true, std::memory_order_relaxed);
    }
}

void DustyDeckEngine::toggleLoop(int deck)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    const bool active = d.loopActive.load(std::memory_order_relaxed);
    if (!active && d.loopOutSample.load(std::memory_order_relaxed) <= d.loopInSample.load(std::memory_order_relaxed) + 512.0)
    {
        setAutoLoopBeats(deck, d.loopBeats.load(std::memory_order_relaxed));
        return;
    }
    d.loopActive.store(!active, std::memory_order_relaxed);
    d.stretchDirty.store(true, std::memory_order_relaxed);
}

void DustyDeckEngine::setAutoLoopBeats(int deck, double beats)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    double trackSr = 44100.0;
    double maxPos = 0.0;
    {
        const juce::SpinLock::ScopedTryLockType lock(d.dataLock);
        if (!lock.isLocked() || d.audio == nullptr)
            return;
        trackSr = d.audio->sampleRate;
        maxPos = static_cast<double>(d.audio->numSamples);
    }
    const double bpm = juce::jmax(40.0, d.detectedBpm.load(std::memory_order_relaxed));
    const double loopLen = (60.0 / bpm) * juce::jlimit(0.125, 32.0, beats) * trackSr;
    const double inP = d.playhead.load(std::memory_order_relaxed);
    const double outP = juce::jmin(maxPos, inP + loopLen);
    if (outP > inP + 256.0)
    {
        d.loopBeats.store(beats, std::memory_order_relaxed);
        d.loopInSample.store(inP, std::memory_order_relaxed);
        d.loopOutSample.store(outP, std::memory_order_relaxed);
        d.loopActive.store(true, std::memory_order_relaxed);
        d.stretchDirty.store(true, std::memory_order_relaxed);
    }
}

void DustyDeckEngine::exitLoop(int deck)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    d.loopActive.store(false, std::memory_order_relaxed);
    d.stretchDirty.store(true, std::memory_order_relaxed);
}

static float matchTempoRatio(double targetBpm, double detBpm) noexcept
{
    if (targetBpm <= 20.0 || detBpm <= 20.0)
        return 1.0f;
    double ratio = targetBpm / detBpm;
    while (ratio < 0.65) ratio *= 2.0;
    while (ratio > 1.45) ratio *= 0.5;
    return juce::jlimit(0.4f, 2.0f, static_cast<float>(ratio));
}

void DustyDeckEngine::setTempoRatio(int deck, float ratio)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    const float clamped = juce::jlimit(0.4f, 2.0f, ratio);
    decks[static_cast<size_t>(deck)].tempoRatio.store(clamped, std::memory_order_relaxed);
    if (masterDeck.load(std::memory_order_relaxed) == deck)
    {
        const double masterEffBpm = decks[static_cast<size_t>(deck)].detectedBpm.load(std::memory_order_relaxed) * static_cast<double>(clamped);
        if (masterEffBpm > 20.0)
        {
            for (int i = 0; i < kNumDecks; ++i)
            {
                if (i == deck) continue;
                auto& sd = decks[static_cast<size_t>(i)];
                if (!sd.syncLocked.load(std::memory_order_relaxed))
                    continue;
                const double det = sd.detectedBpm.load(std::memory_order_relaxed);
                if (det > 20.0)
                    sd.tempoRatio.store(matchTempoRatio(masterEffBpm, det), std::memory_order_relaxed);
            }
        }
    }
}

float DustyDeckEngine::getTempoRatio(int deck) const
{
    return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].tempoRatio.load(std::memory_order_relaxed) : 1.0f;
}

void DustyDeckEngine::setNudge(int deck, float bend)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    decks[static_cast<size_t>(deck)].nudge.store(juce::jlimit(-1.0f, 1.0f, bend), std::memory_order_relaxed);
}

void DustyDeckEngine::scaleBpm(int deck, double factor)
{
    if (deck < 0 || deck >= kNumDecks || factor <= 0.0)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    const double cur = d.detectedBpm.load(std::memory_order_relaxed);
    const double next = juce::jlimit(40.0, 260.0, cur * factor);
    d.detectedBpm.store(next, std::memory_order_relaxed);
    const juce::SpinLock::ScopedLockType lock(d.dataLock);
    if (d.audio != nullptr)
    {
        // Keep beat offset wrapped inside the new beat length
        const double beatLen = (60.0 / next) * d.audio->sampleRate;
        double off = std::fmod(d.beatOffsetSample.load(std::memory_order_relaxed), beatLen);
        if (off < 0.0) off += beatLen;
        d.beatOffsetSample.store(off, std::memory_order_relaxed);
    }
    if (masterDeck.load(std::memory_order_relaxed) == deck)
    {
        const double masterEffBpm = next * static_cast<double>(d.tempoRatio.load(std::memory_order_relaxed));
        if (masterEffBpm > 20.0)
        {
            for (int i = 0; i < kNumDecks; ++i)
            {
                if (i == deck) continue;
                auto& sd = decks[static_cast<size_t>(i)];
                if (!sd.syncLocked.load(std::memory_order_relaxed))
                    continue;
                const double det = sd.detectedBpm.load(std::memory_order_relaxed);
                if (det > 20.0)
                    sd.tempoRatio.store(matchTempoRatio(masterEffBpm, det), std::memory_order_relaxed);
            }
        }
    }
}

void DustyDeckEngine::setBeatGridToPlayhead(int deck)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    const double ph = d.playhead.load(std::memory_order_relaxed);
    const double bpm = d.detectedBpm.load(std::memory_order_relaxed);
    if (bpm <= 20.0)
        return;
    const juce::SpinLock::ScopedLockType lock(d.dataLock);
    if (d.audio != nullptr)
    {
        const double beatLen = (60.0 / bpm) * d.audio->sampleRate;
        double off = std::fmod(ph, beatLen);
        if (off < 0.0) off += beatLen;
        d.beatOffsetSample.store(off, std::memory_order_relaxed);
    }
}

void DustyDeckEngine::setManualBpm(int deck, double bpm)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    const double clamped = juce::jlimit(40.0, 240.0, bpm);
    decks[static_cast<size_t>(deck)].detectedBpm.store(clamped, std::memory_order_relaxed);
    if (masterDeck.load(std::memory_order_relaxed) == deck)
        syncAllDecks(clamped);
}

void DustyDeckEngine::setStretchMode(int deck, int mode)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    auto& d = decks[static_cast<size_t>(deck)];
    d.stretchMode.store(juce::jlimit(0, 5, mode), std::memory_order_relaxed);
    d.stretchDirty.store(true, std::memory_order_relaxed);
}

int DustyDeckEngine::getStretchMode(int deck) const
{
    return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].stretchMode.load(std::memory_order_relaxed) : 0;
}

void DustyDeckEngine::setMasterDeck(int deck)
{
    if (deck < 0 || deck >= kNumDecks)
    {
        masterDeck.store(-1, std::memory_order_relaxed);
        return;
    }
    masterDeck.store(deck, std::memory_order_relaxed);
    const double masterEffBpm = decks[static_cast<size_t>(deck)].detectedBpm.load(std::memory_order_relaxed)
                              * static_cast<double>(decks[static_cast<size_t>(deck)].tempoRatio.load(std::memory_order_relaxed));
    if (masterEffBpm > 20.0)
    {
        for (int i = 0; i < kNumDecks; ++i)
        {
            if (i == deck) continue;
            auto& sd = decks[static_cast<size_t>(i)];
            if (!sd.syncLocked.load(std::memory_order_relaxed))
                continue;
            const double det = sd.detectedBpm.load(std::memory_order_relaxed);
            if (det > 20.0)
                sd.tempoRatio.store(matchTempoRatio(masterEffBpm, det), std::memory_order_relaxed);
        }
    }
}

void DustyDeckEngine::toggleMasterDeck(int deck)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    if (masterDeck.load(std::memory_order_relaxed) == deck)
        setMasterDeck(-1);
    else
        setMasterDeck(deck);
}

double DustyDeckEngine::getMasterBpm(double fallbackHostBpm) const
{
    const int md = masterDeck.load(std::memory_order_relaxed);
    if (md < 0 || md >= kNumDecks)
        return fallbackHostBpm;
    const auto& d = decks[static_cast<size_t>(md)];
    const double det = d.detectedBpm.load(std::memory_order_relaxed);
    const double eff = det * static_cast<double>(d.tempoRatio.load(std::memory_order_relaxed));
    return eff > 20.0 ? eff : fallbackHostBpm;
}

void DustyDeckEngine::syncDeckToMaster(int deck, double fallbackHostBpm)
{
    if (deck < 0 || deck >= kNumDecks)
        return;
    const int md = masterDeck.load(std::memory_order_relaxed);
    const bool hasMasterDeck = (md >= 0 && md < kNumDecks && deck != md);
    const double targetBpm = hasMasterDeck ? getMasterBpm(fallbackHostBpm) : fallbackHostBpm;

    auto& d = decks[static_cast<size_t>(deck)];
    const double det = d.detectedBpm.load(std::memory_order_relaxed);
    if (det <= 20.0)
        return;

    // Match tempo cleanly including half-time / double-time tracks
    setTempoRatio(deck, matchTempoRatio(targetBpm, det));

    // Phase-align beat grid to the nearest beat matching Master Deck's exact beat phase
    if (hasMasterDeck)
    {
        auto& m = decks[static_cast<size_t>(md)];
        double mBeatLen = 0.0, mOffset = 0.0, mPos = m.playhead.load(std::memory_order_relaxed);
        double dBeatLen = 0.0, dOffset = 0.0, dPos = d.playhead.load(std::memory_order_relaxed);
        juce::int64 dTotal = 0;

        {
            const juce::SpinLock::ScopedLockType mLock(m.dataLock);
            if (m.audio != nullptr && m.detectedBpm.load(std::memory_order_relaxed) > 20.0)
            {
                mBeatLen = (60.0 / m.detectedBpm.load(std::memory_order_relaxed)) * m.audio->sampleRate;
                mOffset = m.beatOffsetSample.load(std::memory_order_relaxed);
            }
        }
        {
            const juce::SpinLock::ScopedLockType dLock(d.dataLock);
            if (d.audio != nullptr)
            {
                dBeatLen = (60.0 / det) * d.audio->sampleRate;
                dOffset = d.beatOffsetSample.load(std::memory_order_relaxed);
                dTotal = d.audio->numSamples;
            }
        }

        if (mBeatLen > 128.0 && dBeatLen > 128.0 && dTotal > 256)
        {
            double mPhase = std::fmod((mPos - mOffset) / mBeatLen, 1.0);
            if (mPhase < 0.0) mPhase += 1.0;
            double dPhase = std::fmod((dPos - dOffset) / dBeatLen, 1.0);
            if (dPhase < 0.0) dPhase += 1.0;

            double deltaPhase = mPhase - dPhase;
            if (deltaPhase > 0.5) deltaPhase -= 1.0;
            if (deltaPhase < -0.5) deltaPhase += 1.0;

            const double snapped = juce::jlimit(0.0, static_cast<double>(dTotal - 1), dPos + deltaPhase * dBeatLen);
            d.playhead.store(snapped, std::memory_order_relaxed);
            d.stretchDirty.store(true, std::memory_order_relaxed);
        }
        d.syncLocked.store(true, std::memory_order_relaxed);
    }
    else
    {
        d.syncLocked.store(false, std::memory_order_relaxed);
    }
}

void DustyDeckEngine::syncAllDecks(double fallbackHostBpm)
{
    const int md = masterDeck.load(std::memory_order_relaxed);
    for (int i = 0; i < kNumDecks; ++i)
    {
        if (i != md)
            syncDeckToMaster(i, fallbackHostBpm);
    }
}

bool DustyDeckEngine::isSyncLocked(int deck) const
{
    return (deck >= 0 && deck < kNumDecks) && decks[static_cast<size_t>(deck)].syncLocked.load(std::memory_order_relaxed);
}

void DustyDeckEngine::setGain(int deck, float g) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].gain.store(juce::jlimit(0.0f, 1.5f, g), std::memory_order_relaxed); }
float DustyDeckEngine::getGain(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].gain.load(std::memory_order_relaxed) : 1.0f; }

void DustyDeckEngine::setFader(int deck, float f) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].fader.store(juce::jlimit(0.0f, 1.0f, f), std::memory_order_relaxed); }
float DustyDeckEngine::getFader(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].fader.load(std::memory_order_relaxed) : 0.85f; }

void DustyDeckEngine::setMuted(int deck, bool m) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].muted.store(m, std::memory_order_relaxed); }
bool DustyDeckEngine::isMuted(int deck) const { return (deck >= 0 && deck < kNumDecks) && decks[static_cast<size_t>(deck)].muted.load(std::memory_order_relaxed); }

void DustyDeckEngine::setPfl(int deck, bool p) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].pfl.store(p, std::memory_order_relaxed); }
bool DustyDeckEngine::isPfl(int deck) const { return (deck >= 0 && deck < kNumDecks) && decks[static_cast<size_t>(deck)].pfl.load(std::memory_order_relaxed); }

void DustyDeckEngine::setEqLow(int deck, float v) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].eqLow.store(juce::jlimit(0.0f, 1.0f, v), std::memory_order_relaxed); }
float DustyDeckEngine::getEqLow(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].eqLow.load(std::memory_order_relaxed) : 0.5f; }

void DustyDeckEngine::setEqMid(int deck, float v) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].eqMid.store(juce::jlimit(0.0f, 1.0f, v), std::memory_order_relaxed); }
float DustyDeckEngine::getEqMid(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].eqMid.load(std::memory_order_relaxed) : 0.5f; }

void DustyDeckEngine::setEqHigh(int deck, float v) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].eqHigh.store(juce::jlimit(0.0f, 1.0f, v), std::memory_order_relaxed); }
float DustyDeckEngine::getEqHigh(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].eqHigh.load(std::memory_order_relaxed) : 0.5f; }

void DustyDeckEngine::setCrossfaderAssign(int deck, int assign) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].xfaderAssign.store(juce::jlimit(0, 2, assign), std::memory_order_relaxed); }
int DustyDeckEngine::getCrossfaderAssign(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].xfaderAssign.load(std::memory_order_relaxed) : 1; }

void DustyDeckEngine::setFilter(int deck, float b) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].filter.store(juce::jlimit(-1.0f, 1.0f, b), std::memory_order_relaxed); }
float DustyDeckEngine::getFilter(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].filter.load(std::memory_order_relaxed) : 0.0f; }

void DustyDeckEngine::setDelayMix(int deck, float m) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].delayMix.store(juce::jlimit(0.0f, 1.0f, m), std::memory_order_relaxed); }
float DustyDeckEngine::getDelayMix(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].delayMix.load(std::memory_order_relaxed) : 0.0f; }

void DustyDeckEngine::setReverbMix(int deck, float m) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].reverbMix.store(juce::jlimit(0.0f, 1.0f, m), std::memory_order_relaxed); }
float DustyDeckEngine::getReverbMix(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].reverbMix.load(std::memory_order_relaxed) : 0.0f; }

void DustyDeckEngine::setGritMix(int deck, float m) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].gritMix.store(juce::jlimit(0.0f, 1.0f, m), std::memory_order_relaxed); }
float DustyDeckEngine::getGritMix(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].gritMix.load(std::memory_order_relaxed) : 0.0f; }

void DustyDeckEngine::setDelayDiv(int deck, int idx) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].delayDiv.store(juce::jlimit(0, 4, idx), std::memory_order_relaxed); }
int DustyDeckEngine::getDelayDiv(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].delayDiv.load(std::memory_order_relaxed) : 3; }

void DustyDeckEngine::setReverbSize(int deck, int idx) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].reverbSize.store(juce::jlimit(0, 2, idx), std::memory_order_relaxed); }
int DustyDeckEngine::getReverbSize(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].reverbSize.load(std::memory_order_relaxed) : 1; }

void DustyDeckEngine::setGritMode(int deck, int idx) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].gritMode.store(juce::jlimit(0, 2, idx), std::memory_order_relaxed); }
int DustyDeckEngine::getGritMode(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].gritMode.load(std::memory_order_relaxed) : 1; }

void DustyDeckEngine::setBeatRepeatActive(int deck, bool active) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].beatRepeatActive.store(active, std::memory_order_relaxed); }
bool DustyDeckEngine::isBeatRepeatActive(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].beatRepeatActive.load(std::memory_order_relaxed) : false; }

void DustyDeckEngine::setBeatRepeatDiv(int deck, int idx) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].beatRepeatDiv.store(juce::jlimit(0, 5, idx), std::memory_order_relaxed); }
int DustyDeckEngine::getBeatRepeatDiv(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].beatRepeatDiv.load(std::memory_order_relaxed) : 2; }

void DustyDeckEngine::setBeatRepeatLatch(int deck, bool latch) { if (deck >= 0 && deck < kNumDecks) decks[static_cast<size_t>(deck)].beatRepeatLatch.store(latch, std::memory_order_relaxed); }
bool DustyDeckEngine::isBeatRepeatLatch(int deck) const { return (deck >= 0 && deck < kNumDecks) ? decks[static_cast<size_t>(deck)].beatRepeatLatch.load(std::memory_order_relaxed) : false; }

void DustyDeckEngine::setCrossfader(float pos) { crossfader.store(juce::jlimit(-1.0f, 1.0f, pos), std::memory_order_relaxed); }
void DustyDeckEngine::setMasterGain(float g) { masterGain.store(juce::jlimit(0.0f, 1.5f, g), std::memory_order_relaxed); }

void DustyDeckEngine::process(juce::AudioBuffer<float>& outputBuffer)
{
    process(outputBuffer, nullptr);
}

void DustyDeckEngine::process(juce::AudioBuffer<float>& masterOut, juce::AudioBuffer<float>* headphoneOut)
{
    static const std::array<juce::AudioBuffer<float>*, kNumDecks> noTaps {};
    static const std::array<bool, kNumDecks> noRouted {};
    process(masterOut, headphoneOut, noTaps, noRouted);
}

void DustyDeckEngine::process(juce::AudioBuffer<float>& masterOut,
                              juce::AudioBuffer<float>* headphoneOut,
                              const std::array<juce::AudioBuffer<float>*, kNumDecks>& deckTapOuts,
                              const std::array<bool, kNumDecks>& deckRoutedToLane)
{
    const int numOutCh = masterOut.getNumChannels();
    const int numSamples = masterOut.getNumSamples();
    if (numOutCh <= 0 || numSamples <= 0)
        return;

    const float xf = crossfader.load(std::memory_order_relaxed);
    const float xfNorm = (xf + 1.0f) * 0.5f; // 0 = A, 1 = B
    const float xfGainA = std::cos(xfNorm * static_cast<float>(kPi * 0.5));
    const float xfGainB = std::sin(xfNorm * static_cast<float>(kPi * 0.5));
    const float mGain = masterGain.load(std::memory_order_relaxed);

    float* outL = masterOut.getWritePointer(0);
    float* outR = numOutCh > 1 ? masterOut.getWritePointer(1) : nullptr;
    const bool hasHpOut = (headphoneOut != nullptr && headphoneOut->getNumChannels() >= 2 && headphoneOut->getNumSamples() >= numSamples);
    float* hpL = hasHpOut ? headphoneOut->getWritePointer(0) : nullptr;
    float* hpR = hasHpOut ? headphoneOut->getWritePointer(1) : nullptr;
    float maxMasterL = 0.0f;
    float maxMasterR = 0.0f;
    float maxHpL = 0.0f;
    float maxHpR = 0.0f;

    // Snapshot master deck beat phase once before any deck advances this block
    // so phase-lock error is identical regardless of deck index order (A..D).
    const int activeMd = masterDeck.load(std::memory_order_relaxed);
    bool masterPhaseValid = false;
    double masterStartPhase = 0.0;
    if (activeMd >= 0 && activeMd < kNumDecks)
    {
        auto& m = decks[static_cast<size_t>(activeMd)];
        if (m.playing.load(std::memory_order_relaxed))
        {
            const double mBpm = m.detectedBpm.load(std::memory_order_relaxed);
            const juce::SpinLock::ScopedTryLockType mLock(m.dataLock);
            if (mLock.isLocked() && m.audio != nullptr && mBpm > 20.0)
            {
                const double mBeat = (60.0 / mBpm) * m.audio->sampleRate;
                if (mBeat > 128.0)
                {
                    masterStartPhase = std::fmod((m.playhead.load(std::memory_order_relaxed) - m.beatOffsetSample.load(std::memory_order_relaxed)) / mBeat, 1.0);
                    if (masterStartPhase < 0.0) masterStartPhase += 1.0;
                    masterPhaseValid = true;
                }
            }
        }
    }

    for (size_t di = 0; di < static_cast<size_t>(kNumDecks); ++di)
    {
        const bool routeToTap = (deckRoutedToLane[di] && deckTapOuts[di] != nullptr
                                 && deckTapOuts[di]->getNumChannels() >= 2
                                 && deckTapOuts[di]->getNumSamples() >= numSamples);
        float* tapL = routeToTap ? deckTapOuts[di]->getWritePointer(0) : nullptr;
        float* tapR = routeToTap ? deckTapOuts[di]->getWritePointer(1) : nullptr;
        auto& d = decks[di];
        if (!d.playing.load(std::memory_order_relaxed))
            continue;

        const juce::SpinLock::ScopedTryLockType lock(d.dataLock);
        if (!lock.isLocked() || d.audio == nullptr || d.audio->numSamples <= 1)
            continue;

        const auto& buf = d.audio->buffer;
        const juce::int64 totalFrames = d.audio->numSamples;
        const float* srcL = buf.getReadPointer(0);
        const float* srcR = buf.getReadPointer(1);
        const double srRatio = d.audio->sampleRate / juce::jmax(8000.0, hostSampleRate);
        const float nudgeBend = d.nudge.load(std::memory_order_relaxed) * 0.04f;
        float phaseBend = 0.0f;
        if (masterPhaseValid && static_cast<int>(di) != activeMd
            && d.syncLocked.load(std::memory_order_relaxed) && std::abs(nudgeBend) < 0.001f)
        {
            const double dBpm = d.detectedBpm.load(std::memory_order_relaxed);
            if (dBpm > 20.0)
            {
                const double dBeat = (60.0 / dBpm) * d.audio->sampleRate;
                if (dBeat > 128.0)
                {
                    double dPh = std::fmod((d.playhead.load(std::memory_order_relaxed) - d.beatOffsetSample.load(std::memory_order_relaxed)) / dBeat, 1.0);
                    if (dPh < 0.0) dPh += 1.0;
                    double dp = masterStartPhase - dPh;
                    if (dp > 0.5) dp -= 1.0;
                    if (dp < -0.5) dp += 1.0;
                    // Smooth dead-zone prevents pitch jitter near lock while pulling tightly (<0.5 ms)
                    constexpr double kDeadZone = 0.001;
                    if (std::abs(dp) > kDeadZone)
                    {
                        const double effErr = (dp > 0.0) ? (dp - kDeadZone) : (dp + kDeadZone);
                        phaseBend = juce::jlimit(-0.030f, 0.030f, static_cast<float>(effErr * 0.22));
                    }
                }
            }
        }
        const float effTempo = juce::jlimit(0.25f, 2.25f, d.tempoRatio.load(std::memory_order_relaxed) + nudgeBend + phaseBend);
        const double step = static_cast<double>(effTempo) * srRatio;

        const float eqL = d.eqLow.load(std::memory_order_relaxed);
        const float eqM = d.eqMid.load(std::memory_order_relaxed);
        const float eqH = d.eqHigh.load(std::memory_order_relaxed);
        const float flt = d.filter.load(std::memory_order_relaxed);

        if (std::abs(eqL - d.lastEqLow) > 1.0e-4f)
        {
            const double db = static_cast<double>(eqNormToDb(eqL));
            d.lowShelf[0].setLowShelf(hostSampleRate, 220.0, db);
            d.lowShelf[1].setLowShelf(hostSampleRate, 220.0, db);
            d.lastEqLow = eqL;
        }
        if (std::abs(eqM - d.lastEqMid) > 1.0e-4f)
        {
            const double db = static_cast<double>(eqNormToDb(eqM));
            d.midPeak[0].setPeaking(hostSampleRate, 1000.0, 0.9, db);
            d.midPeak[1].setPeaking(hostSampleRate, 1000.0, 0.9, db);
            d.lastEqMid = eqM;
        }
        if (std::abs(eqH - d.lastEqHigh) > 1.0e-4f)
        {
            const double db = static_cast<double>(eqNormToDb(eqH));
            d.highShelf[0].setHighShelf(hostSampleRate, 3800.0, db);
            d.highShelf[1].setHighShelf(hostSampleRate, 3800.0, db);
            d.lastEqHigh = eqH;
        }
        const bool filterActive = std::abs(flt) > 0.03f;
        if (std::abs(flt - d.lastFilter) > 1.0e-4f)
        {
            if (flt < -0.03f)
            {
                const double t = 1.0 - static_cast<double>(-flt);
                const double fc = 140.0 * std::pow(18000.0 / 140.0, t);
                d.biFilter[0].setLowPass(hostSampleRate, fc, 1.35);
                d.biFilter[1].setLowPass(hostSampleRate, fc, 1.35);
            }
            else if (flt > 0.03f)
            {
                const double t = static_cast<double>(flt);
                const double fc = 30.0 * std::pow(7500.0 / 30.0, t);
                d.biFilter[0].setHighPass(hostSampleRate, fc, 1.35);
                d.biFilter[1].setHighPass(hostSampleRate, fc, 1.35);
            }
            d.lastFilter = flt;
        }

        const float dlyMix = d.delayMix.load(std::memory_order_relaxed);
        const float revMix = d.reverbMix.load(std::memory_order_relaxed);
        const float grit = d.gritMix.load(std::memory_order_relaxed);
        const int dlyDiv = juce::jlimit(0, 4, d.delayDiv.load(std::memory_order_relaxed));
        const int revSz = juce::jlimit(0, 2, d.reverbSize.load(std::memory_order_relaxed));
        const int gritM = juce::jlimit(0, 2, d.gritMode.load(std::memory_order_relaxed));
        const bool brActive = d.beatRepeatActive.load(std::memory_order_relaxed);
        const int brDivIdx = juce::jlimit(0, 5, d.beatRepeatDiv.load(std::memory_order_relaxed));
        static constexpr double kDelayBeats[5] = { 0.25, 0.375, 0.5, 0.75, 1.0 };
        static constexpr float kRevFeedback[3] = { 0.56f, 0.74f, 0.87f };
        static constexpr double kBeatRepeatBeats[6] = { 1.0, 0.5, 0.25, 0.125, 0.0625, 0.03125 };
        const float revFb = kRevFeedback[revSz];
        const float effBpm = static_cast<float>(juce::jmax(40.0, d.detectedBpm.load(std::memory_order_relaxed) * d.tempoRatio.load(std::memory_order_relaxed)));
        const size_t delayLen = d.delayL.size();
        const size_t delaySamples = delayLen > 128
            ? static_cast<size_t>(juce::jlimit(64.0, static_cast<double>(delayLen - 32), (60.0 / effBpm) * kDelayBeats[dlyDiv] * hostSampleRate))
            : 1;
        const size_t brBufLen = d.beatRepeatL.size();
        const size_t brPeriod = brBufLen > 128
            ? static_cast<size_t>(juce::jlimit(64.0, static_cast<double>(brBufLen - 8), (60.0 / effBpm) * kBeatRepeatBeats[brDivIdx] * hostSampleRate))
            : 64;

        const bool muted = d.muted.load(std::memory_order_relaxed);
        const bool hpOnly = d.pfl.load(std::memory_order_relaxed);
        const int assign = d.xfaderAssign.load(std::memory_order_relaxed);
        const float xfG = (assign == 0) ? xfGainA : ((assign == 2) ? xfGainB : 1.0f);
        const float trimG = d.gain.load(std::memory_order_relaxed);
        // Pre-Fader Listen (PFL): headphone cue monitors pre-fader, while moving the fader up brings the channel into Master.
        const float targetGain = muted ? 0.0f : (trimG * d.fader.load(std::memory_order_relaxed) * xfG * mGain);
        const float hpMasterG = headphoneGain.load(std::memory_order_relaxed);
        const float targetHpGain = (hpOnly && hasHpOut) ? (trimG * hpMasterG) : 0.0f;
        const float eqKillL = (eqL <= 0.02f) ? 0.0f : 1.0f;
        const float eqKillM = (eqM <= 0.02f) ? 0.0f : 1.0f;
        const float eqKillH = (eqH <= 0.02f) ? 0.0f : 1.0f;
        const float killAll = (eqKillL < 0.5f && eqKillM < 0.5f && eqKillH < 0.5f) ? 0.0f : 1.0f;

        const bool loopOn = d.loopActive.load(std::memory_order_relaxed);
        const double loopIn = d.loopInSample.load(std::memory_order_relaxed);
        const double loopOut = d.loopOutSample.load(std::memory_order_relaxed);

        const int sMode = juce::jlimit(0, 5, d.stretchMode.load(std::memory_order_relaxed));

        ft::StretchEngine* sEng = (sMode > 0 && d.stretchPool != nullptr) ? d.stretchPool->getEngine(sMode) : nullptr;

        double pos = d.playhead.load(std::memory_order_relaxed);
        if (sEng != nullptr)
        {
            const bool needRestart = d.stretchDirty.exchange(false, std::memory_order_acq_rel)
                                  || d.activeStretchMode != sMode
                                  || !sEng->isRunning();
            if (needRestart)
            {
                d.stretchPool->stopAll();
                ft::SampleSource sampleSrc;
                sampleSrc.left = srcL;
                sampleSrc.right = srcR;
                sampleSrc.frames = static_cast<int>(totalFrames);
                sampleSrc.sampleRate = d.audio->sampleRate;
                const int rStart = loopOn ? juce::jlimit(0, sampleSrc.frames - 1, static_cast<int>(loopIn)) : 0;
                const int rEnd = (loopOn && loopOut > loopIn + 256.0)
                    ? juce::jlimit(rStart + 1, sampleSrc.frames, static_cast<int>(loopOut))
                    : sampleSrc.frames;
                const int log2Sz = (sMode == 2 || sMode == 5) ? 11 : 12; // 2048 for WSOLA/ESOLA, 4096 for Paul/Granular
                sEng->start(&d.stretchPool->tables, log2Sz, sampleSrc, rStart, rEnd, loopOn, false,
                            juce::jlimit(static_cast<double>(rStart), static_cast<double>(rEnd - 1), pos),
                            srRatio, static_cast<uint32_t>(0x464B5300u + static_cast<uint32_t>(di)));
                sEng->setBlur(sMode == 3 ? 0.35f : 0.0f);
                d.activeStretchMode = sMode;
            }
            sEng->setRate(srRatio);
            sEng->setStretch(1.0 / static_cast<double>(effTempo), false);
        }
        else if (d.activeStretchMode != 0)
        {
            if (d.stretchPool != nullptr)
                d.stretchPool->stopAll();
            d.activeStretchMode = 0;
        }

        float deckMaxL = 0.0f;
        float deckMaxR = 0.0f;
        const size_t c1Len = d.combL1.size();
        const size_t c2Len = d.combL2.size();

        for (int i = 0; i < numSamples; ++i)
        {
            float l = 0.0f;
            float r = 0.0f;

            if (sEng != nullptr)
            {
                if (sEng->isFinished())
                {
                    d.playing.store(false, std::memory_order_relaxed);
                    pos = 0.0;
                    break;
                }
                sEng->render(l, r);
                pos = sEng->currentPosition();
            }
            else
            {
                if (loopOn && loopOut > loopIn + 256.0 && pos >= loopOut)
                    pos = loopIn + std::fmod(pos - loopIn, loopOut - loopIn);

                if (pos >= static_cast<double>(totalFrames - 1))
                {
                    d.playing.store(false, std::memory_order_relaxed);
                    pos = 0.0;
                    break;
                }

                const auto idx0 = static_cast<int>(pos);
                const int idx1 = juce::jmin(idx0 + 1, static_cast<int>(totalFrames - 1));
                const float frac = static_cast<float>(pos - static_cast<double>(idx0));
                l = srcL[idx0] + (srcL[idx1] - srcL[idx0]) * frac;
                r = srcR[idx0] + (srcR[idx1] - srcR[idx0]) * frac;
            }

            // 3-band DJ EQ
            l = d.highShelf[0].process(d.midPeak[0].process(d.lowShelf[0].process(l))) * killAll;
            r = d.highShelf[1].process(d.midPeak[1].process(d.lowShelf[1].process(r))) * killAll;

            // Bipolar DJ Filter
            if (filterActive)
            {
                l = d.biFilter[0].process(l);
                r = d.biFilter[1].process(r);
            }

            // Dusty vinyl grit (mode 0: warm tape sat, 1: crush+sat, 2: harsh lo-fi)
            if (grit > 0.01f)
            {
                const int holdMul = (gritM == 0) ? 4 : ((gritM == 1) ? 10 : 18);
                const float drive = (gritM == 0) ? 1.8f : ((gritM == 1) ? 2.4f : 4.0f);
                const int hold = 1 + static_cast<int>(grit * static_cast<float>(holdMul));
                if (d.gritCounter++ >= hold)
                {
                    d.gritCounter = 0;
                    const float steps = (gritM == 0) ? (96.0f - grit * 36.0f) : ((gritM == 1) ? (64.0f - grit * 50.0f) : (32.0f - grit * 26.0f));
                    d.gritHoldL = std::round(l * steps) / steps;
                    d.gritHoldR = std::round(r * steps) / steps;
                }
                const float satL = std::tanh(d.gritHoldL * (1.0f + grit * drive));
                const float satR = std::tanh(d.gritHoldR * (1.0f + grit * drive));
                l += (satL - l) * grit;
                r += (satR - r) * grit;
            }

            // Tempo-synced stereo echo/delay
            if (delayLen > 128)
            {
                const size_t readIdx = (d.delayWrite + delayLen - delaySamples) % delayLen;
                const float dL = d.delayL[readIdx];
                const float dR = d.delayR[readIdx];
                const float fb = 0.46f * (0.35f + 0.65f * dlyMix);
                d.delayL[d.delayWrite] = l + dR * fb;
                d.delayR[d.delayWrite] = r + dL * fb;
                d.delayWrite = (d.delayWrite + 1) % delayLen;
                if (dlyMix > 0.005f)
                {
                    l += dL * dlyMix * 0.72f;
                    r += dR * dlyMix * 0.72f;
                }
            }

            // Lightweight stereo reverb wash
            if (c1Len > 8 && c2Len > 8 && revMix > 0.005f)
            {
                const float inMono = 0.5f * (l + r);
                const float oL1 = d.combL1[d.combPos1];
                const float oR1 = d.combR1[d.combPos1];
                const float oL2 = d.combL2[d.combPos2];
                const float oR2 = d.combR2[d.combPos2];
                const float damp = 0.45f;
                d.revLpL = d.revLpL * damp + (oL1 + oL2) * 0.5f * (1.0f - damp);
                d.revLpR = d.revLpR * damp + (oR1 + oR2) * 0.5f * (1.0f - damp);
                d.combL1[d.combPos1] = inMono + d.revLpL * revFb;
                d.combR1[d.combPos1] = inMono + d.revLpR * juce::jmin(0.92f, revFb + 0.02f);
                d.combL2[d.combPos2] = inMono + oL2 * juce::jmax(0.35f, revFb - 0.04f);
                d.combR2[d.combPos2] = inMono + oR2 * juce::jmax(0.35f, revFb - 0.02f);
                d.combPos1 = (d.combPos1 + 1) % c1Len;
                d.combPos2 = (d.combPos2 + 1) % c2Len;
                l += d.revLpL * revMix * 0.65f;
                r += d.revLpR * revMix * 0.65f;
            }

            // Tempo-synced Beat Repeat slip-roll module (click-free crossfade, returns to live beat on release)
            if (brBufLen > 128)
            {
                if (brActive)
                {
                    if (!d.beatRepeatWasActive || d.beatRepeatLen != brPeriod)
                    {
                        d.beatRepeatWasActive = true;
                        d.beatRepeatLen = brPeriod;
                        d.beatRepeatEnd = d.beatRepeatWrite;
                        d.beatRepeatStart = (d.beatRepeatWrite + brBufLen - brPeriod) % brBufLen;
                        d.beatRepeatRead = d.beatRepeatStart;
                    }
                    const float rL = d.beatRepeatL[d.beatRepeatRead];
                    const float rR = d.beatRepeatR[d.beatRepeatRead];
                    d.beatRepeatRead = (d.beatRepeatRead + 1) % brBufLen;
                    if (d.beatRepeatRead == d.beatRepeatEnd)
                        d.beatRepeatRead = d.beatRepeatStart;
                    d.beatRepeatMix += (1.0f - d.beatRepeatMix) * 0.08f;
                    l += (rL - l) * d.beatRepeatMix;
                    r += (rR - r) * d.beatRepeatMix;
                }
                else
                {
                    d.beatRepeatWasActive = false;
                    d.beatRepeatL[d.beatRepeatWrite] = l;
                    d.beatRepeatR[d.beatRepeatWrite] = r;
                    d.beatRepeatWrite = (d.beatRepeatWrite + 1) % brBufLen;
                    d.beatRepeatMix *= 0.90f;
                    if (d.beatRepeatMix < 1.0e-4f)
                        d.beatRepeatMix = 0.0f;
                }
            }

            d.smoothGain += (targetGain - d.smoothGain) * 0.01f;
            d.smoothHpGain += (targetHpGain - d.smoothHpGain) * 0.01f;
            const float ol = l * d.smoothGain;
            const float or_ = r * d.smoothGain;

            if (routeToTap)
            {
                tapL[i] += ol;
                tapR[i] += or_;
            }
            else
            {
                outL[i] += ol;
                if (outR != nullptr)
                    outR[i] += or_;
            }

            float meterL = std::abs(ol);
            float meterR = std::abs(or_);
            if (hasHpOut && d.smoothHpGain > 1.0e-5f)
            {
                const float hl = l * d.smoothHpGain;
                const float hr = r * d.smoothHpGain;
                hpL[i] += hl;
                hpR[i] += hr;
                maxHpL = juce::jmax(maxHpL, std::abs(hpL[i]));
                maxHpR = juce::jmax(maxHpR, std::abs(hpR[i]));
                meterL = juce::jmax(meterL, std::abs(hl));
                meterR = juce::jmax(meterR, std::abs(hr));
            }

            deckMaxL = juce::jmax(deckMaxL, meterL);
            deckMaxR = juce::jmax(deckMaxR, meterR);
            if (sEng == nullptr)
                pos += step;
        }

        d.playhead.store(pos, std::memory_order_relaxed);
        updatePeakAtomic(d.peakL, deckMaxL);
        updatePeakAtomic(d.peakR, deckMaxR);
    }

    // Mix Sample Browser audition preview into master output
    if (previewPlaying.load(std::memory_order_relaxed))
    {
        const juce::SpinLock::ScopedTryLockType pLock(previewLock);
        if (pLock.isLocked() && previewAudio != nullptr && previewAudio->numSamples > 1)
        {
            const float* pSrcL = previewAudio->buffer.getReadPointer(0);
            const float* pSrcR = previewAudio->buffer.getReadPointer(previewAudio->buffer.getNumChannels() > 1 ? 1 : 0);
            const double pTotal = static_cast<double>(previewAudio->numSamples - 1);
            const double pStep = previewAudio->sampleRate / juce::jmax(1.0, hostSampleRate);
            double pPos = previewPos.load(std::memory_order_relaxed);
            constexpr float pGain = 0.85f;
            for (int i = 0; i < numSamples; ++i)
            {
                if (pPos >= pTotal)
                {
                    previewPlaying.store(false, std::memory_order_relaxed);
                    pPos = 0.0;
                    break;
                }
                const int idx0 = static_cast<int>(pPos);
                const int idx1 = idx0 + 1;
                const float frac = static_cast<float>(pPos - static_cast<double>(idx0));
                const float l = (pSrcL[idx0] + (pSrcL[idx1] - pSrcL[idx0]) * frac) * pGain;
                const float r = (pSrcR[idx0] + (pSrcR[idx1] - pSrcR[idx0]) * frac) * pGain;
                outL[i] += l;
                if (outR != nullptr)
                    outR[i] += r;
                pPos += pStep;
            }
            previewPos.store(pPos, std::memory_order_relaxed);
        }
    }

    for (int i = 0; i < numSamples; ++i)
    {
        maxMasterL = juce::jmax(maxMasterL, std::abs(outL[i]));
        if (outR != nullptr)
            maxMasterR = juce::jmax(maxMasterR, std::abs(outR[i]));
    }
    updatePeakAtomic(masterPeakL, maxMasterL);
    updatePeakAtomic(masterPeakR, numOutCh > 1 ? maxMasterR : maxMasterL);
    updatePeakAtomic(hpPeakL, maxHpL);
    updatePeakAtomic(hpPeakR, maxHpR);

    // Update stereo image scope & running L/R correlation
    if (numSamples > 0)
    {
        const int stride = std::max(1, numSamples / 16);
        size_t wp = scopeWrite.load(std::memory_order_relaxed);
        double sumLR = 0.0, sumL2 = 0.0, sumR2 = 0.0;
        for (int i = 0; i < numSamples; i += stride)
        {
            const float sl = outL[i];
            const float sr = (outR != nullptr) ? outR[i] : sl;
            scopeL[wp] = sl;
            scopeR[wp] = sr;
            wp = (wp + 1) % kScopePoints;
            sumLR += static_cast<double>(sl) * static_cast<double>(sr);
            sumL2 += static_cast<double>(sl) * static_cast<double>(sl);
            sumR2 += static_cast<double>(sr) * static_cast<double>(sr);
        }
        scopeWrite.store(wp, std::memory_order_relaxed);
        const double denom = std::sqrt(sumL2 * sumR2);
        const float blkCorr = (denom > 1.0e-10) ? static_cast<float>(juce::jlimit(-1.0, 1.0, sumLR / denom)) : 0.0f;
        const float prevCorr = stereoCorr.load(std::memory_order_relaxed);
        stereoCorr.store(prevCorr * 0.78f + blkCorr * 0.22f, std::memory_order_relaxed);
    }

    // Direct-to-WAV stereo recording (lock-free try-lock into JUCE ThreadedWriter)
    if (recording.load(std::memory_order_relaxed) && numSamples > 0)
    {
        const juce::SpinLock::ScopedTryLockType rLock(recordLock);
        if (rLock.isLocked() && recordWriter != nullptr)
        {
            const float* recPtrs[2] = { outL, (outR != nullptr) ? outR : outL };
            recordWriter->write(recPtrs, numSamples);
            recordSamples.fetch_add(numSamples, std::memory_order_relaxed);
        }
    }
}

DustyDeckStatus DustyDeckEngine::getDeckStatus(int deck)
{
    DustyDeckStatus st;
    if (deck < 0 || deck >= kNumDecks)
        return st;
    auto& d = decks[static_cast<size_t>(deck)];
    st.playing = d.playing.load(std::memory_order_relaxed);
    st.detectedBpm = d.detectedBpm.load(std::memory_order_relaxed);
    st.tempoRatio = d.tempoRatio.load(std::memory_order_relaxed);
    st.effectiveBpm = st.detectedBpm * static_cast<double>(st.tempoRatio);
    st.loopActive = d.loopActive.load(std::memory_order_relaxed);
    st.loopBeats = d.loopBeats.load(std::memory_order_relaxed);
    st.peakL = d.peakL.exchange(0.0f, std::memory_order_relaxed);
    st.peakR = d.peakR.exchange(0.0f, std::memory_order_relaxed);

    const double ph = d.playhead.load(std::memory_order_relaxed);
    const double lIn = d.loopInSample.load(std::memory_order_relaxed);
    const double lOut = d.loopOutSample.load(std::memory_order_relaxed);

    const juce::SpinLock::ScopedTryLockType lock(d.dataLock);
    if (!lock.isLocked())
    {
        st.lockContended = true;
        return st;
    }
    if (d.audio != nullptr)
    {
        st.loaded = true;
        st.trackName = d.audio->trackName;
        st.durationSeconds = d.audio->durationSeconds;
        const double denom = static_cast<double>(std::max<juce::int64>(1, d.audio->numSamples));
        st.positionNorm = juce::jlimit(0.0, 1.0, ph / denom);
        st.positionSeconds = ph / juce::jmax(1.0, d.audio->sampleRate);
        st.loopInNorm = juce::jlimit(0.0, 1.0, lIn / denom);
        st.loopOutNorm = juce::jlimit(0.0, 1.0, lOut / denom);
        st.keyName = d.audio->keyName;
        st.camelotCode = d.audio->camelotCode;
        st.phraseNorms = d.audio->phraseNorms;
        st.overviewPeaks = d.audio->overviewPeaks;
        st.overviewBands = d.audio->overviewBands;
        for (int c = 0; c < kNumHotCues; ++c)
        {
            const double cp = d.cueSamples[static_cast<size_t>(c)].load(std::memory_order_relaxed);
            st.cueNorms[static_cast<size_t>(c)] = cp >= 0.0 ? juce::jlimit(0.0, 1.0, cp / denom) : -1.0;
        }
    }
    return st;
}

bool DustyDeckEngine::copyLiveWindow(int deck, std::array<float, 128>& outPeaks, bool& outLoaded,
                                     double& outBeatOffsetSec, double& outBeatPeriodSec, float& outPhaseError,
                                     double windowSeconds,
                                     std::array<DustyDeckBandPeak, 128>* outBands) const
{
    if (deck < 0 || deck >= kNumDecks)
    {
        outLoaded = false;
        outPeaks.fill(0.0f);
        return true;
    }
    const auto& d = decks[static_cast<size_t>(deck)];
    const double ph = d.playhead.load(std::memory_order_relaxed);
    const juce::SpinLock::ScopedTryLockType lock(const_cast<juce::SpinLock&>(d.dataLock));
    if (!lock.isLocked())
        return false;

    if (d.audio == nullptr || d.audio->numSamples <= 0)
    {
        outLoaded = false;
        outPeaks.fill(0.0f);
        return true;
    }

    outLoaded = true;
    const double sr = juce::jmax(1.0, d.audio->sampleRate);
    const double ratio = juce::jmax(0.25, static_cast<double>(d.tempoRatio.load(std::memory_order_relaxed)));
    outPhaseError = 0.0f;
    const double bpm = d.detectedBpm.load(std::memory_order_relaxed);
    if (bpm > 20.0)
    {
        const double beatSamples = (60.0 / bpm) * sr;
        double phMod = std::fmod(ph - d.beatOffsetSample.load(std::memory_order_relaxed), beatSamples);
        if (phMod < 0.0) phMod += beatSamples;
        // Convert source-sample beat offset/period into real-time playback seconds
        outBeatOffsetSec = phMod / (sr * ratio);
        outBeatPeriodSec = beatSamples / (sr * ratio);

        // Compute live phase error (-0.5..+0.5) relative to active master deck
        const int md = masterDeck.load(std::memory_order_relaxed);
        if (md >= 0 && md < kNumDecks && deck != md)
        {
            const auto& m = decks[static_cast<size_t>(md)];
            const double mBpm = m.detectedBpm.load(std::memory_order_relaxed);
            const juce::SpinLock::ScopedTryLockType mLock(const_cast<juce::SpinLock&>(m.dataLock));
            if (mLock.isLocked() && m.audio != nullptr && mBpm > 20.0)
            {
                const double mBeat = (60.0 / mBpm) * m.audio->sampleRate;
                double mPh = std::fmod((m.playhead.load(std::memory_order_relaxed) - m.beatOffsetSample.load(std::memory_order_relaxed)) / mBeat, 1.0);
                if (mPh < 0.0) mPh += 1.0;
                const double dPh = phMod / beatSamples;
                double dp = dPh - mPh;
                if (dp > 0.5) dp -= 1.0;
                if (dp < -0.5) dp += 1.0;
                outPhaseError = static_cast<float>(dp);
            }
        }
    }
    else
    {
        outBeatOffsetSec = 0.0;
        outBeatPeriodSec = 0.0;
    }
    const juce::int64 total = d.audio->numSamples;
    // Scale visible window by tempoRatio so all synced decks scroll at identical speed
    const double halfWin = juce::jmax(0.25, windowSeconds * 0.5) * sr * ratio;
    const double startPos = ph - halfWin;
    const double samplesPerBin = (halfWin * 2.0) / static_cast<double>(outPeaks.size());
    const float* lPtr = d.audio->buffer.getReadPointer(0);
    const float* rPtr = d.audio->buffer.getReadPointer(d.audio->buffer.getNumChannels() > 1 ? 1 : 0);

    const float baseLow = static_cast<float>(1.0 - std::exp(-2.0 * kPi * 250.0 / sr));
    const float baseHigh = static_cast<float>(1.0 - std::exp(-2.0 * kPi * 2500.0 / sr));
    float lpLow = 0.0f;
    float lpHigh = 0.0f;

    for (size_t b = 0; b < outPeaks.size(); ++b)
    {
        const double bStart = startPos + static_cast<double>(b) * samplesPerBin;
        const double bEnd = bStart + samplesPerBin;
        const juce::int64 i0 = static_cast<juce::int64>(std::floor(bStart));
        const juce::int64 i1 = std::max(i0 + 1, static_cast<juce::int64>(std::ceil(bEnd)));

        if (i1 <= 0 || i0 >= total)
        {
            outPeaks[b] = 0.0f;
            if (outBands != nullptr) (*outBands)[b] = DustyDeckBandPeak{};
            continue;
        }
        const juce::int64 c0 = std::max<juce::int64>(0, i0);
        const juce::int64 c1 = std::min<juce::int64>(total, i1);
        const juce::int64 span = c1 - c0;
        const juce::int64 step = std::max<juce::int64>(1, span / 24);
        const float aLowS = static_cast<float>(1.0 - std::pow(1.0 - baseLow, static_cast<double>(step)));
        const float aHighS = static_cast<float>(1.0 - std::pow(1.0 - baseHigh, static_cast<double>(step)));
        float pk = 0.0f, pkL = 0.0f, pkM = 0.0f, pkH = 0.0f;
        for (juce::int64 s = c0; s < c1; s += step)
        {
            const float x = 0.5f * (lPtr[s] + rPtr[s]);
            const float m = std::abs(x);
            if (m > pk) pk = m;
            if (outBands != nullptr)
            {
                lpLow += aLowS * (x - lpLow);
                lpHigh += aHighS * (x - lpHigh);
                const float lo = std::abs(lpLow);
                const float md = std::abs(lpHigh - lpLow);
                const float hi = std::abs(x - lpHigh);
                if (lo > pkL) pkL = lo;
                if (md > pkM) pkM = md;
                if (hi > pkH) pkH = hi;
            }
        }
        outPeaks[b] = juce::jlimit(0.0f, 1.0f, pk);
        if (outBands != nullptr)
        {
            (*outBands)[b] = { juce::jlimit(0.0f, 1.0f, pkL * 1.45f),
                               juce::jlimit(0.0f, 1.0f, pkM * 1.45f),
                               juce::jlimit(0.0f, 1.0f, pkH * 1.85f) };
        }
    }
    return true;
}

void DustyDeckEngine::setHeadphoneGain(float gain)
{
    headphoneGain.store(juce::jlimit(0.0f, 1.5f, gain), std::memory_order_relaxed);
}

void DustyDeckEngine::setMonitorMode(int mode)
{
    monitorMode.store(juce::jlimit(0, 1, mode), std::memory_order_relaxed);
}

void DustyDeckEngine::copyStereoScope(std::array<float, kScopePoints>& outL, std::array<float, kScopePoints>& outR, float& outCorrelation) const
{
    const size_t wp = scopeWrite.load(std::memory_order_relaxed);
    for (size_t i = 0; i < kScopePoints; ++i)
    {
        const size_t idx = (wp + i) % kScopePoints;
        outL[i] = scopeL[idx];
        outR[i] = scopeR[idx];
    }
    outCorrelation = stereoCorr.load(std::memory_order_relaxed);
}

bool DustyDeckEngine::startRecording(const juce::File& outputDir, juce::String& outPath, juce::String& errorOut)
{
    if (recording.load(std::memory_order_relaxed))
    {
        outPath = lastRecordPath;
        return true;
    }

    juce::File targetDir = outputDir;
    if (!targetDir.isDirectory())
    {
        if (!targetDir.createDirectory())
        {
            errorOut = "Could not create output directory.";
            return false;
        }
    }

    const auto stamp = juce::Time::getCurrentTime().formatted("%Y-%m-%d_%H-%M-%S");
    juce::File file = targetDir.getChildFile("DustyDeck_" + stamp + ".wav");
    int suffix = 1;
    while (file.existsAsFile() && suffix < 100)
        file = targetDir.getChildFile("DustyDeck_" + stamp + "_" + juce::String(suffix++) + ".wav");

    auto stream = std::unique_ptr<juce::FileOutputStream>(file.createOutputStream());
    if (stream == nullptr || !stream->openedOk())
    {
        errorOut = "Could not open recording file for writing.";
        return false;
    }

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wav.createWriterFor(stream.get(), juce::jmax(8000.0, hostSampleRate), 2, 24, {}, 0));
    if (writer == nullptr)
    {
        errorOut = "Failed to initialize WAV writer.";
        return false;
    }
    stream.release(); // owned by writer now

    if (!recordThread.isThreadRunning())
        recordThread.startThread();

    auto threaded = std::make_unique<juce::AudioFormatWriter::ThreadedWriter>(writer.release(), recordThread, 32768);
    {
        const juce::SpinLock::ScopedLockType rLock(recordLock);
        recordWriter = std::move(threaded);
        lastRecordPath = file.getFullPathName();
        recordSamples.store(0, std::memory_order_relaxed);
        recording.store(true, std::memory_order_relaxed);
    }
    outPath = lastRecordPath;
    return true;
}

void DustyDeckEngine::stopRecording(juce::String& outPath)
{
    recording.store(false, std::memory_order_relaxed);
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> oldWriter;
    {
        const juce::SpinLock::ScopedLockType rLock(recordLock);
        oldWriter = std::move(recordWriter);
        outPath = lastRecordPath;
    }
    oldWriter.reset(); // flushes FIFO cleanly to disk outside lock
}

double DustyDeckEngine::getRecordingSeconds() const
{
    return static_cast<double>(recordSamples.load(std::memory_order_relaxed)) / juce::jmax(1.0, hostSampleRate);
}

juce::String DustyDeckEngine::getLastRecordingPath() const
{
    const juce::SpinLock::ScopedTryLockType rLock(const_cast<juce::SpinLock&>(recordLock));
    return rLock.isLocked() ? lastRecordPath : juce::String();
}

void DustyDeckEngine::consumeMasterPeaks(float& outL, float& outR)
{
    outL = masterPeakL.exchange(0.0f, std::memory_order_relaxed);
    outR = masterPeakR.exchange(0.0f, std::memory_order_relaxed);
}

void DustyDeckEngine::consumeHeadphonePeaks(float& outL, float& outR)
{
    outL = hpPeakL.exchange(0.0f, std::memory_order_relaxed);
    outR = hpPeakR.exchange(0.0f, std::memory_order_relaxed);
}
} // namespace studio
