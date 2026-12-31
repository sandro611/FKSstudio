#pragma once

#include <JuceHeader.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "../Shared.h"
#include "StudioEngine.h"
#include "MixerView.h"

namespace studio
{
//  The timeline: a bar ruler on top and one row per lane. Clips are placed, moved and stretched
//  with the mouse. Bars and beats run left to right.
class TimelineCanvas final : public juce::Component,
                             public juce::FileDragAndDropTarget,
                             public juce::DragAndDropTarget,
                             private juce::Timer
{
public:
    static constexpr int rulerHeight = 28;
    static constexpr int laneHeight = 80;
    static constexpr int subLaneHeight = 30;

    explicit TimelineCanvas(StudioEngine& engineToUse);
    ~TimelineCanvas() override { stopTimer(); }

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;

    //  Drag and drop audio files from the OS directly onto audio lanes.
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    //  Internal drag and drop from the docked Sample Browser.
    bool isInterestedInDragSource(const SourceDetails& dragSourceDetails) override;
    void itemDragEnter(const SourceDetails& dragSourceDetails) override;
    void itemDragMove(const SourceDetails& dragSourceDetails) override;
    void itemDragExit(const SourceDetails& dragSourceDetails) override;
    void itemDropped(const SourceDetails& dragSourceDetails) override;

    void refreshSize();                       // after lanes or the zoom changed
    int currentTimelineBeats() const;

    //  A clip was double-clicked: open its lane in the tracker with that clip selected.
    std::function<void(int lane, int pattern, int iteration)> onOpenClip;
    std::function<void(int lane, int clipId)> onOpenMidiClip;
    std::function<void(int lane, int clipId)> onOpenAudioClip;
    std::function<void()> onSubLanesChanged;

private:
    struct Hit
    {
        int lane = -1;
        int clipId = -1;
        bool onRightEdge = false;
        int iteration = -1;   // 0..3 when hitting one of the 4 iteration squares under a clip
    };

    void timerCallback() override;
    using juce::Component::hitTest;
    Hit hitTest(juce::Point<int> position) const;
    int laneAtY(int y) const;
    double beatAtX(int x) const { return static_cast<double>(x) / pixelsPerBeat; }
    int xForBeat(double beat) const { return static_cast<int>(std::lround(beat * pixelsPerBeat)); }
    void modifyClips(int laneIndex, const std::function<void(ClipList&)>& change);
    static bool overlaps(const ClipList& clips, const Clip& candidate, int ignoreId);
    juce::Rectangle<float> clipRectFor(int laneIndex, const Clip& c) const;
    juce::Rectangle<float> iterationRectFor(int laneIndex, const Clip& c, int iterIndex) const;
    void showClipMenu(int laneIndex, int clipId);
    void showIterationMenu(int laneIndex, int clipId, int iterIndex);
    void showPlaceClipMenu(int laneIndex, int startBeat);
    void showAudioClipMenu(int laneIndex, int clipId);
    void chooseAudioFileForLane(int laneIndex, int startBeat);
    void addClipAt(int laneIndex, int startBeat, int pattern = -1);
    void deleteSelected();
public:
    double getSelectedCellStartBeat() const;
    void setSelectedLaneOnly(int lane)
    {
        selectedLane = lane;
        selectedClipId = -1;
        multiSelection.clear();
        repaint();
    }
private:

    StudioEngine& engine;
    double pixelsPerBeat = 12.0;

    struct SelectedCell { int lane = -1; int clipId = -1; };
    int selectedLane = -1;
    int selectedClipId = -1;
    std::vector<SelectedCell> multiSelection;
    int selectedSubLane = -1;
    int selectedSubTrack = -1;
    int selectedSubClipId = -1;
    int selectedSubPattern = -1;
    bool hasSubTrackClipboard = false;
    std::vector<FrankensteinAudioProcessor::Cell> subClipboardCells;
    struct SubTrackUndoEntry
    {
        int lane = -1;
        int pattern = -1;
        int subTrack = -1;
        std::vector<FrankensteinAudioProcessor::Cell> before;
        std::vector<FrankensteinAudioProcessor::Cell> after;
    };
    std::vector<SubTrackUndoEntry> subUndoStack;
    std::vector<SubTrackUndoEntry> subRedoStack;
    bool hitTestSubLane(juce::Point<int> pt, int& outLane, int& outSubTrack,
                        int& outClipId, int& outPattern) const;
    void clearSubSelection();

    bool isCellSelected(int lane, int clipId) const;
    void clearSelection();
    void selectSingleCell(int lane, int clipId);
    void toggleCellSelection(int lane, int clipId);

    enum class Drag { none, move, resize, loopStart, loopEnd, marquee };
    juce::Point<int> marqueeStart;
    juce::Rectangle<int> marqueeRect;
    bool marqueeAdditive = false;
    std::vector<SelectedCell> marqueeBaseSelection;
    Drag drag = Drag::none;
    int dragLane = -1;
    int dragClipId = -1;
    int dragDropTargetLane = -1;
    int dragDropTargetClipId = -1;
    double grabOffsetBeats = 0.0;
    Clip dragOriginal;

    int shownPlayheadX = -1;
    int shownTheme = -1;
    juce::Colour shownAccent;
    int shownLaneCount = -1;
    uint64_t shownSubTrackSig = 0;
    std::unique_ptr<juce::FileChooser> audioChooser;

    bool fileDragActive = false;
    int fileDropLane = -1;     // existing audio lane index, or -2 for "create new audio lane"
    int fileDropBeat = 0;
};

//  The left column of lane headers, one per lane: name, mute, solo and remove.
class LaneHeaders final : public juce::Component
{
public:
    explicit LaneHeaders(StudioEngine& engineToUse);

    void rebuild();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void setSelectedLane(int lane) { selectedLane = lane; repaint(); }
    int getSelectedLane() const { return selectedLane; }
    std::function<void(int lane)> onLaneSelected;
    std::function<void(int lane, int subTrack)> onSubLaneSelected;
    std::function<void(int lane)> onEditLane;
    std::function<void()> onOpenDustyDeck;
    std::function<void(int lane, int clipId)> onOpenMidiClip;
    std::function<void(int lane, int clipId)> onOpenAudioClip;

private:
    struct Header
    {
        LaneType type = LaneType::tracker;
        juce::Label name;
        LetterToggle mute, solo;
        SymbolButton recArmBtn  { "REC",  SymbolButton::Symbol::rec, true };
        SymbolButton edit       { "EDIT", SymbolButton::Symbol::trackerEdit };
        SymbolButton remove     { "X",    SymbolButton::Symbol::close };
        juce::ComboBox midiInBox;
        juce::ComboBox midiOutBox;
        juce::ComboBox midiInChBox;
        juce::ComboBox midiOutChBox;
        juce::StringArray midiInIds;
        juce::StringArray midiOutIds;
        juce::ComboBox audioInBox;
        SymbolButton monitorBtn { "MON",  SymbolButton::Symbol::headphones, true };
        SymbolButton vstUiBtn   { "UI",   SymbolButton::Symbol::pluginUi, true };
    };

    struct SubHeader
    {
        int laneIndex = -1;
        int subTrack = -1;
        juce::Label name;
        LetterToggle mute, solo;
    };

    StudioEngine& engine;
    std::vector<std::unique_ptr<Header>> headers;
    std::vector<std::unique_ptr<SubHeader>> subHeaders;
    int selectedLane = -1;
    // addButton moved to ArrangerView::pinnedAddButton so it never scrolls off-screen.
    std::unique_ptr<juce::FileChooser> audioChooser;
};

//  Both together, with scrolling.
class ArrangerView final : public juce::Component
{
public:
    explicit ArrangerView(StudioEngine& engineToUse);

    void resized() override;
    void paint(juce::Graphics& g) override;
    void lanesChanged();
    double getSelectedCellStartBeat() const { return canvas.getSelectedCellStartBeat(); }

    std::function<void(int lane, int pattern, int iteration)> onOpenClip;
    std::function<void(int lane, int clipId)> onOpenMidiClip;
    std::function<void(int lane, int clipId)> onOpenAudioClip;
    std::function<void(int lane)> onEditLane;
    std::function<void()> onOpenDustyDeck;

private:
    StudioEngine& engine;
    LaneHeaders headers;
    TimelineCanvas canvas;
    juce::TextButton pinnedAddButton { "+ ADD LANE" };
    struct SyncedViewport final : public juce::Viewport
    {
        std::function<void()> onScrolled;
        void visibleAreaChanged(const juce::Rectangle<int>&) override
        {
            if (onScrolled)
                onScrolled();
        }
    };
    SyncedViewport viewport;
    SubMixerView subMixer;
};
}
