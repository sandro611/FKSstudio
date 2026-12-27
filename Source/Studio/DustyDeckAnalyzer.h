#pragma once

#include <JuceHeader.h>

#include <array>
#include <cmath>
#include <vector>

#include "StemSeparatorDSP.h"

namespace studio
{
namespace dd_analysis
{
struct KeyResult
{
    juce::String keyName;
    juce::String camelotCode;
    int camelotNum = 0;
    bool isMinor = false;
    float confidence = 0.0f;
};

struct TrackStructureResult
{
    KeyResult key;
    std::vector<double> phraseNorms; // normalized [0..1] positions of detected 8/16-bar phrase boundaries
};

inline const char* pitchClassName(int pc) noexcept
{
    static constexpr const char* names[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    return names[((pc % 12) + 12) % 12];
}

// Camelot Wheel mapping for Major (B) and Minor (A) keyed by pitch class 0=C..11=B
inline juce::String toCamelot(int rootPc, bool isMinor, int& outNum)
{
    static constexpr int kMajorCamelot[12] = { 8, 3, 10, 5, 12, 7, 2, 9, 4, 11, 6, 1 };
    static constexpr int kMinorCamelot[12] = { 5, 12, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10 };
    const int idx = ((rootPc % 12) + 12) % 12;
    outNum = isMinor ? kMinorCamelot[idx] : kMajorCamelot[idx];
    return juce::String(outNum) + (isMinor ? "A" : "B");
}

// Compute Goertzel power at target frequency over a mono frame
inline double goertzelPower(const float* samples, int count, double sr, double freq) noexcept
{
    if (count <= 4 || freq <= 10.0 || freq >= sr * 0.48)
        return 0.0;
    const double omega = 2.0 * 3.14159265358979323846 * freq / sr;
    const double coeff = 2.0 * std::cos(omega);
    double s1 = 0.0, s2 = 0.0;
    for (int i = 0; i < count; ++i)
    {
        const double s0 = static_cast<double>(samples[i]) + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const double pwr = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    return pwr > 0.0 ? pwr : 0.0;
}

// Accumulates harmonic 12-bin chroma (octaves C2..B5) and bass chroma (C1..B2)
inline void accumulateChromaFrame(const float* monoHarmonic, const float* monoBass,
                                  int frameLen, double sr,
                                  std::array<double, 12>& outChroma,
                                  std::array<double, 12>& outBassChroma) noexcept
{
    // Harmonic chromagram across 4 octaves (MIDI 36..83 -> C2..B5)
    for (int midi = 36; midi < 84; ++midi)
    {
        const double freq = 440.0 * std::pow(2.0, (static_cast<double>(midi) - 69.0) / 12.0);
        const int pc = midi % 12;
        outChroma[static_cast<size_t>(pc)] += goertzelPower(monoHarmonic, frameLen, sr, freq);
    }
    // Bass-register chromagram (MIDI 24..47 -> C1..B2, < ~130 Hz) for relative Maj/Min tie-break
    for (int midi = 24; midi < 48; ++midi)
    {
        const double freq = 440.0 * std::pow(2.0, (static_cast<double>(midi) - 69.0) / 12.0);
        const int pc = midi % 12;
        outBassChroma[static_cast<size_t>(pc)] += goertzelPower(monoBass, frameLen, sr, freq);
    }
}

inline KeyResult estimateKeyKrumhansl(const std::array<double, 12>& chroma,
                                      const std::array<double, 12>& bassChroma)
{
    // Empirical Krumhansl-Schmuckler major & minor profiles anchored at C (index 0)
    static constexpr double kMaj[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static constexpr double kMin[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

    double cSum = 0.0, bMax = 1.0e-12;
    for (int i = 0; i < 12; ++i)
    {
        cSum += chroma[static_cast<size_t>(i)];
        if (bassChroma[static_cast<size_t>(i)] > bMax)
            bMax = bassChroma[static_cast<size_t>(i)];
    }

    KeyResult res;
    if (cSum < 1.0e-9)
        return res;

    const double cMean = cSum / 12.0;
    double cVar = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        const double d = chroma[static_cast<size_t>(i)] - cMean;
        cVar += d * d;
    }
    if (cVar < 1.0e-18)
        return res;

    auto correlate = [&](const double* tmpl, int shift) -> double
    {
        double tMean = 0.0;
        for (int i = 0; i < 12; ++i)
            tMean += tmpl[i];
        tMean /= 12.0;

        double num = 0.0, tVar = 0.0;
        for (int n = 0; n < 12; ++n)
        {
            const int idx = ((n - shift) % 12 + 12) % 12;
            const double dc = chroma[static_cast<size_t>(n)] - cMean;
            const double dt = tmpl[idx] - tMean;
            num += dc * dt;
            tVar += dt * dt;
        }
        const double denom = std::sqrt(cVar * tVar);
        return denom > 1.0e-18 ? (num / denom) : 0.0;
    };

    double bestScore = -2.0;
    int bestRoot = 0;
    bool bestMinor = false;

    for (int k = 0; k < 12; ++k)
    {
        // Small bass-register tonic bonus breaks close relative major/minor ties
        const double bassBonus = 0.04 * (bassChroma[static_cast<size_t>(k)] / bMax);
        const double rMaj = correlate(kMaj, k) + bassBonus;
        if (rMaj > bestScore)
        {
            bestScore = rMaj;
            bestRoot = k;
            bestMinor = false;
        }
        const double rMin = correlate(kMin, k) + bassBonus;
        if (rMin > bestScore)
        {
            bestScore = rMin;
            bestRoot = k;
            bestMinor = true;
        }
    }

    res.isMinor = bestMinor;
    res.keyName = juce::String(pitchClassName(bestRoot)) + (bestMinor ? "m" : "");
    res.camelotCode = toCamelot(bestRoot, bestMinor, res.camelotNum);
    res.confidence = static_cast<float>(juce::jlimit(0.0, 1.0, bestScore));
    return res;
}

inline TrackStructureResult analyzeTrackStructure(const juce::AudioBuffer<float>& buf,
                                                  double sr, double bpm, double beatOffsetSample)
{
    TrackStructureResult out;
    const int nTotal = buf.getNumSamples();
    if (nTotal < static_cast<int>(sr * 4.0) || sr < 8000.0 || bpm < 40.0)
        return out;

    const int ch = buf.getNumChannels();
    const float* lPtr = buf.getReadPointer(0);
    const float* rPtr = (ch > 1) ? buf.getReadPointer(1) : lPtr;

    // [1] Bar-synchronous feature aggregation (15 dims: 12 chroma + 3 sub/mid/high RMS)
    const double beatSamples = (60.0 / bpm) * sr;
    const double barSamples = beatSamples * 4.0;
    const int numBars = juce::jlimit(0, 256, static_cast<int>((static_cast<double>(nTotal) - beatOffsetSample) / barSamples));
    if (numBars < 8)
        return out;

    stems::StemSeparatorDSP sep;
    sep.prepare(sr);
    std::array<float, stems::kNumStems> sL {}, sR {};

    constexpr int kFeat = 15; // 12 chroma + sub/mid/high RMS
    std::vector<std::array<double, kFeat>> barFeats(static_cast<size_t>(numBars));

    std::array<double, 12> globalChroma {};
    std::array<double, 12> globalBassChroma {};

    // Downsampled analysis frame buffer per bar (max 2048 samples at ~11 kHz effective)
    constexpr int kFrame = 1024;
    const int decim = juce::jmax(1, static_cast<int>(std::round(sr / 11025.0)));
    const double decSr = sr / static_cast<double>(decim);
    std::array<float, kFrame> harmBuf {};
    std::array<float, kFrame> bassBuf {};

    for (int m = 0; m < numBars; ++m)
    {
        const int bStart = juce::jlimit(0, nTotal - 1, static_cast<int>(beatOffsetSample + static_cast<double>(m) * barSamples));
        const int bEnd = juce::jlimit(bStart + 1, nTotal, static_cast<int>(beatOffsetSample + static_cast<double>(m + 1) * barSamples));
        const int bLen = bEnd - bStart;

        double subE = 0.0, midE = 0.0, hiE = 0.0;
        int fCount = 0;
        int stride = juce::jmax(decim, bLen / (kFrame * decim));

        for (int i = bStart; i < bEnd && fCount < kFrame; i += stride)
        {
            sep.splitFrame(lPtr[i], rPtr[i], 0.70f, sL, sR);
            const float bassM = 0.5f * (sL[stems::StemBass] + sR[stems::StemBass]);
            const float melM = 0.5f * (sL[stems::StemMelody] + sR[stems::StemMelody]);
            const float voxM = 0.5f * (sL[stems::StemVocal] + sR[stems::StemVocal]);
            const float drumM = 0.5f * (sL[stems::StemDrums] + sR[stems::StemDrums]);
            const float harmM = melM + voxM + 0.5f * bassM;

            harmBuf[static_cast<size_t>(fCount)] = harmM;
            bassBuf[static_cast<size_t>(fCount)] = bassM;
            ++fCount;

            subE += static_cast<double>(bassM * bassM + drumM * drumM * 0.5f);
            midE += static_cast<double>(melM * melM + voxM * voxM);
            hiE += static_cast<double>(drumM * drumM * 0.5f);
        }

        std::array<double, 12> barChroma {};
        std::array<double, 12> barBass {};
        if (fCount >= 64)
        {
            const double effSr = decSr * (static_cast<double>(decim) / static_cast<double>(stride));
            accumulateChromaFrame(harmBuf.data(), bassBuf.data(), fCount, effSr, barChroma, barBass);
            for (int c = 0; c < 12; ++c)
            {
                globalChroma[static_cast<size_t>(c)] += barChroma[static_cast<size_t>(c)];
                globalBassChroma[static_cast<size_t>(c)] += barBass[static_cast<size_t>(c)];
                barFeats[static_cast<size_t>(m)][static_cast<size_t>(c)] = std::sqrt(barChroma[static_cast<size_t>(c)]);
            }
        }

        const double inv = 1.0 / static_cast<double>(juce::jmax(1, fCount));
        barFeats[static_cast<size_t>(m)][12] = std::sqrt(subE * inv) * 4.0;
        barFeats[static_cast<size_t>(m)][13] = std::sqrt(midE * inv) * 4.0;
        barFeats[static_cast<size_t>(m)][14] = std::sqrt(hiE * inv) * 4.0;
    }

    // [2] Global Krumhansl-Schmuckler key + Camelot Wheel code
    out.key = estimateKeyKrumhansl(globalChroma, globalBassChroma);

    // [3] Bar-by-bar Cosine Self-Similarity Matrix (SSM)
    const int L = juce::jlimit(4, 8, numBars / 4);
    if (numBars < L * 2 + 2)
        return out;

    auto cosineSim = [&](int i, int j) -> double
    {
        const auto& a = barFeats[static_cast<size_t>(i)];
        const auto& b = barFeats[static_cast<size_t>(j)];
        double dot = 0.0, na = 0.0, nb = 0.0;
        for (int d = 0; d < kFeat; ++d)
        {
            dot += a[static_cast<size_t>(d)] * b[static_cast<size_t>(d)];
            na += a[static_cast<size_t>(d)] * a[static_cast<size_t>(d)];
            nb += b[static_cast<size_t>(d)] * b[static_cast<size_t>(d)];
        }
        const double denom = std::sqrt(na * nb);
        return denom > 1.0e-12 ? (dot / denom) : 0.0;
    };

    // [4] Foote Gaussian-tapered Checkerboard Kernel along SSM main diagonal
    const double sigma = static_cast<double>(L) * 0.5;
    std::vector<double> novelty(static_cast<size_t>(numBars), 0.0);
    double maxNov = 0.0;

    for (int m = L; m < numBars - L; ++m)
    {
        double sum = 0.0;
        for (int p = -L; p < L; ++p)
        {
            for (int q = -L; q < L; ++q)
            {
                const double sign = ((p < 0) == (q < 0)) ? 1.0 : -1.0;
                const double dist2 = static_cast<double>(p * p + q * q);
                const double gWeight = std::exp(-dist2 / (2.0 * sigma * sigma));
                sum += sign * gWeight * cosineSim(m + p, m + q);
            }
        }
        novelty[static_cast<size_t>(m)] = sum > 0.0 ? sum : 0.0;
        if (novelty[static_cast<size_t>(m)] > maxNov)
            maxNov = novelty[static_cast<size_t>(m)];
    }

    // [5] Pick prominent phrase boundaries spaced >= 8 bars apart, snapped to 8-bar multiples
    if (maxNov > 1.0e-6)
    {
        const double thresh = maxNov * 0.36;
        int lastBar = -8;
        for (int m = 8; m < numBars - 4; m += 8)
        {
            // Look within +/-1 bar for a local peak and snap cleanly onto the 8-bar phrase grid
            double localPeak = 0.0;
            for (int o = -1; o <= 1; ++o)
            {
                const int idx = m + o;
                if (idx >= L && idx < numBars - L)
                    localPeak = std::max(localPeak, novelty[static_cast<size_t>(idx)]);
            }
            if (localPeak >= thresh && (m - lastBar) >= 8)
            {
                const double samplePos = beatOffsetSample + static_cast<double>(m) * barSamples;
                out.phraseNorms.push_back(juce::jlimit(0.0, 1.0, samplePos / static_cast<double>(nTotal)));
                lastBar = m;
                if (out.phraseNorms.size() >= 12)
                    break;
            }
        }
    }
    return out;
}
} // namespace dd_analysis
} // namespace studio
