#pragma once
#include <JuceHeader.h>
#include <array>
#include <vector>

namespace studio::fluxrack
{
class FluxRackAudioProcessor final : public juce::AudioPluginInstance
{
public:
    FluxRackAudioProcessor();
    ~FluxRackAudioProcessor() override = default;

    void fillInPluginDescription(juce::PluginDescription& desc) const override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "FluxRack"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 12.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    using APVTS = juce::AudioProcessorValueTreeState;
    APVTS parameters;
    static APVTS::ParameterLayout createParameterLayout();

private:
    static constexpr int effectCount = 8;
    std::array<std::array<std::vector<float>, 2>, effectCount> rings;
    std::array<int, effectCount> write{};
    std::array<std::array<float, 4>, 2> phaserState{};
    std::array<float, 2> reverbFilter{};
    double sr = 44100.0;
    float read(const std::vector<float>&, float delaySamples) const noexcept;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FluxRackAudioProcessor)
};
} // namespace studio::fluxrack
