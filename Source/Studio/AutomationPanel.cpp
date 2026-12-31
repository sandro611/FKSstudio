#include "AutomationPanel.h"
#include <map>

#include <algorithm>
#include <cmath>

namespace studio
{
namespace
{
constexpr double kDefaultPixelsPerBeat = 24.0;
constexpr double kMinPixelsPerBeat = 6.0;
constexpr double kMaxPixelsPerBeat = 128.0;
constexpr int kTopPad = 18;
constexpr int kBottomPad = 10;

void styleAutoButton(juce::TextButton& b, bool toggles, bool isRec = false)
{
    b.setClickingTogglesState(toggles);
    b.setColour(juce::TextButton::buttonColourId, panelRaised);
    b.setColour(juce::TextButton::buttonOnColourId, isRec ? juce::Colour(0xffc93b3b) : accent.darker(0.45f));
    b.setColour(juce::TextButton::textColourOffId, textColour);
    b.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
}
} // namespace

//==============================================================================
class AutomationCurveCanvas final : public juce::Component
{
public:
    explicit AutomationCurveCanvas(StudioEngine& e) : engine(e)
    {
        setSize(static_cast<int>(engine.getEffectiveTimelineBeats() * pixelsPerBeat), 200);
    }

    double getPixelsPerBeat() const { return pixelsPerBeat; }

    void setZoomCallback(std::function<void(double, int)> cb)
    {
        onZoomAtMouse = std::move(cb);
    }

    void setPanCallback(std::function<void(int)> cb)
    {
        onPanByDeltaX = std::move(cb);
    }

    void setPixelsPerBeat(double newPpb)
    {
        pixelsPerBeat = juce::jlimit(kMinPixelsPerBeat, kMaxPixelsPerBeat, newPpb);
        const int targetW = juce::jmax(getParentWidth(),
            static_cast<int>(engine.getEffectiveTimelineBeats() * pixelsPerBeat));
        setSize(targetW, getHeight());
        repaint();
    }

    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        if ((event.mods.isCtrlDown() || event.mods.isCommandDown()) && std::abs(wheel.deltaY) > 1.0e-4f)
        {
            const double factor = (wheel.deltaY > 0.0f) ? 1.2 : (1.0 / 1.2);
            const double nextPpb = juce::jlimit(kMinPixelsPerBeat, kMaxPixelsPerBeat, pixelsPerBeat * factor);
            if (std::abs(nextPpb - pixelsPerBeat) > 1.0e-4)
            {
                const double beatUnderMouse = static_cast<double>(event.position.x) / pixelsPerBeat;
                const int offsetInViewport = (onZoomAtMouse != nullptr) ? static_cast<int>(event.position.x) : 0;
                pixelsPerBeat = nextPpb;
                if (onZoomAtMouse != nullptr)
                    onZoomAtMouse(beatUnderMouse, offsetInViewport);
                else
                    setPixelsPerBeat(nextPpb);
            }
            return;
        }
        juce::Component::mouseWheelMove(event, wheel);
    }

    void setSelectedAutoId(int id)
    {
        if (selectedAutoId != id)
        {
            selectedAutoId = id;
            draggingIndex = -1;
            repaint();
        }
    }

    void setStatusCallback(std::function<void(const juce::String&)> cb)
    {
        onStatus = std::move(cb);
    }

    void paint(juce::Graphics& g) override
    {
        const int w = getWidth();
        const int h = getHeight();
        g.fillAll(background);

        const float plotTop = static_cast<float>(kTopPad);
        const float plotBot = static_cast<float>(juce::jmax(kTopPad + 10, h - kBottomPad));
        const float plotH = plotBot - plotTop;

        // Ruler band at top.
        g.setColour(panel);
        g.fillRect(0, 0, w, kTopPad);
        g.setColour(lineColour);
        g.drawHorizontalLine(kTopPad - 1, 0.0f, static_cast<float>(w));

        // Bar / beat grid.
        const auto clip = g.getClipBounds();
        const int firstBeat = juce::jmax(0, static_cast<int>(std::floor(clip.getX() / pixelsPerBeat)));
        const int lastBeat = juce::jmin(maxTimelineBeats, static_cast<int>(std::ceil(clip.getRight() / pixelsPerBeat)) + 1);
        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        const double barLen = engine.getBeatsPerBar();
        g.setColour(lineColour.withAlpha(0.35f));
        for (int b = firstBeat; b <= lastBeat; ++b)
            g.drawVerticalLine(static_cast<int>(std::lround(b * pixelsPerBeat)), static_cast<float>(kTopPad), static_cast<float>(h));
        const int firstBar = juce::jmax(0, static_cast<int>(std::floor(static_cast<double>(firstBeat) / barLen)));
        const int lastBar = static_cast<int>(std::ceil(static_cast<double>(lastBeat) / barLen));
        for (int barIdx = firstBar; barIdx <= lastBar; ++barIdx)
        {
            const int x = static_cast<int>(std::lround(static_cast<double>(barIdx) * barLen * pixelsPerBeat));
            g.setColour(lineColour.brighter(0.25f));
            g.drawVerticalLine(x, static_cast<float>(kTopPad), static_cast<float>(h));
            g.setColour(dimText);
            g.drawText(juce::String(barIdx + 1), x + 3, 2, 36, kTopPad - 4, juce::Justification::centredLeft);
        }

        // Horizontal guide lines (0%, 50%, 100%).
        for (float frac : { 0.0f, 0.5f, 1.0f })
        {
            const float y = valueToY(frac, plotTop, plotH);
            g.setColour(frac == 0.5f ? lineColour.withAlpha(0.5f) : lineColour.withAlpha(0.25f));
            g.drawHorizontalLine(static_cast<int>(y), static_cast<float>(clip.getX()), static_cast<float>(clip.getRight()));
        }

        // Active automation curve.
        const auto snap = engine.getAutomationLanes();
        const AutomationLane* active = nullptr;
        if (snap != nullptr)
        {
            for (const auto& al : *snap)
            {
                if (al.id == selectedAutoId)
                {
                    active = &al;
                    break;
                }
            }
        }

        if (active == nullptr)
        {
            g.setColour(dimText);
            g.drawText("No automation for this lane yet - select a parameter and click + ADD",
                       clip.getX() + 16, kTopPad + 24, 460, 24, juce::Justification::centredLeft);
        }
        else
        {
            const bool recArmed = active->armed && engine.isAutoRecordOnly();
            const juce::Colour curveColour = recArmed ? juce::Colour(0xffe04f4f)
                                           : (active->enabled ? accent : dimText);

            if (!active->points.empty())
            {
                juce::Path line;
                const auto& pts = active->points;
                const float firstX = static_cast<float>(pts.front().beat * pixelsPerBeat);
                const float firstY = valueToY(pts.front().value, plotTop, plotH);
                line.startNewSubPath(0.0f, firstY);
                line.lineTo(firstX, firstY);
                for (size_t i = 1; i < pts.size(); ++i)
                    line.lineTo(static_cast<float>(pts[i].beat * pixelsPerBeat), valueToY(pts[i].value, plotTop, plotH));
                line.lineTo(static_cast<float>(w), valueToY(pts.back().value, plotTop, plotH));

                juce::Path fill(line);
                fill.lineTo(static_cast<float>(w), plotBot);
                fill.lineTo(0.0f, plotBot);
                fill.closeSubPath();
                g.setColour(curveColour.withAlpha(0.14f));
                g.fillPath(fill);

                g.setColour(curveColour);
                g.strokePath(line, juce::PathStrokeType(2.0f));

                for (size_t i = 0; i < pts.size(); ++i)
                {
                    const float px = static_cast<float>(pts[i].beat * pixelsPerBeat);
                    if (px < clip.getX() - 10 || px > clip.getRight() + 10)
                        continue;
                    const float py = valueToY(pts[i].value, plotTop, plotH);
                    const float r = (static_cast<int>(i) == draggingIndex) ? 5.5f : 4.0f;
                    g.setColour(textColour);
                    g.fillEllipse(px - r, py - r, r * 2.0f, r * 2.0f);
                    g.setColour(curveColour);
                    g.drawEllipse(px - r, py - r, r * 2.0f, r * 2.0f, 1.5f);
                }
            }
            else
            {
                g.setColour(dimText);
                g.drawText(active->lfoEnabled
                               ? "LFO active (center 50%). Click to add curve points or REC AUTO ONLY + PLAY to record."
                               : "Click to add points, Shift+drag to draw, or enable REC AUTO ONLY + PLAY to record",
                           clip.getX() + 16, kTopPad + 24, 540, 24, juce::Justification::centredLeft);
            }

            if (active->lfoEnabled && active->lfoDepth > 0.0f)
            {
                const int startX = juce::jmax(0, clip.getX());
                const int endX = juce::jmin(w, clip.getRight());
                if (endX > startX)
                {
                    juce::Path lfoPath;
                    const int step = 2;
                    bool started = false;
                    for (int x = startX; x <= endX; x += step)
                    {
                        const double beat = static_cast<double>(x) / pixelsPerBeat;
                        const double previewFreeTime = active->lfoHostSync ? 0.0 : engine.getFreeLfoTimeSec();
                        const float modVal = StudioEngine::evaluateAutomationWithLfo(*active, beat, previewFreeTime, 0.5f);
                        const float py = valueToY(modVal, plotTop, plotH);
                        if (!started)
                        {
                            lfoPath.startNewSubPath(static_cast<float>(x), py);
                            started = true;
                        }
                        else
                        {
                            lfoPath.lineTo(static_cast<float>(x), py);
                        }
                    }
                    g.setColour(curveColour.brighter(0.35f).withAlpha(0.85f));
                    g.strokePath(lfoPath, juce::PathStrokeType(1.4f));
                }
            }
        }

        // Playhead line.
        const int playX = static_cast<int>(std::lround(engine.getPositionBeats() * pixelsPerBeat));
        g.setColour(engine.isAutoRecordOnly() && engine.isPlaying()
                        ? juce::Colour(0xffe04f4f)
                        : accent.brighter(0.3f));
        g.drawVerticalLine(playX, 0.0f, static_cast<float>(h));
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isMiddleButtonDown())
        {
            panning = true;
            lastPanScreenX = event.getScreenX();
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            return;
        }

        if (selectedAutoId < 0)
            return;

        auto pts = copyActivePoints();
        const int hit = findPointAt(pts, event.position);

        if (event.mods.isRightButtonDown())
        {
            if (hit >= 0)
            {
                pts.erase(pts.begin() + hit);
                engine.setAutomationLanePoints(selectedAutoId, std::move(pts));
                repaint();
            }
            return;
        }

        if (event.mods.isShiftDown())
        {
            drawing = true;
            upsertPointAt(pts, event.position);
            engine.setAutomationLanePoints(selectedAutoId, std::move(pts));
            repaint();
            return;
        }

        if (hit >= 0)
        {
            draggingIndex = hit;
        }
        else
        {
            const double b = beatAtX(event.position.x);
            const float v = yToValue(event.position.y);
            pts.push_back(AutomationPoint { b, v });
            std::sort(pts.begin(), pts.end(),
                      [](const AutomationPoint& a, const AutomationPoint& bPt) { return a.beat < bPt.beat; });
            draggingIndex = findNearestIndex(pts, b);
            engine.setAutomationLanePoints(selectedAutoId, std::move(pts));
            reportStatus(b, v);
            repaint();
        }
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (panning)
        {
            const int sx = event.getScreenX();
            const int dx = sx - lastPanScreenX;
            lastPanScreenX = sx;
            if (onPanByDeltaX != nullptr && dx != 0)
                onPanByDeltaX(dx);
            return;
        }

        if (selectedAutoId < 0)
            return;

        auto pts = copyActivePoints();
        const double b = beatAtX(event.position.x);
        const float v = yToValue(event.position.y);

        if (drawing)
        {
            upsertPointAt(pts, event.position);
            engine.setAutomationLanePoints(selectedAutoId, std::move(pts));
            reportStatus(b, v);
            repaint();
            return;
        }

        if (draggingIndex >= 0 && draggingIndex < static_cast<int>(pts.size()))
        {
            pts[static_cast<size_t>(draggingIndex)].beat = b;
            pts[static_cast<size_t>(draggingIndex)].value = v;
            std::sort(pts.begin(), pts.end(),
                      [](const AutomationPoint& a, const AutomationPoint& bPt) { return a.beat < bPt.beat; });
            draggingIndex = findNearestIndex(pts, b);
            engine.setAutomationLanePoints(selectedAutoId, std::move(pts));
            reportStatus(b, v);
            repaint();
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (panning)
        {
            panning = false;
            setMouseCursor(juce::MouseCursor::NormalCursor);
        }
        draggingIndex = -1;
        drawing = false;
    }

private:
    static float valueToY(float value, float plotTop, float plotH)
    {
        return plotTop + (1.0f - juce::jlimit(0.0f, 1.0f, value)) * plotH;
    }

    float yToValue(float y) const
    {
        const float plotTop = static_cast<float>(kTopPad);
        const float plotBot = static_cast<float>(juce::jmax(kTopPad + 10, getHeight() - kBottomPad));
        return juce::jlimit(0.0f, 1.0f, 1.0f - (y - plotTop) / juce::jmax(1.0f, plotBot - plotTop));
    }

    double beatAtX(float x) const
    {
        return juce::jlimit(0.0, static_cast<double>(maxTimelineBeats), static_cast<double>(x) / pixelsPerBeat);
    }

    std::vector<AutomationPoint> copyActivePoints() const
    {
        const auto snap = engine.getAutomationLanes();
        if (snap == nullptr)
            return {};
        for (const auto& al : *snap)
            if (al.id == selectedAutoId)
                return al.points;
        return {};
    }

    int findPointAt(const std::vector<AutomationPoint>& pts, juce::Point<float> pos) const
    {
        const float plotTop = static_cast<float>(kTopPad);
        const float plotH = static_cast<float>(juce::jmax(10, getHeight() - kTopPad - kBottomPad));
        int best = -1;
        float bestDist = 10.0f;
        for (size_t i = 0; i < pts.size(); ++i)
        {
            const float px = static_cast<float>(pts[i].beat * pixelsPerBeat);
            const float py = valueToY(pts[i].value, plotTop, plotH);
            const float d = pos.getDistanceFrom({ px, py });
            if (d < bestDist)
            {
                bestDist = d;
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    static int findNearestIndex(const std::vector<AutomationPoint>& pts, double beat)
    {
        int best = -1;
        double bestD = 1.0e9;
        for (size_t i = 0; i < pts.size(); ++i)
        {
            const double d = std::abs(pts[i].beat - beat);
            if (d < bestD)
            {
                bestD = d;
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    void upsertPointAt(std::vector<AutomationPoint>& pts, juce::Point<float> pos) const
    {
        const double b = beatAtX(pos.x);
        const float v = yToValue(pos.y);
        auto it = std::lower_bound(pts.begin(), pts.end(), b - 0.08,
                                   [](const AutomationPoint& pt, double beatVal) { return pt.beat < beatVal; });
        if (it != pts.end() && std::abs(it->beat - b) <= 0.08)
            it->value = v;
        else
            pts.insert(it, AutomationPoint { b, v });
    }

    void reportStatus(double beat, float val) const
    {
        if (onStatus == nullptr)
            return;
        const double safeBeat = juce::jmax(0.0, beat);
        const double barLen = juce::jmax(0.25, engine.getBeatsPerBar());
        const int bar = static_cast<int>(std::floor(safeBeat / barLen)) + 1;
        const double beatUnit = 4.0 / static_cast<double>(juce::jmax(1, engine.getTimeSigDenominator()));
        const double beatInBar = std::fmod(safeBeat, barLen) / beatUnit + 1.0;
        onStatus("Bar " + juce::String(bar) + "." + juce::String(beatInBar, 1)
                 + "  |  " + juce::String(val * 100.0f, 1) + "%");
    }

    StudioEngine& engine;
    int selectedAutoId = -1;
    int draggingIndex = -1;
    bool drawing = false;
    bool panning = false;
    int lastPanScreenX = 0;
    double pixelsPerBeat = kDefaultPixelsPerBeat;
    std::function<void(double, int)> onZoomAtMouse;
    std::function<void(int)> onPanByDeltaX;
    std::function<void(const juce::String&)> onStatus;
};

//==============================================================================
int AutomationPanel::LaneListBoxModel::getNumRows()
{
    return static_cast<int>(owner.laneIds.size());
}

void AutomationPanel::LaneListBoxModel::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= static_cast<int>(owner.laneIds.size()))
        return;

    const auto snap = owner.engine.getAutomationLanes();
    const AutomationLane* lane = nullptr;
    if (snap != nullptr)
    {
        for (const auto& al : *snap)
        {
            if (al.id == owner.laneIds[static_cast<size_t>(row)])
            {
                lane = &al;
                break;
            }
        }
    }
    if (lane == nullptr)
        return;

    g.fillAll(selected ? panelRaised.brighter(0.15f) : panel);
    g.setColour(lineColour);
    g.drawHorizontalLine(height - 1, 0.0f, static_cast<float>(width));

    const bool recActive = lane->armed && owner.engine.isAutoRecordOnly();
    const juce::Colour dot = recActive ? juce::Colour(0xffe04f4f)
                           : (lane->armed ? juce::Colour(0xffe07f4f)
                           : (lane->enabled ? accent : dimText));
    g.setColour(dot);
    g.fillEllipse(8.0f, (height - 8.0f) * 0.5f, 8.0f, 8.0f);

    const int numPts = static_cast<int>(lane->points.size());
    const bool hasPts = (numPts > 0);
    int rightEdge = width - 4;

    if (lane->lfoEnabled)
    {
        g.setColour(accent);
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.drawText("LFO", rightEdge - 26, 0, 26, height, juce::Justification::centredRight);
        rightEdge -= 29;
    }

    if (hasPts)
    {
        const juce::String ptText = juce::String(numPts) + "p";
        const int badgeW = juce::jmax(20, 8 + ptText.length() * 6);
        const auto badgeRect = juce::Rectangle<float>(static_cast<float>(rightEdge - badgeW),
                                                      (static_cast<float>(height) - 14.0f) * 0.5f,
                                                      static_cast<float>(badgeW), 14.0f);
        g.setColour(accent.withAlpha(lane->enabled ? 0.22f : 0.10f));
        g.fillRoundedRectangle(badgeRect, 3.0f);
        g.setColour(lane->enabled ? accent : dimText);
        g.drawRoundedRectangle(badgeRect, 3.0f, 1.0f);
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.drawText(ptText, badgeRect.toNearestInt(), juce::Justification::centred, false);
        rightEdge -= (badgeW + 4);
    }

    g.setColour(lane->enabled ? textColour : dimText);
    g.setFont(juce::Font(juce::FontOptions(11.0f, selected ? juce::Font::bold : juce::Font::plain)));
    g.drawText(lane->target.label, 22, 0, juce::jmax(10, rightEdge - 22), height, juce::Justification::centredLeft, true);
}

void AutomationPanel::LaneListBoxModel::selectedRowsChanged(int lastRowSelected)
{
    if (lastRowSelected >= 0 && lastRowSelected < static_cast<int>(owner.laneIds.size()))
        owner.selectAutomationId(owner.laneIds[static_cast<size_t>(lastRowSelected)]);
}

//==============================================================================
AutomationPanel::AutomationPanel(StudioEngine& engineToUse)
    : engine(engineToUse), listModel(*this)
{
    trackBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
    trackBox.setColour(juce::ComboBox::textColourId, textColour);
    trackBox.setColour(juce::ComboBox::outlineColourId, lineColour);
    trackBox.setColour(juce::ComboBox::arrowColourId, accent);
    trackBox.setTooltip("Select which lane's automation and parameters to edit");
    trackBox.onChange = [this]
    {
        if (updatingUi)
            return;
        const int id = trackBox.getSelectedId();
        if (id > 0)
        {
            // Item 1 = Master (-1), Item 2+ = Lane 0, 1, 2...
            selectedTrackLaneIndex = id - 2;
            selectedAutoId = -1;
            refreshParameterList();
            refreshLaneList();
        }
    };
    addAndMakeVisible(trackBox);

    paramBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
    paramBox.setColour(juce::ComboBox::textColourId, textColour);
    paramBox.setColour(juce::ComboBox::outlineColourId, lineColour);
    paramBox.setColour(juce::ComboBox::arrowColourId, accent);
    paramBox.setTextWhenNothingSelected("SELECT PARAMETER...");
    paramBox.setTooltip("Choose a parameter for the selected lane or its instrument");
    addAndMakeVisible(paramBox);

    refreshBtn.setTooltip("Refresh available lane and plugin parameters");
    refreshBtn.onClick = [this] { refreshParameterList(); };
    addAndMakeVisible(refreshBtn);

    addBtn.setTooltip("Add an automation lane for the selected parameter");
    addBtn.onClick = [this]
    {
        const int idx = paramBox.getSelectedId() - 1;
        if (idx >= 0 && idx < static_cast<int>(availableParams.size()))
        {
            const int id = engine.addAutomationLane(availableParams[static_cast<size_t>(idx)]);
            refreshLaneList();
            selectAutomationId(id);
        }
    };
    addAndMakeVisible(addBtn);

    armBtn.setTooltip("Arm the selected automation lane for recording");
    armBtn.onClick = [this]
    {
        if (!updatingUi && selectedAutoId >= 0)
            engine.setAutomationLaneArmed(selectedAutoId, armBtn.getToggleState());
        laneList.repaint();
        canvas->repaint();
    };
    addAndMakeVisible(armBtn);

    recOnlyBtn.setTooltip("Record only automation while playing (leaves MIDI and audio cells untouched)");
    recOnlyBtn.onClick = [this]
    {
        if (!updatingUi)
            engine.setAutoRecordOnly(recOnlyBtn.getToggleState());
        syncToolbarButtons();
        laneList.repaint();
        canvas->repaint();
    };
    addAndMakeVisible(recOnlyBtn);

    enableBtn.setTooltip("Enable or bypass playback of the selected automation lane");
    enableBtn.onClick = [this]
    {
        if (!updatingUi && selectedAutoId >= 0)
            engine.setAutomationLaneEnabled(selectedAutoId, enableBtn.getToggleState());
        laneList.repaint();
        canvas->repaint();
    };
    addAndMakeVisible(enableBtn);

    clearBtn.setTooltip("Clear all points from the selected automation lane");
    clearBtn.onClick = [this]
    {
        if (selectedAutoId >= 0)
            engine.clearAutomationLanePoints(selectedAutoId);
        canvas->repaint();
    };
    addAndMakeVisible(clearBtn);

    clearAllBtn.setTooltip("Remove all automation lanes");
    clearAllBtn.onClick = [this]
    {
        engine.clearAllAutomationLanes();
        selectedAutoId = -1;
        refreshLaneList();
    };
    addAndMakeVisible(clearAllBtn);

    deleteBtn.setTooltip("Remove the selected automation lane");
    deleteBtn.onClick = [this]
    {
        if (selectedAutoId >= 0)
        {
            engine.removeAutomationLane(selectedAutoId);
            selectedAutoId = -1;
            refreshLaneList();
        }
    };
    addAndMakeVisible(deleteBtn);

    auto setupWaveBtn = [this](AutoSymbolButton& btn, AutoIcon icon, const juce::String& tip)
    {
        btn.setTooltip(tip);
        btn.onClick = [this, icon] { applyWaveformPreset(icon); };
        addAndMakeVisible(btn);
    };
    setupWaveBtn(waveSawBtn,    AutoIcon::WaveSawDown, "Apply linear ramp down (saw) waveform");
    setupWaveBtn(waveSineBtn,   AutoIcon::WaveSine,    "Apply sine waveform (1 cycle/bar)");
    setupWaveBtn(waveSqBtn,     AutoIcon::WaveSquare,  "Apply square waveform (1 cycle/bar)");
    setupWaveBtn(waveBounceBtn, AutoIcon::WaveBounce,  "Apply bouncing arch waveform (1 cycle/beat)");
    setupWaveBtn(waveExpUpBtn,  AutoIcon::WaveExpUp,   "Apply exponential rise curve");
    setupWaveBtn(waveExpDnBtn,  AutoIcon::WaveExpDown, "Apply exponential fall curve");

    styleAutoButton(closeBtn, false);
    closeBtn.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible(closeBtn);

    auto styleLfoLabel = [](juce::Label& l)
    {
        l.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        l.setColour(juce::Label::textColourId, dimText);
        l.setJustificationType(juce::Justification::centredRight);
    };
    auto styleLfoSlider = [](juce::Slider& s)
    {
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 18);
        s.setColour(juce::Slider::trackColourId, accent);
        s.setColour(juce::Slider::thumbColourId, textColour);
        s.setColour(juce::Slider::backgroundColourId, background);
        s.setColour(juce::Slider::textBoxTextColourId, textColour);
        s.setColour(juce::Slider::textBoxOutlineColourId, lineColour);
        s.setColour(juce::Slider::textBoxBackgroundColourId, panelRaised);
    };

    lfoEnableBtn.setTooltip("Toggle LFO modulation");
    lfoEnableBtn.onClick = [this] { pushLfoSettings(); };
    addAndMakeVisible(lfoEnableBtn);

    lfoSyncBtn.setTooltip("Sync LFO to host tempo (off = Hz)");
    lfoSyncBtn.setToggleState(true, juce::dontSendNotification);
    lfoSyncBtn.onClick = [this]
    {
        const bool synced = lfoSyncBtn.getToggleState();
        lfoRateSlider.setTextValueSuffix(synced ? " b" : " Hz");
        lfoRateSlider.setTooltip(synced ? "LFO rate (cycles/beat)" : "LFO rate (Hz)");
        pushLfoSettings();
    };
    addAndMakeVisible(lfoSyncBtn);

    lfoShapeBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
    lfoShapeBox.setColour(juce::ComboBox::textColourId, textColour);
    lfoShapeBox.setColour(juce::ComboBox::outlineColourId, lineColour);
    lfoShapeBox.setColour(juce::ComboBox::arrowColourId, accent);
    lfoShapeBox.addItem("Sine", 1);
    lfoShapeBox.addItem("Tri", 2);
    lfoShapeBox.addItem("Saw", 3);
    lfoShapeBox.addItem("Square", 4);
    lfoShapeBox.addItem("S&H", 5);
    lfoShapeBox.setSelectedId(1, juce::dontSendNotification);
    lfoShapeBox.setTooltip("LFO waveform");
    lfoShapeBox.onChange = [this] { pushLfoSettings(); };
    addAndMakeVisible(lfoShapeBox);

    styleLfoLabel(lfoRateLabel);
    addAndMakeVisible(lfoRateLabel);
    styleLfoSlider(lfoRateSlider);
    lfoRateSlider.setRange(0.0625, 8.0, 0.0625);
    lfoRateSlider.setValue(1.0, juce::dontSendNotification);
    lfoRateSlider.setNumDecimalPlacesToDisplay(2);
    lfoRateSlider.setTooltip("LFO rate (cycles/beat)");
    lfoRateSlider.onValueChange = [this] { pushLfoSettings(); };
    addAndMakeVisible(lfoRateSlider);

    styleLfoLabel(lfoDepthLabel);
    addAndMakeVisible(lfoDepthLabel);
    styleLfoSlider(lfoDepthSlider);
    lfoDepthSlider.setRange(0.0, 100.0, 1.0);
    lfoDepthSlider.setValue(25.0, juce::dontSendNotification);
    lfoDepthSlider.setTextValueSuffix("%");
    lfoDepthSlider.setTooltip("LFO depth");
    lfoDepthSlider.onValueChange = [this] { pushLfoSettings(); };
    addAndMakeVisible(lfoDepthSlider);

    styleLfoLabel(lfoPhaseLabel);
    addAndMakeVisible(lfoPhaseLabel);
    styleLfoSlider(lfoPhaseSlider);
    lfoPhaseSlider.setRange(0.0, 100.0, 1.0);
    lfoPhaseSlider.setValue(0.0, juce::dontSendNotification);
    lfoPhaseSlider.setTextValueSuffix("%");
    lfoPhaseSlider.setTooltip("LFO phase offset");
    lfoPhaseSlider.onValueChange = [this] { pushLfoSettings(); };
    addAndMakeVisible(lfoPhaseSlider);

    statusLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    statusLabel.setColour(juce::Label::textColourId, dimText);
    statusLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(statusLabel);

    laneList.setModel(&listModel);
    laneList.setRowHeight(24);
    laneList.setColour(juce::ListBox::backgroundColourId, panel);
    laneList.setColour(juce::ListBox::outlineColourId, lineColour);
    laneList.setOutlineThickness(1);
    addAndMakeVisible(laneList);

    canvas = std::make_unique<AutomationCurveCanvas>(engine);
    canvas->setStatusCallback([this](const juce::String& text)
    {
        statusLabel.setText(text, juce::dontSendNotification);
    });
    canvas->setZoomCallback([this](double beatUnderMouse, int oldCanvasX)
    {
        if (canvas == nullptr)
            return;
        const int viewRelX = oldCanvasX - viewport.getViewPositionX();
        const int newW = juce::jmax(viewport.getWidth(),
            static_cast<int>(engine.getEffectiveTimelineBeats() * canvas->getPixelsPerBeat()));
        canvas->setSize(newW, juce::jmax(100, viewport.getHeight() - viewport.getScrollBarThickness()));
        const int newCanvasX = static_cast<int>(std::lround(beatUnderMouse * canvas->getPixelsPerBeat()));
        viewport.setViewPosition(juce::jmax(0, newCanvasX - viewRelX), viewport.getViewPositionY());
        canvas->repaint();
    });
    canvas->setPanCallback([this](int dx)
    {
        viewport.setViewPosition(juce::jmax(0, viewport.getViewPositionX() - dx), viewport.getViewPositionY());
    });
    viewport.setViewedComponent(canvas.get(), false);
    viewport.setScrollBarsShown(false, true);
    addAndMakeVisible(viewport);

    refreshParameterList();
    refreshLaneList();
    startTimerHz(20);
}

AutomationPanel::~AutomationPanel()
{
    stopTimer();
    laneList.setModel(nullptr);
    viewport.setViewedComponent(nullptr, false);
}

void AutomationPanel::refreshTrackBox()
{
    const bool prev = updatingUi;
    updatingUi = true;
    const int numLanes = engine.getNumLanes();
    if (selectedTrackLaneIndex >= numLanes)
        selectedTrackLaneIndex = (numLanes > 0) ? 0 : -1;

    // Count automation lanes and active curves/LFOs per track (-1 = Master).
    std::map<int, int> autoTotal;
    std::map<int, int> autoActive;
    if (const auto snap = engine.getAutomationLanes(); snap != nullptr)
    {
        for (const auto& al : *snap)
        {
            const int li = al.target.laneIndex;
            ++autoTotal[li];
            if (!al.points.empty() || al.lfoEnabled)
                ++autoActive[li];
        }
    }

    auto formatBadge = [&](int laneIdx) -> juce::String
    {
        const int act = autoActive[laneIdx];
        const int tot = autoTotal[laneIdx];
        if (act > 0)
            return "  [AUTO:" + juce::String(act) + "]";
        if (tot > 0)
            return "  [" + juce::String(tot) + "]";
        return {};
    };

    trackBox.clear(juce::dontSendNotification);
    trackBox.addItem("Master" + formatBadge(-1), 1);
    for (int i = 0; i < numLanes; ++i)
    {
        const auto* l = engine.getLane(i);
        const juce::String name = (l != nullptr && l->name.isNotEmpty())
            ? l->name
            : ("Lane " + juce::String(i + 1));
        trackBox.addItem(juce::String(i + 1) + ": " + name + formatBadge(i), i + 2);
    }
    trackBox.setSelectedId(selectedTrackLaneIndex + 2, juce::dontSendNotification);
    updatingUi = prev;
}

void AutomationPanel::setSelectedTrackLane(int laneIndex)
{
    const int numLanes = engine.getNumLanes();
    const int clamped = (laneIndex < 0) ? -1 : juce::jlimit(0, juce::jmax(0, numLanes - 1), laneIndex);
    if (selectedTrackLaneIndex == clamped)
        return;
    selectedTrackLaneIndex = clamped;
    selectedAutoId = -1;
    refreshParameterList();
    refreshLaneList();
}

void AutomationPanel::refreshParameterList()
{
    refreshTrackBox();
    const int prevId = paramBox.getSelectedId();
    availableParams.clear();
    const auto allParams = engine.listAutomatableParameters();
    for (const auto& p : allParams)
    {
        if (p.laneIndex == selectedTrackLaneIndex)
            availableParams.push_back(p);
    }
    paramBox.clear(juce::dontSendNotification);
    for (size_t i = 0; i < availableParams.size(); ++i)
        paramBox.addItem(availableParams[i].label, static_cast<int>(i) + 1);
    if (prevId > 0 && prevId <= static_cast<int>(availableParams.size()))
        paramBox.setSelectedId(prevId, juce::dontSendNotification);
    else if (!availableParams.empty())
        paramBox.setSelectedId(1, juce::dontSendNotification);
}

void AutomationPanel::refreshLaneList()
{
    refreshTrackBox();
    laneIds.clear();
    const auto snap = engine.getAutomationLanes();
    int selectedRow = -1;
    if (snap != nullptr)
    {
        for (size_t i = 0; i < snap->size(); ++i)
        {
            const auto& al = (*snap)[i];
            if (al.target.laneIndex != selectedTrackLaneIndex)
                continue;
            const int row = static_cast<int>(laneIds.size());
            laneIds.push_back(al.id);
            if (al.id == selectedAutoId)
                selectedRow = row;
        }
    }
    if (selectedRow < 0)
    {
        if (!laneIds.empty())
        {
            selectedAutoId = laneIds.front();
            selectedRow = 0;
        }
        else
        {
            selectedAutoId = -1;
        }
    }
    laneList.updateContent();
    if (selectedRow >= 0)
        laneList.selectRow(selectedRow, false, true);
    else
        laneList.deselectAllRows();
    if (canvas != nullptr)
        canvas->setSelectedAutoId(selectedAutoId);
    syncToolbarButtons();
    laneList.repaint();
    if (canvas != nullptr)
        canvas->repaint();
}

void AutomationPanel::selectAutomationId(int id)
{
    selectedAutoId = id;
    canvas->setSelectedAutoId(id);
    syncToolbarButtons();
    canvas->repaint();
}

const AutomationLane* AutomationPanel::getSelectedLane() const
{
    const auto snap = engine.getAutomationLanes();
    if (snap == nullptr)
        return nullptr;
    for (const auto& al : *snap)
        if (al.id == selectedAutoId)
            return &al;
    return nullptr;
}

void AutomationPanel::syncRecordOnlyButton()
{
    const bool rec = engine.isAutoRecordOnly();
    if (rec != lastRecOnly || recOnlyBtn.getToggleState() != rec)
    {
        lastRecOnly = rec;
        const bool prev = updatingUi;
        updatingUi = true;
        recOnlyBtn.setToggleState(rec, juce::dontSendNotification);
        updatingUi = prev;
        statusLabel.setText(rec && engine.isPlaying() ? "RECORDING AUTOMATION ONLY" : (rec ? "REC AUTO ARMED" : ""),
                            juce::dontSendNotification);
        statusLabel.setColour(juce::Label::textColourId, rec ? juce::Colour(0xffe04f4f) : dimText);
    }
}

void AutomationPanel::syncToolbarButtons()
{
    const bool prev = updatingUi;
    updatingUi = true;
    const auto* lane = getSelectedLane();
    const bool hasLane = lane != nullptr;
    armBtn.setEnabled(hasLane);
    enableBtn.setEnabled(hasLane);
    clearBtn.setEnabled(hasLane);
    clearAllBtn.setEnabled(!laneIds.empty());
    deleteBtn.setEnabled(hasLane);
    const bool canWave = hasLane || !availableParams.empty();
    waveSawBtn.setEnabled(canWave);
    waveSineBtn.setEnabled(canWave);
    waveSqBtn.setEnabled(canWave);
    waveBounceBtn.setEnabled(canWave);
    waveExpUpBtn.setEnabled(canWave);
    waveExpDnBtn.setEnabled(canWave);
    armBtn.setToggleState(hasLane && lane->armed, juce::dontSendNotification);
    enableBtn.setToggleState(hasLane && lane->enabled, juce::dontSendNotification);
    enableBtn.setTooltip(hasLane && !lane->enabled ? "Enable playback of the selected automation lane (currently OFF)" : "Bypass playback of the selected automation lane (currently ON)");

    lfoEnableBtn.setEnabled(hasLane);
    lfoSyncBtn.setEnabled(hasLane);
    lfoShapeBox.setEnabled(hasLane);
    lfoRateSlider.setEnabled(hasLane);
    lfoDepthSlider.setEnabled(hasLane);
    lfoPhaseSlider.setEnabled(hasLane);
    if (hasLane)
    {
        lfoEnableBtn.setToggleState(lane->lfoEnabled, juce::dontSendNotification);
        lfoSyncBtn.setToggleState(lane->lfoHostSync, juce::dontSendNotification);
        lfoRateSlider.setTextValueSuffix(lane->lfoHostSync ? " b" : " Hz");
        lfoShapeBox.setSelectedId(juce::jlimit(1, 5, lane->lfoShape + 1), juce::dontSendNotification);
        lfoRateSlider.setValue(static_cast<double>(lane->lfoHostSync ? lane->lfoRateBeats : lane->lfoRateHz), juce::dontSendNotification);
        lfoDepthSlider.setValue(static_cast<double>(lane->lfoDepth * 100.0f), juce::dontSendNotification);
        lfoPhaseSlider.setValue(static_cast<double>(lane->lfoPhase * 100.0f), juce::dontSendNotification);
    }
    else
    {
        lfoEnableBtn.setToggleState(false, juce::dontSendNotification);
    }

    updatingUi = prev;
    syncRecordOnlyButton();
}

void AutomationPanel::pushLfoSettings()
{
    if (updatingUi || selectedAutoId < 0)
        return;
    const bool synced = lfoSyncBtn.getToggleState();
    const float rateVal = static_cast<float>(lfoRateSlider.getValue());
    engine.setAutomationLaneLfo(
        selectedAutoId,
        lfoEnableBtn.getToggleState(),
        juce::jlimit(0, 4, lfoShapeBox.getSelectedId() - 1),
        synced ? rateVal : 1.0f,
        static_cast<float>(lfoDepthSlider.getValue() * 0.01),
        static_cast<float>(lfoPhaseSlider.getValue() * 0.01),
        synced,
        synced ? 1.0f : rateVal);
    laneList.repaint();
    if (canvas != nullptr)
        canvas->repaint();
}

void AutomationPanel::timerCallback()
{
    syncRecordOnlyButton();
    if (isShowing())
        canvas->repaint();
}

void AutomationPanel::applyWaveformPreset(AutoIcon wave)
{
    if (selectedAutoId < 0)
    {
        const int pIdx = paramBox.getSelectedId() - 1;
        if (pIdx >= 0 && pIdx < static_cast<int>(availableParams.size()))
        {
            const int newId = engine.addAutomationLane(availableParams[static_cast<size_t>(pIdx)]);
            if (newId >= 0)
            {
                selectedAutoId = newId;
                refreshLaneList();
            }
        }
    }
    if (selectedAutoId < 0)
        return;

    const double arrEnd = engine.getArrangementEndBeat();
    const double spanBeats = (arrEnd >= 4.0) ? arrEnd : 16.0;
    const double barLen = juce::jmax(1.0, engine.getBeatsPerBar());

    std::vector<AutomationPoint> pts;
    const double twoPi = juce::MathConstants<double>::twoPi;
    const double pi = juce::MathConstants<double>::pi;

    switch (wave)
    {
        case AutoIcon::WaveSawDown:
        {
            pts.push_back({ 0.0, 1.0f });
            pts.push_back({ spanBeats, 0.0f });
            break;
        }
        case AutoIcon::WaveSine:
        {
            const int steps = static_cast<int>(std::ceil((spanBeats / barLen) * 16.0));
            const int count = juce::jlimit(16, 256, steps);
            for (int i = 0; i <= count; ++i)
            {
                const double beat = spanBeats * static_cast<double>(i) / static_cast<double>(count);
                const float v = 0.5f + 0.5f * static_cast<float>(std::sin((beat / barLen) * twoPi));
                pts.push_back({ beat, juce::jlimit(0.0f, 1.0f, v) });
            }
            break;
        }
        case AutoIcon::WaveSquare:
        {
            const double halfBar = barLen * 0.5;
            for (double b = 0.0; b < spanBeats - 1e-4; b += barLen)
            {
                const double mid = juce::jmin(spanBeats, b + halfBar);
                const double end = juce::jmin(spanBeats, b + barLen);
                pts.push_back({ b, 1.0f });
                if (mid < spanBeats)
                {
                    pts.push_back({ juce::jmax(b, mid - 0.01), 1.0f });
                    pts.push_back({ mid, 0.0f });
                }
                if (end < spanBeats)
                    pts.push_back({ juce::jmax(mid, end - 0.01), 0.0f });
                else
                    pts.push_back({ spanBeats, 0.0f });
            }
            break;
        }
        case AutoIcon::WaveBounce:
        {
            const int steps = static_cast<int>(std::ceil(spanBeats * 8.0));
            const int count = juce::jlimit(16, 256, steps);
            for (int i = 0; i <= count; ++i)
            {
                const double beat = spanBeats * static_cast<double>(i) / static_cast<double>(count);
                const float v = std::abs(static_cast<float>(std::sin(beat * pi)));
                pts.push_back({ beat, juce::jlimit(0.0f, 1.0f, v) });
            }
            break;
        }
        case AutoIcon::WaveExpUp:
        {
            const int count = 32;
            for (int i = 0; i <= count; ++i)
            {
                const double t = static_cast<double>(i) / static_cast<double>(count);
                pts.push_back({ spanBeats * t, static_cast<float>(std::pow(t, 2.5)) });
            }
            break;
        }
        case AutoIcon::WaveExpDown:
        {
            const int count = 32;
            for (int i = 0; i <= count; ++i)
            {
                const double t = static_cast<double>(i) / static_cast<double>(count);
                pts.push_back({ spanBeats * t, static_cast<float>(std::pow(1.0 - t, 2.5)) });
            }
            break;
        }
        default:
            return;
    }

    engine.pushUndoSnapshot();
    engine.setAutomationLanePoints(selectedAutoId, std::move(pts));
    engine.setAutomationLaneEnabled(selectedAutoId, true);
    syncToolbarButtons();
    if (canvas != nullptr)
        canvas->repaint();
}

void AutomationPanel::paint(juce::Graphics& g)
{
    g.fillAll(background);
    g.setColour(panel);
    g.fillRect(0, 0, getWidth(), 66);
    g.setColour(engine.isAutoRecordOnly() && engine.isPlaying() ? juce::Colour(0xffe04f4f) : lineColour);
    g.drawRect(getLocalBounds(), 1);
    g.setColour(lineColour);
    g.drawHorizontalLine(35, 0.0f, static_cast<float>(getWidth()));
    g.drawHorizontalLine(65, 0.0f, static_cast<float>(getWidth()));
}

void AutomationPanel::resized()
{
    auto top = getLocalBounds().removeFromTop(36).reduced(8, 6);
    trackBox.setBounds(top.removeFromLeft(132));
    top.removeFromLeft(4);
    paramBox.setBounds(top.removeFromLeft(196));
    top.removeFromLeft(4);
    const int symW = 28;
    refreshBtn.setBounds(top.removeFromLeft(symW));
    top.removeFromLeft(4);
    addBtn.setBounds(top.removeFromLeft(symW));
    top.removeFromLeft(10);
    armBtn.setBounds(top.removeFromLeft(symW));
    top.removeFromLeft(4);
    recOnlyBtn.setBounds(top.removeFromLeft(30));
    top.removeFromLeft(6);
    enableBtn.setBounds(top.removeFromLeft(symW));
    top.removeFromLeft(4);
    clearBtn.setBounds(top.removeFromLeft(symW));
    top.removeFromLeft(4);
    clearAllBtn.setBounds(top.removeFromLeft(symW));
    top.removeFromLeft(4);
    deleteBtn.setBounds(top.removeFromLeft(symW));
    top.removeFromLeft(12);
    waveSawBtn.setBounds(top.removeFromLeft(symW));
    top.removeFromLeft(4);
    waveSineBtn.setBounds(top.removeFromLeft(symW));
    top.removeFromLeft(4);
    waveSqBtn.setBounds(top.removeFromLeft(symW));
    top.removeFromLeft(4);
    waveBounceBtn.setBounds(top.removeFromLeft(symW));
    top.removeFromLeft(4);
    waveExpUpBtn.setBounds(top.removeFromLeft(symW));
    top.removeFromLeft(4);
    waveExpDnBtn.setBounds(top.removeFromLeft(symW));

    closeBtn.setBounds(top.removeFromRight(28));
    top.removeFromRight(8);
    statusLabel.setBounds(top);

    auto lfoBar = getLocalBounds().withTrimmedTop(36).removeFromTop(30).reduced(8, 4);
    lfoEnableBtn.setBounds(lfoBar.removeFromLeft(30));
    lfoBar.removeFromLeft(4);
    lfoSyncBtn.setBounds(lfoBar.removeFromLeft(30));
    lfoBar.removeFromLeft(6);
    lfoShapeBox.setBounds(lfoBar.removeFromLeft(78));
    lfoBar.removeFromLeft(10);
    lfoRateLabel.setBounds(lfoBar.removeFromLeft(34));
    lfoBar.removeFromLeft(4);
    lfoRateSlider.setBounds(lfoBar.removeFromLeft(140));
    lfoBar.removeFromLeft(10);
    lfoDepthLabel.setBounds(lfoBar.removeFromLeft(40));
    lfoBar.removeFromLeft(4);
    lfoDepthSlider.setBounds(lfoBar.removeFromLeft(130));
    lfoBar.removeFromLeft(10);
    lfoPhaseLabel.setBounds(lfoBar.removeFromLeft(40));
    lfoBar.removeFromLeft(4);
    lfoPhaseSlider.setBounds(lfoBar.removeFromLeft(130));

    auto body = getLocalBounds().withTrimmedTop(66);
    const int listW = juce::jlimit(150, 220, body.getWidth() / 5);
    laneList.setBounds(body.removeFromLeft(listW));
    viewport.setBounds(body);
    if (canvas != nullptr)
        canvas->setSize(juce::jmax(body.getWidth(), static_cast<int>(engine.getEffectiveTimelineBeats() * canvas->getPixelsPerBeat())),
                        juce::jmax(100, body.getHeight() - viewport.getScrollBarThickness()));
}
} // namespace studio
