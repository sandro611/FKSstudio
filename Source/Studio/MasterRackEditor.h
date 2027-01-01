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
        static constexpr int kFftOrder = 10;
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

    void setupSlider(ParamSlider& ps, const juce::String& paramId, const juce::String& title, const juce::String& suffix = {});
    void setupToggle(ParamToggle& pt, const juce::String& paramId, const juce::String& title);
    void setPage(int p);
    void applyTheme();
    void timerCallback() override;

    MasterRackAudioProcessor& processor;
    int page = 0;

    std::unique_ptr<juce::LookAndFeel_V4> cellBtnLnf;
    std::unique_ptr<juce::LookAndFeel_V4> faderLnf;

    juce::Label titleLabel;
    juce::TextButton tabEqMbBtn { "EQ + MULTIBAND" };
    juce::TextButton tabDynBtn { "SAT + GLUE + LIMITER" };
    ParamToggle bypassBtn;
    ParamToggle monoCheckBtn;
    juce::TextButton resetBtn { "RESET" };

    SpectrumEqGraph eqGraph;

    // Page 0: Subtractive EQ, Additive M/S EQ, 3-Band Multiband
    ParamToggle subEqOn;
    ParamSlider subHpf, subLpf, subNotchHz, subNotchDb, subNotchQ;

    ParamToggle msEqOn;
    ParamSlider monoBelow, msMidLow, msMidHigh, msSideAir, msWidth;

    ParamToggle mbOn;
    ParamSlider mbXover1, mbXover2;
    std::array<ParamToggle, 3> mbBandBypass;
    std::array<ParamSlider, 3> mbBandThresh, mbBandRatio, mbBandGain;
    std::array<float, 3> mbGrSmoothed {};

    // Page 1: Saturation, Glue Comp, Brickwall Limiter, Reference Meter card
    ParamToggle satOn;
    ParamSlider satDrive, satWarmth, satTone, satMix;

    ParamToggle glueOn;
    ParamSlider glueThresh, glueRatio, glueAttack, glueRelease, glueMakeup, glueMix;
    float glueGrSmoothed = 0.0f;

    ParamToggle limOn;
    ParamSlider limDrive, limCeiling, limRelease;
    float limGrSmoothed = 0.0f;

    // Bottom meter readout state
    float peakLSmoothed = 0.0f, peakRSmoothed = 0.0f;
    float lufsSmoothed = -60.0f;
    float corrSmoothed = 1.0f;

    // Cached card rects for paint()
    juce::Rectangle<int> subBox, msBox, mbBox;
    juce::Rectangle<int> satBox, glueBox, limBox, meterBox;
    juce::Rectangle<int> meterStrip;
};
} // namespace studio::masterrack
