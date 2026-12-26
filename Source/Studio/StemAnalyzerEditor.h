#pragma once

#include <JuceHeader.h>
#include "StemAnalyzerProcessor.h"

#include <array>

namespace stems
{
class StemAnalyzerAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                               public juce::FileDragAndDropTarget,
                                               private juce::Timer
{
public:
    explicit StemAnalyzerAudioProcessorEditor(StemAnalyzerAudioProcessor& p);
    ~StemAnalyzerAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    struct StemRow
    {
        juce::Label nameLabel;
        juce::Label pctLabel;
        juce::TextButton soloBtn { "S" };
        float meterLevel = 0.0f;
        float energyPct = 0.0f;
        float filePct = 0.0f;
        float filePeakDb = -96.0f;
        juce::Rectangle<int> meterBounds;
    };

    void timerCallback() override;
    void applyFksTheme();
    void loadAndAnalyze(const juce::File& file);

    StemAnalyzerAudioProcessor& processor;
    std::array<StemRow, kNumStems> rows;
    juce::File currentFile;
    bool hasFileStats = false;

    juce::Label titleLabel { {}, "STEM ANALYZER" };
    juce::Label focusLabel { {}, "FOCUS" };
    juce::Slider focusSlider;
    juce::TextButton loadBtn { "LOAD AUDIO..." };
    juce::TextButton exportBtn { "EXPORT 5 STEMS" };
    juce::TextButton allBtn { "ALL" };
    juce::Label statusLabel;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::LookAndFeel_V4 localLookAndFeel;
    juce::Colour lastBg;
    juce::Colour lastAccent;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StemAnalyzerAudioProcessorEditor)
};
} // namespace stems
