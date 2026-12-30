#pragma once

#include <JuceHeader.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace studio::neversampler
{
enum class FilterMode : int
{
    Off = 0,
    LowPass,
    HighPass,
    BandPass
};

struct PadSample
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
    juce::String filePath;
    juce::String displayName;
};

struct PadParams
{
    float gain = 0.85f;          // 0.0 .. 1.5
    float pan = 0.0f;            // -1.0 .. +1.0
    float pitchSemis = 0.0f;     // -24.0 .. +24.0
    float trimStart = 0.0f;      // 0.0 .. 0.99
    float trimEnd = 1.0f;        // 0.01 .. 1.0
    bool reverse = false;
    bool oneShot = true;
    int chokeGroup = 0;          // 0 = off, 1..4 = group
    bool muted = false;
    bool soloed = false;

    float attackSec = 0.002f;    // 0.001 .. 2.0
    float decaySec = 0.12f;      // 0.005 .. 3.0
    float sustain = 1.0f;        // 0.0 .. 1.0
    float releaseSec = 0.08f;    // 0.005 .. 3.0

    int filterMode = 0;          // 0=Off, 1=LP, 2=HP, 3=BP
    float filterCutoffHz = 18000.0f; // 40 .. 18000
    float filterReso = 0.15f;    // 0.0 .. 1.0

    float eqLowDb = 0.0f;        // -12 .. +12
    float eqMidDb = 0.0f;        // -12 .. +12
    float eqHighDb = 0.0f;       // -12 .. +12
};

class NeverSamplerProcessor final : public juce::AudioPluginInstance
{
public:
    static constexpr int numPads = 16;
    static constexpr int baseMidiNote = 36; // C1 (MPC bank A: 36..51)
    static constexpr int maxVoices = 32;

    NeverSamplerProcessor();
    ~NeverSamplerProcessor() override;

    void fillInPluginDescription(juce::PluginDescription& desc) const override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "NeverSampler"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Sample management (message thread)
    bool loadSampleForPad(int padIndex, const juce::File& file);
    void clearPadSample(int padIndex);
    std::shared_ptr<const PadSample> getPadSample(int padIndex) const;
    juce::String getPadSampleName(int padIndex) const;
    juce::String getPadSamplePath(int padIndex) const;

    // Kit persistence (copies all loaded samples into <kitName>_samples/ next to the .fkskit file)
    bool saveKitToFile(const juce::File& kitFile, int& samplesSavedOut) const;
    bool loadKitFromFile(const juce::File& kitFile, int& samplesLoadedOut);

    // Thread-safe parameter access
    PadParams getPadParams(int padIndex) const;
    void setPadParams(int padIndex, const PadParams& params);

    float getMasterGain() const noexcept { return masterGain.load(std::memory_order_relaxed); }
    void setMasterGain(float g) noexcept { masterGain.store(juce::jlimit(0.0f, 1.5f, g), std::memory_order_relaxed); }

    int getSelectedPad() const noexcept { return selectedPad.load(std::memory_order_relaxed); }
    void setSelectedPad(int idx) noexcept { selectedPad.store(juce::jlimit(0, numPads - 1, idx), std::memory_order_relaxed); }

    // UI pad triggering (lock-free FIFO to audio thread)
    void triggerPadFromUi(int padIndex, float velocity01);
    void releasePadFromUi(int padIndex);

    // Metering (non-destructive decay read from UI timer)
    float getPadPeak(int padIndex) const noexcept;
    float getMasterPeakL() const noexcept { return masterPeakL.load(std::memory_order_relaxed); }
    float getMasterPeakR() const noexcept { return masterPeakR.load(std::memory_order_relaxed); }

    static juce::String getPadNoteName(int padIndex);

    // Call periodically from UI timer to free replaced sample buffers off the audio thread
    void reapRetiredSamples();

private:
    enum class EnvStage : int
    {
        Idle = 0,
        Attack,
        Decay,
        Sustain,
        Release
    };

    struct BiquadState
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
        float a1 = 0.0f, a2 = 0.0f;
        float z1L = 0.0f, z2L = 0.0f;
        float z1R = 0.0f, z2R = 0.0f;

        void reset() noexcept
        {
            z1L = z2L = z1R = z2R = 0.0f;
        }

        void processSample(float& l, float& r) noexcept
        {
            const float outL = b0 * l + z1L;
            z1L = b1 * l - a1 * outL + z2L;
            z2L = b2 * l - a2 * outL;
            l = outL;

            const float outR = b0 * r + z1R;
            z1R = b1 * r - a1 * outR + z2R;
            z2R = b2 * r - a2 * outR;
            r = outR;
        }
    };

    struct SvfState
    {
        float ic1L = 0.0f, ic2L = 0.0f;
        float ic1R = 0.0f, ic2R = 0.0f;
        float g = 0.0f, k = 1.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;

        void reset() noexcept
        {
            ic1L = ic2L = ic1R = ic2R = 0.0f;
        }

        void setCoeffs(double sampleRate, float cutoffHz, float reso01) noexcept;
        void processSample(int mode, float& l, float& r) noexcept;
    };

    struct Voice
    {
        bool active = false;
        int padIndex = 0;
        int chokeGroup = 0;
        bool oneShot = true;
        bool reverse = false;
        double position = 0.0;
        double endPosition = 0.0;
        double startPosition = 0.0;
        double step = 1.0;
        float velocity = 1.0f;
        uint64_t age = 0;

        EnvStage envStage = EnvStage::Idle;
        float envLevel = 0.0f;
        float attackRate = 1.0f;
        float decayRate = 1.0f;
        float sustainLevel = 1.0f;
        float releaseRate = 1.0f;
        bool chokeFade = false;

        SvfState svf;
        BiquadState eqLow;
        BiquadState eqMid;
        BiquadState eqHigh;

        std::shared_ptr<const PadSample> sample;
    };

    struct UiEvent
    {
        int padIndex = 0;
        bool isNoteOn = false;
        float velocity = 0.9f;
    };

    struct AtomicPadParams
    {
        std::atomic<float> gain { 0.85f };
        std::atomic<float> pan { 0.0f };
        std::atomic<float> pitchSemis { 0.0f };
        std::atomic<float> trimStart { 0.0f };
        std::atomic<float> trimEnd { 1.0f };
        std::atomic<bool> reverse { false };
        std::atomic<bool> oneShot { true };
        std::atomic<int> chokeGroup { 0 };
        std::atomic<bool> muted { false };
        std::atomic<bool> soloed { false };

        std::atomic<float> attackSec { 0.002f };
        std::atomic<float> decaySec { 0.12f };
        std::atomic<float> sustain { 1.0f };
        std::atomic<float> releaseSec { 0.08f };

        std::atomic<int> filterMode { 0 };
        std::atomic<float> filterCutoffHz { 18000.0f };
        std::atomic<float> filterReso { 0.15f };

        std::atomic<float> eqLowDb { 0.0f };
        std::atomic<float> eqMidDb { 0.0f };
        std::atomic<float> eqHighDb { 0.0f };
    };

    static void makeLowShelf(BiquadState& bq, double sampleRate, double freqHz, double gainDb) noexcept;
    static void makeHighShelf(BiquadState& bq, double sampleRate, double freqHz, double gainDb) noexcept;
    static void makePeakEq(BiquadState& bq, double sampleRate, double freqHz, double q, double gainDb) noexcept;

    void startVoice(int padIndex, float velocity01);
    void releasePadVoices(int padIndex);
    void applyChokeGroup(int chokeGroup, int triggeringPad);
    void updateVoiceEqAndFilter(Voice& v, const PadParams& p) noexcept;
    void retireSample(std::shared_ptr<const PadSample> s);

    double currentSampleRate = 44100.0;
    uint64_t voiceAgeCounter = 0;

    juce::AudioFormatManager formatManager;
    mutable juce::SpinLock sampleLock;
    std::array<std::shared_ptr<const PadSample>, numPads> padSamples;

    juce::SpinLock retiredLock;
    std::vector<std::shared_ptr<const PadSample>> retiredSamples;

    std::array<AtomicPadParams, numPads> atomicParams;
    std::array<Voice, maxVoices> voices;

    std::atomic<float> masterGain { 0.85f };
    std::atomic<int> selectedPad { 0 };
    std::array<std::atomic<float>, numPads> padPeaks {};
    std::atomic<float> masterPeakL { 0.0f };
    std::atomic<float> masterPeakR { 0.0f };

    static constexpr int uiFifoSize = 64;
    juce::AbstractFifo uiFifo { uiFifoSize };
    std::array<UiEvent, uiFifoSize> uiEvents {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NeverSamplerProcessor)
};
} // namespace studio::neversampler
