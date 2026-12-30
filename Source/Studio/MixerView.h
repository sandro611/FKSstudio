#pragma once

#include <JuceHeader.h>

#include <memory>
#include <vector>

#include "StudioEngine.h"

namespace studio
{
class LevelMeter final : public juce::Component
{
public:
    void pushPeaks(float newL, float newR);
    void paint(juce::Graphics& g) override;

private:
    static float toNormalisedDb(float linear);

    float levelL = 0.0f;
    float levelR = 0.0f;
    float holdL = 0.0f;
    float holdR = 0.0f;
    int holdTicksL = 0;
    int holdTicksR = 0;
};

class ChannelStrip final : public juce::Component
{
public:
    ChannelStrip(StudioEngine& engineToUse, int laneIndexOrMaster, int subTrackIndexIn = -1); // -1 = Master
    ~ChannelStrip() override;

    void syncFromEngine();
    void updateMeters();
    void rebuildSlots();
    void refreshTheme();

    void paint(juce::Graphics& g) override;
    void resized() override;

    bool isMaster() const { return laneIndex < 0; }
    bool isSubTrack() const { return subTrackIndex >= 0 && laneIndex >= 0; }
    int getLaneIndex() const { return laneIndex; }
    int getSubTrackIndex() const { return subTrackIndex; }
    void setHighlighted(bool on);

private:
    PluginRack* getRack() const;
    void showAddEffectMenu();
    void showPluginMenu(juce::Component& target, int replaceSlotIndex);
    void browseVst3AndAdd(int replaceSlotIndex = -1);
    void updateGainLabel();
    void rebuildIoControls();

    struct SlotRow
    {
        juce::TextButton bypassBtn { "B" };
        juce::TextButton nameBtn;
        juce::TextButton swapBtn { "<>" };
        juce::TextButton upBtn { "^" };
        juce::TextButton downBtn { "v" };
        juce::TextButton removeBtn { "x" };
    };

    StudioEngine& engine;
    int laneIndex = -1;
    int subTrackIndex = -1;
    bool highlighted = false;

    juce::Label nameLabel;
    juce::TextButton addFxBtn { "+ FX" };
    juce::Viewport fxViewport;
    juce::Component fxListContent;
    std::vector<std::unique_ptr<SlotRow>> slotRows;

    std::unique_ptr<juce::LookAndFeel> faderLnf;
    juce::Slider fader;
    juce::Label gainLabel;
    LevelMeter meter;
    juce::Slider panKnob;
    juce::TextButton monoBtn { "ST" };
    juce::TextButton muteBtn { "M" };
    juce::TextButton soloBtn { "S" };

    // Per-channel I/O and MIDI channel routing (hidden on Master and Tracker lanes).
    juce::ComboBox inDeviceBox;
    juce::ComboBox inChannelBox;
    juce::ComboBox outDeviceBox;
    juce::ComboBox outChannelBox;
    juce::StringArray midiInIds;
    juce::StringArray midiOutIds;
    juce::TextButton monitorBtn { "MON" };

    std::unique_ptr<juce::FileChooser> fileChooser;
};

class MixerView final : public juce::Component, private juce::Timer
{
public:
    explicit MixerView(StudioEngine& engineToUse);
    ~MixerView() override;

    void lanesChanged();
    void refreshTheme();

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;

    StudioEngine& engine;
    juce::Viewport lanesViewport;
    juce::Component lanesContainer;
    std::vector<std::unique_ptr<ChannelStrip>> laneStrips;
    std::unique_ptr<ChannelStrip> masterStrip;
};

class SubMixerView final : public juce::Component, private juce::Timer
{
public:
    explicit SubMixerView(StudioEngine& engineToUse);
    ~SubMixerView() override;

    void setLane(int newLaneIndex, int focusSubTrack = -1);
    int getLaneIndex() const { return laneIndex; }
    void refreshTheme();

    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;

    std::function<void()> onCloseRequested;
    std::function<void(int laneIndex)> onOpenTrackerRequested;

private:
    void timerCallback() override;
    void rebuildStrips();

    StudioEngine& engine;
    int laneIndex = -1;
    int focusedSubTrack = -1;

    juce::Label badgeLabel;
    juce::Label titleLabel;
    juce::TextButton openTrackerBtn { "OPEN TRACKER" };
    juce::TextButton closeBtn { "X" };

    juce::Viewport stripsViewport;
    juce::Component stripsContainer;
    std::vector<std::unique_ptr<ChannelStrip>> subStrips;
};
} // namespace studio
