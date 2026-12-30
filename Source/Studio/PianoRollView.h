#pragma once

#include <JuceHeader.h>
#include <functional>
#include <set>
#include <vector>
#include "../Shared.h"
#include "StudioEngine.h"

namespace studio
{

// Shared built-in pattern generator (Classic / Acid RandomGen / Beat RandomGen).
// modeIndex: 0 = Classic, 1 = Acid RandomGen, 2 = Beat RandomGen
// beatStyle: 0 = House, 1 = Techno, 2 = Breakbeat, 3 = Hip Hop, 4 = Hardcore, 5 = Rock
void generatePatternNotes(std::vector<MidiNote>& notesOut, int& nextNoteId, double clipLengthBeats,
                          int rootPitchClass, int scaleIndex, int octMin, int octMax,
                          double density01, int modeIndex = 0, int beatStyle = 0,
                          double aux01 = 0.25, double snapBeats = 0.25,
                          int lowestNote = 24, int highestNote = 95,
                          uint64_t seedOverride = 0);
class PianoRollView final : public juce::Component,
                            private juce::Timer
{
public:
    explicit PianoRollView(StudioEngine& engineIn);
    ~PianoRollView() override;

    void setTargetClip(int laneIndex, int clipId);
    void setTargetSequenceSlot(int laneIndex, int slotIndex);
    int getTargetLane() const { return targetLane; }
    int getTargetClipId() const { return targetClipId; }
    int getTargetSequenceSlot() const { return targetSeqSlot; }

    void setThemeColours(juce::Colour bg, juce::Colour pnl, juce::Colour raised,
                         juce::Colour acc, juce::Colour txt, juce::Colour dim,
                         juce::Colour line);

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

    std::function<void()> onClose;
    std::function<void()> onNotesChanged;

private:
    class Grid final : public juce::Component
    {
    public:
        explicit Grid(PianoRollView& ownerIn);

        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& event) override;
        void mouseDoubleClick(const juce::MouseEvent& event) override;
        void mouseDrag(const juce::MouseEvent& event) override;
        void mouseUp(const juce::MouseEvent& event) override;
        void mouseMove(const juce::MouseEvent& event) override;
        void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
        bool keyPressed(const juce::KeyPress& key) override;

        void refreshSize();
        void deleteSelectedNote();
        void selectAllNotes();
        void cutSelectedNote();
        void copySelectedNote();
        void duplicateSelectedNotes();
        void moveSelectedNotes(double deltaBeats, int deltaSemitones);
        void pasteNoteAt(double beat);
        void splitNote(int noteId, double splitBeat);
        void divideNotesInPlace(int noteId, int parts); // parts == 0 divides by snap grid
        void joinSelectedNote();
        void toggleMuteSelectedNote();
        void quantizeNotes();
        void generateRandomNotes(int rootPitchClass, int scaleIndex, int octMin, int octMax, double density01,
                                 int modeIndex = 0, int beatStyle = 0, double aux01 = 0.25);
        void resizeSelectedNoteBy(double deltaBeats, double factor = 1.0);
        void showNoteMenu(int noteId, double clickBeat);

        int selectedNoteId = -1;
        std::set<int> selectedNoteIds;
        bool brushMode = false;
        double snapBeats = 0.25;      // 1/16 note default
        double defaultLength = 0.5;   // 1/8 note default
        int defaultVelocity = 100;

        static constexpr int lowestNote = 24;   // C1
        static constexpr int highestNote = 95;  // B6
        static constexpr int numNotes = highestNote - lowestNote + 1;
        static constexpr int keyWidth = 48;
        static constexpr int rowHeight = 14;
        float pixelsPerBeat = 84.0f;

    private:
        enum class DragMode { none, move, resize, marquee, keyAudition };

        int noteAtY(int y) const;
        int yForNote(int note) const;
        double beatAtX(int x) const;
        int xForBeat(double beat) const;
        double snapBeat(double beat) const;
        juce::Rectangle<float> rectForNote(const MidiNote& mn) const;
        int findNoteAt(juce::Point<int> pt, bool& onRightEdge) const;
        static bool isBlackKey(int note);

        PianoRollView& owner;
        DragMode dragMode = DragMode::none;
        MidiNote dragOriginal {};
        double dragGrabBeatOffset = 0.0;
        int dragGrabNoteOffset = 0;
        bool hasClipboardNote = false;
        MidiNote clipboardNote {};
        int lastBrushCellKey = -1;
        bool pendingEmptyClick = false;
        bool marqueeAdditive = false;
        juce::Point<int> marqueeStart;
        juce::Rectangle<float> marqueeRect;
        std::vector<MidiNote> dragMultiOriginals;
        int lastDragAuditionNote = -1;
    };

    void startAuditionNote(int note, int velocity, int durationMs = 220);
    void stopAuditionNote();
    int auditionNote = -1;
    int auditionLane = -1;
    double auditionReleaseMs = 0.0;

    void timerCallback() override;
    void refreshHeader();
    void updateIterationButtons();
    void syncExpressionFromSelected();
    const Clip* findClipCopy(Clip& outClip) const;
    void modifyTargetClip(const std::function<void(Clip&)>& fn);

    StudioEngine& engine;
    int targetLane = -1;
    int targetClipId = -1;
    int targetSeqSlot = -1; // >= 0 when editing a live sequence slot on the SEQ page
    int activeIteration = -1; // -1 = Main, 0..3 = Iteration 1..4

    juce::Colour bgColour     { 0xff16181d };
    juce::Colour panelColour  { 0xff1e2128 };
    juce::Colour raisedColour { 0xff282c35 };
    juce::Colour accentColour { 0xff46c2a8 };
    juce::Colour textColour   { 0xffe8ecf2 };
    juce::Colour dimColour    { 0xff8b93a1 };
    juce::Colour lineColour   { 0xff2d323c };

    void showInstrumentMenu();

    juce::Label titleLabel;
    juce::TextButton instBtn { "INST: NONE" };
    juce::TextButton vstUiBtn { "UI" };
    std::unique_ptr<juce::FileChooser> vstChooser;
    juce::Label snapLabel;
    juce::ComboBox snapBox;
    juce::Label velLabel;
    juce::Slider velSlider;
    SymbolButton splitBtn { "SPLIT", SymbolButton::Symbol::split };
    SymbolButton extendBtn { "EXT", SymbolButton::Symbol::extend };
    SymbolButton shortenBtn { "SHR", SymbolButton::Symbol::shorten };
    SymbolButton cutBtn { "CUT", SymbolButton::Symbol::cut };
    SymbolButton clearBtn { "CLEAR", SymbolButton::Symbol::clear };
    SymbolButton closeBtn { "X", SymbolButton::Symbol::close };
    juce::TextButton iterMainBtn { "M" };
    std::array<juce::TextButton, Clip::iterationCount> iterBtns;
    juce::TextButton iterCycleBtn { "CYCLE" };
    juce::ComboBox iterCycleModeBox;

    // MIDI settings column (between piano roll and right-hand tools panel)
    juce::Label midiToolsLabel;
    SymbolButton octDownBtn   { "OCT -", SymbolButton::Symbol::octDown };
    SymbolButton octUpBtn     { "OCT +", SymbolButton::Symbol::octUp };
    SymbolButton reverseBtn   { "REVERSE", SymbolButton::Symbol::reverse };
    juce::Label humanizeLabel;
    juce::Slider humanizeSlider;
    SymbolButton humanizeBtn  { "HUMANIZE", SymbolButton::Symbol::humanize };
    SymbolButton randVelBtn   { "RAND VEL", SymbolButton::Symbol::randVel };

    // Right-hand side panel (fills space beside the grid)
    juce::Label sideToolsLabel;
    SymbolButton drawToolBtn { "DRAW", SymbolButton::Symbol::draw, true };
    SymbolButton brushToolBtn { "BRUSH", SymbolButton::Symbol::brush, true };
    SymbolButton joinBtn { "JOIN", SymbolButton::Symbol::join };
    SymbolButton muteBtn { "MUTE", SymbolButton::Symbol::mute };
    SymbolButton quantBtn { "QUANT", SymbolButton::Symbol::quant };

    juce::Label sideExprLabel;
    juce::Label bendLabel;
    juce::Slider bendSlider;
    juce::Label modLabel;
    juce::Slider modSlider;

    void updateRandomModeUi();

    juce::Label sideRandLabel;
    juce::ComboBox modeBox;
    juce::ComboBox beatStyleBox;
    juce::ComboBox scaleBox;
    juce::ComboBox rootBox;
    juce::ComboBox octBox;
    juce::Label densityLabel;
    juce::Slider densitySlider;
    juce::Label randAuxLabel;
    juce::Slider randAuxSlider;
    SymbolButton genRandomBtn { "GEN RANDOM", SymbolButton::Symbol::random };

    class VelocityLane final : public juce::Component
    {
    public:
        explicit VelocityLane(PianoRollView& ownerIn) : owner(ownerIn) {}
        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& event) override;
        void mouseDrag(const juce::MouseEvent& event) override;
        void mouseUp(const juce::MouseEvent& event) override;
    private:
        void applyVelocityAt(juce::Point<int> pt, bool pushUndo);
        PianoRollView& owner;
        bool pushedUndoThisDrag = false;
    };

    juce::Viewport viewport;
    Grid grid;
    VelocityLane velocityLane;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PianoRollView)
};
} // namespace studio
