#pragma once
#include <JuceHeader.h>
#include "../Shared.h"
#include "MasterRackProcessor.h"
#include <array>
#include <memory>

namespace studio::masterrack
{
class MasterRackAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                             private juce::Timer
{
public:
    explicit MasterRackAudioProcessorEditor(MasterRackAudioProcessor&);
    ~MasterRackAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class SpectrumEqGraph final : public juce::Component
    {
    public:
        explicit SpectrumEqGraph(MasterRackAudioProcessor& p);
        void updateSpectrum();
        void paint(juce::Graphics&) override;

    private:
        static constexpr int kFftOrder = 12;
        static constexpr int kFftSize = 1 << kFftOrder;
        static constexpr int kBins = kFftSize / 2;

        MasterRackAudioProcessor& proc;
        juce::dsp::FFT fft { kFftOrder };
        std::array<float, kFftSize> window {};
        std::array<float, kFftSize> scope {};
        std::array<float, kFftSize * 2> fftBuf {};
        std::array<float, kBins> spectrumDb {};
    };

    struct ParamSlider
    {
        juce::Label label;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };

    struct ParamToggle
    {
        juce::TextButton button;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
    };

    struct ParamChoice
    {
        juce::Label label;
        juce::ComboBox box;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
    };

    void setupSlider(ParamSlider& ps, const juce::String& paramId, const juce::String& title, const juce::String& suffix = {});
    void setupToggle(ParamToggle& pt, const juce::String& paramId, const juce::String& title);
    void setupChoice(ParamChoice& pc, const juce::String& paramId, const juce::String& title, const juce::StringArray& items);
    void applyTheme();
    void timerCallback() override;

    MasterRackAudioProcessor& processor;

    std::unique_ptr<juce::LookAndFeel_V4> cellBtnLnf;
    std::unique_ptr<juce::LookAndFeel_V4> faderLnf;

    juce::Label titleLabel;
    ParamToggle bypassBtn;
    ParamToggle bypassMatchBtn;
    ParamToggle monoCheckBtn;
    juce::TextButton resetMetersBtn { "RST MTR" };
    juce::TextButton resetBtn { "RESET" };

    SpectrumEqGraph eqGraph;

    // 1. Input / Foundation / THD
    ParamSlider inVolume, foundation, thdAmount;

    // 2. Calibrated Tone Stack
    ParamSlider toneBass, toneMid, toneTreble, tonePres;

    // 3. Resonance Cuts, De-Esser & M/S
    ParamChoice resLowChoice, resHighChoice;
    ParamSlider deEsser, monoBelow, stereoEnhance;

    // 4. 4-Mode Bus Compressor
    ParamToggle glueOn, compLink;
    ParamChoice compModeChoice;
    ParamSlider compMix;

    // 5. 4x True-Peak Look-Ahead Limiter + Turbo
    ParamToggle limOn, limTurbo;
    ParamSlider limCeiling, limRelease;

    // Smoothed metering state
    float tpLSmoothed = 0.0f, tpRSmoothed = 0.0f;
    float tpHold = 0.0f;
    float lufsSSmoothed = -70.0f;
    float lufsISmoothed = -70.0f;
    float drSmoothed = 12.0f;
    float corrSmoothed = 1.0f;
    float glueGrSmoothed = 0.0f;
    float deEssGrSmoothed = 0.0f;
    float limGrSmoothed = 0.0f;
    float matchDbSmoothed = 0.0f;

    // Cached card rects for paint()
    juce::Rectangle<int> inputBox, toneBox, cleanBox, compBox, limBox;
    juce::Rectangle<int> drMeterRect;
    juce::Rectangle<int> meterStrip;
};
} // namespace studio::masterrack
