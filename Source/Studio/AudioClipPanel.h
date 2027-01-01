#pragma once

#include <JuceHeader.h>
#include <functional>
#include <map>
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
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;

    std::function<void()> onClose;
    std::function<void()> onClipChanged;

private:
    struct PanelIconBtn final : public juce::TextButton
    {
        enum Kind { Load, Split, Copy, Join, Delete };
        Kind kind;
        explicit PanelIconBtn(Kind k, const juce::String& name) : juce::TextButton(name), kind(k) {}
        void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    };

    const Clip* findClipCopy(Clip& outClip) const;
    void modifyTargetClip(const std::function<void(Clip&)>& fn);
    void refreshFromClip();
    void splitClipAtNorm(double norm);
    void splitSelection();
    void joinLane();
    void reverseRangeOrClip();
    void pitchShiftRangeOrClip(float semitones);
    void silenceSelection();
    void trimToSelection();
    void divideClipInPlace(int parts);
    void normalizeRangeOrClip();
    void applyFade(bool fadeIn);
    void showEditContextMenu(juce::Point<int> screenPos, int hitMarkerIdx);
    bool hasValidSelection() const { return hasSelection && std::abs(selEndNorm - selStartNorm) > 0.002; }
    void getOrderedSelection(double& outA, double& outB) const { outA = juce::jmin(selStartNorm, selEndNorm); outB = juce::jmax(selStartNorm, selEndNorm); }
    void detectBeatsAndPlaceMarkers();
    void requestBpmAnalysisIfNeeded(const Clip& clip);

    double snapNormToGrid(double norm, int lengthBeats) const;
    int findMarkerAt(juce::Point<float> p, const Clip& clip) const;
    double xToNorm(float x) const;
    float normToX(double norm) const;
    double visibleSpanNorm() const { return 1.0 / juce::jmax(1.0, viewZoom); }
    void clampViewOffset();

    StudioEngine& engine;
    int targetLane = -1;
    int targetClipId = -1;
    bool updating = false;
    int draggingMarkerIdx = -1;
    int hoverMarkerIdx = -1;

    // Horizontal zoom & pan state (Ctrl+Wheel zoom, Middle-mouse drag pan)
    double viewZoom = 1.0;
    double viewOffsetNorm = 0.0;
    bool panningView = false;
    float panStartX = 0.0f;
    double panStartOffset = 0.0;

    // Sample edit mode: mark-select grid, cursor split line (Ctrl+X), and context menu tools
    bool editSampleMode = false;
    bool draggingSelection = false;
    bool hasSelection = false;
    double selAnchorNorm = 0.0;
    double selStartNorm = 0.0;
    double selEndNorm = 0.0;
    bool hasCursor = false;
    double cursorNorm = 0.5;

    juce::Colour bgColour     { 0xff16181d };
    juce::Colour panelColour  { 0xff1e2128 };
    juce::Colour raisedColour { 0xff282c35 };
    juce::Colour accentColour { 0xff46c2a8 };
    juce::Colour textColour   { 0xffe8ecf2 };
    juce::Colour dimColour    { 0xff8b93a1 };
    juce::Colour lineColour   { 0xff2d323c };

    juce::Label titleLabel;
    juce::Label infoLabel;
    PanelIconBtn loadBtn        { PanelIconBtn::Load,   "LOAD" };
    PanelIconBtn splitBtn       { PanelIconBtn::Split,  "SPLIT" };
    PanelIconBtn copyBtn        { PanelIconBtn::Copy,   "COPY" };
    PanelIconBtn consolidateBtn { PanelIconBtn::Join,   "JOIN" };
    PanelIconBtn deleteBtn      { PanelIconBtn::Delete, "DEL" };
    juce::TextButton closeBtn   { "X" };

    juce::Label gainLabel;
    juce::Slider gainSlider;
    juce::Label stretchLabel;
    juce::Slider stretchSlider;
    juce::Label offsetLabel;
    juce::Slider offsetSlider;
    juce::ToggleButton reverseBtn { "REVERSE" };
    juce::ToggleButton syncBtn    { "SYNC TO TEMPO" };

    juce::Label gridLabel;
    juce::ComboBox gridBox;
    juce::ToggleButton snapBtn    { "SNAP" };
    juce::TextButton quantizeBtn  { "QUANTIZE" };
    juce::TextButton clearMkBtn   { "CLR MK" };
    juce::TextButton detectBeatsBtn { "BEATS" };
    juce::TextButton editModeBtn    { "EDIT" };
    juce::TextButton normBtn        { "NORM" };
    juce::TextButton fadeInBtn      { "F-IN" };
    juce::TextButton fadeOutBtn     { "F-OUT" };
    double lastDetectedBpm = 0.0;
    bool analyzingBpm = false;
    struct BpmCacheKey
    {
        const void* bufferPtr = nullptr;
        int numSamples = 0;
        double sampleRate = 0.0;
        bool operator<(const BpmCacheKey& o) const
        {
            if (bufferPtr != o.bufferPtr) return bufferPtr < o.bufferPtr;
            if (numSamples != o.numSamples) return numSamples < o.numSamples;
            return sampleRate < o.sampleRate;
        }
    };
    BpmCacheKey currentBpmKey {};
    std::map<BpmCacheKey, double> bpmCache;
    juce::Label zoomLabel;

    juce::Rectangle<int> waveBounds;
    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioClipPanel)
};
} // namespace studio
