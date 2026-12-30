#pragma once

#include <JuceHeader.h>
#include <functional>
#include <memory>
#include <vector>
#include "StudioEngine.h"

namespace studio
{
//  Bake page: offline render of the whole arrangement or individual/selected lane stems
//  to WAV, AIFF, FLAC, or Ogg Vorbis with ITU-R BS.1770-4 / EBU R128 loudness targeting,
//  look-ahead peak limiting (-1 dBFS), 16-bit TPDF dither, tail control, and metadata tags.
class BakeView final : public juce::Component
{
public:
    explicit BakeView(StudioEngine& engineIn);

    void refreshInfo();
    void setThemeColours(juce::Colour bg, juce::Colour pnl, juce::Colour raised,
                         juce::Colour acc, juce::Colour txt, juce::Colour dim,
                         juce::Colour line);

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    enum class ExportMode
    {
        fullArrangement = 1,
        allLanes = 2,
        selectedLanes = 3
    };

    ExportMode selectedExportMode() const;
    BakeFormat selectedFormat() const;
    loudness::Preset selectedLoudness() const;
    juce::String selectedExtension() const;
    std::vector<int> selectedLaneIndices() const;
    void rebuildLaneList();
    void layoutLaneList();
    void updateFormatState();
    void updateExportModeState();
    void updateSummary();
    void startExport();

    StudioEngine& engine;

    juce::Colour bgColour     { 0xff0d0e0d };
    juce::Colour panelColour  { 0xff151715 };
    juce::Colour raisedColour { 0xff1d201d };
    juce::Colour accentColour { 0xff7bd827 };
    juce::Colour textColour   { 0xffe8ecf2 };
    juce::Colour dimColour    { 0xff8b93a1 };
    juce::Colour lineColour   { 0xff2a2d27 };

    juce::Label titleLabel;
    juce::Label subtitleLabel;

    // Render settings
    juce::Label scopeLabel;
    juce::ComboBox scopeBox;

    juce::Label formatLabel;
    juce::ComboBox formatBox;
    juce::Label oggBitrateLabel;
    juce::Slider oggBitrateSlider;

    juce::Label rateLabel;
    juce::ComboBox rateBox;

    juce::Label tailLabel;
    juce::Slider tailSlider;

    juce::Label loudnessLabel;
    juce::ComboBox loudnessBox;
    juce::Label loudnessHintLabel;

    juce::ToggleButton masterFxBtn { "INCLUDE MASTER FX" };

    // Lane selection (for individual / selected lane stem export)
    juce::Label lanesHeaderLabel;
    juce::TextButton selectAllLanesBtn { "ALL" };
    juce::TextButton selectNoneLanesBtn { "NONE" };
    juce::Viewport laneListViewport;
    juce::Component laneListContent;
    struct LaneEntry
    {
        int laneIndex = -1;
        std::unique_ptr<juce::ToggleButton> toggle;
    };
    std::vector<LaneEntry> laneEntries;
    juce::Label lanesEmptyLabel;

    // Metadata tags
    juce::Label tagsHeaderLabel;
    juce::Label tagsNoteLabel;
    juce::Label titleTagLabel, artistTagLabel, albumTagLabel, genreTagLabel, yearTagLabel, commentTagLabel;
    juce::TextEditor titleTagEdit, artistTagEdit, albumTagEdit, genreTagEdit, yearTagEdit, commentTagEdit;

    // Export
    juce::Label summaryLabel;
    juce::TextButton exportBtn { "EXPORT" };
    juce::Label statusLabel;

    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BakeView)
};
} // namespace studio
