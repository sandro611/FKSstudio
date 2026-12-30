#include "NeverSamplerEditor.h"
#include "../Shared.h"

#include <array>
#include <cmath>
#include <cstring>
#include <memory>

namespace studio::neversampler
{
namespace
{
inline bool isSupportedAudioFile(const juce::File& f)
{
    const auto ext = f.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aif" || ext == ".aiff"
        || ext == ".flac" || ext == ".mp3" || ext == ".ogg";
}

inline juce::File extractBrowserSampleFile(const juce::DragAndDropTarget::SourceDetails& details)
{
    const juce::String desc = details.description.toString();
    constexpr const char* prefix = "fks-sample:";
    if (desc.startsWith(prefix))
    {
        const juce::File f(desc.substring(static_cast<int>(std::strlen(prefix))));
        if (f.existsAsFile() && isSupportedAudioFile(f))
            return f;
    }
    return {};
}

class SamplerLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                          juce::Slider&) override
    {
        const float radius = static_cast<float>(juce::jmin(width, height)) * 0.5f - 3.5f;
        const float cx = static_cast<float>(x) + static_cast<float>(width) * 0.5f;
        const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

        juce::Path track;
        track.addCentredArc(cx, cy, radius, radius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(lineColour.brighter(0.20f));
        g.strokePath(track, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path active;
        active.addCentredArc(cx, cy, radius, radius, 0.0f, rotaryStartAngle, angle, true);
        g.setColour(accent);
        g.strokePath(active, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float innerR = radius * 0.68f;
        g.setColour(panelRaised);
        g.fillEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f);
        g.setColour(lineColour);
        g.drawEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f, 1.0f);

        juce::Path ptr;
        ptr.addRectangle(-1.1f, -innerR + 2.0f, 2.2f, innerR * 0.54f);
        ptr.applyTransform(juce::AffineTransform::rotation(angle).translated(cx, cy));
        g.setColour(textColour);
        g.fillPath(ptr);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool,
                      int, int, int, int, juce::ComboBox&) override
    {
        const auto box = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(width - 1), static_cast<float>(height - 1));
        g.setColour(panelRaised);
        g.fillRoundedRectangle(box, 3.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(box, 3.0f, 1.0f);

        const float ax = static_cast<float>(width - 12);
        const float ay = static_cast<float>(height) * 0.5f;
        juce::Path arrow;
        arrow.addTriangle(ax - 3.5f, ay - 2.0f, ax + 3.5f, ay - 2.0f, ax, ay + 2.5f);
        g.setColour(dimText);
        g.fillPath(arrow);
    }
};

class KnobCell final : public juce::Component
{
public:
    explicit KnobCell(const juce::String& titleIn)
    {
        title.setText(titleIn, juce::dontSendNotification);
        title.setFont(juce::Font(juce::FontOptions(8.8f, juce::Font::bold)));
        title.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(title);

        slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 54, 14);
        addAndMakeVisible(slider);
    }

    void refreshTheme()
    {
        title.setColour(juce::Label::textColourId, dimText);
        slider.setColour(juce::Slider::textBoxTextColourId, textColour);
        slider.setColour(juce::Slider::textBoxBackgroundColourId, background);
        slider.setColour(juce::Slider::textBoxOutlineColourId, lineColour);
        repaint();
    }

    void resized() override
    {
        auto b = getLocalBounds();
        title.setBounds(b.removeFromTop(12));
        slider.setBounds(b);
    }

    juce::Slider slider;

private:
    juce::Label title;
};

class MasterMeter final : public juce::Component
{
public:
    void setLevels(float l, float r) noexcept
    {
        const float nl = juce::jlimit(0.0f, 1.0f, l);
        const float nr = juce::jlimit(0.0f, 1.0f, r);
        if (std::abs(nl - peakL) > 0.005f || std::abs(nr - peakR) > 0.005f)
        {
            peakL = nl;
            peakR = nr;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(background);
        g.fillRoundedRectangle(b, 2.0f);

        const int segs = 12;
        const float gap = 1.5f;
        const float segW = (b.getWidth() - gap * static_cast<float>(segs - 1)) / static_cast<float>(segs);
        const float rowH = (b.getHeight() - 2.0f) * 0.5f;

        for (int i = 0; i < segs; ++i)
        {
            const float thresh = static_cast<float>(i + 1) / static_cast<float>(segs);
            const float sx = b.getX() + static_cast<float>(i) * (segW + gap);
            const juce::Colour litCol = i >= 10 ? juce::Colour(0xffe04f4f)
                                      : i >= 8  ? juce::Colour(0xffe8b339)
                                                : accent;

            g.setColour(peakL >= thresh - 0.02f ? litCol : lineColour.withAlpha(0.35f));
            g.fillRoundedRectangle(sx, b.getY(), segW, rowH, 1.0f);

            g.setColour(peakR >= thresh - 0.02f ? litCol : lineColour.withAlpha(0.35f));
            g.fillRoundedRectangle(sx, b.getY() + rowH + 2.0f, segW, rowH, 1.0f);
        }
    }

private:
    float peakL = 0.0f;
    float peakR = 0.0f;
};

class MpcPad final : public juce::Component,
                     public juce::FileDragAndDropTarget,
                     public juce::DragAndDropTarget
{
public:
    MpcPad(int padIndexIn, NeverSamplerProcessor& procIn)
        : padIndex(padIndexIn), proc(procIn)
    {
    }

    std::function<void(int)> onSelect;
    std::function<void(int, const juce::File&)> onSampleDropped;

    void setSelected(bool sel) noexcept
    {
        if (selected != sel)
        {
            selected = sel;
            repaint();
        }
    }

    void updateMeter(float pk) noexcept
    {
        const float np = juce::jlimit(0.0f, 1.0f, pk);
        if (std::abs(np - meter) > 0.008f)
        {
            meter = np;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced(1.5f);
        const PadParams p = proc.getPadParams(padIndex);
        const juce::String sampleName = proc.getPadSampleName(padIndex);
        const bool hasSample = sampleName.isNotEmpty();

        const juce::Colour baseFill = isPressed ? accent.withAlpha(0.32f)
                                    : dropHover ? accent.withAlpha(0.22f)
                                    : hasSample ? panelRaised
                                                : panel;
        g.setColour(baseFill);
        g.fillRoundedRectangle(b, 5.0f);

        if (meter > 0.01f)
        {
            g.setColour(accent.withAlpha(meter * 0.28f));
            g.fillRoundedRectangle(b, 5.0f);
        }

        const juce::Colour borderCol = dropHover ? accent
                                     : selected  ? accent
                                     : isPressed ? accent.brighter(0.2f)
                                                 : lineColour;
        const float borderW = (selected || dropHover) ? 2.0f : 1.0f;
        g.setColour(borderCol);
        g.drawRoundedRectangle(b, 5.0f, borderW);

        // Top row: pad number + MIDI note
        auto inner = b.reduced(6.0f, 5.0f);
        auto top = inner.removeFromTop(14.0f);
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(selected ? accent : textColour.withAlpha(0.85f));
        g.drawText(juce::String::formatted("P%02d", padIndex + 1),
                   top.removeFromLeft(28.0f), juce::Justification::centredLeft, false);

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::plain)));
        g.setColour(dimText);
        g.drawText(NeverSamplerProcessor::getPadNoteName(padIndex),
                   top, juce::Justification::centredRight, false);

        // Bottom meter bar
        auto meterBar = inner.removeFromBottom(4.0f);
        g.setColour(background);
        g.fillRoundedRectangle(meterBar, 2.0f);
        if (meter > 0.005f)
        {
            auto fill = meterBar.withWidth(meterBar.getWidth() * meter);
            g.setColour(accent);
            g.fillRoundedRectangle(fill, 2.0f);
        }

        // Status badges row
        auto badgeRow = inner.removeFromBottom(14.0f);
        juce::String badges;
        if (p.muted) badges += "M ";
        if (p.soloed) badges += "S ";
        if (p.chokeGroup > 0) badges += "C" + juce::String(p.chokeGroup) + " ";
        if (p.reverse) badges += "REV ";
        if (!p.oneShot) badges += "GATE";
        if (badges.isNotEmpty())
        {
            g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
            g.setColour(p.muted ? commandColour : p.soloed ? warnColour : dimText);
            g.drawText(badges.trimEnd(), badgeRow, juce::Justification::centredLeft, false);
        }

        // Center sample name
        g.setFont(juce::Font(juce::FontOptions(hasSample ? 10.2f : 9.0f, hasSample ? juce::Font::bold : juce::Font::plain)));
        g.setColour(hasSample ? textColour : dimText.withAlpha(0.55f));
        g.drawText(hasSample ? sampleName : (dropHover ? "DROP HERE" : "EMPTY"),
                   inner, juce::Justification::centred, true);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (onSelect)
            onSelect(padIndex);

        if (e.mods.isLeftButtonDown())
        {
            isPressed = true;
            const float h = static_cast<float>(juce::jmax(1, getHeight()));
            const float yNorm = 1.0f - juce::jlimit(0.0f, 1.0f, static_cast<float>(e.y) / h);
            const float vel = juce::jlimit(0.25f, 1.0f, 0.25f + yNorm * 0.75f);
            proc.triggerPadFromUi(padIndex, vel);
            repaint();
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (isPressed)
        {
            isPressed = false;
            proc.releasePadFromUi(padIndex);
            repaint();
        }
    }

    // External OS file drag-and-drop
    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        for (const auto& path : files)
        {
            if (isSupportedAudioFile(juce::File(path)))
                return true;
        }
        return false;
    }

    void fileDragEnter(const juce::StringArray&, int, int) override
    {
        dropHover = true;
        repaint();
    }

    void fileDragExit(const juce::StringArray&) override
    {
        dropHover = false;
        repaint();
    }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        dropHover = false;
        for (const auto& path : files)
        {
            const juce::File f(path);
            if (f.existsAsFile() && isSupportedAudioFile(f))
            {
                if (onSampleDropped)
                    onSampleDropped(padIndex, f);
                break;
            }
        }
        repaint();
    }

    // Internal FKS Sample Browser drag-and-drop
    bool isInterestedInDragSource(const SourceDetails& details) override
    {
        return extractBrowserSampleFile(details).existsAsFile();
    }

    void itemDragEnter(const SourceDetails&) override
    {
        dropHover = true;
        repaint();
    }

    void itemDragExit(const SourceDetails&) override
    {
        dropHover = false;
        repaint();
    }

    void itemDropped(const SourceDetails& details) override
    {
        dropHover = false;
        const juce::File f = extractBrowserSampleFile(details);
        if (f.existsAsFile() && onSampleDropped)
            onSampleDropped(padIndex, f);
        repaint();
    }

private:
    int padIndex = 0;
    NeverSamplerProcessor& proc;
    bool selected = false;
    bool isPressed = false;
    bool dropHover = false;
    float meter = 0.0f;
};

class WaveformPreview final : public juce::Component,
                              public juce::FileDragAndDropTarget,
                              public juce::DragAndDropTarget
{
public:
    explicit WaveformPreview(NeverSamplerProcessor& procIn) : proc(procIn) {}

    std::function<void(const juce::File&)> onSampleDropped;

    void setPadIndex(int idx)
    {
        padIndex = juce::jlimit(0, NeverSamplerProcessor::numPads - 1, idx);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(background);
        g.fillRoundedRectangle(b, 4.0f);
        g.setColour(dropHover ? accent : lineColour);
        g.drawRoundedRectangle(b, 4.0f, dropHover ? 1.8f : 1.0f);

        const auto sample = proc.getPadSample(padIndex);
        if (sample == nullptr || sample->buffer.getNumSamples() <= 1)
        {
            g.setColour(dimText.withAlpha(0.75f));
            g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::plain)));
            g.drawText(dropHover ? "Drop audio sample to load" : "Drop sample from Browser or PC",
                       b, juce::Justification::centred, false);
            return;
        }

        const auto& buf = sample->buffer;
        const int totalFrames = buf.getNumSamples();
        const int w = juce::jmax(1, static_cast<int>(b.getWidth()) - 6);
        const float midY = b.getCentreY();
        const float halfH = b.getHeight() * 0.42f;
        const float startX = b.getX() + 3.0f;
        const float* ch0 = buf.getReadPointer(0);
        const float* ch1 = buf.getNumChannels() > 1 ? buf.getReadPointer(1) : ch0;

        const PadParams p = proc.getPadParams(padIndex);

        // Draw dimmed regions outside trim start/end
        const float trimSX = startX + static_cast<float>(w) * p.trimStart;
        const float trimEX = startX + static_cast<float>(w) * p.trimEnd;

        g.setColour(accent.withAlpha(0.85f));
        for (int x = 0; x < w; ++x)
        {
            const int i0 = static_cast<int>((static_cast<double>(x) / static_cast<double>(w)) * static_cast<double>(totalFrames));
            const int i1 = juce::jmin(totalFrames, i0 + juce::jmax(1, totalFrames / w));
            float hi = 0.0f;
            for (int i = i0; i < i1; ++i)
            {
                const float v = 0.5f * (std::abs(ch0[i]) + std::abs(ch1[i]));
                if (v > hi) hi = v;
            }
            const float px = startX + static_cast<float>(x);
            const bool inside = (px >= trimSX && px <= trimEX);
            g.setColour(inside ? accent.withAlpha(0.85f) : dimText.withAlpha(0.28f));
            const float amp = juce::jlimit(0.5f, halfH, hi * halfH);
            g.drawVerticalLine(static_cast<int>(px), midY - amp, midY + amp);
        }

        // Trim start / end markers
        g.setColour(warnColour);
        g.drawVerticalLine(static_cast<int>(trimSX), b.getY() + 1.0f, b.getBottom() - 1.0f);
        g.drawVerticalLine(static_cast<int>(trimEX), b.getY() + 1.0f, b.getBottom() - 1.0f);

        // Center zero line
        g.setColour(lineColour.withAlpha(0.6f));
        g.drawHorizontalLine(static_cast<int>(midY), b.getX() + 1.0f, b.getRight() - 1.0f);
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        for (const auto& path : files)
        {
            if (isSupportedAudioFile(juce::File(path)))
                return true;
        }
        return false;
    }

    void fileDragEnter(const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dropHover = false; repaint(); }
    void filesDropped(const juce::StringArray& files, int, int) override
    {
        dropHover = false;
        for (const auto& path : files)
        {
            const juce::File f(path);
            if (f.existsAsFile() && isSupportedAudioFile(f))
            {
                if (onSampleDropped)
                    onSampleDropped(f);
                break;
            }
        }
        repaint();
    }

    bool isInterestedInDragSource(const SourceDetails& details) override
    {
        return extractBrowserSampleFile(details).existsAsFile();
    }

    void itemDragEnter(const SourceDetails&) override { dropHover = true; repaint(); }
    void itemDragExit(const SourceDetails&) override { dropHover = false; repaint(); }
    void itemDropped(const SourceDetails& details) override
    {
        dropHover = false;
        const juce::File f = extractBrowserSampleFile(details);
        if (f.existsAsFile() && onSampleDropped)
            onSampleDropped(f);
        repaint();
    }

private:
    NeverSamplerProcessor& proc;
    int padIndex = 0;
    bool dropHover = false;
};

class AdsrCurvePreview final : public juce::Component
{
public:
    void setParams(float aSec, float dSec, float sLvl, float rSec) noexcept
    {
        attack = juce::jlimit(0.001f, 2.0f, aSec);
        decay = juce::jlimit(0.005f, 3.0f, dSec);
        sustain = juce::jlimit(0.0f, 1.0f, sLvl);
        release = juce::jlimit(0.005f, 3.0f, rSec);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(background);
        g.fillRoundedRectangle(b, 3.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(b, 3.0f, 1.0f);

        const auto area = b.reduced(4.0f, 5.0f);
        const float wA = std::sqrt(attack / 2.0f) * area.getWidth() * 0.28f + 4.0f;
        const float wD = std::sqrt(decay / 3.0f) * area.getWidth() * 0.28f + 4.0f;
        const float wR = std::sqrt(release / 3.0f) * area.getWidth() * 0.28f + 4.0f;
        const float wS = juce::jmax(8.0f, area.getWidth() - (wA + wD + wR));

        const float x0 = area.getX();
        const float yBot = area.getBottom();
        const float yTop = area.getY();
        const float ySus = yBot - sustain * area.getHeight();

        juce::Path curve;
        curve.startNewSubPath(x0, yBot);
        curve.lineTo(x0 + wA, yTop);
        curve.lineTo(x0 + wA + wD, ySus);
        curve.lineTo(x0 + wA + wD + wS, ySus);
        curve.lineTo(juce::jmin(area.getRight(), x0 + wA + wD + wS + wR), yBot);

        g.setColour(accent);
        g.strokePath(curve, juce::PathStrokeType(1.6f));
    }

private:
    float attack = 0.002f;
    float decay = 0.12f;
    float sustain = 1.0f;
    float release = 0.08f;
};

class EqCurvePreview final : public juce::Component
{
public:
    void setBands(float lowDbIn, float midDbIn, float highDbIn) noexcept
    {
        lowDb = juce::jlimit(-12.0f, 12.0f, lowDbIn);
        midDb = juce::jlimit(-12.0f, 12.0f, midDbIn);
        highDb = juce::jlimit(-12.0f, 12.0f, highDbIn);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(background);
        g.fillRoundedRectangle(b, 3.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(b, 3.0f, 1.0f);

        const auto area = b.reduced(4.0f, 5.0f);
        const float midY = area.getCentreY();
        g.setColour(lineColour.withAlpha(0.75f));
        g.drawHorizontalLine(static_cast<int>(midY), area.getX(), area.getRight());

        juce::Path curve;
        const int steps = 40;
        for (int i = 0; i <= steps; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            const float lowInfluence = std::exp(-t * t * 14.0f);
            const float midDist = (t - 0.5f) / 0.18f;
            const float midInfluence = std::exp(-midDist * midDist);
            const float highT = 1.0f - t;
            const float highInfluence = std::exp(-highT * highT * 14.0f);

            const float db = juce::jlimit(-14.0f, 14.0f,
                lowDb * lowInfluence + midDb * midInfluence + highDb * highInfluence);
            const float px = area.getX() + t * area.getWidth();
            const float py = midY - (db / 14.0f) * (area.getHeight() * 0.48f);

            if (i == 0)
                curve.startNewSubPath(px, py);
            else
                curve.lineTo(px, py);
        }

        g.setColour(accent);
        g.strokePath(curve, juce::PathStrokeType(1.6f));
    }

private:
    float lowDb = 0.0f;
    float midDb = 0.0f;
    float highDb = 0.0f;
};

class NeverSamplerEditor final : public juce::AudioProcessorEditor,
                                 private juce::Timer
{
public:
    explicit NeverSamplerEditor(NeverSamplerProcessor& p)
        : juce::AudioProcessorEditor(&p),
          proc(p),
          waveform(p),
          gainKnob("GAIN"),
          panKnob("PAN"),
          pitchKnob("PITCH"),
          startKnob("START"),
          endKnob("END"),
          attackKnob("ATK"),
          decayKnob("DEC"),
          sustainKnob("SUS"),
          releaseKnob("REL"),
          cutoffKnob("CUTOFF"),
          resoKnob("RESO"),
          eqLowKnob("LOW"),
          eqMidKnob("MID"),
          eqHighKnob("HIGH"),
          masterGainKnob("MASTER")
    {
        setLookAndFeel(&lnf);

        // Kit save / load buttons
        saveKitBtn.setButtonText("SAVE KIT");
        saveKitBtn.onClick = [this] { openSaveKitChooser(); };
        addAndMakeVisible(saveKitBtn);

        loadKitBtn.setButtonText("LOAD KIT");
        loadKitBtn.onClick = [this] { openLoadKitChooser(); };
        addAndMakeVisible(loadKitBtn);

        kitStatusLabel.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::plain)));
        kitStatusLabel.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(kitStatusLabel);

        // Master gain
        masterGainKnob.slider.setRange(0.0, 1.5, 0.01);
        masterGainKnob.slider.setValue(static_cast<double>(proc.getMasterGain()), juce::dontSendNotification);
        masterGainKnob.slider.onValueChange = [this]
        {
            proc.setMasterGain(static_cast<float>(masterGainKnob.slider.getValue()));
        };
        addAndMakeVisible(masterGainKnob);
        addAndMakeVisible(masterMeter);

        // 16 MPC Pads
        for (int i = 0; i < NeverSamplerProcessor::numPads; ++i)
        {
            pads[static_cast<size_t>(i)] = std::make_unique<MpcPad>(i, proc);
            pads[static_cast<size_t>(i)]->onSelect = [this](int idx) { selectPad(idx); };
            pads[static_cast<size_t>(i)]->onSampleDropped = [this](int idx, const juce::File& f)
            {
                if (proc.loadSampleForPad(idx, f))
                {
                    selectPad(idx);
                    proc.triggerPadFromUi(idx, 0.9f);
                }
            };
            addAndMakeVisible(*pads[static_cast<size_t>(i)]);
        }

        // Sample toolbar
        padTitleLabel.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        addAndMakeVisible(padTitleLabel);

        sampleNameLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::plain)));
        sampleNameLabel.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(sampleNameLabel);

        loadBtn.setButtonText("LOAD");
        loadBtn.onClick = [this] { openFileChooserForSelectedPad(); };
        addAndMakeVisible(loadBtn);

        clearBtn.setButtonText("CLEAR");
        clearBtn.onClick = [this]
        {
            proc.clearPadSample(selectedPad);
            refreshPadControls();
            pads[static_cast<size_t>(selectedPad)]->repaint();
        };
        addAndMakeVisible(clearBtn);

        muteBtn.setButtonText("M");
        muteBtn.setClickingTogglesState(true);
        muteBtn.onClick = [this] { pushPadParams(); };
        addAndMakeVisible(muteBtn);

        soloBtn.setButtonText("S");
        soloBtn.setClickingTogglesState(true);
        soloBtn.onClick = [this] { pushPadParams(); };
        addAndMakeVisible(soloBtn);

        oneShotBtn.setButtonText("ONE");
        oneShotBtn.setClickingTogglesState(true);
        oneShotBtn.onClick = [this] { pushPadParams(); };
        addAndMakeVisible(oneShotBtn);

        reverseBtn.setButtonText("REV");
        reverseBtn.setClickingTogglesState(true);
        reverseBtn.onClick = [this] { pushPadParams(); };
        addAndMakeVisible(reverseBtn);

        chokeCombo.addItem("Choke: Off", 1);
        chokeCombo.addItem("Choke: Grp 1", 2);
        chokeCombo.addItem("Choke: Grp 2", 3);
        chokeCombo.addItem("Choke: Grp 3", 4);
        chokeCombo.addItem("Choke: Grp 4", 5);
        chokeCombo.onChange = [this] { pushPadParams(); };
        addAndMakeVisible(chokeCombo);

        waveform.onSampleDropped = [this](const juce::File& f)
        {
            if (proc.loadSampleForPad(selectedPad, f))
            {
                refreshPadControls();
                pads[static_cast<size_t>(selectedPad)]->repaint();
                proc.triggerPadFromUi(selectedPad, 0.9f);
            }
        };
        addAndMakeVisible(waveform);

        // Play / Amp knobs
        configureKnob(gainKnob, 0.0, 1.5, 0.01, "");
        configureKnob(panKnob, -1.0, 1.0, 0.01, "");
        configureKnob(pitchKnob, -24.0, 24.0, 0.1, " st");
        configureKnob(startKnob, 0.0, 0.98, 0.005, "");
        configureKnob(endKnob, 0.02, 1.0, 0.005, "");

        // ADSR knobs
        configureKnob(attackKnob, 0.001, 2.0, 0.001, " s", 0.35);
        configureKnob(decayKnob, 0.005, 3.0, 0.005, " s", 0.35);
        configureKnob(sustainKnob, 0.0, 1.0, 0.01, "");
        configureKnob(releaseKnob, 0.005, 3.0, 0.005, " s", 0.35);
        addAndMakeVisible(adsrPreview);

        // Filter
        filterModeCombo.addItem("FLT: OFF", 1);
        filterModeCombo.addItem("FLT: LP", 2);
        filterModeCombo.addItem("FLT: HP", 3);
        filterModeCombo.addItem("FLT: BP", 4);
        filterModeCombo.onChange = [this] { pushPadParams(); };
        addAndMakeVisible(filterModeCombo);

        configureKnob(cutoffKnob, 40.0, 18000.0, 1.0, " Hz", 0.28);
        configureKnob(resoKnob, 0.0, 1.0, 0.01, "");

        // 3-band EQ
        configureKnob(eqLowKnob, -12.0, 12.0, 0.1, " dB");
        configureKnob(eqMidKnob, -12.0, 12.0, 0.1, " dB");
        configureKnob(eqHighKnob, -12.0, 12.0, 0.1, " dB");
        addAndMakeVisible(eqPreview);

        selectedPad = proc.getSelectedPad();
        refreshTheme();
        selectPad(selectedPad);
        setSize(840, 524);
        startTimerHz(30);
    }

    ~NeverSamplerEditor() override
    {
        stopTimer();
        setLookAndFeel(nullptr);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(background);

        // Header bar
        auto header = getLocalBounds().removeFromTop(42).toFloat();
        g.setColour(panel);
        g.fillRect(header);
        g.setColour(lineColour);
        g.drawLine(0.0f, header.getBottom(), header.getRight(), header.getBottom(), 1.0f);

        g.setColour(accent);
        g.fillRoundedRectangle(14.0f, 10.0f, 4.0f, 22.0f, 2.0f);

        g.setColour(textColour);
        g.setFont(juce::Font(juce::FontOptions(16.0f, juce::Font::bold)));
        g.drawText("NeverSampler", 26, 5, 180, 20, juce::Justification::centredLeft, false);

        g.setColour(dimText);
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.drawText("4x4 MPC-STYLE SAMPLER  |  DRAG SAMPLES FROM BROWSER OR PC",
                   26, 23, 380, 14, juce::Justification::centredLeft, false);

        // Right inspector card frames
        for (const auto& card : sectionFrames)
        {
            g.setColour(panel);
            g.fillRoundedRectangle(card.rect.toFloat(), 5.0f);
            g.setColour(lineColour);
            g.drawRoundedRectangle(card.rect.toFloat(), 5.0f, 1.0f);

            g.setColour(dimText);
            g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
            g.drawText(card.title, card.rect.getX() + 10, card.rect.getY() + 4,
                       card.rect.getWidth() - 20, 14, juce::Justification::centredLeft, false);
        }
    }

    void resized() override
    {
        auto b = getLocalBounds();

        // Header
        auto header = b.removeFromTop(42);
        auto rightHeader = header.removeFromRight(460).reduced(10, 4);
        masterMeter.setBounds(rightHeader.removeFromRight(92).reduced(0, 8));
        rightHeader.removeFromRight(8);
        masterGainKnob.setBounds(rightHeader.removeFromRight(62));
        rightHeader.removeFromRight(12);
        loadKitBtn.setBounds(rightHeader.removeFromRight(72).reduced(0, 5));
        rightHeader.removeFromRight(6);
        saveKitBtn.setBounds(rightHeader.removeFromRight(72).reduced(0, 5));
        rightHeader.removeFromRight(8);
        kitStatusLabel.setBounds(rightHeader);

        b.reduce(12, 10);

        // Left: 4x4 MPC pad grid (bottom-up numbering: 13..16 top, 1..4 bottom)
        auto padArea = b.removeFromLeft(368);
        b.removeFromLeft(12);

        const int cols = 4;
        const int rows = 4;
        const int gap = 6;
        const int padW = (padArea.getWidth() - gap * (cols - 1)) / cols;
        const int padH = (padArea.getHeight() - gap * (rows - 1)) / rows;

        for (int visualRow = 0; visualRow < rows; ++visualRow)
        {
            const int mpcRow = (rows - 1) - visualRow;
            for (int col = 0; col < cols; ++col)
            {
                const int padIdx = mpcRow * cols + col;
                const int px = padArea.getX() + col * (padW + gap);
                const int py = padArea.getY() + visualRow * (padH + gap);
                if (pads[static_cast<size_t>(padIdx)] != nullptr)
                    pads[static_cast<size_t>(padIdx)]->setBounds(px, py, padW, padH);
            }
        }

        // Right: Selected Pad Inspector
        sectionFrames.clear();

        // 1. Sample & waveform card
        auto sampleCard = b.removeFromTop(148);
        sectionFrames.push_back({ sampleCard, "PAD & SAMPLE" });
        auto sc = sampleCard.reduced(10, 20);
        auto topBar = sc.removeFromTop(24);
        padTitleLabel.setBounds(topBar.removeFromLeft(78));
        clearBtn.setBounds(topBar.removeFromRight(52));
        topBar.removeFromRight(4);
        loadBtn.setBounds(topBar.removeFromRight(52));
        topBar.removeFromRight(6);
        sampleNameLabel.setBounds(topBar);

        sc.removeFromTop(6);
        waveform.setBounds(sc.removeFromTop(62));

        sc.removeFromTop(6);
        auto flagsRow = sc.removeFromTop(22);
        muteBtn.setBounds(flagsRow.removeFromLeft(28));
        flagsRow.removeFromLeft(4);
        soloBtn.setBounds(flagsRow.removeFromLeft(28));
        flagsRow.removeFromLeft(6);
        oneShotBtn.setBounds(flagsRow.removeFromLeft(42));
        flagsRow.removeFromLeft(4);
        reverseBtn.setBounds(flagsRow.removeFromLeft(42));
        flagsRow.removeFromLeft(8);
        chokeCombo.setBounds(flagsRow.removeFromLeft(110));

        b.removeFromTop(8);

        // 2. Play / Amp card
        auto ampCard = b.removeFromTop(92);
        sectionFrames.push_back({ ampCard, "PLAY / AMP" });
        auto ac = ampCard.reduced(10, 18);
        const int ampKW = ac.getWidth() / 5;
        gainKnob.setBounds(ac.removeFromLeft(ampKW));
        panKnob.setBounds(ac.removeFromLeft(ampKW));
        pitchKnob.setBounds(ac.removeFromLeft(ampKW));
        startKnob.setBounds(ac.removeFromLeft(ampKW));
        endKnob.setBounds(ac);

        b.removeFromTop(8);

        // 3. ADSR card
        auto adsrCard = b.removeFromTop(96);
        sectionFrames.push_back({ adsrCard, "PER-PAD ADSR" });
        auto ad = adsrCard.reduced(10, 18);
        adsrPreview.setBounds(ad.removeFromRight(120).reduced(0, 8));
        ad.removeFromRight(8);
        const int adKW = ad.getWidth() / 4;
        attackKnob.setBounds(ad.removeFromLeft(adKW));
        decayKnob.setBounds(ad.removeFromLeft(adKW));
        sustainKnob.setBounds(ad.removeFromLeft(adKW));
        releaseKnob.setBounds(ad);

        b.removeFromTop(8);

        // 4. Filter & 3-band EQ card
        auto fxCard = b;
        sectionFrames.push_back({ fxCard, "FILTER & 3-BAND EQ" });
        auto fc = fxCard.reduced(10, 18);
        auto fltArea = fc.removeFromLeft(175);
        filterModeCombo.setBounds(fltArea.removeFromTop(22).reduced(2, 0));
        fltArea.removeFromTop(4);
        const int fltKW = fltArea.getWidth() / 2;
        cutoffKnob.setBounds(fltArea.removeFromLeft(fltKW));
        resoKnob.setBounds(fltArea);

        fc.removeFromLeft(10);
        eqPreview.setBounds(fc.removeFromRight(72).reduced(0, 12));
        fc.removeFromRight(6);
        const int eqKW = fc.getWidth() / 3;
        eqLowKnob.setBounds(fc.removeFromLeft(eqKW));
        eqMidKnob.setBounds(fc.removeFromLeft(eqKW));
        eqHighKnob.setBounds(fc);
    }

private:
    struct SectionFrame
    {
        juce::Rectangle<int> rect;
        juce::String title;
    };

    void configureKnob(KnobCell& kc, double minV, double maxV, double step,
                       const juce::String& suffix, double skewFactor = 1.0)
    {
        kc.slider.setRange(minV, maxV, step);
        if (std::abs(skewFactor - 1.0) > 0.001)
            kc.slider.setSkewFactor(skewFactor);
        if (suffix.isNotEmpty())
            kc.slider.setTextValueSuffix(suffix);
        kc.slider.onValueChange = [this] { pushPadParams(); };
        addAndMakeVisible(kc);
    }

    void refreshTheme()
    {
        lastTheme = currentColourTheme;
        lastLight = lightMode;

        padTitleLabel.setColour(juce::Label::textColourId, accent);
        sampleNameLabel.setColour(juce::Label::textColourId, textColour);

        auto styleBtn = [](juce::TextButton& btn, juce::Colour onCol)
        {
            btn.setColour(juce::TextButton::buttonColourId, panelRaised);
            btn.setColour(juce::TextButton::buttonOnColourId, onCol);
            btn.setColour(juce::TextButton::textColourOffId, textColour);
            btn.setColour(juce::TextButton::textColourOnId, background);
        };

        styleBtn(saveKitBtn, accent);
        styleBtn(loadKitBtn, accent);
        kitStatusLabel.setColour(juce::Label::textColourId, warnColour);
        styleBtn(loadBtn, accent);
        styleBtn(clearBtn, commandColour);
        styleBtn(muteBtn, commandColour);
        styleBtn(soloBtn, warnColour);
        styleBtn(oneShotBtn, accent);
        styleBtn(reverseBtn, accent);

        chokeCombo.setColour(juce::ComboBox::textColourId, textColour);
        filterModeCombo.setColour(juce::ComboBox::textColourId, textColour);

        gainKnob.refreshTheme();
        panKnob.refreshTheme();
        pitchKnob.refreshTheme();
        startKnob.refreshTheme();
        endKnob.refreshTheme();
        attackKnob.refreshTheme();
        decayKnob.refreshTheme();
        sustainKnob.refreshTheme();
        releaseKnob.refreshTheme();
        cutoffKnob.refreshTheme();
        resoKnob.refreshTheme();
        eqLowKnob.refreshTheme();
        eqMidKnob.refreshTheme();
        eqHighKnob.refreshTheme();
        masterGainKnob.refreshTheme();

        repaint();
    }

    void selectPad(int idx)
    {
        selectedPad = juce::jlimit(0, NeverSamplerProcessor::numPads - 1, idx);
        proc.setSelectedPad(selectedPad);
        for (int i = 0; i < NeverSamplerProcessor::numPads; ++i)
            pads[static_cast<size_t>(i)]->setSelected(i == selectedPad);

        waveform.setPadIndex(selectedPad);
        refreshPadControls();
    }

    void refreshPadControls()
    {
        updatingControls = true;
        const PadParams p = proc.getPadParams(selectedPad);

        padTitleLabel.setText(juce::String::formatted("P%02d  ", selectedPad + 1)
                              + NeverSamplerProcessor::getPadNoteName(selectedPad),
                              juce::dontSendNotification);
        const juce::String sName = proc.getPadSampleName(selectedPad);
        sampleNameLabel.setText(sName.isNotEmpty() ? sName : "(empty)", juce::dontSendNotification);

        muteBtn.setToggleState(p.muted, juce::dontSendNotification);
        soloBtn.setToggleState(p.soloed, juce::dontSendNotification);
        oneShotBtn.setToggleState(p.oneShot, juce::dontSendNotification);
        reverseBtn.setToggleState(p.reverse, juce::dontSendNotification);
        chokeCombo.setSelectedId(p.chokeGroup + 1, juce::dontSendNotification);

        gainKnob.slider.setValue(static_cast<double>(p.gain), juce::dontSendNotification);
        panKnob.slider.setValue(static_cast<double>(p.pan), juce::dontSendNotification);
        pitchKnob.slider.setValue(static_cast<double>(p.pitchSemis), juce::dontSendNotification);
        startKnob.slider.setValue(static_cast<double>(p.trimStart), juce::dontSendNotification);
        endKnob.slider.setValue(static_cast<double>(p.trimEnd), juce::dontSendNotification);

        attackKnob.slider.setValue(static_cast<double>(p.attackSec), juce::dontSendNotification);
        decayKnob.slider.setValue(static_cast<double>(p.decaySec), juce::dontSendNotification);
        sustainKnob.slider.setValue(static_cast<double>(p.sustain), juce::dontSendNotification);
        releaseKnob.slider.setValue(static_cast<double>(p.releaseSec), juce::dontSendNotification);

        filterModeCombo.setSelectedId(p.filterMode + 1, juce::dontSendNotification);
        cutoffKnob.slider.setValue(static_cast<double>(p.filterCutoffHz), juce::dontSendNotification);
        resoKnob.slider.setValue(static_cast<double>(p.filterReso), juce::dontSendNotification);

        eqLowKnob.slider.setValue(static_cast<double>(p.eqLowDb), juce::dontSendNotification);
        eqMidKnob.slider.setValue(static_cast<double>(p.eqMidDb), juce::dontSendNotification);
        eqHighKnob.slider.setValue(static_cast<double>(p.eqHighDb), juce::dontSendNotification);

        adsrPreview.setParams(p.attackSec, p.decaySec, p.sustain, p.releaseSec);
        eqPreview.setBands(p.eqLowDb, p.eqMidDb, p.eqHighDb);
        waveform.repaint();
        updatingControls = false;
    }

    void pushPadParams()
    {
        if (updatingControls)
            return;

        PadParams p;
        p.gain = static_cast<float>(gainKnob.slider.getValue());
        p.pan = static_cast<float>(panKnob.slider.getValue());
        p.pitchSemis = static_cast<float>(pitchKnob.slider.getValue());
        p.trimStart = static_cast<float>(startKnob.slider.getValue());
        p.trimEnd = static_cast<float>(endKnob.slider.getValue());
        if (p.trimEnd <= p.trimStart + 0.01f)
            p.trimEnd = juce::jmin(1.0f, p.trimStart + 0.01f);

        p.reverse = reverseBtn.getToggleState();
        p.oneShot = oneShotBtn.getToggleState();
        p.chokeGroup = juce::jmax(0, chokeCombo.getSelectedId() - 1);
        p.muted = muteBtn.getToggleState();
        p.soloed = soloBtn.getToggleState();

        p.attackSec = static_cast<float>(attackKnob.slider.getValue());
        p.decaySec = static_cast<float>(decayKnob.slider.getValue());
        p.sustain = static_cast<float>(sustainKnob.slider.getValue());
        p.releaseSec = static_cast<float>(releaseKnob.slider.getValue());

        p.filterMode = juce::jmax(0, filterModeCombo.getSelectedId() - 1);
        p.filterCutoffHz = static_cast<float>(cutoffKnob.slider.getValue());
        p.filterReso = static_cast<float>(resoKnob.slider.getValue());

        p.eqLowDb = static_cast<float>(eqLowKnob.slider.getValue());
        p.eqMidDb = static_cast<float>(eqMidKnob.slider.getValue());
        p.eqHighDb = static_cast<float>(eqHighKnob.slider.getValue());

        proc.setPadParams(selectedPad, p);

        adsrPreview.setParams(p.attackSec, p.decaySec, p.sustain, p.releaseSec);
        eqPreview.setBands(p.eqLowDb, p.eqMidDb, p.eqHighDb);
        waveform.repaint();
        pads[static_cast<size_t>(selectedPad)]->repaint();
    }

    void openFileChooserForSelectedPad()
    {
        const int targetPad = selectedPad;
        fileChooser = std::make_unique<juce::FileChooser>(
            "Load Sample for NeverSampler Pad",
            juce::File(),
            "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");

        auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
        juce::Component::SafePointer<NeverSamplerEditor> safeThis(this);
        fileChooser->launchAsync(flags, [safeThis, targetPad](const juce::FileChooser& chooser)
        {
            if (safeThis == nullptr) return;
            auto* self = safeThis.getComponent();
            const juce::File f = chooser.getResult();
            if (f.existsAsFile() && self->proc.loadSampleForPad(targetPad, f))
            {
                self->selectPad(targetPad);
                self->proc.triggerPadFromUi(targetPad, 0.9f);
            }
        });
    }

    void setKitStatus(const juce::String& text)
    {
        kitStatusLabel.setText(text, juce::dontSendNotification);
        kitStatusTicks = 120; // ~4 seconds at 30 Hz
    }

    void openSaveKitChooser()
    {
        fileChooser = std::make_unique<juce::FileChooser>(
            "Save NeverSampler Kit (copies all samples)",
            juce::File(),
            "*.fkskit");

        auto flags = juce::FileBrowserComponent::saveMode
                   | juce::FileBrowserComponent::canSelectFiles
                   | juce::FileBrowserComponent::warnAboutOverwriting;
        juce::Component::SafePointer<NeverSamplerEditor> safeThis(this);
        fileChooser->launchAsync(flags, [safeThis](const juce::FileChooser& chooser)
        {
            if (safeThis == nullptr) return;
            const juce::File f = chooser.getResult();
            if (f == juce::File())
                return;

            int savedCount = 0;
            if (safeThis->proc.saveKitToFile(f, savedCount))
                safeThis->setKitStatus("Saved " + juce::String(savedCount) + " sample(s)");
            else
                safeThis->setKitStatus("Save failed");
        });
    }

    void openLoadKitChooser()
    {
        fileChooser = std::make_unique<juce::FileChooser>(
            "Load NeverSampler Kit",
            juce::File(),
            "*.fkskit");

        auto flags = juce::FileBrowserComponent::openMode
                   | juce::FileBrowserComponent::canSelectFiles;
        juce::Component::SafePointer<NeverSamplerEditor> safeThis(this);
        fileChooser->launchAsync(flags, [safeThis](const juce::FileChooser& chooser)
        {
            if (safeThis == nullptr) return;
            const juce::File f = chooser.getResult();
            if (!f.existsAsFile())
                return;

            int loadedCount = 0;
            if (safeThis->proc.loadKitFromFile(f, loadedCount))
            {
                safeThis->masterGainKnob.slider.setValue(static_cast<double>(safeThis->proc.getMasterGain()), juce::dontSendNotification);
                safeThis->selectPad(safeThis->proc.getSelectedPad());
                for (int i = 0; i < NeverSamplerProcessor::numPads; ++i)
                    if (safeThis->pads[static_cast<size_t>(i)] != nullptr)
                        safeThis->pads[static_cast<size_t>(i)]->repaint();
                safeThis->setKitStatus("Loaded " + juce::String(loadedCount) + " sample(s)");
            }
            else
            {
                safeThis->setKitStatus("Load failed");
            }
        });
    }

    void timerCallback() override
    {
        proc.reapRetiredSamples();

        if (kitStatusTicks > 0 && --kitStatusTicks == 0)
            kitStatusLabel.setText({}, juce::dontSendNotification);

        if (lastTheme != currentColourTheme || lastLight != lightMode)
            refreshTheme();

        for (int i = 0; i < NeverSamplerProcessor::numPads; ++i)
            pads[static_cast<size_t>(i)]->updateMeter(proc.getPadPeak(i));

        masterMeter.setLevels(proc.getMasterPeakL(), proc.getMasterPeakR());
    }

    NeverSamplerProcessor& proc;
    SamplerLookAndFeel lnf;

    std::array<std::unique_ptr<MpcPad>, NeverSamplerProcessor::numPads> pads;
    std::vector<SectionFrame> sectionFrames;

    juce::Label padTitleLabel;
    juce::Label sampleNameLabel;
    juce::TextButton loadBtn;
    juce::TextButton clearBtn;
    juce::TextButton muteBtn;
    juce::TextButton soloBtn;
    juce::TextButton oneShotBtn;
    juce::TextButton reverseBtn;
    juce::ComboBox chokeCombo;
    WaveformPreview waveform;

    KnobCell gainKnob;
    KnobCell panKnob;
    KnobCell pitchKnob;
    KnobCell startKnob;
    KnobCell endKnob;

    KnobCell attackKnob;
    KnobCell decayKnob;
    KnobCell sustainKnob;
    KnobCell releaseKnob;
    AdsrCurvePreview adsrPreview;

    juce::ComboBox filterModeCombo;
    KnobCell cutoffKnob;
    KnobCell resoKnob;

    KnobCell eqLowKnob;
    KnobCell eqMidKnob;
    KnobCell eqHighKnob;
    EqCurvePreview eqPreview;

    KnobCell masterGainKnob;
    MasterMeter masterMeter;

    juce::TextButton saveKitBtn;
    juce::TextButton loadKitBtn;
    juce::Label kitStatusLabel;
    int kitStatusTicks = 0;

    std::unique_ptr<juce::FileChooser> fileChooser;

    int selectedPad = 0;
    bool updatingControls = false;
    int lastTheme = -1;
    bool lastLight = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NeverSamplerEditor)
};
} // namespace

juce::AudioProcessorEditor* createNeverSamplerEditor(NeverSamplerProcessor& p)
{
    return new NeverSamplerEditor(p);
}
} // namespace studio::neversampler
