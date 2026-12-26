#pragma once

#include <JuceHeader.h>
#include "MixerCoreProcessor.h"

#include <array>
#include <vector>

namespace mixercore
{
class MixerCoreAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::Timer
{
public:
    explicit MixerCoreAudioProcessorEditor(MixerCoreAudioProcessor& p);
    ~MixerCoreAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    struct InputRow
    {
        juce::Label indexLabel;
        juce::ComboBox sourceBox;
        juce::Slider gainSlider;
        juce::TextButton muteBtn { "M" };
        float meterLevel = 0.0f;
        bool liveSignal = false;
        juce::Rectangle<int> ledBounds;
        juce::Rectangle<int> meterBounds;
    };

    void timerCallback() override;
    void applyFksTheme();
    void refreshLaneLists();

    MixerCoreAudioProcessor& processor;
    std::vector<PatchSourceInfo> cachedSources;
    std::array<InputRow, kMaxPatchInputs> rows;

    juce::Label titleLabel { {}, "MIXERCORE" };
    juce::Label detectedLabel;
    juce::TextButton rescanBtn { "RESCAN" };

    juce::Label targetLabel { {}, "SEND TO" };
    juce::ComboBox targetBox;
    juce::TextButton sendOnlyBtn { "SEND ONLY" };

    juce::Label outGainLabel { {}, "MERGE OUT" };
    juce::Slider outGainSlider;
    juce::TextButton monoBtn { "MONO" };
    juce::Label statusLabel;
    float outMeterLevel = 0.0f;
    juce::Rectangle<int> outMeterBounds;

    juce::LookAndFeel_V4 localLookAndFeel;
    juce::Colour lastBg;
    juce::Colour lastAccent;
    bool updatingUi = false;
    int tickCount = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerCoreAudioProcessorEditor)
};
} // namespace mixercore
