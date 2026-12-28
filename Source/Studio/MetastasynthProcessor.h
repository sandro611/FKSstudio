#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cstdint>

namespace studio::metastasynth
{
class MetastasynthProcessor final : public juce::AudioPluginInstance
{
public:
    static constexpr int maxVoices = 12;
    static constexpr int numPresets = 6;

    MetastasynthProcessor();
    ~MetastasynthProcessor() override = default;

    void fillInPluginDescription(juce::PluginDescription& desc) const override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Metastasynth"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return numPresets; }
    int getCurrentProgram() override { return currentPreset.load(); }
    void setCurrentProgram(int index) override { applyPreset(index); }
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    void applyPreset(int presetIndex);
    void randomizePatch();

    // Lock-free UI preview keyboard triggers
    void triggerUiNoteOn(int midiNote, float velocity01 = 0.85f);
    void triggerUiNoteOff(int midiNote);

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    struct AdsrState
    {
        enum class Stage { idle, attack, decay, sustain, release };
        Stage stage = Stage::idle;
        float level = 0.0f;

        void noteOn() noexcept { stage = Stage::attack; }
        void noteOff() noexcept { if (stage != Stage::idle) stage = Stage::release; }
        void reset() noexcept { stage = Stage::idle; level = 0.0f; }

        float next(float aSec, float dSec, float sLvl, float rSec, double sr) noexcept
        {
            const float invSr = static_cast<float>(1.0 / juce::jmax(1000.0, sr));
            switch (stage)
            {
                case Stage::attack:
                {
                    const float inc = invSr / juce::jmax(0.001f, aSec);
                    level += inc;
                    if (level >= 1.0f) { level = 1.0f; stage = Stage::decay; }
                    break;
                }
                case Stage::decay:
                {
                    const float dec = invSr / juce::jmax(0.002f, dSec);
                    level -= dec * (1.0f - sLvl + 0.05f);
                    if (level <= sLvl) { level = sLvl; stage = Stage::sustain; }
                    break;
                }
                case Stage::sustain:
                    level = sLvl;
                    break;
                case Stage::release:
                {
                    const float rel = invSr / juce::jmax(0.003f, rSec);
                    level -= rel * (level + 0.02f);
                    if (level <= 0.0002f) { level = 0.0f; stage = Stage::idle; }
                    break;
                }
                case Stage::idle:
                default:
                    level = 0.0f;
                    break;
            }
            return level;
        }
    };

    struct SynthVoice
    {
        bool active = false;
        int midiNote = -1;
        float velocity = 1.0f;
        uint64_t ageOrder = 0;
        double phaseA = 0.0;
        double phaseB = 0.0;
        AdsrState ampEnv;
        AdsrState modEnv;
        // Cytomic/TPT SVF states
        float ic1eq = 0.0f;
        float ic2eq = 0.0f;
    };

    void noteOn(int midiNote, float velocity01);
    void noteOff(int midiNote);
    void allNotesOff();

    double currentSampleRate = 44100.0;
    uint64_t noteCounter = 0;
    std::array<SynthVoice, maxVoices> voices {};

    // Global LFO state
    double lfoPhase = 0.0;
    float lfoShValue = 0.0f;
    uint32_t rngState = 0x9E3779B9u;

    // Stereo Chorus delay line
    static constexpr int chorusBufSize = 4096;
    std::array<float, chorusBufSize> chorusL {};
    std::array<float, chorusBufSize> chorusR {};
    int chorusWritePos = 0;
    double chorusPhase = 0.0;

    // Reverb
    juce::Reverb reverb;
    juce::Reverb::Parameters reverbParams;

    // Lock-free UI preview queue (single pending note on/off)
    std::atomic<int> pendingUiNoteOn { -1 };
    std::atomic<float> pendingUiVel { 0.85f };
    std::atomic<int> pendingUiNoteOff { -1 };
    std::atomic<int> currentPreset { 0 };

    // Cached raw parameter pointers
    std::atomic<float>* pOscAWave  = nullptr;
    std::atomic<float>* pOscBWave  = nullptr;
    std::atomic<float>* pOscBOct   = nullptr;
    std::atomic<float>* pOscBDet   = nullptr;
    std::atomic<float>* pOscMix    = nullptr;
    std::atomic<float>* pFiltType  = nullptr;
    std::atomic<float>* pCutoff    = nullptr;
    std::atomic<float>* pRes       = nullptr;
    std::atomic<float>* pFiltEnv   = nullptr;
    std::atomic<float>* pPitchEnv  = nullptr;
    std::atomic<float>* pAmpA      = nullptr;
    std::atomic<float>* pAmpD      = nullptr;
    std::atomic<float>* pAmpS      = nullptr;
    std::atomic<float>* pAmpR      = nullptr;
    std::atomic<float>* pModA      = nullptr;
    std::atomic<float>* pModD      = nullptr;
    std::atomic<float>* pModS      = nullptr;
    std::atomic<float>* pModR      = nullptr;
    std::atomic<float>* pLfoWave   = nullptr;
    std::atomic<float>* pLfoRate   = nullptr;
    std::atomic<float>* pLfoPitch  = nullptr;
    std::atomic<float>* pLfoFilt   = nullptr;
    std::atomic<float>* pLfoAmp    = nullptr;
    std::atomic<float>* pChorusOn  = nullptr;
    std::atomic<float>* pChorusLvl = nullptr;
    std::atomic<float>* pReverbOn  = nullptr;
    std::atomic<float>* pReverbLvl = nullptr;
    std::atomic<float>* pMaster    = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MetastasynthProcessor)
};
} // namespace studio::metastasynth
