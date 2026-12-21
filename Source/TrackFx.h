#pragma once

//  TrackFx.h
//
//  Highpass / lowpass filters, 8-band graphic EQ, saturation, 4-band compressor,
//  echo and reverb, one set per track.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

namespace fx
{
constexpr int kEqBands = 8;
constexpr int kCompBands = 4;
constexpr int kCrossovers = kCompBands - 1;

constexpr float kMinFreq = 20.0f;
constexpr float kMaxFreq = 20000.0f;
constexpr float kMaxEqGain = 18.0f;

enum class BandType { LowShelf, Peak, HighShelf };

inline BandType eqBandType(int band)
{
    return band == 0 ? BandType::LowShelf : (band == kEqBands - 1 ? BandType::HighShelf : BandType::Peak);
}

struct FilterSettings
{
    bool on = false;
    float freq = 80.0f;
    float q = 0.707f;
};

struct EqBand
{
    float freq = 1000.0f;
    float gain = 0.0f;      // dB
    float q = 1.0f;
};

struct CompBand
{
    float threshold = -20.0f;   // dB
    float ratio = 2.0f;         // x:1
    float attack = 10.0f;       // ms
    float release = 120.0f;     // ms
    float makeup = 0.0f;        // dB
    bool bypass = false;
};

struct SatSettings
{
    bool on = false;
    float drive = 6.0f;
    float warmth = 0.0f;
    float tone = 12000.0f;
    float mix = 100.0f;
    float output = 0.0f;
};

struct EchoSettings
{
    bool on = false;
    bool sync = true;
    float timeMs = 350.0f;
    int lines = 3;
    float feedback = 40.0f;
    float tone = 6000.0f;
    bool pingPong = true;
    float mix = 30.0f;
};

struct ReverbSettings
{
    bool on = false;
    float size = 50.0f;
    float damping = 50.0f;
    float preDelay = 10.0f;
    float width = 100.0f;
    float mix = 25.0f;
};

struct DelaySettings
{
    bool on = false;
    float timeMs = 300.0f;      // 1 .. 2000 ms
    float feedback = 35.0f;     // 0 .. 95 %
    float mix = 25.0f;          // 0 .. 100 %
};

struct PhaserSettings
{
    bool on = false;
    float rateHz = 0.6f;        // 0.05 .. 10 Hz
    float depth = 60.0f;        // 0 .. 100 %
    float feedback = 35.0f;     // 0 .. 90 %
    float mix = 40.0f;          // 0 .. 100 %
};

struct ChorusSettings
{
    bool on = false;
    float rateHz = 0.8f;        // 0.05 .. 8 Hz
    float depth = 50.0f;        // 0 .. 100 %
    float mix = 35.0f;          // 0 .. 100 %
};

struct FlangerSettings
{
    bool on = false;
    float rateHz = 0.35f;       // 0.05 .. 8 Hz
    float depth = 65.0f;        // 0 .. 100 %
    float feedback = 40.0f;     // 0 .. 90 %
    float mix = 35.0f;          // 0 .. 100 %
};

struct TrackFxSettings
{
    bool eqOn = true;
    bool compOn = false;
    bool mono = false;          // fold the track's output to mono (after all effects)
    float pan = 0.0f;           // -1 = left, 0 = centre, +1 = right (constant power; centre leaves the sound untouched)
    float width = 1.0f;         // 0.0 = mono, 1.0 = normal stereo, 2.0 = extra wide
    FilterSettings hpf { false, 80.0f, 0.707f };
    FilterSettings lpf { false, 12000.0f, 0.707f };
    std::array<EqBand, kEqBands> eq;
    std::array<float, kCrossovers> crossover { 120.0f, 1000.0f, 6000.0f };
    std::array<CompBand, kCompBands> comp;
    SatSettings sat;
    EchoSettings echo;
    ReverbSettings reverb;
    DelaySettings delay;
    PhaserSettings phaser;
    ChorusSettings chorus;
    FlangerSettings flanger;

    TrackFxSettings() { resetEq(); }

    void resetFilters()
    {
        hpf = { false, 80.0f, 0.707f };
        lpf = { false, 12000.0f, 0.707f };
    }

    void resetEq()
    {
        const std::array<float, kEqBands> freqs { 60.0f, 150.0f, 350.0f, 800.0f, 1800.0f, 4000.0f, 8000.0f, 12000.0f };
        for (int i = 0; i < kEqBands; ++i)
        {
            eq[static_cast<size_t>(i)].freq = freqs[static_cast<size_t>(i)];
            eq[static_cast<size_t>(i)].gain = 0.0f;
            eq[static_cast<size_t>(i)].q = eqBandType(i) == BandType::Peak ? 1.0f : 0.707f;
        }
    }

    void resetComp()
    {
        compOn = false;
        crossover = { 120.0f, 1000.0f, 6000.0f };
        for (auto& band : comp)
            band = CompBand();
    }

    bool monoActive() const { return mono; }
    bool panActive() const { return std::abs(pan) > 0.001f; }
    bool widthActive() const { return std::abs(width - 1.0f) > 0.005f; }
    bool hpfActive() const { return hpf.on; }
    bool lpfActive() const { return lpf.on; }

    bool eqActive() const
    {
        if (!eqOn)
            return false;
        for (const auto& band : eq)
            if (std::fabs(band.gain) >= 0.05f)
                return true;
        return false;
    }

    void resetEffects()
    {
        sat = SatSettings();
        echo = EchoSettings();
        reverb = ReverbSettings();
        delay = DelaySettings();
        phaser = PhaserSettings();
        chorus = ChorusSettings();
        flanger = FlangerSettings();
    }

    bool compActive() const { return compOn; }
    bool satActive() const { return sat.on; }
    bool delayActive() const { return delay.on; }
    bool phaserActive() const { return phaser.on; }
    bool chorusActive() const { return chorus.on; }
    bool flangerActive() const { return flanger.on; }
    bool echoActive() const { return echo.on; }
    bool reverbActive() const { return reverb.on; }

    void sanitize()
    {
        hpf.freq = std::clamp(hpf.freq, kMinFreq, kMaxFreq);
        hpf.q = std::clamp(hpf.q, 0.3f, 10.0f);
        lpf.freq = std::clamp(lpf.freq, kMinFreq, kMaxFreq);
        lpf.q = std::clamp(lpf.q, 0.3f, 10.0f);
        pan = std::clamp(pan, -1.0f, 1.0f);
        width = std::clamp(width, 0.0f, 2.0f);
        delay.timeMs = std::clamp(delay.timeMs, 1.0f, 2000.0f);
        delay.feedback = std::clamp(delay.feedback, 0.0f, 95.0f);
        delay.mix = std::clamp(delay.mix, 0.0f, 100.0f);
        phaser.rateHz = std::clamp(phaser.rateHz, 0.05f, 10.0f);
        phaser.depth = std::clamp(phaser.depth, 0.0f, 100.0f);
        phaser.feedback = std::clamp(phaser.feedback, 0.0f, 90.0f);
        phaser.mix = std::clamp(phaser.mix, 0.0f, 100.0f);
        chorus.rateHz = std::clamp(chorus.rateHz, 0.05f, 8.0f);
        chorus.depth = std::clamp(chorus.depth, 0.0f, 100.0f);
        chorus.mix = std::clamp(chorus.mix, 0.0f, 100.0f);
        flanger.rateHz = std::clamp(flanger.rateHz, 0.05f, 8.0f);
        flanger.depth = std::clamp(flanger.depth, 0.0f, 100.0f);
        flanger.feedback = std::clamp(flanger.feedback, 0.0f, 90.0f);
        flanger.mix = std::clamp(flanger.mix, 0.0f, 100.0f);

        for (auto& band : eq)
        {
            band.freq = std::clamp(band.freq, kMinFreq, kMaxFreq);
            band.gain = std::clamp(band.gain, -kMaxEqGain, kMaxEqGain);
            band.q = std::clamp(band.q, 0.2f, 10.0f);
        }

        float previous = kMinFreq;
        for (auto& f : crossover)
        {
            f = std::clamp(f, std::max(40.0f, previous * 1.2f), 18000.0f);
            previous = f;
        }

        for (auto& band : comp)
        {
            band.threshold = std::clamp(band.threshold, -60.0f, 0.0f);
            band.ratio = std::clamp(band.ratio, 1.0f, 20.0f);
            band.attack = std::clamp(band.attack, 0.5f, 300.0f);
            band.release = std::clamp(band.release, 5.0f, 2000.0f);
            band.makeup = std::clamp(band.makeup, -12.0f, 24.0f);
        }

        sat.drive = std::clamp(sat.drive, 0.0f, 36.0f);
        sat.warmth = std::clamp(sat.warmth, 0.0f, 100.0f);
        sat.tone = std::clamp(sat.tone, 500.0f, 20000.0f);
        sat.mix = std::clamp(sat.mix, 0.0f, 100.0f);
        sat.output = std::clamp(sat.output, -24.0f, 12.0f);

        echo.timeMs = std::clamp(echo.timeMs, 5.0f, 2000.0f);
        echo.lines = std::clamp(echo.lines, 1, 16);
        echo.feedback = std::clamp(echo.feedback, 0.0f, 95.0f);
        echo.tone = std::clamp(echo.tone, 500.0f, 20000.0f);
        echo.mix = std::clamp(echo.mix, 0.0f, 100.0f);

        reverb.size = std::clamp(reverb.size, 0.0f, 100.0f);
        reverb.damping = std::clamp(reverb.damping, 0.0f, 100.0f);
        reverb.preDelay = std::clamp(reverb.preDelay, 0.0f, 150.0f);
        reverb.width = std::clamp(reverb.width, 0.0f, 100.0f);
        reverb.mix = std::clamp(reverb.mix, 0.0f, 100.0f);
    }
};

inline std::string toString(const TrackFxSettings& s)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "5 " << (s.eqOn ? 1 : 0) << ' ' << (s.compOn ? 1 : 0);
    for (const auto& b : s.eq)
        out << ' ' << b.freq << ' ' << b.gain << ' ' << b.q;
    for (const auto f : s.crossover)
        out << ' ' << f;
    for (const auto& b : s.comp)
        out << ' ' << b.threshold << ' ' << b.ratio << ' ' << b.attack << ' ' << b.release << ' ' << b.makeup << ' ' << (b.bypass ? 1 : 0);
    out << ' ' << (s.sat.on ? 1 : 0) << ' ' << s.sat.drive << ' ' << s.sat.warmth << ' ' << s.sat.tone << ' ' << s.sat.mix << ' ' << s.sat.output;
    out << ' ' << (s.echo.on ? 1 : 0) << ' ' << (s.echo.sync ? 1 : 0) << ' ' << s.echo.timeMs << ' ' << s.echo.lines << ' '
        << s.echo.feedback << ' ' << s.echo.tone << ' ' << (s.echo.pingPong ? 1 : 0) << ' ' << s.echo.mix;
    out << ' ' << (s.reverb.on ? 1 : 0) << ' ' << s.reverb.size << ' ' << s.reverb.damping << ' ' << s.reverb.preDelay << ' '
        << s.reverb.width << ' ' << s.reverb.mix;
    out << ' ' << (s.hpf.on ? 1 : 0) << ' ' << s.hpf.freq << ' ' << s.hpf.q
        << ' ' << (s.lpf.on ? 1 : 0) << ' ' << s.lpf.freq << ' ' << s.lpf.q;
    out << ' ' << (s.mono ? 1 : 0);
    out << ' ' << s.pan;
    out << ' ' << s.width;
    out << ' ' << (s.delay.on ? 1 : 0) << ' ' << s.delay.timeMs << ' ' << s.delay.feedback << ' ' << s.delay.mix;
    out << ' ' << (s.phaser.on ? 1 : 0) << ' ' << s.phaser.rateHz << ' ' << s.phaser.depth << ' ' << s.phaser.feedback << ' ' << s.phaser.mix;
    out << ' ' << (s.chorus.on ? 1 : 0) << ' ' << s.chorus.rateHz << ' ' << s.chorus.depth << ' ' << s.chorus.mix;
    out << ' ' << (s.flanger.on ? 1 : 0) << ' ' << s.flanger.rateHz << ' ' << s.flanger.depth << ' ' << s.flanger.feedback << ' ' << s.flanger.mix;
    return out.str();
}

inline bool fromString(const std::string& text, TrackFxSettings& s)
{
    std::istringstream in(text);
    in.imbue(std::locale::classic());

    int version = 0, eqOn = 0, compOn = 0;
    if (!(in >> version >> eqOn >> compOn) || (version < 1 || version > 6))
        return false;

    TrackFxSettings loaded;
    loaded.eqOn = eqOn != 0;
    loaded.compOn = compOn != 0;
    for (auto& b : loaded.eq)
        if (!(in >> b.freq >> b.gain >> b.q))
            return false;
    for (auto& f : loaded.crossover)
        if (!(in >> f))
            return false;
    for (auto& b : loaded.comp)
    {
        int bypass = 0;
        if (!(in >> b.threshold >> b.ratio >> b.attack >> b.release >> b.makeup >> bypass))
            return false;
        b.bypass = bypass != 0;
    }

    if (version >= 2)
    {
        int satOn = 0, echoOn = 0, echoSync = 0, pingPong = 0, reverbOn = 0;
        if (!(in >> satOn >> loaded.sat.drive >> loaded.sat.warmth >> loaded.sat.tone >> loaded.sat.mix >> loaded.sat.output))
            return false;
        if (!(in >> echoOn >> echoSync >> loaded.echo.timeMs >> loaded.echo.lines >> loaded.echo.feedback >> loaded.echo.tone >> pingPong >> loaded.echo.mix))
            return false;
        if (!(in >> reverbOn >> loaded.reverb.size >> loaded.reverb.damping >> loaded.reverb.preDelay >> loaded.reverb.width >> loaded.reverb.mix))
            return false;
        loaded.sat.on = satOn != 0;
        loaded.echo.on = echoOn != 0;
        loaded.echo.sync = echoSync != 0;
        loaded.echo.pingPong = pingPong != 0;
        loaded.reverb.on = reverbOn != 0;
    }

    if (version >= 3)
    {
        int hpfOn = 0, lpfOn = 0;
        if (!(in >> hpfOn >> loaded.hpf.freq >> loaded.hpf.q >> lpfOn >> loaded.lpf.freq >> loaded.lpf.q))
            return false;
        loaded.hpf.on = hpfOn != 0;
        loaded.lpf.on = lpfOn != 0;
    }

    if (version >= 4)
    {
        int monoOn = 0;
        if (!(in >> monoOn))
            return false;
        loaded.mono = monoOn != 0;
    }

    if (version >= 5)
    {
        if (!(in >> loaded.pan))
            return false;
    }

    if (version >= 6)
    {
        int dOn = 0, pOn = 0, cOn = 0, fOn = 0;
        if (!(in >> loaded.width))
            return false;
        if (!(in >> dOn >> loaded.delay.timeMs >> loaded.delay.feedback >> loaded.delay.mix))
            return false;
        if (!(in >> pOn >> loaded.phaser.rateHz >> loaded.phaser.depth >> loaded.phaser.feedback >> loaded.phaser.mix))
            return false;
        if (!(in >> cOn >> loaded.chorus.rateHz >> loaded.chorus.depth >> loaded.chorus.mix))
            return false;
        if (!(in >> fOn >> loaded.flanger.rateHz >> loaded.flanger.depth >> loaded.flanger.feedback >> loaded.flanger.mix))
            return false;
        loaded.delay.on = dOn != 0;
        loaded.phaser.on = pOn != 0;
        loaded.chorus.on = cOn != 0;
        loaded.flanger.on = fOn != 0;
    }

    loaded.sanitize();
    s = loaded;
    return true;
}

struct BiquadCoeffs
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

namespace detail
{
inline BiquadCoeffs normalise(double b0, double b1, double b2, double a0, double a1, double a2)
{
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

inline double clampFreq(double sampleRate, double f)
{
    return std::clamp(f, 5.0, sampleRate * 0.45);
}
}

inline BiquadCoeffs makePeak(double sampleRate, double freq, double gainDb, double q)
{
    const double w0 = 6.283185307179586 * detail::clampFreq(sampleRate, freq) / sampleRate;
    const double A = std::pow(10.0, gainDb / 40.0);
    const double alpha = std::sin(w0) / (2.0 * q);
    const double c = std::cos(w0);
    return detail::normalise(1.0 + alpha * A, -2.0 * c, 1.0 - alpha * A, 1.0 + alpha / A, -2.0 * c, 1.0 - alpha / A);
}

inline BiquadCoeffs makeLowShelf(double sampleRate, double freq, double gainDb, double q)
{
    const double w0 = 6.283185307179586 * detail::clampFreq(sampleRate, freq) / sampleRate;
    const double A = std::pow(10.0, gainDb / 40.0);
    const double alpha = std::sin(w0) / (2.0 * q);
    const double c = std::cos(w0);
    const double t = 2.0 * std::sqrt(A) * alpha;
    return detail::normalise(A * ((A + 1.0) - (A - 1.0) * c + t),
                             2.0 * A * ((A - 1.0) - (A + 1.0) * c),
                             A * ((A + 1.0) - (A - 1.0) * c - t),
                             (A + 1.0) + (A - 1.0) * c + t,
                             -2.0 * ((A - 1.0) + (A + 1.0) * c),
                             (A + 1.0) + (A - 1.0) * c - t);
}

inline BiquadCoeffs makeHighShelf(double sampleRate, double freq, double gainDb, double q)
{
    const double w0 = 6.283185307179586 * detail::clampFreq(sampleRate, freq) / sampleRate;
    const double A = std::pow(10.0, gainDb / 40.0);
    const double alpha = std::sin(w0) / (2.0 * q);
    const double c = std::cos(w0);
    const double t = 2.0 * std::sqrt(A) * alpha;
    return detail::normalise(A * ((A + 1.0) + (A - 1.0) * c + t),
                             -2.0 * A * ((A - 1.0) + (A + 1.0) * c),
                             A * ((A + 1.0) + (A - 1.0) * c - t),
                             (A + 1.0) - (A - 1.0) * c + t,
                             2.0 * ((A - 1.0) - (A + 1.0) * c),
                             (A + 1.0) - (A - 1.0) * c - t);
}

inline BiquadCoeffs makeLowPass(double sampleRate, double freq, double q)
{
    const double w0 = 6.283185307179586 * detail::clampFreq(sampleRate, freq) / sampleRate;
    const double alpha = std::sin(w0) / (2.0 * q);
    const double c = std::cos(w0);
    return detail::normalise((1.0 - c) * 0.5, 1.0 - c, (1.0 - c) * 0.5, 1.0 + alpha, -2.0 * c, 1.0 - alpha);
}

inline BiquadCoeffs makeHighPass(double sampleRate, double freq, double q)
{
    const double w0 = 6.283185307179586 * detail::clampFreq(sampleRate, freq) / sampleRate;
    const double alpha = std::sin(w0) / (2.0 * q);
    const double c = std::cos(w0);
    return detail::normalise((1.0 + c) * 0.5, -(1.0 + c), (1.0 + c) * 0.5, 1.0 + alpha, -2.0 * c, 1.0 - alpha);
}

inline BiquadCoeffs makeAllPass(double sampleRate, double freq, double q)
{
    const double w0 = 6.283185307179586 * detail::clampFreq(sampleRate, freq) / sampleRate;
    const double alpha = std::sin(w0) / (2.0 * q);
    const double c = std::cos(w0);
    return detail::normalise(1.0 - alpha, -2.0 * c, 1.0 + alpha, 1.0 + alpha, -2.0 * c, 1.0 - alpha);
}

inline BiquadCoeffs makeEqBand(int band, const EqBand& b, double sampleRate)
{
    switch (eqBandType(band))
    {
        case BandType::LowShelf:  return makeLowShelf(sampleRate, b.freq, b.gain, b.q);
        case BandType::HighShelf: return makeHighShelf(sampleRate, b.freq, b.gain, b.q);
        default:                  return makePeak(sampleRate, b.freq, b.gain, b.q);
    }
}

inline double magnitudeDb(const BiquadCoeffs& c, double sampleRate, double freq)
{
    const double w = 6.283185307179586 * freq / sampleRate;
    const double cw = std::cos(w), c2w = std::cos(2.0 * w);
    const double num = c.b0 * c.b0 + c.b1 * c.b1 + c.b2 * c.b2 + 2.0 * (c.b0 * c.b1 + c.b1 * c.b2) * cw + 2.0 * c.b0 * c.b2 * c2w;
    const double den = 1.0 + c.a1 * c.a1 + c.a2 * c.a2 + 2.0 * (c.a1 + c.a1 * c.a2) * cw + 2.0 * c.a2 * c2w;
    return 10.0 * std::log10(std::max(1.0e-20, num / std::max(1.0e-20, den)));
}

inline double eqResponseDb(const TrackFxSettings& s, double sampleRate, double freq)
{
    double total = 0.0;
    for (int i = 0; i < kEqBands; ++i)
        if (std::fabs(s.eq[static_cast<size_t>(i)].gain) >= 0.05f)
            total += magnitudeDb(makeEqBand(i, s.eq[static_cast<size_t>(i)], sampleRate), sampleRate, freq);
    return total;
}

inline double filterResponseDb(const TrackFxSettings& s, double sampleRate, double freq)
{
    double total = 0.0;
    if (s.hpf.on)
        total += magnitudeDb(makeHighPass(sampleRate, s.hpf.freq, s.hpf.q), sampleRate, freq);
    if (s.lpf.on)
        total += magnitudeDb(makeLowPass(sampleRate, s.lpf.freq, s.lpf.q), sampleRate, freq);
    return total;
}

struct Biquad
{
    BiquadCoeffs c;
    double z1 = 0.0, z2 = 0.0;

    float process(float x)
    {
        const double in = x;
        const double y = c.b0 * in + z1;
        z1 = c.b1 * in - c.a1 * y + z2;
        z2 = c.b2 * in - c.a2 * y;
        return static_cast<float>(y);
    }

    void reset() { z1 = z2 = 0.0; }
};

class Saturator
{
public:
    static constexpr int kTaps = 31;
    static constexpr int kLatency = kTaps - 1;

    Saturator() { designFilter(); }

    void prepare(double rate)
    {
        sampleRate = rate;
        reset();
    }

    void reset()
    {
        for (auto& c : channels)
        {
            c.upHistory.fill(0.0f);
            c.downHistory.fill(0.0f);
            c.dryHistory.fill(0.0f);
            c.tone.reset();
            c.dcIn = c.dcOut = 0.0;
            c.upPos = c.downPos = c.dryPos = 0;
        }
    }

    void configure(const SatSettings& s)
    {
        settings = s;
        gain = std::pow(10.0f, s.drive / 20.0f);
        bias = s.warmth * 0.01f * 0.6f;
        biasOffset = std::tanh(bias);
        outputGain = std::pow(10.0f, s.output / 20.0f);
        wet = s.mix * 0.01f;
        const auto c = makeLowPass(sampleRate, s.tone, 0.70710678118654752);
        for (auto& ch : channels)
            ch.tone.c = c;
        dcCoef = 1.0 - 6.283185307179586 * 12.0 / sampleRate;
    }

    void process(float* left, float* right, int count)
    {
        run(channels[0], left, count);
        run(channels[1], right, count);
    }

private:
    struct Channel
    {
        std::array<float, 2 * kTaps> upHistory {};
        std::array<float, 2 * kTaps> downHistory {};
        std::array<float, 2 * kTaps> dryHistory {};
        int upPos = 0, downPos = 0, dryPos = 0;
        Biquad tone;
        double dcIn = 0.0, dcOut = 0.0;
    };

    void designFilter()
    {
        const double pi = 3.14159265358979323846;
        const int centre = kTaps / 2;
        std::array<double, kTaps> raw {};
        double sum = 0.0;
        for (int k = 0; k < kTaps; ++k)
        {
            const double n = k - centre;
            const double sinc = n == 0.0 ? 0.5 : std::sin(pi * 0.5 * n) / (pi * n);
            const double window = 0.42 - 0.5 * std::cos(2.0 * pi * k / (kTaps - 1)) + 0.08 * std::cos(4.0 * pi * k / (kTaps - 1));
            raw[static_cast<size_t>(k)] = sinc * window;
            sum += raw[static_cast<size_t>(k)];
        }

        nonZero = 0;
        evenCount = oddCount = 0;
        for (int k = 0; k < kTaps; ++k)
        {
            const float tap = static_cast<float>(raw[static_cast<size_t>(k)] / sum);
            if (std::fabs(tap) < 1.0e-7f)
                continue;
            downTap[static_cast<size_t>(nonZero)] = tap;
            downAge[static_cast<size_t>(nonZero)] = k;
            ++nonZero;
            if (k % 2 == 0)
            {
                evenTap[static_cast<size_t>(evenCount)] = tap;
                evenAge[static_cast<size_t>(evenCount)] = k / 2;
                ++evenCount;
            }
            else
            {
                oddTap[static_cast<size_t>(oddCount)] = tap;
                oddAge[static_cast<size_t>(oddCount)] = k / 2;
                ++oddCount;
            }
        }
    }

    float shape(float x) const
    {
        return std::tanh(gain * x + bias) - biasOffset;
    }

    static void push(std::array<float, 2 * kTaps>& history, int& pos, float value)
    {
        history[static_cast<size_t>(pos)] = value;
        history[static_cast<size_t>(pos + kTaps)] = value;
        pos = pos + 1 == kTaps ? 0 : pos + 1;
    }

    void run(Channel& c, float* data, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            const float dry = data[i];

            push(c.upHistory, c.upPos, dry);
            const float* up = c.upHistory.data() + (c.upPos + kTaps - 1);
            float even = 0.0f, odd = 0.0f;
            for (int j = 0; j < evenCount; ++j)
                even += evenTap[static_cast<size_t>(j)] * up[-evenAge[static_cast<size_t>(j)]];
            for (int j = 0; j < oddCount; ++j)
                odd += oddTap[static_cast<size_t>(j)] * up[-oddAge[static_cast<size_t>(j)]];

            push(c.downHistory, c.downPos, shape(2.0f * even));
            push(c.downHistory, c.downPos, shape(2.0f * odd));

            const float* down = c.downHistory.data() + (c.downPos + kTaps - 1);
            float shaped = 0.0f;
            for (int j = 0; j < nonZero; ++j)
                shaped += downTap[static_cast<size_t>(j)] * down[-downAge[static_cast<size_t>(j)]];

            const double dc = static_cast<double>(shaped) - c.dcIn + dcCoef * c.dcOut;
            c.dcIn = shaped;
            c.dcOut = dc;
            const float toned = c.tone.process(static_cast<float>(dc)) * outputGain;

            push(c.dryHistory, c.dryPos, dry);
            const float delayedDry = c.dryHistory[static_cast<size_t>(c.dryPos + kTaps - 1 - kLatency / 2)];

            data[i] = delayedDry * (1.0f - wet) + toned * wet;
        }
    }

    double sampleRate = 44100.0;
    SatSettings settings;
    std::array<float, kTaps> downTap {}, evenTap {}, oddTap {};
    std::array<int, kTaps> downAge {}, evenAge {}, oddAge {};
    int nonZero = 0, evenCount = 0, oddCount = 0;
    std::array<Channel, 2> channels;
    float gain = 2.0f, bias = 0.0f, biasOffset = 0.0f, outputGain = 1.0f, wet = 1.0f;
    double dcCoef = 0.999;
};

class Echo
{
public:
    void prepare(double rate)
    {
        sampleRate = rate;
        const auto size = static_cast<size_t>(rate * 4.0) + 8;
        left.assign(size, 0.0f);
        right.assign(size, 0.0f);
        reset();
    }

    void reset()
    {
        std::fill(left.begin(), left.end(), 0.0f);
        std::fill(right.begin(), right.end(), 0.0f);
        writePos = 0;
        toneL = toneR = 0.0f;
        delayNow = -1.0;
    }

    void configure(const EchoSettings& s, double framesPerLine)
    {
        const bool snap = !settings.on || delayNow < 0.0;
        settings = s;
        const double wanted = s.sync ? framesPerLine * s.lines : sampleRate * s.timeMs * 0.001;
        target = std::clamp(wanted, 8.0, static_cast<double>(left.size()) - 4.0);
        if (snap)
            delayNow = target;

        feedback = s.feedback * 0.01f;
        wet = s.mix * 0.01f;
        toneCoef = 1.0f - std::exp(-6.283185307179586f * s.tone / static_cast<float>(sampleRate));
    }

    void process(float* l, float* r, int count)
    {
        const auto size = static_cast<long>(left.size());
        for (int i = 0; i < count; ++i)
        {
            delayNow += (target - delayNow) * 0.0004;

            const double readAt = static_cast<double>(writePos) - delayNow;
            long index = static_cast<long>(std::floor(readAt));
            const float frac = static_cast<float>(readAt - static_cast<double>(index));
            index = ((index % size) + size) % size;
            const long next = (index + 1) % size;

            const float echoL = left[static_cast<size_t>(index)] * (1.0f - frac) + left[static_cast<size_t>(next)] * frac;
            const float echoR = right[static_cast<size_t>(index)] * (1.0f - frac) + right[static_cast<size_t>(next)] * frac;

            toneL += toneCoef * (echoL - toneL);
            toneR += toneCoef * (echoR - toneR);

            const float inL = l[i], inR = r[i];
            if (settings.pingPong)
            {
                left[static_cast<size_t>(writePos)] = 0.5f * (inL + inR) + feedback * toneR;
                right[static_cast<size_t>(writePos)] = feedback * toneL;
            }
            else
            {
                left[static_cast<size_t>(writePos)] = inL + feedback * toneL;
                right[static_cast<size_t>(writePos)] = inR + feedback * toneR;
            }
            writePos = (writePos + 1) % size;

            l[i] = inL * (1.0f - wet) + echoL * wet;
            r[i] = inR * (1.0f - wet) + echoR * wet;
        }
    }

private:
    double sampleRate = 44100.0;
    EchoSettings settings;
    std::vector<float> left, right;
    long writePos = 0;
    double delayNow = -1.0, target = 4410.0;
    float feedback = 0.4f, wet = 0.3f, toneCoef = 0.5f, toneL = 0.0f, toneR = 0.0f;
};

class Reverb
{
public:
    void prepare(double rate)
    {
        sampleRate = rate;
        const double scale = rate / 44100.0;
        static const int combTunings[kCombs] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
        static const int allPassTunings[kAllPasses] = { 556, 441, 341, 225 };
        constexpr int spread = 23;

        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < kCombs; ++i)
                combs[static_cast<size_t>(c)][static_cast<size_t>(i)].allocate(static_cast<int>((combTunings[i] + c * spread) * scale));
            for (int i = 0; i < kAllPasses; ++i)
                allPasses[static_cast<size_t>(c)][static_cast<size_t>(i)].allocate(static_cast<int>((allPassTunings[i] + c * spread) * scale));
        }

        preDelayLine.assign(static_cast<size_t>(rate * 0.2) + 8, 0.0f);
        reset();
    }

    void reset()
    {
        for (auto& channel : combs)
            for (auto& c : channel)
                c.clear();
        for (auto& channel : allPasses)
            for (auto& a : channel)
                a.clear();
        std::fill(preDelayLine.begin(), preDelayLine.end(), 0.0f);
        preWrite = 0;
    }

    void configure(const ReverbSettings& s)
    {
        feedback = 0.70f + 0.28f * s.size * 0.01f;
        damping = 0.05f + 0.85f * s.damping * 0.01f;
        wet = s.mix * 0.01f;
        preDelaySamples = std::clamp(static_cast<int>(sampleRate * s.preDelay * 0.001), 0, static_cast<int>(preDelayLine.size()) - 2);
        wet1 = 0.5f + 0.5f * s.width * 0.01f;
        wet2 = 0.5f - 0.5f * s.width * 0.01f;
    }

    void process(float* l, float* r, int count)
    {
        const auto size = static_cast<long>(preDelayLine.size());
        for (int i = 0; i < count; ++i)
        {
            const float inL = l[i], inR = r[i];
            const float mono = (inL + inR) * 0.015f;

            preDelayLine[static_cast<size_t>(preWrite)] = mono;
            const auto readIndex = ((preWrite - preDelaySamples) % size + size) % size;
            const float input = preDelayLine[static_cast<size_t>(readIndex)];
            preWrite = (preWrite + 1) % size;

            float outL = 0.0f, outR = 0.0f;
            for (int c = 0; c < kCombs; ++c)
            {
                outL += combs[0][static_cast<size_t>(c)].process(input, feedback, damping);
                outR += combs[1][static_cast<size_t>(c)].process(input, feedback, damping);
            }
            for (int a = 0; a < kAllPasses; ++a)
            {
                outL = allPasses[0][static_cast<size_t>(a)].process(outL);
                outR = allPasses[1][static_cast<size_t>(a)].process(outR);
            }

            const float tailL = (outL * wet1 + outR * wet2) * 3.0f;
            const float tailR = (outR * wet1 + outL * wet2) * 3.0f;
            l[i] = inL * (1.0f - wet) + tailL * wet;
            r[i] = inR * (1.0f - wet) + tailR * wet;
        }
    }

private:
    static constexpr int kCombs = 8;
    static constexpr int kAllPasses = 4;

    struct Comb
    {
        std::vector<float> buffer;
        int pos = 0;
        float store = 0.0f;

        void allocate(int length) { buffer.assign(static_cast<size_t>(std::max(1, length)), 0.0f); clear(); }
        void clear() { std::fill(buffer.begin(), buffer.end(), 0.0f); pos = 0; store = 0.0f; }

        float process(float input, float feedback, float damping)
        {
            const float out = buffer[static_cast<size_t>(pos)];
            store = out * (1.0f - damping) + store * damping;
            buffer[static_cast<size_t>(pos)] = input + store * feedback;
            if (++pos >= static_cast<int>(buffer.size()))
                pos = 0;
            return out;
        }
    };

    struct AllPass
    {
        std::vector<float> buffer;
        int pos = 0;

        void allocate(int length) { buffer.assign(static_cast<size_t>(std::max(1, length)), 0.0f); clear(); }
        void clear() { std::fill(buffer.begin(), buffer.end(), 0.0f); pos = 0; }

        float process(float input)
        {
            const float buffered = buffer[static_cast<size_t>(pos)];
            const float out = buffered - input;
            buffer[static_cast<size_t>(pos)] = input + buffered * 0.5f;
            if (++pos >= static_cast<int>(buffer.size()))
                pos = 0;
            return out;
        }
    };

    double sampleRate = 44100.0;
    std::array<std::array<Comb, kCombs>, 2> combs;
    std::array<std::array<AllPass, kAllPasses>, 2> allPasses;
    std::vector<float> preDelayLine;
    long preWrite = 0;
    int preDelaySamples = 0;
    float feedback = 0.84f, damping = 0.5f, wet = 0.25f, wet1 = 1.0f, wet2 = 0.0f;
};

class DelayFx
{
public:
    void prepare(double sr)
    {
        sampleRate = sr > 1000.0 ? sr : 44100.0;
        const size_t cap = static_cast<size_t>(sampleRate * 2.1) + 4;
        bufL.assign(cap, 0.0f);
        bufR.assign(cap, 0.0f);
        writePos = 0;
    }
    void reset() { std::fill(bufL.begin(), bufL.end(), 0.0f); std::fill(bufR.begin(), bufR.end(), 0.0f); writePos = 0; }
    void process(float* left, float* right, int n, const DelaySettings& s)
    {
        if (!s.on || bufL.empty()) return;
        const size_t cap = bufL.size();
        const float delaySamp = std::clamp(s.timeMs * 0.001f * static_cast<float>(sampleRate), 1.0f, static_cast<float>(cap - 2));
        const float fb = std::clamp(s.feedback * 0.01f, 0.0f, 0.95f);
        const float wet = std::clamp(s.mix * 0.01f, 0.0f, 1.0f);
        for (int i = 0; i < n; ++i)
        {
            const size_t rIdx = (writePos + cap - static_cast<size_t>(delaySamp)) % cap;
            const float dL = bufL[rIdx];
            const float dR = bufR[rIdx];
            bufL[writePos] = left[i] + dL * fb;
            bufR[writePos] = right[i] + dR * fb;
            left[i] = left[i] * (1.0f - wet) + dL * wet;
            right[i] = right[i] * (1.0f - wet) + dR * wet;
            if (++writePos >= cap) writePos = 0;
        }
    }
private:
    double sampleRate = 44100.0;
    std::vector<float> bufL, bufR;
    size_t writePos = 0;
};

class Phaser
{
public:
    void prepare(double sr) { sampleRate = sr > 1000.0 ? sr : 44100.0; reset(); }
    void reset() { phase = 0.0; for (auto& st : apL) st = 0.0f; for (auto& st : apR) st = 0.0f; fbL = fbR = 0.0f; }
    void process(float* left, float* right, int n, const PhaserSettings& s)
    {
        if (!s.on) return;
        const double inc = s.rateHz / sampleRate;
        const float depth = s.depth * 0.01f;
        const float fb = std::clamp(s.feedback * 0.01f, 0.0f, 0.90f);
        const float wet = s.mix * 0.01f;
        for (int i = 0; i < n; ++i)
        {
            const float lfo = 0.5f + 0.5f * static_cast<float>(std::sin(phase * 6.283185307179586));
            const float freq = 200.0f + depth * lfo * 1800.0f;
            const float t = static_cast<float>(std::tan(3.141592653589793 * std::min(freq, static_cast<float>(sampleRate) * 0.4f) / sampleRate));
            const float a = (t - 1.0f) / (t + 1.0f);
            float xL = left[i] + fbL * fb;
            float xR = right[i] + fbR * fb;
            for (int st = 0; st < 4; ++st)
            {
                const float yL = a * xL + apL[static_cast<size_t>(st)];
                apL[static_cast<size_t>(st)] = xL - a * yL;
                xL = yL;
                const float yR = a * xR + apR[static_cast<size_t>(st)];
                apR[static_cast<size_t>(st)] = xR - a * yR;
                xR = yR;
            }
            fbL = xL; fbR = xR;
            left[i] = left[i] * (1.0f - wet) + xL * wet;
            right[i] = right[i] * (1.0f - wet) + xR * wet;
            phase += inc;
            if (phase >= 1.0) phase -= 1.0;
        }
    }
private:
    double sampleRate = 44100.0, phase = 0.0;
    std::array<float, 4> apL {}, apR {};
    float fbL = 0.0f, fbR = 0.0f;
};

class Chorus
{
public:
    void prepare(double sr)
    {
        sampleRate = sr > 1000.0 ? sr : 44100.0;
        const size_t cap = static_cast<size_t>(sampleRate * 0.08) + 4;
        bufL.assign(cap, 0.0f);
        bufR.assign(cap, 0.0f);
        writePos = 0; phase = 0.0;
    }
    void reset() { std::fill(bufL.begin(), bufL.end(), 0.0f); std::fill(bufR.begin(), bufR.end(), 0.0f); writePos = 0; phase = 0.0; }
    void process(float* left, float* right, int n, const ChorusSettings& s)
    {
        if (!s.on || bufL.empty()) return;
        const size_t cap = bufL.size();
        const double inc = s.rateHz / sampleRate;
        const float baseMs = 15.0f;
        const float modMs = 7.0f * (s.depth * 0.01f);
        const float wet = s.mix * 0.01f;
        for (int i = 0; i < n; ++i)
        {
            const float lfoL = static_cast<float>(std::sin(phase * 6.283185307179586));
            const float lfoR = static_cast<float>(std::cos(phase * 6.283185307179586));
            const float dL = (baseMs + modMs * lfoL) * 0.001f * static_cast<float>(sampleRate);
            const float dR = (baseMs + modMs * lfoR) * 0.001f * static_cast<float>(sampleRate);
            const size_t rL = (writePos + cap - std::clamp(static_cast<size_t>(dL), size_t(1), cap - 1)) % cap;
            const size_t rR = (writePos + cap - std::clamp(static_cast<size_t>(dR), size_t(1), cap - 1)) % cap;
            bufL[writePos] = left[i];
            bufR[writePos] = right[i];
            left[i] = left[i] * (1.0f - wet) + bufL[rL] * wet;
            right[i] = right[i] * (1.0f - wet) + bufR[rR] * wet;
            if (++writePos >= cap) writePos = 0;
            phase += inc;
            if (phase >= 1.0) phase -= 1.0;
        }
    }
private:
    double sampleRate = 44100.0, phase = 0.0;
    std::vector<float> bufL, bufR;
    size_t writePos = 0;
};

class Flanger
{
public:
    void prepare(double sr)
    {
        sampleRate = sr > 1000.0 ? sr : 44100.0;
        const size_t cap = static_cast<size_t>(sampleRate * 0.03) + 4;
        bufL.assign(cap, 0.0f);
        bufR.assign(cap, 0.0f);
        writePos = 0; phase = 0.0;
    }
    void reset() { std::fill(bufL.begin(), bufL.end(), 0.0f); std::fill(bufR.begin(), bufR.end(), 0.0f); writePos = 0; phase = 0.0; }
    void process(float* left, float* right, int n, const FlangerSettings& s)
    {
        if (!s.on || bufL.empty()) return;
        const size_t cap = bufL.size();
        const double inc = s.rateHz / sampleRate;
        const float modMs = 4.5f * (s.depth * 0.01f);
        const float fb = std::clamp(s.feedback * 0.01f, 0.0f, 0.90f);
        const float wet = s.mix * 0.01f;
        for (int i = 0; i < n; ++i)
        {
            const float lfo = 0.5f + 0.5f * static_cast<float>(std::sin(phase * 6.283185307179586));
            const float d = (0.8f + modMs * lfo) * 0.001f * static_cast<float>(sampleRate);
            const size_t rIdx = (writePos + cap - std::clamp(static_cast<size_t>(d), size_t(1), cap - 1)) % cap;
            const float wL = bufL[rIdx];
            const float wR = bufR[rIdx];
            bufL[writePos] = left[i] + wL * fb;
            bufR[writePos] = right[i] + wR * fb;
            left[i] = left[i] * (1.0f - wet) + wL * wet;
            right[i] = right[i] * (1.0f - wet) + wR * wet;
            if (++writePos >= cap) writePos = 0;
            phase += inc;
            if (phase >= 1.0) phase -= 1.0;
        }
    }
private:
    double sampleRate = 44100.0, phase = 0.0;
    std::vector<float> bufL, bufR;
    size_t writePos = 0;
};

class TrackFx
{
public:
    void prepare(double rate)
    {
        sampleRate = std::max(1.0, rate);
        saturator.prepare(sampleRate);
        echo.prepare(sampleRate);
        reverb.prepare(sampleRate);
        delayFx.prepare(sampleRate);
        phaserFx.prepare(sampleRate);
        chorusFx.prepare(sampleRate);
        flangerFx.prepare(sampleRate);
        reset();
        configure(settings);
    }

    void reset()
    {
        for (auto& f : hpfFilters) f.reset();
        for (auto& f : lpfFilters) f.reset();
        for (auto& band : eqFilters)
            for (auto& f : band)
                f.reset();
        for (auto& s : splits)
            s.reset();
        for (auto& ch : allPass)
            for (auto& f : ch)
                f.reset();
        for (auto& b : bands)
        {
            b.env = 0.0;
            b.gain = 1.0f;
            b.counter = 0;
        }
        saturator.reset();
        echo.reset();
        reverb.reset();
        delayFx.reset();
        phaserFx.reset();
        chorusFx.reset();
        flangerFx.reset();
        widthMeterLevel = 0.0f;
    }

    void configure(const TrackFxSettings& s)
    {
        settings = s;
        settings.sanitize();

        const auto hc = makeHighPass(sampleRate, settings.hpf.freq, settings.hpf.q);
        const auto lc = makeLowPass(sampleRate, settings.lpf.freq, settings.lpf.q);
        hpfFilters[0].c = hpfFilters[1].c = hc;
        lpfFilters[0].c = lpfFilters[1].c = lc;

        for (int i = 0; i < kEqBands; ++i)
        {
            const auto index = static_cast<size_t>(i);
            eqBandOn[index] = settings.eqOn && std::fabs(settings.eq[index].gain) >= 0.05f;
            const auto c = makeEqBand(i, settings.eq[index], sampleRate);
            eqFilters[index][0].c = c;
            eqFilters[index][1].c = c;
        }

        const double q = 0.70710678118654752;
        for (int i = 0; i < kCrossovers; ++i)
            splits[static_cast<size_t>(i)].set(sampleRate, settings.crossover[static_cast<size_t>(i)], q);

        for (int ch = 0; ch < 2; ++ch)
        {
            allPass[static_cast<size_t>(ch)][0].c = makeAllPass(sampleRate, settings.crossover[1], q);
            allPass[static_cast<size_t>(ch)][1].c = makeAllPass(sampleRate, settings.crossover[2], q);
            allPass[static_cast<size_t>(ch)][2].c = makeAllPass(sampleRate, settings.crossover[2], q);
        }

        for (int i = 0; i < kCompBands; ++i)
        {
            const auto& b = settings.comp[static_cast<size_t>(i)];
            auto& state = bands[static_cast<size_t>(i)];
            state.attackCoef = std::exp(-1.0 / (sampleRate * static_cast<double>(b.attack) * 0.001));
            state.releaseCoef = std::exp(-1.0 / (sampleRate * static_cast<double>(b.release) * 0.001));
            state.threshold = b.threshold;
            state.slope = 1.0f - 1.0f / b.ratio;
            state.makeup = std::pow(10.0f, b.makeup / 20.0f);
            state.bypass = b.bypass;
        }

        saturator.configure(settings.sat);
        echo.configure(settings.echo, framesPerLine);
        reverb.configure(settings.reverb);
    }

    void setLineLength(double frames)
    {
        if (std::fabs(frames - framesPerLine) > 0.5)
        {
            framesPerLine = frames;
            echo.configure(settings.echo, framesPerLine);
        }
    }

    float getWideness() const { return widthMeterLevel; }
    bool isActive() const
    {
        return settings.monoActive() || settings.panActive() || panGainL != 1.0f || panGainR != 1.0f
               || settings.hpfActive() || settings.lpfActive() || settings.eqActive()
               || settings.compActive() || settings.satActive() || settings.echoActive() || settings.reverbActive()
               || settings.widthActive() || settings.delayActive() || settings.phaserActive()
               || settings.chorusActive() || settings.flangerActive();
    }

    void process(float* left, float* right, int count)
    {
        for (auto& b : bands)
            b.maxReduction = 0.0f;

        if (settings.hpfActive())
        {
            for (int i = 0; i < count; ++i)
            {
                left[i] = hpfFilters[0].process(left[i]);
                right[i] = hpfFilters[1].process(right[i]);
            }
        }

        if (settings.lpfActive())
        {
            for (int i = 0; i < count; ++i)
            {
                left[i] = lpfFilters[0].process(left[i]);
                right[i] = lpfFilters[1].process(right[i]);
            }
        }

        if (settings.eqActive())
        {
            for (int band = 0; band < kEqBands; ++band)
            {
                const auto index = static_cast<size_t>(band);
                if (!eqBandOn[index])
                    continue;
                auto& fl = eqFilters[index][0];
                auto& fr = eqFilters[index][1];
                for (int i = 0; i < count; ++i)
                {
                    left[i] = fl.process(left[i]);
                    right[i] = fr.process(right[i]);
                }
            }
        }

        if (settings.satActive())
            saturator.process(left, right, count);

        if (settings.compActive())
        {
            for (int i = 0; i < count; ++i)
                processCompressorSample(left[i], right[i]);
        }

        if (settings.echoActive())
            echo.process(left, right, count);

        if (settings.reverbActive())
            reverb.process(left, right, count);

        // Mono: both sides carry the average, so the track sits in the middle.
        if (settings.monoActive())
        {
            for (int i = 0; i < count; ++i)
            {
                const auto m = 0.5f * (left[i] + right[i]);
                left[i] = m;
                right[i] = m;
            }
        }

        // Pan: constant power with the centre at unity, so a centred track is not touched. The gains
        // glide over the block, and the unit stays active until they are back at 1.
        {
            float targetL = 1.0f, targetR = 1.0f;
        delayFx.process(left, right, count, settings.delay);
        phaserFx.process(left, right, count, settings.phaser);
        chorusFx.process(left, right, count, settings.chorus);
        flangerFx.process(left, right, count, settings.flanger);

        {
            const float w = std::clamp(settings.width, 0.0f, 2.0f);
            float sumSide = 0.0f, sumTotal = 0.0f;
            for (int i = 0; i < count; ++i)
            {
                const float mid = 0.5f * (left[i] + right[i]);
                const float side = 0.5f * (left[i] - right[i]) * w;
                left[i] = mid + side;
                right[i] = mid - side;
                sumSide += std::fabs(side);
                sumTotal += std::fabs(mid) + std::fabs(side);
            }
            const float inst = sumTotal > 1.0e-5f ? std::clamp((sumSide / sumTotal) * 2.0f, 0.0f, 1.0f) : 0.0f;
            widthMeterLevel = widthMeterLevel * 0.85f + inst * 0.15f;
        }

            if (settings.panActive())
            {
                const auto angle = (std::clamp(settings.pan, -1.0f, 1.0f) + 1.0f) * 0.78539816f;
                targetL = std::cos(angle) * 1.41421356f;
                targetR = std::sin(angle) * 1.41421356f;
            }

            if (targetL != panGainL || targetR != panGainR || targetL != 1.0f || targetR != 1.0f)
            {
                const auto n = static_cast<float>(std::max(1, count));
                const auto stepL = (targetL - panGainL) / n;
                const auto stepR = (targetR - panGainR) / n;
                auto gl = panGainL, gr = panGainR;
                for (int i = 0; i < count; ++i)
                {
                    gl += stepL;
                    gr += stepR;
                    left[i] *= gl;
                    right[i] *= gr;
                }
                panGainL = targetL;
                panGainR = targetR;
            }
        }
    }

    float gainReductionDb(int band) const { return bands[static_cast<size_t>(band)].maxReduction; }
    const TrackFxSettings& getSettings() const { return settings; }

private:
    struct Split
    {
        std::array<std::array<Biquad, 2>, 2> lp, hp;

        void set(double rate, double freq, double q)
        {
            const auto l = makeLowPass(rate, freq, q);
            const auto h = makeHighPass(rate, freq, q);
            for (auto& ch : lp) for (auto& f : ch) f.c = l;
            for (auto& ch : hp) for (auto& f : ch) f.c = h;
        }

        void reset()
        {
            for (auto& ch : lp) for (auto& f : ch) f.reset();
            for (auto& ch : hp) for (auto& f : ch) f.reset();
        }

        void run(size_t ch, float x, float& low, float& high)
        {
            low = lp[ch][1].process(lp[ch][0].process(x));
            high = hp[ch][1].process(hp[ch][0].process(x));
        }
    };

    struct BandState
    {
        double env = 0.0;
        double attackCoef = 0.0, releaseCoef = 0.0;
        float threshold = -20.0f, slope = 0.5f, makeup = 1.0f;
        float gain = 1.0f;
        float maxReduction = 0.0f;
        int counter = 0;
        bool bypass = false;
    };

    static float reductionDb(float envelopeDb, float threshold, float slope)
    {
        constexpr float knee = 6.0f;
        const float over = envelopeDb - threshold;
        if (over <= -knee * 0.5f)
            return 0.0f;
        if (over >= knee * 0.5f)
            return over * slope;
        const float t = over + knee * 0.5f;
        return slope * t * t / (2.0f * knee);
    }

    void processCompressorSample(float& l, float& r)
    {
        std::array<float, kCompBands> bl {}, br {};

        const auto split = [this](size_t ch, float x, std::array<float, kCompBands>& out)
        {
            float low1, rest1, low2, rest2, low3, high3;
            splits[0].run(ch, x, low1, rest1);
            splits[1].run(ch, rest1, low2, rest2);
            splits[2].run(ch, rest2, low3, high3);

            out[0] = allPass[ch][1].process(allPass[ch][0].process(low1));
            out[1] = allPass[ch][2].process(low2);
            out[2] = low3;
            out[3] = high3;
        };

        split(0, l, bl);
        split(1, r, br);

        float outL = 0.0f, outR = 0.0f;
        for (size_t i = 0; i < kCompBands; ++i)
        {
            auto& b = bands[i];
            if (!b.bypass)
            {
                const double level = std::max(std::fabs(bl[i]), std::fabs(br[i]));
                const double coef = level > b.env ? b.attackCoef : b.releaseCoef;
                b.env = level + coef * (b.env - level);

                if ((b.counter++ & 3) == 0)
                {
                    const float envDb = 20.0f * std::log10(static_cast<float>(b.env) + 1.0e-9f);
                    const float reduction = reductionDb(envDb, b.threshold, b.slope);
                    b.gain = std::pow(10.0f, -reduction / 20.0f) * b.makeup;
                    b.maxReduction = std::max(b.maxReduction, reduction);
                }

                bl[i] *= b.gain;
                br[i] *= b.gain;
            }

            outL += bl[i];
            outR += br[i];
        }

        l = outL;
        r = outR;
    }

    double sampleRate = 44100.0;
    TrackFxSettings settings;
    std::array<Biquad, 2> hpfFilters, lpfFilters;
    float panGainL = 1.0f, panGainR = 1.0f;
    std::array<std::array<Biquad, 2>, kEqBands> eqFilters;
    std::array<bool, kEqBands> eqBandOn {};
    std::array<Split, kCrossovers> splits;
    std::array<std::array<Biquad, 3>, 2> allPass;
    std::array<BandState, kCompBands> bands;
    Saturator saturator;
    Echo echo;
    Reverb reverb;
    DelayFx delayFx;
    Phaser phaserFx;
    Chorus chorusFx;
    Flanger flangerFx;
    float widthMeterLevel = 0.0f;
    double framesPerLine = 5512.5;
};

}  // namespace fx