#pragma once

#include <JuceHeader.h>

#include <array>
#include <atomic>
#include <functional>
#include <vector>

namespace mixercore
{
inline constexpr int kMaxPatchInputs = 16;

struct PatchSourceInfo
{
    int laneIndex = -1;
    juce::String name;
    float peak = 0.0f;
    bool hasLiveSignal = false;
};

struct PatchInputSlot
{
    std::atomic<int> sourceLaneIndex { -1 }; // -1 = unassigned, 0..N-1 = engine lane index
    std::atomic<float> gain { 1.0f };        // 0.0 .. 2.0
    std::atomic<bool> mute { false };
    std::atomic<float> peak { 0.0f };        // live peak updated by engine audio thread
};

class MixerCoreAudioProcessor final : public juce::AudioPluginInstance
{
public:
    MixerCoreAudioProcessor();
    ~MixerCoreAudioProcessor() override = default;

    // AudioProcessor overrides
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MixerCore"; }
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

    // Host patch-bay bridge (set by StudioEngine on message thread)
    void setHostLaneIndex(int index) { hostLaneIndex.store(index, std::memory_order_relaxed); }
    int getHostLaneIndex() const { return hostLaneIndex.load(std::memory_order_relaxed); }

    void setHostLaneListProvider(std::function<std::vector<PatchSourceInfo>()> provider)
    {
        hostLaneListProvider = std::move(provider);
    }

    std::vector<PatchSourceInfo> queryAvailableSources() const
    {
        if (hostLaneListProvider != nullptr)
            return hostLaneListProvider();
        return {};
    }

    // Patch bay controls (thread-safe atomics)
    int getInputSourceLane(int slot) const;
    void setInputSourceLane(int slot, int laneIndex);

    float getInputGain(int slot) const;
    void setInputGain(int slot, float newGain);

    bool isInputMuted(int slot) const;
    void setInputMuted(int slot, bool shouldMute);

    float consumeInputPeak(int slot);

    int getTargetLaneIndex() const { return targetLaneIndex.load(std::memory_order_relaxed); }
    void setTargetLaneIndex(int laneIndex) { targetLaneIndex.store(laneIndex, std::memory_order_relaxed); }

    bool isLocalOutMuted() const { return muteLocalOut.load(std::memory_order_relaxed); }
    void setLocalOutMuted(bool shouldMute) { muteLocalOut.store(shouldMute, std::memory_order_relaxed); }

    float getOutputGain() const { return outputGain.load(std::memory_order_relaxed); }
    void setOutputGain(float g) { outputGain.store(juce::jlimit(0.0f, 2.0f, g), std::memory_order_relaxed); }

    bool isMonoSum() const { return monoSum.load(std::memory_order_relaxed); }
    void setMonoSum(bool mono) { monoSum.store(mono, std::memory_order_relaxed); }

    void reportInputPeakFromAudio(int slot, float mag);
    void reportOutputPeakFromAudio(float mag);
    float consumeOutputPeak();

    std::array<PatchInputSlot, kMaxPatchInputs>& getInputSlots() { return inputs; }
    const std::array<PatchInputSlot, kMaxPatchInputs>& getInputSlots() const { return inputs; }

private:
    std::array<PatchInputSlot, kMaxPatchInputs> inputs;
    std::atomic<int> hostLaneIndex { -1 };
    std::atomic<int> targetLaneIndex { -1 }; // -1 = keep on local lane / Master
    std::atomic<bool> muteLocalOut { false };
    std::atomic<float> outputGain { 1.0f };
    std::atomic<bool> monoSum { false };
    std::atomic<float> outPeak { 0.0f };

    std::function<std::vector<PatchSourceInfo>()> hostLaneListProvider;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerCoreAudioProcessor)
};
} // namespace mixercore
