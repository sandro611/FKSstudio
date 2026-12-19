#pragma once

//  TrackerEngine.h
//
//  The sample/effects engine, written without any JUCE types so it can be
//  compiled and tested on its own (see Tests/engine_test.cpp).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ft
{
constexpr int kTicksPerLine  = 6;
constexpr int kMaxSlicePoints = 33;
constexpr double kLinesPerBeat = 4.0;

enum CommandId
{
    kNone = 0,
    kExtend,
    kVibrato,
    kArpeggio,
    kRoll,
    kDelay,
    kCut,
    kSlideUp,
    kSlideDown,
    kTremolo,
    kVolumeSlide,
    kPan,
    kSampleOffset,
    kRetrigger,
    kReverse,
    kStretch,
    kStretchWindow,
    kLevel,
    kNumCommands
};

enum StretchAlgorithm
{
    kAlgoPaulstretch = 0,
    kAlgoWsola,
    kAlgoPaulstretchCpp,
    kAlgoHpss,
    kAlgoSms,
    kAlgoGranular,
    kAlgoEsola,
    kNumStretchAlgorithms
};

struct CommandExtras { int e1 = 0, e2 = 0, e3 = 0, e4 = 0; };

inline float fastTanh(float x)
{
    if (x > 4.97f)  return 1.0f;
    if (x < -4.97f) return -1.0f;
    const float x2 = x * x;
    const float num = x * (135135.0f + x2 * (17325.0f + x2 * (378.0f + x2)));
    const float den = 135135.0f + x2 * (62370.0f + x2 * (3150.0f + x2 * 28.0f));
    return num / den;
}

struct SampleSource
{
    const float* left = nullptr;
    const float* right = nullptr;
    int frames = 0;
    double sampleRate = 44100.0;
};

class StretchTables
{
public:
    static constexpr int kMinLog2 = 11;   // 2048
    static constexpr int kMaxLog2 = 15;   // 32768
    static constexpr int kNumSizes = kMaxLog2 - kMinLog2 + 1;
    static constexpr int kPhaseSteps = 4096;

    struct Size
    {
        int n = 0;
        std::vector<float> window, cosT, sinT;
        std::vector<int> rev;
    };

    void prepare()
    {
        if (ready) return;
        const double pi = 3.14159265358979323846;
        for (int p = 0; p < kPhaseSteps; ++p)
        {
            phaseCos[static_cast<size_t>(p)] = static_cast<float>(std::cos(2.0 * pi * p / kPhaseSteps));
            phaseSin[static_cast<size_t>(p)] = static_cast<float>(std::sin(2.0 * pi * p / kPhaseSteps));
        }
        for (int l = kMinLog2; l <= kMaxLog2; ++l)
        {
            auto& s = sizes[static_cast<size_t>(l - kMinLog2)];
            const int n = 1 << l;
            s.n = n;
            s.window.resize(static_cast<size_t>(n));
            s.cosT.resize(static_cast<size_t>(n / 2));
            s.sinT.resize(static_cast<size_t>(n / 2));
            s.rev.resize(static_cast<size_t>(n));
            for (int i = 0; i < n; ++i)
                s.window[static_cast<size_t>(i)] = static_cast<float>(std::sin(pi * (i + 0.5) / n));
            for (int k = 0; k < n / 2; ++k)
            {
                s.cosT[static_cast<size_t>(k)] = static_cast<float>(std::cos(2.0 * pi * k / n));
                s.sinT[static_cast<size_t>(k)] = static_cast<float>(-std::sin(2.0 * pi * k / n));
            }
            for (int i = 0; i < n; ++i)
            {
                int r = 0;
                for (int b = 0; b < l; ++b)
                    if (i & (1 << b)) r |= 1 << (l - 1 - b);
                s.rev[static_cast<size_t>(i)] = r;
            }
        }
        ready = true;
    }

    const Size& size(int log2) const
    {
        return sizes[static_cast<size_t>(std::clamp(log2, kMinLog2, kMaxLog2) - kMinLog2)];
    }
    bool isReady() const { return ready; }

    std::array<float, kPhaseSteps> phaseCos {}, phaseSin {};

private:
    std::array<Size, kNumSizes> sizes;
    bool ready = false;
};

inline void fftTransform(const StretchTables::Size& t, float* re, float* im, bool inverse)
{
    const int n = t.n;
    for (int i = 0; i < n; ++i)
    {
        const int j = t.rev[static_cast<size_t>(i)];
        if (j > i) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (int len = 2; len <= n; len <<= 1)
    {
        const int half = len >> 1;
        const int step = n / len;
        for (int i = 0; i < n; i += len)
        {
            for (int k = 0; k < half; ++k)
            {
                const float wr = t.cosT[static_cast<size_t>(k * step)];
                const float wi = inverse ? -t.sinT[static_cast<size_t>(k * step)]
                                         :  t.sinT[static_cast<size_t>(k * step)];
                const int a = i + k;
                const int b = a + half;
                const float tr = re[b] * wr - im[b] * wi;
                const float ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr; im[a] += ti;
            }
        }
    }
}

class Stretcher
{
public:
    void allocate()
    {
        const size_t maxN = static_cast<size_t>(1) << StretchTables::kMaxLog2;
        for (size_t c = 0; c < 2; ++c)
        {
            re[c].assign(maxN, 0.0f); im[c].assign(maxN, 0.0f);
            outBuf[c].assign(maxN / 2, 0.0f); tail[c].assign(maxN / 2, 0.0f);
        }
        mag.assign(maxN / 2 + 1, 0.0f);
        magRight.assign(maxN / 2 + 1, 0.0f);
        magTmp.assign(maxN / 2 + 1, 0.0f);
        prefix.assign(maxN / 2 + 2, 0.0);
    }

    bool isAllocated() const { return !re[0].empty(); }

    void start(const StretchTables* t, int log2Size, const SampleSource& s, int regionStart, int regionEnd,
               bool loopRegion, bool backwards, double startPosition, double readRate, uint32_t seedValue)
    {
        if (t == nullptr || !t->isReady() || !isAllocated() || regionEnd - regionStart < 2)
        { running = false; finished = true; return; }
        tables = t; size = &t->size(log2Size);
        n = size->n; half = n / 2;
        src = s; rs = regionStart; rend = regionEnd; loop = loopRegion; reverse = backwards;
        pos = startPosition; rate = readRate; seed = seedValue | 1u;
        for (size_t c = 0; c < 2; ++c)
            std::fill(tail[c].begin(), tail[c].begin() + half, 0.0f);
        outIndex = half; exhausted = false; finished = false; running = true;
    }

    void stop() { running = false; }
    void setStretch(double factor, bool freezeOn) { stretch = std::max(0.01, factor); freeze = freezeOn; }
    void setRate(double r) { rate = r; }
    void setReverse(bool r) { reverse = r; }
    void setBlur(float amount) { blur = std::clamp(amount, 0.0f, 1.0f); }
    void setMono(float amount) { mono = std::clamp(amount, 0.0f, 1.0f); }
    void seek(double position) { pos = position; }
    bool isRunning() const { return running; }
    bool isFinished() const { return finished; }

    double currentPosition() const
    {
        const double centre = pos + (reverse ? -1.0 : 1.0) * half * rate;
        return std::clamp(centre, static_cast<double>(rs), static_cast<double>(std::max(rs, rend - 1)));
    }

    void render(float& l, float& r)
    {
        if (!running || finished) { l = r = 0.0f; return; }
        if (outIndex >= half) generateHop();
        l = outBuf[0][static_cast<size_t>(outIndex)];
        r = outBuf[1][static_cast<size_t>(outIndex)];
        if (++outIndex >= half && exhausted) finished = true;
    }

    static constexpr float kOutputGain = 1.41421356f;

private:
    uint32_t nextRandomBits()
    {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed;
    }

    void fillWindows(float* left, float* right, bool& inside)
    {
        const double dir = reverse ? -1.0 : 1.0;
        const double step = dir * rate;
        const double len = static_cast<double>(rend - rs);
        const float* w = size->window.data();
        double rel = pos - rs;
        if (loop) { rel = std::fmod(rel, len); if (rel < 0.0) rel += len; }
        for (int i = 0; i < n; ++i)
        {
            double r = rel; rel += step;
            if (loop) { while (r >= len) r -= len; while (r < 0.0) r += len; }
            else if (r < 0.0 || r >= len) { left[i] = right[i] = 0.0f; continue; }
            inside = true;
            int i0 = static_cast<int>(r);
            if (i0 >= static_cast<int>(len)) i0 = static_cast<int>(len) - 1;
            const float f = static_cast<float>(r - i0);
            int i1 = i0 + 1;
            if (i1 >= static_cast<int>(len)) i1 = loop ? 0 : static_cast<int>(len) - 1;
            left[i] = (src.left[rs + i0] * (1.0f - f) + src.left[rs + i1] * f) * w[i];
            right[i] = (src.right[rs + i0] * (1.0f - f) + src.right[rs + i1] * f) * w[i];
        }
    }

    void blurMagnitudes(float* m)
    {
        const int count = half + 1;
        const int radius = std::max(1, static_cast<int>(std::lround(static_cast<double>(blur) * blur * (n / 64.0))));
        float* out = magTmp.data();
        prefix[0] = 0.0; double before = 0.0;
        for (int i = 0; i < count; ++i)
        {
            prefix[static_cast<size_t>(i + 1)] = prefix[static_cast<size_t>(i)] + m[i];
            before += static_cast<double>(m[i]) * m[i];
        }
        double after = 0.0;
        for (int k = 0; k < count; ++k)
        {
            const int lo = std::max(0, k - radius);
            const int hi = std::min(count - 1, k + radius);
            out[k] = static_cast<float>((prefix[static_cast<size_t>(hi + 1)] - prefix[static_cast<size_t>(lo)]) / (hi - lo + 1));
            after += static_cast<double>(out[k]) * out[k];
        }
        const float scale = after > 1.0e-20 ? static_cast<float>(std::sqrt(before / after)) : 1.0f;
        for (int k = 0; k < count; ++k) m[k] = out[k] * scale;
    }

    void generateHop()
    {
        bool inside = false;
        const float* w = size->window.data();
        float* A = re[0].data(); float* B = im[0].data();
        float* magL = mag.data(); float* magR = magRight.data();
        fillWindows(A, B, inside);
        fftTransform(*size, A, B, false);
        const int mask = n - 1;
        for (int k = 0; k <= half; ++k)
        {
            const float zr = A[k], zi = B[k];
            const float cr = A[(n - k) & mask], ci = B[(n - k) & mask];
            const float lr = 0.5f * (zr + cr), li = 0.5f * (zi - ci);
            const float rr = 0.5f * (zi + ci), ri = 0.5f * (cr - zr);
            magL[k] = std::sqrt(lr * lr + li * li);
            magR[k] = std::sqrt(rr * rr + ri * ri);
        }
        if (blur > 0.0f) { blurMagnitudes(magL); blurMagnitudes(magR); }
        const float wide = 1.0f - mono;
        const float* cosTable = tables->phaseCos.data();
        const float* sinTable = tables->phaseSin.data();
        constexpr int phaseMask = StretchTables::kPhaseSteps - 1;
        A[0] = magL[0]; B[0] = magR[0]; A[half] = magL[half]; B[half] = magR[half];
        for (int k = 1; k < half; ++k)
        {
            const int angleL = static_cast<int>(nextRandomBits() >> 20) & phaseMask;
            int angleR = angleL;
            if (wide > 0.0f)
                angleR = (angleL + static_cast<int>(wide * static_cast<float>(nextRandomBits() >> 20))) & phaseMask;
            const float lr = magL[k] * cosTable[angleL], li = magL[k] * sinTable[angleL];
            const float rr = magR[k] * cosTable[angleR], ri = magR[k] * sinTable[angleR];
            A[k] = lr - ri; B[k] = li + rr; A[n - k] = lr + ri; B[n - k] = rr - li;
        }
        fftTransform(*size, A, B, true);
        const float g = kOutputGain / static_cast<float>(n);
        for (int c = 0; c < 2; ++c)
        {
            const float* in = c == 0 ? A : B;
            float* o = outBuf[static_cast<size_t>(c)].data();
            float* t = tail[static_cast<size_t>(c)].data();
            for (int i = 0; i < half; ++i)
            {
                o[i] = t[i] + in[i] * w[i] * g;
                t[i] = in[half + i] * w[half + i] * g;
            }
        }
        if (!loop && !inside) exhausted = true;
        const double dir = reverse ? -1.0 : 1.0;
        if (!freeze) pos += dir * static_cast<double>(half) * rate / stretch;
        if (loop)
        {
            const double len = static_cast<double>(rend - rs);
            double rel = std::fmod(pos - rs, len);
            if (rel < 0.0) rel += len;
            pos = rs + rel;
        }
        outIndex = 0;
    }

    const StretchTables* tables = nullptr;
    const StretchTables::Size* size = nullptr;
    SampleSource src;
    int rs = 0, rend = 0, n = 0, half = 0, outIndex = 0;
    bool loop = false, reverse = false, running = false, finished = true, exhausted = false, freeze = false;
    double pos = 0.0, rate = 1.0, stretch = 1.0;
    float blur = 0.0f, mono = 0.0f;
    uint32_t seed = 1u;
    std::array<std::vector<float>, 2> re, im, outBuf, tail;
    std::vector<float> mag, magRight, magTmp;
    std::vector<double> prefix;
};

class Warper
{
public:
    static constexpr int kGrain = 2048;
    static constexpr int kHop = kGrain / 2;
    static constexpr int kRing = 8192;

    void allocate()
    {
        window.resize(kGrain);
        for (int i = 0; i < kGrain; ++i)
            window[static_cast<size_t>(i)] = 0.5f - 0.5f * static_cast<float>(std::cos(6.283185307179586 * i / kGrain));
        for (size_t c = 0; c < 2; ++c)
        { ring[c].assign(kRing, 0.0f); tail[c].assign(kHop, 0.0f); grain[c].assign(kGrain, 0.0f); }
    }

    bool isAllocated() const { return !window.empty(); }

    void start(const SampleSource& s, int regionStart, int regionEnd, bool loopRegion, bool backwards, double startPos)
    {
        src = s; rs = regionStart; re = std::max(regionStart + 1, regionEnd);
        loop = loopRegion; dir = backwards ? -1 : 1; nominal = startPos;
        first = true; ringWrite = 0; readPos = 0.0; endIndex = -1;
        finished = !isAllocated(); prevChosen = 0;
        for (size_t c = 0; c < 2; ++c) std::fill(tail[c].begin(), tail[c].end(), 0.0f);
    }

    bool isFinished() const { return finished; }
    double position() const { return nominal; }

    void render(float& l, float& r, double rate, double speed)
    {
        if (finished || !isAllocated()) { l = r = 0.0f; return; }
        const auto base = static_cast<long>(std::floor(readPos));
        while (endIndex < 0 && ringWrite < base + 3) generateHop(speed);
        const auto f = static_cast<float>(readPos - static_cast<double>(base));
        l = cubic(0, base, f); r = cubic(1, base, f);
        readPos += rate;
        if (endIndex >= 0 && readPos >= static_cast<double>(endIndex)) finished = true;
    }

private:
    float readRing(size_t c, long index) const
    {
        if (index < 0 || index >= ringWrite) return 0.0f;
        return ring[c][static_cast<size_t>(index) & (kRing - 1)];
    }

    float cubic(size_t c, long base, float f) const
    {
        const float y0 = readRing(c, base - 1); const float y1 = readRing(c, base);
        const float y2 = readRing(c, base + 1); const float y3 = readRing(c, base + 2);
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    bool resolve(long& index) const
    {
        if (loop)
        {
            const long len = re - rs;
            long rel = (index - rs) % len;
            if (rel < 0) rel += len;
            index = rs + rel;
            return true;
        }
        return index >= rs && index < re;
    }

    float monoAt(long index) const
    {
        if (!resolve(index)) return 0.0f;
        return 0.5f * (src.left[index] + src.right[index]);
    }

    long findBestStart(long nominalIndex, long target) const
    {
        constexpr int refCount = kHop / 4;
        std::array<float, refCount> ref {};
        const long reach = 4L * (refCount - 1);
        const long lowest = std::min(nominalIndex - 512, target) - (dir < 0 ? reach : 0);
        const long highest = std::max(nominalIndex + 512, target) + (dir > 0 ? reach : 0);
        const bool direct = lowest >= rs && highest < re;
        const float* left = src.left; const float* right = src.right;
        const auto at = [&](long index) { return direct ? 0.5f * (left[index] + right[index]) : monoAt(index); };
        for (int j = 0; j < refCount; ++j)
            ref[static_cast<size_t>(j)] = at(target + static_cast<long>(dir) * 4 * j);
        const auto score = [&](long candidate)
        {
            double dot = 0.0, energy = 1.0e-9;
            for (int j = 0; j < refCount; ++j)
            {
                const double v = at(candidate + static_cast<long>(dir) * 4 * j);
                dot += v * ref[static_cast<size_t>(j)]; energy += v * v;
            }
            return dot / std::sqrt(energy);
        };
        long best = nominalIndex; double bestScore = -1.0e30;
        for (int k = -64; k <= 64; ++k)
        {
            const long candidate = nominalIndex + 8L * k;
            const double s = score(candidate);
            if (s > bestScore) { bestScore = s; best = candidate; }
        }
        const long coarse = best;
        for (int d = -7; d <= 7; ++d)
        {
            if (d == 0) continue;
            const double s = score(coarse + d);
            if (s > bestScore) { bestScore = s; best = coarse + d; }
        }
        return best;
    }

    void generateHop(double speed)
    {
        const auto nominalIndex = static_cast<long>(std::lround(nominal));
        long chosen = nominalIndex;
        if (!first) chosen = findBestStart(nominalIndex, prevChosen + static_cast<long>(dir) * kHop);
        const bool grainInside = loop || (dir > 0 ? chosen < re : chosen >= rs);
        for (int i = 0; i < kGrain; ++i)
        {
            long index = chosen + static_cast<long>(dir) * i;
            float l = 0.0f, r = 0.0f;
            if (resolve(index)) { l = src.left[index]; r = src.right[index]; }
            const float w = (first && i < kHop) ? 1.0f : window[static_cast<size_t>(i)];
            grain[0][static_cast<size_t>(i)] = l * w; grain[1][static_cast<size_t>(i)] = r * w;
        }
        for (size_t c = 0; c < 2; ++c)
        {
            for (int i = 0; i < kHop; ++i)
                ring[c][static_cast<size_t>(ringWrite + i) & (kRing - 1)] = tail[c][static_cast<size_t>(i)] + grain[c][static_cast<size_t>(i)];
            for (int i = 0; i < kHop; ++i)
                tail[c][static_cast<size_t>(i)] = grain[c][static_cast<size_t>(kHop + i)];
        }
        ringWrite += kHop; prevChosen = chosen; first = false;
        nominal += static_cast<double>(dir) * kHop * speed;
        if (loop)
        {
            const double len = static_cast<double>(re - rs);
            double rel = std::fmod(nominal - rs, len);
            if (rel < 0.0) rel += len;
            nominal = rs + rel;
            long wrapped = prevChosen; resolve(wrapped); prevChosen = wrapped;
        }
        if (!grainInside && endIndex < 0) endIndex = ringWrite;
    }

    SampleSource src;
    int rs = 0, re = 1, dir = 1;
    bool loop = true, first = true, finished = true;
    double nominal = 0.0, readPos = 0.0;
    long ringWrite = 0, endIndex = -1, prevChosen = 0;
    std::vector<float> window;
    std::array<std::vector<float>, 2> ring, tail, grain;
};

//  Paulstretch C++ (fixed 16384 window, 4x overlap)
class PaulstretchCppStretcher
{
public:
    static constexpr int kWinLog2 = 14;
    static constexpr int kOverlap = 4;
    void allocate() { st.allocate(); }
    bool isAllocated() const { return st.isAllocated(); }
    void start(const StretchTables* t, const SampleSource& s, int rs, int re, bool loopRegion, bool back, double startPos, double readRate, uint32_t seed)
    { st.start(t, kWinLog2, s, rs, re, loopRegion, back, startPos, readRate, seed); }
    void stop() { st.stop(); }
    void setStretch(double factor, bool freeze) { st.setStretch(factor, freeze); }
    void setRate(double r) { st.setRate(r); }
    void setReverse(bool r) { st.setReverse(r); }
    void setBlur(float a) { st.setBlur(a); }
    void setMono(float a) { st.setMono(a); }
    void seek(double p) { st.seek(p); }
    bool isRunning() const { return st.isRunning(); }
    bool isFinished() const { return st.isFinished(); }
    double currentPosition() const { return st.currentPosition(); }
    void render(float& l, float& r) { st.render(l, r); }
private:
    Stretcher st;
};

//  HPSS (harmonic/percussive separation)
class HpssStretcher
{
public:
    static constexpr int kN = 2048;
    static constexpr int kH = kN / 2;
    static constexpr int kHop = 512;
    static constexpr int kRing = 8192;

    void allocate()
    {
        win.resize(kN);
        for (int i = 0; i < kN; ++i)
            win[static_cast<size_t>(i)] = 0.5f - 0.5f * static_cast<float>(std::cos(6.283185307179586 * i / kN));
        ringL.assign(kRing, 0.0f); ringR.assign(kRing, 0.0f);
        tailL.assign(kHop, 0.0f); tailR.assign(kHop, 0.0f);
        magL.assign(kH + 1, 0.0f); magR.assign(kH + 1, 0.0f);
        harmL.assign(kH + 1, 0.0f); harmR.assign(kH + 1, 0.0f);
        prevL.assign(kH + 1, 0.0f); prevR.assign(kH + 1, 0.0f);
    }

    bool isAllocated() const { return !win.empty(); }

    void start(const StretchTables* t, const SampleSource& s, int rs, int re, bool loopRegion, bool back, double startPos, double readRate, uint32_t seed)
    {
        tables = t; src = s; rs0 = rs; re0 = std::max(rs + 1, re);
        loop = loopRegion; rev = back; pos = startPos; rate = readRate;
        stretch = 1.0; freeze = false; finished = false;
        rngState = seed | 1u; ringWrite = 0; readPos = 0.0;
        std::fill(tailL.begin(), tailL.end(), 0.0f); std::fill(tailR.begin(), tailR.end(), 0.0f);
        std::fill(prevL.begin(), prevL.end(), 0.0f); std::fill(prevR.begin(), prevR.end(), 0.0f);
    }

    void stop() { finished = true; }
    void setStretch(double factor, bool freezeOn) { stretch = std::max(0.01, factor); freeze = freezeOn; }
    void setRate(double r) { rate = r; }
    void setReverse(bool r) { rev = r; }
    void setBlur(float) {}
    void setMono(float) {}
    void seek(double p) { pos = p; }
    bool isRunning() const { return !finished; }
    bool isFinished() const { return finished; }
    double currentPosition() const
    { return std::clamp(pos, static_cast<double>(rs0), static_cast<double>(std::max(rs0, re0 - 1))); }

    void render(float& l, float& r)
    {
        if (finished) { l = r = 0.0f; return; }
        const auto base = static_cast<long>(std::floor(readPos));
        while (ringWrite < base + 3) generateHop();
        const float f = static_cast<float>(readPos - static_cast<double>(base));
        const size_t i0 = static_cast<size_t>(base) & (kRing - 1);
        const size_t i1 = static_cast<size_t>(base + 1) & (kRing - 1);
        l = ringL[i0] * (1.0f - f) + ringL[i1] * f;
        r = ringR[i0] * (1.0f - f) + ringR[i1] * f;
        readPos += rate;
    }

private:
    uint32_t nextRand()
    { rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5; return rngState; }

    void generateHop()
    {
        const StretchTables::Size* sz = &tables->size(StretchTables::kMinLog2); // n = 2048
        std::array<float, kN> reL {}, imL {}, reR {}, imR {};
        const double dir = rev ? -1.0 : 1.0;
        const double len = static_cast<double>(re0 - rs0);
        double rel = pos - rs0;
        if (loop) { rel = std::fmod(rel, len); if (rel < 0.0) rel += len; }
        for (int i = 0; i < kN; ++i)
        {
            double rr = rel; rel += dir * rate;
            if (loop) { while (rr >= len) rr -= len; while (rr < 0.0) rr += len; }
            else if (rr < 0.0 || rr >= len) continue;
            const int i0 = static_cast<int>(rr);
            const float f = static_cast<float>(rr - i0);
            const int i1 = i0 + 1 < static_cast<int>(len) ? i0 + 1 : (loop ? 0 : static_cast<int>(len) - 1);
            const float w = win[static_cast<size_t>(i)];
            reL[static_cast<size_t>(i)] = (src.left[rs0 + i0] * (1.0f - f) + src.left[rs0 + i1] * f) * w;
            reR[static_cast<size_t>(i)] = (src.right[rs0 + i0] * (1.0f - f) + src.right[rs0 + i1] * f) * w;
        }
        fftTransform(*sz, reL.data(), imL.data(), false);
        fftTransform(*sz, reR.data(), imR.data(), false);

        for (int k = 0; k <= kH; ++k)
        {
            const float ml = std::sqrt(reL[static_cast<size_t>(k)] * reL[static_cast<size_t>(k)] + imL[static_cast<size_t>(k)] * imL[static_cast<size_t>(k)]);
            const float mr = std::sqrt(reR[static_cast<size_t>(k)] * reR[static_cast<size_t>(k)] + imR[static_cast<size_t>(k)] * imR[static_cast<size_t>(k)]);
            magL[static_cast<size_t>(k)] = ml; magR[static_cast<size_t>(k)] = mr;
            const float medT = std::max(prevL[static_cast<size_t>(k)], ml);
            const float medF = (k > 0 && k < kH) ? std::max