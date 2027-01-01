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
    void resetMeters() noexcept;
    void copyScope(float* dest, int numSamples) const noexcept;
    double getLastSampleRate() const noexcept { return sr; }

    // Real-time metering readouts for the editor (audio thread writes, UI reads).
    std::atomic<float> peakL { 0.0f };
    std::atomic<float> peakR { 0.0f };
    std::atomic<float> truePeakL { 0.0f };
    std::atomic<float> truePeakR { 0.0f };
    std::atomic<float> truePeakMaxHold { 0.0f };
    std::atomic<float> shortTermLufs { -70.0f };
    std::atomic<float> integratedLufs { -70.0f };
    std::atomic<float> dynamicRangeDb { 12.0f };
    std::atomic<float> correlation { 1.0f };
    std::atomic<float> glueGrDb { 0.0f };
    std::atomic<float> deEssGrDb { 0.0f };
    std::atomic<float> limiterGrDb { 0.0f };
    std::atomic<float> matchGainDb { 0.0f };
    std::array<std::atomic<float>, kNumBands> bandGrDb {};

private:
    static APVTS::ParameterLayout createParameterLayout();
    void updateFilters(double sampleRate);
    void updateKWeightingCoefficients(double sampleRate);
    static float estimateTruePeak4x(float x0, float x1, float x2, float x3) noexcept;

    APVTS apvts;
    double sr = 44100.0;

    // 1. Foundation Tilt EQ (complementary low/high shelves around 650 Hz)
    juce::dsp::IIR::Filter<float> tiltLowL, tiltLowR;
    juce::dsp::IIR::Filter<float> tiltHighL, tiltHighR;

    // 2. Calibrated Tone Stack (Bass +-3, Mid +-3, Treble +-3, Presence +-6)
    juce::dsp::IIR::Filter<float> bassL, bassR;
    juce::dsp::IIR::Filter<float> midL, midR;
    juce::dsp::IIR::Filter<float> trebleL, trebleR;
    juce::dsp::IIR::Filter<float> presenceL, presenceR;

    // 3. Resonance Notch Filters + De-Esser
    juce::dsp::IIR::Filter<float> resLowL, resLowR;
    juce::dsp::IIR::Filter<float> resHighL, resHighR;
    juce::dsp::IIR::Filter<float> deEssDetL, deEssDetR;
    juce::dsp::IIR::Filter<float> deEssDynL, deEssDynR;
    float deEssEnv = 0.0f;
    float deEssGrSmooth = 0.0f;
    float lastDeEssGrDb = -99.0f;

    // 4. 4-Mode Bus Compressor (SC-HPF + Link / Dual-Mono + 86-100% Mix)
    juce::dsp::IIR::Filter<float> compScHpfL, compScHpfR;
    float compEnvSqL = 0.0f, compEnvSqR = 0.0f;
    float compGrSmoothL = 0.0f, compGrSmoothR = 0.0f;

    // 5. M/S Mono Maker (20-300 Hz) + Frequency-Conscious Stereo Enhance (>250 Hz)
    juce::dsp::IIR::Filter<float> sideMonoHpf;
    juce::dsp::IIR::Filter<float> sideEnhanceHpf;

    // 6. 4x Oversampled True-Peak Look-Ahead Brickwall Limiter (5 ms window) + Turbo
    std::vector<float> limDelayL, limDelayR;
    std::vector<float> limWindowDequeGain;
    std::vector<int> limWindowDequeIdx;
    std::vector<float> limAvgRing;
    int limLookahead = 0;
    int limWrite = 0;
    int limSampleCounter = 0;
    int limDequeHead = 0, limDequeTail = 0;
    int limAvgWrite = 0;
    double limAvgSum = 0.0;
    float limSmoothGain = 1.0f;
    float limSlowRelGain = 1.0f;
    float limHoldCounter = 0.0f;
    float limAttackAvg = 1.0f;
    std::array<float, 4> tpPreHistL {}, tpPreHistR {};
    std::array<float, 4> tpPostHistL {}, tpPostHistR {};

    // 7. ITU-R BS.1770-4 K-weighted LUFS-S/I, DR Meter & A/B Loudness Match
    juce::dsp::IIR::Filter<float> kwShelfL, kwShelfR;
    juce::dsp::IIR::Filter<float> kwRlbL, kwRlbR;
    float lufsShortMeanSq = 1.0e-12f;
    double lufsIntSum = 0.0;
    double lufsIntCount = 0.0;
    float drPeakHold = 1.0e-5f;
    float drRmsSq = 1.0e-9f;
    std::atomic<bool> resetMetersRequested { false };

    std::vector<float> abDryDelayL, abDryDelayR;
    int abDryWrite = 0;
    float abDryMeanSq = 1.0e-9f;
    float abWetMeanSq = 1.0e-9f;
    float abMatchGain = 1.0f;

    float corrLL = 1.0e-9f, corrRR = 1.0e-9f, corrLR = 1.0e-9f;
    std::array<float, kScopeSize> scopeRing {};
    std::atomic<int> scopeWrite { 0 };

    // Cached filter params
    float lastTilt = 999.0f;
    float lastBassDb = 999.0f, lastMidDb = 999.0f, lastTrebleDb = 999.0f, lastPresDb = 999.0f;
    int lastResLowMode = -1, lastResHighMode = -1;
    float lastMonoHz = -1.0f;
};
} // namespace studio::masterrack
