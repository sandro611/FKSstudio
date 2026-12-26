#pragma once

#include <JuceHeader.h>
#include "StemSeparatorDSP.h"

#include <array>
#include <atomic>

namespace stems
{
struct StemAnalysisStats
{
    std::array<float, kNumStems> peakDb {};
    std::array<float, kNumStems> energyPct {};
    double durationSeconds = 0.0;
    juce::String sourceName;
    bool hasFileAnalysis = false;
};

class StemAnalyzerAudioProcessor final : public juce::AudioPluginInstance
{
public:
    StemAnalyzerAudioProcessor();
    ~StemAnalyzerAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "StemAnalyzer"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;
    void fillInPluginDescription(juce::PluginDescription& description) const override;

    // Live analysis meters & audition solo/mute
    float consumeStemPeak(int stem);
    float getStemEnergyPct(int stem) const;
    void setFocus(float newFocus) { focus.store(juce::jlimit(0.0f, 1.0f, newFocus), std::memory_order_relaxed); }
    float getFocus() const { return focus.load(std::memory_order_relaxed); }

    void setAuditionSolo(int stem); // -1 = all (normal pass-through)
    int getAuditionSolo() const { return auditionSolo.load(std::memory_order_relaxed); }

    // Offline file analysis + stem export (runs on message/background thread)
    bool analyzeAudioFile(const juce::File& file, StemAnalysisStats& outStats, juce::String& errorOut);
    bool exportSeparatedStems(const juce::File& sourceFile, const juce::File& outputDir, juce::String& errorOut);

    StemAnalysisStats getLastFileStats() const;

private:
    StemSeparatorDSP dsp;
    std::atomic<float> focus { 0.65f };
    std::atomic<int> auditionSolo { -1 }; // -1 = full mix pass-through
    std::array<std::atomic<float>, kNumStems> livePeak {};
    std::array<std::atomic<float>, kNumStems> liveEnergy {};

    mutable juce::SpinLock statsLock;
    StemAnalysisStats lastFileStats;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StemAnalyzerAudioProcessor)
};
} // namespace stems
