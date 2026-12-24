#pragma once
#include <JuceHeader.h>
#include "SliceTypes.h"
#include "SliceVoice.h"
#include <random>

namespace studio::slicescr
{
class SliceScramblerAudioProcessor : public juce::AudioPluginInstance,
                                     private juce::Timer
{
public:
    SliceScramblerAudioProcessor();
    ~SliceScramblerAudioProcessor() override;

    void fillInPluginDescription(juce::PluginDescription& desc) const override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SliceScrambler"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    bool loadSampleFile(const juce::File& file);
    void recomputeSlices();
    void scrambleSlices();
    void resetScramble();
    void copySliceParamsToAll(int sourceSlice);

    void triggerSliceFromUI(int sliceIndex);
    void releaseSliceFromUI(int sliceIndex);

    std::shared_ptr<const SampleData> getSampleData() const;
    SliceLayout getSliceLayoutCopy() const;
    uint32_t getActiveSliceMask() const noexcept { return activeSliceMask.load(std::memory_order_relaxed); }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void timerCallback() override;

    int noteToSlice(int midiNote, int numSlices) const noexcept;
    int resolveScrambledSlice(int logicalSlice, const SliceLayout& layout, float scrambleProbPct);
    void triggerVoice(int sliceIndex, int midiNote, bool fromArp,
                      const std::shared_ptr<const SampleData>& sample,
                      const SliceLayout& layout);
    void releaseMidiNoteVoices(int midiNote);
    void releaseArpVoices();
    int pickNextArpSlice(int numSlices, int arpMode);
    double getBeatsPerArpStep(int rateIdx) const noexcept;

    juce::AudioFormatManager formatManager;

    mutable juce::SpinLock sampleLock;
    std::shared_ptr<const SampleData> currentSample;
    std::vector<std::shared_ptr<const SampleData>> retiredSamples;

    mutable juce::SpinLock layoutLock;
    SliceLayout currentLayout;
    SliceLayout audioLayout;

    std::array<SliceVoice, SliceConfig::kMaxVoices> voices;
    uint64_t voiceAgeCounter = 0;
    std::atomic<uint32_t> activeSliceMask{ 0 };

    std::atomic<uint32_t> pendingUiTriggers{ 0 };
    std::atomic<uint32_t> pendingUiReleases{ 0 };

    std::vector<int> heldNotes;
    int arpStep = 0;
    int arpPingPongDir = 1;
    double samplesUntilNextStep = 0.0;
    double samplesUntilGateOff = -1.0;

    std::array<SliceParamPtrs, SliceConfig::kMaxSlices> sliceParamPtrs{};
    std::atomic<float>* pSliceMode = nullptr;
    std::atomic<float>* pSliceCount = nullptr;
    std::atomic<float>* pTransientSens = nullptr;
    std::atomic<float>* pScrambleProb = nullptr;

    std::atomic<float>* pArpOn = nullptr;
    std::atomic<float>* pArpMode = nullptr;
    std::atomic<float>* pArpRate = nullptr;
    std::atomic<float>* pArpGate = nullptr;
    std::atomic<float>* pArpBpm = nullptr;

    std::atomic<float>* pDelayTimeMs = nullptr;
    std::atomic<float>* pDelayFeedback = nullptr;
    std::atomic<float>* pDelayMix = nullptr;
    std::atomic<float>* pReverbSize = nullptr;
    std::atomic<float>* pReverbDamp = nullptr;
    std::atomic<float>* pReverbMix = nullptr;
    std::atomic<float>* pMasterCutoff = nullptr;
    std::atomic<float>* pMasterGainDb = nullptr;

    std::vector<float> delayBufferL, delayBufferR;
    int delayWritePos = 0;
    juce::dsp::Reverb globalReverb;
    juce::dsp::StateVariableTPTFilter<float> masterFilter;

    std::mt19937 rng{ 0x51C3A8B1 };
    double hostSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SliceScramblerAudioProcessor)
};
} // namespace studio::slicescr
