#pragma once

#include <JuceHeader.h>

#include <cmath>
#include <functional>
#include <vector>

#include "../Shared.h"
#include "StudioEngine.h"

namespace studio
{
class AutomationCurveCanvas;

enum class AutoIcon
{
    Refresh,
    Add,
    ArmRec,
    RecAutoOnly,
    Power,
    ClearPoints,
    ClearAll,
    Trash,
    Lfo,
    Sync,
    WaveSawDown,
    WaveSine,
    WaveSquare,
    WaveBounce,
    WaveExpUp,
    WaveExpDown
};

class AutoSymbolButton final : public juce::Button
{
public:
    AutoSymbolButton(const juce::String& name, AutoIcon iconToUse, bool toggle = false, bool recStyle = false)
        : juce::Button(name), icon(iconToUse), isRec(recStyle)
    {
        setClickingTogglesState(toggle);
        setRepaintsOnMouseActivity(true);
    }

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        const bool enabled = isEnabled();
        const bool on = getToggleState();
        const juce::Colour activeCol = isRec ? juce::Colour(0xffe04f4f) : accent;

        juce::Colour bg = panelRaised;
        if (on)
            bg = activeCol.withAlpha(shouldDrawButtonAsDown ? 0.9f : (shouldDrawButtonAsHighlighted ? 1.0f : 0.85f));
        else if (shouldDrawButtonAsDown)
            bg = panelRaised.brighter(0.22f);
        else if (shouldDrawButtonAsHighlighted && enabled)
            bg = panelRaised.brighter(0.12f);

        g.setColour(enabled ? bg : bg.withAlpha(0.45f));
        g.fillRoundedRectangle(bounds, 4.0f);

        g.setColour(on ? activeCol.brighter(0.2f) : lineColour);
        g.drawRoundedRectangle(bounds, 4.0f, 1.0f);

        const juce::Colour fg = !enabled ? dimText.withAlpha(0.45f)
                              : (on ? juce::Colour(0xff111111)
                                    : (shouldDrawButtonAsHighlighted ? textColour : textColour.withAlpha(0.88f)));
        g.setColour(fg);

        const auto area = bounds.reduced(6.0f, 5.0f);
        const float cx = area.getCentreX();
        const float cy = area.getCentreY();
        const float r = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f;
        const float stroke = 1.6f;

        switch (icon)
        {
            case AutoIcon::Refresh:
            {
                juce::Path arc;
                arc.addCentredArc(cx, cy, r * 0.88f, r * 0.88f, 0.0f, 0.55f, juce::MathConstants<float>::twoPi - 0.35f, true);
                g.strokePath(arc, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                const float ax = cx + std::sin(0.55f) * r * 0.88f;
                const float ay = cy - std::cos(0.55f) * r * 0.88f;
                juce::Path head;
                head.addTriangle(ax - 3.6f, ay - 0.6f, ax + 1.8f, ay - 3.0f, ax + 1.2f, ay + 2.8f);
                g.fillPath(head);
                break;
            }
            case AutoIcon::Add:
            {
                const float d = r * 0.82f;
                g.drawLine(cx - d, cy, cx + d, cy, stroke + 0.2f);
                g.drawLine(cx, cy - d, cx, cy + d, stroke + 0.2f);
                break;
            }
            case AutoIcon::ArmRec:
            {
                g.drawEllipse(cx - r * 0.92f, cy - r * 0.92f, r * 1.84f, r * 1.84f, 1.3f);
                if (!on && enabled)
                    g.setColour(juce::Colour(0xffe04f4f));
                g.fillEllipse(cx - r * 0.48f, cy - r * 0.48f, r * 0.96f, r * 0.96f);
                break;
            }
            case AutoIcon::RecAutoOnly:
            {
                juce::Path curve;
                curve.startNewSubPath(area.getX(), area.getBottom() - 1.5f);
                curve.lineTo(area.getX() + area.getWidth() * 0.34f, cy + 1.0f);
                curve.lineTo(area.getX() + area.getWidth() * 0.65f, area.getBottom() - 2.0f);
                curve.lineTo(area.getRight() - 4.0f, area.getY() + 2.5f);
                g.strokePath(curve, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                if (!on && enabled)
                    g.setColour(juce::Colour(0xffe04f4f));
                g.fillEllipse(area.getRight() - 5.5f, area.getY() + 0.2f, 5.2f, 5.2f);
                break;
            }
            case AutoIcon::Power:
            {
                juce::Path arc;
                arc.addCentredArc(cx, cy + 0.6f, r * 0.82f, r * 0.82f, 0.0f, 0.62f, juce::MathConstants<float>::twoPi - 0.62f, true);
                g.strokePath(arc, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.drawLine(cx, cy - r * 0.95f, cx, cy + 0.2f, stroke);
                break;
            }
            case AutoIcon::ClearPoints:
            {
                const float y0 = cy + r * 0.35f;
                g.drawLine(area.getX(), y0, area.getRight() - 3.5f, y0 - r * 0.7f, 1.3f);
                const float xd = 3.0f;
                const float xcx = area.getRight() - 2.5f;
                const float xcy = cy + r * 0.35f;
                g.drawLine(xcx - xd, xcy - xd, xcx + xd, xcy + xd, stroke);
                g.drawLine(xcx + xd, xcy - xd, xcx - xd, xcy + xd, stroke);
                break;
            }
            case AutoIcon::ClearAll:
            {
                const float lx = area.getX();
                const float rx = area.getRight() - 4.5f;
                g.drawLine(lx, cy - r * 0.65f, rx, cy - r * 0.65f, 1.4f);
                g.drawLine(lx, cy, rx - 1.5f, cy, 1.4f);
                g.drawLine(lx, cy + r * 0.65f, rx - 3.0f, cy + r * 0.65f, 1.4f);
                const float xd = 2.8f;
                const float xcx = area.getRight() - 2.2f;
                const float xcy = cy + r * 0.25f;
                g.drawLine(xcx - xd, xcy - xd, xcx + xd, xcy + xd, stroke);
                g.drawLine(xcx + xd, xcy - xd, xcx - xd, xcy + xd, stroke);
                break;
            }
            case AutoIcon::Trash:
            {
                const float bw = r * 1.36f;
                const float top = area.getY() + 2.5f;
                const float bot = area.getBottom() - 0.5f;
                g.drawLine(cx - bw * 0.65f, top, cx + bw * 0.65f, top, 1.4f);
                g.drawLine(cx - bw * 0.24f, top - 2.0f, cx + bw * 0.24f, top - 2.0f, 1.3f);
                juce::Path bin;
                bin.startNewSubPath(cx - bw * 0.48f, top + 0.5f);
                bin.lineTo(cx - bw * 0.38f, bot);
                bin.lineTo(cx + bw * 0.38f, bot);
                bin.lineTo(cx + bw * 0.48f, top + 0.5f);
                g.strokePath(bin, juce::PathStrokeType(1.35f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                g.drawLine(cx, top + 3.0f, cx, bot - 2.2f, 1.1f);
                break;
            }
            case AutoIcon::Lfo:
            {
                juce::Path wave;
                const int steps = 16;
                for (int i = 0; i <= steps; ++i)
                {
                    const float t = static_cast<float>(i) / static_cast<float>(steps);
                    const float x = area.getX() + t * area.getWidth();
                    const float y = cy - std::sin(t * juce::MathConstants<float>::twoPi * 1.5f) * (r * 0.72f);
                    if (i == 0)
                        wave.startNewSubPath(x, y);
                    else
                        wave.lineTo(x, y);
                }
                g.strokePath(wave, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                break;
            }
            case AutoIcon::Sync:
            {
                const float nx1 = cx - r * 0.55f;
                const float nx2 = cx + r * 0.45f;
                const float headY = cy + r * 0.48f;
                const float stemTop = cy - r * 0.72f;
                g.fillEllipse(nx1 - 2.2f, headY - 1.8f, 4.4f, 3.4f);
                g.fillEllipse(nx2 - 2.2f, headY - 1.8f, 4.4f, 3.4f);
                g.drawLine(nx1 + 1.8f, headY - 0.5f, nx1 + 1.8f, stemTop, 1.4f);
                g.drawLine(nx2 + 1.8f, headY - 0.5f, nx2 + 1.8f, stemTop - 1.0f, 1.4f);
                g.drawLine(nx1 + 1.8f, stemTop, nx2 + 1.8f, stemTop - 1.0f, 2.0f);
                break;
            }
            case AutoIcon::WaveSawDown:
            {
                const float x0 = area.getX() + 1.0f;
                const float x1 = area.getRight() - 1.0f;
                const float yTop = area.getY() + 2.5f;
                const float yBot = area.getBottom() - 2.5f;
                juce::Path p;
                p.startNewSubPath(x0, yBot);
                p.lineTo(x0, yTop);
                p.lineTo(x1, yBot);
                g.strokePath(p, juce::PathStrokeType(stroke, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                break;
            }
            case AutoIcon::WaveSine:
            {
                juce::Path p;
                const int steps = 18;
                for (int i = 0; i <= steps; ++i)
                {
                    const float t = static_cast<float>(i) / static_cast<float>(steps);
                    const float x = area.getX() + 1.0f + t * (area.getWidth() - 2.0f);
                    const float y = cy - std::sin(t * juce::MathConstants<float>::twoPi) * (r * 0.72f);
                    if (i == 0) p.startNewSubPath(x, y);
                    else p.lineTo(x, y);
                }
                g.strokePath(p, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                break;
            }
            case AutoIcon::WaveSquare:
            {
                const float x0 = area.getX() + 1.0f;
                const float w = area.getWidth() - 2.0f;
                const float yTop = area.getY() + 2.5f;
                const float yBot = area.getBottom() - 2.5f;
                juce::Path p;
                p.startNewSubPath(x0, yBot);
                p.lineTo(x0, yTop);
                p.lineTo(x0 + w * 0.35f, yTop);
                p.lineTo(x0 + w * 0.35f, yBot);
                p.lineTo(x0 + w * 0.70f, yBot);
                p.lineTo(x0 + w * 0.70f, yTop);
                p.lineTo(x0 + w, yTop);
                g.strokePath(p, juce::PathStrokeType(stroke, juce::PathStrokeType::mitered, juce::PathStrokeType::square));
                break;
            }
            case AutoIcon::WaveBounce:
            {
                juce::Path p;
                const int steps = 24;
                const float yTop = area.getY() + 3.0f;
                const float yBot = area.getBottom() - 2.5f;
                for (int i = 0; i <= steps; ++i)
                {
                    const float t = static_cast<float>(i) / static_cast<float>(steps);
                    const float x = area.getX() + 1.0f + t * (area.getWidth() - 2.0f);
                    const float v = std::abs(std::sin(t * juce::MathConstants<float>::pi * 3.0f));
                    const float y = yBot - v * (yBot - yTop);
                    if (i == 0) p.startNewSubPath(x, y);
                    else p.lineTo(x, y);
                }
                g.strokePath(p, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                break;
            }
            case AutoIcon::WaveExpUp:
            {
                juce::Path p;
                const int steps = 16;
                const float yTop = area.getY() + 2.5f;
                const float yBot = area.getBottom() - 2.5f;
                for (int i = 0; i <= steps; ++i)
                {
                    const float t = static_cast<float>(i) / static_cast<float>(steps);
                    const float x = area.getX() + 1.0f + t * (area.getWidth() - 2.0f);
                    const float v = std::pow(t, 2.5f);
                    const float y = yBot - v * (yBot - yTop);
                    if (i == 0) p.startNewSubPath(x, y);
                    else p.lineTo(x, y);
                }
                g.strokePath(p, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                break;
            }
            case AutoIcon::WaveExpDown:
            {
                juce::Path p;
                const int steps = 16;
                const float yTop = area.getY() + 2.5f;
                const float yBot = area.getBottom() - 2.5f;
                for (int i = 0; i <= steps; ++i)
                {
                    const float t = static_cast<float>(i) / static_cast<float>(steps);
                    const float x = area.getX() + 1.0f + t * (area.getWidth() - 2.0f);
                    const float v = std::pow(1.0f - t, 2.5f);
                    const float y = yBot - v * (yBot - yTop);
                    if (i == 0) p.startNewSubPath(x, y);
                    else p.lineTo(x, y);
                }
                g.strokePath(p, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                break;
            }
        }
    }

private:
    AutoIcon icon;
    bool isRec = false;
};

class AutomationPanel final : public juce::Component, private juce::Timer
{
public:
    explicit AutomationPanel(StudioEngine& engineToUse);
    ~AutomationPanel() override;

    void refreshParameterList();
    void refreshLaneList();
    void syncRecordOnlyButton();
    void setSelectedTrackLane(int laneIndex);

    void paint(juce::Graphics& g) override;
    void resized() override;

    std::function<void()> onClose;

private:
    class LaneListBoxModel final : public juce::ListBoxModel
    {
    public:
        explicit LaneListBoxModel(AutomationPanel& o) : owner(o) {}
        int getNumRows() override;
        void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override;
        void selectedRowsChanged(int lastRowSelected) override;
    private:
        AutomationPanel& owner;
    };

    void timerCallback() override;
    void selectAutomationId(int id);
    const AutomationLane* getSelectedLane() const;
    void syncToolbarButtons();
    void pushLfoSettings();
    void applyWaveformPreset(AutoIcon wave);
    void refreshTrackBox();

    StudioEngine& engine;
    std::vector<AutomationParamDesc> availableParams;
    std::vector<int> laneIds;
    int selectedTrackLaneIndex = 0; // -1 = Master, 0..N-1 = Arranger lane index
    int selectedAutoId = -1;

    juce::ComboBox trackBox;
    juce::ComboBox paramBox;
    AutoSymbolButton refreshBtn { "REFRESH", AutoIcon::Refresh };
    AutoSymbolButton addBtn { "+ ADD", AutoIcon::Add };
    AutoSymbolButton armBtn { "ARM REC", AutoIcon::ArmRec, true, true };
    AutoSymbolButton recOnlyBtn { "REC AUTO ONLY", AutoIcon::RecAutoOnly, true, true };
    AutoSymbolButton enableBtn { "ON", AutoIcon::Power, true };
    AutoSymbolButton clearBtn { "CLEAR", AutoIcon::ClearPoints };
    AutoSymbolButton clearAllBtn { "CLEAR ALL", AutoIcon::ClearAll };
    AutoSymbolButton deleteBtn { "DEL", AutoIcon::Trash };
    AutoSymbolButton waveSawBtn    { "SAW",    AutoIcon::WaveSawDown };
    AutoSymbolButton waveSineBtn   { "SINE",   AutoIcon::WaveSine };
    AutoSymbolButton waveSqBtn     { "SQUARE", AutoIcon::WaveSquare };
    AutoSymbolButton waveBounceBtn { "BOUNCE", AutoIcon::WaveBounce };
    AutoSymbolButton waveExpUpBtn  { "EXP UP", AutoIcon::WaveExpUp };
    AutoSymbolButton waveExpDnBtn  { "EXP DN", AutoIcon::WaveExpDown };
    juce::TextButton closeBtn { "X" };

    AutoSymbolButton lfoEnableBtn { "LFO", AutoIcon::Lfo, true };
    AutoSymbolButton lfoSyncBtn { "SYNC", AutoIcon::Sync, true };
    juce::ComboBox lfoShapeBox;
    juce::Label lfoRateLabel { {}, "RATE" };
    juce::Slider lfoRateSlider;
    juce::Label lfoDepthLabel { {}, "DEPTH" };
    juce::Slider lfoDepthSlider;
    juce::Label lfoPhaseLabel { {}, "PHASE" };
    juce::Slider lfoPhaseSlider;

    LaneListBoxModel listModel;
    juce::ListBox laneList;

    juce::Viewport viewport;
    std::unique_ptr<AutomationCurveCanvas> canvas;

    juce::Label statusLabel;
    bool updatingUi = false;
    bool lastRecOnly = false;
};
} // namespace studio
