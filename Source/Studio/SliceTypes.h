#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace studio::slicescr
{
namespace SliceConfig
{
    static constexpr int kMaxSlices = 16;
    static constexpr int kMaxVoices = 12;
    static constexpr int kWaveformPoints = 800;

    inline juce::String sliceParamId(int sliceIndex, const char* suffix)
    {
        return "s" + juce::String(sliceIndex) + "_" + suffix;
    }
}

struct SampleData
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
    juce::String filePath;
    std::vector<float> minPeaks;
    std::vector<float> maxPeaks;

    int getNumSamples() const noexcept { return buffer.getNumSamples(); }
    bool isValid() const noexcept { return buffer.getNumSamples() > 0 && buffer.getNumChannels() > 0; }
};

struct SliceLayout
{
    int numSlices = 8;
    std::array<int, SliceConfig::kMaxSlices> starts{};
    std::array<int, SliceConfig::kMaxSlices> ends{};
    std::array<int, SliceConfig::kMaxSlices> scrambleOrder{};

    SliceLayout()
    {
        for (int i = 0; i < SliceConfig::kMaxSlices; ++i)
            scrambleOrder[static_cast<size_t>(i)] = i;
    }
};

struct SliceParamPtrs
{
    std::atomic<float>* attack = nullptr;
    std::atomic<float>* decay = nullptr;
    std::atomic<float>* sustain = nullptr;
    std::atomic<float>* release = nullptr;
    std::atomic<float>* filterType = nullptr;
    std::atomic<float>* cutoff = nullptr;
    std::atomic<float>* resonance = nullptr;
    std::atomic<float>* drive = nullptr;
    std::atomic<float>* crush = nullptr;
    std::atomic<float>* pitch = nullptr;
    std::atomic<float>* pan = nullptr;
    std::atomic<float>* gain = nullptr;
};
} // namespace studio::slicescr
