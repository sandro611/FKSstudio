#pragma once

#include <JuceHeader.h>
#include "StemDJMixerProcessor.h"

#include <array>

namespace stems
{
class StemDJMixerAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                              private juce::Timer
{
public:
    explicit StemDJMixerAudioProcessorEditor(StemDJMixerAudioProcessor& p);
    ~StemDJMixerAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    struct Strip
    {
        juce::Label nameLabel;
        juce::Slider fader;
        juce::TextButton killBtn { "KILL" };
        juce::TextButton soloBtn { "S" };
        float meterLevel = 0.0f;
        juce::Rectangle<int> cardBounds;
        juce::Rectangle<int> meterBounds;
    };

    void timerCallback() override;
    void applyFksTheme();
    void syncFromProcessor();

    StemDJMixerAudioProcessor& processor;
    std::array<Strip, kNumStems> strips;

    juce::Label titleLabel { {}, "STEM DJ MIXER" };
    juce::TextButton instBtn { "INST" };
    juce::TextButton acapBtn { "ACAP" };
    juce::TextButton beatBtn { "BEAT" };
    juce::TextButton resetBtn { "RESET" };

    juce::Label focusLabel { {}, "SEPARATION" };
    juce::Slider focusSlider;
    juce::Label outLabel { {}, "OUT" };
    juce::Slider outSlider;
    float outMeterLevel = 0.0f;
    juce::Rectangle<int> outMeterBounds;

    juce::LookAndFeel_V4 localLookAndFeel;
    juce::Colour lastBg;
    juce::Colour lastAccent;
    bool updatingUi = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StemDJMixerAudioProcessorEditor)
};
} // namespace stems
