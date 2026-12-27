#pragma once

#include <JuceHeader.h>

#include <array>
#include <memory>

#include "../Shared.h"
#include "StudioEngine.h"

namespace studio
{
class DustyDeckView final : public juce::Component,
                            private juce::Timer
{
public:
    explicit DustyDeckView(StudioEngine& engineToUse);
    ~DustyDeckView() override;

    void setThemeColours(juce::Colour bg, juce::Colour pnl, juce::Colour raised,
                         juce::Colour acc, juce::Colour txt, juce::Colour dim, juce::Colour line);

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class WaveformDropZone;
    class PlatterWidget;
    class MeterBar;
    class LiveWaveformStrip;
    class MasterBpmCard;
    class StereoScopeCard;
    class HpLevelCard;
    struct DeckCard;
    struct MixerStrip;

    void timerCallback() override;
    void applyTheme();
    void loadTrackForDeck(int deck, const juce::File& file);
    void openChooserForDeck(int deck);
    juce::Colour deckColour(int deck) const;
    static juce::String formatTime(double seconds);

    StudioEngine& engine;
    struct DeckLookAndFeel;
    std::unique_ptr<DeckLookAndFeel> localLookAndFeel;

    // Header strip controls
    juce::Label titleLabel { {}, "DUSTYDECK  //  4-DECK DJ" };
    juce::Label masterBpmLabel;
    juce::TextButton syncAllBtn { "SYNC ALL" };
    juce::Label xfLabel { {}, "CROSSFADER" };
    juce::Label xfLeftLabel { {}, "A" };
    juce::Label xfRightLabel { {}, "B" };
    juce::Slider crossfaderSlider;
    juce::Rectangle<int> xfBoxBounds;
    juce::Label masterGainLabel { {}, "DJ OUT" };
    juce::Slider masterGainSlider;
    std::unique_ptr<MeterBar> masterMeter;

    std::array<std::unique_ptr<DeckCard>, DustyDeckEngine::kNumDecks> deckCards;
    std::array<std::unique_ptr<MixerStrip>, DustyDeckEngine::kNumDecks> mixerStrips;
    std::unique_ptr<LiveWaveformStrip> liveWaveforms;
    std::unique_ptr<MasterBpmCard> mixerMasterCard;
    std::unique_ptr<StereoScopeCard> stereoScopeCard;
    std::unique_ptr<HpLevelCard> hpLevelCard;
    juce::TextButton recordBtn { "REC" };
    juce::Label recLcdLabel;
    bool recArmed = false;
    bool recPrevAnyPlaying = false;
    int recBlinkTick = 0;
    std::array<float, DustyDeckEngine::kNumDecks> smoothedDeckPeaks {};
    float smoothedMasterPeak = 0.0f;

    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::Colour bgCol     { 0xff111317 };
    juce::Colour panelCol  { 0xff191d24 };
    juce::Colour raisedCol { 0xff222832 };
    juce::Colour accentCol { 0xff00c896 };
    juce::Colour textCol   { 0xffe8ecf2 };
    juce::Colour dimCol    { 0xff8b94a5 };
    juce::Colour lineCol   { 0xff2b3340 };
};
} // namespace studio
