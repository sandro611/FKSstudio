#pragma once

#include <JuceHeader.h>
#include <array>
#include <memory>

#include "StudioEngine.h"
#include "PianoRollView.h"

namespace studio
{
//  Horizontal live sequence launcher grid.
//  Every row maps directly to a lane in StudioEngine and shares its instrument, FX rack,
//  mono mode, gain, pan, mute, solo, and peak meters.
class SequencesView final : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            public juce::DragAndDropTarget,
                            private juce::Timer,
                            private juce::ScrollBar::Listener
{
public:
    explicit SequencesView(StudioEngine& engine);
    ~SequencesView() override;

    void lanesChanged();
    bool isShowingFullPianoRoll() const { return showingFullPianoRoll; }
    std::function<void(bool)> onPianoRollToggled;
    std::function<void(int lane, int pattern, int iter)> onOpenTrackerClip;
    void setThemeColours(juce::Colour bg, juce::Colour pnl, juce::Colour raised,
                         juce::Colour acc, juce::Colour txt, juce::Colour dim, juce::Colour line);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    bool isInterestedInDragSource(const SourceDetails& dragSourceDetails) override;
    void itemDragEnter(const SourceDetails& dragSourceDetails) override;
    void itemDragMove(const SourceDetails& dragSourceDetails) override;
    void itemDragExit(const SourceDetails& dragSourceDetails) override;
    void itemDropped(const SourceDetails& dragSourceDetails) override;

private:
    class InlineEditor;

    void timerCallback() override;
    void scrollBarMoved(juce::ScrollBar* scrollBarThatHasMoved, double newRangeStart) override;
    void updateScrollBar();
    void openAudioChooser(int laneIdx, int slotIdx);
    void showSlotContextMenu(int laneIdx, int slotIdx);
    void showSceneContextMenu(int slotIdx);
    void showLaneIoMenu(int laneIdx);
    void selectSlot(int laneIdx, int slotIdx);
    void createDefaultSlot(int laneIdx, int slotIdx);
    void clearSelectedSlot();
    void performUndo();
    void performRedo();
    int getSceneColumnWidth() const;
    int getActiveEditorHeight() const;
    void openFullPianoRoll(int laneIdx, int slotIdx);

    juce::Rectangle<int> getGridBounds() const;
    juce::Rectangle<int> getClipAreaBounds() const;
    juce::Rectangle<int> getCellBounds(int laneIdx, int slotIdx) const;
    juce::Rectangle<int> getSceneHeaderBounds(int slotIdx) const;
    juce::Rectangle<int> getLaneHeaderBounds(int laneIdx) const;
    juce::Rectangle<int> getLaneIoBounds(int laneIdx) const;
    juce::Rectangle<int> getLaneStopBounds(int laneIdx) const;
    juce::Rectangle<int> getLaneMuteBounds(int laneIdx) const;
    juce::Rectangle<int> getLaneSoloBounds(int laneIdx) const;
    juce::Rectangle<int> getCellPlayBounds(int laneIdx, int slotIdx) const;
    juce::Rectangle<int> getCellRecBounds(int laneIdx, int slotIdx) const;
    juce::Rectangle<int> getCellIterBounds(int laneIdx, int slotIdx, int iterIdx) const;
    juce::Rectangle<int> getCellCycleBounds(int laneIdx, int slotIdx) const;
    juce::Colour laneAccentColour(int laneIdx, LaneType type) const;
    static const char* laneTypeLabel(LaneType type);

    StudioEngine& engine;
    int selectedLane = 0;
    int selectedSlot = 0;
    bool hasSelection = false;
    int scrollX = 0;
    int blinkPhase = 0;
    int dragHoverLane = -1;
    int dragHoverSlot = -1;
    bool cellDragPending = false;
    bool cellDragActive = false;
    int cellDragSrcLane = -1;
    int cellDragSrcSlot = -1;
    juce::Point<int> cellDragStart;
    juce::Point<int> cellDragPos;
    std::array<float, maxLanes> laneMeters {};

    SymbolButton addSceneBtn        { "+", SymbolButton::Symbol::plus };
    SymbolButton removeSceneBtn     { "-", SymbolButton::Symbol::minus };
    SymbolButton seqUndoBtn         { "UNDO", SymbolButton::Symbol::undo };
    SymbolButton seqRedoBtn         { "REDO", SymbolButton::Symbol::redo };
    juce::TextButton addLaneBtn     { "+ ADD LANE" };
    juce::Label quantLabel;
    juce::ComboBox quantBox;
    juce::TextButton stopAllBtn     { "STOP ALL" };
    juce::Label hintLabel;
    juce::ScrollBar hScrollBar      { false };
    std::unique_ptr<InlineEditor> editorPanel;
    PianoRollView seqPianoRoll;
    bool showingFullPianoRoll = false;
    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::Colour background  { 0xff111317 };
    juce::Colour panel       { 0xff191d24 };
    juce::Colour panelRaised { 0xff222832 };
    juce::Colour accent      { 0xff4ecdc4 };
    juce::Colour textColour  { 0xffe6e9ef };
    juce::Colour dimText     { 0xff8b93a1 };
    juce::Colour lineColour  { 0xff2b313c };

    static constexpr int topBarHeight = 38;
    static constexpr int sceneHeaderHeight = 34;
    static constexpr int laneHeaderWidth = 216;
    static constexpr int rowHeight = 76;
    static constexpr int hScrollHeight = 14;
    static constexpr int editorHeight = 206;
    static constexpr int gridPad = 10;
    static constexpr int minCellWidth = 112;
};
} // namespace studio
