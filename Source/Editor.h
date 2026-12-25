#pragma once

#include <vector>
#include <array>
#include <cstdint>
#include <memory>
#include <functional>

#include "Processor.h"
#include "Shared.h"
#include "FxPanel.h"

//==============================================================================
class TrackerGrid final : public juce::Component, private juce::Timer
{
public:
    explicit TrackerGrid(FrankensteinAudioProcessor& processorToUse);

    void setNoteInput(int note, int velocity, int slice);
    void setCommandInput(FrankensteinAudioProcessor::Command command, int valueX, int valueY,
                         int extra1 = 0, int extra2 = 0, int extra3 = 0, int extra4 = 0);
    void applyCommandToSelectedLine();
    void toggleCommandOnSelectedLine();
    void copyPatternToPattern(int fromPattern, int toPattern);

    //  Ctrl+C / Ctrl+V: single cell or marked block selection.
    bool copySelectedCell();
    bool pasteToSelectedCell();
    bool deleteSelectedCell();
    void clearMarkSelection();
    bool hasBlockSelection() const { return hasMarkSelection; }
    void getMarkSelectionBounds(int& minL, int& maxL, int& minT, int& maxT) const;
    void extendMarkSelectionBy(int deltaLine, int deltaTrack);

    void setSelectedTrack(int track);
    void setSelectedLine(int line);
    int getSelectedTrack() const { return selectedTrack; }
    int getSelectedLine() const { return selectedLine; }

    void paint(juce::Graphics& graphics) override;
    void resized() override {}
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

    std::function<void(int)> onTrackSelected;
    std::function<void(int, int)> onCellSelected;
    std::function<void(const juce::String&)> onStatus;
    std::function<void(int command, int fieldId)> onEffectParamFocus; // -1 clears; 0=X/XY/Slices, 1=Y, 2..5=Extra1..4

    //  Effect keys 1-9: held key + wheel edits a parameter of the effect under the mouse.
    bool effectKeyRepeat(int command);
    void resetEffectEdit();

private:
    void editEffectParameter(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel, int command);
    void nextEffectParameter();
    void announceEffectParameter(int command, const juce::String& valueText);
    bool effectKeyActive = false;
    int effectKeyCommand = -1;
    int effectParamCommand = -1;
    int effectParamIndex = 0;
    juce::String activeParamBadge;

    void parentHierarchyChanged() override;
    void selectTrack(int track);
    void timerCallback() override;
    void updateRepaintTimer();
    juce::String noteName(int note) const;

    static constexpr int lineNumberWidth = 54;
    static constexpr int headerHeight = 31;
    static constexpr int rowHeight = 24;

    bool hitTestCell(juce::Point<int> position, int& line, int& track) const;

    //  Note dragging: left-drag a note to any line (and any track). Ctrl copies instead of moving.
    juce::Rectangle<int> cellRect(int line, int track) const;
    bool dragPending = false;
    bool dragActive = false;
    bool dragCopy = false;
    int dragFromLine = -1, dragFromTrack = -1, dragToLine = -1, dragToTrack = -1;

    //  Mark / block selection (drag across grid or Shift+click / Shift+arrows).
    bool isCellInMarkSelection(int line, int track) const;
    bool hasMarkSelection = false;
    bool markDragPending = false;
    bool markDragActive = false;
    int selAnchorLine = 0, selAnchorTrack = 0;
    int selEndLine = 0, selEndTrack = 0;
    int blockCopyRows = 0, blockCopyCols = 0;
    std::vector<FrankensteinAudioProcessor::Cell> blockClipboard;

    FrankensteinAudioProcessor& processor;
    int inputNote = 60;
    int inputVelocity = 100;
    int inputSlice = 0;
    FrankensteinAudioProcessor::CommandCell inputCommand {};
    int selectedTrack = 0;
    int selectedLine = 0;

    int lastPaintedLine = -2;
};

//==============================================================================
// Waveform display with editable sample editing: draggable trim handles at the
// outer edges and draggable slice markers in between.
class SampleWaveformView final : public juce::Component, private juce::Timer
{
public:
    explicit SampleWaveformView(FrankensteinAudioProcessor& processorToUse);

    void setTrack(int track);
    void paint(juce::Graphics& graphics) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;

    std::function<void()> onEdit;

private:
    void parentHierarchyChanged() override;
    void timerCallback() override;
    void refreshSampleBounds();
    bool hitTestMarker(juce::Point<int> position, int& markerIndex) const;
    void applyMarkerDrag(int markerIndex, float fraction);

    FrankensteinAudioProcessor& processor;
    int track = 0;

    juce::Rectangle<float> inner {};
    int sampleFrames = 0;
    float regionStartFraction = 0.0f;
    float regionEndFraction = 1.0f;

    int draggingMarker = -1;
    int hoverMarker = -1;
    int playingSliceShown = -1;
};

//==============================================================================
// The list model for the sample library panel. Rows come straight from the
// processor; a double-click is reported through a callback so the model does
// not need the editor's type.
class LibraryListModel final : public juce::ListBoxModel
{
public:
    explicit LibraryListModel(FrankensteinAudioProcessor& processorToUse);

    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent& event) override;

    std::function<void(const juce::String&)> onEntryDoubleClicked;

private:
    FrankensteinAudioProcessor& processor;
};

//==============================================================================
//  One colour of one control, as the control was built (the base palette), so a theme
//  can always be worked out from the original and never from an already tinted colour.
struct ThemedColour
{
    juce::Component::SafePointer<juce::Component> component;
    int colourId = 0;
    juce::Colour base;
};

//==============================================================================
// A small oscilloscope on the selected track's output. It waits for a rising zero crossing
// so a steady tone holds still on screen.
class OscilloscopeView final : public juce::Component, private juce::Timer
{
public:
    explicit OscilloscopeView(FrankensteinAudioProcessor& processorToUse);
    ~OscilloscopeView() override { stopTimer(); }

    void setTrack(int newTrack);
    void paint(juce::Graphics& graphics) override;

private:
    void timerCallback() override;

    static constexpr int snapshotSize = 2048;
    static constexpr int windowSize = 1024;

    FrankensteinAudioProcessor& processor;
    int track = 0;
    int start = 0;
    bool wasSilent = true;
    std::array<float, snapshotSize> snapshot {};
};

//==============================================================================
//  The logo, tinted with the theme colour: the white of the artwork becomes the accent and the dark
//  outlines stay dark shades of it. The tinted copy is rebuilt only when the theme changes.
class ThemedLogo final : public juce::Component
{
public:
    ThemedLogo() { setInterceptsMouseClicks(false, false); }

    void setImage(const juce::Image& image)
    {
        source = image.convertedToFormat(juce::Image::ARGB);
        tinted = {};
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        if (!source.isValid())
            return;
        if (!tinted.isValid() || tintedFor != accent)
            rebuild();
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(tinted, getLocalBounds().toFloat(), juce::RectanglePlacement::centred);
    }

private:
    void rebuild()
    {
        tintedFor = accent;
        tinted = source.createCopy();
        for (int y = 0; y < source.getHeight(); ++y)
        {
            for (int x = 0; x < source.getWidth(); ++x)
            {
                const auto pixel = source.getPixelAt(x, y);
                if (pixel.getAlpha() == 0)
                    continue;
                tinted.setPixelAt(x, y, accent.withMultipliedBrightness(pixel.getPerceivedBrightness())
                                              .withAlpha(pixel.getAlpha()));
            }
        }
    }

    juce::Image source, tinted;
    juce::Colour tintedFor;
};

//==============================================================================
//  An LCD-style counter (seven-segment digits) that shows the line being played and counts up
//  as the pattern runs.
class PlayLineLcd final : public juce::Component, private juce::Timer
{
public:
    explicit PlayLineLcd(FrankensteinAudioProcessor& processorToUse);
    ~PlayLineLcd() override { stopTimer(); }

    void paint(juce::Graphics& graphics) override;

private:
    void timerCallback() override;

    FrankensteinAudioProcessor& processor;
    int shownLine = -2;
    int shownLength = -1;
};

//==============================================================================
class FrankensteinAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                               public juce::FileDragAndDropTarget,
                                               private juce::Timer
{
public:
    explicit FrankensteinAudioProcessorEditor(FrankensteinAudioProcessor& processor);
    ~FrankensteinAudioProcessorEditor() override;

    void paint(juce::Graphics& graphics) override;
    void paintOverChildren(juce::Graphics& graphics) override;
    void resized() override;
    void parentHierarchyChanged() override;

    // Dropping audio files from the DAW's browser or the file explorer loads them.
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    static void styleSlider(juce::Slider& slider, const juce::String& suffix = {});
    static void styleLabel(juce::Label& label, const juce::String& text);
    static void styleCombo(juce::ComboBox& combo);
    void refreshSampleControls();
    void refreshClipButtons();
    void refreshClipIterations();
    void refreshTrackPlaybackButtons();
    void showClipIterationMenu(int clip, int iter);
    void refreshCellSelection(int line, int track);
    void setHighlightedEffectParam(int command, int fieldId);
    void paintOverChildren(juce::Graphics& g) override;
    void refreshSampleEditLabels();
    void refreshMidiTargetList(bool force = false);
    void commitSampleSettings();
    void chooseSampleFile();
    void refreshLibraryList();
    void chooseLibraryFolder();
    void loadLibraryEntryNamed(const juce::String& name);
    void exportChops();
    void choosePatternFolder();
    void savePattern();
    void loadPattern();

    void refreshEverythingFromProcessor();
    void refreshCommandPanel();
    void commitCommand();
    void updateTimeControls();
    void applyAlwaysOnTop();
    bool performUndo(bool redo);
    void timerCallback() override;
    int shownPlayingClip = -2;
    void captureBaseColours();

public:
    // Re-tints every control for the current theme. Called for every open window.
    void remapColours();

    // Inside FKStracker Studio the window around the editor belongs to the app, and the arranger
    // drives the clips, so the window buttons and HOST SYNC are switched off.
    void setEmbedded(bool embedded);

private:
    void toggleMinimised();
    void showFooterMessage(const juce::String& text);
    int footerToken = 0;
    juce::String defaultFooter;
    void showFxPanel(bool show);
    int trackForDropPoint(juce::Point<int> point) const;
    void configureExtraControls(int command, bool resetValues);
    void updateExtraLabels();

    FrankensteinAudioProcessor& processor;
    TrackerGrid grid;
    juce::Viewport trackerViewport;
    SampleWaveformView waveform;
    OscilloscopeView scope;
    PlayLineLcd lineLcd;
    FxPanel fxPanel;
    juce::TextButton fxButton { "TRACK FX" };
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::unique_ptr<juce::FileChooser> libraryChooser;
    std::unique_ptr<juce::FileChooser> patternChooser;
    std::unique_ptr<juce::FileChooser> patternLoadChooser;
    std::unique_ptr<LibraryListModel> libraryModel;

    juce::TextButton runButton { "RUN" };
    juce::ToggleButton hostSyncButton { "HOST SYNC" };
    juce::ComboBox patternBox;
    std::array<juce::TextButton, FrankensteinAudioProcessor::patternCount> clipButtons;
    struct IterationSquareButton : public juce::TextButton
    {
        std::function<void()> onRightClick;
        void mouseUp(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() && onRightClick)
            {
                onRightClick();
                return;
            }
            juce::TextButton::mouseUp(e);
        }
    };
    std::array<std::array<IterationSquareButton, FrankensteinAudioProcessor::iterationCount>,
               FrankensteinAudioProcessor::patternCount> clipIterButtons;
    juce::TextButton muteMemoButton   { "MMO" };
    juce::TextButton sampleMemoButton { "SMO" };
    SymbolButton cellectionButton { "Cellection", SymbolButton::Symbol::cellection, true };
    juce::ComboBox cellectionModeBox;
    int previousClipForMemo = 0;
    juce::ComboBox lengthBox;
    juce::ComboBox selectedTrackBox;
    juce::ComboBox sliceBox;
    juce::ComboBox noteInputBox;

    juce::ComboBox themeBox;
    juce::ComboBox scaleBox;
    float uiScale = 1.0f;
    int lastIterClip = -2;
    int lastIterEdit = -2;
    std::uint64_t lastIterCustomMask = 0;
    juce::uint32 lastIterTheme = 0;
    int lastPlayingIter = -2;
    int lastPlayingClip = -1;
    void applyUiScale(int choiceId);
    std::vector<ThemedColour> baseColours;
    juce::TextButton minimiseButton;
    juce::TextButton pinButton;
    bool minimised = false;
    int heightBeforeMinimise = 900;
    int dropTrack = -1;

    juce::ComboBox commandBox;
    WheelSlider commandValueX;
    WheelSlider commandValueY;
    std::array<WheelSlider, 4> commandExtra;
    std::array<juce::Label, 4> commandExtraLabel;
    std::array<juce::String, 4> commandExtraName;
    int configuredExtraCommand = -1;
    int highlightedParamField = -1;

    WheelSlider trimStartSlider;
    WheelSlider trimEndSlider;
    WheelSlider fadeInSlider;
    WheelSlider fadeOutSlider;
    WheelSlider gainSlider;
    SymbolButton normalizeButton { "NORMALIZE", SymbolButton::Symbol::normalize };
    SymbolButton reverseSampleButton { "REVERSE", SymbolButton::Symbol::reverse };
    SymbolButton clearTrimButton { "CLEAR TRIM", SymbolButton::Symbol::clearTrim };
    juce::ToggleButton loopButton { "LOOP SLICE" };
    WheelSlider tuneSemiSlider;
    WheelSlider tuneCentsSlider;

    WheelSlider velocitySlider;
    WheelSlider tempoSlider;
    WheelSlider masterSlider;
    SymbolButton loadSampleButton { "LOAD SAMPLE", SymbolButton::Symbol::openFile };
    SymbolButton clearSampleButton { "CLEAR SAMPLE", SymbolButton::Symbol::trash };
    juce::TextButton libraryFolderButton { "LIB FOLDER" };
    juce::TextButton libraryRefreshButton { "SCAN" };
    juce::TextButton saveChopsButton { "SAVE CHOPS" };
    SymbolButton patternFolderButton { "PATTERN FOLDER", SymbolButton::Symbol::folder };
    SymbolButton savePatternButton { "SAVE PATTERN", SymbolButton::Symbol::saveFile };
    SymbolButton loadPatternButton { "LOAD PATTERN", SymbolButton::Symbol::openFile };
    SymbolButton chopButton { "EVEN SLICES", SymbolButton::Symbol::slice };
    SymbolButton clearButton { "CLEAR PATTERN", SymbolButton::Symbol::clear };
    SymbolButton writeCommandButton { "WRITE COMMAND", SymbolButton::Symbol::writeCmd };
    SymbolButton updateCommandButton { "UPDATE COMMAND", SymbolButton::Symbol::updateCmd };

    juce::Label copyLabel;
    juce::Label clipModeLabel;
    juce::ComboBox clipModeBox;
    //  Stretch algorithm selector, centred in the header gap.
    juce::Label stretchAlgoLabel;
    juce::ComboBox stretchAlgoBox;
    juce::ComboBox timeSigBox;
    juce::ComboBox copyFromBox;
    juce::ComboBox copyToBox;
    SymbolButton copyPatternButton { "COPY", SymbolButton::Symbol::copy };
    SymbolButton undoButton { "UNDO", SymbolButton::Symbol::undo };
    SymbolButton redoButton { "REDO", SymbolButton::Symbol::redo };

    ThemedLogo logoImage;
    juce::Label subtitleLabel;
    juce::Label patternLabel;
    juce::Label clipLabel;
    juce::Label effectLabel;
    juce::Label commandValueXLabel;
    juce::Label commandValueYLabel;
    juce::Label selectedCellLabel;
    juce::Label lengthLabel;
    juce::Label trackLabel;
    juce::Label sliceLabel;
    juce::Label noteLabel;
    juce::Label velocityLabel;
    juce::Label tempoLabel;
    juce::Label masterLabel;
    juce::Label sampleNameLabel;
    juce::Label libraryLabel;
    juce::ListBox libraryList;
    juce::Label footerLabel;
    juce::Label hotkeyLabel;

    juce::Label editSectionLabel;
    juce::Label trimStartLabel;
    juce::Label trimEndLabel;
    juce::Label fadeInLabel;
    juce::Label fadeOutLabel;
    juce::Label gainLabel;
    juce::Label tuneLabel;
    juce::ComboBox timeModeBox;
    WheelSlider fitLinesSlider, sampleBpmSlider;
    juce::TextButton fitAutoButton;
    juce::Label timeModeLabel, fitLinesLabel, sampleBpmLabel;
    juce::Label clipTypeLabel, trackTypeLabel, midiChLabel, audioInLabel;
    juce::ComboBox clipTypeBox, trackTypeBox, midiChBox, audioInBox;
    juce::Slider midiAttackSlider, midiDecaySlider, midiSustainSlider, midiReleaseSlider;
    juce::Slider midiVelocitySlider, midiOctaveSlider;
    juce::Label midiSendRecvLabel;
    juce::TextButton midiSendButton { "SEND" };
    juce::TextButton midiRecvButton { "RECV" };
    juce::Label midiTargetLabel;
    juce::ComboBox midiTargetBox;
    std::vector<int> midiTargetLaneIds;
    SymbolButton midiTargetRefreshBtn { "REFRESH", SymbolButton::Symbol::refresh };

    std::array<juce::Label, FrankensteinAudioProcessor::channelCount> trackLabels;
    std::array<WheelSlider, FrankensteinAudioProcessor::channelCount> trackGains;
    std::array<LetterToggle, FrankensteinAudioProcessor::channelCount> trackMutes;
    std::array<LetterToggle, FrankensteinAudioProcessor::channelCount> trackSolos;
    std::array<juce::TextButton, FrankensteinAudioProcessor::channelCount> trackPlayButtons;
    std::array<juce::TextButton, FrankensteinAudioProcessor::channelCount> trackStopButtons;
    std::unique_ptr<ComboAttachment> patternAttachment;
    std::unique_ptr<ComboAttachment> lengthAttachment;
    std::unique_ptr<ComboAttachment> clipModeAttachment;
    std::unique_ptr<ComboAttachment> stretchAlgoAttachment;
    std::unique_ptr<ButtonAttachment> runAttachment;
    std::unique_ptr<ButtonAttachment> syncAttachment;
    std::unique_ptr<SliderAttachment> tempoAttachment;
    std::unique_ptr<SliderAttachment> masterAttachment;
    std::array<std::unique_ptr<SliderAttachment>, FrankensteinAudioProcessor::channelCount> trackGainAttachments;
    std::array<std::unique_ptr<ButtonAttachment>, FrankensteinAudioProcessor::channelCount> trackMuteAttachments;
    std::array<std::unique_ptr<ButtonAttachment>, FrankensteinAudioProcessor::channelCount> trackSoloAttachments;

    bool updatingFromModel = false;
    juce::TooltipWindow tooltipWindow { this, 2000 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FrankensteinAudioProcessorEditor)
};