#pragma once

#include <JuceHeader.h>

#include <array>
#include <cmath>

namespace stems
{
enum StemId
{
    StemDrums  = 0,
    StemBass   = 1,
    StemVocal  = 2,
    StemMelody = 3,
    StemOther  = 4,
    kNumStems  = 5
};

inline const char* getStemName(int stem)
{
    switch (stem)
    {
        case StemDrums:  return "DRUMS";
        case StemBass:   return "BASS";
        case StemVocal:  return "VOCAL";
        case StemMelody: return "MELODY";
        case StemOther:  return "OTHER";
        default:         return "";
    }
}

struct BiquadFilter
{
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
    float a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;

    void reset() { z1 = z2 = 0.0f; }

    void setLowPass(double sr, double freq, double q = 0.70710678)
    {
        const double w0 = 2.0 * juce::MathConstants<double>::pi * juce::jlimit(20.0, sr * 0.45, freq) / sr;
        const double c = std::cos(w0);
        const double s = std::sin(w0);
        const double alpha = s / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = static_cast<float>(((1.0 - c) * 0.5) / a0);
        b1 = static_cast<float>((1.0 - c) / a0);
        b2 = b0;
        a1 = static_cast<float>((-2.0 * c) / a0);
        a2 = static_cast<float>((1.0 - alpha) / a0);
    }

    void setHighPass(double sr, double freq, double q = 0.70710678)
    {
        const double w0 = 2.0 * juce::MathConstants<double>::pi * juce::jlimit(20.0, sr * 0.45, freq) / sr;
        const double c = std::cos(w0);
        const double s = std::sin(w0);
        const double alpha = s / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = static_cast<float>(((1.0 + c) * 0.5) / a0);
        b1 = static_cast<float>(-(1.0 + c) / a0);
        b2 = b0;
        a1 = static_cast<float>((-2.0 * c) / a0);
        a2 = static_cast<float>((1.0 - alpha) / a0);
    }

    inline float process(float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// Real-time zero-allocation 5-stem splitter (Drums, Bass, Vocal, Melody, Other).
// Uses stereo LR crossovers + Mid/Side mask + fast/slow transient separation with
// exact residual reconstruction so all 5 stems at 1.0 sum cleanly back to the input.
class StemSeparatorDSP
{
public:
    void prepare(double sampleRate)
    {
        sr = sampleRate > 8000.0 ? sampleRate : 44100.0;
        for (size_t c = 0; c < 2; ++c)
        {
            lpBass[c].setLowPass(sr, 165.0);
            hpBass[c].setHighPass(sr, 165.0);
            lpVocal[c].setLowPass(sr, 3800.0);
            hpVocal[c].setHighPass(sr, 3800.0);
            hpVoxLow[c].setHighPass(sr, 230.0);
        }
        fastAtk = static_cast<float>(std::exp(-1.0 / (0.0025 * sr)));
        fastRel = static_cast<float>(std::exp(-1.0 / (0.0320 * sr)));
        slowAtk = static_cast<float>(std::exp(-1.0 / (0.0400 * sr)));
        slowRel = static_cast<float>(std::exp(-1.0 / (0.1800 * sr)));
        msSmooth = static_cast<float>(std::exp(-1.0 / (0.0150 * sr)));
        reset();
    }

    void reset()
    {
        for (size_t c = 0; c < 2; ++c)
        {
            lpBass[c].reset();
            hpBass[c].reset();
            lpVocal[c].reset();
            hpVocal[c].reset();
            hpVoxLow[c].reset();
        }
        fastEnv = 0.0f;
        slowEnv = 0.0f;
        midEnv = 0.0f;
        sideEnv = 0.0f;
    }

    // Splits one stereo input frame (inL, inR) into 5 stereo stem frames.
    // focus in [0.0, 1.0] sharpens Mid/Side and transient isolation.
    inline void splitFrame(float inL, float inR, float focus,
                           std::array<float, kNumStems>& outL,
                           std::array<float, kNumStems>& outR) noexcept
    {
        const float f = juce::jlimit(0.0f, 1.0f, focus);

        const float bassL = lpBass[0].process(inL);
        const float bassR = lpBass[1].process(inR);
        const float upperL = hpBass[0].process(inL);
        const float upperR = hpBass[1].process(inR);

        const float midBandL = lpVocal[0].process(upperL);
        const float midBandR = lpVocal[1].process(upperR);
        const float highL = hpVocal[0].process(upperL);
        const float highR = hpVocal[1].process(upperR);

        const float voxBandL = hpVoxLow[0].process(midBandL);
        const float voxBandR = hpVoxLow[1].process(midBandR);

        // Fast vs slow transient detector for drums/percussion.
        const float instAbs = 0.5f * (std::abs(inL) + std::abs(inR));
        fastEnv = (instAbs > fastEnv ? fastAtk : fastRel) * fastEnv + (1.0f - (instAbs > fastEnv ? fastAtk : fastRel)) * instAbs;
        slowEnv = (instAbs > slowEnv ? slowAtk : slowRel) * slowEnv + (1.0f - (instAbs > slowEnv ? slowAtk : slowRel)) * instAbs;
        const float transientRatio = juce::jlimit(0.0f, 1.0f,
            (fastEnv - slowEnv * 0.85f) / juce::jmax(0.005f, fastEnv) * (1.25f + f * 1.15f));

        // Drums: sharp low-kick/mid transients + high percussion air.
        const float kickPart = transientRatio * (0.45f + 0.45f * f);
        const float hatPart = juce::jlimit(0.0f, 1.0f, 0.38f + 0.52f * transientRatio + 0.10f * f);
        outL[StemDrums] = bassL * kickPart + midBandL * (transientRatio * 0.65f) + highL * hatPart;
        outR[StemDrums] = bassR * kickPart + midBandR * (transientRatio * 0.65f) + highR * hatPart;

        // Bass: low band minus kick transient punch.
        outL[StemBass] = bassL - bassL * kickPart;
        outR[StemBass] = bassR - bassR * kickPart;

        // Mid/Side dominance for vocal (center) vs melody (stereo harmonic).
        const float mid = 0.5f * (voxBandL + voxBandR);
        const float side = 0.5f * (voxBandL - voxBandR);
        const float absMid = std::abs(mid);
        const float absSide = std::abs(side);
        midEnv = msSmooth * midEnv + (1.0f - msSmooth) * absMid;
        sideEnv = msSmooth * sideEnv + (1.0f - msSmooth) * absSide;

        const float totalMs = juce::jmax(1.0e-5f, midEnv + sideEnv);
        const float centerWeight = juce::jlimit(0.0f, 1.0f,
            ((midEnv / totalMs) - 0.35f) * (1.8f + f * 1.6f));
        const float nonDrum = juce::jlimit(0.0f, 1.0f, 1.0f - transientRatio * 0.72f);

        // Vocal: center-panned mid band (230 Hz - 3.8 kHz), non-transient.
        const float voxMask = centerWeight * nonDrum;
        outL[StemVocal] = mid * voxMask;
        outR[StemVocal] = mid * voxMask;

        // Melody: stereo side content + remaining harmonic mid energy.
        const float melSideGain = juce::jlimit(0.0f, 1.0f, (0.55f + 0.45f * f) * nonDrum);
        const float melMidGain = juce::jlimit(0.0f, 1.0f, (1.0f - voxMask) * (0.45f + 0.35f * f) * nonDrum);
        outL[StemMelody] = (mid * melMidGain) + (side * melSideGain);
        outR[StemMelody] = (mid * melMidGain) - (side * melSideGain);

        // Other: exact residual so neutral unity (all 1.0) reconstructs input perfectly.
        outL[StemOther] = inL - (outL[StemDrums] + outL[StemBass] + outL[StemVocal] + outL[StemMelody]);
        outR[StemOther] = inR - (outR[StemDrums] + outR[StemBass] + outR[StemVocal] + outR[StemMelody]);
    }

private:
    double sr = 44100.0;
    std::array<BiquadFilter, 2> lpBass, hpBass, lpVocal, hpVocal, hpVoxLow;
    float fastAtk = 0.9f, fastRel = 0.99f;
    float slowAtk = 0.99f, slowRel = 0.999f;
    float msSmooth = 0.99f;
    float fastEnv = 0.0f, slowEnv = 0.0f;
    float midEnv = 0.0f, sideEnv = 0.0f;
};
} // namespace stems
