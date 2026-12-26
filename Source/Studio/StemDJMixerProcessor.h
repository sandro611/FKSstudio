#pragma once

#include <JuceHeader.h>
#include "StemSeparatorDSP.h"

#include <array>
#include <atomic>

namespace stems
{
class StemDJMixerAudioProcessor final : public juce::AudioPluginInstance
{
public:
    StemDJMixerAudioProcessor();
    ~StemDJMixerAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "StemDJMixer"; }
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

    float getStemGain(int stem) const;
    void setStemGain(int stem, float g);

    bool isStemKilled(int stem) const;
    void setStemKilled(int stem, bool killed);

    bool isStemSoloed(int stem) const;
    void setStemSoloed(int stem, bool soloed);

    float getFocus() const { return focus.load(std::memory_order_relaxed); }
    void setFocus(float f) { focus.store(juce::jlimit(0.0f, 1.0f, f), std::memory_order_relaxed); }

    float getOutputGain() const { return outputGain.load(std::memory_order_relaxed); }
    void setOutputGain(float g) { outputGain.store(juce::jlimit(0.0f, 2.0f, g), std::memory_order_relaxed); }

    void applyMacroInstrumental();
    void applyMacroAcapella();
    void applyMacroBeatOnly();
    void resetAllStems();

    float consumeStemPeak(int stem);
    float consumeOutputPeak();

private:
    StemSeparatorDSP dsp;
    std::array<std::atomic<float>, kNumStems> stemGain {};
    std::array<std::atomic<bool>, kNumStems> stemKill {};
    std::array<std::atomic<bool>, kNumStems> stemSolo {};
    std::array<std::atomic<float>, kNumStems> stemPeak {};
    std::array<float, kNumStems> smoothedGain {};
    std::atomic<float> focus { 0.65f };
    std::atomic<float> outputGain { 1.0f };
    std::atomic<float> outPeak { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StemDJMixerAudioProcessor)
};
} // namespace stems
