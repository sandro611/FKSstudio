#pragma once

#include <JuceHeader.h>
#include <functional>
#include <memory>
#include "StudioEngine.h"

namespace studio
{
//  Docked sample-control editor for Audio Lane clips on the Arrange page.
//  Opens in the same bottom dock slot as PianoRollView.
class AudioClipPanel final : public juce::Component
{
public:
    explicit AudioClipPanel(StudioEngine& engineIn);

    void setTargetClip(int laneIndex, int clipId);
    int getTargetLane() const { return targetLane; }
    int getTargetClipId() const { return targetClipId; }

    void setThemeColours(juce::Colour bg, juce::Colour pnl, juce::Colour raised,
                         juce::Colour acc, juce::Colour txt, juce::Colour dim,
                         juce::Colour line);

    void paint(juce::Graphics& g) override;
    void resized() override;

    std::function<void()> onClose;
    std::function<void()> onClipChanged;

private:
    const Clip* findClipCopy(Clip& outClip) const;
    void modifyTargetClip(const std::function<void(Clip&)>& fn);
    void refreshFromClip();

    StudioEngine& engine;
    int targetLane = -1;
    int targetClipId = -1;
    bool updating = false;

    juce::Colour bgColour     { 0xff16181d };
    juce::Colour panelColour  { 0xff1e2128 };
    juce::Colour raisedColour { 0xff282c35 };
    juce::Colour accentColour { 0xff46c2a8 };
    juce::Colour textColour   { 0xffe8ecf2 };
    juce::Colour dimColour    { 0xff8b93a1 };
    juce::Colour lineColour   { 0xff2d323c };

    juce::Label titleLabel;
    juce::Label infoLabel;
    juce::TextButton loadBtn        { "LOAD" };
    juce::TextButton splitBtn       { "SPLIT" };
    juce::TextButton copyBtn        { "COPY" };
    juce::TextButton consolidateBtn { "JOIN" };
    juce::TextButton deleteBtn      { "DEL" };
    juce::TextButton closeBtn       { "X" };

    juce::Label gainLabel;
    juce::Slider gainSlider;
    juce::Label stretchLabel;
    juce::Slider stretchSlider;
    juce::Label offsetLabel;
    juce::Slider offsetSlider;
    juce::ToggleButton reverseBtn { "REVERSE" };
    juce::ToggleButton syncBtn    { "SYNC TO TEMPO" };

    juce::Rectangle<int> waveBounds;
    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioClipPanel)
};
} // namespace studio
