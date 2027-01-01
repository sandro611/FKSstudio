#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <vector>

namespace studio::masterrack
{
class MasterRackAudioProcessor final : public juce::AudioPluginInstance
{
public:
    static constexpr int kScopeSize = 1024;
    static constexpr int kNumBands = 3;

    MasterRackAudioProcessor();
    ~MasterRackAudioProcessor() override = default;

    void fillInPluginDescription(juce::PluginDescription& desc) const override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "MasterRack"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    using APVTS = juce::AudioProcessorValueTreeState;
    APVTS& getAPVTS() { return apvts; }
    const APVTS& getAPVTS() const { return apvts; }

    void resetAllDefaults();
    void copyScope(float* dest, int numSamples) const noexcept;
    double getLastSampleRate() const noexcept { return sr; }

    // Real-time metering readouts for the editor (audio thread writes, UI reads).
    std::atomic<float> peakL { 0.0f };
    std::atomic<float> peakR { 0.0f };
    std::atomic<float> shortTermLufs { -60.0f };
    std::atomic<float> correlation { 1.0f };
    std::atomic<float> glueGrDb { 0.0f };
    std::atomic<float> limiterGrDb { 0.0f };
    std::array<std::atomic<float>, kNumBands> bandGrDb {};

private:
    static APVTS::ParameterLayout createParameterLayout();
    void updateFilters(double sampleRate);

    APVTS apvts;
    double sr = 44100.0;

    // Stage 1: Subtractive EQ (HPF + LPF + Notch/Bell)
    juce::dsp::IIR::Filter<float> hpfL, hpfR;
    juce::dsp::IIR::Filter<float> lpfL, lpfR;
    juce::dsp::IIR::Filter<float> notchL, notchR;

    // Stage 2: Saturation tone low-pass
    juce::dsp::IIR::Filter<float> satToneL, satToneR;

    // Stage 3: Glue Compressor state
    float glueEnv = 0.0f;

    // Stage 4: 3-Band Multiband crossover (Linkwitz-Riley 2nd-order approx via cascaded 1-pole/2-pole)
    juce::dsp::IIR::Filter<float> mbLowLpL, mbLowLpR, mbLowHpL, mbLowHpR;
    juce::dsp::IIR::Filter<float> mbHighLpL, mbHighLpR, mbHighHpL, mbHighHpR;
    std::array<float, kNumBands> mbEnv {};

    // Stage 5: Additive M/S EQ & Low Mono Maker
    juce::dsp::IIR::Filter<float> sideHpf;
    juce::dsp::IIR::Filter<float> midLowShelf;
    juce::dsp::IIR::Filter<float> midHighBell;
    juce::dsp::IIR::Filter<float> sideAirShelf;

    // Stage 6: Brickwall Limiter state
    float limEnv = 1.0f;
    std::vector<float> limDelayL, limDelayR;
    int limWrite = 0;

    // Stage 7: Metering state & scope ring buffer
    float kWeightState1 = 0.0f;
    float lufsMeanSq = 1.0e-12f;
    float corrLL = 1.0e-9f, corrRR = 1.0e-9f, corrLR = 1.0e-9f;
    std::array<float, kScopeSize> scopeRing {};
    std::atomic<int> scopeWrite { 0 };

    // Cached last filter parameters to avoid recalculating every block
    float lastHpfHz = -1.0f, lastLpfHz = -1.0f;
    float lastNotchHz = -1.0f, lastNotchDb = 999.0f, lastNotchQ = -1.0f;
    float lastSatToneHz = -1.0f;
    float lastX1 = -1.0f, lastX2 = -1.0f;
    float lastMonoHz = -1.0f;
    float lastMidLowDb = 999.0f, lastMidHighDb = 999.0f, lastSideAirDb = 999.0f;
};
} // namespace studio::masterrack
