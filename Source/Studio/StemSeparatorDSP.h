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

    void reset() noexcept { z1 = z2 = 0.0f; }

    void setLowPass(double sr, double freq, double q = 0.7071067811865476) noexcept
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

    void setHighPass(double sr, double freq, double q = 0.7071067811865476) noexcept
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

    void setAllPass(double sr, double freq, double q = 0.7071067811865476) noexcept
    {
        const double w0 = 2.0 * juce::MathConstants<double>::pi * juce::jlimit(20.0, sr * 0.45, freq) / sr;
        const double c = std::cos(w0);
        const double s = std::sin(w0);
        const double alpha = s / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = static_cast<float>((1.0 - alpha) / a0);
        b1 = static_cast<float>((-2.0 * c) / a0);
        b2 = static_cast<float>((1.0 + alpha) / a0);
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

// 4th-order Linkwitz-Riley (24 dB/oct) crossover stage = two cascaded 2nd-order Butterworth filters.
// Exact identity: LP4(fc) + HP4(fc) == AP2(fc, Q = 1/sqrt(2)) in both magnitude and phase.
struct LR4Filter
{
    BiquadFilter s1, s2;

    void setLowPass(double sr, double freq) noexcept
    {
        s1.setLowPass(sr, freq);
        s2.setLowPass(sr, freq);
    }

    void setHighPass(double sr, double freq) noexcept
    {
        s1.setHighPass(sr, freq);
        s2.setHighPass(sr, freq);
    }

    void reset() noexcept
    {
        s1.reset();
        s2.reset();
    }

    inline float process(float x) noexcept
    {
        return s2.process(s1.process(x));
    }
};

struct BandTransientDetector
{
    float fastAtk = 0.8f, fastRel = 0.99f;
    float slowAtk = 0.99f, slowRel = 0.999f;
    float fastEnv = 0.0f;
    float slowEnv = 0.0f;

    void prepare(double sr, double fAtkMs, double fRelMs, double sAtkMs, double sRelMs) noexcept
    {
        fastAtk = static_cast<float>(std::exp(-1.0 / (juce::jmax(0.05, fAtkMs) * 0.001 * sr)));
        fastRel = static_cast<float>(std::exp(-1.0 / (juce::jmax(1.0, fRelMs) * 0.001 * sr)));
        slowAtk = static_cast<float>(std::exp(-1.0 / (juce::jmax(1.0, sAtkMs) * 0.001 * sr)));
        slowRel = static_cast<float>(std::exp(-1.0 / (juce::jmax(5.0, sRelMs) * 0.001 * sr)));
        reset();
    }

    void reset() noexcept
    {
        fastEnv = 0.0f;
        slowEnv = 0.0f;
    }

    inline float process(float level, float focus) noexcept
    {
        const float fC = (level > fastEnv) ? fastAtk : fastRel;
        const float sC = (level > slowEnv) ? slowAtk : slowRel;
        fastEnv = fC * fastEnv + (1.0f - fC) * level;
        slowEnv = sC * slowEnv + (1.0f - sC) * level;
        const float denom = juce::jmax(1.0e-4f, fastEnv + 0.002f);
        const float ratio = (fastEnv - slowEnv * 0.92f) / denom;
        const float gain = 1.45f + focus * 1.45f;
        return juce::jlimit(0.0f, 1.0f, ratio * gain);
    }
};

// Real-time zero-allocation 5-stem splitter (Drums, Bass, Vocal, Melody, Other).
// Uses a phase-coherent 4-band Linkwitz-Riley 4th-order (24 dB/oct) crossover tree with
// exact all-pass phase compensation, independent per-band transient detectors, and
// power-based Mid/Side separation.
// Crossover frequencies: 150 Hz (Sub/Bass), 320 Hz (Low-Mid), 4200 Hz (Vocal/Mid vs High/Air).
class StemSeparatorDSP
{
public:
    static constexpr double kBassFreqHz   = 150.0;
    static constexpr double kLowMidFreqHz = 320.0;
    static constexpr double kHighFreqHz   = 4200.0;

    void prepare(double sampleRate)
    {
        sr = sampleRate > 8000.0 ? sampleRate : 44100.0;
        for (size_t c = 0; c < 2; ++c)
        {
            lp1[c].setLowPass(sr, kBassFreqHz);
            hp1[c].setHighPass(sr, kBassFreqHz);

            lp2[c].setLowPass(sr, kLowMidFreqHz);
            hp2[c].setHighPass(sr, kLowMidFreqHz);
            ap2ForLow[c].setAllPass(sr, kLowMidFreqHz);

            lp3[c].setLowPass(sr, kHighFreqHz);
            hp3[c].setHighPass(sr, kHighFreqHz);
            ap3ForLow[c].setAllPass(sr, kHighFreqHz);
            ap3ForLowMid[c].setAllPass(sr, kHighFreqHz);
        }

        // Independent per-band transient detectors tuned to each drum element's envelope.
        lowTrans.prepare(sr, 2.5, 42.0, 48.0, 220.0);
        lowMidTrans.prepare(sr, 2.0, 34.0, 40.0, 190.0);
        midTrans.prepare(sr, 1.5, 26.0, 32.0, 160.0);
        highTrans.prepare(sr, 0.8, 18.0, 25.0, 120.0);

        msSmooth = static_cast<float>(std::exp(-1.0 / (0.018 * sr)));
        reset();
    }

    void reset()
    {
        for (size_t c = 0; c < 2; ++c)
        {
            lp1[c].reset();
            hp1[c].reset();
            lp2[c].reset();
            hp2[c].reset();
            ap2ForLow[c].reset();
            lp3[c].reset();
            hp3[c].reset();
            ap3ForLow[c].reset();
            ap3ForLowMid[c].reset();
        }
        lowTrans.reset();
        lowMidTrans.reset();
        midTrans.reset();
        highTrans.reset();
        midPwr = 0.0f;
        sidePwr = 0.0f;
        lowMidPwr = 0.0f;
        lowSidePwr = 0.0f;
    }

    // Splits one stereo input frame (inL, inR) into 5 stereo stem frames.
    // focus in [0.0, 1.0] sharpens transient isolation and Mid/Side selectivity.
    inline void splitFrame(float inL, float inR, float focus,
                           std::array<float, kNumStems>& outL,
                           std::array<float, kNumStems>& outR) noexcept
    {
        const float f = juce::jlimit(0.0f, 1.0f, focus);

        // 1) Phase-coherent 4-band LR4 (24 dB/oct) split with all-pass alignment.
        const float rawLowL = lp1[0].process(inL);
        const float rawLowR = lp1[1].process(inR);
        const float hi1L    = hp1[0].process(inL);
        const float hi1R    = hp1[1].process(inR);

        const float rawLowMidL = lp2[0].process(hi1L);
        const float rawLowMidR = lp2[1].process(hi1R);
        const float hi2L       = hp2[0].process(hi1L);
        const float hi2R       = hp2[1].process(hi1R);
        const float lowAp2L    = ap2ForLow[0].process(rawLowL);
        const float lowAp2R    = ap2ForLow[1].process(rawLowR);

        const float midL    = lp3[0].process(hi2L);
        const float midR    = lp3[1].process(hi2R);
        const float highL   = hp3[0].process(hi2L);
        const float highR   = hp3[1].process(hi2R);
        const float lowL    = ap3ForLow[0].process(lowAp2L);
        const float lowR    = ap3ForLow[1].process(lowAp2R);
        const float lowMidL = ap3ForLowMid[0].process(rawLowMidL);
        const float lowMidR = ap3ForLowMid[1].process(rawLowMidR);

        // Exact phase-aligned full-band sum (flat 0 dB all-pass reconstruction).
        const float alignedL = lowL + lowMidL + midL + highL;
        const float alignedR = lowR + lowMidR + midR + highR;

        // 2) Independent per-band transient detection (prevents hi-hats from punching bass).
        const float tLow    = lowTrans.process(0.5f * (std::abs(lowL) + std::abs(lowR)), f);
        const float tLowMid = lowMidTrans.process(0.5f * (std::abs(lowMidL) + std::abs(lowMidR)), f);
        const float tMid    = midTrans.process(0.5f * (std::abs(midL) + std::abs(midR)), f);
        const float tHigh   = highTrans.process(0.5f * (std::abs(highL) + std::abs(highR)), f);

        // 3) Power-based Mid/Side dominance for vocal (center) vs melody (stereo).
        const float midBandM = 0.5f * (midL + midR);
        const float midBandS = 0.5f * (midL - midR);
        midPwr  = msSmooth * midPwr  + (1.0f - msSmooth) * (midBandM * midBandM);
        sidePwr = msSmooth * sidePwr + (1.0f - msSmooth) * (midBandS * midBandS);
        const float msTotal = juce::jmax(1.0e-9f, midPwr + sidePwr);
        const float midDominance = midPwr / msTotal;
        const float voxCenter = juce::jlimit(0.0f, 1.0f, (midDominance - (0.48f - 0.08f * f)) * (2.6f + f * 2.2f));

        // Low-mid Mid/Side dominance for bass harmonics (center) vs low pads/keys (stereo).
        const float lmM = 0.5f * (lowMidL + lowMidR);
        const float lmS = 0.5f * (lowMidL - lowMidR);
        lowMidPwr  = msSmooth * lowMidPwr  + (1.0f - msSmooth) * (lmM * lmM);
        lowSidePwr = msSmooth * lowSidePwr + (1.0f - msSmooth) * (lmS * lmS);
        const float lmTotal = juce::jmax(1.0e-9f, lowMidPwr + lowSidePwr);
        const float lmCenter = juce::jlimit(0.0f, 1.0f, ((lowMidPwr / lmTotal) - 0.45f) * 2.4f);

        // High-band Mid/Side for vocal air/sibilance vs wide percussion/shimmer.
        const float hiM = 0.5f * (highL + highR);
        const float hiS = 0.5f * (highL - highR);

        // 4) Strict per-band stem allocation (prevents high-frequency bleed into lows).

        // --- Sub/Bass band (< 150 Hz, LR4 24 dB/oct): ONLY kick punch + bass. ---
        const float kickGain = juce::jlimit(0.0f, 1.0f, tLow * (0.55f + 0.42f * f));
        const float kickL = lowL * kickGain;
        const float kickR = lowR * kickGain;
        const float bassSubL = lowL - kickL;
        const float bassSubR = lowR - kickR;

        // --- Low-Mid band (150 - 320 Hz): snare/tom body, bass harmonics, warm keys. ---
        const float snareBodyGain = juce::jlimit(0.0f, 1.0f, tLowMid * (0.50f + 0.35f * f));
        const float snareBodyL = lowMidL * snareBodyGain;
        const float snareBodyR = lowMidR * snareBodyGain;
        const float remLmM = lmM * (1.0f - snareBodyGain);
        const float remLmS = lmS * (1.0f - snareBodyGain);
        // Tight bass harmonic bleed control: higher focus keeps Bass cleaner and deeper.
        const float bassHarmGain = lmCenter * (0.42f - 0.24f * f);
        const float bassHarm = remLmM * bassHarmGain;
        const float melLowSideGain = juce::jlimit(0.0f, 1.0f, 0.70f + 0.28f * f);
        const float melLowL = remLmS * melLowSideGain;
        const float melLowR = -melLowL;

        // --- Vocal/Mid band (320 - 4200 Hz): snare crack, lead vocal, stereo melody. ---
        const float snareCrackGain = juce::jlimit(0.0f, 1.0f, tMid * (0.58f + 0.35f * f));
        const float snareCrackL = midL * snareCrackGain;
        const float snareCrackR = midR * snareCrackGain;
        const float remMidM = midBandM * (1.0f - snareCrackGain);
        const float remMidS = midBandS * (1.0f - snareCrackGain);
        const float voxMid = remMidM * voxCenter;
        const float melMidCenter = remMidM * (1.0f - voxCenter) * (0.55f + 0.30f * f);
        const float melMidSideGain = juce::jlimit(0.0f, 1.0f, 0.78f + 0.22f * f);
        const float melMidL = melMidCenter + remMidS * melMidSideGain;
        const float melMidR = melMidCenter - remMidS * melMidSideGain;

        // --- High/Air band (> 4200 Hz, LR4 24 dB/oct): hats/cymbals, vocal air, shimmer. ---
        const float hatGain = juce::jlimit(0.0f, 1.0f, (0.45f + 0.15f * f) + tHigh * (0.55f - 0.15f * f));
        const float hatL = highL * hatGain;
        const float hatR = highR * hatGain;
        const float remHiM = hiM * (1.0f - hatGain);
        const float remHiS = hiS * (1.0f - hatGain);
        const float voxAir = remHiM * voxCenter * 0.55f;
        const float melHiSideGain = juce::jlimit(0.0f, 1.0f, 0.65f + 0.30f * f);
        const float melHiL = remHiS * melHiSideGain;
        const float melHiR = -melHiL;

        // 5) Sum each stem from its phase-aligned bands.
        outL[StemDrums]  = kickL + snareBodyL + snareCrackL + hatL;
        outR[StemDrums]  = kickR + snareBodyR + snareCrackR + hatR;

        outL[StemBass]   = bassSubL + bassHarm;
        outR[StemBass]   = bassSubR + bassHarm;

        outL[StemVocal]  = voxMid + voxAir;
        outR[StemVocal]  = voxMid + voxAir;

        outL[StemMelody] = melLowL + melMidL + melHiL;
        outR[StemMelody] = melLowR + melMidR + melHiR;

        // Other: exact phase-aligned residual (unity sum = flat 0 dB all-pass, zero comb filtering).
        outL[StemOther]  = alignedL - (outL[StemDrums] + outL[StemBass] + outL[StemVocal] + outL[StemMelody]);
        outR[StemOther]  = alignedR - (outR[StemDrums] + outR[StemBass] + outR[StemVocal] + outR[StemMelody]);
    }

private:
    double sr = 44100.0;
    std::array<LR4Filter, 2> lp1, hp1, lp2, hp2, lp3, hp3;
    std::array<BiquadFilter, 2> ap2ForLow, ap3ForLow, ap3ForLowMid;
    BandTransientDetector lowTrans, lowMidTrans, midTrans, highTrans;
    float msSmooth = 0.99f;
    float midPwr = 0.0f, sidePwr = 0.0f;
    float lowMidPwr = 0.0f, lowSidePwr = 0.0f;
};
} // namespace stems
