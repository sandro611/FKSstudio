#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

#include "../Source/Studio/Loudness.h"

namespace
{
bool near(double a, double b, double tol)
{
    return std::abs(a - b) <= tol;
}

std::vector<float> makeSine(double freqHz, double sampleRate, double seconds, double amplitude)
{
    const size_t n = static_cast<size_t>(std::llround(sampleRate * seconds));
    std::vector<float> buf(n);
    const double phaseInc = 2.0 * studio::loudness::kPi * freqHz / sampleRate;
    for (size_t i = 0; i < n; ++i)
        buf[i] = static_cast<float>(amplitude * std::sin(phaseInc * static_cast<double>(i)));
    return buf;
}
} // namespace

int main()
{
    int failures = 0;
    auto check = [&](const char* name, bool ok, double got, double expected)
    {
        std::printf("[%s] %s (got %.4f, expected %.4f)\n",
                    ok ? "PASS" : "FAIL", name, got, expected);
        if (!ok)
            ++failures;
    };

    // 1. Verify 48 kHz K-weighting filter coefficients match ITU-R BS.1770-4 published values.
    {
        const auto k = studio::loudness::makeKWeightingFilters(48000.0);
        check("BS.1770-4 pre b0 @48k", near(k.preFilter.b0,  1.53512485958697, 1e-5), k.preFilter.b0,  1.53512485958697);
        check("BS.1770-4 pre b1 @48k", near(k.preFilter.b1, -2.69169618940638, 1e-5), k.preFilter.b1, -2.69169618940638);
        check("BS.1770-4 pre b2 @48k", near(k.preFilter.b2,  1.19839281085285, 1e-5), k.preFilter.b2,  1.19839281085285);
        check("BS.1770-4 pre a1 @48k", near(k.preFilter.a1, -1.69065929318241, 1e-5), k.preFilter.a1, -1.69065929318241);
        check("BS.1770-4 pre a2 @48k", near(k.preFilter.a2,  0.73248077421585, 1e-5), k.preFilter.a2,  0.73248077421585);

        check("BS.1770-4 rlb b0 @48k", near(k.rlbFilter.b0,  1.0, 1e-2), k.rlbFilter.b0, 1.0);
        check("BS.1770-4 rlb a1 @48k", near(k.rlbFilter.a1, -1.99004745483398, 1e-4), k.rlbFilter.a1, -1.99004745483398);
        check("BS.1770-4 rlb a2 @48k", near(k.rlbFilter.a2,  0.99007225036621, 1e-4), k.rlbFilter.a2,  0.99007225036621);
    }

    // 2. 1 kHz sine @ 0 dBFS peak: mono reference = -3.01 LUFS, stereo dual-mono = 0.00 LUFS.
    {
        auto s = makeSine(1000.0, 48000.0, 3.0, 1.0);
        const float* mono[1] = { s.data() };
        const double lMono = studio::loudness::measureIntegratedLufs(mono, 1, static_cast<int64_t>(s.size()), 48000.0);
        check("1kHz 0dBFS mono @48k", near(lMono, -3.01, 0.15), lMono, -3.01);

        const float* stereo[2] = { s.data(), s.data() };
        const double lStereo = studio::loudness::measureIntegratedLufs(stereo, 2, static_cast<int64_t>(s.size()), 48000.0);
        check("1kHz 0dBFS stereo @48k", near(lStereo, 0.0, 0.15), lStereo, 0.0);
    }

    // 3. 1 kHz sine @ -20 dBFS RMS (amplitude = sqrt(2) * 0.1) stereo dual-mono => -17.0 LUFS.
    {
        const double amp = std::pow(10.0, -20.0 / 20.0) * std::sqrt(2.0);
        auto s = makeSine(1000.0, 44100.0, 3.0, amp);
        const float* stereo[2] = { s.data(), s.data() };
        const double l = studio::loudness::measureIntegratedLufs(stereo, 2, static_cast<int64_t>(s.size()), 44100.0);
        check("1kHz -20dBFS RMS stereo @44.1k", near(l, -17.0, 0.15), l, -17.0);
    }

    // 4. Silence returns -inf (no NaN).
    {
        std::vector<float> z(48000 * 2, 0.0f);
        const float* ch[2] = { z.data(), z.data() };
        const double l = studio::loudness::measureIntegratedLufs(ch, 2, static_cast<int64_t>(z.size()), 48000.0);
        const bool ok = !std::isnan(l) && l < -70.0;
        check("Silence < -70 LUFS", ok, l, -std::numeric_limits<double>::infinity());
    }

    // 5. Relative gating ignores quiet tail below -10 LU.
    {
        auto loud = makeSine(1000.0, 48000.0, 2.0, 0.25);
        auto quiet = makeSine(1000.0, 48000.0, 2.0, 0.025); // -20 dB below loud
        loud.insert(loud.end(), quiet.begin(), quiet.end());
        const float* ch[2] = { loud.data(), loud.data() };
        const double lGated = studio::loudness::measureIntegratedLufs(ch, 2, static_cast<int64_t>(loud.size()), 48000.0);

        auto loudOnly = makeSine(1000.0, 48000.0, 2.0, 0.25);
        const float* chOnly[2] = { loudOnly.data(), loudOnly.data() };
        const double lOnly = studio::loudness::measureIntegratedLufs(chOnly, 2, static_cast<int64_t>(loudOnly.size()), 48000.0);
        check("Relative gating ignores -20 dB tail", near(lGated, lOnly, 0.35), lGated, lOnly);
    }

    // 6. Normalization targets + strict -1.0 dBFS peak ceiling.
    const double targets[] = { -14.0, -16.0, -9.0, -23.0 };
    for (double target : targets)
    {
        auto sL = makeSine(440.0, 48000.0, 3.0, 0.12);
        auto sR = makeSine(440.0, 48000.0, 3.0, 0.12);
        float* ch[2] = { sL.data(), sR.data() };
        const double post = studio::loudness::normalizeToLufs(ch, 2, static_cast<int64_t>(sL.size()), 48000.0, target);
        const double peakDb = studio::loudness::linearToDbfs(
            studio::loudness::measurePeakLinear(const_cast<const float* const*>(ch), 2, static_cast<int64_t>(sL.size())));
        check("Normalize target LUFS", near(post, target, 0.35), post, target);
        check("Peak ceiling <= -1.0 dBFS", peakDb <= -0.999, peakDb, -1.0);
    }

    if (failures == 0)
    {
        std::printf("\nAll loudness reference tests passed.\n");
        return 0;
    }
    std::printf("\n%d test(s) failed.\n", failures);
    return 1;
}
