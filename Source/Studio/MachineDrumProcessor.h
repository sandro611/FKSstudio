#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cstdint>

namespace studio::machinedrum
{
class MachineDrumProcessor final : public juce::AudioPluginInstance
{
public:
    static constexpr int numVoices = 6;
    static constexpr int numEngineModes = 4;
    static constexpr int numPresets = 6;

    enum EngineMode
    {
        Mode808 = 0,
        Mode909 = 1,
        ModeClean = 2,
        ModeGrit = 3
    };

    static constexpr int defaultNotes[numVoices] = { 36, 38, 39, 42, 46, 37 }; // Kick, Snare, Clap, CH, OH, Perc
    static constexpr const char* voiceNames[numVoices] = { "KICK", "SNARE", "CLAP", "CH", "OH", "PERC" };
    static constexpr const char* voiceNoteNames[numVoices] = { "C1", "D1", "D#1", "F#1", "A#1", "C#1" };
    static constexpr const char* engineModeNames[numEngineModes] = { "TR-808", "TR-909", "TRX Clean", "MD Grit" };
    static const char* getMachineBadge(int mode, int voiceIndex);

    MachineDrumProcessor();
    ~MachineDrumProcessor() override = default;

    void fillInPluginDescription(juce::PluginDescription& desc) const override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MechDRUM"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.8; }

    int getNumPrograms() override { return numPresets; }
    int getCurrentProgram() override { return currentPreset.load(); }
    void setCurrentProgram(int index) override { applyPreset(index); }
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // UI audition trigger (lock-free, consumed on audio thread)
    void triggerVoiceFromUi(int voiceIndex, float velocity01 = 0.9f);
    uint32_t getTriggerCount(int voiceIndex) const;
    int getEngineMode() const;
    void applyPreset(int presetIndex);
    void randomizeKit();

    static juce::String paramId(int voiceIndex, const char* name);

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    struct VoiceState
    {
        bool active = false;
        double age = 0.0;       // seconds since trigger
        double phase = 0.0;     // primary oscillator phase
        double phase2 = 0.0;    // secondary / FM modulator phase
        std::array<double, 6> metalPhase {}; // metallic hat oscillator bank
        double env = 0.0;       // amp envelope
        double pitchEnv = 0.0;  // pitch / FM index envelope
        double chokeGain = 1.0; // smooth choke fade for OH
        bool choking = false;
        float vel = 1.0f;
        // Filter states
        float lp = 0.0f;
        float bp = 0.0f;
        float hp = 0.0f;
        float lp2 = 0.0f;
        uint32_t rng = 0x12345678u;

        float nextNoise()
        {
            // Fast xorshift32 PRNG (zero allocations, deterministic)
            uint32_t x = rng;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            rng = x;
            return static_cast<float>(static_cast<int32_t>(x)) * (1.0f / 2147483648.0f);
        }
    };

    void triggerVoice(int voiceIndex, float velocity01);
    float renderVoiceSample(int v, int mode, double sr);

    double currentSampleRate = 44100.0;
    std::array<VoiceState, numVoices> voices {};
    std::array<std::atomic<uint32_t>, numVoices> triggerCounts {};
    std::array<std::atomic<float>, numVoices> pendingUiTriggerVel {};
    std::atomic<int> currentPreset { 0 };

    // Global bitcrush / sample-rate hold / tone filter states
    float crushHoldL = 0.0f;
    float crushHoldR = 0.0f;
    double crushCounter = 0.0;
    float masterLpL = 0.0f;
    float masterLpR = 0.0f;

    // Cached atomic parameter pointers
    struct VoiceParams
    {
        std::atomic<float>* pitch = nullptr;
        std::atomic<float>* decay = nullptr;
        std::atomic<float>* tone  = nullptr;
        std::atomic<float>* drive = nullptr;
        std::atomic<float>* level = nullptr;
        std::atomic<float>* pan   = nullptr;
        std::atomic<float>* mute  = nullptr;
        std::atomic<float>* solo  = nullptr;
    };
    std::array<VoiceParams, numVoices> vParams {};
    std::atomic<float>* pMode   = nullptr;
    std::atomic<float>* pCrush  = nullptr;
    std::atomic<float>* pDrive  = nullptr;
    std::atomic<float>* pTone   = nullptr;
    std::atomic<float>* pMaster = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MachineDrumProcessor)
};
} // namespace studio::machinedrum
