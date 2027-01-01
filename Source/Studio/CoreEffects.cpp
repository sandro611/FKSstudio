#include "CoreEffects.h"
#include "FluxRackProcessor.h"
#include "MasterRackProcessor.h"
#include "MixerCoreProcessor.h"
#include "StemAnalyzerProcessor.h"
#include "StemDJMixerProcessor.h"
#include "../Shared.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace studio
{
namespace
{
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr int kMaxParams = 6;

inline bool floatsEqual(float a, float b)
{
    return std::abs(a - b) < 1.0e-6f;
}

inline float clampF(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float dbToLin(float db)
{
    return std::pow(10.0f, db * 0.05f);
}

inline float linToDb(float lin)
{
    return 20.0f * std::log10(std::max(lin, 1.0e-6f));
}

inline float softClip(float x)
{
    return std::tanh(x);
}

inline float cubicClip(float x)
{
    const float c = clampF(x, -1.5f, 1.5f);
    return c - (c * c * c) * 0.14814815f;
}

//  ---- Lightweight Biquad Filter -----------------------------------------------------------------

enum class BiquadType { lowPass, highPass, bandPass, notch, peak, lowShelf, highShelf, allPass };

struct Biquad
{
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;

    void reset() { z1 = 0.0f; z2 = 0.0f; }

    void setCoeffs(BiquadType type, double sr, float freqHz, float q, float gainDb = 0.0f)
    {
        const double safeSr = sr > 8000.0 ? sr : 44100.0;
        const float f = clampF(freqHz, 18.0f, static_cast<float>(safeSr * 0.45));
        const float safeQ = clampF(q, 0.15f, 18.0f);
        const float w0 = kTwoPi * f / static_cast<float>(safeSr);
        const float cw = std::cos(w0);
        const float sw = std::sin(w0);
        const float alpha = sw / (2.0f * safeQ);
        const float A = std::pow(10.0f, gainDb * 0.025f);

        float nb0 = 1.0f, nb1 = 0.0f, nb2 = 0.0f, na0 = 1.0f, na1 = 0.0f, na2 = 0.0f;
        switch (type)
        {
            case BiquadType::lowPass:
                nb0 = (1.0f - cw) * 0.5f; nb1 = 1.0f - cw; nb2 = nb0;
                na0 = 1.0f + alpha; na1 = -2.0f * cw; na2 = 1.0f - alpha;
                break;
            case BiquadType::highPass:
                nb0 = (1.0f + cw) * 0.5f; nb1 = -(1.0f + cw); nb2 = nb0;
                na0 = 1.0f + alpha; na1 = -2.0f * cw; na2 = 1.0f - alpha;
                break;
            case BiquadType::bandPass:
                nb0 = alpha; nb1 = 0.0f; nb2 = -alpha;
                na0 = 1.0f + alpha; na1 = -2.0f * cw; na2 = 1.0f - alpha;
                break;
            case BiquadType::notch:
                nb0 = 1.0f; nb1 = -2.0f * cw; nb2 = 1.0f;
                na0 = 1.0f + alpha; na1 = -2.0f * cw; na2 = 1.0f - alpha;
                break;
            case BiquadType::peak:
                nb0 = 1.0f + alpha * A; nb1 = -2.0f * cw; nb2 = 1.0f - alpha * A;
                na0 = 1.0f + alpha / A; na1 = -2.0f * cw; na2 = 1.0f - alpha / A;
                break;
            case BiquadType::lowShelf:
            {
                const float sqA = std::sqrt(A);
                nb0 = A * ((A + 1.0f) - (A - 1.0f) * cw + 2.0f * sqA * alpha);
                nb1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cw);
                nb2 = A * ((A + 1.0f) - (A - 1.0f) * cw - 2.0f * sqA * alpha);
                na0 = (A + 1.0f) + (A - 1.0f) * cw + 2.0f * sqA * alpha;
                na1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cw);
                na2 = (A + 1.0f) + (A - 1.0f) * cw - 2.0f * sqA * alpha;
                break;
            }
            case BiquadType::highShelf:
            {
                const float sqA = std::sqrt(A);
                nb0 = A * ((A + 1.0f) + (A - 1.0f) * cw + 2.0f * sqA * alpha);
                nb1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cw);
                nb2 = A * ((A + 1.0f) + (A - 1.0f) * cw - 2.0f * sqA * alpha);
                na0 = (A + 1.0f) - (A - 1.0f) * cw + 2.0f * sqA * alpha;
                na1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cw);
                na2 = (A + 1.0f) - (A - 1.0f) * cw - 2.0f * sqA * alpha;
                break;
            }
            case BiquadType::allPass:
                nb0 = 1.0f - alpha; nb1 = -2.0f * cw; nb2 = 1.0f + alpha;
                na0 = 1.0f + alpha; na1 = -2.0f * cw; na2 = 1.0f - alpha;
                break;
        }

        const float inv = 1.0f / (na0 > 1.0e-8f ? na0 : 1.0f);
        b0 = nb0 * inv;
        b1 = nb1 * inv;
        b2 = nb2 * inv;
        a1 = na1 * inv;
        a2 = na2 * inv;
    }

    float process(float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        if (std::abs(z1) < 1.0e-18f) z1 = 0.0f;
        if (std::abs(z2) < 1.0e-18f) z2 = 0.0f;
        return std::isfinite(y) ? y : 0.0f;
    }
};

//  ---- Delay Line --------------------------------------------------------------------------------

struct DelayLine
{
    std::vector<float> buf;
    int writePos = 0;

    void allocate(int maxSamples)
    {
        buf.assign(static_cast<size_t>(std::max(16, maxSamples)), 0.0f);
        writePos = 0;
    }

    void clear()
    {
        std::fill(buf.begin(), buf.end(), 0.0f);
        writePos = 0;
    }

    void push(float sample)
    {
        if (buf.empty()) return;
        buf[static_cast<size_t>(writePos)] = std::isfinite(sample) ? sample : 0.0f;
        if (++writePos >= static_cast<int>(buf.size()))
            writePos = 0;
    }

    float read(float delaySamples) const
    {
        const int sz = static_cast<int>(buf.size());
        if (sz <= 4) return 0.0f;
        const float d = clampF(delaySamples, 1.0f, static_cast<float>(sz - 3));
        float r = static_cast<float>(writePos) - d;
        while (r < 0.0f) r += static_cast<float>(sz);
        const int i1 = static_cast<int>(r) % sz;
        const int i0 = (i1 - 1 + sz) % sz;
        const int i2 = (i1 + 1) % sz;
        const int i3 = (i1 + 2) % sz;
        const float t = r - std::floor(r);
        const float y0 = buf[static_cast<size_t>(i0)];
        const float y1 = buf[static_cast<size_t>(i1)];
        const float y2 = buf[static_cast<size_t>(i2)];
        const float y3 = buf[static_cast<size_t>(i3)];
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    }
};

//  ---- Effect Kind & Parameter Definitions -------------------------------------------------------

enum class EffectKind
{
    // EQ & Dynamics
    channelEq, linearPhaseEq, matchEq, vintageEq, compressor, multipressor,
    deEsser2, enveloper, expander, noiseGate, adaptiveLimiter, masteringAssistant,
    // Reverb & Delay
    spaceDesigner, chromaVerb, quantecRoom, silverVerb, enVerb,
    delayDesigner, tapeDelay, truTapeDelay, springBox, echo,
    // Modulation
    chorus, ensemble, flanger, phaser, microphaser,
    ringshifter, rotorCabinet, scannerVibrato, tremolo, spreader,
    // Distortion & Filters
    chromaGlow, bitcrusher, clipDistortion, overdrive, phaseDistortion,
    vintageDrive, autoFilter, evoc20, spectralGate,
    // Multi-Effects
    beatBreaker, phatFx, stepFx, remixFx,
    // Amps, Pedals & Pitch
    ampDesigner, bassAmpDesigner, pedalboard, pitchCorrection, pitchShifter, vocalTransformer,
    // Imaging, Metering & Utilities
    directionMixer, stereoSpread, binauralPost, loudnessMeter, multiMeter, tuner, gain, ioUtil
};

struct ParamDef
{
    const char* name;
    float minVal;
    float maxVal;
    float defVal;
    const char* unit;
};

struct EffectSpec
{
    EffectKind kind;
    CoreEffectInfo info;
    std::array<ParamDef, kMaxParams> params;
    int numParams;
};

const std::vector<EffectSpec>& getEffectSpecs()
{
    static const std::vector<EffectSpec> specs = {
        // ==================== EQ & DYNAMICS (12) ====================
        { EffectKind::channelEq,
          { "core_channel_eq", "Channel EQ", "EQ & Dynamics", "8-band musical channel equalizer with HPF, tilt, and output trim.", 0x464B0101 },
          {{ { "HPF", 20.0f, 400.0f, 30.0f, "Hz" }, { "Low", -15.0f, 15.0f, 0.0f, "dB" },
             { "Low Mid", -15.0f, 15.0f, 0.0f, "dB" }, { "High Mid", -15.0f, 15.0f, 0.0f, "dB" },
             { "High", -15.0f, 15.0f, 0.0f, "dB" }, { "Gain", -12.0f, 12.0f, 0.0f, "dB" } }}, 6 },

        { EffectKind::linearPhaseEq,
          { "core_linear_phase_eq", "Linear Phase EQ", "EQ & Dynamics", "Clean mastering EQ with low-phase-shift balance shelves and air.", 0x464B0102 },
          {{ { "Sub", -12.0f, 12.0f, 0.0f, "dB" }, { "Low", -12.0f, 12.0f, 0.0f, "dB" },
             { "Mid", -12.0f, 12.0f, 0.0f, "dB" }, { "Presence", -12.0f, 12.0f, 0.0f, "dB" },
             { "Air", -12.0f, 12.0f, 0.0f, "dB" }, { "Trim", -12.0f, 12.0f, 0.0f, "dB" } }}, 6 },

        { EffectKind::matchEq,
          { "core_match_eq", "Match EQ", "EQ & Dynamics", "Spectral tonal matching curve with smoothing and fade amount.", 0x464B0103 },
          {{ { "Apply", 0.0f, 100.0f, 65.0f, "%" }, { "Smooth", 0.0f, 100.0f, 35.0f, "%" },
             { "Low Focus", -12.0f, 12.0f, 0.0f, "dB" }, { "Mid Focus", -12.0f, 12.0f, 0.0f, "dB" },
             { "High Focus", -12.0f, 12.0f, 0.0f, "dB" }, { "Output", -12.0f, 12.0f, 0.0f, "dB" } }}, 6 },

        { EffectKind::vintageEq,
          { "core_vintage_eq", "Vintage EQ Collection", "EQ & Dynamics", "Analog console, graphic, and tube passive EQ voicing with drive.", 0x464B0104 },
          {{ { "Model", 0.0f, 2.0f, 0.0f, "" }, { "Low", -12.0f, 12.0f, 1.5f, "dB" },
             { "Mid", -12.0f, 12.0f, 0.0f, "dB" }, { "High", -12.0f, 12.0f, 1.5f, "dB" },
             { "Drive", 0.0f, 100.0f, 18.0f, "%" }, { "Output", -12.0f, 12.0f, 0.0f, "dB" } }}, 6 },

        { EffectKind::compressor,
          { "core_compressor", "Compressor", "EQ & Dynamics", "Studio dynamics compressor with soft knee, makeup, and dry mix.", 0x464B0105 },
          {{ { "Threshold", -48.0f, 0.0f, -18.0f, "dB" }, { "Ratio", 1.0f, 20.0f, 4.0f, ":1" },
             { "Attack", 0.5f, 100.0f, 12.0f, "ms" }, { "Release", 10.0f, 800.0f, 140.0f, "ms" },
             { "Makeup", 0.0f, 24.0f, 3.0f, "dB" }, { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 6 },

        { EffectKind::multipressor,
          { "core_multipressor", "Multipressor", "EQ & Dynamics", "3-band multiband compressor with crossover tuning and glue.", 0x464B0106 },
          {{ { "Low Xover", 80.0f, 450.0f, 180.0f, "Hz" }, { "High Xover", 1200.0f, 8000.0f, 3200.0f, "Hz" },
             { "Low Comp", 0.0f, 100.0f, 35.0f, "%" }, { "Mid Comp", 0.0f, 100.0f, 35.0f, "%" },
             { "High Comp", 0.0f, 100.0f, 35.0f, "%" }, { "Output", -12.0f, 12.0f, 0.0f, "dB" } }}, 6 },

        { EffectKind::deEsser2,
          { "core_deesser2", "DeEsser 2", "EQ & Dynamics", "Targeted high-frequency sibilance reducer for vocals and overheads.", 0x464B0107 },
          {{ { "Freq", 3000.0f, 11000.0f, 6500.0f, "Hz" }, { "Threshold", -40.0f, 0.0f, -18.0f, "dB" },
             { "Max Red", 0.0f, 24.0f, 8.0f, "dB" }, { "Q", 0.6f, 6.0f, 2.0f, "" },
             { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 5 },

        { EffectKind::enveloper,
          { "core_enveloper", "Enveloper", "EQ & Dynamics", "Transient shaper controlling attack punch and sustain body.", 0x464B0108 },
          {{ { "Attack", -100.0f, 100.0f, 25.0f, "%" }, { "Sustain", -100.0f, 100.0f, 0.0f, "%" },
             { "Att Time", 2.0f, 50.0f, 10.0f, "ms" }, { "Rel Time", 30.0f, 400.0f, 140.0f, "ms" },
             { "Output", -12.0f, 12.0f, 0.0f, "dB" } }}, 5 },

        { EffectKind::expander,
          { "core_expander", "Expander", "EQ & Dynamics", "Downward expander for increasing dynamic punch and contrast.", 0x464B0109 },
          {{ { "Threshold", -50.0f, 0.0f, -24.0f, "dB" }, { "Ratio", 1.0f, 8.0f, 2.2f, ":1" },
             { "Attack", 0.5f, 80.0f, 8.0f, "ms" }, { "Release", 20.0f, 600.0f, 160.0f, "ms" },
             { "Gain", -12.0f, 12.0f, 0.0f, "dB" } }}, 5 },

        { EffectKind::noiseGate,
          { "core_noise_gate", "Noise Gate", "EQ & Dynamics", "Clean noise gate with floor attenuation and smooth envelope.", 0x464B010A },
          {{ { "Threshold", -72.0f, 0.0f, -42.0f, "dB" }, { "Reduction", -72.0f, 0.0f, -48.0f, "dB" },
             { "Attack", 0.2f, 40.0f, 2.0f, "ms" }, { "Hold", 0.0f, 300.0f, 40.0f, "ms" },
             { "Release", 10.0f, 800.0f, 160.0f, "ms" } }}, 5 },

        { EffectKind::adaptiveLimiter,
          { "core_adaptive_limiter", "Adaptive Limiter", "EQ & Dynamics", "Transparent peak limiter with input gain and out ceiling.", 0x464B010B },
          {{ { "Gain", 0.0f, 24.0f, 3.0f, "dB" }, { "Out Ceil", -6.0f, 0.0f, -1.0f, "dB" },
             { "Release", 10.0f, 400.0f, 80.0f, "ms" }, { "Soft Clip", 0.0f, 100.0f, 20.0f, "%" } }}, 4 },

        { EffectKind::masteringAssistant,
          { "core_mastering_assistant", "Mastering Assistant", "EQ & Dynamics", "All-in-one tonal balance, glue compression, width, and loudness.", 0x464B010C },
          {{ { "Character", 0.0f, 100.0f, 45.0f, "%" }, { "EQ Tilt", -6.0f, 6.0f, 0.0f, "dB" },
             { "Glue", 0.0f, 100.0f, 35.0f, "%" }, { "Width", 50.0f, 160.0f, 112.0f, "%" },
             { "Loudness", 0.0f, 18.0f, 4.0f, "dB" }, { "Ceiling", -3.0f, -0.1f, -1.0f, "dB" } }}, 6 },

        // ==================== REVERB & DELAY (10) ====================
        { EffectKind::spaceDesigner,
          { "core_space_designer", "Space Designer", "Reverb & Delay", "Convolution-style acoustic and creative IR reverb engine.", 0x464B0201 },
          {{ { "IR Space", 0.0f, 4.0f, 1.0f, "" }, { "PreDelay", 0.0f, 150.0f, 18.0f, "ms" },
             { "Length", 0.2f, 6.0f, 1.8f, "s" }, { "Tone", 800.0f, 16000.0f, 7500.0f, "Hz" },
             { "Width", 0.0f, 100.0f, 85.0f, "%" }, { "Mix", 0.0f, 100.0f, 28.0f, "%" } }}, 6 },

        { EffectKind::chromaVerb,
          { "core_chromaverb", "ChromaVerb", "Reverb & Delay", "Lush algorithmic reverb with rich modulation and damping.", 0x464B0202 },
          {{ { "Decay", 0.3f, 8.0f, 2.4f, "s" }, { "PreDelay", 0.0f, 120.0f, 22.0f, "ms" },
             { "Damping", 800.0f, 16000.0f, 6500.0f, "Hz" }, { "Mod", 0.0f, 100.0f, 35.0f, "%" },
             { "Density", 0.0f, 100.0f, 75.0f, "%" }, { "Mix", 0.0f, 100.0f, 30.0f, "%" } }}, 6 },

        { EffectKind::quantecRoom,
          { "core_quantec_room", "Quantec Room Simulator", "Reverb & Delay", "Classic natural room acoustics simulator with clean early tail.", 0x464B0203 },
          {{ { "Room Size", 0.1f, 1.0f, 0.55f, "" }, { "Decay", 0.4f, 8.0f, 2.0f, "s" },
             { "PreDelay", 0.0f, 100.0f, 14.0f, "ms" }, { "HF Damp", 1000.0f, 14000.0f, 5800.0f, "Hz" },
             { "Mix", 0.0f, 100.0f, 26.0f, "%" } }}, 5 },

        { EffectKind::silverVerb,
          { "core_silververb", "SilverVerb", "Reverb & Delay", "Crisp CPU-light algorithmic reverb with stereo mod shimmer.", 0x464B0204 },
          {{ { "Reflect", 0.0f, 100.0f, 55.0f, "%" }, { "Size", 0.1f, 1.0f, 0.5f, "" },
             { "Density", 0.0f, 100.0f, 65.0f, "%" }, { "Low Cut", 20.0f, 600.0f, 120.0f, "Hz" },
             { "High Cut", 1500.0f, 16000.0f, 8500.0f, "Hz" }, { "Mix", 0.0f, 100.0f, 25.0f, "%" } }}, 6 },

        { EffectKind::enVerb,
          { "core_enverb", "EnVerb", "Reverb & Delay", "Envelope-shaped gated and reverse-style creative reverb.", 0x464B0205 },
          {{ { "Attack", 0.0f, 100.0f, 30.0f, "%" }, { "Decay", 0.2f, 5.0f, 1.3f, "s" },
             { "Hold", 0.0f, 100.0f, 45.0f, "%" }, { "Tone", 800.0f, 14000.0f, 6000.0f, "Hz" },
             { "Mix", 0.0f, 100.0f, 32.0f, "%" } }}, 5 },

        { EffectKind::delayDesigner,
          { "core_delay_designer", "Delay Designer", "Reverb & Delay", "Multi-tap rhythmic delay with stereo spread and feedback filter.", 0x464B0206 },
          {{ { "Time L", 20.0f, 1500.0f, 375.0f, "ms" }, { "Time R", 20.0f, 1500.0f, 500.0f, "ms" },
             { "Feedback", 0.0f, 90.0f, 42.0f, "%" }, { "Low Cut", 20.0f, 800.0f, 140.0f, "Hz" },
             { "High Cut", 800.0f, 16000.0f, 6200.0f, "Hz" }, { "Mix", 0.0f, 100.0f, 30.0f, "%" } }}, 6 },

        { EffectKind::tapeDelay,
          { "core_tape_delay", "Tape Delay", "Reverb & Delay", "Warm vintage tape echo with flutter, saturation, and feedback.", 0x464B0207 },
          {{ { "Time", 20.0f, 1500.0f, 360.0f, "ms" }, { "Feedback", 0.0f, 92.0f, 46.0f, "%" },
             { "Flutter", 0.0f, 100.0f, 28.0f, "%" }, { "Tone", 600.0f, 12000.0f, 3800.0f, "Hz" },
             { "Drive", 0.0f, 100.0f, 22.0f, "%" }, { "Mix", 0.0f, 100.0f, 32.0f, "%" } }}, 6 },

        { EffectKind::truTapeDelay,
          { "core_trutape_delay", "Tru-Tape Delay", "Reverb & Delay", "Deep analog tape loop with wow drift, hiss-warmth, and spread.", 0x464B0208 },
          {{ { "Time", 30.0f, 1600.0f, 420.0f, "ms" }, { "Feedback", 0.0f, 94.0f, 52.0f, "%" },
             { "Wow", 0.0f, 100.0f, 38.0f, "%" }, { "Saturation", 0.0f, 100.0f, 35.0f, "%" },
             { "Stereo", 0.0f, 100.0f, 45.0f, "%" }, { "Mix", 0.0f, 100.0f, 34.0f, "%" } }}, 6 },

        { EffectKind::springBox,
          { "core_spring_box", "Spring Box", "Reverb & Delay", "Classic spring tank reverb with metallic boing and warmth.", 0x464B0209 },
          {{ { "Decay", 0.3f, 4.0f, 1.5f, "s" }, { "Spring", 0.0f, 100.0f, 55.0f, "%" },
             { "Tone", 600.0f, 10000.0f, 3400.0f, "Hz" }, { "Drive", 0.0f, 100.0f, 15.0f, "%" },
             { "Mix", 0.0f, 100.0f, 28.0f, "%" } }}, 5 },

        { EffectKind::echo,
          { "core_echo", "Echo", "Reverb & Delay", "Clean stereo echo with repeat color and dry/wet balance.", 0x464B020A },
          {{ { "Time", 20.0f, 1500.0f, 250.0f, "ms" }, { "Repeat", 0.0f, 92.0f, 40.0f, "%" },
             { "Color", -100.0f, 100.0f, -15.0f, "%" }, { "Spread", 0.0f, 100.0f, 30.0f, "%" },
             { "Mix", 0.0f, 100.0f, 28.0f, "%" } }}, 5 },

        // ==================== MODULATION (10) ====================
        { EffectKind::chorus,
          { "core_chorus", "Chorus", "Modulation", "Lush stereo chorus thickening vocals, synths, and guitars.", 0x464B0301 },
          {{ { "Rate", 0.1f, 6.0f, 0.85f, "Hz" }, { "Intensity", 0.0f, 100.0f, 48.0f, "%" },
             { "Delay", 4.0f, 30.0f, 12.0f, "ms" }, { "Feedback", -70.0f, 70.0f, 10.0f, "%" },
             { "Mix", 0.0f, 100.0f, 42.0f, "%" } }}, 5 },

        { EffectKind::ensemble,
          { "core_ensemble", "Ensemble", "Modulation", "Multi-voice string-ensemble chorus with wide animated shimmer.", 0x464B0302 },
          {{ { "Rate", 0.1f, 5.0f, 0.65f, "Hz" }, { "Intensity", 0.0f, 100.0f, 60.0f, "%" },
             { "Spread", 0.0f, 100.0f, 80.0f, "%" }, { "Tone", 1200.0f, 16000.0f, 9500.0f, "Hz" },
             { "Mix", 0.0f, 100.0f, 48.0f, "%" } }}, 5 },

        { EffectKind::flanger,
          { "core_flanger", "Flanger", "Modulation", "Jet-sweep stereo flanger with bipolar regeneration feedback.", 0x464B0303 },
          {{ { "Rate", 0.05f, 4.0f, 0.32f, "Hz" }, { "Intensity", 0.0f, 100.0f, 62.0f, "%" },
             { "Feedback", -90.0f, 90.0f, 55.0f, "%" }, { "Delay", 0.5f, 10.0f, 2.5f, "ms" },
             { "Mix", 0.0f, 100.0f, 45.0f, "%" } }}, 5 },

        { EffectKind::phaser,
          { "core_phaser", "Phaser", "Modulation", "Classic multi-stage sweeping phaser with feedback resonance.", 0x464B0304 },
          {{ { "Rate", 0.05f, 5.0f, 0.45f, "Hz" }, { "Depth", 0.0f, 100.0f, 70.0f, "%" },
             { "Center", 150.0f, 4500.0f, 900.0f, "Hz" }, { "Feedback", -85.0f, 85.0f, 40.0f, "%" },
             { "Mix", 0.0f, 100.0f, 50.0f, "%" } }}, 5 },

        { EffectKind::microphaser,
          { "core_microphaser", "Microphaser", "Modulation", "Simple musical 2-knob analog phaser for instant swirl.", 0x464B0305 },
          {{ { "Rate", 0.05f, 6.0f, 0.6f, "Hz" }, { "Intensity", 0.0f, 100.0f, 65.0f, "%" },
             { "Feedback", 0.0f, 85.0f, 35.0f, "%" }, { "Mix", 0.0f, 100.0f, 50.0f, "%" } }}, 4 },

        { EffectKind::ringshifter,
          { "core_ringshifter", "Ringshifter", "Modulation", "Ring modulator and harmonic frequency shifter with LFO.", 0x464B0306 },
          {{ { "Freq", 20.0f, 2000.0f, 220.0f, "Hz" }, { "LFO Rate", 0.1f, 12.0f, 1.2f, "Hz" },
             { "LFO Amt", 0.0f, 100.0f, 20.0f, "%" }, { "Feedback", -80.0f, 80.0f, 0.0f, "%" },
             { "Mix", 0.0f, 100.0f, 45.0f, "%" } }}, 5 },

        { EffectKind::rotorCabinet,
          { "core_rotor_cabinet", "Rotor Cabinet", "Modulation", "Classic rotary speaker cabinet with slow/fast spin and drive.", 0x464B0307 },
          {{ { "Speed", 0.5f, 8.5f, 2.2f, "Hz" }, { "Depth", 0.0f, 100.0f, 70.0f, "%" },
             { "Drive", 0.0f, 100.0f, 20.0f, "%" }, { "Balance", -100.0f, 100.0f, 10.0f, "%" },
             { "Mix", 0.0f, 100.0f, 80.0f, "%" } }}, 5 },

        { EffectKind::scannerVibrato,
          { "core_scanner_vibrato", "Scanner Vibrato", "Modulation", "Warm vintage organ scanner vibrato and pitch chorus.", 0x464B0308 },
          {{ { "Rate", 1.0f, 9.0f, 5.5f, "Hz" }, { "Depth", 0.0f, 100.0f, 45.0f, "%" },
             { "Chorus", 0.0f, 100.0f, 40.0f, "%" }, { "Mix", 0.0f, 100.0f, 65.0f, "%" } }}, 4 },

        { EffectKind::tremolo,
          { "core_tremolo", "Tremolo", "Modulation", "Stereo auto-panning amplitude tremolo with wave smoothing.", 0x464B0309 },
          {{ { "Rate", 0.2f, 16.0f, 4.0f, "Hz" }, { "Depth", 0.0f, 100.0f, 65.0f, "%" },
             { "Phase", 0.0f, 180.0f, 180.0f, "deg" }, { "Smooth", 0.0f, 100.0f, 60.0f, "%" } }}, 4 },

        { EffectKind::spreader,
          { "core_spreader", "Spreader", "Modulation", "Modulated stereo enhancer creating effortless side width.", 0x464B030A },
          {{ { "Amount", 0.0f, 100.0f, 55.0f, "%" }, { "Rate", 0.1f, 3.0f, 0.35f, "Hz" },
             { "Delay", 4.0f, 28.0f, 14.0f, "ms" }, { "Low Mono", 40.0f, 400.0f, 140.0f, "Hz" } }}, 4 },

        // ==================== DISTORTION & FILTERS (9) ====================
        { EffectKind::chromaGlow,
          { "core_chromaglow", "ChromaGlow", "Distortion & Filters", "Modern analog saturation modeling tube, tape, and transformer glow.", 0x464B0401 },
          {{ { "Style", 0.0f, 4.0f, 0.0f, "" }, { "Drive", 0.0f, 100.0f, 42.0f, "%" },
             { "Color", -100.0f, 100.0f, 10.0f, "%" }, { "Low Cut", 20.0f, 500.0f, 40.0f, "Hz" },
             { "Mix", 0.0f, 100.0f, 80.0f, "%" }, { "Output", -12.0f, 12.0f, 0.0f, "dB" } }}, 6 },

        { EffectKind::bitcrusher,
          { "core_bitcrusher", "Bitcrusher", "Distortion & Filters", "Lo-fi bit-depth reducer and sample-rate decimator.", 0x464B0402 },
          {{ { "Bits", 2.0f, 16.0f, 8.0f, "bit" }, { "Downsample", 1.0f, 32.0f, 4.0f, "x" },
             { "Drive", 0.0f, 24.0f, 2.0f, "dB" }, { "Tone", 800.0f, 16000.0f, 9000.0f, "Hz" },
             { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 5 },

        { EffectKind::clipDistortion,
          { "core_clip_distortion", "Clip Distortion", "Distortion & Filters", "Aggressive asymmetric hard/soft clip distortion with tone filter.", 0x464B0403 },
          {{ { "Drive", 0.0f, 36.0f, 14.0f, "dB" }, { "Symmetry", -100.0f, 100.0f, 15.0f, "%" },
             { "Tone", 500.0f, 14000.0f, 4800.0f, "Hz" }, { "Mix", 0.0f, 100.0f, 85.0f, "%" },
             { "Output", -18.0f, 6.0f, -3.0f, "dB" } }}, 5 },

        { EffectKind::overdrive,
          { "core_overdrive", "Overdrive", "Distortion & Filters", "Smooth musical analog overdrive for drums, synths, and keys.", 0x464B0404 },
          {{ { "Drive", 0.0f, 24.0f, 9.0f, "dB" }, { "Tone", 600.0f, 14000.0f, 5200.0f, "Hz" },
             { "Output", -18.0f, 6.0f, -2.0f, "dB" }, { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 4 },

        { EffectKind::phaseDistortion,
          { "core_phase_distortion", "Phase Distortion", "Distortion & Filters", "Harmonic phase-modulation distortion with resonant filter.", 0x464B0405 },
          {{ { "Intensity", 0.0f, 100.0f, 45.0f, "%" }, { "Cutoff", 200.0f, 14000.0f, 3600.0f, "Hz" },
             { "Reso", 0.5f, 8.0f, 1.4f, "" }, { "Mix", 0.0f, 100.0f, 75.0f, "%" },
             { "Output", -12.0f, 12.0f, 0.0f, "dB" } }}, 5 },

        { EffectKind::vintageDrive,
          { "core_vintage_drive", "Vintage Drive", "Distortion & Filters", "Warm console-style harmonic grit with gentle compression.", 0x464B0406 },
          {{ { "Drive", 0.0f, 100.0f, 40.0f, "%" }, { "Warmth", 0.0f, 100.0f, 55.0f, "%" },
             { "Tone", 1000.0f, 14000.0f, 6200.0f, "Hz" }, { "Mix", 0.0f, 100.0f, 85.0f, "%" },
             { "Output", -12.0f, 12.0f, 0.0f, "dB" } }}, 5 },

        { EffectKind::autoFilter,
          { "core_autofilter", "AutoFilter", "Distortion & Filters", "Resonant envelope-following and LFO-modulated filter.", 0x464B0407 },
          {{ { "Cutoff", 80.0f, 14000.0f, 1400.0f, "Hz" }, { "Reso", 0.5f, 10.0f, 2.5f, "" },
             { "Env Amt", 0.0f, 100.0f, 55.0f, "%" }, { "LFO Rate", 0.1f, 10.0f, 1.5f, "Hz" },
             { "LFO Amt", 0.0f, 100.0f, 20.0f, "%" }, { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 6 },

        { EffectKind::evoc20,
          { "core_evoc20", "EVOC 20 Filterbank/TrackOscillator", "Distortion & Filters", "6-band vocoder filterbank with internal formant oscillator.", 0x464B0408 },
          {{ { "Pitch", 55.0f, 440.0f, 110.0f, "Hz" }, { "Formant", -100.0f, 100.0f, 0.0f, "%" },
             { "Reso", 0.8f, 10.0f, 3.5f, "" }, { "Synth Mix", 0.0f, 100.0f, 65.0f, "%" },
             { "Mix", 0.0f, 100.0f, 85.0f, "%" } }}, 5 },

        { EffectKind::spectralGate,
          { "core_spectral_gate", "Spectral Gate", "Distortion & Filters", "4-band frequency-selective noise gate for creative texture.", 0x464B0409 },
          {{ { "Threshold", -60.0f, 0.0f, -30.0f, "dB" }, { "Range", -60.0f, 0.0f, -36.0f, "dB" },
             { "Tilt", -100.0f, 100.0f, 0.0f, "%" }, { "Speed", 5.0f, 250.0f, 45.0f, "ms" },
             { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 5 },

        // ==================== MULTI-EFFECTS (4) ====================
        { EffectKind::beatBreaker,
          { "core_beat_breaker", "Beat Breaker", "Multi-Effects", "Real-time rhythmic slicing, repeat stutter, and reverse gate.", 0x464B0501 },
          {{ { "Slices", 1.0f, 8.0f, 4.0f, "" }, { "Pattern", 0.0f, 3.0f, 1.0f, "" },
             { "Stutter", 0.0f, 100.0f, 40.0f, "%" }, { "Gate", 0.0f, 100.0f, 0.0f, "%" },
             { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 5 },

        { EffectKind::phatFx,
          { "core_phat_fx", "Phat FX", "Multi-Effects", "Multi-stage coloring, bass enhancer, filter, and drive.", 0x464B0502 },
          {{ { "Bass Enh", 0.0f, 100.0f, 45.0f, "%" }, { "Drive", 0.0f, 100.0f, 38.0f, "%" },
             { "Filter", 200.0f, 16000.0f, 8500.0f, "Hz" }, { "Comp", 0.0f, 100.0f, 40.0f, "%" },
             { "Mix", 0.0f, 100.0f, 85.0f, "%" }, { "Output", -12.0f, 12.0f, 0.0f, "dB" } }}, 6 },

        { EffectKind::stepFx,
          { "core_step_fx", "Step FX", "Multi-Effects", "8-step rhythmic filter, stereo pan, and gate multi-effect.", 0x464B0503 },
          {{ { "Rate", 0.5f, 16.0f, 4.0f, "Hz" }, { "Filter Amt", 0.0f, 100.0f, 65.0f, "%" },
             { "Gate Amt", 0.0f, 100.0f, 40.0f, "%" }, { "Pan Amt", 0.0f, 100.0f, 50.0f, "%" },
             { "Reso", 0.6f, 8.0f, 2.2f, "" }, { "Mix", 0.0f, 100.0f, 90.0f, "%" } }}, 6 },

        { EffectKind::remixFx,
          { "core_remix_fx", "Remix FX", "Multi-Effects", "DJ-style transition engine with filter sweep, repeat, and tape stop.", 0x464B0504 },
          {{ { "Filter XY", -100.0f, 100.0f, 0.0f, "%" }, { "Repeat", 0.0f, 100.0f, 0.0f, "%" },
             { "Tape Stop", 0.0f, 100.0f, 0.0f, "%" }, { "Bitcrush", 0.0f, 100.0f, 0.0f, "%" },
             { "Wash", 0.0f, 100.0f, 0.0f, "%" }, { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 6 },

        // ==================== AMPS, PEDALS & PITCH (6) ====================
        { EffectKind::ampDesigner,
          { "core_amp_designer", "Amp Designer", "Amps, Pedals & Pitch", "Guitar amplifier head, 3-band tone stack, cab sim, and room.", 0x464B0601 },
          {{ { "Gain", 0.0f, 100.0f, 50.0f, "%" }, { "Bass", -12.0f, 12.0f, 1.0f, "dB" },
             { "Mid", -12.0f, 12.0f, 0.0f, "dB" }, { "Treble", -12.0f, 12.0f, 1.5f, "dB" },
             { "Cab Tone", 1500.0f, 9000.0f, 4500.0f, "Hz" }, { "Master", -18.0f, 6.0f, -2.0f, "dB" } }}, 6 },

        { EffectKind::bassAmpDesigner,
          { "core_bass_amp_designer", "Bass Amp Designer", "Amps, Pedals & Pitch", "Punchy bass rig with tube drive, DI blend, and cabinet voicing.", 0x464B0602 },
          {{ { "Drive", 0.0f, 100.0f, 35.0f, "%" }, { "Low", -12.0f, 12.0f, 2.0f, "dB" },
             { "Mid", -12.0f, 12.0f, -1.0f, "dB" }, { "High", -12.0f, 12.0f, 1.0f, "dB" },
             { "DI Blend", 0.0f, 100.0f, 40.0f, "%" }, { "Output", -12.0f, 12.0f, 0.0f, "dB" } }}, 6 },

        { EffectKind::pedalboard,
          { "core_pedalboard", "Pedalboard", "Amps, Pedals & Pitch", "3-pedal chain combining Drive, Chorus, and Echo.", 0x464B0603 },
          {{ { "Drive", 0.0f, 100.0f, 40.0f, "%" }, { "Tone", 800.0f, 10000.0f, 4200.0f, "Hz" },
             { "Chorus", 0.0f, 100.0f, 25.0f, "%" }, { "Echo Time", 60.0f, 900.0f, 320.0f, "ms" },
             { "Echo Mix", 0.0f, 100.0f, 22.0f, "%" }, { "Output", -12.0f, 12.0f, 0.0f, "dB" } }}, 6 },

        { EffectKind::pitchCorrection,
          { "core_pitch_correction", "Pitch Correction", "Amps, Pedals & Pitch", "Smooth real-time pitch correction toward chromatic notes.", 0x464B0604 },
          {{ { "Response", 5.0f, 200.0f, 45.0f, "ms" }, { "Amount", 0.0f, 100.0f, 75.0f, "%" },
             { "Detune", -50.0f, 50.0f, 0.0f, "ct" }, { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 4 },

        { EffectKind::pitchShifter,
          { "core_pitch_shifter", "Pitch Shifter", "Amps, Pedals & Pitch", "Dual-grain stereo pitch shifter in semitones and cents.", 0x464B0605 },
          {{ { "Semitones", -12.0f, 12.0f, 0.0f, "st" }, { "Cents", -50.0f, 50.0f, 0.0f, "ct" },
             { "Timing", 20.0f, 120.0f, 55.0f, "ms" }, { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 4 },

        { EffectKind::vocalTransformer,
          { "core_vocal_transformer", "Vocal Transformer", "Amps, Pedals & Pitch", "Creative vocal pitch and formant shifting processor.", 0x464B0606 },
          {{ { "Pitch", -12.0f, 12.0f, 0.0f, "st" }, { "Formant", -12.0f, 12.0f, 0.0f, "st" },
             { "Robotize", 0.0f, 100.0f, 0.0f, "%" }, { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 4 },

        // ==================== IMAGING, METERING & UTILITIES (8) ====================
        { EffectKind::directionMixer,
          { "core_direction_mixer", "Direction Mixer", "Imaging, Metering & Utilities", "Mid/Side stereo direction and spread matrix.", 0x464B0701 },
          {{ { "Spread", 0.0f, 200.0f, 100.0f, "%" }, { "Direction", -90.0f, 90.0f, 0.0f, "deg" },
             { "M/S Mode", 0.0f, 1.0f, 0.0f, "" }, { "Output", -12.0f, 12.0f, 0.0f, "dB" } }}, 4 },

        { EffectKind::stereoSpread,
          { "core_stereo_spread", "Stereo Spread", "Imaging, Metering & Utilities", "Frequency-split stereo widening with mono bass lock.", 0x464B0702 },
          {{ { "Low Freq", 60.0f, 600.0f, 200.0f, "Hz" }, { "Low Int", 0.0f, 100.0f, 10.0f, "%" },
             { "High Int", 0.0f, 100.0f, 60.0f, "%" }, { "Order", 1.0f, 4.0f, 2.0f, "" } }}, 4 },

        { EffectKind::binauralPost,
          { "core_binaural_post", "Binaural Post-Processing", "Imaging, Metering & Utilities", "Spatial headphone azimuth/distance cue processor.", 0x464B0703 },
          {{ { "Azimuth", -90.0f, 90.0f, 0.0f, "deg" }, { "Distance", 0.0f, 100.0f, 25.0f, "%" },
             { "Room", 0.0f, 100.0f, 20.0f, "%" }, { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 4 },

        { EffectKind::loudnessMeter,
          { "core_loudness_meter", "Loudness Meter", "Imaging, Metering & Utilities", "Real-time momentary LUFS, RMS, and true-peak monitor.", 0x464B0704 },
          {{ { "Target", -24.0f, -6.0f, -14.0f, "LUFS" }, { "Trim", -12.0f, 12.0f, 0.0f, "dB" } }}, 2 },

        { EffectKind::multiMeter,
          { "core_multimeter", "MultiMeter", "Imaging, Metering & Utilities", "Stereo peak/RMS, phase correlation, and 4-band analyzer.", 0x464B0705 },
          {{ { "Peak Hold", 0.0f, 1.0f, 1.0f, "" }, { "Trim", -12.0f, 12.0f, 0.0f, "dB" } }}, 2 },

        { EffectKind::tuner,
          { "core_tuner", "Tuner", "Imaging, Metering & Utilities", "Chromatic pitch detector with reference calibration and mute.", 0x464B0706 },
          {{ { "Ref A4", 430.0f, 450.0f, 440.0f, "Hz" }, { "Mute Out", 0.0f, 1.0f, 0.0f, "" } }}, 2 },

        { EffectKind::gain,
          { "core_gain", "Gain", "Imaging, Metering & Utilities", "Clean utility gain, stereo balance, phase invert, and mono sum.", 0x464B0707 },
          {{ { "Gain", -36.0f, 24.0f, 0.0f, "dB" }, { "Balance", -100.0f, 100.0f, 0.0f, "%" },
             { "Phase Inv", 0.0f, 1.0f, 0.0f, "" }, { "Mono", 0.0f, 1.0f, 0.0f, "" } }}, 4 },

        { EffectKind::ioUtil,
          { "core_io", "I/O", "Imaging, Metering & Utilities", "Utility send/return trim, swap L/R, and dry/wet insert control.", 0x464B0708 },
          {{ { "In Gain", -24.0f, 24.0f, 0.0f, "dB" }, { "Out Gain", -24.0f, 24.0f, 0.0f, "dB" },
             { "Swap L/R", 0.0f, 1.0f, 0.0f, "" }, { "Mix", 0.0f, 100.0f, 100.0f, "%" } }}, 4 },
    };
    return specs;
}

const EffectSpec* findSpec(const juce::String& nameOrId)
{
    for (const auto& s : getEffectSpecs())
    {
        if (nameOrId.equalsIgnoreCase(s.info.id) || nameOrId.equalsIgnoreCase(s.info.name))
            return &s;
    }
    return nullptr;
}

//  ---- CoreEffectProcessor -----------------------------------------------------------------------

class CoreEffectProcessor final : public juce::AudioPluginInstance
{
public:
    explicit CoreEffectProcessor(const EffectSpec& specToUse)
        : juce::AudioPluginInstance(BusesProperties()
                                        .withInput("Input", juce::AudioChannelSet::stereo(), true)
                                        .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          spec(specToUse)
    {
        for (int i = 0; i < spec.numParams; ++i)
        {
            const auto& pd = spec.params[static_cast<size_t>(i)];
            const juce::ParameterID pid("p" + juce::String(i), 1);
            auto* param = new juce::AudioParameterFloat(
                pid,
                pd.name,
                juce::NormalisableRange<float>(pd.minVal, pd.maxVal),
                pd.defVal);
            juce::AudioProcessor::addParameter(param);
            params[static_cast<size_t>(i)] = param;
        }
    }

    const EffectSpec& getSpec() const { return spec; }
    int getNumEffectParams() const { return spec.numParams; }
    float getParamValue(int idx) const
    {
        return (idx >= 0 && idx < spec.numParams && params[static_cast<size_t>(idx)] != nullptr)
            ? params[static_cast<size_t>(idx)]->get()
            : 0.0f;
    }

    // Metering accessors for custom editor UI
    float getMeterPeakL() const { return meterPeakL.load(); }
    float getMeterPeakR() const { return meterPeakR.load(); }
    float getMeterRmsL() const { return meterRmsL.load(); }
    float getMeterRmsR() const { return meterRmsR.load(); }
    float getMeterLufs() const { return meterLufs.load(); }
    float getMeterCorr() const { return meterCorr.load(); }
    float getGainReductionDb() const { return gainReductionDb.load(); }
    float getDetectedFreq() const { return detectedFreq.load(); }
    float getBandLevel(int idx) const
    {
        return (idx >= 0 && idx < 4) ? bandLevels[static_cast<size_t>(idx)].load() : 0.0f;
    }

    // ---- AudioPluginInstance / AudioProcessor ----
    void fillInPluginDescription(juce::PluginDescription& desc) const override
    {
        desc = makeCoreEffectDescription(spec.info);
    }

    const juce::String getName() const override { return spec.info.name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override
    {
        if (std::strcmp(spec.info.category, "Reverb & Delay") == 0)
            return 4.0;
        return 0.0;
    }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override
    {
        const auto mainIn = layouts.getMainInputChannelSet();
        const auto mainOut = layouts.getMainOutputChannelSet();
        if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
            return false;
        return mainIn == mainOut;
    }

    void prepareToPlay(double newSampleRate, int) override
    {
        sr = newSampleRate > 8000.0 ? newSampleRate : 44100.0;
        const int maxDelaySamples = static_cast<int>(sr * 2.2) + 32;
        delayL.allocate(maxDelaySamples);
        delayR.allocate(maxDelaySamples);
        modDelayL.allocate(static_cast<int>(sr * 0.08) + 32);
        modDelayR.allocate(static_cast<int>(sr * 0.08) + 32);
        grainBufL.allocate(static_cast<int>(sr * 0.25) + 32);
        grainBufR.allocate(static_cast<int>(sr * 0.25) + 32);
        sliceBufL.allocate(static_cast<int>(sr * 1.5) + 32);
        sliceBufR.allocate(static_cast<int>(sr * 1.5) + 32);

        const std::array<int, 4> combBase { 1116, 1188, 1277, 1356 };
        for (size_t i = 0; i < 4; ++i)
        {
            const float scale = static_cast<float>(sr / 44100.0);
            combL[i].allocate(static_cast<int>(combBase[i] * scale) + 32);
            combR[i].allocate(static_cast<int>((combBase[i] + 23) * scale) + 32);
            combFilterStateL[i] = 0.0f;
            combFilterStateR[i] = 0.0f;
        }
        const float scale = static_cast<float>(sr / 44100.0);
        apL[0].allocate(static_cast<int>(556 * scale) + 16);
        apL[1].allocate(static_cast<int>(441 * scale) + 16);
        apR[0].allocate(static_cast<int>(579 * scale) + 16);
        apR[1].allocate(static_cast<int>(464 * scale) + 16);

        for (auto& b : filtersL) b.reset();
        for (auto& b : filtersR) b.reset();
        env = 0.0f;
        envBands = { 0.0f, 0.0f, 0.0f, 0.0f };
        holdCounter = 0;
        lfoPhase = 0.0f;
        ringPhase = 0.0f;
        grainPhase = 0.0f;
        crushCounter = 0;
        crushHoldL = 0.0f;
        crushHoldR = 0.0f;
        slicePhase = 0;
        tapeStopRate = 1.0f;
        lastZeroCrossSample = 0;
        sampleCounter = 0;
        prevTunerSample = 0.0f;
        smoothedFreq = 0.0f;
    }

    void releaseResources() override {}

    using juce::AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const int numCh = buffer.getNumChannels();
        const int numSamples = buffer.getNumSamples();
        if (numCh <= 0 || numSamples <= 0)
            return;

        float* outL = buffer.getWritePointer(0);
        float* outR = numCh > 1 ? buffer.getWritePointer(1) : outL;

        // Cache parameter values once per block
        std::array<float, kMaxParams> p {};
        for (int i = 0; i < spec.numParams; ++i)
            p[static_cast<size_t>(i)] = params[static_cast<size_t>(i)]->get();

        switch (spec.kind)
        {
            case EffectKind::channelEq:
            case EffectKind::linearPhaseEq:
            case EffectKind::matchEq:
            case EffectKind::vintageEq:
                processEq(outL, outR, numSamples, p);
                break;

            case EffectKind::compressor:
            case EffectKind::expander:
            case EffectKind::noiseGate:
            case EffectKind::adaptiveLimiter:
            case EffectKind::enveloper:
                processDynamics(outL, outR, numSamples, p);
                break;

            case EffectKind::multipressor:
                processMultipressor(outL, outR, numSamples, p);
                break;

            case EffectKind::deEsser2:
                processDeEsser(outL, outR, numSamples, p);
                break;

            case EffectKind::masteringAssistant:
                processMastering(outL, outR, numSamples, p);
                break;

            case EffectKind::spaceDesigner:
            case EffectKind::chromaVerb:
            case EffectKind::quantecRoom:
            case EffectKind::silverVerb:
            case EffectKind::enVerb:
            case EffectKind::springBox:
                processReverb(outL, outR, numSamples, p);
                break;

            case EffectKind::delayDesigner:
            case EffectKind::tapeDelay:
            case EffectKind::truTapeDelay:
            case EffectKind::echo:
                processDelay(outL, outR, numSamples, p);
                break;

            case EffectKind::chorus:
            case EffectKind::ensemble:
            case EffectKind::flanger:
            case EffectKind::scannerVibrato:
            case EffectKind::spreader:
                processModDelay(outL, outR, numSamples, p);
                break;

            case EffectKind::phaser:
            case EffectKind::microphaser:
                processPhaser(outL, outR, numSamples, p);
                break;

            case EffectKind::ringshifter:
                processRingShifter(outL, outR, numSamples, p);
                break;

            case EffectKind::rotorCabinet:
                processRotor(outL, outR, numSamples, p);
                break;

            case EffectKind::tremolo:
                processTremolo(outL, outR, numSamples, p);
                break;

            case EffectKind::chromaGlow:
            case EffectKind::clipDistortion:
            case EffectKind::overdrive:
            case EffectKind::phaseDistortion:
            case EffectKind::vintageDrive:
                processDistortion(outL, outR, numSamples, p);
                break;

            case EffectKind::bitcrusher:
                processBitcrusher(outL, outR, numSamples, p);
                break;

            case EffectKind::autoFilter:
                processAutoFilter(outL, outR, numSamples, p);
                break;

            case EffectKind::evoc20:
                processEvoc(outL, outR, numSamples, p);
                break;

            case EffectKind::spectralGate:
                processSpectralGate(outL, outR, numSamples, p);
                break;

            case EffectKind::beatBreaker:
                processBeatBreaker(outL, outR, numSamples, p);
                break;

            case EffectKind::phatFx:
                processPhatFx(outL, outR, numSamples, p);
                break;

            case EffectKind::stepFx:
                processStepFx(outL, outR, numSamples, p);
                break;

            case EffectKind::remixFx:
                processRemixFx(outL, outR, numSamples, p);
                break;

            case EffectKind::ampDesigner:
            case EffectKind::bassAmpDesigner:
                processAmp(outL, outR, numSamples, p);
                break;

            case EffectKind::pedalboard:
                processPedalboard(outL, outR, numSamples, p);
                break;

            case EffectKind::pitchCorrection:
            case EffectKind::pitchShifter:
            case EffectKind::vocalTransformer:
                processPitch(outL, outR, numSamples, p);
                break;

            case EffectKind::directionMixer:
                processDirectionMixer(outL, outR, numSamples, p);
                break;

            case EffectKind::stereoSpread:
                processStereoSpread(outL, outR, numSamples, p);
                break;

            case EffectKind::binauralPost:
                processBinaural(outL, outR, numSamples, p);
                break;

            case EffectKind::loudnessMeter:
            case EffectKind::multiMeter:
            case EffectKind::tuner:
                processMeterOnly(outL, outR, numSamples, p);
                break;

            case EffectKind::gain:
                processGain(outL, outR, numSamples, p);
                break;

            case EffectKind::ioUtil:
                processIo(outL, outR, numSamples, p);
                break;
        }

        // Always update peak/RMS telemetry cleanly for editor meters
        updateTelemetry(outL, outR, numSamples);
    }

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

    void getStateInformation(juce::MemoryBlock& destData) override
    {
        juce::XmlElement xml("COREFX");
        xml.setAttribute("id", spec.info.id);
        for (int i = 0; i < spec.numParams; ++i)
            xml.setAttribute("p" + juce::String(i), static_cast<double>(params[static_cast<size_t>(i)]->get()));
        copyXmlToBinary(xml, destData);
    }

    void setStateInformation(const void* data, int sizeInBytes) override
    {
        std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
        if (xml == nullptr || !xml->hasTagName("COREFX"))
            return;
        for (int i = 0; i < spec.numParams; ++i)
        {
            const juce::String key = "p" + juce::String(i);
            if (xml->hasAttribute(key))
            {
                const float val = static_cast<float>(xml->getDoubleAttribute(key, params[static_cast<size_t>(i)]->get()));
                params[static_cast<size_t>(i)]->setValueNotifyingHost(
                    params[static_cast<size_t>(i)]->convertTo0to1(val));
            }
        }
    }

private:
    void updateTelemetry(const float* L, const float* R, int n)
    {
        float pkL = 0.0f, pkR = 0.0f, sumL = 0.0f, sumR = 0.0f, sumLR = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float a = std::isfinite(L[i]) ? L[i] : 0.0f;
            const float b = std::isfinite(R[i]) ? R[i] : 0.0f;
            pkL = std::max(pkL, std::abs(a));
            pkR = std::max(pkR, std::abs(b));
            sumL += a * a;
            sumR += b * b;
            sumLR += a * b;
        }
        const float rmsL = std::sqrt(sumL / static_cast<float>(n));
        const float rmsR = std::sqrt(sumR / static_cast<float>(n));
        const float denom = std::sqrt(sumL * sumR);
        const float corr = denom > 1.0e-8f ? clampF(sumLR / denom, -1.0f, 1.0f) : 0.0f;
        const float ms = (sumL + sumR) * 0.5f / static_cast<float>(n);
        const float lufs = -0.691f + 10.0f * std::log10(std::max(ms, 1.0e-10f));

        meterPeakL.store(pkL);
        meterPeakR.store(pkR);
        meterRmsL.store(rmsL);
        meterRmsR.store(rmsR);
        meterCorr.store(corr);
        meterLufs.store(lufs);
    }

    // ---- 1. EQ ----
    void processEq(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        if (spec.kind == EffectKind::channelEq)
        {
            filtersL[0].setCoeffs(BiquadType::highPass, sr, p[0], 0.707f);
            filtersR[0].setCoeffs(BiquadType::highPass, sr, p[0], 0.707f);
            filtersL[1].setCoeffs(BiquadType::lowShelf, sr, 120.0f, 0.707f, p[1]);
            filtersR[1].setCoeffs(BiquadType::lowShelf, sr, 120.0f, 0.707f, p[1]);
            filtersL[2].setCoeffs(BiquadType::peak, sr, 420.0f, 1.0f, p[2]);
            filtersR[2].setCoeffs(BiquadType::peak, sr, 420.0f, 1.0f, p[2]);
            filtersL[3].setCoeffs(BiquadType::peak, sr, 2400.0f, 1.0f, p[3]);
            filtersR[3].setCoeffs(BiquadType::peak, sr, 2400.0f, 1.0f, p[3]);
            filtersL[4].setCoeffs(BiquadType::highShelf, sr, 8500.0f, 0.707f, p[4]);
            filtersR[4].setCoeffs(BiquadType::highShelf, sr, 8500.0f, 0.707f, p[4]);
            const float gain = dbToLin(p[5]);
            for (int i = 0; i < n; ++i)
            {
                float a = L[i], b = R[i];
                for (size_t k = 0; k < 5; ++k) { a = filtersL[k].process(a); b = filtersR[k].process(b); }
                L[i] = a * gain; R[i] = b * gain;
            }
        }
        else if (spec.kind == EffectKind::linearPhaseEq)
        {
            filtersL[0].setCoeffs(BiquadType::lowShelf, sr, 75.0f, 0.707f, p[0]);
            filtersR[0].setCoeffs(BiquadType::lowShelf, sr, 75.0f, 0.707f, p[0]);
            filtersL[1].setCoeffs(BiquadType::peak, sr, 200.0f, 0.8f, p[1]);
            filtersR[1].setCoeffs(BiquadType::peak, sr, 200.0f, 0.8f, p[1]);
            filtersL[2].setCoeffs(BiquadType::peak, sr, 950.0f, 0.8f, p[2]);
            filtersR[2].setCoeffs(BiquadType::peak, sr, 950.0f, 0.8f, p[2]);
            filtersL[3].setCoeffs(BiquadType::peak, sr, 3800.0f, 0.8f, p[3]);
            filtersR[3].setCoeffs(BiquadType::peak, sr, 3800.0f, 0.8f, p[3]);
            filtersL[4].setCoeffs(BiquadType::highShelf, sr, 12000.0f, 0.707f, p[4]);
            filtersR[4].setCoeffs(BiquadType::highShelf, sr, 12000.0f, 0.707f, p[4]);
            const float gain = dbToLin(p[5]);
            for (int i = 0; i < n; ++i)
            {
                float a = L[i], b = R[i];
                for (size_t k = 0; k < 5; ++k) { a = filtersL[k].process(a); b = filtersR[k].process(b); }
                L[i] = a * gain; R[i] = b * gain;
            }
        }
        else if (spec.kind == EffectKind::matchEq)
        {
            const float amt = p[0] * 0.01f;
            const float q = 0.5f + (1.0f - p[1] * 0.01f) * 2.0f;
            filtersL[0].setCoeffs(BiquadType::lowShelf, sr, 140.0f, 0.707f, p[2] * amt);
            filtersR[0].setCoeffs(BiquadType::lowShelf, sr, 140.0f, 0.707f, p[2] * amt);
            filtersL[1].setCoeffs(BiquadType::peak, sr, 1100.0f, q, p[3] * amt);
            filtersR[1].setCoeffs(BiquadType::peak, sr, 1100.0f, q, p[3] * amt);
            filtersL[2].setCoeffs(BiquadType::highShelf, sr, 6500.0f, 0.707f, p[4] * amt);
            filtersR[2].setCoeffs(BiquadType::highShelf, sr, 6500.0f, 0.707f, p[4] * amt);
            const float gain = dbToLin(p[5]);
            for (int i = 0; i < n; ++i)
            {
                float a = L[i], b = R[i];
                for (size_t k = 0; k < 3; ++k) { a = filtersL[k].process(a); b = filtersR[k].process(b); }
                L[i] = a * gain; R[i] = b * gain;
            }
        }
        else // vintageEq
        {
            const int model = static_cast<int>(std::round(p[0]));
            const float lowF = model == 0 ? 100.0f : (model == 1 ? 80.0f : 60.0f);
            const float midF = model == 0 ? 1200.0f : (model == 1 ? 750.0f : 1500.0f);
            const float hiF = model == 0 ? 8000.0f : (model == 1 ? 10000.0f : 12000.0f);
            filtersL[0].setCoeffs(BiquadType::lowShelf, sr, lowF, 0.7f, p[1]);
            filtersR[0].setCoeffs(BiquadType::lowShelf, sr, lowF, 0.7f, p[1]);
            filtersL[1].setCoeffs(BiquadType::peak, sr, midF, 0.9f, p[2]);
            filtersR[1].setCoeffs(BiquadType::peak, sr, midF, 0.9f, p[2]);
            filtersL[2].setCoeffs(BiquadType::highShelf, sr, hiF, 0.7f, p[3]);
            filtersR[2].setCoeffs(BiquadType::highShelf, sr, hiF, 0.7f, p[3]);
            const float drive = 1.0f + p[4] * 0.025f;
            const float invDrive = 1.0f / std::max(0.5f, std::tanh(drive));
            const float gain = dbToLin(p[5]);
            for (int i = 0; i < n; ++i)
            {
                float a = L[i], b = R[i];
                for (size_t k = 0; k < 3; ++k) { a = filtersL[k].process(a); b = filtersR[k].process(b); }
                if (p[4] > 0.5f) { a = softClip(a * drive) * invDrive; b = softClip(b * drive) * invDrive; }
                L[i] = a * gain; R[i] = b * gain;
            }
        }
    }

    // ---- 2. Dynamics ----
    void processDynamics(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        float maxGr = 0.0f;
        if (spec.kind == EffectKind::compressor)
        {
            const float thresh = p[0];
            const float ratio = std::max(1.0f, p[1]);
            const float att = std::exp(-1.0f / static_cast<float>(sr * p[2] * 0.001));
            const float rel = std::exp(-1.0f / static_cast<float>(sr * p[3] * 0.001));
            const float makeup = dbToLin(p[4]);
            const float mix = p[5] * 0.01f;
            for (int i = 0; i < n; ++i)
            {
                const float det = std::max(std::abs(L[i]), std::abs(R[i]));
                env = det > env ? (att * env + (1.0f - att) * det) : (rel * env + (1.0f - rel) * det);
                const float envDb = linToDb(env);
                const float grDb = envDb > thresh ? (envDb - thresh) * (1.0f - 1.0f / ratio) : 0.0f;
                const float g = dbToLin(-grDb) * makeup;
                maxGr = std::max(maxGr, grDb);
                L[i] = L[i] * (1.0f - mix) + (L[i] * g) * mix;
                R[i] = R[i] * (1.0f - mix) + (R[i] * g) * mix;
            }
        }
        else if (spec.kind == EffectKind::expander)
        {
            const float thresh = p[0];
            const float ratio = std::max(1.0f, p[1]);
            const float att = std::exp(-1.0f / static_cast<float>(sr * p[2] * 0.001));
            const float rel = std::exp(-1.0f / static_cast<float>(sr * p[3] * 0.001));
            const float gain = dbToLin(p[4]);
            for (int i = 0; i < n; ++i)
            {
                const float det = std::max(std::abs(L[i]), std::abs(R[i]));
                env = det > env ? (att * env + (1.0f - att) * det) : (rel * env + (1.0f - rel) * det);
                const float envDb = linToDb(env);
                const float grDb = envDb < thresh ? std::min(36.0f, (thresh - envDb) * (ratio - 1.0f)) : 0.0f;
                const float g = dbToLin(-grDb) * gain;
                maxGr = std::max(maxGr, grDb);
                L[i] *= g; R[i] *= g;
            }
        }
        else if (spec.kind == EffectKind::noiseGate)
        {
            const float thresh = p[0];
            const float floorG = dbToLin(p[1]);
            const float att = std::exp(-1.0f / static_cast<float>(sr * p[2] * 0.001));
            const int holdSamp = static_cast<int>(sr * p[3] * 0.001);
            const float rel = std::exp(-1.0f / static_cast<float>(sr * p[4] * 0.001));
            for (int i = 0; i < n; ++i)
            {
                const float detDb = linToDb(std::max(std::abs(L[i]), std::abs(R[i])));
                float target = floorG;
                if (detDb >= thresh) { target = 1.0f; holdCounter = holdSamp; }
                else if (holdCounter > 0) { target = 1.0f; --holdCounter; }
                env = target > env ? (att * env + (1.0f - att) * target) : (rel * env + (1.0f - rel) * target);
                maxGr = std::max(maxGr, -linToDb(std::max(env, 1.0e-4f)));
                L[i] *= env; R[i] *= env;
            }
        }
        else if (spec.kind == EffectKind::adaptiveLimiter)
        {
            const float inGain = dbToLin(p[0]);
            const float ceil = dbToLin(p[1]);
            const float rel = std::exp(-1.0f / static_cast<float>(sr * p[2] * 0.001));
            const float softAmt = p[3] * 0.01f;
            for (int i = 0; i < n; ++i)
            {
                float a = L[i] * inGain;
                float b = R[i] * inGain;
                if (softAmt > 0.01f)
                {
                    a = a * (1.0f - softAmt) + cubicClip(a) * softAmt;
                    b = b * (1.0f - softAmt) + cubicClip(b) * softAmt;
                }
                const float det = std::max(std::abs(a), std::abs(b));
                const float needed = det > ceil ? ceil / det : 1.0f;
                env = needed < env ? needed : (rel * env + (1.0f - rel) * needed);
                maxGr = std::max(maxGr, -linToDb(std::max(env, 1.0e-4f)));
                L[i] = clampF(a * env, -ceil, ceil);
                R[i] = clampF(b * env, -ceil, ceil);
            }
        }
        else // enveloper
        {
            const float attAmt = p[0] * 0.015f;
            const float susAmt = p[1] * 0.012f;
            const float fastC = std::exp(-1.0f / static_cast<float>(sr * p[2] * 0.001));
            const float slowC = std::exp(-1.0f / static_cast<float>(sr * p[3] * 0.001));
            const float outG = dbToLin(p[4]);
            for (int i = 0; i < n; ++i)
            {
                const float det = std::max(std::abs(L[i]), std::abs(R[i]));
                envBands[0] = fastC * envBands[0] + (1.0f - fastC) * det;
                envBands[1] = slowC * envBands[1] + (1.0f - slowC) * det;
                const float diff = envBands[0] - envBands[1];
                const float gain = clampF(1.0f + (diff > 0.0f ? diff * attAmt * 8.0f : -diff * susAmt * 6.0f), 0.1f, 4.0f) * outG;
                L[i] *= gain; R[i] *= gain;
            }
        }
        gainReductionDb.store(maxGr);
    }

    void processMultipressor(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        filtersL[0].setCoeffs(BiquadType::lowPass, sr, p[0], 0.707f);
        filtersR[0].setCoeffs(BiquadType::lowPass, sr, p[0], 0.707f);
        filtersL[1].setCoeffs(BiquadType::highPass, sr, p[1], 0.707f);
        filtersR[1].setCoeffs(BiquadType::highPass, sr, p[1], 0.707f);
        const float outG = dbToLin(p[5]);
        float maxGr = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float lowL = filtersL[0].process(L[i]), lowR = filtersR[0].process(R[i]);
            const float hiL = filtersL[1].process(L[i]), hiR = filtersR[1].process(R[i]);
            const float midL = L[i] - lowL - hiL, midR = R[i] - lowR - hiR;

            const std::array<float, 3> det {
                std::max(std::abs(lowL), std::abs(lowR)),
                std::max(std::abs(midL), std::abs(midR)),
                std::max(std::abs(hiL), std::abs(hiR))
            };
            std::array<float, 3> g {};
            const float attC = std::exp(-1.0f / std::max(1.0f, static_cast<float>(sr) * 0.008f));
            const float relC = std::exp(-1.0f / std::max(1.0f, static_cast<float>(sr) * 0.090f));
            for (int b = 0; b < 3; ++b)
            {
                const float c = det[static_cast<size_t>(b)] > envBands[static_cast<size_t>(b)] ? attC : relC;
                envBands[static_cast<size_t>(b)] = c * envBands[static_cast<size_t>(b)] + (1.0f - c) * det[static_cast<size_t>(b)];
                const float db = linToDb(envBands[static_cast<size_t>(b)]);
                const float thresh = -24.0f + (1.0f - p[static_cast<size_t>(2 + b)] * 0.01f) * 20.0f;
                const float gr = db > thresh ? (db - thresh) * 0.65f : 0.0f;
                g[static_cast<size_t>(b)] = dbToLin(-gr) * (1.0f + p[static_cast<size_t>(2 + b)] * 0.002f);
                maxGr = std::max(maxGr, gr);
            }
            L[i] = (lowL * g[0] + midL * g[1] + hiL * g[2]) * outG;
            R[i] = (lowR * g[0] + midR * g[1] + hiR * g[2]) * outG;
        }
        gainReductionDb.store(maxGr);
    }

    void processDeEsser(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        filtersL[0].setCoeffs(BiquadType::bandPass, sr, p[0], p[3]);
        filtersR[0].setCoeffs(BiquadType::bandPass, sr, p[0], p[3]);
        const float thresh = p[1], maxRed = p[2], mix = p[4] * 0.01f;
        float maxGr = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float sibL = filtersL[0].process(L[i]);
            const float sibR = filtersR[0].process(R[i]);
            const float det = std::max(std::abs(sibL), std::abs(sibR));
            const float attC = std::exp(-1.0f / std::max(1.0f, static_cast<float>(sr) * 0.0015f));
            const float relC = std::exp(-1.0f / std::max(1.0f, static_cast<float>(sr) * 0.045f));
            const float ec = det > env ? attC : relC;
            env = ec * env + (1.0f - ec) * det;
            const float db = linToDb(env);
            const float gr = db > thresh ? std::min(maxRed, (db - thresh) * 1.2f) : 0.0f;
            const float red = 1.0f - dbToLin(-gr);
            maxGr = std::max(maxGr, gr);
            L[i] -= sibL * red * mix;
            R[i] -= sibR * red * mix;
        }
        gainReductionDb.store(maxGr);
    }

    void processMastering(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float charAmt = p[0] * 0.01f;
        const float tilt = p[1];
        const float glue = p[2] * 0.01f;
        const float width = p[3] * 0.01f;
        const float loud = dbToLin(p[4]);
        const float ceil = dbToLin(p[5]);
        filtersL[0].setCoeffs(BiquadType::lowShelf, sr, 180.0f, 0.707f, -tilt * 0.5f);
        filtersR[0].setCoeffs(BiquadType::lowShelf, sr, 180.0f, 0.707f, -tilt * 0.5f);
        filtersL[1].setCoeffs(BiquadType::highShelf, sr, 6000.0f, 0.707f, tilt * 0.5f + charAmt * 1.5f);
        filtersR[1].setCoeffs(BiquadType::highShelf, sr, 6000.0f, 0.707f, tilt * 0.5f + charAmt * 1.5f);

        float maxGr = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float a = filtersL[1].process(filtersL[0].process(L[i]));
            float b = filtersR[1].process(filtersR[0].process(R[i]));
            const float mid = (a + b) * 0.5f;
            const float side = (a - b) * 0.5f * width;
            a = mid + side;
            b = mid - side;
            const float det = std::max(std::abs(a), std::abs(b));
            const float attC = std::exp(-1.0f / std::max(1.0f, static_cast<float>(sr) * 0.012f));
            const float relC = std::exp(-1.0f / std::max(1.0f, static_cast<float>(sr) * 0.140f));
            const float ec = det > env ? attC : relC;
            env = ec * env + (1.0f - ec) * det;
            const float db = linToDb(env);
            const float thresh = -12.0f - glue * 18.0f;
            const float gr = db > thresh ? (db - thresh) * (0.25f + glue * 0.55f) : 0.0f;
            const float g = dbToLin(-gr) * loud;
            a *= g; b *= g;
            if (charAmt > 0.05f) { a = softClip(a * (1.0f + charAmt * 0.4f)); b = softClip(b * (1.0f + charAmt * 0.4f)); }
            maxGr = std::max(maxGr, gr);
            L[i] = clampF(a, -ceil, ceil);
            R[i] = clampF(b, -ceil, ceil);
        }
        gainReductionDb.store(maxGr);
    }

    // ---- 3. Reverb ----
    void processReverb(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        float decay = 2.0f, preDelayMs = 15.0f, dampHz = 6500.0f, mix = 0.28f;
        if (spec.kind == EffectKind::spaceDesigner)
        {
            preDelayMs = p[1]; decay = p[2]; dampHz = p[3]; mix = p[5] * 0.01f;
        }
        else if (spec.kind == EffectKind::chromaVerb)
        {
            decay = p[0]; preDelayMs = p[1]; dampHz = p[2]; mix = p[5] * 0.01f;
        }
        else if (spec.kind == EffectKind::quantecRoom)
        {
            decay = p[1]; preDelayMs = p[2]; dampHz = p[3]; mix = p[4] * 0.01f;
        }
        else if (spec.kind == EffectKind::silverVerb)
        {
            decay = 0.4f + p[1] * 3.8f; dampHz = p[4]; mix = p[5] * 0.01f;
        }
        else if (spec.kind == EffectKind::enVerb)
        {
            decay = p[1]; dampHz = p[3]; mix = p[4] * 0.01f;
        }
        else // springBox
        {
            decay = p[0]; dampHz = p[2]; mix = p[4] * 0.01f;
        }

        const float fb = clampF(0.65f + (decay / 9.0f) * 0.31f, 0.35f, 0.96f);
        const float damp = clampF(1.0f - (dampHz / static_cast<float>(sr * 0.5)), 0.05f, 0.85f);
        const float preSamp = std::max(1.0f, static_cast<float>(sr * preDelayMs * 0.001));
        const std::array<float, 4> combLen { 1116.0f, 1188.0f, 1277.0f, 1356.0f };
        const float scale = static_cast<float>(sr / 44100.0);
        const float modInc = kTwoPi * 0.42f / static_cast<float>(std::max(1.0, sr));
        const float modDepth = 4.5f * scale;
        const float wetG = std::sin(mix * kPi * 0.5f);
        const float dryG = std::cos(mix * kPi * 0.5f);

        for (int i = 0; i < n; ++i)
        {
            const float inL = L[i], inR = R[i];
            delayL.push(inL);
            delayR.push(inR);
            const float preL = delayL.read(preSamp);
            const float preR = delayR.read(preSamp);
            const float feedL = preL * 0.72f + preR * 0.28f;
            const float feedR = preR * 0.72f + preL * 0.28f;

            const float mSin = std::sin(lfoPhase);
            const float mCos = std::cos(lfoPhase);
            lfoPhase += modInc;
            if (lfoPhase >= kTwoPi) lfoPhase -= kTwoPi;

            float accL = 0.0f, accR = 0.0f;
            for (size_t c = 0; c < 4; ++c)
            {
                const float mod = ((c & 1) == 0 ? mSin : mCos) * modDepth;
                const float dl = combL[c].read(combLen[c] * scale + mod);
                const float dr = combR[c].read((combLen[c] + 23.0f) * scale - mod);
                combFilterStateL[c] = dl * (1.0f - damp) + combFilterStateL[c] * damp;
                combFilterStateR[c] = dr * (1.0f - damp) + combFilterStateR[c] * damp;
                if (std::abs(combFilterStateL[c]) < 1.0e-18f) combFilterStateL[c] = 0.0f;
                if (std::abs(combFilterStateR[c]) < 1.0e-18f) combFilterStateR[c] = 0.0f;
                combL[c].push(softClip(feedL + combFilterStateL[c] * fb));
                combR[c].push(softClip(feedR + combFilterStateR[c] * fb));
                accL += dl;
                accR += dr;
            }
            accL *= 0.25f;
            accR *= 0.25f;
            for (size_t a = 0; a < 2; ++a)
            {
                const float len = (a == 0 ? 556.0f : 441.0f) * scale;
                const float bl = apL[a].read(len);
                const float br = apR[a].read(len + 23.0f * scale);
                const float nl = -accL + bl;
                const float nr = -accR + br;
                apL[a].push(accL + bl * 0.5f);
                apR[a].push(accR + br * 0.5f);
                accL = nl;
                accR = nr;
            }
            L[i] = inL * dryG + accL * wetG;
            R[i] = inR * dryG + accR * wetG;
        }
    }

    // ---- 4. Delay ----
    void processDelay(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        float timeLms = 360.0f, timeRms = 360.0f, fb = 0.42f, mix = 0.30f, wow = 0.0f, drive = 0.0f;
        float hc = 6000.0f;
        if (spec.kind == EffectKind::delayDesigner)
        {
            timeLms = p[0]; timeRms = p[1]; fb = p[2] * 0.01f; hc = p[4]; mix = p[5] * 0.01f;
        }
        else if (spec.kind == EffectKind::tapeDelay || spec.kind == EffectKind::truTapeDelay)
        {
            timeLms = p[0]; timeRms = p[0] * (spec.kind == EffectKind::truTapeDelay ? (1.0f + p[4] * 0.0012f) : 1.0f);
            fb = p[1] * 0.01f; wow = p[2] * 0.01f;
            if (spec.kind == EffectKind::tapeDelay) { hc = p[3]; drive = p[4] * 0.01f; }
            else { drive = p[3] * 0.01f; hc = 4800.0f; }
            mix = p[5] * 0.01f;
        }
        else // echo
        {
            timeLms = p[0]; timeRms = p[0] * (1.0f + p[3] * 0.002f);
            fb = p[1] * 0.01f; hc = 2500.0f + (p[2] + 100.0f) * 55.0f; mix = p[4] * 0.01f;
        }

        filtersL[0].setCoeffs(BiquadType::lowPass, sr, hc, 0.707f);
        filtersR[0].setCoeffs(BiquadType::lowPass, sr, hc, 0.707f);
        filtersL[1].setCoeffs(BiquadType::highPass, sr, 110.0f, 0.707f);
        filtersR[1].setCoeffs(BiquadType::highPass, sr, 110.0f, 0.707f);
        const float lfoInc = kTwoPi * 0.85f / static_cast<float>(sr);
        const float targetSampL = static_cast<float>(sr * timeLms * 0.001);
        const float targetSampR = static_cast<float>(sr * timeRms * 0.001);
        if (smoothDelayL <= 1.0f) smoothDelayL = targetSampL;
        if (smoothDelayR <= 1.0f) smoothDelayR = targetSampR;

        for (int i = 0; i < n; ++i)
        {
            smoothDelayL += (targetSampL - smoothDelayL) * 0.002f;
            smoothDelayR += (targetSampR - smoothDelayR) * 0.002f;
            const float flutter = std::sin(lfoPhase * 2.3f) * 0.25f;
            const float mod = (std::sin(lfoPhase) + flutter) * wow * static_cast<float>(sr * 0.0035);
            lfoPhase += lfoInc;
            if (lfoPhase >= kTwoPi) lfoPhase -= kTwoPi;

            const float dl = delayL.read(smoothDelayL + mod);
            const float dr = delayR.read(smoothDelayR - mod);
            float fl = filtersL[1].process(filtersL[0].process(dl));
            float fr = filtersR[1].process(filtersR[0].process(dr));
            const float satDrive = 1.0f + drive * 2.2f;
            fl = softClip(fl * satDrive) / (1.0f + drive * 0.35f);
            fr = softClip(fr * satDrive) / (1.0f + drive * 0.35f);
            delayL.push(softClip(L[i] + fl * fb));
            delayR.push(softClip(R[i] + fr * fb));
            L[i] = L[i] * (1.0f - mix) + fl * mix;
            R[i] = R[i] * (1.0f - mix) + fr * mix;
        }
    }

    // ---- 5. Modulation ----
    void processModDelay(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        float rate = 0.8f, depth = 0.5f, baseMs = 12.0f, fb = 0.0f, mix = 0.45f;
        if (spec.kind == EffectKind::chorus)
        {
            rate = p[0]; depth = p[1] * 0.01f; baseMs = p[2]; fb = p[3] * 0.01f; mix = p[4] * 0.01f;
        }
        else if (spec.kind == EffectKind::ensemble)
        {
            rate = p[0]; depth = p[1] * 0.01f; baseMs = 16.0f; mix = p[4] * 0.01f;
        }
        else if (spec.kind == EffectKind::flanger)
        {
            rate = p[0]; depth = p[1] * 0.01f; fb = p[2] * 0.01f; baseMs = p[3]; mix = p[4] * 0.01f;
        }
        else if (spec.kind == EffectKind::scannerVibrato)
        {
            rate = p[0]; depth = p[1] * 0.01f; baseMs = 5.0f; mix = p[3] * 0.01f;
        }
        else // spreader
        {
            mix = p[0] * 0.01f; rate = p[1]; baseMs = p[2]; depth = 0.35f;
        }

        const float inc = kTwoPi * rate / static_cast<float>(sr);
        const float swingMs = spec.kind == EffectKind::flanger ? baseMs * 0.85f : 4.5f;
        for (int i = 0; i < n; ++i)
        {
            const float sL = std::sin(lfoPhase);
            const float sR = std::sin(lfoPhase + kPi * 0.5f);
            lfoPhase += inc;
            if (lfoPhase >= kTwoPi) lfoPhase -= kTwoPi;

            const float dL = static_cast<float>(sr * (baseMs + sL * swingMs * depth) * 0.001);
            const float dR = static_cast<float>(sr * (baseMs + sR * swingMs * depth) * 0.001);
            const float wetL = modDelayL.read(dL);
            const float wetR = modDelayR.read(dR);
            modDelayL.push(L[i] + wetL * fb);
            modDelayR.push(R[i] + wetR * fb);
            L[i] = L[i] * (1.0f - mix) + wetL * mix;
            R[i] = R[i] * (1.0f - mix) + wetR * mix;
        }
    }

    void processPhaser(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float rate = p[0];
        const float depth = p[1] * 0.01f;
        const float center = spec.kind == EffectKind::phaser ? p[2] : 900.0f;
        const float fb = (spec.kind == EffectKind::phaser ? p[3] : p[2]) * 0.01f;
        const float mix = (spec.kind == EffectKind::phaser ? p[4] : p[3]) * 0.01f;
        const float inc = kTwoPi * rate / static_cast<float>(sr);

        for (int i = 0; i < n; ++i)
        {
            const float mod = 0.5f + 0.5f * std::sin(lfoPhase);
            lfoPhase += inc;
            if (lfoPhase >= kTwoPi) lfoPhase -= kTwoPi;
            if ((i & 15) == 0)
            {
                const float f = clampF(center * (0.4f + mod * depth * 2.8f), 80.0f, 8000.0f);
                for (size_t k = 0; k < 4; ++k)
                {
                    filtersL[k].setCoeffs(BiquadType::allPass, sr, f * (1.0f + static_cast<float>(k) * 0.15f), 0.7f);
                    filtersR[k].setCoeffs(BiquadType::allPass, sr, f * (1.0f + static_cast<float>(k) * 0.15f), 0.7f);
                }
            }
            float a = L[i] + crushHoldL * fb;
            float b = R[i] + crushHoldR * fb;
            for (size_t k = 0; k < 4; ++k) { a = filtersL[k].process(a); b = filtersR[k].process(b); }
            crushHoldL = a; crushHoldR = b;
            L[i] = L[i] * (1.0f - mix) + a * mix;
            R[i] = R[i] * (1.0f - mix) + b * mix;
        }
    }

    void processRingShifter(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float baseFreq = p[0], lfoRate = p[1], lfoAmt = p[2] * 0.01f, mix = p[4] * 0.01f;
        const float lfoInc = kTwoPi * lfoRate / static_cast<float>(sr);
        for (int i = 0; i < n; ++i)
        {
            const float f = std::max(10.0f, baseFreq * (1.0f + std::sin(lfoPhase) * lfoAmt * 0.8f));
            lfoPhase += lfoInc;
            if (lfoPhase >= kTwoPi) lfoPhase -= kTwoPi;
            const float carrier = std::sin(ringPhase);
            ringPhase += kTwoPi * f / static_cast<float>(sr);
            if (ringPhase >= kTwoPi) ringPhase -= kTwoPi;
            L[i] = L[i] * (1.0f - mix) + (L[i] * carrier) * mix;
            R[i] = R[i] * (1.0f - mix) + (R[i] * carrier) * mix;
        }
    }

    void processRotor(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float speed = p[0], depth = p[1] * 0.01f, drive = p[2] * 0.01f, mix = p[4] * 0.01f;
        const float inc = kTwoPi * speed / static_cast<float>(sr);
        for (int i = 0; i < n; ++i)
        {
            const float sL = std::sin(lfoPhase);
            const float sR = std::sin(lfoPhase + kPi);
            lfoPhase += inc;
            if (lfoPhase >= kTwoPi) lfoPhase -= kTwoPi;
            const float gL = 1.0f - depth * 0.45f * (0.5f + 0.5f * sL);
            const float gR = 1.0f - depth * 0.45f * (0.5f + 0.5f * sR);
            float a = L[i], b = R[i];
            if (drive > 0.01f) { a = softClip(a * (1.0f + drive * 2.0f)); b = softClip(b * (1.0f + drive * 2.0f)); }
            modDelayL.push(a);
            modDelayR.push(b);
            const float dopplerBase = static_cast<float>(sr * 0.0028);
            const float dopplerMod = depth * static_cast<float>(sr * 0.00095);
            const float dL = modDelayL.read(dopplerBase + sL * dopplerMod) * gL;
            const float dR = modDelayR.read(dopplerBase + sR * dopplerMod) * gR;
            L[i] = L[i] * (1.0f - mix) + dL * mix;
            R[i] = R[i] * (1.0f - mix) + dR * mix;
        }
    }

    void processTremolo(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float rate = p[0], depth = p[1] * 0.01f, phaseRad = p[2] * kPi / 180.0f;
        const float inc = kTwoPi * rate / static_cast<float>(sr);
        for (int i = 0; i < n; ++i)
        {
            const float mL = 0.5f + 0.5f * std::sin(lfoPhase);
            const float mR = 0.5f + 0.5f * std::sin(lfoPhase + phaseRad);
            lfoPhase += inc;
            if (lfoPhase >= kTwoPi) lfoPhase -= kTwoPi;
            L[i] *= (1.0f - depth * (1.0f - mL));
            R[i] *= (1.0f - depth * (1.0f - mR));
        }
    }

    // ---- 6. Distortion & Filters ----
    void processDistortion(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        float drive = 2.0f, tone = 5500.0f, mix = 0.85f, outG = 1.0f;
        if (spec.kind == EffectKind::chromaGlow || spec.kind == EffectKind::vintageDrive)
        {
            drive = 1.0f + p[1] * 0.06f;
            if (spec.kind == EffectKind::vintageDrive) { drive = 1.0f + p[0] * 0.05f; tone = p[2]; mix = p[3] * 0.01f; outG = dbToLin(p[4]); }
            else { tone = 3500.0f + (p[2] + 100.0f) * 45.0f; mix = p[4] * 0.01f; outG = dbToLin(p[5]); }
        }
        else if (spec.kind == EffectKind::clipDistortion)
        {
            drive = dbToLin(p[0]); tone = p[2]; mix = p[3] * 0.01f; outG = dbToLin(p[4]);
        }
        else if (spec.kind == EffectKind::overdrive)
        {
            drive = dbToLin(p[0]); tone = p[1]; outG = dbToLin(p[2]); mix = p[3] * 0.01f;
        }
        else // phaseDistortion
        {
            drive = 1.0f + p[0] * 0.05f; tone = p[1]; mix = p[3] * 0.01f; outG = dbToLin(p[4]);
        }
        filtersL[0].setCoeffs(BiquadType::lowPass, sr, tone, 0.707f);
        filtersR[0].setCoeffs(BiquadType::lowPass, sr, tone, 0.707f);
        for (int i = 0; i < n; ++i)
        {
            float a = L[i] * drive, b = R[i] * drive;
            if (spec.kind == EffectKind::clipDistortion)
            {
                const float asym = p[1] * 0.004f;
                a = clampF(a + asym, -1.0f, 1.0f);
                b = clampF(b + asym, -1.0f, 1.0f);
            }
            else if (spec.kind == EffectKind::phaseDistortion)
            {
                a = std::sin(a * kPi * 0.5f);
                b = std::sin(b * kPi * 0.5f);
            }
            else
            {
                a = softClip(a);
                b = softClip(b);
            }
            a = filtersL[0].process(a) * outG;
            b = filtersR[0].process(b) * outG;
            L[i] = L[i] * (1.0f - mix) + a * mix;
            R[i] = R[i] * (1.0f - mix) + b * mix;
        }
    }

    void processBitcrusher(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float levels = std::pow(2.0f, clampF(p[0], 2.0f, 16.0f));
        const int ds = std::max(1, static_cast<int>(std::round(p[1])));
        const float drive = dbToLin(p[2]);
        const float mix = p[4] * 0.01f;
        filtersL[0].setCoeffs(BiquadType::lowPass, sr, p[3], 0.707f);
        filtersR[0].setCoeffs(BiquadType::lowPass, sr, p[3], 0.707f);
        for (int i = 0; i < n; ++i)
        {
            if (crushCounter <= 0)
            {
                crushHoldL = std::round(clampF(L[i] * drive, -1.0f, 1.0f) * levels) / levels;
                crushHoldR = std::round(clampF(R[i] * drive, -1.0f, 1.0f) * levels) / levels;
                crushCounter = ds;
            }
            --crushCounter;
            L[i] = L[i] * (1.0f - mix) + filtersL[0].process(crushHoldL) * mix;
            R[i] = R[i] * (1.0f - mix) + filtersR[0].process(crushHoldR) * mix;
        }
    }

    void processAutoFilter(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float base = p[0], reso = p[1], envAmt = p[2] * 0.01f, lfoRate = p[3], lfoAmt = p[4] * 0.01f, mix = p[5] * 0.01f;
        const float inc = kTwoPi * lfoRate / static_cast<float>(sr);
        for (int i = 0; i < n; ++i)
        {
            const float det = std::max(std::abs(L[i]), std::abs(R[i]));
            env = 0.992f * env + 0.008f * det;
            const float lfo = 0.5f + 0.5f * std::sin(lfoPhase);
            lfoPhase += inc;
            if (lfoPhase >= kTwoPi) lfoPhase -= kTwoPi;
            if ((i & 7) == 0)
            {
                const float f = clampF(base + env * envAmt * 8000.0f + lfo * lfoAmt * 4000.0f, 60.0f, 15000.0f);
                filtersL[0].setCoeffs(BiquadType::lowPass, sr, f, reso);
                filtersR[0].setCoeffs(BiquadType::lowPass, sr, f, reso);
            }
            L[i] = L[i] * (1.0f - mix) + filtersL[0].process(L[i]) * mix;
            R[i] = R[i] * (1.0f - mix) + filtersR[0].process(R[i]) * mix;
        }
    }

    void processEvoc(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float pitch = p[0], formantScale = std::pow(2.0f, p[1] * 0.01f), reso = p[2], synthMix = p[3] * 0.01f, mix = p[4] * 0.01f;
        const std::array<float, 6> freqs { 180.0f, 420.0f, 880.0f, 1700.0f, 3200.0f, 5800.0f };
        for (size_t k = 0; k < 6; ++k)
        {
            filtersL[k].setCoeffs(BiquadType::bandPass, sr, clampF(freqs[k] * formantScale, 80.0f, 12000.0f), reso);
            filtersR[k].setCoeffs(BiquadType::bandPass, sr, clampF(freqs[k] * formantScale, 80.0f, 12000.0f), reso);
        }
        const float inc = kTwoPi * pitch / static_cast<float>(sr);
        for (int i = 0; i < n; ++i)
        {
            const float saw = (ringPhase / kTwoPi) * 2.0f - 1.0f;
            ringPhase += inc;
            if (ringPhase >= kTwoPi) ringPhase -= kTwoPi;
            float wetL = 0.0f, wetR = 0.0f;
            for (size_t k = 0; k < 6; ++k)
            {
                const float bl = filtersL[k].process(L[i]);
                const float br = filtersR[k].process(R[i]);
                wetL += bl * (1.0f - synthMix + synthMix * (1.0f + saw * 0.8f));
                wetR += br * (1.0f - synthMix + synthMix * (1.0f + saw * 0.8f));
            }
            L[i] = L[i] * (1.0f - mix) + wetL * 0.35f * mix;
            R[i] = R[i] * (1.0f - mix) + wetR * 0.35f * mix;
        }
    }

    void processSpectralGate(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float thresh = p[0], floorG = dbToLin(p[1]), mix = p[4] * 0.01f;
        const float rel = std::exp(-1.0f / static_cast<float>(sr * p[3] * 0.001));
        filtersL[0].setCoeffs(BiquadType::lowPass, sr, 250.0f, 0.7f);
        filtersR[0].setCoeffs(BiquadType::lowPass, sr, 250.0f, 0.7f);
        filtersL[1].setCoeffs(BiquadType::highPass, sr, 2500.0f, 0.7f);
        filtersR[1].setCoeffs(BiquadType::highPass, sr, 2500.0f, 0.7f);
        for (int i = 0; i < n; ++i)
        {
            const float loL = filtersL[0].process(L[i]), loR = filtersR[0].process(R[i]);
            const float hiL = filtersL[1].process(L[i]), hiR = filtersR[1].process(R[i]);
            const float midL = L[i] - loL - hiL, midR = R[i] - loR - hiR;
            const std::array<float, 3> d { std::max(std::abs(loL), std::abs(loR)),
                                           std::max(std::abs(midL), std::abs(midR)),
                                           std::max(std::abs(hiL), std::abs(hiR)) };
            std::array<float, 3> g {};
            for (int b = 0; b < 3; ++b)
            {
                const float tgt = linToDb(d[static_cast<size_t>(b)]) >= thresh ? 1.0f : floorG;
                envBands[static_cast<size_t>(b)] = rel * envBands[static_cast<size_t>(b)] + (1.0f - rel) * tgt;
                g[static_cast<size_t>(b)] = envBands[static_cast<size_t>(b)];
            }
            const float wL = loL * g[0] + midL * g[1] + hiL * g[2];
            const float wR = loR * g[0] + midR * g[1] + hiR * g[2];
            L[i] = L[i] * (1.0f - mix) + wL * mix;
            R[i] = R[i] * (1.0f - mix) + wR * mix;
        }
    }

    // ---- 7. Multi-Effects ----
    void processBeatBreaker(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const int sliceLen = std::max(128, static_cast<int>(sr * (0.5 / std::max(1.0f, std::round(p[0])))));
        const float stutter = p[2] * 0.01f, gate = p[3] * 0.01f, mix = p[4] * 0.01f;
        for (int i = 0; i < n; ++i)
        {
            sliceBufL.push(L[i]);
            sliceBufR.push(R[i]);
            const int pos = slicePhase % sliceLen;
            const bool repeatActive = (pos > sliceLen / 2) && stutter > 0.1f;
            float wL = repeatActive ? sliceBufL.read(static_cast<float>(sliceLen / 2)) : L[i];
            float wR = repeatActive ? sliceBufR.read(static_cast<float>(sliceLen / 2)) : R[i];
            if (gate > 0.05f && pos > static_cast<int>(sliceLen * (1.0f - gate * 0.65f))) { wL = 0.0f; wR = 0.0f; }
            ++slicePhase;
            L[i] = L[i] * (1.0f - mix) + wL * mix;
            R[i] = R[i] * (1.0f - mix) + wR * mix;
        }
    }

    void processPhatFx(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float bass = p[0] * 0.08f, drive = 1.0f + p[1] * 0.04f, cut = p[2], mix = p[4] * 0.01f, outG = dbToLin(p[5]);
        filtersL[0].setCoeffs(BiquadType::lowShelf, sr, 110.0f, 0.707f, bass);
        filtersR[0].setCoeffs(BiquadType::lowShelf, sr, 110.0f, 0.707f, bass);
        filtersL[1].setCoeffs(BiquadType::lowPass, sr, cut, 0.8f);
        filtersR[1].setCoeffs(BiquadType::lowPass, sr, cut, 0.8f);
        for (int i = 0; i < n; ++i)
        {
            float a = softClip(filtersL[0].process(L[i]) * drive);
            float b = softClip(filtersR[0].process(R[i]) * drive);
            a = filtersL[1].process(a) * outG;
            b = filtersR[1].process(b) * outG;
            L[i] = L[i] * (1.0f - mix) + a * mix;
            R[i] = R[i] * (1.0f - mix) + b * mix;
        }
    }

    void processStepFx(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float rate = p[0], filtAmt = p[1] * 0.01f, gateAmt = p[2] * 0.01f, panAmt = p[3] * 0.01f, reso = p[4], mix = p[5] * 0.01f;
        const float inc = rate / static_cast<float>(sr);
        static const std::array<float, 8> stepSeq { 1.0f, 0.35f, 0.85f, 0.25f, 0.95f, 0.45f, 0.75f, 0.30f };
        for (int i = 0; i < n; ++i)
        {
            lfoPhase += inc;
            if (lfoPhase >= 8.0f) lfoPhase -= 8.0f;
            const int idx = static_cast<int>(lfoPhase) & 7;
            const float val = stepSeq[static_cast<size_t>(idx)];
            if ((i & 15) == 0)
            {
                const float f = clampF(300.0f + val * filtAmt * 8000.0f + (1.0f - filtAmt) * 6000.0f, 120.0f, 15000.0f);
                filtersL[0].setCoeffs(BiquadType::lowPass, sr, f, reso);
                filtersR[0].setCoeffs(BiquadType::lowPass, sr, f, reso);
            }
            const float g = 1.0f - gateAmt * (1.0f - val);
            const float pVal = (idx & 1) == 0 ? (1.0f - panAmt * 0.45f) : (1.0f + panAmt * 0.45f);
            const float wL = filtersL[0].process(L[i]) * g * (2.0f - pVal) * 0.65f;
            const float wR = filtersR[0].process(R[i]) * g * pVal * 0.65f;
            L[i] = L[i] * (1.0f - mix) + wL * mix;
            R[i] = R[i] * (1.0f - mix) + wR * mix;
        }
    }

    void processRemixFx(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float xy = p[0], rep = p[1] * 0.01f, stop = p[2] * 0.01f, mix = p[5] * 0.01f;
        const bool isHp = xy > 2.0f;
        const float f = isHp ? (60.0f + xy * 45.0f) : clampF(16000.0f + xy * 150.0f, 120.0f, 16000.0f);
        filtersL[0].setCoeffs(isHp ? BiquadType::highPass : BiquadType::lowPass, sr, f, 1.8f);
        filtersR[0].setCoeffs(isHp ? BiquadType::highPass : BiquadType::lowPass, sr, f, 1.8f);
        for (int i = 0; i < n; ++i)
        {
            sliceBufL.push(L[i]);
            sliceBufR.push(R[i]);
            float wL = L[i], wR = R[i];
            if (rep > 0.1f) { wL = sliceBufL.read(static_cast<float>(sr * 0.125)); wR = sliceBufR.read(static_cast<float>(sr * 0.125)); }
            if (stop > 0.05f) { tapeStopRate = std::max(0.05f, 1.0f - stop); wL *= tapeStopRate; wR *= tapeStopRate; }
            wL = filtersL[0].process(wL);
            wR = filtersR[0].process(wR);
            L[i] = L[i] * (1.0f - mix) + wL * mix;
            R[i] = R[i] * (1.0f - mix) + wR * mix;
        }
    }

    // ---- 8. Amps, Pedals & Pitch ----
    void processAmp(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float drive = 1.0f + p[0] * 0.08f;
        filtersL[0].setCoeffs(BiquadType::lowShelf, sr, 120.0f, 0.7f, p[1]);
        filtersR[0].setCoeffs(BiquadType::lowShelf, sr, 120.0f, 0.7f, p[1]);
        filtersL[1].setCoeffs(BiquadType::peak, sr, 900.0f, 0.9f, p[2]);
        filtersR[1].setCoeffs(BiquadType::peak, sr, 900.0f, 0.9f, p[2]);
        filtersL[2].setCoeffs(BiquadType::highShelf, sr, 3600.0f, 0.7f, p[3]);
        filtersR[2].setCoeffs(BiquadType::highShelf, sr, 3600.0f, 0.7f, p[3]);
        const float cabHz = spec.kind == EffectKind::ampDesigner ? p[4] : 3200.0f;
        filtersL[3].setCoeffs(BiquadType::lowPass, sr, cabHz, 0.75f);
        filtersR[3].setCoeffs(BiquadType::lowPass, sr, cabHz, 0.75f);
        const float di = spec.kind == EffectKind::bassAmpDesigner ? p[4] * 0.01f : 0.0f;
        const float outG = dbToLin(p[5]);
        for (int i = 0; i < n; ++i)
        {
            float a = softClip(L[i] * drive), b = softClip(R[i] * drive);
            for (size_t k = 0; k < 4; ++k) { a = filtersL[k].process(a); b = filtersR[k].process(b); }
            L[i] = (a * (1.0f - di) + L[i] * di) * outG;
            R[i] = (b * (1.0f - di) + R[i] * di) * outG;
        }
    }

    void processPedalboard(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float drive = 1.0f + p[0] * 0.05f;
        const float chMix = p[2] * 0.005f;
        const float echoMs = p[3];
        const float echoMix = p[4] * 0.008f;
        const float outG = dbToLin(p[5]);
        filtersL[0].setCoeffs(BiquadType::lowPass, sr, p[1], 0.707f);
        filtersR[0].setCoeffs(BiquadType::lowPass, sr, p[1], 0.707f);
        const float inc = kTwoPi * 0.8f / static_cast<float>(sr);
        for (int i = 0; i < n; ++i)
        {
            float a = filtersL[0].process(softClip(L[i] * drive));
            float b = filtersR[0].process(softClip(R[i] * drive));
            const float mod = std::sin(lfoPhase) * 0.004f;
            lfoPhase += inc;
            if (lfoPhase >= kTwoPi) lfoPhase -= kTwoPi;
            modDelayL.push(a); modDelayR.push(b);
            a = a * (1.0f - chMix) + modDelayL.read(static_cast<float>(sr * (0.012f + mod))) * chMix;
            b = b * (1.0f - chMix) + modDelayR.read(static_cast<float>(sr * (0.012f - mod))) * chMix;
            const float dl = delayL.read(static_cast<float>(sr * echoMs * 0.001));
            const float dr = delayR.read(static_cast<float>(sr * echoMs * 0.001));
            delayL.push(a + dl * 0.38f);
            delayR.push(b + dr * 0.38f);
            L[i] = (a + dl * echoMix) * outG;
            R[i] = (b + dr * echoMix) * outG;
        }
    }

    void processPitch(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        float semis = 0.0f, mix = 1.0f;
        if (spec.kind == EffectKind::pitchShifter) { semis = p[0] + p[1] * 0.01f; mix = p[3] * 0.01f; }
        else if (spec.kind == EffectKind::vocalTransformer) { semis = p[0]; mix = p[3] * 0.01f; }
        else { semis = p[2] * 0.01f; mix = p[3] * 0.01f; }

        const float ratio = std::pow(2.0f, semis / 12.0f);
        const float win = static_cast<float>(sr * 0.055);
        const float rate = (1.0f - ratio) / win;

        for (int i = 0; i < n; ++i)
        {
            grainBufL.push(L[i]);
            grainBufR.push(R[i]);
            grainPhase += rate;
            while (grainPhase >= 1.0f) grainPhase -= 1.0f;
            while (grainPhase < 0.0f) grainPhase += 1.0f;
            const float ph2 = grainPhase + 0.5f >= 1.0f ? grainPhase - 0.5f : grainPhase + 0.5f;
            const float w1 = 1.0f - std::abs(2.0f * grainPhase - 1.0f);
            const float w2 = 1.0f - std::abs(2.0f * ph2 - 1.0f);
            const float d1 = 8.0f + grainPhase * win;
            const float d2 = 8.0f + ph2 * win;
            const float outL = grainBufL.read(d1) * w1 + grainBufL.read(d2) * w2;
            const float outR = grainBufR.read(d1) * w1 + grainBufR.read(d2) * w2;
            L[i] = L[i] * (1.0f - mix) + outL * mix;
            R[i] = R[i] * (1.0f - mix) + outR * mix;
        }
    }

    // ---- 9. Imaging, Metering & Utilities ----
    void processDirectionMixer(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float spread = p[0] * 0.01f;
        const float angle = p[1] * kPi / 180.0f;
        const float gain = dbToLin(p[3]);
        const float c = std::cos(angle), s = std::sin(angle);
        for (int i = 0; i < n; ++i)
        {
            const float m = (L[i] + R[i]) * 0.5f;
            const float sd = (L[i] - R[i]) * 0.5f * spread;
            const float rotL = (m + sd) * c - (m - sd) * s * 0.3f;
            const float rotR = (m - sd) * c + (m + sd) * s * 0.3f;
            L[i] = rotL * gain;
            R[i] = rotR * gain;
        }
    }

    void processStereoSpread(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        filtersL[0].setCoeffs(BiquadType::lowPass, sr, p[0], 0.707f);
        filtersR[0].setCoeffs(BiquadType::lowPass, sr, p[0], 0.707f);
        const float lowW = p[1] * 0.01f;
        const float hiW = 1.0f + p[2] * 0.012f;
        for (int i = 0; i < n; ++i)
        {
            const float loL = filtersL[0].process(L[i]), loR = filtersR[0].process(R[i]);
            const float hiL = L[i] - loL, hiR = R[i] - loR;
            const float loM = (loL + loR) * 0.5f, loS = (loL - loR) * 0.5f * lowW;
            const float hiM = (hiL + hiR) * 0.5f, hiS = (hiL - hiR) * 0.5f * hiW;
            L[i] = (loM + loS) + (hiM + hiS);
            R[i] = (loM - loS) + (hiM - hiS);
        }
    }

    void processBinaural(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float az = clampF(p[0] / 90.0f, -1.0f, 1.0f);
        const float itdSamples = std::abs(az) * static_cast<float>(sr * 0.00065);
        const float mix = p[3] * 0.01f;
        for (int i = 0; i < n; ++i)
        {
            modDelayL.push(L[i]);
            modDelayR.push(R[i]);
            const float dL = az > 0.0f ? itdSamples : 1.0f;
            const float dR = az < 0.0f ? itdSamples : 1.0f;
            const float wL = modDelayL.read(dL) * (az > 0.0f ? 1.0f - az * 0.25f : 1.0f);
            const float wR = modDelayR.read(dR) * (az < 0.0f ? 1.0f + az * 0.25f : 1.0f);
            L[i] = L[i] * (1.0f - mix) + wL * mix;
            R[i] = R[i] * (1.0f - mix) + wR * mix;
        }
    }

    void processMeterOnly(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        if (spec.kind == EffectKind::tuner)
        {
            for (int i = 0; i < n; ++i)
            {
                const float s = (L[i] + R[i]) * 0.5f;
                if (prevTunerSample <= 0.0f && s > 0.0f && (sampleCounter - lastZeroCrossSample) > 20)
                {
                    const int period = sampleCounter - lastZeroCrossSample;
                    const float f = static_cast<float>(sr) / static_cast<float>(period);
                    if (f > 40.0f && f < 2000.0f)
                        smoothedFreq = smoothedFreq < 1.0f ? f : (smoothedFreq * 0.85f + f * 0.15f);
                    lastZeroCrossSample = sampleCounter;
                }
                prevTunerSample = s;
                ++sampleCounter;
                if (p[1] > 0.5f) { L[i] = 0.0f; R[i] = 0.0f; }
            }
            detectedFreq.store(smoothedFreq);
        }
        else
        {
            const float gain = dbToLin(p[1]);
            for (int i = 0; i < n; ++i) { L[i] *= gain; R[i] *= gain; }
            // Update 4-band levels for MultiMeter
            filtersL[0].setCoeffs(BiquadType::lowPass, sr, 200.0f, 0.7f);
            filtersL[1].setCoeffs(BiquadType::bandPass, sr, 600.0f, 0.9f);
            filtersL[2].setCoeffs(BiquadType::bandPass, sr, 2200.0f, 0.9f);
            filtersL[3].setCoeffs(BiquadType::highPass, sr, 5000.0f, 0.7f);
            std::array<float, 4> pk { 0.0f, 0.0f, 0.0f, 0.0f };
            for (int i = 0; i < n; ++i)
            {
                const float m = (L[i] + R[i]) * 0.5f;
                for (int b = 0; b < 4; ++b)
                    pk[static_cast<size_t>(b)] = std::max(pk[static_cast<size_t>(b)], std::abs(filtersL[static_cast<size_t>(b)].process(m)));
            }
            for (int b = 0; b < 4; ++b)
                bandLevels[static_cast<size_t>(b)].store(pk[static_cast<size_t>(b)]);
        }
    }

    void processGain(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float gain = dbToLin(p[0]) * (p[2] > 0.5f ? -1.0f : 1.0f);
        const float bal = p[1] * 0.01f;
        const float gL = gain * (bal > 0.0f ? 1.0f - bal : 1.0f);
        const float gR = gain * (bal < 0.0f ? 1.0f + bal : 1.0f);
        const bool mono = p[3] > 0.5f;
        for (int i = 0; i < n; ++i)
        {
            if (mono) { const float m = (L[i] + R[i]) * 0.5f; L[i] = m * gL; R[i] = m * gR; }
            else { L[i] *= gL; R[i] *= gR; }
        }
    }

    void processIo(float* L, float* R, int n, const std::array<float, kMaxParams>& p)
    {
        const float inG = dbToLin(p[0]);
        const float outG = dbToLin(p[1]);
        const bool swap = p[2] > 0.5f;
        const float mix = p[3] * 0.01f;
        for (int i = 0; i < n; ++i)
        {
            const float dL = L[i], dR = R[i];
            const float wL = (swap ? dR : dL) * inG * outG;
            const float wR = (swap ? dL : dR) * inG * outG;
            L[i] = dL * (1.0f - mix) + wL * mix;
            R[i] = dR * (1.0f - mix) + wR * mix;
        }
    }

    const EffectSpec& spec;
    std::array<juce::AudioParameterFloat*, kMaxParams> params {};
    double sr = 44100.0;

    std::array<Biquad, 6> filtersL, filtersR;
    DelayLine delayL, delayR, modDelayL, modDelayR, grainBufL, grainBufR, sliceBufL, sliceBufR;
    std::array<DelayLine, 4> combL, combR;
    std::array<float, 4> combFilterStateL {}, combFilterStateR {};
    std::array<DelayLine, 2> apL, apR;

    float env = 0.0f;
    std::array<float, 4> envBands {};
    int holdCounter = 0;
    float lfoPhase = 0.0f, ringPhase = 0.0f, grainPhase = 0.0f;
    int crushCounter = 0;
    float crushHoldL = 0.0f, crushHoldR = 0.0f;
    int slicePhase = 0;
    float tapeStopRate = 1.0f;
    int lastZeroCrossSample = 0, sampleCounter = 0;
    float prevTunerSample = 0.0f, smoothedFreq = 0.0f;
    float smoothDelayL = 0.0f, smoothDelayR = 0.0f;

    std::atomic<float> meterPeakL { 0.0f }, meterPeakR { 0.0f };
    std::atomic<float> meterRmsL { 0.0f }, meterRmsR { 0.0f };
    std::atomic<float> meterLufs { -60.0f }, meterCorr { 0.0f };
    std::atomic<float> gainReductionDb { 0.0f }, detectedFreq { 0.0f };
    std::array<std::atomic<float>, 4> bandLevels {};
};

//  ---- Custom Editor UI --------------------------------------------------------------------------

class CoreEffectEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CoreEffectEditor(CoreEffectProcessor& p)
        : juce::AudioProcessorEditor(&p), proc(p)
    {
        const auto& spec = proc.getSpec();
        const int count = spec.numParams;
        for (int i = 0; i < count; ++i)
        {
            const auto& pd = spec.params[static_cast<size_t>(i)];
            auto knob = std::make_unique<juce::Slider>();
            knob->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            knob->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            knob->setRange(pd.minVal, pd.maxVal, (pd.maxVal - pd.minVal) <= 5.0f ? 0.01 : 0.1);
            knob->setDoubleClickReturnValue(true, pd.defVal);
            knob->setValue(proc.getParamValue(i), juce::dontSendNotification);
            knob->setColour(juce::Slider::rotarySliderFillColourId, accent);
            knob->setColour(juce::Slider::rotarySliderOutlineColourId, lineColour);
            knob->setColour(juce::Slider::thumbColourId, textColour);

            auto* param = dynamic_cast<juce::AudioParameterFloat*>(proc.getParameters()[i]);
            knob->onValueChange = [this, param, i]
            {
                if (param != nullptr)
                    param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(knobs[static_cast<size_t>(i)]->getValue())));
                updateValueLabel(i);
            };
            addAndMakeVisible(*knob);
            knobs.push_back(std::move(knob));

            auto nameLbl = std::make_unique<juce::Label>();
            nameLbl->setText(pd.name, juce::dontSendNotification);
            nameLbl->setJustificationType(juce::Justification::centred);
            nameLbl->setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
            nameLbl->setColour(juce::Label::textColourId, textColour);
            addAndMakeVisible(*nameLbl);
            nameLabels.push_back(std::move(nameLbl));

            auto valLbl = std::make_unique<juce::Label>();
            valLbl->setJustificationType(juce::Justification::centred);
            valLbl->setFont(juce::Font(juce::FontOptions(10.5f)));
            valLbl->setColour(juce::Label::textColourId, dimText);
            addAndMakeVisible(*valLbl);
            valLabels.push_back(std::move(valLbl));
            updateValueLabel(i);
        }

        const int cols = std::max(2, std::min(3, count));
        const int rows = (count + cols - 1) / cols;
        setSize(std::max(380, cols * 126 + 32), 92 + rows * 102 + 52);
        startTimerHz(20);
    }

    ~CoreEffectEditor() override { stopTimer(); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(background);

        const auto& spec = proc.getSpec();
        auto header = juce::Rectangle<int>(0, 0, getWidth(), 56);
        g.setColour(panel);
        g.fillRect(header);
        g.setColour(accent);
        g.fillRect(0, 0, getWidth(), 3);
        g.setColour(lineColour);
        g.drawHorizontalLine(55, 0.0f, static_cast<float>(getWidth()));

        // Badge
        g.setColour(accent.withAlpha(0.18f));
        g.fillRoundedRectangle(14.0f, 10.0f, 92.0f, 16.0f, 3.0f);
        g.setColour(accent);
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.drawText("CORE EFFECT", 14, 10, 92, 16, juce::Justification::centred);

        g.setColour(dimText);
        g.setFont(juce::Font(juce::FontOptions(10.5f)));
        g.drawText(spec.info.category, 114, 10, getWidth() - 128, 16, juce::Justification::centredLeft);

        g.setColour(textColour);
        g.setFont(juce::Font(juce::FontOptions(15.0f, juce::Font::bold)));
        g.drawText(spec.info.name, 14, 28, getWidth() - 28, 22, juce::Justification::centredLeft);

        // Summary line
        g.setColour(dimText);
        g.setFont(juce::Font(juce::FontOptions(10.5f)));
        g.drawText(spec.info.summary, 14, 62, getWidth() - 28, 18, juce::Justification::centredLeft, true);

        // Bottom live telemetry strip
        const int stripY = getHeight() - 42;
        g.setColour(panel);
        g.fillRect(0, stripY, getWidth(), 42);
        g.setColour(lineColour);
        g.drawHorizontalLine(stripY, 0.0f, static_cast<float>(getWidth()));

        const float pkL = clampF(proc.getMeterPeakL(), 0.0f, 1.5f);
        const float pkR = clampF(proc.getMeterPeakR(), 0.0f, 1.5f);
        const int barX = 14;
        const int barW = getWidth() - 200;

        g.setColour(dimText);
        g.setFont(juce::Font(juce::FontOptions(9.5f)));
        g.drawText("OUT", barX, stripY + 4, 28, 14, juce::Justification::centredLeft);

        auto drawHBar = [&](int y, float lvl, juce::Colour col)
        {
            g.setColour(background.darker(0.3f));
            g.fillRect(barX + 30, y, barW, 6);
            const int fillW = static_cast<int>(clampF(lvl, 0.0f, 1.0f) * static_cast<float>(barW));
            g.setColour(col);
            g.fillRect(barX + 30, y, fillW, 6);
        };
        drawHBar(stripY + 12, pkL, pkL > 0.98f ? juce::Colour::fromRGB(224, 60, 40) : accent);
        drawHBar(stripY + 22, pkR, pkR > 0.98f ? juce::Colour::fromRGB(224, 60, 40) : accent);

        const float gr = proc.getGainReductionDb();
        const float lufs = proc.getMeterLufs();
        const float freq = proc.getDetectedFreq();
        juce::String readout;
        if (proc.getSpec().kind == EffectKind::tuner)
        {
            if (freq > 40.0f)
            {
                const double midi = 69.0 + 12.0 * std::log2(static_cast<double>(freq) / 440.0);
                const int noteIdx = (static_cast<int>(std::round(midi)) % 12 + 12) % 12;
                static const char* names[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
                const double cents = (midi - std::round(midi)) * 100.0;
                readout = juce::String(names[noteIdx]) + "  " + juce::String(freq, 1) + " Hz  "
                    + (cents >= 0.0 ? "+" : "") + juce::String(cents, 0) + "ct";
            }
            else
            {
                readout = "Tuner: -- Hz";
            }
        }
        else if (gr > 0.05f)
        {
            readout = "GR -" + juce::String(gr, 1) + " dB  |  " + juce::String(lufs, 1) + " LUFS";
        }
        else
        {
            readout = juce::String(lufs, 1) + " LUFS  |  Corr " + juce::String(proc.getMeterCorr(), 2);
        }

        g.setColour(textColour);
        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        g.drawText(readout, getWidth() - 166, stripY + 10, 152, 22, juce::Justification::centredRight);
    }

    void resized() override
    {
        const int count = static_cast<int>(knobs.size());
        const int cols = std::max(2, std::min(3, count));
        const int cellW = (getWidth() - 32) / cols;
        const int topY = 86;
        for (int i = 0; i < count; ++i)
        {
            const int c = i % cols;
            const int r = i / cols;
            const int x = 16 + c * cellW;
            const int y = topY + r * 102;
            nameLabels[static_cast<size_t>(i)]->setBounds(x, y, cellW, 18);
            knobs[static_cast<size_t>(i)]->setBounds(x + (cellW - 60) / 2, y + 18, 60, 60);
            valLabels[static_cast<size_t>(i)]->setBounds(x, y + 78, cellW, 18);
        }
    }

private:
    void timerCallback() override
    {
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            if (!knobs[i]->isMouseButtonDown())
            {
                const float v = proc.getParamValue(static_cast<int>(i));
                if (!floatsEqual(v, static_cast<float>(knobs[i]->getValue())))
                {
                    knobs[i]->setValue(v, juce::dontSendNotification);
                    updateValueLabel(static_cast<int>(i));
                }
            }
        }
        repaint(0, getHeight() - 42, getWidth(), 42);
    }

    void updateValueLabel(int i)
    {
        const auto& pd = proc.getSpec().params[static_cast<size_t>(i)];
        const double v = knobs[static_cast<size_t>(i)]->getValue();
        const int decimals = (pd.maxVal - pd.minVal) <= 5.0f ? 2 : 1;
        juce::String text = juce::String(v, decimals);
        if (pd.unit[0] != '\0')
            text << " " << pd.unit;
        valLabels[static_cast<size_t>(i)]->setText(text, juce::dontSendNotification);
    }

    CoreEffectProcessor& proc;
    std::vector<std::unique_ptr<juce::Slider>> knobs;
    std::vector<std::unique_ptr<juce::Label>> nameLabels;
    std::vector<std::unique_ptr<juce::Label>> valLabels;
};

juce::AudioProcessorEditor* CoreEffectProcessor::createEditor()
{
    return new CoreEffectEditor(*this);
}
} // namespace

//  ---- Public API --------------------------------------------------------------------------------

static const CoreEffectInfo kFluxRackInfo {
    "core_fluxrack",
    "FluxRack",
    "Multi-Effects",
    "8-module serial multi-FX (grain, phaser, drive/ring, delay, reverb, flange, mod, echo).",
    0x464B0505
};

static const CoreEffectInfo kMixerCoreInfo {
    "core_mixercore",
    "MixerCore",
    "Imaging, Metering & Utilities",
    "Live audio patch bay: detects engine lane inputs, merges selected sources, and sends to any lane.",
    0x464B0506
};

static const CoreEffectInfo kStemAnalyzerInfo {
    "core_stem_analyzer",
    "StemAnalyzer",
    "Imaging, Metering & Utilities",
    "Analyzes lane audio into 5 stems (Drums, Bass, Vocal, Melody, Other) with solo audition and WAV export.",
    0x464B0507
};

static const CoreEffectInfo kMasterRackInfo {
    "core_masterrack",
    "MasterRack",
    "Multi-Effects",
    "7-stage mastering chain: Filtering EQ, Tape Saturation, Glue Comp, Dynamic Multiband, Mid-Side EQ, Brickwall Limiter, and Metering.",
    0x464B0509
};

static const CoreEffectInfo kStemDJMixerInfo {
    "core_stem_djmixer",
    "StemDJMixer",
    "Multi-Effects",
    "Real-time 5-stem DJ mixer (Drums, Bass, Vocal, Melody, Other) with kill/solo faders and quick macros.",
    0x464B0508
};


// =============================================================================
// Core MIDI Effects (MIDI FX category)
// =============================================================================
enum class MidiFxKind { Arpeggiator, Chord, Transpose, Scale, Humanize, Echo };

struct MidiFxSpec
{
    CoreEffectInfo info;
    MidiFxKind kind;
};

static const MidiFxSpec kMidiFxSpecs[] = {
    { { "midi-arpeggiator", "MIDI Arpeggiator", "MIDI FX",
        "Tempo-synced arpeggiator (Up, Down, Up/Down, Random) with octaves and gate.", 0x464B0601 }, MidiFxKind::Arpeggiator },
    { { "midi-chord", "MIDI Chord Trigger", "MIDI FX",
        "Expands incoming notes into chords (Major, Minor, Maj7, Min7, Sus4, Power, Octaves).", 0x464B0602 }, MidiFxKind::Chord },
    { { "midi-transpose", "MIDI Transpose", "MIDI FX",
        "Shifts pitch by semitones/octaves and adjusts velocity offset and range.", 0x464B0603 }, MidiFxKind::Transpose },
    { { "midi-scale", "MIDI Scale Quantize", "MIDI FX",
        "Snaps incoming MIDI notes to a selected musical root and scale.", 0x464B0604 }, MidiFxKind::Scale },
    { { "midi-humanize", "MIDI Humanizer", "MIDI FX",
        "Adds natural velocity variation and probability gating to incoming MIDI notes.", 0x464B0605 }, MidiFxKind::Humanize },
    { { "midi-echo", "MIDI Note Echo", "MIDI FX",
        "Generates decaying tempo-synced MIDI note repeats with optional pitch shift.", 0x464B0606 }, MidiFxKind::Echo },
};

static const MidiFxSpec* findMidiFxSpec(const juce::String& nameOrId)
{
    for (const auto& s : kMidiFxSpecs)
        if (nameOrId.equalsIgnoreCase(s.info.id) || nameOrId.equalsIgnoreCase(s.info.name))
            return &s;
    return nullptr;
}

class CoreMidiFxProcessor final : public juce::AudioPluginInstance
{
public:
    explicit CoreMidiFxProcessor(const MidiFxSpec& specIn)
        : juce::AudioPluginInstance(BusesProperties()
            .withInput("Input", juce::AudioChannelSet::stereo(), true)
            .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          spec(specIn)
    {
        auto addP = [this](const char* id, const char* nm, float mn, float mx, float def) -> juce::AudioParameterFloat*
        {
            auto* p = new juce::AudioParameterFloat(juce::ParameterID(id, 1), nm,
                juce::NormalisableRange<float>(mn, mx), def);
            juce::AudioProcessor::addParameter(p);
            return p;
        };

        switch (spec.kind)
        {
            case MidiFxKind::Arpeggiator:
                p0 = addP("rate",    "Rate (0=1/4..3=1/32)", 0.0f, 3.0f, 2.0f);
                p1 = addP("mode",    "Mode (0=Up 1=Dn 2=UD 3=Rnd)", 0.0f, 3.0f, 0.0f);
                p2 = addP("octaves", "Octaves", 1.0f, 4.0f, 2.0f);
                p3 = addP("gate",    "Gate %", 10.0f, 100.0f, 70.0f);
                break;
            case MidiFxKind::Chord:
                p0 = addP("chord",   "Chord (0=Maj 1=Min 2=M7 3=m7 4=Sus4 5=5th 6=Oct)", 0.0f, 6.0f, 0.0f);
                p1 = addP("vel",     "Extra Vel %", 20.0f, 120.0f, 85.0f);
                break;
            case MidiFxKind::Transpose:
                p0 = addP("semi",    "Semitones", -24.0f, 24.0f, 0.0f);
                p1 = addP("oct",     "Octaves", -2.0f, 2.0f, 0.0f);
                p2 = addP("velOff",  "Vel Offset", -64.0f, 64.0f, 0.0f);
                p3 = addP("velMin",  "Vel Min", 1.0f, 127.0f, 1.0f);
                break;
            case MidiFxKind::Scale:
                p0 = addP("root",    "Root (0=C..11=B)", 0.0f, 11.0f, 0.0f);
                p1 = addP("scale",   "Scale (0=Maj 1=Min 2=Dor 3=PentM 4=Pentm 5=Blues)", 0.0f, 5.0f, 1.0f);
                break;
            case MidiFxKind::Humanize:
                p0 = addP("velVar",  "Velocity Var %", 0.0f, 50.0f, 18.0f);
                p1 = addP("prob",    "Note Prob %", 10.0f, 100.0f, 100.0f);
                break;
            case MidiFxKind::Echo:
                p0 = addP("delay",   "Delay (beats)", 0.25f, 2.0f, 0.5f);
                p1 = addP("repeats", "Repeats", 1.0f, 8.0f, 3.0f);
                p2 = addP("decay",   "Vel Decay %", 20.0f, 95.0f, 68.0f);
                p3 = addP("shift",   "Pitch Shift", -12.0f, 12.0f, 0.0f);
                break;
        }
        heldNotes.reserve(32);
        pendingEchoes.reserve(64);
    }

    const juce::String getName() const override { return spec.info.name; }
    void fillInPluginDescription(juce::PluginDescription& d) const override { d = makeCoreEffectDescription(spec.info); }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return true; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void prepareToPlay(double sr, int) override
    {
        sampleRateHz = juce::jmax(8000.0, sr);
        heldNotes.clear();
        pendingEchoes.clear();
        arpPhaseSamples = 0.0;
        arpStep = 0;
        arpActiveNote = -1;
        arpActiveCh = 1;
        arpSamplesLeft = 0;
    }

    void releaseResources() override
    {
        heldNotes.clear();
        pendingEchoes.clear();
    }

    void getStateInformation(juce::MemoryBlock& dest) override
    {
        juce::XmlElement xml("CoreMidiFx");
        xml.setAttribute("id", spec.info.id);
        for (auto* p : getParameters())
            xml.setAttribute(p->getName(32).retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_"), p->getValue());
        copyXmlToBinary(xml, dest);
    }

    void setStateInformation(const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary(data, size))
            for (auto* p : getParameters())
            {
                const auto key = p->getName(32).retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
                if (xml->hasAttribute(key))
                    p->setValue(static_cast<float>(xml->getDoubleAttribute(key, p->getValue())));
            }
    }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        const int numSamples = buffer.getNumSamples();
        double bpm = 120.0;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm())
                    bpm = juce::jlimit(30.0, 300.0, *b);

        outMidi.clear();
        switch (spec.kind)
        {
            case MidiFxKind::Transpose: processTranspose(midi); break;
            case MidiFxKind::Scale:     processScale(midi);     break;
            case MidiFxKind::Chord:     processChord(midi);     break;
            case MidiFxKind::Humanize:  processHumanize(midi);  break;
            case MidiFxKind::Echo:      processEcho(midi, numSamples, bpm); break;
            case MidiFxKind::Arpeggiator: processArp(midi, numSamples, bpm); break;
        }
        midi.swapWith(outMidi);
    }

private:
    struct HeldNote { int note = 60; int vel = 100; int ch = 1; };
    struct EchoEvt { double samplesUntil = 0.0; int note = 60; int vel = 100; int ch = 1; bool isOn = true; };

    static int quantizeNoteToScale(int note, int root, int scaleIdx)
    {
        static constexpr int kScales[6][12] = {
            { 0, 2, 4, 5, 7, 9, 11, 12, 12, 12, 12, 12 }, // Major
            { 0, 2, 3, 5, 7, 8, 10, 12, 12, 12, 12, 12 }, // Minor
            { 0, 2, 3, 5, 7, 9, 10, 12, 12, 12, 12, 12 }, // Dorian
            { 0, 2, 4, 7, 9, 12, 12, 12, 12, 12, 12, 12 }, // Pent Major
            { 0, 3, 5, 7, 10, 12, 12, 12, 12, 12, 12, 12 }, // Pent Minor
            { 0, 3, 5, 6, 7, 10, 12, 12, 12, 12, 12, 12 }, // Blues
        };
        const int s = juce::jlimit(0, 5, scaleIdx);
        const int n = juce::jlimit(0, 127, note);
        const int rel = ((n - root) % 12 + 12) % 12;
        const int base = n - rel;
        int best = 0;
        int bestDist = 99;
        for (int i = 0; i < 12; ++i)
        {
            const int d = std::abs(kScales[s][i] - rel);
            if (d < bestDist) { bestDist = d; best = kScales[s][i]; }
        }
        return juce::jlimit(0, 127, base + best);
    }

    void processTranspose(const juce::MidiBuffer& in)
    {
        const int shift = static_cast<int>(std::round(p0->get())) + static_cast<int>(std::round(p1->get())) * 12;
        const int velOff = static_cast<int>(std::round(p2->get()));
        const int velMin = static_cast<int>(std::round(p3->get()));
        for (const auto meta : in)
        {
            auto msg = meta.getMessage();
            if (msg.isNoteOnOrOff())
            {
                const int nn = juce::jlimit(0, 127, msg.getNoteNumber() + shift);
                if (msg.isNoteOn() && msg.getVelocity() > 0)
                {
                    const int v = juce::jlimit(velMin, 127, msg.getVelocity() + velOff);
                    outMidi.addEvent(juce::MidiMessage::noteOn(msg.getChannel(), nn, static_cast<juce::uint8>(v)), meta.samplePosition);
                }
                else
                {
                    outMidi.addEvent(juce::MidiMessage::noteOff(msg.getChannel(), nn), meta.samplePosition);
                }
            }
            else
            {
                outMidi.addEvent(msg, meta.samplePosition);
            }
        }
    }

    void processScale(const juce::MidiBuffer& in)
    {
        const int root = static_cast<int>(std::round(p0->get()));
        const int sc = static_cast<int>(std::round(p1->get()));
        for (const auto meta : in)
        {
            auto msg = meta.getMessage();
            if (msg.isNoteOnOrOff())
            {
                const int qn = quantizeNoteToScale(msg.getNoteNumber(), root, sc);
                if (msg.isNoteOn() && msg.getVelocity() > 0)
                    outMidi.addEvent(juce::MidiMessage::noteOn(msg.getChannel(), qn, msg.getVelocity()), meta.samplePosition);
                else
                    outMidi.addEvent(juce::MidiMessage::noteOff(msg.getChannel(), qn), meta.samplePosition);
            }
            else
            {
                outMidi.addEvent(msg, meta.samplePosition);
            }
        }
    }

    void processChord(const juce::MidiBuffer& in)
    {
        static constexpr int kChords[7][4] = {
            { 0, 4, 7, -1 },  // Maj
            { 0, 3, 7, -1 },  // Min
            { 0, 4, 7, 11 },  // Maj7
            { 0, 3, 7, 10 },  // Min7
            { 0, 5, 7, -1 },  // Sus4
            { 0, 7, 12, -1 }, // Power
            { 0, 12, -1, -1 } // Oct
        };
        const int ci = juce::jlimit(0, 6, static_cast<int>(std::round(p0->get())));
        const float extraVelScale = p1->get() * 0.01f;
        for (const auto meta : in)
        {
            auto msg = meta.getMessage();
            if (msg.isNoteOnOrOff())
            {
                const bool isOn = msg.isNoteOn() && msg.getVelocity() > 0;
                for (int k = 0; k < 4; ++k)
                {
                    if (kChords[ci][k] < 0) continue;
                    const int nn = juce::jlimit(0, 127, msg.getNoteNumber() + kChords[ci][k]);
                    if (isOn)
                    {
                        const int v = (k == 0) ? msg.getVelocity()
                                               : juce::jlimit(1, 127, static_cast<int>(std::round(msg.getVelocity() * extraVelScale)));
                        outMidi.addEvent(juce::MidiMessage::noteOn(msg.getChannel(), nn, static_cast<juce::uint8>(v)), meta.samplePosition);
                    }
                    else
                    {
                        outMidi.addEvent(juce::MidiMessage::noteOff(msg.getChannel(), nn), meta.samplePosition);
                    }
                }
            }
            else
            {
                outMidi.addEvent(msg, meta.samplePosition);
            }
        }
    }

    void processHumanize(const juce::MidiBuffer& in)
    {
        const float varAmt = p0->get() * 0.01f;
        const float prob = p1->get() * 0.01f;
        for (const auto meta : in)
        {
            auto msg = meta.getMessage();
            if (msg.isNoteOn() && msg.getVelocity() > 0)
            {
                if (rng.nextFloat() > prob)
                {
                    droppedNotes[static_cast<size_t>(juce::jlimit(0, 127, msg.getNoteNumber()))] = true;
                    continue;
                }
                const float r = (rng.nextFloat() * 2.0f - 1.0f) * varAmt * 127.0f;
                const int v = juce::jlimit(1, 127, static_cast<int>(std::round(msg.getVelocity() + r)));
                outMidi.addEvent(juce::MidiMessage::noteOn(msg.getChannel(), msg.getNoteNumber(), static_cast<juce::uint8>(v)), meta.samplePosition);
            }
            else if (msg.isNoteOff() || (msg.isNoteOn() && msg.getVelocity() == 0))
            {
                const size_t ni = static_cast<size_t>(juce::jlimit(0, 127, msg.getNoteNumber()));
                if (droppedNotes[ni]) { droppedNotes[ni] = false; continue; }
                outMidi.addEvent(msg, meta.samplePosition);
            }
            else
            {
                outMidi.addEvent(msg, meta.samplePosition);
            }
        }
    }

    void processEcho(const juce::MidiBuffer& in, int numSamples, double bpm)
    {
        const double delaySamples = juce::jmax(64.0, (static_cast<double>(p0->get()) * 60.0 / bpm) * sampleRateHz);
        const int repeats = juce::jlimit(1, 8, static_cast<int>(std::round(p1->get())));
        const float decay = p2->get() * 0.01f;
        const int shift = static_cast<int>(std::round(p3->get()));

        for (const auto meta : in)
        {
            auto msg = meta.getMessage();
            outMidi.addEvent(msg, meta.samplePosition);
            if (msg.isNoteOn() && msg.getVelocity() > 0)
            {
                float v = static_cast<float>(msg.getVelocity());
                int n = msg.getNoteNumber();
                for (int r = 1; r <= repeats; ++r)
                {
                    v *= decay;
                    n = juce::jlimit(0, 127, n + shift);
                    if (v < 2.0f) break;
                    const double tOn = static_cast<double>(meta.samplePosition) + delaySamples * r;
                    const double tOff = tOn + delaySamples * 0.5;
                    if (pendingEchoes.size() < 256)
                    {
                        pendingEchoes.push_back({ tOn, n, juce::jlimit(1, 127, static_cast<int>(std::round(v))), msg.getChannel(), true });
                        pendingEchoes.push_back({ tOff, n, 0, msg.getChannel(), false });
                    }
                }
            }
        }

        for (size_t i = 0; i < pendingEchoes.size();)
        {
            auto& ev = pendingEchoes[i];
            if (ev.samplesUntil < static_cast<double>(numSamples))
            {
                const int off = juce::jlimit(0, numSamples - 1, static_cast<int>(std::round(ev.samplesUntil)));
                if (ev.isOn)
                    outMidi.addEvent(juce::MidiMessage::noteOn(ev.ch, ev.note, static_cast<juce::uint8>(ev.vel)), off);
                else
                    outMidi.addEvent(juce::MidiMessage::noteOff(ev.ch, ev.note), off);
                pendingEchoes.erase(pendingEchoes.begin() + static_cast<ptrdiff_t>(i));
            }
            else
            {
                ev.samplesUntil -= static_cast<double>(numSamples);
                ++i;
            }
        }
    }

    void processArp(const juce::MidiBuffer& in, int numSamples, double bpm)
    {
        static constexpr double kRates[4] = { 1.0, 0.5, 0.25, 0.125 }; // 1/4, 1/8, 1/16, 1/32
        const int rIdx = juce::jlimit(0, 3, static_cast<int>(std::round(p0->get())));
        const int mode = juce::jlimit(0, 3, static_cast<int>(std::round(p1->get())));
        const int octaves = juce::jlimit(1, 4, static_cast<int>(std::round(p2->get())));
        const double gate = juce::jlimit(0.1, 1.0, static_cast<double>(p3->get()) * 0.01);
        const double stepSamples = juce::jmax(64.0, (kRates[rIdx] * 60.0 / bpm) * sampleRateHz);

        for (const auto meta : in)
        {
            auto msg = meta.getMessage();
            if (msg.isNoteOn() && msg.getVelocity() > 0)
            {
                const int nn = msg.getNoteNumber();
                bool found = false;
                for (auto& h : heldNotes)
                    if (h.note == nn) { h.vel = msg.getVelocity(); h.ch = msg.getChannel(); found = true; break; }
                if (!found && heldNotes.size() < 32)
                    heldNotes.push_back({ nn, msg.getVelocity(), msg.getChannel() });
                std::sort(heldNotes.begin(), heldNotes.end(),
                          [](const HeldNote& a, const HeldNote& b) { return a.note < b.note; });
            }
            else if (msg.isNoteOff() || (msg.isNoteOn() && msg.getVelocity() == 0))
            {
                const int nn = msg.getNoteNumber();
                heldNotes.erase(std::remove_if(heldNotes.begin(), heldNotes.end(),
                                [nn](const HeldNote& h) { return h.note == nn; }), heldNotes.end());
            }
            else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            {
                heldNotes.clear();
                outMidi.addEvent(msg, meta.samplePosition);
            }
            else
            {
                outMidi.addEvent(msg, meta.samplePosition);
            }
        }

        if (heldNotes.empty())
        {
            if (arpActiveNote >= 0)
            {
                outMidi.addEvent(juce::MidiMessage::noteOff(arpActiveCh, arpActiveNote), 0);
                arpActiveNote = -1;
            }
            arpPhaseSamples = 0.0;
            arpStep = 0;
            arpSamplesLeft = 0;
            return;
        }

        const int totalSteps = juce::jmax(1, static_cast<int>(heldNotes.size()) * octaves);
        for (int s = 0; s < numSamples; ++s)
        {
            if (arpSamplesLeft > 0)
            {
                --arpSamplesLeft;
                if (arpSamplesLeft == 0 && arpActiveNote >= 0)
                {
                    outMidi.addEvent(juce::MidiMessage::noteOff(arpActiveCh, arpActiveNote), s);
                    arpActiveNote = -1;
                }
            }
            if (arpPhaseSamples <= 0.0)
            {
                if (arpActiveNote >= 0)
                {
                    outMidi.addEvent(juce::MidiMessage::noteOff(arpActiveCh, arpActiveNote), s);
                    arpActiveNote = -1;
                }
                int idx = 0;
                if (mode == 0) idx = arpStep % totalSteps;
                else if (mode == 1) idx = (totalSteps - 1) - (arpStep % totalSteps);
                else if (mode == 2)
                {
                    const int cycle = totalSteps > 1 ? (totalSteps * 2 - 2) : 1;
                    const int pos = arpStep % cycle;
                    idx = (pos < totalSteps) ? pos : (cycle - pos);
                }
                else idx = rng.nextInt(totalSteps);

                const int baseIdx = idx % static_cast<int>(heldNotes.size());
                const int oct = idx / static_cast<int>(heldNotes.size());
                const auto& hn = heldNotes[static_cast<size_t>(baseIdx)];
                const int outNote = juce::jlimit(0, 127, hn.note + oct * 12);
                outMidi.addEvent(juce::MidiMessage::noteOn(hn.ch, outNote, static_cast<juce::uint8>(hn.vel)), s);
                arpActiveNote = outNote;
                arpActiveCh = hn.ch;
                arpSamplesLeft = juce::jmax(16, static_cast<int>(stepSamples * gate));
                ++arpStep;
                arpPhaseSamples += stepSamples;
            }
            arpPhaseSamples -= 1.0;
        }
    }

    const MidiFxSpec& spec;
    juce::AudioParameterFloat* p0 = nullptr;
    juce::AudioParameterFloat* p1 = nullptr;
    juce::AudioParameterFloat* p2 = nullptr;
    juce::AudioParameterFloat* p3 = nullptr;
    double sampleRateHz = 44100.0;
    juce::MidiBuffer outMidi;
    juce::Random rng;
    std::vector<HeldNote> heldNotes;
    std::vector<EchoEvt> pendingEchoes;
    std::array<bool, 128> droppedNotes {};
    double arpPhaseSamples = 0.0;
    int arpStep = 0;
    int arpActiveNote = -1;
    int arpActiveCh = 1;
    int arpSamplesLeft = 0;
};

const std::vector<CoreEffectInfo>& getCoreEffectCatalog()
{
    static const std::vector<CoreEffectInfo> catalog = []
    {
        std::vector<CoreEffectInfo> list;
        const auto& specs = getEffectSpecs();
        list.reserve(specs.size() + 4);
        for (const auto& s : specs)
            list.push_back(s.info);
        list.push_back(kFluxRackInfo);
        list.push_back(kMixerCoreInfo);
        list.push_back(kStemAnalyzerInfo);
        list.push_back(kStemDJMixerInfo);
        list.push_back(kMasterRackInfo);
        for (const auto& mf : kMidiFxSpecs)
            list.push_back(mf.info);
        return list;
    }();
    return catalog;
}

const std::vector<const char*>& getCoreEffectCategories()
{
    static const std::vector<const char*> cats {
        "EQ & Dynamics",
        "Reverb & Delay",
        "Modulation",
        "Distortion & Filters",
        "Multi-Effects",
        "Amps, Pedals & Pitch",
        "Imaging, Metering & Utilities",
        "MIDI FX"
    };
    return cats;
}

const CoreEffectInfo* findCoreEffect(const juce::String& nameOrId)
{
    if (nameOrId.equalsIgnoreCase(kFluxRackInfo.id) || nameOrId.equalsIgnoreCase(kFluxRackInfo.name))
        return &kFluxRackInfo;
    if (nameOrId.equalsIgnoreCase(kMixerCoreInfo.id) || nameOrId.equalsIgnoreCase(kMixerCoreInfo.name))
        return &kMixerCoreInfo;
    if (nameOrId.equalsIgnoreCase(kStemAnalyzerInfo.id) || nameOrId.equalsIgnoreCase(kStemAnalyzerInfo.name))
        return &kStemAnalyzerInfo;
    if (nameOrId.equalsIgnoreCase(kStemDJMixerInfo.id) || nameOrId.equalsIgnoreCase(kStemDJMixerInfo.name))
        return &kStemDJMixerInfo;
    if (nameOrId.equalsIgnoreCase(kMasterRackInfo.id) || nameOrId.equalsIgnoreCase(kMasterRackInfo.name))
        return &kMasterRackInfo;
    if (const auto* mf = findMidiFxSpec(nameOrId))
        return &mf->info;
    if (const auto* s = findSpec(nameOrId))
        return &s->info;
    return nullptr;
}

bool isCoreEffectDescription(const juce::PluginDescription& desc)
{
    return desc.pluginFormatName == coreEffectFormatName;
}

juce::PluginDescription makeCoreEffectDescription(const CoreEffectInfo& info)
{
    juce::PluginDescription desc;
    desc.name = info.name;
    desc.descriptiveName = info.summary;
    desc.pluginFormatName = coreEffectFormatName;
    desc.category = info.category;
    desc.manufacturerName = coreEffectManufacturer;
    desc.version = "1.0.0";
    desc.fileOrIdentifier = info.id;
    desc.uniqueId = info.uniqueId;
    desc.deprecatedUid = info.uniqueId;
    desc.isInstrument = false;
    desc.numInputChannels = 2;
    desc.numOutputChannels = 2;
    return desc;
}

std::unique_ptr<juce::AudioPluginInstance> createCoreEffectInstance(const juce::String& nameOrId)
{
    if (nameOrId.equalsIgnoreCase(kFluxRackInfo.id) || nameOrId.equalsIgnoreCase(kFluxRackInfo.name))
        return std::make_unique<fluxrack::FluxRackAudioProcessor>();
    if (nameOrId.equalsIgnoreCase(kMixerCoreInfo.id) || nameOrId.equalsIgnoreCase(kMixerCoreInfo.name))
        return std::make_unique<mixercore::MixerCoreAudioProcessor>();
    if (nameOrId.equalsIgnoreCase(kStemAnalyzerInfo.id) || nameOrId.equalsIgnoreCase(kStemAnalyzerInfo.name))
        return std::make_unique<stems::StemAnalyzerAudioProcessor>();
    if (nameOrId.equalsIgnoreCase(kStemDJMixerInfo.id) || nameOrId.equalsIgnoreCase(kStemDJMixerInfo.name))
        return std::make_unique<stems::StemDJMixerAudioProcessor>();
    if (nameOrId.equalsIgnoreCase(kMasterRackInfo.id) || nameOrId.equalsIgnoreCase(kMasterRackInfo.name))
        return std::make_unique<masterrack::MasterRackAudioProcessor>();
    if (const auto* mf = findMidiFxSpec(nameOrId))
        return std::make_unique<CoreMidiFxProcessor>(*mf);
    if (const auto* s = findSpec(nameOrId))
        return std::make_unique<CoreEffectProcessor>(*s);
    return nullptr;
}
} // namespace studio
