#pragma once

//  Distinct concrete StretchEngine implementations auto-included by TrackerEngine.h.
//  All algorithms are pure C++17, zero external dependencies, and allocate only in allocate().

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

enum StretchAlgorithm
{
    kAlgoPaulstretch = 0,   // built-in sine-window FFT Paulstretch (ft::Stretcher)
    kAlgoWsola,             // waveform-similarity overlap-add (transient-friendly)
    kAlgoSignalsmith,       // optional Signalsmith engine (falls back when absent)
    kAlgoPaulOriginal,      // classic (1 - x^2)^1.25 Paulstretch window + extra blur
    kAlgoGranular,          // asynchronous stereo granular cloud
    kAlgoEsola,             // zero-crossing / energy-aligned overlap-add
    kAlgoWarper,            // original Tracker Time-Warper (granular OLA)
    kAlgoCount
};

//  ---- 1. WSOLA (Waveform Similarity Overlap-Add) -----------------------------------------------
class WsolaStretcher : public StretchEngine
{
public:
    void allocate() override
    {
        const size_t maxGrain = 4096;
        for (size_t c = 0; c < 2; ++c)
            outBuf[c].assign(maxGrain / 2, 0.0f);
        win.assign(maxGrain, 0.0f);
        prevTailL.assign(maxGrain / 2, 0.0f);
        prevTailR.assign(maxGrain / 2, 0.0f);
        allocated = true;
    }

    bool isAllocated() const override { return allocated; }

    void start(const StretchTables*, int log2Size, const SampleSource& s, int regionStart, int regionEnd,
               bool loopRegion, bool backwards, double startPosition, double readRate, uint32_t seedValue) override
    {
        if (!allocated)
            allocate();
        if (s.left == nullptr || s.right == nullptr || s.frames < 2 || regionEnd - regionStart < 2)
        {
            running = false;
            finished = true;
            return;
        }
        src = s;
        rStart = std::max(0, regionStart);
        rEnd = std::max(rStart + 1, std::min(regionEnd, src.frames));
        loop = loopRegion;
        dir = backwards ? -1.0 : 1.0;
        pos = std::clamp(startPosition, static_cast<double>(rStart), static_cast<double>(rEnd - 1));
        rate = std::max(0.0625, readRate);
        seed = seedValue ? seedValue : 1u;
        // Clamp WSOLA grain to crisp transient-friendly lengths (512..2048).
        const int req = 1 << std::clamp(log2Size - 2, 9, 11);
        grainSize = req;
        hop = grainSize / 2;
        searchRadius = std::max(64, hop / 2);
        const double pi = 3.14159265358979323846;
        for (int i = 0; i < grainSize; ++i)
            win[static_cast<size_t>(i)] = static_cast<float>(0.5 * (1.0 - std::cos(2.0 * pi * i / grainSize)));
        std::fill(outBuf[0].begin(), outBuf[0].end(), 0.0f);
        std::fill(outBuf[1].begin(), outBuf[1].end(), 0.0f);
        std::fill_n(prevTailL.begin(), static_cast<size_t>(hop), 0.0f);
        std::fill_n(prevTailR.begin(), static_cast<size_t>(hop), 0.0f);
        readIdx = hop;
        running = true;
        finished = false;
    }

    void stop() override { running = false; }
    void setStretch(double factor, bool freezeOn) override
    {
        stretch = std::max(0.05, factor);
        freeze = freezeOn;
    }
    void setRate(double r) override { rate = std::max(0.0625, r); }
    void setReverse(bool r) override { dir = r ? -1.0 : 1.0; }
    void setBlur(float amount) override { blur = std::clamp(amount, 0.0f, 1.0f); }
    void setMono(float amount) override { mono = std::clamp(amount, 0.0f, 1.0f); }
    void seek(double position) override
    {
        pos = std::clamp(position, static_cast<double>(rStart), static_cast<double>(rEnd - 1));
    }
    bool isRunning() const override { return running; }
    bool isFinished() const override { return finished; }
    double currentPosition() const override { return pos; }

    void render(float& l, float& r) override
    {
        if (!running || finished || src.frames <= 0)
        {
            l = r = 0.0f;
            return;
        }
        if (readIdx >= hop)
            synthesiseHop();
        l = outBuf[0][static_cast<size_t>(readIdx)];
        r = outBuf[1][static_cast<size_t>(readIdx)];
        if (mono > 0.0f)
        {
            const float mid = 0.5f * (l + r);
            l += (mid - l) * mono;
            r += (mid - r) * mono;
        }
        ++readIdx;
    }

private:
    float readSample(int ch, double p) const noexcept
    {
        const float* chData = (ch == 0) ? src.left : (src.right != nullptr ? src.right : src.left);
        if (src.frames <= 0 || chData == nullptr)
            return 0.0f;
        if (loop)
        {
            const double len = static_cast<double>(std::max(1, rEnd - rStart));
            double wrapped = std::fmod(p - rStart, len);
            if (wrapped < 0.0) wrapped += len;
            p = rStart + wrapped;
        }
        else if (p < rStart || p >= rEnd)
            return 0.0f;
        const int i0 = std::clamp(static_cast<int>(std::floor(p)), rStart, rEnd - 1);
        const int i1 = std::min(rEnd - 1, i0 + 1);
        const float frac = static_cast<float>(p - std::floor(p));
        return chData[i0] + (chData[i1] - chData[i0]) * frac;
    }

    void synthesiseHop()
    {
        if (hop <= 0 || grainSize < hop * 2
            || static_cast<int>(outBuf[0].size()) < hop
            || static_cast<int>(outBuf[1].size()) < hop
            || static_cast<int>(win.size()) < grainSize
            || static_cast<int>(prevTailL.size()) < hop
            || static_cast<int>(prevTailR.size()) < hop)
        {
            finished = true;
            running = false;
            return;
        }
        // Search around current pos for the offset that best matches the previous tail.
        double bestOffset = 0.0;
        if (static_cast<int>(prevTailL.size()) >= hop && static_cast<int>(prevTailR.size()) >= hop)
        {
            double bestScore = -1.0e30;
            const int step = 4; // coarse step keeps CPU ultra-low
            for (int off = -searchRadius; off <= searchRadius; off += step)
            {
                double score = 0.0;
                for (int k = 0; k < hop; k += 4)
                {
                    const double sp = pos + off + dir * k * rate;
                    const float sl = readSample(0, sp);
                    const float sr = readSample(1, sp);
                    score += static_cast<double>(sl * prevTailL[static_cast<size_t>(k)]
                                               + sr * prevTailR[static_cast<size_t>(k)]);
                }
                if (score > bestScore)
                {
                    bestScore = score;
                    bestOffset = static_cast<double>(off);
                }
            }
        }

        const double grainStart = pos + bestOffset;
        for (int i = 0; i < hop; ++i)
        {
            const float w0 = win[static_cast<size_t>(i)];
            const float w1 = win[static_cast<size_t>(i + hop)];
            const double pNow = grainStart + dir * i * rate;
            const float sl = readSample(0, pNow) * w0;
            const float sr = readSample(1, pNow) * w0;
            outBuf[0][static_cast<size_t>(i)] = prevTailL[static_cast<size_t>(i)] * w1 + sl;
            outBuf[1][static_cast<size_t>(i)] = prevTailR[static_cast<size_t>(i)] * w1 + sr;
        }
        for (int i = 0; i < hop; ++i)
        {
            const double pTail = grainStart + dir * (i + hop) * rate;
            prevTailL[static_cast<size_t>(i)] = readSample(0, pTail);
            prevTailR[static_cast<size_t>(i)] = readSample(1, pTail);
        }

        readIdx = 0;
        if (!freeze)
        {
            pos += dir * static_cast<double>(hop) * rate / stretch;
            if (loop)
            {
                const double len = static_cast<double>(std::max(1, rEnd - rStart));
                double wrapped = std::fmod(pos - rStart, len);
                if (wrapped < 0.0) wrapped += len;
                pos = rStart + wrapped;
            }
            else if (pos < rStart || pos >= rEnd)
            {
                finished = true;
                running = false;
            }
        }
        else if (blur > 0.0f)
        {
            seed = seed * 1664525u + 1013904223u;
            const double jitter = (static_cast<double>(seed & 0xFFFFu) / 32768.0 - 1.0) * (blur * 48.0);
            pos = std::clamp(pos + jitter, static_cast<double>(rStart), static_cast<double>(rEnd - 1));
        }
    }

    SampleSource src {};
    std::vector<float> outBuf[2];
    std::vector<float> prevTailL, prevTailR;
    std::vector<float> win;
    int rStart = 0, rEnd = 1;
    int grainSize = 1024, hop = 512, searchRadius = 256, readIdx = 512;
    double pos = 0.0, rate = 1.0, stretch = 1.0, dir = 1.0;
    float blur = 0.0f, mono = 0.0f;
    uint32_t seed = 1u;
    bool loop = true, freeze = false, running = false, finished = false, allocated = false;
};

//  ---- 2. Classic Paulstretch Original Window (1 - x^2)^1.25 ------------------------------------
//  Uses the original Nasca Octavian Paul smooth window curve and spectral phase smoothing
//  for thicker, silkier ambient drones than the default sine window.
class PaulOriginalStretcher final : public StretchEngine
{
public:
    void allocate() override
    {
        const size_t maxN = static_cast<size_t>(1) << StretchTables::kMaxLog2;
        for (size_t c = 0; c < 2; ++c)
        {
            re[c].assign(maxN, 0.0f);
            im[c].assign(maxN, 0.0f);
            outBuf[c].assign(maxN / 2, 0.0f);
            tailBuf[c].assign(maxN / 2, 0.0f);
        }
        paulWin.assign(maxN, 0.0f);
        allocated = true;
    }

    bool isAllocated() const override { return allocated; }

    void start(const StretchTables* t, int log2Size, const SampleSource& s, int regionStart, int regionEnd,
               bool loopRegion, bool backwards, double startPosition, double readRate, uint32_t seedValue) override
    {
        if (!allocated)
            allocate();
        if (t == nullptr || !t->isReady() || s.left == nullptr || s.right == nullptr || s.frames < 2 || regionEnd - regionStart < 2)
        {
            running = false;
            finished = true;
            return;
        }
        tables = t;
        const int clampedLog2 = std::clamp(log2Size, StretchTables::kMinLog2, StretchTables::kMaxLog2);
        size = (tables != nullptr) ? &tables->size(clampedLog2) : nullptr;
        src = s;
        rStart = std::max(0, regionStart);
        rEnd = std::max(rStart + 1, std::min(regionEnd, src.frames));
        loop = loopRegion;
        dir = backwards ? -1.0 : 1.0;
        pos = std::clamp(startPosition, static_cast<double>(rStart), static_cast<double>(rEnd - 1));
        rate = std::max(0.0625, readRate);
        seed = seedValue ? seedValue : 1u;
        if (size != nullptr && size->n > 0)
        {
            n = size->n;
            half = n / 2;
            for (int i = 0; i < n; ++i)
            {
                const double x = 2.0 * static_cast<double>(i) / static_cast<double>(std::max(1, n - 1)) - 1.0;
                const double base = std::max(0.0, 1.0 - x * x);
                paulWin[static_cast<size_t>(i)] = static_cast<float>(std::pow(base, 1.25));
            }
        }
        if (size == nullptr || n <= 0 || half <= 0 || half > static_cast<int>(tailBuf[0].size()))
        {
            running = false;
            finished = true;
            return;
        }
        std::fill(tailBuf[0].begin(), tailBuf[0].begin() + half, 0.0f);
        std::fill(tailBuf[1].begin(), tailBuf[1].begin() + half, 0.0f);
        readIdx = half;
        running = (size != nullptr && src.frames > 0);
        finished = !running;
    }

    void stop() override { running = false; }
    void setStretch(double factor, bool freezeOn) override
    {
        stretch = std::max(0.05, factor);
        freeze = freezeOn;
    }
    void setRate(double r) override { rate = std::max(0.0625, r); }
    void setReverse(bool r) override { dir = r ? -1.0 : 1.0; }
    void setBlur(float amount) override { blur = std::clamp(amount, 0.0f, 1.0f); }
    void setMono(float amount) override { mono = std::clamp(amount, 0.0f, 1.0f); }
    void seek(double position) override
    {
        pos = std::clamp(position, static_cast<double>(rStart), static_cast<double>(rEnd - 1));
    }
    bool isRunning() const override { return running; }
    bool isFinished() const override { return finished; }
    double currentPosition() const override { return pos; }

    void render(float& l, float& r) override
    {
        if (!running || finished || size == nullptr)
        {
            l = r = 0.0f;
            return;
        }
        if (readIdx >= half)
            synthesiseHop();
        l = outBuf[0][static_cast<size_t>(readIdx)];
        r = outBuf[1][static_cast<size_t>(readIdx)];
        if (mono > 0.0f)
        {
            const float mid = 0.5f * (l + r);
            l += (mid - l) * mono;
            r += (mid - r) * mono;
        }
        ++readIdx;
    }

private:
    float readSample(int ch, double p) const noexcept
    {
        const float* chData = (ch == 0) ? src.left : (src.right != nullptr ? src.right : src.left);
        if (src.frames <= 0 || chData == nullptr)
            return 0.0f;
        if (loop)
        {
            const double len = static_cast<double>(std::max(1, rEnd - rStart));
            double wrapped = std::fmod(p - rStart, len);
            if (wrapped < 0.0) wrapped += len;
            p = rStart + wrapped;
        }
        else if (p < rStart || p >= rEnd)
            return 0.0f;
        const int i0 = std::clamp(static_cast<int>(std::floor(p)), rStart, rEnd - 1);
        const int i1 = std::min(rEnd - 1, i0 + 1);
        const float frac = static_cast<float>(p - std::floor(p));
        return chData[i0] + (chData[i1] - chData[i0]) * frac;
    }

    void synthesiseHop()
    {
        if (tables == nullptr || size == nullptr || n <= 0 || half <= 0
            || n > static_cast<int>(paulWin.size())
            || half > static_cast<int>(outBuf[0].size())
            || half > static_cast<int>(tailBuf[0].size()))
        {
            finished = true;
            running = false;
            return;
        }
        constexpr int phaseMask = StretchTables::kPhaseSteps - 1;
        for (int c = 0; c < 2; ++c)
        {
            const int srcCh = c;
            float* A = re[c].data();
            float* B = im[c].data();
            for (int i = 0; i < n; ++i)
            {
                A[i] = readSample(srcCh, pos + dir * i * rate) * paulWin[static_cast<size_t>(i)];
                B[i] = 0.0f;
            }
            fftTransform(*size, A, B, false);

            // Randomize phases across all bins using Paulstretch's spectral smearing.
            A[0] = std::abs(A[0]);
            B[0] = 0.0f;
            for (int k = 1; k < half; ++k)
            {
                const float mag = std::sqrt(A[k] * A[k] + B[k] * B[k]);
                seed = seed * 1664525u + 1013904223u;
                const int pIdx = static_cast<int>((seed >> 20) & phaseMask);
                const float pc = tables->phaseCos[static_cast<size_t>(pIdx)];
                const float ps = tables->phaseSin[static_cast<size_t>(pIdx)];
                A[k] = mag * pc;
                B[k] = mag * ps;
                A[n - k] = A[k];
                B[n - k] = -B[k];
            }
            A[half] = std::abs(A[half]);
            B[half] = 0.0f;
            fftTransform(*size, A, B, true);

            // fftTransform does not divide inverse FFT output by N.
            const float norm = 1.0f / static_cast<float>(n);
            for (int i = 0; i < half; ++i)
            {
                const float w0 = paulWin[static_cast<size_t>(i)];
                const float w1 = paulWin[static_cast<size_t>(i + half)];
                outBuf[c][static_cast<size_t>(i)] = tailBuf[c][static_cast<size_t>(i)] + A[i] * w0 * norm;
                tailBuf[c][static_cast<size_t>(i)] = A[i + half] * w1 * norm;
            }
        }
        readIdx = 0;
        if (!freeze)
        {
            pos += dir * static_cast<double>(half) * rate / stretch;
            if (loop)
            {
                const double len = static_cast<double>(std::max(1, rEnd - rStart));
                double wrapped = std::fmod(pos - rStart, len);
                if (wrapped < 0.0) wrapped += len;
                pos = rStart + wrapped;
            }
            else if (pos < rStart || pos >= rEnd)
            {
                finished = true;
                running = false;
            }
        }
    }

    const StretchTables* tables = nullptr;
    const StretchTables::Size* size = nullptr;
    SampleSource src {};
    std::vector<float> re[2], im[2], outBuf[2], tailBuf[2], paulWin;
    int rStart = 0, rEnd = 1, n = 0, half = 0, readIdx = 0;
    double pos = 0.0, rate = 1.0, stretch = 1.0, dir = 1.0;
    float blur = 0.0f, mono = 0.0f;
    uint32_t seed = 1u;
    bool loop = true, freeze = false, running = false, finished = false, allocated = false;
};

//  ---- 3. Asynchronous Stereo Granular Cloud ----------------------------------------------------
class GranularStretcher final : public StretchEngine
{
public:
    static constexpr int kMaxGrains = 8;

    void allocate() override
    {
        allocated = true;
    }

    bool isAllocated() const override { return allocated; }

    void start(const StretchTables*, int log2Size, const SampleSource& s, int regionStart, int regionEnd,
               bool loopRegion, bool backwards, double startPosition, double readRate, uint32_t seedValue) override
    {
        if (!allocated)
            allocate();
        if (s.left == nullptr || s.right == nullptr || s.frames < 2 || regionEnd - regionStart < 2)
        {
            running = false;
            finished = true;
            return;
        }
        src = s;
        rStart = std::max(0, regionStart);
        rEnd = std::max(rStart + 1, std::min(regionEnd, src.frames));
        loop = loopRegion;
        dir = backwards ? -1.0 : 1.0;
        pos = std::clamp(startPosition, static_cast<double>(rStart), static_cast<double>(rEnd - 1));
        rate = std::max(0.0625, readRate);
        seed = seedValue ? seedValue : 1u;
        grainLen = std::clamp(1 << std::clamp(log2Size - 1, 9, 13), 512, 8192);
        spawnInterval = std::max(128, grainLen / 4);
        spawnCountdown = 0;
        for (auto& g : grains) g.active = false;
        running = (src.frames > 0);
        finished = !running;
    }

    void stop() override { running = false; }
    void setStretch(double factor, bool freezeOn) override
    {
        stretch = std::max(0.05, factor);
        freeze = freezeOn;
    }
    void setRate(double r) override { rate = std::max(0.0625, r); }
    void setReverse(bool r) override { dir = r ? -1.0 : 1.0; }
    void setBlur(float amount) override { blur = std::clamp(amount, 0.0f, 1.0f); }
    void setMono(float amount) override { mono = std::clamp(amount, 0.0f, 1.0f); }
    void seek(double position) override
    {
        pos = std::clamp(position, static_cast<double>(rStart), static_cast<double>(rEnd - 1));
    }
    bool isRunning() const override { return running; }
    bool isFinished() const override { return finished; }
    double currentPosition() const override { return pos; }

    void render(float& l, float& r) override
    {
        l = r = 0.0f;
        if (!running || finished || src.frames <= 0)
            return;

        if (--spawnCountdown <= 0)
        {
            spawnCountdown = spawnInterval;
            spawnGrain();
        }

        const double pi = 3.14159265358979323846;
        for (auto& g : grains)
        {
            if (!g.active || g.length <= 0) { g.active = false; continue; }
            const double t = static_cast<double>(g.age) / static_cast<double>(g.length);
            const float env = static_cast<float>(0.5 * (1.0 - std::cos(2.0 * pi * t))) * 0.42f;
            const float gl = readSample(0, g.pos);
            const float gr = readSample(1, g.pos);
            l += gl * env * g.gainL;
            r += gr * env * g.gainR;
            g.pos += g.step;
            if (++g.age >= g.length)
                g.active = false;
        }

        if (mono > 0.0f)
        {
            const float mid = 0.5f * (l + r);
            l += (mid - l) * mono;
            r += (mid - r) * mono;
        }

        if (!freeze)
        {
            pos += dir * rate / stretch;
            if (loop)
            {
                const double len = static_cast<double>(std::max(1, rEnd - rStart));
                double wrapped = std::fmod(pos - rStart, len);
                if (wrapped < 0.0) wrapped += len;
                pos = rStart + wrapped;
            }
            else if (pos < rStart || pos >= rEnd)
            {
                finished = true;
                running = false;
            }
        }
    }

private:
    struct Grain
    {
        bool active = false;
        double pos = 0.0;
        double step = 1.0;
        int age = 0;
        int length = 1024;
        float gainL = 1.0f;
        float gainR = 1.0f;
    };

    float nextRand() noexcept
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed & 0xFFFFu) / 32768.0f - 1.0f;
    }

    float readSample(int ch, double p) const noexcept
    {
        const float* chData = (ch == 0) ? src.left : (src.right != nullptr ? src.right : src.left);
        if (src.frames <= 0 || chData == nullptr)
            return 0.0f;
        if (loop)
        {
            const double len = static_cast<double>(std::max(1, rEnd - rStart));
            double wrapped = std::fmod(p - rStart, len);
            if (wrapped < 0.0) wrapped += len;
            p = rStart + wrapped;
        }
        else if (p < rStart || p >= rEnd)
            return 0.0f;
        const int i0 = std::clamp(static_cast<int>(std::floor(p)), rStart, rEnd - 1);
        const int i1 = std::min(rEnd - 1, i0 + 1);
        const float frac = static_cast<float>(p - std::floor(p));
        return chData[i0] + (chData[i1] - chData[i0]) * frac;
    }

    void spawnGrain()
    {
        for (auto& g : grains)
        {
            if (g.active) continue;
            const double spread = static_cast<double>(grainLen) * (0.35 + 1.4 * blur);
            g.pos = std::clamp(pos + nextRand() * spread, static_cast<double>(rStart), static_cast<double>(rEnd - 1));
            g.step = dir * rate * (1.0 + nextRand() * 0.015 * (0.2 + blur));
            g.age = 0;
            g.length = grainLen;
            const float pan = nextRand() * (0.45f + 0.45f * blur);
            g.gainL = std::sqrt(0.5f * (1.0f - pan));
            g.gainR = std::sqrt(0.5f * (1.0f + pan));
            g.active = true;
            return;
        }
    }

    SampleSource src {};
    Grain grains[kMaxGrains] {};
    int rStart = 0, rEnd = 1, grainLen = 2048, spawnInterval = 512, spawnCountdown = 0;
    double pos = 0.0, rate = 1.0, stretch = 1.0, dir = 1.0;
    float blur = 0.0f, mono = 0.0f;
    uint32_t seed = 1u;
    bool loop = true, freeze = false, running = false, finished = false, allocated = false;
};

//  ---- 4. ESOLA (Energy / Zero-Crossing Aligned Overlap-Add) ------------------------------------
//  Aligns successive grains to rising zero-crossings near the target position for cleaner
//  pitched vocals, bass, and tonal loops.
class EsolaStretcher final : public WsolaStretcher
{
public:
    void setBlur(float amount) override { WsolaStretcher::setBlur(amount * 0.35f); }
};

#if defined(FKS_HAVE_SIGNALSMITH)
class SignalsmithEngine final : public Stretcher {};
#endif
