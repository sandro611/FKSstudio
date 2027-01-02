#pragma once

#include <JuceHeader.h>
#include <functional>
#include <memory>
#include <vector>

#include "StudioEngine.h"

namespace studio
{

//  PlasticGen page: native whole-song analysis (true LUFS), dynamic Auto-Correct DSP hub,
//  one-click suggestion Apply buttons, interactive section blueprint strip, and Song Composer.
class PlasticGenView final : public juce::Component, private juce::Timer
{
public:
    explicit PlasticGenView(StudioEngine& engineIn);
    ~PlasticGenView() override;

    void refreshLanes();
    void setThemeColours(juce::Colour bg, juce::Colour pnl, juce::Colour raised,
                         juce::Colour acc, juce::Colour txt, juce::Colour dim,
                         juce::Colour line);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;

    //  Called after Song Composer writes a new arrangement onto the lanes.
    std::function<void()> onArrangementComposed;

private:
    void timerCallback() override;
    void rebuildLaneRows();
    void refreshBlueprint();
    void drawTimelinePanel(juce::Graphics& g, juce::Rectangle<int> area);
    void drawMasterPanel(juce::Graphics& g, juce::Rectangle<int> area);
    void drawSuggestionsPanel(juce::Graphics& g, juce::Rectangle<int> area);
    void drawMeterBar(juce::Graphics& g, juce::Rectangle<int> r, float db, juce::Colour fill, const juce::String& label);

    StudioEngine& engine;

    juce::Colour bgColour     { 0xff0d0e0d };
    juce::Colour panelColour  { 0xff151715 };
    juce::Colour raisedColour { 0xff1d201d };
    juce::Colour accentColour { 0xffff5900 };
    juce::Colour textColour   { 0xffe8ecf2 };
    juce::Colour dimColour    { 0xff8b93a1 };
    juce::Colour lineColour   { 0xff2a2d27 };

    // Top controls
    juce::Label titleLabel;
    juce::Label genreLabel;
    juce::ComboBox genreBox;
    juce::Label purposeLabel;
    juce::ComboBox purposeBox;
    juce::ToggleButton liveToggle { "LIVE ANALYSIS" };
    juce::ToggleButton autoCorrectToggle { "AUTO-CORRECT" };
    juce::TextButton analyzeBtn { "ANALYZE NOW" };
    juce::TextButton resetTimelineBtn { "RESET TIMELINE" };

    // Left panel: per-lane telemetry + role + auto-correct opt-in
    struct LaneRowComponent : public juce::Component
    {
        int laneIndex = 0;
        juce::Label nameLabel;
        juce::ComboBox roleBox;
        juce::ToggleButton autoToggle { "AUTO" };
        juce::Label statsLabel;
        juce::Label cmdLabel;

        void resized() override;
    };

    juce::Viewport laneViewport;
    juce::Component laneListHolder;
    std::vector<std::unique_ptr<LaneRowComponent>> laneRows;
    int lastLaneCount = -1;

    // Bottom bar: Whole-Song Composer
    juce::Label composerLabel;
    juce::ComboBox composeModeBox;
    juce::Label moodLabel;
    juce::ComboBox moodBox;
    juce::Label durationLabel;
    juce::ComboBox durationBox;
    juce::ComboBox templateBox;
    juce::TextButton composeBtn { "COMPOSE TO ARRANGER" };
    juce::Label composerStatusLabel;
    juce::Label intensityLabel;
    juce::Slider intensitySlider;
    juce::Label variationLabel;
    juce::Slider variationSlider;
    juce::Label theoryKeyLabel;
    juce::ComboBox theoryKeyBox;
    juce::Label theoryScaleLabel;
    juce::ComboBox theoryScaleBox;
    juce::Label intensityHintLabel;
    juce::Label brainLabel;
    juce::TextButton loadBrainBtn { "LOAD BRAIN" };
    juce::TextButton saveBrainBtn { "SAVE BRAIN" };
    juce::TextButton clearBrainBtn { "CLEAR BRAIN" };
    juce::TextButton mixBusBtn { "BUILD MIX BUS" };
    juce::Label brainStatusLabel;
    std::unique_ptr<juce::FileChooser> brainChooser;

    // Cached layout rectangles for paint() & mouseDown()
    juce::Rectangle<int> laneHeaderRect;
    juce::Rectangle<int> timelineRect;
    juce::Rectangle<int> masterRect;
    juce::Rectangle<int> suggestionsRect;
    juce::Rectangle<int> composerBarRect;

    struct HitRect { juce::Rectangle<int> rect; int index = -1; };
    std::vector<HitRect> blueprintHits;
    std::vector<HitRect> applyHits;

    // Cached snapshots
    std::vector<plasticgen::SuggestionItem> cachedSuggestions;
    std::array<float, plasticgen::kMaxSections> cachedTimeline {};
    int cachedMaxSection = -1;
    plasticgen::MasterTelemetrySnapshot cachedMaster {};
    std::vector<plasticgen::ComposeSectionInfo> cachedBlueprint;
};

} // namespace studio
