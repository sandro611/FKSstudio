#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

namespace studio
{
namespace loudness
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kPeakCeilingDb = -1.0;
constexpr double kPeakCeilingLinear = 0.8912509381337456; // 10^(-1/20)
constexpr double kAbsoluteGateLufs = -70.0;
constexpr double kRelativeGateOffsetLu = -10.0;

enum class Preset
{
    streaming = 0,     // -14 LUFS
    podcast = 1,       // -16 LUFS
    club = 2,          // -9 LUFS
    liveBroadcast = 3, // -23 LUFS
    raw = 4            // no loudness change
};

inline double targetLufsForPreset(Preset preset)
{
    switch (preset)
    {
        case Preset::streaming:     return -14.0;
        case Preset::podcast:       return -16.0;
        case Preset::club:          return -9.0;
        case Preset::liveBroadcast: return -23.0;
        case Preset::raw:           return std::numeric_limits<double>::quiet_NaN();
    }
    return -14.0;
}

inline const char* presetName(Preset preset)
{
    switch (preset)
    {
        case Preset::streaming:     return "Streaming (-14 LUFS)";
        case Preset::podcast:       return "Podcast (-16 LUFS)";
        case Preset::club:          return "Club (-9 LUFS)";
        case Preset::liveBroadcast: return "Live broadcast (-23 LUFS)";
        case Preset::raw:           return "Raw (no change)";
    }
    return "Streaming (-14 LUFS)";
}

struct BiquadCoeffs
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0;
    double a1 = 0.0, a2 = 0.0;
};

struct BiquadState
{
    double z1 = 0.0;
    double z2 = 0.0;

    void reset() { z1 = 0.0; z2 = 0.0; }

    double process(double x, const BiquadCoeffs& c)
    {
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return y;
    }
};

struct KWeightingFilters
{
    BiquadCoeffs preFilter;
    BiquadCoeffs rlbFilter;
};

// ITU-R BS.1770-4 K-weighting filter coefficients computed for any sample rate
// using the standard analog prototype bilinear transform parameters.
inline KWeightingFilters makeKWeightingFilters(double sampleRate)
{
    KWeightingFilters out;
    const double fs = std::max(8000.0, sampleRate);

    // Stage 1: high-shelf pre-filter (+3.999843853973347 dB, fc = 1681.974450955533 Hz, Q = 0.7071752369554196)
    {
        const double db = 3.999843853973347;
        const double f0 = 1681.974450955533;
        const double q  = 0.7071752369554196;
        const double k  = std::tan(kPi * f0 / fs);
        const double vh = std::pow(10.0, db / 20.0);
        const double vb = std::pow(vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;

        out.preFilter.b0 = (vh + vb * k / q + k * k) / a0;
        out.preFilter.b1 = 2.0 * (k * k - vh) / a0;
        out.preFilter.b2 = (vh - vb * k / q + k * k) / a0;
        out.preFilter.a1 = 2.0 * (k * k - 1.0) / a0;
        out.preFilter.a2 = (1.0 - k / q + k * k) / a0;
    }

    // Stage 2: RLB high-pass filter (fc = 38.13547087602444 Hz, Q = 0.5003270373238773)
    {
        const double f0 = 38.13547087602444;
        const double q  = 0.5003270373238773;
        const double k  = std::tan(kPi * f0 / fs);
        const double a0 = 1.0 + k / q + k * k;

        out.rlbFilter.b0 = 1.0 / a0;
        out.rlbFilter.b1 = -2.0 / a0;
        out.rlbFilter.b2 = 1.0 / a0;
        out.rlbFilter.a1 = 2.0 * (k * k - 1.0) / a0;
        out.rlbFilter.a2 = (1.0 - k / q + k * k) / a0;
    }

    return out;
}

inline double meanSquareToLufs(double weightedMeanSquareSum)
{
    if (weightedMeanSquareSum <= 1.0e-12)
        return -std::numeric_limits<double>::infinity();
    return -0.691 + 10.0 * std::log10(weightedMeanSquareSum);
}

// ITU-R BS.1770-4 / EBU R128 integrated loudness measurement.
// channels: array of `numChannels` pointers, each with `numFrames` float samples.
// Supports mono (G=1.0) and stereo (G_L=1.0, G_R=1.0).
inline double measureIntegratedLufs(const float* const* channels, int numChannels,
                                    int64_t numFrames, double sampleRate)
{
    if (channels == nullptr || numChannels <= 0 || numFrames <= 0 || sampleRate <= 0.0)
        return -std::numeric_limits<double>::infinity();

    const int chCount = std::min(numChannels, 2);
    const auto filters = makeKWeightingFilters(sampleRate);

    std::vector<BiquadState> pre(static_cast<size_t>(chCount));
    std::vector<BiquadState> rlb(static_cast<size_t>(chCount));

    // 400 ms gating block with 75% overlap (100 ms hop).
    const int64_t hopSize = std::max<int64_t>(1, static_cast<int64_t>(std::llround(sampleRate * 0.1)));
    const int64_t blockHops = 4; // 4 * 100 ms = 400 ms

    std::vector<double> hopEnergy[2];
    hopEnergy[0].reserve(static_cast<size_t>(numFrames / hopSize + 2));
    hopEnergy[1].reserve(static_cast<size_t>(numFrames / hopSize + 2));

    std::vector<int64_t> hopCounts;
    hopCounts.reserve(static_cast<size_t>(numFrames / hopSize + 2));

    int64_t frame = 0;
    while (frame < numFrames)
    {
        const int64_t count = std::min(hopSize, numFrames - frame);
        double e[2] = { 0.0, 0.0 };

        for (int c = 0; c < chCount; ++c)
        {
            const float* src = channels[c];
            auto& stPre = pre[static_cast<size_t>(c)];
            auto& stRlb = rlb[static_cast<size_t>(c)];
            double sumSq = 0.0;
            for (int64_t i = 0; i < count; ++i)
            {
                const double x = static_cast<double>(src[frame + i]);
                const double y = stRlb.process(stPre.process(x, filters.preFilter), filters.rlbFilter);
                sumSq += y * y;
            }
            e[c] = sumSq;
        }

        hopEnergy[0].push_back(e[0]);
        hopEnergy[1].push_back(chCount > 1 ? e[1] : 0.0);
        hopCounts.push_back(count);
        frame += count;
    }

    const size_t numHops = hopCounts.size();
    if (numHops == 0)
        return -std::numeric_limits<double>::infinity();

    std::vector<double> blockMeanSq[2];
    std::vector<double> blockLufs;

    if (numHops < static_cast<size_t>(blockHops))
    {
        // Audio shorter than 400 ms: evaluate the single block.
        double totalCount = 0.0;
        double sumE[2] = { 0.0, 0.0 };
        for (size_t h = 0; h < numHops; ++h)
        {
            totalCount += static_cast<double>(hopCounts[h]);
            sumE[0] += hopEnergy[0][h];
            sumE[1] += hopEnergy[1][h];
        }
        if (totalCount <= 0.0)
            return -std::numeric_limits<double>::infinity();
        const double z0 = sumE[0] / totalCount;
        const double z1 = sumE[1] / totalCount;
        const double l = meanSquareToLufs(z0 + z1);
        return l > kAbsoluteGateLufs ? l : -std::numeric_limits<double>::infinity();
    }

    const size_t numBlocks = numHops - static_cast<size_t>(blockHops) + 1;
    blockMeanSq[0].reserve(numBlocks);
    blockMeanSq[1].reserve(numBlocks);
    blockLufs.reserve(numBlocks);

    for (size_t b = 0; b < numBlocks; ++b)
    {
        double totalCount = 0.0;
        double sumE[2] = { 0.0, 0.0 };
        for (size_t k = 0; k < static_cast<size_t>(blockHops); ++k)
        {
            totalCount += static_cast<double>(hopCounts[b + k]);
            sumE[0] += hopEnergy[0][b + k];
            sumE[1] += hopEnergy[1][b + k];
        }
        const double z0 = totalCount > 0.0 ? sumE[0] / totalCount : 0.0;
        const double z1 = totalCount > 0.0 ? sumE[1] / totalCount : 0.0;
        blockMeanSq[0].push_back(z0);
        blockMeanSq[1].push_back(z1);
        blockLufs.push_back(meanSquareToLufs(z0 + z1));
    }

    // Pass 1: absolute gate (-70 LUFS).
    double absSum[2] = { 0.0, 0.0 };
    size_t absCount = 0;
    for (size_t b = 0; b < numBlocks; ++b)
    {
        if (blockLufs[b] > kAbsoluteGateLufs)
        {
            absSum[0] += blockMeanSq[0][b];
            absSum[1] += blockMeanSq[1][b];
            ++absCount;
        }
    }
    if (absCount == 0)
        return -std::numeric_limits<double>::infinity();

    const double meanAbsLufs = meanSquareToLufs((absSum[0] + absSum[1]) / static_cast<double>(absCount));
    const double relGate = meanAbsLufs + kRelativeGateOffsetLu;

    // Pass 2: relative gate (mean - 10 LU) and absolute gate.
    double relSum[2] = { 0.0, 0.0 };
    size_t relCount = 0;
    for (size_t b = 0; b < numBlocks; ++b)
    {
        if (blockLufs[b] > kAbsoluteGateLufs && blockLufs[b] > relGate)
        {
            relSum[0] += blockMeanSq[0][b];
            relSum[1] += blockMeanSq[1][b];
            ++relCount;
        }
    }
    if (relCount == 0)
        return -std::numeric_limits<double>::infinity();

    return meanSquareToLufs((relSum[0] + relSum[1]) / static_cast<double>(relCount));
}

inline double measurePeakLinear(const float* const* channels, int numChannels, int64_t numFrames)
{
    double peak = 0.0;
    for (int c = 0; c < numChannels; ++c)
    {
        const float* src = channels[c];
        for (int64_t i = 0; i < numFrames; ++i)
            peak = std::max(peak, static_cast<double>(std::abs(src[i])));
    }
    return peak;
}

inline double linearToDbfs(double linear)
{
    if (linear <= 1.0e-12)
        return -std::numeric_limits<double>::infinity();
    return 20.0 * std::log10(linear);
}

// Look-ahead stereo-linked peak limiter keeping sample peaks strictly under `ceilingLinear`
// (default -1.0 dBFS).
inline void applyLookAheadPeakLimiter(float* const* channels, int numChannels, int64_t numFrames,
                                      double sampleRate, double ceilingLinear = kPeakCeilingLinear)
{
    if (channels == nullptr || numChannels <= 0 || numFrames <= 0 || sampleRate <= 0.0)
        return;

    const int64_t lookAhead = std::max<int64_t>(1, static_cast<int64_t>(std::llround(sampleRate * 0.005)));
    const double releaseCoeff = std::exp(-1.0 / std::max(1.0, sampleRate * 0.050));

    // Monotonic deque storing indices of max peak inside [i, i + lookAhead].
    std::vector<int64_t> dqIdx;
    std::vector<double> dqVal;
    dqIdx.reserve(static_cast<size_t>(lookAhead + 2));
    dqVal.reserve(static_cast<size_t>(lookAhead + 2));
    size_t dqHead = 0;

    auto samplePeak = [&](int64_t idx) -> double
    {
        double p = 0.0;
        for (int c = 0; c < numChannels; ++c)
            p = std::max(p, static_cast<double>(std::abs(channels[c][idx])));
        return p;
    };

    auto pushPeak = [&](int64_t idx, double val)
    {
        while (dqIdx.size() > dqHead && dqVal.back() <= val)
        {
            dqIdx.pop_back();
            dqVal.pop_back();
        }
        dqIdx.push_back(idx);
        dqVal.push_back(val);
    };

    // Pre-fill initial look-ahead window.
    const int64_t initialEnd = std::min(numFrames, lookAhead + 1);
    for (int64_t j = 0; j < initialEnd; ++j)
        pushPeak(j, samplePeak(j));

    double gain = 1.0;

    for (int64_t i = 0; i < numFrames; ++i)
    {
        // Add new sample entering the right edge of the look-ahead window.
        const int64_t right = i + lookAhead;
        if (i > 0 && right < numFrames)
            pushPeak(right, samplePeak(right));

        // Evict samples that fell behind i.
        while (dqHead < dqIdx.size() && dqIdx[dqHead] < i)
            ++dqHead;

        if (dqHead > 1024)
        {
            dqIdx.erase(dqIdx.begin(), dqIdx.begin() + static_cast<std::ptrdiff_t>(dqHead));
            dqVal.erase(dqVal.begin(), dqVal.begin() + static_cast<std::ptrdiff_t>(dqHead));
            dqHead = 0;
        }

        const double windowPeak = (dqHead < dqVal.size()) ? dqVal[dqHead] : 0.0;
        const double targetGain = (windowPeak > ceilingLinear) ? (ceilingLinear / windowPeak) : 1.0;

        if (targetGain < gain)
            gain = targetGain; // instant attack to guarantee ceiling
        else
            gain = releaseCoeff * gain + (1.0 - releaseCoeff) * targetGain;

        const float g = static_cast<float>(gain);
        for (int c = 0; c < numChannels; ++c)
        {
            float s = channels[c][i] * g;
            // Final safety clamp for any floating-point rounding overshoot.
            if (s > static_cast<float>(ceilingLinear))
                s = static_cast<float>(ceilingLinear);
            else if (s < -static_cast<float>(ceilingLinear))
                s = -static_cast<float>(ceilingLinear);
            channels[c][i] = s;
        }
    }
}

// Applies gain + look-ahead peak limiter to reach targetLufs (integrated BS.1770-4)
// while keeping sample peaks under -1.0 dBFS.
inline double normalizeToLufs(float* const* channels, int numChannels, int64_t numFrames,
                              double sampleRate, double targetLufs,
                              double ceilingLinear = kPeakCeilingLinear)
{
    const double initialLufs = measureIntegratedLufs(
        const_cast<const float* const*>(channels), numChannels, numFrames, sampleRate);
    if (!std::isfinite(initialLufs))
        return initialLufs;

    // Keep an upper safety bound on applied gain (+24 dB) to avoid exploding ultra-quiet stems.
    const double maxGainDb = 24.0;
    double gainDb = std::clamp(targetLufs - initialLufs, -48.0, maxGainDb);
    const double gainLin = std::pow(10.0, gainDb / 20.0);

    for (int c = 0; c < numChannels; ++c)
    {
        float* dst = channels[c];
        const float g = static_cast<float>(gainLin);
        for (int64_t i = 0; i < numFrames; ++i)
            dst[i] *= g;
    }

    applyLookAheadPeakLimiter(channels, numChannels, numFrames, sampleRate, ceilingLinear);

    double postLufs = measureIntegratedLufs(
        const_cast<const float* const*>(channels), numChannels, numFrames, sampleRate);

    // One gentle make-up pass if heavy limiting pulled loudness below target.
    if (std::isfinite(postLufs) && postLufs < targetLufs - 0.5)
    {
        const double makeupDb = std::clamp(targetLufs - postLufs, 0.0, 6.0);
        const float makeupLin = static_cast<float>(std::pow(10.0, makeupDb / 20.0));
        for (int c = 0; c < numChannels; ++c)
        {
            float* dst = channels[c];
            for (int64_t i = 0; i < numFrames; ++i)
                dst[i] *= makeupLin;
        }
        applyLookAheadPeakLimiter(channels, numChannels, numFrames, sampleRate, ceilingLinear);
        postLufs = measureIntegratedLufs(
            const_cast<const float* const*>(channels), numChannels, numFrames, sampleRate);
    }

    return postLufs;
}

// Triangular PDF dither for 16-bit integer output (amplitude +/- 1 LSB at 16-bit).
inline void applyTpdfDither16Bit(float* const* channels, int numChannels, int64_t numFrames,
                                 uint32_t seed = 0x464B5331u)
{
    if (channels == nullptr || numChannels <= 0 || numFrames <= 0)
        return;

    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
    constexpr float lsb = 1.0f / 32768.0f;

    for (int c = 0; c < numChannels; ++c)
    {
        float* dst = channels[c];
        for (int64_t i = 0; i < numFrames; ++i)
        {
            const float dither = (dist(rng) + dist(rng)) * lsb;
            dst[i] = std::clamp(dst[i] + dither, -1.0f, 1.0f);
        }
    }
}
} // namespace loudness
} // namespace studio
