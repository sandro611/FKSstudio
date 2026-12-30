#include "DustyDeckView.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <thread>

namespace studio
{
struct DustyDeckView::DeckLookAndFeel final : public juce::LookAndFeel_V4
{
    void drawButtonBackground(juce::Graphics& g, juce::Button& btn,
                              const juce::Colour& backgroundColour,
                              bool highlighted, bool down) override
    {
        const auto b = btn.getLocalBounds().toFloat().reduced(0.5f);
        if (b.isEmpty())
            return;

        const bool on = btn.getToggleState();
        const float radius = 3.5f;
        const auto baseCol = on ? btn.findColour(juce::TextButton::buttonOnColourId) : backgroundColour;
        const bool isColoured = (baseCol.getSaturation() > 0.25f && baseCol.getBrightness() > 0.25f);
        const auto fillBase = isColoured ? baseCol : (on ? accent : baseCol);
        const float alpha = btn.isEnabled() ? 1.0f : 0.45f;

        if (on || isColoured)
        {
            juce::ColourGradient grad(fillBase.brighter(down ? -0.10f : (highlighted ? 0.14f : 0.06f)).withMultipliedAlpha(alpha),
                                      b.getX(), b.getY(),
                                      fillBase.darker(down ? 0.28f : 0.16f).withMultipliedAlpha(alpha),
                                      b.getX(), b.getBottom(), false);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(b, radius);

            // Top specular highlight
            g.setColour(juce::Colours::white.withAlpha(0.20f * alpha));
            g.drawHorizontalLine(static_cast<int>(b.getY() + 1.0f), b.getX() + 3.0f, b.getRight() - 3.0f);

            g.setColour(fillBase.brighter(0.28f).withMultipliedAlpha(alpha));
            g.drawRoundedRectangle(b, radius, 1.0f);
        }
        else
        {
            const auto baseTop = panelRaised.brighter(down ? 0.16f : (highlighted ? 0.10f : 0.04f)).withMultipliedAlpha(alpha);
            const auto baseBot = background.brighter(0.06f).withMultipliedAlpha(alpha);
            juce::ColourGradient grad(baseTop, b.getX(), b.getY(), baseBot, b.getX(), b.getBottom(), false);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(b, radius);

            // Subtle hardware top bevel
            g.setColour(juce::Colours::white.withAlpha((highlighted ? 0.10f : 0.05f) * alpha));
            g.drawHorizontalLine(static_cast<int>(b.getY() + 1.0f), b.getX() + 3.0f, b.getRight() - 3.0f);

            g.setColour((highlighted ? lineColour.brighter(0.32f) : lineColour).withMultipliedAlpha(alpha));
            g.drawRoundedRectangle(b, radius, 0.9f);
        }

        // Slim top LED slot (matching Tracker cell-pad buttons)
        if (b.getHeight() >= 20.0f && b.getWidth() >= 34.0f)
        {
            const float ledW = juce::jmin(18.0f, b.getWidth() * 0.42f);
            const juce::Rectangle<float> led(b.getCentreX() - ledW * 0.5f, b.getY() + 2.5f, ledW, 2.2f);
            g.setColour(((on || isColoured) ? juce::Colour(0xff0d1014).withAlpha(0.75f)
                                            : background.darker(0.30f)).withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(led, 1.1f);
        }
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& btn, bool highlighted, bool /*down*/) override
    {
        const bool on = btn.getToggleState();
        const auto baseCol = on ? btn.findColour(juce::TextButton::buttonOnColourId)
                                : btn.findColour(juce::TextButton::buttonColourId);
        const bool isColoured = (baseCol.getSaturation() > 0.25f && baseCol.getBrightness() > 0.25f);
        const float alpha = btn.isEnabled() ? 1.0f : 0.45f;

        const bool hasLed = (btn.getHeight() >= 20 && btn.getWidth() >= 34);
        const float fontSize = (btn.getWidth() <= 26 || btn.getHeight() <= 18) ? 9.5f : 10.5f;
        g.setFont(juce::Font(juce::FontOptions(fontSize, juce::Font::bold)));

        const auto fg = (on || isColoured)
            ? juce::Colour(0xff0d1014)
            : (highlighted ? textColour.brighter(0.15f) : textColour);
        g.setColour(fg.withMultipliedAlpha(alpha));

        auto r = btn.getLocalBounds().reduced(2, 0);
        if (hasLed)
            r = r.withTrimmedTop(3);
        g.drawFittedText(btn.getButtonText(), r, juce::Justification::centred, 1, 0.85f);
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float /*minSliderPos*/, float /*maxSliderPos*/,
                          const juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        const auto thumbCol = slider.findColour(juce::Slider::thumbColourId);
        const auto grooveCol = juce::Colour(0xff232830);
        const auto borderCol = juce::Colour(0xff38404d);

        if (style == juce::Slider::LinearVertical)
        {
            const float cx = static_cast<float>(x) + static_cast<float>(width) * 0.5f;
            const float trackW = 4.0f;
            const float topY = static_cast<float>(y);
            const float trackH = static_cast<float>(height);

            // Neutral dark grey groove (no coloured fill below thumb)
            g.setColour(grooveCol);
            g.fillRoundedRectangle(cx - trackW * 0.5f, topY, trackW, trackH, 2.0f);
            g.setColour(borderCol.withAlpha(0.6f));
            g.drawRoundedRectangle(cx - trackW * 0.5f, topY, trackW, trackH, 2.0f, 0.8f);

            // Subtle scale tick marks
            g.setColour(juce::Colour(0xff525c6b).withAlpha(0.55f));
            for (int t = 0; t <= 4; ++t)
            {
                const float ty = topY + (trackH * static_cast<float>(t)) / 4.0f;
                const float tw = (t == 2) ? 11.0f : 6.0f;
                g.drawHorizontalLine(static_cast<int>(ty), cx - tw - 5.0f, cx - 5.0f);
                g.drawHorizontalLine(static_cast<int>(ty), cx + 5.0f, cx + tw + 5.0f);
            }

            // Rectangular theme-coloured fader cap
            const float capW = juce::jlimit(18.0f, 34.0f, static_cast<float>(width) * 0.72f);
            const float capH = 12.0f;
            const float capY = juce::jlimit(topY, topY + trackH - capH, sliderPos - capH * 0.5f);
            const juce::Rectangle<float> cap(cx - capW * 0.5f, capY, capW, capH);
            g.setColour(thumbCol);
            g.fillRoundedRectangle(cap, 2.5f);
            g.setColour(juce::Colours::black.withAlpha(0.55f));
            g.drawRoundedRectangle(cap, 2.5f, 1.0f);
            g.setColour(thumbCol.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white);
            g.drawHorizontalLine(static_cast<int>(cap.getCentreY()), cap.getX() + 3.0f, cap.getRight() - 3.0f);
            return;
        }

        if (style == juce::Slider::LinearHorizontal)
        {
            const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
            const float trackH = 4.0f;
            const float leftX = static_cast<float>(x);
            const float trackW = static_cast<float>(width);

            // Neutral dark grey groove
            g.setColour(grooveCol);
            g.fillRoundedRectangle(leftX, cy - trackH * 0.5f, trackW, trackH, 2.0f);
            g.setColour(borderCol.withAlpha(0.6f));
            g.drawRoundedRectangle(leftX, cy - trackH * 0.5f, trackW, trackH, 2.0f, 0.8f);

            // Rectangular theme-coloured fader cap
            const float capW = 12.0f;
            const float capH = juce::jlimit(14.0f, 22.0f, static_cast<float>(height) * 0.80f);
            const float capX = juce::jlimit(leftX, leftX + trackW - capW, sliderPos - capW * 0.5f);
            const juce::Rectangle<float> cap(capX, cy - capH * 0.5f, capW, capH);
            g.setColour(thumbCol);
            g.fillRoundedRectangle(cap, 2.5f);
            g.setColour(juce::Colours::black.withAlpha(0.55f));
            g.drawRoundedRectangle(cap, 2.5f, 1.0f);
            g.setColour(thumbCol.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white);
            g.drawVerticalLine(static_cast<int>(cap.getCentreX()), cap.getY() + 3.0f, cap.getBottom() - 3.0f);
            return;
        }

        juce::LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, 0.0f, 0.0f, style, slider);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, const float rotaryStartAngle, const float rotaryEndAngle,
                          juce::Slider& slider) override
    {
        const auto kind = slider.getProperties()["fksKnobKind"].toString();
        if (kind.isEmpty())
        {
            juce::LookAndFeel_V4::drawRotarySlider(g, x, y, width, height, sliderPos, rotaryStartAngle, rotaryEndAngle, slider);
            return;
        }

        const float boundsSize = static_cast<float>(juce::jmin(width, height));
        const float cx = static_cast<float>(x) + static_cast<float>(width) * 0.5f;
        const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
        const float radius = juce::jmax(8.0f, boundsSize * 0.5f - 3.0f);
        const float midAngle = (rotaryStartAngle + rotaryEndAngle) * 0.5f;
        const float toAngle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const auto fillCol = slider.findColour(juce::Slider::rotarySliderFillColourId);
        const auto outlineCol = slider.findColour(juce::Slider::rotarySliderOutlineColourId);
        const auto thumbCol = slider.findColour(juce::Slider::thumbColourId);

        if (kind == "filter")
        {
            // Group 1 (FLT): Bipolar cyan-ring filter dial sweeping from 12 o'clock
            const float arcR = radius - 1.5f;
            juce::Path bgArc;
            bgArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
            g.setColour(juce::Colour(0xff232a34));
            g.strokePath(bgArc, juce::PathStrokeType(3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            const float a0 = juce::jmin(midAngle, toAngle);
            const float a1 = juce::jmax(midAngle, toAngle);
            if (a1 - a0 > 0.02f)
            {
                juce::Path valArc;
                valArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, a0, a1, true);
                g.setColour(fillCol);
                g.strokePath(valArc, juce::PathStrokeType(3.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }

            // Center 12 o'clock detent tick
            const float tIn = arcR - 4.0f;
            const float tOut = arcR + 2.5f;
            g.setColour(fillCol.withAlpha(0.75f));
            g.drawLine(cx, cy - tIn, cx, cy - tOut, 1.4f);

            // Recessed flat dial cap with clean ring border
            const float capR = radius * 0.68f;
            g.setColour(juce::Colour(0xff141920));
            g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
            g.setColour(fillCol.withAlpha(0.55f));
            g.drawEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.2f);

            // Crisp pointer bar
            const float sinA = std::sin(toAngle);
            const float cosA = -std::cos(toAngle);
            g.setColour(thumbCol);
            g.drawLine(cx + sinA * (capR * 0.28f), cy + cosA * (capR * 0.28f),
                       cx + sinA * (capR * 0.90f), cy + cosA * (capR * 0.90f), 2.2f);
            return;
        }

        if (kind == "gain")
        {
            // Group 2 (GAIN): Knurled amber trim knob with perimeter tick ring and glowing dot
            const float tickIn = radius - 3.0f;
            const float tickOut = radius + 0.5f;
            constexpr int kTicks = 11;
            for (int t = 0; t < kTicks; ++t)
            {
                const float frac = static_cast<float>(t) / static_cast<float>(kTicks - 1);
                const float ang = rotaryStartAngle + frac * (rotaryEndAngle - rotaryStartAngle);
                const bool lit = (frac <= sliderPos + 0.005f);
                g.setColour(lit ? fillCol : outlineCol.withAlpha(0.45f));
                g.drawLine(cx + std::sin(ang) * tickIn, cy - std::cos(ang) * tickIn,
                           cx + std::sin(ang) * tickOut, cy - std::cos(ang) * tickOut,
                           (t == 7) ? 2.0f : 1.3f);
            }

            // Heavy metallic trim body
            const float capR = radius * 0.72f;
            g.setColour(juce::Colour(0xff26211c));
            g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
            g.setColour(fillCol.withAlpha(0.70f));
            g.drawEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.5f);

            // Inner bevel ring
            const float innerR = capR * 0.68f;
            g.setColour(juce::Colours::black.withAlpha(0.45f));
            g.drawEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f, 1.0f);

            // Indicator dot near cap rim
            const float dotR = capR * 0.64f;
            const float dx = cx + std::sin(toAngle) * dotR;
            const float dy = cy - std::cos(toAngle) * dotR;
            g.setColour(thumbCol);
            g.fillEllipse(dx - 2.6f, dy - 2.6f, 5.2f, 5.2f);
            return;
        }

        if (kind == "fx")
        {
            // FX knobs: identical visual design to FLT knobs (unipolar 0..100% sweep from 7 o'clock)
            const float arcR = radius - 1.5f;
            juce::Path bgArc;
            bgArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
            g.setColour(juce::Colour(0xff232a34));
            g.strokePath(bgArc, juce::PathStrokeType(3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            if (toAngle - rotaryStartAngle > 0.02f)
            {
                juce::Path valArc;
                valArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, rotaryStartAngle, toAngle, true);
                g.setColour(fillCol);
                g.strokePath(valArc, juce::PathStrokeType(3.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }

            const float capR = radius * 0.68f;
            g.setColour(juce::Colour(0xff141920));
            g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
            g.setColour(fillCol.withAlpha(0.55f));
            g.drawEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.2f);

            const float sinA = std::sin(toAngle);
            const float cosA = -std::cos(toAngle);
            g.setColour(thumbCol);
            g.drawLine(cx + sinA * (capR * 0.28f), cy + cosA * (capR * 0.28f),
                       cx + sinA * (capR * 0.90f), cy + cosA * (capR * 0.90f), 2.2f);
            return;
        }

        // Group 3 (EQ: HI / MID / LOW): Classic center-detent mixer EQ knob with theme arc
        const float arcR = radius - 1.2f;
        juce::Path track;
        track.addCentredArc(cx, cy, arcR, arcR, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(outlineCol.withAlpha(0.45f));
        g.strokePath(track, juce::PathStrokeType(2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float a0 = juce::jmin(midAngle, toAngle);
        const float a1 = juce::jmax(midAngle, toAngle);
        if (a1 - a0 > 0.02f)
        {
            juce::Path valArc;
            valArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, a0, a1, true);
            g.setColour(fillCol);
            g.strokePath(valArc, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Cylindrical matte EQ cap with subtle silver rim
        const float capR = radius * 0.66f;
        g.setColour(juce::Colour(0xff1e2228));
        g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
        g.setColour(juce::Colour(0xff6b7585).withAlpha(0.75f));
        g.drawEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.0f);

        // Clean indicator notch from edge inward
        const float sinA = std::sin(toAngle);
        const float cosA = -std::cos(toAngle);
        g.setColour(thumbCol);
        g.drawLine(cx + sinA * (capR * 0.15f), cy + cosA * (capR * 0.15f),
                   cx + sinA * (capR * 0.94f), cy + cosA * (capR * 0.94f), 2.0f);
    }
};

namespace
{
bool isDjAudioFile(const juce::String& path)
{
    const auto ext = juce::File(path).getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aiff" || ext == ".aif"
        || ext == ".flac" || ext == ".ogg" || ext == ".mp3"
        || ext == ".m4a" || ext == ".caf" || ext == ".wma";
}

juce::String extractDustySamplePath(const juce::var& desc)
{
    if (!desc.isString())
        return {};
    const auto s = desc.toString();
    if (!s.startsWith("fks-sample:"))
        return {};
    return s.fromFirstOccurrenceOf("fks-sample:", false, false);
}

const char* deckLetter(int deck)
{
    switch (deck)
    {
        case 0: return "A";
        case 1: return "B";
        case 2: return "C";
        case 3: return "D";
        default: return "?";
    }
}

void styleRotary(juce::Slider& s, const juce::Colour& acc, const juce::Colour& raised, const juce::Colour& txt)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    s.setColour(juce::Slider::rotarySliderFillColourId, acc);
    s.setColour(juce::Slider::rotarySliderOutlineColourId, raised.brighter(0.25f));
    s.setColour(juce::Slider::thumbColourId, txt);
}
} // namespace

//==============================================================================
class DustyDeckView::MeterBar final : public juce::Component
{
public:
    void setLevel(float normLevel)
    {
        const float clamped = juce::jlimit(0.0f, 1.0f, normLevel);
        if (std::abs(clamped - level) > 0.005f)
        {
            level = clamped;
            repaint();
        }
    }

    void setColours(juce::Colour bg, juce::Colour acc, juce::Colour warn, juce::Colour line)
    {
        bgCol = bg;
        accCol = acc;
        warnCol = warn;
        lineCol = line;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour(bgCol);
        g.fillRoundedRectangle(b, 2.0f);
        g.setColour(lineCol);
        g.drawRoundedRectangle(b, 2.0f, 1.0f);

        const auto inner = b.reduced(1.5f);
        if (getHeight() >= getWidth())
        {
            const int numSegs = juce::jlimit(8, 24, static_cast<int>(inner.getHeight() / 8.0f));
            const float gap = 2.0f;
            const float segH = (inner.getHeight() - gap * static_cast<float>(numSegs - 1)) / static_cast<float>(numSegs);
            for (int i = 0; i < numSegs; ++i)
            {
                const float frac = static_cast<float>(i + 1) / static_cast<float>(numSegs);
                const float y = inner.getBottom() - static_cast<float>(i + 1) * segH - static_cast<float>(i) * gap;
                const juce::Rectangle<float> seg(inner.getX(), y, inner.getWidth(), juce::jmax(1.5f, segH));
                const bool lit = level >= (frac - 0.5f / static_cast<float>(numSegs));
                juce::Colour c = frac > 0.90f ? juce::Colour(0xffe04f4f)
                               : (frac > 0.72f ? warnCol : accCol);
                g.setColour(lit ? c : lineCol.withAlpha(0.32f));
                g.fillRoundedRectangle(seg, 1.0f);
            }
        }
        else if (level > 0.002f)
        {
            const float w = inner.getWidth() * level;
            const auto fill = juce::Rectangle<float>(inner.getX(), inner.getY(), w, inner.getHeight());
            g.setColour(level > 0.88f ? warnCol : accCol);
            g.fillRoundedRectangle(fill, 1.5f);
        }
    }

private:
    float level = 0.0f;
    juce::Colour bgCol { 0xff111317 };
    juce::Colour accCol { 0xff00c896 };
    juce::Colour warnCol { 0xffe06c75 };
    juce::Colour lineCol { 0xff2b3340 };
};

//==============================================================================
class DustyDeckView::LiveWaveformStrip final : public juce::Component
{
public:
    static constexpr size_t kBins = 128;

    void setDeckData(int deck, const std::array<float, kBins>& data,
                     const std::array<DustyDeckBandPeak, kBins>& bandData,
                     bool isLoaded, juce::Colour acc,
                     double beatOffsetSec, double beatPeriodSec, float phaseErr)
    {
        if (deck < 0 || deck >= DustyDeckEngine::kNumDecks)
            return;
        const size_t idx = static_cast<size_t>(deck);
        peaks[idx] = data;
        bands[idx] = bandData;
        loaded[idx] = isLoaded;
        deckCols[idx] = acc;
        beatOffsetSecs[idx] = beatOffsetSec;
        beatPeriodSecs[idx] = beatPeriodSec;
        phaseErrors[idx] = phaseErr;
    }

    void setTheme(juce::Colour bg, juce::Colour line, juce::Colour dim)
    {
        bgCol = bg;
        lineCol = line;
        dimCol = dim;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour(bgCol);
        g.fillRoundedRectangle(b, 5.0f);
        g.setColour(lineCol);
        g.drawRoundedRectangle(b.reduced(0.5f), 5.0f, 1.0f);

        const auto inner = b.reduced(3.0f, 3.0f);
        const float laneH = inner.getHeight() / 4.0f;
        const float cx = inner.getCentreX();

        for (int i = 0; i < DustyDeckEngine::kNumDecks; ++i)
        {
            const size_t idx = static_cast<size_t>(i);
            const float ly = inner.getY() + static_cast<float>(i) * laneH;
            const float midY = ly + laneH * 0.5f;
            const float halfH = juce::jmax(2.0f, laneH * 0.44f);
            const auto acc = deckCols[idx];

            if (i > 0)
            {
                g.setColour(lineCol.withAlpha(0.45f));
                g.drawHorizontalLine(static_cast<int>(ly), inner.getX(), inner.getRight());
            }

            // Center baseline
            g.setColour(dimCol.withAlpha(0.22f));
            g.drawHorizontalLine(static_cast<int>(midY), inner.getX(), inner.getRight());

            if (loaded[idx])
            {
                const float barW = inner.getWidth() / static_cast<float>(kBins);
                const float rw = juce::jmax(1.0f, barW - 0.4f);
                const auto lowCol = juce::Colour(0xffff4b2b);   // LOW (bass/kick): red-orange
                const auto midCol = juce::Colour(0xff66dd55);   // MID (vocals/snare): green
                const auto highCol = juce::Colour(0xff38bdf8);  // HIGH (hats/air): cyan-blue
                for (size_t k = 0; k < kBins; ++k)
                {
                    const float x = inner.getX() + static_cast<float>(k) * barW;
                    const float alpha = (x <= cx) ? 0.94f : 0.46f;
                    const auto& bp = bands[idx][k];
                    const float hL = juce::jmax(0.0f, bp.low * halfH);
                    const float hM = juce::jmax(0.0f, bp.mid * halfH);
                    const float hH = juce::jmax(0.0f, bp.high * halfH);
                    if (hL > 0.4f) { g.setColour(lowCol.withAlpha(alpha));  g.fillRect(x, midY - hL, rw, hL * 2.0f); }
                    if (hM > 0.4f) { g.setColour(midCol.withAlpha(alpha * 0.92f)); g.fillRect(x, midY - hM, rw, hM * 2.0f); }
                    if (hH > 0.4f) { g.setColour(highCol.withAlpha(alpha * 0.85f)); g.fillRect(x, midY - hH, rw, hH * 2.0f); }
                }

                // Visual kick beat-grid ticks (window = 3.0s centered on cx)
                const double period = beatPeriodSecs[idx];
                if (period > 0.15)
                {
                    const double pxPerSec = static_cast<double>(inner.getWidth()) / 3.0;
                    const double firstRel = -beatOffsetSecs[idx];
                    g.setColour(juce::Colours::white.withAlpha(0.42f));
                    for (int beatIdx = -8; beatIdx <= 8; ++beatIdx)
                    {
                        const double t = firstRel + static_cast<double>(beatIdx) * period;
                        if (t < -1.5 || t > 1.5)
                            continue;
                        const float bx = cx + static_cast<float>(t * pxPerSec);
                        g.drawVerticalLine(static_cast<int>(bx), ly + 1.0f, ly + laneH - 1.0f);
                    }
                }
            }

            // Deck letter badge on left edge
            g.setColour(bgCol.withAlpha(0.72f));
            g.fillRect(inner.getX(), ly + 1.0f, 13.0f, laneH - 2.0f);
            g.setColour(loaded[idx] ? acc : dimCol);
            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.drawText(juce::String(deckLetter(i)), static_cast<int>(inner.getX()), static_cast<int>(ly),
                       13, static_cast<int>(laneH), juce::Justification::centred, false);

            // Live early/late phase-error indicator on right edge of lane
            if (loaded[idx])
            {
                const float pmW = 36.0f;
                const float pmX = inner.getRight() - pmW - 3.0f;
                const float pmY = ly + laneH - 4.0f;
                const float pmCx = pmX + pmW * 0.5f;
                g.setColour(bgCol.withAlpha(0.8f));
                g.fillRect(pmX, pmY, pmW, 3.0f);
                const float pe = juce::jlimit(-0.5f, 0.5f, phaseErrors[idx]);
                const float dx = pe * pmW;
                const bool locked = std::abs(pe) < 0.04f;
                g.setColour(locked ? juce::Colour(0xff4cd964) : juce::Colour(0xffe09f3e));
                g.fillRect(dx >= 0.0f ? pmCx : (pmCx + dx), pmY, juce::jmax(2.0f, std::abs(dx)), 3.0f);
                g.setColour(juce::Colours::white.withAlpha(0.7f));
                g.drawVerticalLine(static_cast<int>(pmCx), pmY - 1.0f, pmY + 4.0f);
            }
        }

        // Center live playhead marker spanning all 4 lanes
        g.setColour(juce::Colours::white.withAlpha(0.88f));
        g.drawVerticalLine(static_cast<int>(cx), inner.getY(), inner.getBottom());
    }

private:
    std::array<std::array<float, kBins>, DustyDeckEngine::kNumDecks> peaks {};
    std::array<std::array<DustyDeckBandPeak, kBins>, DustyDeckEngine::kNumDecks> bands {};
    std::array<bool, DustyDeckEngine::kNumDecks> loaded {};
    std::array<juce::Colour, DustyDeckEngine::kNumDecks> deckCols {};
    std::array<double, DustyDeckEngine::kNumDecks> beatOffsetSecs {};
    std::array<double, DustyDeckEngine::kNumDecks> beatPeriodSecs {};
    std::array<float, DustyDeckEngine::kNumDecks> phaseErrors {};
    juce::Colour bgCol { 0xff111317 };
    juce::Colour lineCol { 0xff2b3340 };
    juce::Colour dimCol { 0xff8b94a5 };
};

//==============================================================================
class DustyDeckView::MasterBpmCard final : public juce::Component
{
public:
    void setData(const juce::String& tag, double bpm, juce::Colour acc, juce::Colour bg, juce::Colour line, juce::Colour dim)
    {
        const bool changed = (labelText != tag)
                          || (std::abs(bpmValue - bpm) > 0.05)
                          || (accCol != acc)
                          || (bgCol != bg)
                          || (lineCol != line);
        if (!changed)
            return;
        labelText = tag;
        bpmValue = bpm;
        accCol = acc;
        bgCol = bg;
        lineCol = line;
        dimCol = dim;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour(bgCol);
        g.fillRoundedRectangle(b, 5.0f);
        g.setColour(lineCol);
        g.drawRoundedRectangle(b.reduced(0.5f), 5.0f, 1.0f);

        auto inner = getLocalBounds().reduced(4, 3);
        g.setColour(dimCol);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.drawText(labelText, inner.removeFromTop(12), juce::Justification::centred, false);

        g.setColour(accCol);
        g.setFont(juce::Font(juce::FontOptions(17.0f, juce::Font::bold)));
        g.drawText(juce::String(bpmValue, 1), inner, juce::Justification::centred, false);
    }

private:
    juce::String labelText { "MASTER BPM" };
    double bpmValue = 120.0;
    juce::Colour accCol { 0xff00c896 };
    juce::Colour bgCol { 0xff111317 };
    juce::Colour lineCol { 0xff2b3340 };
    juce::Colour dimCol { 0xff8b94a5 };
};

//==============================================================================
class DustyDeckView::StereoScopeCard final : public juce::Component
{
public:
    void setData(const std::array<float, DustyDeckEngine::kScopePoints>& l,
                 const std::array<float, DustyDeckEngine::kScopePoints>& r,
                 float corr,
                 juce::Colour bg, juce::Colour acc, juce::Colour line, juce::Colour dim)
    {
        ptsL = l;
        ptsR = r;
        correlation = corr;
        bgCol = bg;
        accCol = acc;
        lineCol = line;
        dimCol = dim;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour(bgCol);
        g.fillRoundedRectangle(b, 5.0f);
        g.setColour(lineCol);
        g.drawRoundedRectangle(b.reduced(0.5f), 5.0f, 1.0f);

        auto inner = b.reduced(4.0f, 3.0f);
        // Bottom correlation bar (-1..+1)
        const auto corrBar = inner.removeFromBottom(5.0f);
        inner.removeFromBottom(2.0f);
        g.setColour(lineCol.withAlpha(0.5f));
        g.fillRoundedRectangle(corrBar, 2.0f);
        const float ccx = corrBar.getCentreX();
        const float span = corrBar.getWidth() * 0.5f;
        const float cw = std::abs(correlation) * span;
        g.setColour(correlation < -0.15f ? warnColour : accCol);
        g.fillRoundedRectangle(correlation >= 0.0f ? ccx : (ccx - cw), corrBar.getY(),
                               juce::jmax(1.5f, cw), corrBar.getHeight(), 2.0f);
        g.setColour(dimCol.withAlpha(0.65f));
        g.drawVerticalLine(static_cast<int>(ccx), corrBar.getY(), corrBar.getBottom());

        // Tiny M/S crosshairs for goniometer
        const float cx = inner.getCentreX();
        const float cy = inner.getCentreY();
        const float rad = juce::jmax(4.0f, juce::jmin(inner.getWidth(), inner.getHeight()) * 0.46f);
        g.setColour(lineCol.withAlpha(0.55f));
        g.drawVerticalLine(static_cast<int>(cx), inner.getY(), inner.getBottom());
        g.drawHorizontalLine(static_cast<int>(cy), inner.getX(), inner.getRight());
        g.drawLine(cx - rad * 0.7f, cy - rad * 0.7f, cx + rad * 0.7f, cy + rad * 0.7f, 0.8f);
        g.drawLine(cx + rad * 0.7f, cy - rad * 0.7f, cx - rad * 0.7f, cy + rad * 0.7f, 0.8f);

        // Plot rotated L/R points
        const size_t n = DustyDeckEngine::kScopePoints;
        for (size_t i = 0; i < n; ++i)
        {
            const float l = ptsL[i];
            const float r = ptsR[i];
            const float x = (r - l) * 0.7071f;
            const float y = -(l + r) * 0.7071f;
            const float px = juce::jlimit(inner.getX(), inner.getRight() - 2.0f, cx + x * rad);
            const float py = juce::jlimit(inner.getY(), inner.getBottom() - 2.0f, cy + y * rad);
            const float alpha = 0.25f + 0.75f * (static_cast<float>(i) / static_cast<float>(n));
            g.setColour(accCol.withAlpha(alpha));
            g.fillEllipse(px - 1.1f, py - 1.1f, 2.2f, 2.2f);
        }
    }

private:
    std::array<float, DustyDeckEngine::kScopePoints> ptsL {};
    std::array<float, DustyDeckEngine::kScopePoints> ptsR {};
    float correlation = 0.0f;
    juce::Colour bgCol { 0xff111317 };
    juce::Colour accCol { 0xff00c896 };
    juce::Colour lineCol { 0xff2b3340 };
    juce::Colour dimCol { 0xff8b94a5 };
};

//==============================================================================
class DustyDeckView::HpLevelCard final : public juce::Component
{
public:
    explicit HpLevelCard(StudioEngine& eng) : engine(eng), dj(eng.getDustyDeck())
    {
        lbl.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
        lbl.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(lbl);

        modeBtn.setTooltip("Monitor Mode: HP = Headphones Only (master + cue mixed) / SP+H = Speaker + Headphones (separate outputs)");
        modeBtn.onClick = [this]
        {
            const int next = (dj.getMonitorMode() == 0) ? 1 : 0;
            dj.setMonitorMode(next);
            engine.saveSettings();
            syncModeButton();
            syncSplitButton();
        };
        addAndMakeVisible(modeBtn);

        splitBtn.setButtonText("SPL");
        splitBtn.setTooltip("Single-headphone Cue Blend: Off -> Master Both + Cue L -> Master Both + Cue R");
        splitBtn.onClick = [this]
        {
            const int cur = engine.getHeadphoneOutMode();
            const int next = (cur == 3) ? 4 : (cur == 4) ? 0 : 3;
            engine.setHeadphoneOutMode(next);
            syncSplitButton();
        };
        addAndMakeVisible(splitBtn);

        knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        knob.setRange(0.0, 1.5, 0.01);
        knob.setValue(static_cast<double>(dj.getHeadphoneGain()), juce::dontSendNotification);
        knob.setDoubleClickReturnValue(true, 1.0);
        knob.setTooltip("Headphone cue output level (double-click for 100%)");
        knob.onValueChange = [this] { dj.setHeadphoneGain(static_cast<float>(knob.getValue())); };
        addAndMakeVisible(knob);

        syncModeButton();
        syncSplitButton();
    }

    void syncModeButton()
    {
        const int m = dj.getMonitorMode();
        if (m == lastMonitorMode)
            return;
        lastMonitorMode = m;
        if (m == 1)
        {
            modeBtn.setButtonText("SP+H");
            modeBtn.setColour(juce::TextButton::buttonColourId, accCol);
            modeBtn.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff0d1014));
        }
        else
        {
            modeBtn.setButtonText("HP");
            modeBtn.setColour(juce::TextButton::buttonColourId, bgCol.brighter(0.08f));
            modeBtn.setColour(juce::TextButton::textColourOffId, dimCol);
        }
        modeBtn.repaint();
    }

    void syncSplitButton()
    {
        const int mode = engine.getHeadphoneOutMode();
        if (mode == lastSplitMode)
            return;
        lastSplitMode = mode;
        if (mode == 3)
        {
            splitBtn.setButtonText("+L");
            splitBtn.setColour(juce::TextButton::buttonColourId, accCol);
            splitBtn.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff0d1014));
        }
        else if (mode == 4)
        {
            splitBtn.setButtonText("+R");
            splitBtn.setColour(juce::TextButton::buttonColourId, accCol);
            splitBtn.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff0d1014));
        }
        else
        {
            splitBtn.setButtonText("SPL");
            splitBtn.setColour(juce::TextButton::buttonColourId, bgCol.brighter(0.08f));
            splitBtn.setColour(juce::TextButton::textColourOffId, dimCol);
        }
        splitBtn.repaint();
    }

    void setLevel(float peakL, float peakR)
    {
        const float nextL = juce::jmax(peakL, smoothedL * 0.80f);
        const float nextR = juce::jmax(peakR, smoothedR * 0.80f);
        if (std::abs(nextL - smoothedL) > 0.005f || std::abs(nextR - smoothedR) > 0.005f)
        {
            smoothedL = nextL;
            smoothedR = nextR;
            repaint();
        }
    }

    void setTheme(juce::Colour bg, juce::Colour line, juce::Colour dim, juce::Colour acc)
    {
        bgCol = bg;
        lineCol = line;
        dimCol = dim;
        accCol = acc;
        lbl.setColour(juce::Label::textColourId, dim);
        knob.setColour(juce::Slider::rotarySliderFillColourId, acc);
        lastMonitorMode = -1;
        lastSplitMode = -1;
        syncModeButton();
        syncSplitButton();
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour(bgCol);
        g.fillRoundedRectangle(b, 5.0f);
        g.setColour(lineCol);
        g.drawRoundedRectangle(b.reduced(0.5f), 5.0f, 1.0f);

        // Live horizontal stereo LED meter bar along bottom edge (under HP LVL)
        const auto bar = b.reduced(6.0f, 3.0f).removeFromBottom(8.0f);
        const int segs = 12;
        const float gap = 1.5f;
        const float sw = (bar.getWidth() - gap * static_cast<float>(segs - 1)) / static_cast<float>(segs);
        const float lvL = juce::jlimit(0.0f, 1.0f, smoothedL);
        const float lvR = juce::jlimit(0.0f, 1.0f, smoothedR);
        const float rowH = 3.2f;
        for (int s = 0; s < segs; ++s)
        {
            const float sx = bar.getX() + static_cast<float>(s) * (sw + gap);
            const float thr = static_cast<float>(s + 1) / static_cast<float>(segs);
            const auto segCol = (s >= 10) ? juce::Colour(0xffe63946)
                              : (s >= 8)  ? juce::Colour(0xffffb703)
                                          : accCol;
            g.setColour(lvL >= thr ? segCol : juce::Colour(0xff232830));
            g.fillRoundedRectangle(sx, bar.getY(), sw, rowH, 0.8f);
            g.setColour(lvR >= thr ? segCol : juce::Colour(0xff232830));
            g.fillRoundedRectangle(sx, bar.getY() + rowH + 1.4f, sw, rowH, 0.8f);
        }
    }

    void resized() override
    {
        auto inner = getLocalBounds().reduced(2, 2);
        inner.removeFromBottom(11); // reserve space for horizontal L/R HP meter bar
        lbl.setBounds(inner.removeFromBottom(10));
        modeBtn.setBounds(3, 2, 32, 13);
        splitBtn.setBounds(getWidth() - 28, 2, 25, 13);
        const int sz = juce::jmin(inner.getWidth() - 18, inner.getHeight() + 2);
        knob.setBounds(inner.withSizeKeepingCentre(juce::jmax(18, sz), juce::jmax(18, sz)));
    }

private:
    StudioEngine& engine;
    DustyDeckEngine& dj;
    juce::Label lbl { {}, "HP LVL" };
    juce::TextButton modeBtn;
    juce::TextButton splitBtn;
    juce::Slider knob;
    int lastMonitorMode = -1;
    int lastSplitMode = -1;
    float smoothedL = 0.0f;
    float smoothedR = 0.0f;
    juce::Colour bgCol { 0xff111317 };
    juce::Colour lineCol { 0xff2b3340 };
    juce::Colour dimCol { 0xff8a94a6 };
    juce::Colour accCol { 0xff66dd55 };
};

//==============================================================================
class DustyDeckView::PlatterWidget final : public juce::Component
{
public:
    void setState(bool isPlaying, float normPos, juce::Colour deckAcc, juce::Colour bg, juce::Colour raised, juce::Colour line, juce::Colour txt)
    {
        playing = isPlaying;
        acc = deckAcc;
        bgCol = bg;
        raisedCol = raised;
        lineCol = line;
        textCol = txt;
        if (playing)
            angle = std::fmod(normPos * 120.0f, juce::MathConstants<float>::twoPi);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced(2.0f);
        const float side = juce::jmin(area.getWidth(), area.getHeight());
        const auto circle = juce::Rectangle<float>(side, side).withCentre(area.getCentre());
        const auto c = circle.getCentre();
        const float r = side * 0.5f;

        g.setColour(bgCol);
        g.fillEllipse(circle);
        g.setColour(playing ? acc : lineCol);
        g.drawEllipse(circle, playing ? 2.0f : 1.2f);

        // Subtle vinyl grooves
        g.setColour(raisedCol.brighter(0.18f));
        g.drawEllipse(circle.reduced(r * 0.18f), 1.0f);
        g.drawEllipse(circle.reduced(r * 0.34f), 1.0f);

        // Spinning marker line
        const float lx = c.x + std::cos(angle) * (r * 0.85f);
        const float ly = c.y + std::sin(angle) * (r * 0.85f);
        g.setColour(playing ? acc : textCol.withAlpha(0.55f));
        g.drawLine(c.x, c.y, lx, ly, 2.0f);

        // Center spindle label
        const auto label = circle.reduced(r * 0.62f);
        g.setColour(playing ? acc : raisedCol);
        g.fillEllipse(label);
        g.setColour(bgCol);
        g.fillEllipse(label.reduced(label.getWidth() * 0.35f));
    }

private:
    bool playing = false;
    float angle = 0.0f;
    juce::Colour acc { 0xff00c896 };
    juce::Colour bgCol { 0xff111317 };
    juce::Colour raisedCol { 0xff222832 };
    juce::Colour lineCol { 0xff2b3340 };
    juce::Colour textCol { 0xffe8ecf2 };
};

//==============================================================================
class DustyDeckView::WaveformDropZone final : public juce::Component,
                                              public juce::FileDragAndDropTarget,
                                              public juce::DragAndDropTarget
{
public:
    WaveformDropZone(DustyDeckView& ownerView, int deckIndex)
        : owner(ownerView), deck(deckIndex)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void updateStatus(const DustyDeckStatus& st, juce::Colour deckAcc)
    {
        if (st.lockContended)
            return;

        const bool changed = (status.loaded != st.loaded)
                          || (status.trackName != st.trackName)
                          || (status.overviewPeaks.size() != st.overviewPeaks.size())
                          || (status.phraseNorms.size() != st.phraseNorms.size())
                          || (std::abs(status.positionNorm - st.positionNorm) > 0.0004)
                          || (status.loopActive != st.loopActive)
                          || (std::abs(status.loopInNorm - st.loopInNorm) > 0.0004)
                          || (std::abs(status.loopOutNorm - st.loopOutNorm) > 0.0004)
                          || (status.cueNorms != st.cueNorms)
                          || (acc != deckAcc);
        if (!changed)
            return;

        status = st;
        acc = deckAcc;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour(owner.bgCol);
        g.fillRoundedRectangle(b, 4.0f);
        g.setColour(dragHover ? acc : owner.lineCol);
        g.drawRoundedRectangle(b.reduced(0.5f), 4.0f, dragHover ? 2.0f : 1.0f);

        if (!status.loaded || status.overviewPeaks.empty())
        {
            g.setColour(dragHover ? acc : owner.dimCol);
            g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::plain)));
            g.drawText(dragHover ? "DROP AUDIO ONTO DECK " + juce::String(deckLetter(deck))
                                 : "Drop audio from Sample Browser or click LOAD",
                       getLocalBounds().reduced(6), juce::Justification::centred, true);
            return;
        }

        const auto inner = b.reduced(4.0f, 3.0f);
        const float midY = inner.getCentreY();
        const float halfH = inner.getHeight() * 0.48f;

        // Loop region highlight
        if (status.loopActive && status.loopOutNorm > status.loopInNorm)
        {
            const float lx0 = inner.getX() + static_cast<float>(status.loopInNorm) * inner.getWidth();
            const float lx1 = inner.getX() + static_cast<float>(status.loopOutNorm) * inner.getWidth();
            g.setColour(acc.withAlpha(0.22f));
            g.fillRect(lx0, inner.getY(), juce::jmax(2.0f, lx1 - lx0), inner.getHeight());
            g.setColour(acc.withAlpha(0.85f));
            g.drawVerticalLine(static_cast<int>(lx0), inner.getY(), inner.getBottom());
            g.drawVerticalLine(static_cast<int>(lx1), inner.getY(), inner.getBottom());
        }

        // 3-band RGB filled area overview waveform (LOW: red-orange, MID: green, HIGH: cyan-blue)
        const size_t n = status.overviewPeaks.size();
        const bool hasBands = (status.overviewBands.size() == n);
        const float playX = inner.getX() + static_cast<float>(status.positionNorm) * inner.getWidth();
        const float xStep = (n > 1) ? (inner.getWidth() / static_cast<float>(n - 1)) : inner.getWidth();
        const auto lowCol  = juce::Colour(0xffff4b2b);
        const auto midCol  = juce::Colour(0xff66dd55);
        const auto highCol = juce::Colour(0xff38bdf8);

        auto buildAreaPath = [&](auto sampleFn) -> juce::Path
        {
            juce::Path path;
            if (n == 0)
                return path;
            path.startNewSubPath(inner.getX(), midY - sampleFn(0) * halfH);
            for (size_t i = 1; i < n; ++i)
                path.lineTo(inner.getX() + static_cast<float>(i) * xStep, midY - sampleFn(i) * halfH);
            for (size_t i = n; i-- > 0;)
                path.lineTo(inner.getX() + static_cast<float>(i) * xStep, midY + sampleFn(i) * halfH);
            path.closeSubPath();
            return path;
        };

        auto renderAreaPass = [&](float alphaScale)
        {
            if (hasBands)
            {
                const auto pLow  = buildAreaPath([&](size_t i) { return juce::jlimit(0.015f, 1.0f, status.overviewBands[i].low); });
                const auto pMid  = buildAreaPath([&](size_t i) { return juce::jlimit(0.012f, 1.0f, status.overviewBands[i].mid); });
                const auto pHigh = buildAreaPath([&](size_t i) { return juce::jlimit(0.008f, 1.0f, status.overviewBands[i].high); });

                g.setColour(lowCol.withAlpha(0.78f * alphaScale));
                g.fillPath(pLow);
                g.setColour(lowCol.brighter(0.20f).withAlpha(0.38f * alphaScale));
                g.strokePath(pLow, juce::PathStrokeType(0.8f));

                g.setColour(midCol.withAlpha(0.74f * alphaScale));
                g.fillPath(pMid);
                g.setColour(midCol.brighter(0.25f).withAlpha(0.40f * alphaScale));
                g.strokePath(pMid, juce::PathStrokeType(0.7f));

                g.setColour(highCol.withAlpha(0.78f * alphaScale));
                g.fillPath(pHigh);
                g.setColour(highCol.brighter(0.35f).withAlpha(0.55f * alphaScale));
                g.strokePath(pHigh, juce::PathStrokeType(0.75f));
            }
            else
            {
                const auto pMono = buildAreaPath([&](size_t i) { return juce::jlimit(0.03f, 1.0f, status.overviewPeaks[i]); });
                g.setColour(acc.withAlpha(0.82f * alphaScale));
                g.fillPath(pMono);
                g.setColour(acc.brighter(0.25f).withAlpha(0.50f * alphaScale));
                g.strokePath(pMono, juce::PathStrokeType(0.8f));
            }
        };

        // Played region (bright) on left of playhead, unplayed (dimmed) on right
        {
            juce::Graphics::ScopedSaveState ssPlayed(g);
            g.reduceClipRegion(juce::Rectangle<float>(inner.getX(), inner.getY(),
                                                      juce::jmax(0.0f, playX - inner.getX()), inner.getHeight()).toNearestInt());
            renderAreaPass(1.0f);
        }
        {
            juce::Graphics::ScopedSaveState ssUnplayed(g);
            g.reduceClipRegion(juce::Rectangle<float>(playX, inner.getY(),
                                                      juce::jmax(0.0f, inner.getRight() - playX), inner.getHeight()).toNearestInt());
            renderAreaPass(0.42f);
        }
        // Subtle center axis line
        g.setColour(juce::Colours::white.withAlpha(0.10f));
        g.drawHorizontalLine(static_cast<int>(midY), inner.getX(), inner.getRight());

        // Structural 8/16-bar phrase boundaries (Foote SSM novelty peaks)
        if (!status.phraseNorms.empty())
        {
            g.setColour(juce::Colour(0xff5ac8fa).withAlpha(0.55f));
            for (double pn : status.phraseNorms)
            {
                const float px = inner.getX() + static_cast<float>(juce::jlimit(0.0, 1.0, pn)) * inner.getWidth();
                g.drawVerticalLine(static_cast<int>(px), inner.getY(), inner.getBottom());
                g.fillRect(px - 1.5f, inner.getBottom() - 4.0f, 3.0f, 4.0f);
            }
        }

        // Hot cue flags (1..4)
        for (int c = 0; c < DustyDeckEngine::kNumHotCues; ++c)
        {
            const double cn = status.cueNorms[static_cast<size_t>(c)];
            if (cn >= 0.0)
            {
                const float cx = inner.getX() + static_cast<float>(cn) * inner.getWidth();
                g.setColour(warnColour);
                g.drawVerticalLine(static_cast<int>(cx), inner.getY(), inner.getBottom());
                g.fillRect(cx, inner.getY(), 11.0f, 10.0f);
                g.setColour(owner.bgCol);
                g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
                g.drawText(juce::String(c + 1), static_cast<int>(cx), static_cast<int>(inner.getY()), 11, 10, juce::Justification::centred, false);
            }
        }

        // Playhead
        g.setColour(owner.textCol);
        g.drawVerticalLine(static_cast<int>(playX), inner.getY(), inner.getBottom());

        // Time readout
        g.setColour(owner.textCol.withAlpha(0.82f));
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.drawText(DustyDeckView::formatTime(status.positionSeconds) + " / " + DustyDeckView::formatTime(status.durationSeconds),
                   getLocalBounds().reduced(6, 2), juce::Justification::bottomRight, false);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (status.loaded && getWidth() > 8)
        {
            const double norm = static_cast<double>(e.x - 4) / static_cast<double>(getWidth() - 8);
            owner.engine.getDustyDeck().seekNormalized(deck, norm);
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        mouseDown(e);
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        for (const auto& f : files)
            if (isDjAudioFile(f))
                return true;
        return false;
    }

    void fileDragEnter(const juce::StringArray& files, int, int) override
    {
        dragHover = isInterestedInFileDrag(files);
        repaint();
    }

    void fileDragExit(const juce::StringArray&) override
    {
        dragHover = false;
        repaint();
    }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        dragHover = false;
        repaint();
        for (const auto& f : files)
        {
            if (isDjAudioFile(f))
            {
                owner.loadTrackForDeck(deck, juce::File(f));
                return;
            }
        }
    }

    bool isInterestedInDragSource(const SourceDetails& details) override
    {
        const auto p = extractDustySamplePath(details.description);
        return p.isNotEmpty() && isDjAudioFile(p);
    }

    void itemDragEnter(const SourceDetails&) override { dragHover = true; repaint(); }
    void itemDragExit(const SourceDetails&) override { dragHover = false; repaint(); }
    void itemDropped(const SourceDetails& details) override
    {
        dragHover = false;
        repaint();
        const auto p = extractDustySamplePath(details.description);
        if (p.isNotEmpty() && isDjAudioFile(p))
            owner.loadTrackForDeck(deck, juce::File(p));
    }

private:
    DustyDeckView& owner;
    int deck = 0;
    bool dragHover = false;
    DustyDeckStatus status;
    juce::Colour acc { 0xff00c896 };
};

//==============================================================================
//==============================================================================
// Compact per-deck Beat Repeat slip-roll module (HOLD momentary or LATCH toggle)
class BeatRepeatModule final : public juce::Component
{
public:
    BeatRepeatModule(DustyDeckEngine& djEngine, int deckIdx)
        : dj(djEngine), deck(deckIdx)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void setTheme(juce::Colour raised, juce::Colour line, juce::Colour txt, juce::Colour dim, juce::Colour acc)
    {
        raisedCol = raised;
        lineCol = line;
        textCol = txt;
        dimCol = dim;
        accCol = acc;
        repaint();
    }

    void syncFromEngine()
    {
        const bool act = dj.isBeatRepeatActive(deck);
        const int dv = dj.getBeatRepeatDiv(deck);
        const bool lt = dj.isBeatRepeatLatch(deck);
        if (act != lastActive || dv != lastDiv || lt != lastLatch)
        {
            lastActive = act;
            lastDiv = dv;
            lastLatch = lt;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour(raisedCol.darker(0.32f));
        g.fillRoundedRectangle(b, 4.0f);
        g.setColour(lineCol);
        g.drawRoundedRectangle(b.reduced(0.5f), 4.0f, 1.0f);

        auto area = getLocalBounds().reduced(3, 2);
        auto hdr = area.removeFromTop(14);
        g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
        g.setColour(lastActive ? accCol : dimCol);
        g.drawText("BEAT REPEAT", hdr.withTrimmedRight(38), juce::Justification::centredLeft, false);

        latchBounds = hdr.removeFromRight(36).toFloat();
        g.setColour(lastLatch ? accCol : raisedCol);
        g.fillRoundedRectangle(latchBounds, 3.0f);
        g.setColour(lastLatch ? juce::Colour(0xff0d1014) : textCol);
        g.setFont(juce::Font(juce::FontOptions(7.5f, juce::Font::bold)));
        g.drawText(lastLatch ? "LATCH" : "HOLD", latchBounds.toNearestInt(), juce::Justification::centred, false);

        area.removeFromTop(2);
        static const char* kLabels[6] = { "1", "1/2", "1/4", "1/8", "1/16", "1/32" };
        const int cols = 3, rows = 2;
        const int gap = 2;
        const int cw = juce::jmax(10, (area.getWidth() - gap * (cols - 1)) / cols);
        const int ch = juce::jmax(10, (area.getHeight() - gap * (rows - 1)) / rows);

        for (int i = 0; i < 6; ++i)
        {
            const int r = i / cols;
            const int c = i % cols;
            padBounds[static_cast<size_t>(i)] = juce::Rectangle<float>(
                static_cast<float>(area.getX() + c * (cw + gap)),
                static_cast<float>(area.getY() + r * (ch + gap)),
                static_cast<float>(cw),
                static_cast<float>(ch));
            const auto& pb = padBounds[static_cast<size_t>(i)];
            const bool isLit = (lastActive && lastDiv == i);
            const bool isSel = (lastDiv == i);
            g.setColour(isLit ? accCol : (isSel ? raisedCol.brighter(0.14f) : raisedCol));
            g.fillRoundedRectangle(pb, 3.0f);
            g.setColour(isLit ? accCol.brighter(0.3f) : (isSel ? accCol.withAlpha(0.65f) : lineCol));
            g.drawRoundedRectangle(pb.reduced(0.5f), 3.0f, 1.0f);
            g.setColour(isLit ? juce::Colour(0xff0d1014) : textCol);
            g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
            g.drawText(kLabels[i], pb.toNearestInt(), juce::Justification::centred, false);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto pos = e.position;
        if (latchBounds.contains(pos))
        {
            const bool next = !dj.isBeatRepeatLatch(deck);
            dj.setBeatRepeatLatch(deck, next);
            if (!next)
                dj.setBeatRepeatActive(deck, false);
            syncFromEngine();
            return;
        }
        const int hit = padAt(pos);
        if (hit < 0)
            return;
        if (dj.isBeatRepeatLatch(deck))
        {
            if (dj.isBeatRepeatActive(deck) && dj.getBeatRepeatDiv(deck) == hit)
                dj.setBeatRepeatActive(deck, false);
            else
            {
                dj.setBeatRepeatDiv(deck, hit);
                dj.setBeatRepeatActive(deck, true);
            }
        }
        else
        {
            dj.setBeatRepeatDiv(deck, hit);
            dj.setBeatRepeatActive(deck, true);
            holdingPad = hit;
        }
        syncFromEngine();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (holdingPad < 0 || dj.isBeatRepeatLatch(deck))
            return;
        const int hit = padAt(e.position);
        if (hit >= 0 && hit != holdingPad)
        {
            holdingPad = hit;
            dj.setBeatRepeatDiv(deck, hit);
            dj.setBeatRepeatActive(deck, true);
            syncFromEngine();
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (holdingPad >= 0 && !dj.isBeatRepeatLatch(deck))
        {
            holdingPad = -1;
            dj.setBeatRepeatActive(deck, false);
            syncFromEngine();
        }
    }

private:
    int padAt(juce::Point<float> p) const
    {
        for (int i = 0; i < 6; ++i)
            if (padBounds[static_cast<size_t>(i)].contains(p))
                return i;
        return -1;
    }

    DustyDeckEngine& dj;
    int deck = 0;
    int holdingPad = -1;
    bool lastActive = false;
    int lastDiv = 2;
    bool lastLatch = false;
    juce::Rectangle<float> latchBounds;
    std::array<juce::Rectangle<float>, 6> padBounds {};
    juce::Colour raisedCol { 0xff1c212b };
    juce::Colour lineCol { 0xff2b3340 };
    juce::Colour textCol { 0xffe6edf3 };
    juce::Colour dimCol { 0xff8a94a6 };
    juce::Colour accCol { 0xff66dd55 };
};

struct DustyDeckView::DeckCard : public juce::Component
{
    int index = 0;
    DustyDeckView& owner;

    juce::Label badgeLabel;
    juce::Label trackLabel;
    juce::Label bpmLabel;
    juce::TextButton bpmHalfBtn { "/2" };
    juce::TextButton bpmDblBtn  { "x2" };
    juce::TextButton gridBtn    { "GRID" };
    struct IconHeaderBtn final : public juce::TextButton
    {
        enum Kind { Hp, Master, Load };
        Kind kind;
        explicit IconHeaderBtn(Kind k, const juce::String& name) : juce::TextButton(name), kind(k) {}

        void paintButton(juce::Graphics& g, bool highlighted, bool down) override
        {
            const auto b = getLocalBounds().toFloat();
            auto bg = findColour(juce::TextButton::buttonColourId);
            if (down) bg = bg.darker(0.15f);
            else if (highlighted) bg = bg.brighter(0.12f);
            const auto fg = findColour(juce::TextButton::textColourOffId);

            g.setColour(bg);
            g.fillRoundedRectangle(b, 4.0f);
            g.setColour(fg.withAlpha(0.24f));
            g.drawRoundedRectangle(b.reduced(0.5f), 4.0f, 1.0f);

            const float cx = b.getCentreX();
            const float cy = b.getCentreY();
            g.setColour(fg);

            if (kind == Hp)
            {
                // Headphones headband arc + L/R earcups
                juce::Path band;
                band.addCentredArc(cx, cy + 0.5f, 6.2f, 6.2f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
                g.strokePath(band, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.fillRoundedRectangle(cx - 7.8f, cy - 0.5f, 3.4f, 6.8f, 1.4f);
                g.fillRoundedRectangle(cx + 4.4f, cy - 0.5f, 3.4f, 6.8f, 1.4f);
            }
            else if (kind == Master)
            {
                // 3-point Master Crown symbol
                juce::Path crown;
                crown.startNewSubPath(cx - 7.2f, cy + 4.0f);
                crown.lineTo(cx - 7.2f, cy - 3.5f);
                crown.lineTo(cx - 3.2f, cy + 0.2f);
                crown.lineTo(cx, cy - 5.5f);
                crown.lineTo(cx + 3.2f, cy + 0.2f);
                crown.lineTo(cx + 7.2f, cy - 3.5f);
                crown.lineTo(cx + 7.2f, cy + 4.0f);
                crown.closeSubPath();
                g.fillPath(crown);
                g.fillRoundedRectangle(cx - 7.2f, cy + 5.0f, 14.4f, 1.8f, 0.8f);
            }
            else
            {
                // Folder + upward load arrow symbol
                g.fillRoundedRectangle(cx - 7.2f, cy - 2.2f, 14.4f, 8.2f, 1.5f);
                g.fillRoundedRectangle(cx - 7.2f, cy - 4.8f, 6.0f, 3.4f, 1.0f);
                g.setColour(bg);
                g.fillRect(cx - 1.1f, cy - 0.2f, 2.2f, 4.6f);
                juce::Path arrow;
                arrow.addTriangle(cx, cy - 2.0f, cx - 3.6f, cy + 1.4f, cx + 3.6f, cy + 1.4f);
                g.fillPath(arrow);
            }
        }
    };

    IconHeaderBtn hpBtn     { IconHeaderBtn::Hp,     "HP"   };
    IconHeaderBtn masterBtn { IconHeaderBtn::Master, "MST"  };
    IconHeaderBtn loadBtn   { IconHeaderBtn::Load,   "LOAD" };
    juce::TextButton ejectBtn  { "X" };

    std::unique_ptr<WaveformDropZone> waveform;
    std::unique_ptr<PlatterWidget> platter;

    struct IconTransportBtn final : public juce::TextButton
    {
        enum Kind { Play, Cue, Sync };
        Kind kind;
        bool active = false;
        explicit IconTransportBtn(Kind k, const juce::String& name) : juce::TextButton(name), kind(k) {}

        void paintButton(juce::Graphics& g, bool highlighted, bool down) override
        {
            const auto b = getLocalBounds().toFloat();
            auto bg = findColour(juce::TextButton::buttonColourId);
            if (down) bg = bg.darker(0.15f);
            else if (highlighted) bg = bg.brighter(0.12f);
            const auto fg = findColour(juce::TextButton::textColourOffId);

            g.setColour(bg);
            g.fillRoundedRectangle(b, 4.0f);
            g.setColour(fg.withAlpha(0.22f));
            g.drawRoundedRectangle(b.reduced(0.5f), 4.0f, 1.0f);

            const float cx = b.getCentreX();
            const float cy = b.getCentreY();
            g.setColour(fg);
            if (kind == Play)
            {
                if (active)
                {
                    // Solid STOP square
                    g.fillRoundedRectangle(cx - 6.0f, cy - 6.0f, 12.0f, 12.0f, 1.5f);
                }
                else
                {
                    // Solid PLAY triangle
                    juce::Path p;
                    p.addTriangle(cx - 5.0f, cy - 7.0f, cx - 5.0f, cy + 7.0f, cx + 7.5f, cy);
                    g.fillPath(p);
                }
            }
            else if (kind == Cue)
            {
                // Cue bar + return triangle
                g.fillRect(cx - 7.5f, cy - 6.0f, 2.5f, 12.0f);
                juce::Path p;
                p.addTriangle(cx + 6.5f, cy - 6.0f, cx + 6.5f, cy + 6.0f, cx - 3.5f, cy);
                g.fillPath(p);
            }
            else
            {
                // Opposing horizontal sync arrows
                juce::Path p1, p2;
                p1.addTriangle(cx + 7.5f, cy - 3.5f, cx + 2.5f, cy - 7.0f, cx + 2.5f, cy);
                p2.addTriangle(cx - 7.5f, cy + 3.5f, cx - 2.5f, cy, cx - 2.5f, cy + 7.0f);
                g.fillRect(cx - 7.5f, cy - 4.5f, 11.0f, 2.0f);
                g.fillPath(p1);
                g.fillRect(cx - 3.5f, cy + 2.5f, 11.0f, 2.0f);
                g.fillPath(p2);
            }
        }
    };

    IconTransportBtn playBtn { IconTransportBtn::Play, "PLAY" };
    IconTransportBtn cueBtn  { IconTransportBtn::Cue,  "CUE"  };
    IconTransportBtn syncBtn { IconTransportBtn::Sync, "SYNC" };
    juce::TextButton nudgeMinus { "<" };
    juce::TextButton nudgePlus  { ">" };
    juce::Slider tempoSlider;
    juce::Label tempoLabel { {}, "TEMPO" };
    juce::ComboBox stretchBox;

    std::array<juce::TextButton, DustyDeckEngine::kNumHotCues> hotCueBtns;
    juce::TextButton clearCuesBtn { "CLR" };

    juce::TextButton loopInBtn   { "IN" };
    juce::TextButton loopOutBtn  { "OUT" };
    juce::TextButton loopToggle  { "LOOP" };
    std::array<juce::TextButton, 5> autoLoopBtns;
    const double autoLoopVals[5] = { 2.0, 4.0, 8.0, 16.0, 32.0 };

    struct MiniIconBtn final : public juce::TextButton
    {
        enum Icon { Dir, Up, Refresh, Analyze, Prev, Next, Load };
        Icon icon;
        explicit MiniIconBtn(Icon i, const juce::String& name) : juce::TextButton(name), icon(i) {}

        void paintButton(juce::Graphics& g, bool highlighted, bool down) override
        {
            const auto b = getLocalBounds().toFloat();
            auto bg = findColour(juce::TextButton::buttonColourId);
            if (down) bg = bg.darker(0.18f);
            else if (highlighted) bg = bg.brighter(0.14f);
            const auto fg = findColour(juce::TextButton::textColourOffId);
            g.setColour(bg);
            g.fillRoundedRectangle(b, 3.0f);
            g.setColour(fg.withAlpha(0.20f));
            g.drawRoundedRectangle(b.reduced(0.5f), 3.0f, 0.8f);

            const float cx = b.getCentreX();
            const float cy = b.getCentreY();
            g.setColour(fg);
            if (icon == Dir)
            {
                g.fillRoundedRectangle(cx - 5.0f, cy - 1.5f, 10.0f, 5.5f, 1.0f);
                g.fillRoundedRectangle(cx - 5.0f, cy - 3.6f, 4.4f, 2.5f, 0.8f);
            }
            else if (icon == Up)
            {
                juce::Path p;
                p.addTriangle(cx, cy - 4.0f, cx - 4.2f, cy + 1.0f, cx + 4.2f, cy + 1.0f);
                g.fillPath(p);
                g.fillRect(cx - 1.2f, cy + 0.5f, 2.4f, 3.6f);
            }
            else if (icon == Refresh)
            {
                juce::Path arc;
                arc.addCentredArc(cx, cy, 3.8f, 3.8f, 0.0f, 0.5f, juce::MathConstants<float>::twoPi - 0.5f, true);
                g.strokePath(arc, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                juce::Path head;
                head.addTriangle(cx + 4.4f, cy - 1.4f, cx + 1.4f, cy - 3.8f, cx + 2.6f, cy + 0.2f);
                g.fillPath(head);
            }
            else if (icon == Analyze)
            {
                // Pulse / BPM analysis bars
                g.fillRect(cx - 4.6f, cy + 0.5f, 1.8f, 3.5f);
                g.fillRect(cx - 1.9f, cy - 3.8f, 1.8f, 7.8f);
                g.fillRect(cx + 0.8f, cy - 1.5f, 1.8f, 5.5f);
                g.fillRect(cx + 3.5f, cy - 4.2f, 1.8f, 8.2f);
            }
            else if (icon == Prev)
            {
                juce::Path p;
                p.addTriangle(cx, cy - 3.0f, cx - 4.0f, cy + 2.5f, cx + 4.0f, cy + 2.5f);
                g.fillPath(p);
            }
            else if (icon == Next)
            {
                juce::Path p;
                p.addTriangle(cx, cy + 3.0f, cx - 4.0f, cy - 2.5f, cx + 4.0f, cy - 2.5f);
                g.fillPath(p);
            }
            else // Load
            {
                juce::Path p;
                p.addTriangle(cx + 4.2f, cy, cx - 1.2f, cy - 3.8f, cx - 1.2f, cy + 3.8f);
                g.fillPath(p);
                g.fillRect(cx - 4.6f, cy - 1.1f, 3.8f, 2.2f);
            }
        }
    };

    struct DeckTrackBrowser final : public juce::Component,
                                    private juce::ListBoxModel
    {
        struct SharedCache
        {
            juce::CriticalSection lock;
            std::map<juce::String, double> bpmByPath;
        };
        static SharedCache& getCache()
        {
            static SharedCache cache;
            return cache;
        }

        DustyDeckView& owner;
        int deckIndex = 0;
        juce::File currentDir;
        juce::Array<juce::File> entries;
        juce::ListBox list { "deckBrowser", this };
        MiniIconBtn dirBtn     { MiniIconBtn::Dir,     "DIR" };
        MiniIconBtn upBtn      { MiniIconBtn::Up,      "UP" };
        MiniIconBtn refreshBtn { MiniIconBtn::Refresh, "REF" };
        MiniIconBtn analyzeBtn { MiniIconBtn::Analyze, "ANL" };
        MiniIconBtn prevBtn    { MiniIconBtn::Prev,    "PRV" };
        MiniIconBtn nextBtn    { MiniIconBtn::Next,    "NXT" };
        MiniIconBtn loadBtn    { MiniIconBtn::Load,    "LD" };
        juce::Label pathLbl;
        std::unique_ptr<juce::FileChooser> chooser;
        std::atomic<bool> analyzing { false };
        std::atomic<int> analyzedDone { 0 };
        std::atomic<int> analyzedTotal { 0 };
        juce::Colour bgCol { 0xff111318 }, raisedCol { 0xff1e222a }, lineCol { 0xff303642 };
        juce::Colour textCol { 0xffe6e9ef }, dimCol { 0xff8a94a6 }, accCol { 0xff66dd55 };

        DeckTrackBrowser(DustyDeckView& o, int idx) : owner(o), deckIndex(idx)
        {
            const auto saved = owner.engine.getSampleBrowseDirectory();
            if (saved.isNotEmpty() && juce::File(saved).isDirectory())
                currentDir = juce::File(saved);
            else
                currentDir = juce::File::getSpecialLocation(juce::File::userMusicDirectory);

            list.setRowHeight(17);
            list.setOutlineThickness(0);
            addAndMakeVisible(list);

            pathLbl.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::plain)));
            pathLbl.setJustificationType(juce::Justification::centredLeft);
            addAndMakeVisible(pathLbl);

            dirBtn.setTooltip("Choose folder for this deck browser");
            dirBtn.onClick = [this]
            {
                chooser = std::make_unique<juce::FileChooser>("Select Track Folder", currentDir);
                juce::Component::SafePointer<DeckTrackBrowser> safe(this);
                chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                     [safe](const juce::FileChooser& fc)
                {
                    if (safe == nullptr) return;
                    const auto f = fc.getResult();
                    if (f.isDirectory()) { safe->currentDir = f; safe->rescan(); }
                });
            };
            upBtn.setTooltip("Parent folder");
            upBtn.onClick = [this] { currentDir = currentDir.getParentDirectory(); rescan(); };
            refreshBtn.setTooltip("Refresh folder");
            refreshBtn.onClick = [this] { rescan(); };
            analyzeBtn.setTooltip("Analyze BPM for every audio track in this folder");
            analyzeBtn.onClick = [this] { startAnalyzeAll(); };
            prevBtn.setTooltip("Previous track (MIDI: Browser Up)");
            prevBtn.onClick = [this] { moveSelection(-1); };
            nextBtn.setTooltip("Next track (MIDI: Browser Down)");
            nextBtn.onClick = [this] { moveSelection(1); };
            loadBtn.setTooltip("Load selected track onto this deck (MIDI: Browser Load)");
            loadBtn.onClick = [this] { loadSelected(); };

            for (auto* b : { &dirBtn, &upBtn, &refreshBtn, &analyzeBtn, &prevBtn, &nextBtn, &loadBtn })
                addAndMakeVisible(*b);

            rescan();
        }

        void applyTheme(juce::Colour bg, juce::Colour raised, juce::Colour line,
                        juce::Colour txt, juce::Colour dim, juce::Colour acc)
        {
            bgCol = bg; raisedCol = raised; lineCol = line;
            textCol = txt; dimCol = dim; accCol = acc;
            list.setColour(juce::ListBox::backgroundColourId, bgCol);
            list.setColour(juce::ListBox::outlineColourId, lineCol);
            pathLbl.setColour(juce::Label::textColourId, dimCol);
            for (auto* b : { &dirBtn, &upBtn, &refreshBtn, &analyzeBtn, &prevBtn, &nextBtn, &loadBtn })
            {
                b->setColour(juce::TextButton::buttonColourId, raisedCol);
                b->setColour(juce::TextButton::textColourOffId, (b == &analyzeBtn || b == &loadBtn) ? accCol : textCol);
            }
            list.repaint();
            repaint();
        }

        void rescan()
        {
            entries.clear();
            if (currentDir.isDirectory())
            {
                juce::Array<juce::File> dirs;
                currentDir.findChildFiles(dirs, juce::File::findDirectories, false);
                dirs.sort();
                entries.addArray(dirs);

                juce::Array<juce::File> files;
                currentDir.findChildFiles(files, juce::File::findFiles, false);
                files.sort();
                for (const auto& f : files)
                    if (isDjAudioFile(f.getFullPathName()))
                        entries.add(f);
            }
            pathLbl.setText(currentDir.getFileName(), juce::dontSendNotification);
            list.updateContent();
            if (!entries.isEmpty())
                list.selectRow(0, false, true);
        }

        void moveSelection(int delta)
        {
            const int n = entries.size();
            if (n <= 0) return;
            int row = list.getSelectedRow();
            if (row < 0) row = 0;
            row = juce::jlimit(0, n - 1, row + delta);
            list.selectRow(row, false, true);
            list.scrollToEnsureRowIsOnscreen(row);
        }

        void scrollNormalized(float norm)
        {
            const int n = entries.size();
            if (n <= 0) return;
            const int row = juce::jlimit(0, n - 1, static_cast<int>(std::round(norm * static_cast<float>(n - 1))));
            list.selectRow(row, false, true);
            list.scrollToEnsureRowIsOnscreen(row);
        }

        void loadSelected()
        {
            const int row = list.getSelectedRow();
            if (row < 0 || row >= entries.size()) return;
            const auto f = entries[row];
            if (f.isDirectory())
            {
                currentDir = f;
                rescan();
            }
            else if (isDjAudioFile(f.getFullPathName()))
            {
                owner.loadTrackForDeck(deckIndex, f);
            }
        }

        void startAnalyzeAll()
        {
            if (analyzing.load(std::memory_order_relaxed)) return;
            juce::Array<juce::File> todo;
            for (const auto& f : entries)
                if (!f.isDirectory() && isDjAudioFile(f.getFullPathName()))
                    todo.add(f);
            if (todo.isEmpty()) return;

            analyzing.store(true, std::memory_order_relaxed);
            analyzedDone.store(0, std::memory_order_relaxed);
            analyzedTotal.store(todo.size(), std::memory_order_relaxed);

            juce::Component::SafePointer<DeckTrackBrowser> safe(this);
            std::thread([safe, todo]() mutable
            {
                int done = 0;
                for (const auto& f : todo)
                {
                    if (safe == nullptr) return;
                    const auto key = f.getFullPathName();
                    bool cached = false;
                    {
                        const juce::ScopedLock sl(getCache().lock);
                        cached = (getCache().bpmByPath.find(key) != getCache().bpmByPath.end());
                    }
                    if (!cached)
                    {
                        const double bpm = DustyDeckEngine::analyzeFileBpm(f);
                        if (bpm > 20.0)
                        {
                            const juce::ScopedLock sl(getCache().lock);
                            getCache().bpmByPath[key] = bpm;
                        }
                    }
                    ++done;
                    if (safe != nullptr)
                    {
                        safe->analyzedDone.store(done, std::memory_order_relaxed);
                        juce::MessageManager::callAsync([safe, done, total = todo.size()]
                        {
                            if (safe == nullptr) return;
                            safe->pathLbl.setText("BPM " + juce::String(done) + "/" + juce::String(total), juce::dontSendNotification);
                            safe->list.repaint();
                        });
                    }
                }
                juce::MessageManager::callAsync([safe]
                {
                    if (safe == nullptr) return;
                    safe->analyzing.store(false, std::memory_order_relaxed);
                    safe->pathLbl.setText(safe->currentDir.getFileName(), juce::dontSendNotification);
                    safe->list.repaint();
                });
            }).detach();
        }

        int getNumRows() override { return entries.size(); }

        void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override
        {
            if (row < 0 || row >= entries.size()) return;
            const auto& f = entries[row];
            if (selected)
            {
                g.setColour(accCol.withAlpha(0.24f));
                g.fillRect(0, 0, w, h);
                g.setColour(accCol);
                g.fillRect(0, 0, 2, h);
            }
            const bool isDir = f.isDirectory();
            juce::String name = isDir ? ("[DIR] " + f.getFileName()) : f.getFileNameWithoutExtension();
            g.setColour(isDir ? dimCol : (selected ? textCol : textCol.withAlpha(0.86f)));
            g.setFont(juce::Font(juce::FontOptions(9.5f, isDir ? juce::Font::bold : juce::Font::plain)));

            int rightReserve = 6;
            if (!isDir)
            {
                double bpm = 0.0;
                {
                    const juce::ScopedLock sl(getCache().lock);
                    const auto it = getCache().bpmByPath.find(f.getFullPathName());
                    if (it != getCache().bpmByPath.end()) bpm = it->second;
                }
                if (bpm > 20.0)
                {
                    g.setColour(accCol.withAlpha(0.95f));
                    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
                    g.drawText(juce::String(bpm, 1), w - 42, 0, 38, h, juce::Justification::centredRight, false);
                    rightReserve = 46;
                }
            }
            g.setColour(isDir ? dimCol : (selected ? textCol : textCol.withAlpha(0.88f)));
            g.setFont(juce::Font(juce::FontOptions(9.5f, isDir ? juce::Font::bold : juce::Font::plain)));
            g.drawText(name, 5, 0, juce::jmax(20, w - rightReserve - 5), h, juce::Justification::centredLeft, true);
        }

        void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override
        {
            if (row < 0 || row >= entries.size()) return;
            list.selectRow(row, false, true);
            loadSelected();
        }

        void returnKeyPressed(int) override { loadSelected(); }

        void paint(juce::Graphics& g) override
        {
            const auto b = getLocalBounds().toFloat();
            g.setColour(bgCol);
            g.fillRoundedRectangle(b, 4.0f);
            g.setColour(lineCol);
            g.drawRoundedRectangle(b.reduced(0.5f), 4.0f, 0.9f);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced(2, 2);
            auto bar = r.removeFromTop(18);
            const int bw = 20;
            dirBtn.setBounds(bar.removeFromLeft(bw)); bar.removeFromLeft(2);
            upBtn.setBounds(bar.removeFromLeft(bw)); bar.removeFromLeft(2);
            refreshBtn.setBounds(bar.removeFromLeft(bw)); bar.removeFromLeft(2);
            analyzeBtn.setBounds(bar.removeFromLeft(22)); bar.removeFromLeft(4);
            loadBtn.setBounds(bar.removeFromRight(bw)); bar.removeFromRight(2);
            nextBtn.setBounds(bar.removeFromRight(bw)); bar.removeFromRight(2);
            prevBtn.setBounds(bar.removeFromRight(bw)); bar.removeFromRight(4);
            pathLbl.setBounds(bar);
            r.removeFromTop(2);
            list.setBounds(r);
        }
    };

    std::unique_ptr<DeckTrackBrowser> trackBrowser;
    juce::Label fxLabel { {}, "FX" };
    juce::Slider dlySlider, revSlider, gritSlider;
    juce::Label dlyLbl { {}, "DLY" }, revLbl { {}, "REV" }, gritLbl { {}, "GRIT" };
    juce::TextButton dlyDivBtn  { "3/4" };
    juce::TextButton revSizeBtn { "M" };
    juce::TextButton gritModeBtn { "MID" };
    std::unique_ptr<BeatRepeatModule> beatRepeatMod;

    DeckCard(DustyDeckView& o, int idx) : index(idx), owner(o)
    {
        auto& dj = owner.engine.getDustyDeck();

        badgeLabel.setText(deckLetter(idx), juce::dontSendNotification);
        badgeLabel.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        badgeLabel.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(badgeLabel);

        trackLabel.setText("Empty Deck", juce::dontSendNotification);
        trackLabel.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
        trackLabel.setMinimumHorizontalScale(0.75f);
        addAndMakeVisible(trackLabel);

        bpmLabel.setText("120.0 BPM", juce::dontSendNotification);
        bpmLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        bpmLabel.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(bpmLabel);

        hpBtn.setTooltip("Headphone-only send (routes exclusively to selected Headphone channel, not Master)");
        bpmHalfBtn.setTooltip("Halve detected BPM (fix double-time detection)");
        bpmHalfBtn.onClick = [this] { owner.engine.getDustyDeck().scaleBpm(index, 0.5); };
        addAndMakeVisible(bpmHalfBtn);

        bpmDblBtn.setTooltip("Double detected BPM (fix half-time detection)");
        bpmDblBtn.onClick = [this] { owner.engine.getDustyDeck().scaleBpm(index, 2.0); };
        addAndMakeVisible(bpmDblBtn);

        gridBtn.setTooltip("Set beat-grid downbeat right at the current playhead");
        gridBtn.onClick = [this] { owner.engine.getDustyDeck().setBeatGridToPlayhead(index); };
        addAndMakeVisible(gridBtn);

        hpBtn.setClickingTogglesState(true);
        hpBtn.onClick = [this] { owner.engine.getDustyDeck().setPfl(index, hpBtn.getToggleState()); };
        addAndMakeVisible(hpBtn);

        masterBtn.setTooltip("Master Deck switch (ON/OFF): when ON, every other deck automatically syncs to this deck's BPM");
        masterBtn.setClickingTogglesState(false);
        masterBtn.onClick = [this] { owner.engine.getDustyDeck().toggleMasterDeck(index); };
        addAndMakeVisible(masterBtn);

        loadBtn.setTooltip("Load audio file onto Deck " + juce::String(deckLetter(idx)));
        loadBtn.onClick = [this] { owner.openChooserForDeck(index); };
        addAndMakeVisible(loadBtn);

        ejectBtn.setTooltip("Eject track");
        ejectBtn.onClick = [this] { owner.engine.getDustyDeck().ejectTrack(index); };
        addAndMakeVisible(ejectBtn);

        waveform = std::make_unique<WaveformDropZone>(owner, index);
        addAndMakeVisible(*waveform);

        platter = std::make_unique<PlatterWidget>();
        addAndMakeVisible(*platter);

        playBtn.onClick = [this] { owner.engine.getDustyDeck().togglePlay(index); };
        addAndMakeVisible(playBtn);

        cueBtn.onClick = [this] { owner.engine.getDustyDeck().triggerMainCue(index); };
        addAndMakeVisible(cueBtn);

        syncBtn.setTooltip("Sync tempo to Master Deck (or Studio BPM)");
        syncBtn.onClick = [this] { owner.engine.getDustyDeck().syncDeckToMaster(index, owner.engine.getTempo()); };
        addAndMakeVisible(syncBtn);

        nudgeMinus.setTooltip("Nudge slower while held");
        nudgeMinus.onStateChange = [this]
        {
            owner.engine.getDustyDeck().setNudge(index, nudgeMinus.isDown() ? -1.0f : 0.0f);
        };
        addAndMakeVisible(nudgeMinus);

        nudgePlus.setTooltip("Nudge faster while held");
        nudgePlus.onStateChange = [this]
        {
            owner.engine.getDustyDeck().setNudge(index, nudgePlus.isDown() ? 1.0f : 0.0f);
        };
        addAndMakeVisible(nudgePlus);

        tempoSlider.setSliderStyle(juce::Slider::LinearVertical);
        tempoSlider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 52, 16);
        tempoSlider.setTooltip("Pitch / tempo fader (-50% to +50%). Double-click to reset to 0.0%.");
        tempoSlider.setRange(0.50, 1.50, 0.001);
        tempoSlider.setValue(1.0, juce::dontSendNotification);
        tempoSlider.setDoubleClickReturnValue(true, 1.0);
        tempoSlider.textFromValueFunction = [](double v)
        {
            const double pct = (v - 1.0) * 100.0;
            return (pct >= 0.0 ? "+" : "") + juce::String(pct, 1) + "%";
        };
        tempoSlider.onValueChange = [this]
        {
            owner.engine.getDustyDeck().setTempoRatio(index, static_cast<float>(tempoSlider.getValue()));
        };
        addAndMakeVisible(tempoSlider);

        tempoLabel.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        tempoLabel.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(tempoLabel);

        stretchBox.addItem("OFF", 1);
        stretchBox.addItem("PAUL", 2);
        stretchBox.addItem("WSOLA", 3);
        stretchBox.addItem("PAUL+", 4);
        stretchBox.addItem("GRAIN", 5);
        stretchBox.addItem("ESOLA", 6);
        stretchBox.setSelectedId(1, juce::dontSendNotification);
        stretchBox.setTooltip("Keylock / Time-stretch algorithm (FKS StretchAlgos)");
        stretchBox.onChange = [this]
        {
            owner.engine.getDustyDeck().setStretchMode(index, stretchBox.getSelectedId() - 1);
        };
        addAndMakeVisible(stretchBox);

        for (int c = 0; c < DustyDeckEngine::kNumHotCues; ++c)
        {
            auto& b = hotCueBtns[static_cast<size_t>(c)];
            b.setButtonText("C" + juce::String(c + 1));
            b.setTooltip("Click: set/jump hot cue " + juce::String(c + 1));
            b.onClick = [this, c] { owner.engine.getDustyDeck().triggerHotCue(index, c); };
            addAndMakeVisible(b);
        }
        clearCuesBtn.setTooltip("Clear all hot cues on this deck");
        clearCuesBtn.onClick = [this] { owner.engine.getDustyDeck().clearAllHotCues(index); };
        addAndMakeVisible(clearCuesBtn);

        loopInBtn.onClick = [this] { owner.engine.getDustyDeck().setLoopIn(index); };
        loopOutBtn.onClick = [this] { owner.engine.getDustyDeck().setLoopOut(index); };
        loopToggle.onClick = [this] { owner.engine.getDustyDeck().toggleLoop(index); };
        addAndMakeVisible(loopInBtn);
        addAndMakeVisible(loopOutBtn);
        addAndMakeVisible(loopToggle);

        const char* loopLabels[5] = { "2", "4", "8", "16", "32" };
        for (size_t i = 0; i < 5; ++i)
        {
            auto& b = autoLoopBtns[i];
            b.setButtonText(loopLabels[i]);
            b.onClick = [this, i] { owner.engine.getDustyDeck().setAutoLoopBeats(index, autoLoopVals[i]); };
            addAndMakeVisible(b);
        }

        fxLabel.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        addAndMakeVisible(fxLabel);

        auto setupFx = [this](juce::Slider& s, juce::Label& l, double minV, double maxV, double defV, std::function<void(float)> fn)
        {
            s.setRange(minV, maxV, 0.01);
            s.setValue(defV, juce::dontSendNotification);
            s.setDoubleClickReturnValue(true, defV);
            s.onValueChange = [sPtr = &s, fn] { fn(static_cast<float>(sPtr->getValue())); };
            addAndMakeVisible(s);
            l.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            l.setJustificationType(juce::Justification::centred);
            addAndMakeVisible(l);
        };

        setupFx(dlySlider, dlyLbl, 0.0, 1.0, 0.0, [&dj, idx](float v) { dj.setDelayMix(idx, v); });
        setupFx(revSlider, revLbl, 0.0, 1.0, 0.0, [&dj, idx](float v) { dj.setReverbMix(idx, v); });
        setupFx(gritSlider, gritLbl, 0.0, 1.0, 0.0, [&dj, idx](float v) { dj.setGritMix(idx, v); });

        beatRepeatMod = std::make_unique<BeatRepeatModule>(dj, idx);
        addAndMakeVisible(*beatRepeatMod);

        trackBrowser = std::make_unique<DeckTrackBrowser>(owner, idx);
        addAndMakeVisible(*trackBrowser);

        auto setupCycleBtn = [this](juce::TextButton& b, const juce::String& tip, std::function<void()> fn)
        {
            b.setTooltip(tip);
            b.onClick = fn;
            addAndMakeVisible(b);
        };
        setupCycleBtn(dlyDivBtn, "Delay beat division (1/4, 3/8, 1/2, 3/4, 1)", [this, &dj, idx]
        {
            static const char* labels[5] = { "1/4", "3/8", "1/2", "3/4", "1" };
            const int next = (dj.getDelayDiv(idx) + 1) % 5;
            dj.setDelayDiv(idx, next);
            dlyDivBtn.setButtonText(labels[next]);
        });
        setupCycleBtn(revSizeBtn, "Reverb decay size (S / M / L)", [this, &dj, idx]
        {
            static const char* labels[3] = { "S", "M", "L" };
            const int next = (dj.getReverbSize(idx) + 1) % 3;
            dj.setReverbSize(idx, next);
            revSizeBtn.setButtonText(labels[next]);
        });
        setupCycleBtn(gritModeBtn, "Grit character (LO / MID / HI)", [this, &dj, idx]
        {
            static const char* labels[3] = { "LO", "MID", "HI" };
            const int next = (dj.getGritMode(idx) + 1) % 3;
            dj.setGritMode(idx, next);
            gritModeBtn.setButtonText(labels[next]);
        });

    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        const auto acc = owner.deckColour(index);
        g.setColour(owner.panelCol);
        g.fillRoundedRectangle(b, 6.0f);
        g.setColour(owner.lineCol);
        g.drawRoundedRectangle(b.reduced(0.5f), 6.0f, 1.0f);
        // Deck colour accent strip
        g.setColour(acc);
        g.fillRoundedRectangle(b.getX() + 1.0f, b.getY() + 1.0f, b.getWidth() - 2.0f, 3.0f, 2.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(8, 8);
        area.removeFromTop(2);

        // Header row (enlarged symbol buttons for HP / MST / LOAD)
        auto hdr = area.removeFromTop(26);
        badgeLabel.setBounds(hdr.removeFromLeft(24));
        hdr.removeFromLeft(4);
        ejectBtn.setBounds(hdr.removeFromRight(24));
        hdr.removeFromRight(3);
        loadBtn.setBounds(hdr.removeFromRight(34));
        hdr.removeFromRight(3);
        masterBtn.setBounds(hdr.removeFromRight(32));
        hdr.removeFromRight(3);
        hpBtn.setBounds(hdr.removeFromRight(32));
        hdr.removeFromRight(6);
        gridBtn.setBounds(hdr.removeFromRight(40));
        hdr.removeFromRight(2);
        bpmDblBtn.setBounds(hdr.removeFromRight(30));
        hdr.removeFromRight(2);
        bpmHalfBtn.setBounds(hdr.removeFromRight(30));
        hdr.removeFromRight(4);
        bpmLabel.setBounds(hdr.removeFromRight(60));
        hdr.removeFromRight(4);
        trackLabel.setBounds(hdr);

        area.removeFromTop(5);

        // Waveform drop zone
        const int wfH = juce::jlimit(48, 86, area.getHeight() / 3);
        waveform->setBounds(area.removeFromTop(wfH));
        area.removeFromTop(6);

        // Transport (larger symbol buttons) + spinning platter + keylock selector
        auto mid = area.removeFromTop(52);
        const int platSz = juce::jmin(52, mid.getHeight());
        platter->setBounds(mid.removeFromLeft(platSz));
        mid.removeFromLeft(8);

        auto tRow = mid.withSizeKeepingCentre(mid.getWidth(), 34);
        stretchBox.setBounds(tRow.removeFromRight(68).withSizeKeepingCentre(68, 26));
        tRow.removeFromRight(6);
        playBtn.setBounds(tRow.removeFromLeft(58));
        tRow.removeFromLeft(5);
        cueBtn.setBounds(tRow.removeFromLeft(52));
        tRow.removeFromLeft(5);
        syncBtn.setBounds(tRow.removeFromLeft(52));
        tRow.removeFromLeft(5);
        nudgeMinus.setBounds(tRow.removeFromLeft(28).withSizeKeepingCentre(28, 28));
        tRow.removeFromLeft(3);
        nudgePlus.setBounds(tRow.removeFromLeft(28).withSizeKeepingCentre(28, 28));

        area.removeFromTop(8);

        // Mirrored bottom split:
        // Left decks (A/C): controls on LEFT, vertical tempo fader on RIGHT (near mixer)
        // Right decks (B/D): vertical tempo fader on LEFT (near mixer), controls on RIGHT
        const bool isRightDeck = (index == 1 || index == 3);
        const int tempoColW = 58;
        juce::Rectangle<int> tempoCol;
        if (isRightDeck)
        {
            tempoCol = area.removeFromLeft(tempoColW);
            area.removeFromLeft(10);
        }
        else
        {
            tempoCol = area.removeFromRight(tempoColW);
            area.removeFromRight(10);
        }

        tempoLabel.setBounds(tempoCol.removeFromTop(14));
        tempoCol.removeFromTop(2);
        tempoSlider.setBounds(tempoCol);

        auto controls = area;

        // Cues row
        auto cueRow = controls.removeFromTop(24);
        const int clrW = 36;
        const int cBtnW = juce::jmax(28, (cueRow.getWidth() - clrW - 12) / 4);
        for (auto& b : hotCueBtns)
        {
            b.setBounds(cueRow.removeFromLeft(cBtnW));
            cueRow.removeFromLeft(3);
        }
        clearCuesBtn.setBounds(cueRow);

        controls.removeFromTop(6);

        // Loops row
        auto loopRow = controls.removeFromTop(24);
        loopInBtn.setBounds(loopRow.removeFromLeft(30));
        loopRow.removeFromLeft(3);
        loopOutBtn.setBounds(loopRow.removeFromLeft(38));
        loopRow.removeFromLeft(3);
        loopToggle.setBounds(loopRow.removeFromLeft(42));
        loopRow.removeFromLeft(6);
        const int autoW = juce::jmax(22, (loopRow.getWidth() - 12) / 5);
        for (size_t i = 0; i < autoLoopBtns.size(); ++i)
        {
            autoLoopBtns[i].setBounds(loopRow.removeFromLeft(autoW));
            if (i < autoLoopBtns.size() - 1)
                loopRow.removeFromLeft(3);
        }

        // 3 FX knobs (DLY / REV / GRIT) + Beat Repeat module occupying the right 2/5 slots
        auto fxRow = controls.removeFromBottom(juce::jlimit(62, 78, controls.getHeight() / 2));
        controls.removeFromTop(5);
        controls.removeFromBottom(4);
        if (trackBrowser != nullptr)
            trackBrowser->setBounds(controls);
        fxLabel.setBounds(fxRow.removeFromLeft(20));
        const int fxW = juce::jmax(42, fxRow.getWidth() / 5);
        auto placeFx = [](juce::Rectangle<int> cell, juce::Slider& s, juce::Label& l, juce::TextButton& ctl)
        {
            ctl.setBounds(cell.removeFromBottom(16).withSizeKeepingCentre(juce::jmin(38, cell.getWidth() - 4), 15));
            cell.removeFromBottom(2);
            l.setBounds(cell.removeFromBottom(11));
            const int sz = juce::jmin(cell.getWidth(), cell.getHeight(), 46);
            s.setBounds(cell.withSizeKeepingCentre(sz, sz));
        };
        placeFx(fxRow.removeFromLeft(fxW), dlySlider, dlyLbl, dlyDivBtn);
        placeFx(fxRow.removeFromLeft(fxW), revSlider, revLbl, revSizeBtn);
        placeFx(fxRow.removeFromLeft(fxW), gritSlider, gritLbl, gritModeBtn);
        if (beatRepeatMod != nullptr)
            beatRepeatMod->setBounds(fxRow.reduced(2, 2));
    }
};

//==============================================================================
struct DustyDeckView::MixerStrip : public juce::Component
{
    int index = 0;
    DustyDeckView& owner;

    juce::Label title;
    juce::Label fltLbl { {}, "FLT" }, gainLbl { {}, "GAIN" }, hiLbl { {}, "HI" }, midLbl { {}, "MID" }, loLbl { {}, "LOW" };
    juce::Slider fltSlider, gainSlider, hiSlider, midSlider, loSlider;
    struct HpIconBtn final : public juce::TextButton
    {
        explicit HpIconBtn(const juce::String& name) : juce::TextButton(name) {}
        void paintButton(juce::Graphics& g, bool highlighted, bool down) override
        {
            const auto b = getLocalBounds().toFloat();
            const bool on = getToggleState();
            auto bg = on ? findColour(juce::TextButton::buttonOnColourId)
                         : findColour(juce::TextButton::buttonColourId);
            if (down) bg = bg.darker(0.18f);
            else if (highlighted) bg = bg.brighter(0.12f);
            g.setColour(bg);
            g.fillRoundedRectangle(b, 3.0f);
            g.setColour(on ? bg.brighter(0.28f) : juce::Colour(0xff384152));
            g.drawRoundedRectangle(b.reduced(0.5f), 3.0f, 1.0f);

            const auto fg = on ? findColour(juce::TextButton::textColourOnId)
                               : findColour(juce::TextButton::textColourOffId);
            g.setColour(fg);
            const auto c = b.getCentre();
            const float r = juce::jmin(b.getWidth(), b.getHeight()) * 0.30f;
            juce::Path arc;
            arc.addCentredArc(c.x, c.y + 1.0f, r, r, 0.0f, -1.57f, 1.57f, true);
            g.strokePath(arc, juce::PathStrokeType(1.6f));
            g.fillRoundedRectangle(c.x - r - 1.5f, c.y + 0.2f, 3.0f, r * 0.95f, 1.0f);
            g.fillRoundedRectangle(c.x + r - 1.5f, c.y + 0.2f, 3.0f, r * 0.95f, 1.0f);
        }
    };
    HpIconBtn hpBtn { "HP" };
    juce::TextButton xfBtn { "T" };
    juce::TextButton muteBtn { "M" };
    juce::Slider fader;
    std::unique_ptr<MeterBar> meter;

    MixerStrip(DustyDeckView& o, int idx) : index(idx), owner(o)
    {
        auto& dj = owner.engine.getDustyDeck();

        title.setText(juce::String("CH ") + deckLetter(idx), juce::dontSendNotification);
        title.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        title.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(title);

        auto setupKnob = [this](juce::Slider& s, juce::Label& l, double minV, double maxV, double defV, std::function<void(float)> fn)
        {
            s.setRange(minV, maxV, 0.01);
            s.setValue(defV, juce::dontSendNotification);
            s.setDoubleClickReturnValue(true, defV);
            s.onValueChange = [sPtr = &s, fn] { fn(static_cast<float>(sPtr->getValue())); };
            addAndMakeVisible(s);
            l.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            l.setJustificationType(juce::Justification::centred);
            addAndMakeVisible(l);
        };

        setupKnob(fltSlider, fltLbl, -1.0, 1.0, 0.0, [&dj, idx](float v) { dj.setFilter(idx, v); });
        setupKnob(gainSlider, gainLbl, 0.0, 1.5, 1.0, [&dj, idx](float v) { dj.setGain(idx, v); });
        setupKnob(hiSlider, hiLbl, 0.0, 1.0, 0.5, [&dj, idx](float v) { dj.setEqHigh(idx, v); });
        setupKnob(midSlider, midLbl, 0.0, 1.0, 0.5, [&dj, idx](float v) { dj.setEqMid(idx, v); });
        setupKnob(loSlider, loLbl, 0.0, 1.0, 0.5, [&dj, idx](float v) { dj.setEqLow(idx, v); });

        hpBtn.setClickingTogglesState(true);
        hpBtn.setTooltip("Headphone-only send (not sent to Master)");
        hpBtn.onClick = [this] { owner.engine.getDustyDeck().setPfl(index, hpBtn.getToggleState()); };
        addAndMakeVisible(hpBtn);

        xfBtn.setTooltip("Crossfader assign: A / THRU / B");
        xfBtn.onClick = [this]
        {
            auto& d = owner.engine.getDustyDeck();
            const int next = (d.getCrossfaderAssign(index) + 1) % 3;
            d.setCrossfaderAssign(index, next);
            xfBtn.setButtonText(next == 0 ? "A" : (next == 2 ? "B" : "T"));
        };
        addAndMakeVisible(xfBtn);

        muteBtn.setClickingTogglesState(true);
        muteBtn.setTooltip("Mute channel");
        muteBtn.onClick = [this] { owner.engine.getDustyDeck().setMuted(index, muteBtn.getToggleState()); };
        addAndMakeVisible(muteBtn);

        fader.setSliderStyle(juce::Slider::LinearVertical);
        fader.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        fader.setRange(0.0, 1.0, 0.01);
        fader.setValue(0.85, juce::dontSendNotification);
        fader.setDoubleClickReturnValue(true, 0.85);
        fader.onValueChange = [this] { owner.engine.getDustyDeck().setFader(index, static_cast<float>(fader.getValue())); };
        addAndMakeVisible(fader);

        meter = std::make_unique<MeterBar>();
        addAndMakeVisible(*meter);
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour(owner.raisedCol.withAlpha(0.55f));
        g.fillRoundedRectangle(b, 4.0f);
        g.setColour(owner.lineCol);
        g.drawRoundedRectangle(b.reduced(0.5f), 4.0f, 1.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(3, 5);

        // Anchor fader row at the bottom (compact height with visible channel meter)
        const int faderH = juce::jlimit(110, 200, static_cast<int>(area.getHeight() * 0.255));
        auto faderRow = area.removeFromBottom(faderH);
        meter->setBounds(faderRow.removeFromRight(14).reduced(0, 2));
        faderRow.removeFromRight(4);
        fader.setBounds(faderRow);
        area.removeFromBottom(5);

        // Assign / Mute row directly above fader
        auto btns = area.removeFromBottom(20);
        const int bw = (btns.getWidth() - 3) / 2;
        xfBtn.setBounds(btns.removeFromLeft(bw));
        btns.removeFromLeft(3);
        muteBtn.setBounds(btns);
        area.removeFromBottom(3);

        // Headphone-only send button
        hpBtn.setBounds(area.removeFromBottom(20));
        area.removeFromBottom(5);

        // Reserve ~148 px at top for live 4-deck waveforms + 4 info cards, then size all 5 knobs equally
        const int topReserved = juce::jlimit(124, 152, static_cast<int>(getHeight() * 0.21));
        const int availKnobs = juce::jmax(190, area.getHeight() - topReserved - 22);
        const int knobH = juce::jlimit(40, 62, (availKnobs - 10) / 5);
        auto placeKnobBottom = [&area](juce::Slider& s, juce::Label& l, int h)
        {
            auto cell = area.removeFromBottom(h);
            l.setBounds(cell.removeFromBottom(11));
            s.setBounds(cell);
            area.removeFromBottom(2);
        };
        placeKnobBottom(loSlider, loLbl, knobH);
        placeKnobBottom(midSlider, midLbl, knobH);
        placeKnobBottom(hiSlider, hiLbl, knobH);
        placeKnobBottom(gainSlider, gainLbl, knobH);

        // Channel label + FLT knob directly above CH A-D (matching blue markers)
        title.setBounds(area.removeFromBottom(15));
        area.removeFromBottom(2);
        placeKnobBottom(fltSlider, fltLbl, knobH);
    }
};

//==============================================================================
DustyDeckView::DustyDeckView(StudioEngine& engineToUse) : engine(engineToUse)
{
    localLookAndFeel = std::make_unique<DeckLookAndFeel>();
    setLookAndFeel(localLookAndFeel.get());

    titleLabel.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
    addAndMakeVisible(titleLabel);

    masterBpmLabel.setText("MASTER: 120.0 BPM", juce::dontSendNotification);
    masterBpmLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    addAndMakeVisible(masterBpmLabel);

    syncAllBtn.setTooltip("Sync all 4 decks to Master Deck BPM");
    syncAllBtn.onClick = [this] { engine.getDustyDeck().syncAllDecks(engine.getTempo()); };
    addAndMakeVisible(syncAllBtn);

    xfLabel.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    xfLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(xfLabel);

    xfLeftLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    xfLeftLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(xfLeftLabel);

    xfRightLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    xfRightLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(xfRightLabel);

    crossfaderSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    crossfaderSlider.setTooltip("Crossfade between deck side A (decks A/C) and deck side B (decks B/D). Double-click to center.");
    crossfaderSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    crossfaderSlider.setRange(-1.0, 1.0, 0.01);
    crossfaderSlider.setValue(0.0, juce::dontSendNotification);
    crossfaderSlider.setDoubleClickReturnValue(true, 0.0);
    crossfaderSlider.onValueChange = [this] { engine.getDustyDeck().setCrossfader(static_cast<float>(crossfaderSlider.getValue())); };
    addAndMakeVisible(crossfaderSlider);

    masterGainLabel.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    addAndMakeVisible(masterGainLabel);

    masterGainSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    masterGainSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    masterGainSlider.setRange(0.0, 1.5, 0.01);
    masterGainSlider.setValue(1.0, juce::dontSendNotification);
    masterGainSlider.setDoubleClickReturnValue(true, 1.0);
    masterGainSlider.onValueChange = [this] { engine.getDustyDeck().setMasterGain(static_cast<float>(masterGainSlider.getValue())); };
    addAndMakeVisible(masterGainSlider);

    masterMeter = std::make_unique<MeterBar>();
    addAndMakeVisible(*masterMeter);

    for (int i = 0; i < DustyDeckEngine::kNumDecks; ++i)
    {
        deckCards[static_cast<size_t>(i)] = std::make_unique<DeckCard>(*this, i);
        addAndMakeVisible(*deckCards[static_cast<size_t>(i)]);
        mixerStrips[static_cast<size_t>(i)] = std::make_unique<MixerStrip>(*this, i);
        addAndMakeVisible(*mixerStrips[static_cast<size_t>(i)]);
    }

    liveWaveforms = std::make_unique<LiveWaveformStrip>();
    addAndMakeVisible(*liveWaveforms);

    mixerMasterCard = std::make_unique<MasterBpmCard>();
    addAndMakeVisible(*mixerMasterCard);

    stereoScopeCard = std::make_unique<StereoScopeCard>();
    addAndMakeVisible(*stereoScopeCard);

    hpLevelCard = std::make_unique<HpLevelCard>(engine);
    addAndMakeVisible(*hpLevelCard);

    recordBtn.setTooltip("1st press: Arm REC (blinks until PLAY). Starts recording WAV to Preferences Output Directory. Press again to stop.");
    recordBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff52161b));
    recordBtn.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffff6b6b));
    recordBtn.onClick = [this]
    {
        auto& dj = engine.getDustyDeck();
        if (dj.isRecording())
        {
            juce::String saved;
            dj.stopRecording(saved);
            recArmed = false;
            recordBtn.setButtonText("REC");
            if (saved.isNotEmpty())
                recordBtn.setTooltip("Saved: " + saved);
        }
        else if (recArmed)
        {
            recArmed = false;
            recordBtn.setTooltip("REC disarmed. Press to arm recording on next PLAY.");
        }
        else
        {
            recArmed = true;
            recPrevAnyPlaying = dj.isPlaying(0) || dj.isPlaying(1) || dj.isPlaying(2) || dj.isPlaying(3);
            recBlinkTick = 0;
            recordBtn.setTooltip("REC ARMED: waiting for PLAY to start recording to Output Directory...");
        }
    };
    addAndMakeVisible(recordBtn);

    recLcdLabel.setText("00:00:00", juce::dontSendNotification);
    recLcdLabel.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 11.5f, juce::Font::bold)));
    recLcdLabel.setJustificationType(juce::Justification::centred);
    recLcdLabel.setTooltip("Recording duration (HH:MM:SS)");
    addAndMakeVisible(recLcdLabel);

    // Default crossfader assign: A & C -> A, B & D -> B
    engine.getDustyDeck().setCrossfaderAssign(0, 0);
    engine.getDustyDeck().setCrossfaderAssign(1, 2);
    engine.getDustyDeck().setCrossfaderAssign(2, 0);
    engine.getDustyDeck().setCrossfaderAssign(3, 2);
    mixerStrips[0]->xfBtn.setButtonText("A");
    mixerStrips[1]->xfBtn.setButtonText("B");
    mixerStrips[2]->xfBtn.setButtonText("A");
    mixerStrips[3]->xfBtn.setButtonText("B");

    applyTheme();
    startTimerHz(30);
}

DustyDeckView::~DustyDeckView()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::Colour DustyDeckView::deckColour(int deck) const
{
    switch (deck)
    {
        case 0: return accentCol;
        case 1: return commandColour;
        case 2: return accentCol.interpolatedWith(warnColour, 0.5f);
        case 3: return commandColour.interpolatedWith(warnColour, 0.45f);
        default: return accentCol;
    }
}

juce::String DustyDeckView::formatTime(double seconds)
{
    const int total = juce::jmax(0, static_cast<int>(seconds));
    const int mins = total / 60;
    const int secs = total % 60;
    return juce::String(mins) + ":" + juce::String(secs).paddedLeft('0', 2);
}

void DustyDeckView::setThemeColours(juce::Colour bg, juce::Colour pnl, juce::Colour raised,
                                    juce::Colour acc, juce::Colour txt, juce::Colour dim, juce::Colour line)
{
    bgCol = bg;
    panelCol = pnl;
    raisedCol = raised;
    accentCol = acc;
    textCol = txt;
    dimCol = dim;
    lineCol = line;
    applyTheme();
}

void DustyDeckView::applyTheme()
{
    const auto onAccent = accentCol.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;
    localLookAndFeel->setColour(juce::TextButton::buttonColourId, raisedCol);
    localLookAndFeel->setColour(juce::TextButton::buttonOnColourId, accentCol);
    localLookAndFeel->setColour(juce::TextButton::textColourOffId, textCol);
    localLookAndFeel->setColour(juce::TextButton::textColourOnId, onAccent);
    localLookAndFeel->setColour(juce::Slider::backgroundColourId, bgCol);
    localLookAndFeel->setColour(juce::Slider::trackColourId, accentCol);
    localLookAndFeel->setColour(juce::Slider::thumbColourId, accentCol);
    localLookAndFeel->setColour(juce::Slider::textBoxTextColourId, textCol);
    localLookAndFeel->setColour(juce::Slider::textBoxBackgroundColourId, bgCol);
    localLookAndFeel->setColour(juce::Slider::textBoxOutlineColourId, lineCol);
    localLookAndFeel->setColour(juce::ComboBox::backgroundColourId, bgCol);
    localLookAndFeel->setColour(juce::ComboBox::textColourId, textCol);
    localLookAndFeel->setColour(juce::ComboBox::outlineColourId, lineCol);
    localLookAndFeel->setColour(juce::ComboBox::arrowColourId, accentCol);
    localLookAndFeel->setColour(juce::PopupMenu::backgroundColourId, panelCol);
    localLookAndFeel->setColour(juce::PopupMenu::textColourId, textCol);
    localLookAndFeel->setColour(juce::PopupMenu::highlightedBackgroundColourId, accentCol);
    localLookAndFeel->setColour(juce::PopupMenu::highlightedTextColourId, onAccent);

    titleLabel.setColour(juce::Label::textColourId, accentCol);
    masterBpmLabel.setColour(juce::Label::textColourId, textCol);
    xfLabel.setColour(juce::Label::textColourId, dimCol);
    xfLeftLabel.setColour(juce::Label::textColourId, deckColour(0));
    xfRightLabel.setColour(juce::Label::textColourId, deckColour(1));
    masterGainLabel.setColour(juce::Label::textColourId, dimCol);
    masterMeter->setColours(bgCol, accentCol, warnColour, lineCol);
    if (liveWaveforms != nullptr)
        liveWaveforms->setTheme(bgCol, lineCol, dimCol);
    if (hpLevelCard != nullptr)
        hpLevelCard->setTheme(bgCol, lineCol, dimCol, commandColour);

    for (int i = 0; i < DustyDeckEngine::kNumDecks; ++i)
    {
        const auto dAcc = deckColour(i);
        auto& dc = *deckCards[static_cast<size_t>(i)];
        dc.badgeLabel.setColour(juce::Label::textColourId, dAcc);
        dc.trackLabel.setColour(juce::Label::textColourId, textCol);
        dc.bpmLabel.setColour(juce::Label::textColourId, dAcc);
        dc.tempoLabel.setColour(juce::Label::textColourId, dimCol);
        dc.fxLabel.setColour(juce::Label::textColourId, dimCol);
        dc.dlyLbl.setColour(juce::Label::textColourId, dimCol);
        dc.revLbl.setColour(juce::Label::textColourId, dimCol);
        dc.gritLbl.setColour(juce::Label::textColourId, dimCol);
        const auto fxCyan = juce::Colour(0xff29b6f6);
        for (juce::Slider* fs : { &dc.dlySlider, &dc.revSlider, &dc.gritSlider })
        {
            fs->getProperties().set("fksKnobKind", "fx");
            styleRotary(*fs, fxCyan, raisedCol, textCol);
        }
        for (juce::Label* fl : { &dc.dlyLbl, &dc.revLbl, &dc.gritLbl })
            fl->setColour(juce::Label::textColourId, fxCyan.withAlpha(0.85f));
        for (juce::TextButton* fb : { &dc.dlyDivBtn, &dc.revSizeBtn, &dc.gritModeBtn })
        {
            fb->setColour(juce::TextButton::buttonColourId, raisedCol);
            fb->setColour(juce::TextButton::textColourOffId, textCol);
        }
        if (dc.beatRepeatMod != nullptr)
            dc.beatRepeatMod->setTheme(raisedCol, lineCol, textCol, dimCol, dAcc);
        dc.tempoSlider.setColour(juce::Slider::trackColourId, dAcc);
        dc.tempoSlider.setColour(juce::Slider::thumbColourId, dAcc);
        if (dc.beatRepeatMod != nullptr)
            dc.beatRepeatMod->syncFromEngine();
        if (dc.trackBrowser != nullptr)
            dc.trackBrowser->applyTheme(bgCol, raisedCol, lineCol, textCol, dimCol, dAcc);
        dc.repaint();

        auto& ms = *mixerStrips[static_cast<size_t>(i)];
        const auto fltAccent = juce::Colour(0xff29b6f6);   // Distinct cyan for FLT group (orange marks)
        const auto gainAccent = juce::Colour(0xffff9f1c);  // Distinct amber for GAIN group (red marks)
        ms.fltSlider.getProperties().set("fksKnobKind", "filter");
        ms.gainSlider.getProperties().set("fksKnobKind", "gain");
        ms.hiSlider.getProperties().set("fksKnobKind", "eq");
        ms.midSlider.getProperties().set("fksKnobKind", "eq");
        ms.loSlider.getProperties().set("fksKnobKind", "eq");

        ms.title.setColour(juce::Label::textColourId, dAcc);
        ms.fltLbl.setColour(juce::Label::textColourId, fltAccent.withAlpha(0.85f));
        styleRotary(ms.fltSlider, fltAccent, raisedCol, textCol);
        ms.gainLbl.setColour(juce::Label::textColourId, gainAccent.withAlpha(0.85f));
        ms.hiLbl.setColour(juce::Label::textColourId, dimCol);
        ms.midLbl.setColour(juce::Label::textColourId, dimCol);
        ms.loLbl.setColour(juce::Label::textColourId, dimCol);
        styleRotary(ms.gainSlider, gainAccent, raisedCol, textCol);
        styleRotary(ms.hiSlider, dAcc, raisedCol, textCol);
        styleRotary(ms.midSlider, dAcc, raisedCol, textCol);
        styleRotary(ms.loSlider, dAcc, raisedCol, textCol);
        ms.fader.setColour(juce::Slider::trackColourId, dAcc);
        ms.fader.setColour(juce::Slider::thumbColourId, dAcc);
        ms.meter->setColours(bgCol, dAcc, warnColour, lineCol);
        ms.repaint();
    }
    repaint();
}

void DustyDeckView::loadTrackForDeck(int deck, const juce::File& file)
{
    juce::String err;
    if (!engine.getDustyDeck().loadTrack(deck, file, err))
    {
        if (deck >= 0 && deck < DustyDeckEngine::kNumDecks)
            deckCards[static_cast<size_t>(deck)]->trackLabel.setText("Load failed: " + err, juce::dontSendNotification);
    }
}

void DustyDeckView::openChooserForDeck(int deck)
{
    const auto startDir = engine.getSampleBrowseDirectory();
    const juce::File initial = (startDir.isNotEmpty() && juce::File(startDir).isDirectory())
        ? juce::File(startDir)
        : juce::File::getSpecialLocation(juce::File::userMusicDirectory);

    fileChooser = std::make_unique<juce::FileChooser>("Load Track onto Deck " + juce::String(deckLetter(deck)),
                                                       initial, "*.wav;*.aiff;*.aif;*.flac;*.ogg;*.mp3;*.m4a;*.caf");
    juce::Component::SafePointer<DustyDeckView> safe(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safe, deck](const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;
        const auto f = fc.getResult();
        if (f.existsAsFile())
            safe->loadTrackForDeck(deck, f);
    });
}

void DustyDeckView::timerCallback()
{
    auto& dj = engine.getDustyDeck();
    const int md = dj.getMasterDeck();
    if (md >= 0 && md < DustyDeckEngine::kNumDecks)
        masterBpmLabel.setText("MASTER " + juce::String(deckLetter(md)) + ": " + juce::String(dj.getMasterBpm(engine.getTempo()), 1) + " BPM",
                               juce::dontSendNotification);
    else
        masterBpmLabel.setText("MASTER OFF: " + juce::String(engine.getTempo(), 1) + " BPM",
                               juce::dontSendNotification);

    float mL = 0.0f, mR = 0.0f;
    dj.consumeMasterPeaks(mL, mR);
    smoothedMasterPeak = juce::jmax(juce::jmax(mL, mR), smoothedMasterPeak * 0.82f);
    masterMeter->setLevel(juce::jlimit(0.0f, 1.0f, smoothedMasterPeak));

    for (int i = 0; i < DustyDeckEngine::kNumDecks; ++i)
    {
        const auto st = dj.getDeckStatus(i);
        const auto dAcc = deckColour(i);
        const auto onAcc = dAcc.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;
        auto& dc = *deckCards[static_cast<size_t>(i)];

        if (!st.lockContended)
        {
            if (st.loaded)
            {
                const juce::String keyTag = st.camelotCode.isNotEmpty()
                    ? ("  [" + st.camelotCode + " / " + st.keyName + "]")
                    : "";
                dc.trackLabel.setText(st.trackName + keyTag, juce::dontSendNotification);
            }
            else
            {
                dc.trackLabel.setText("Empty Deck", juce::dontSendNotification);
            }
            dc.bpmLabel.setText(juce::String(st.effectiveBpm, 1) + " BPM", juce::dontSendNotification);
        }
        const bool hpOn = dj.isPfl(i);
        dc.hpBtn.setToggleState(hpOn, juce::dontSendNotification);
        dc.hpBtn.setColour(juce::TextButton::buttonColourId, hpOn ? commandColour : raisedCol);
        dc.hpBtn.setColour(juce::TextButton::textColourOffId, hpOn ? bgCol : textCol);
        dc.hpBtn.setColour(juce::TextButton::buttonOnColourId, commandColour);
        dc.hpBtn.setColour(juce::TextButton::textColourOnId, bgCol);

        auto& msHp = mixerStrips[static_cast<size_t>(i)]->hpBtn;
        msHp.setToggleState(hpOn, juce::dontSendNotification);
        msHp.setColour(juce::TextButton::buttonColourId, hpOn ? commandColour : raisedCol);
        msHp.setColour(juce::TextButton::textColourOffId, hpOn ? bgCol : textCol);
        msHp.setColour(juce::TextButton::buttonOnColourId, commandColour);
        msHp.setColour(juce::TextButton::textColourOnId, bgCol);

        dc.masterBtn.setToggleState(i == md, juce::dontSendNotification);
        dc.masterBtn.setColour(juce::TextButton::buttonColourId, (i == md) ? dAcc : raisedCol);
        dc.masterBtn.setColour(juce::TextButton::textColourOffId, (i == md) ? onAcc : textCol);

        dc.playBtn.active = st.playing;
        dc.playBtn.repaint();
        dc.playBtn.setColour(juce::TextButton::buttonColourId, st.playing ? dAcc : raisedCol);
        dc.playBtn.setColour(juce::TextButton::textColourOffId, st.playing ? onAcc : textCol);

        dc.loopToggle.setColour(juce::TextButton::buttonColourId, st.loopActive ? dAcc : raisedCol);
        dc.loopToggle.setColour(juce::TextButton::textColourOffId, st.loopActive ? onAcc : textCol);

        for (int c = 0; c < DustyDeckEngine::kNumHotCues; ++c)
        {
            const bool isSet = st.cueNorms[static_cast<size_t>(c)] >= 0.0;
            auto& b = dc.hotCueBtns[static_cast<size_t>(c)];
            b.setColour(juce::TextButton::buttonColourId, isSet ? warnColour : raisedCol);
            b.setColour(juce::TextButton::textColourOffId, isSet ? bgCol : textCol);
        }

        if (dc.trackBrowser != nullptr)
        {
            const int bDelta = dj.consumeBrowseDelta(i);
            if (bDelta != 0)
                dc.trackBrowser->moveSelection(bDelta);
            const float bScroll = dj.consumeBrowseScrollNorm(i);
            if (bScroll >= 0.0f)
                dc.trackBrowser->scrollNormalized(bScroll);
            if (dj.consumeBrowseLoad(i))
                dc.trackBrowser->loadSelected();
        }
        if (std::abs(dc.tempoSlider.getValue() - static_cast<double>(st.tempoRatio)) > 0.002 && !dc.tempoSlider.isMouseButtonDown())
            dc.tempoSlider.setValue(static_cast<double>(st.tempoRatio), juce::dontSendNotification);

        if (!st.lockContended)
        {
            dc.waveform->updateStatus(st, dAcc);
            dc.platter->setState(st.playing, static_cast<float>(st.positionNorm), dAcc, bgCol, raisedCol, lineCol, textCol);
        }

        std::array<float, LiveWaveformStrip::kBins> liveBins {};
        std::array<DustyDeckBandPeak, LiveWaveformStrip::kBins> liveBands {};
        bool isLoaded = false;
        double beatOff = 0.0, beatPer = 0.0;
        float phaseErr = 0.0f;
        if (liveWaveforms != nullptr && dj.copyLiveWindow(i, liveBins, isLoaded, beatOff, beatPer, phaseErr, 3.0, &liveBands))
            liveWaveforms->setDeckData(i, liveBins, liveBands, isLoaded, dAcc, beatOff, beatPer, phaseErr);

        const float pk = juce::jmax(st.peakL, st.peakR);
        smoothedDeckPeaks[static_cast<size_t>(i)] = juce::jmax(pk, smoothedDeckPeaks[static_cast<size_t>(i)] * 0.80f);
        mixerStrips[static_cast<size_t>(i)]->meter->setLevel(juce::jlimit(0.0f, 1.0f, smoothedDeckPeaks[static_cast<size_t>(i)]));
    }

    if (liveWaveforms != nullptr)
        liveWaveforms->repaint();

    if (mixerMasterCard != nullptr)
    {
        const double mBpm = dj.getMasterBpm(engine.getTempo());
        const juce::String mTag = (md >= 0 && md < DustyDeckEngine::kNumDecks)
            ? ("MASTER " + juce::String(deckLetter(md)))
            : "MASTER BPM";
        const juce::Colour mAcc = (md >= 0 && md < DustyDeckEngine::kNumDecks)
            ? deckColour(md)
            : accentCol;
        mixerMasterCard->setData(mTag, mBpm, mAcc, bgCol, lineCol, dimCol);
    }

    if (stereoScopeCard != nullptr)
    {
        std::array<float, DustyDeckEngine::kScopePoints> sl {}, sr {};
        float corr = 0.0f;
        dj.copyStereoScope(sl, sr, corr);
        stereoScopeCard->setData(sl, sr, corr, bgCol, accentCol, lineCol, dimCol);
    }

    if (hpLevelCard != nullptr)
    {
        float hpL = 0.0f, hpR = 0.0f;
        dj.consumeHeadphonePeaks(hpL, hpR);
        hpLevelCard->setLevel(hpL, hpR);
        hpLevelCard->syncSplitButton();
    }

    const bool anyPlaying = dj.isPlaying(0) || dj.isPlaying(1) || dj.isPlaying(2) || dj.isPlaying(3);
    if (recArmed && !dj.isRecording() && anyPlaying && !recPrevAnyPlaying)
    {
        const auto outDir = engine.getResolvedOutputDirectory();
        juce::String outPath, err;
        recArmed = false;
        if (dj.startRecording(outDir, outPath, err))
            recordBtn.setTooltip("Recording to: " + outPath);
        else
            recordBtn.setTooltip("Record failed: " + err);
    }
    recPrevAnyPlaying = anyPlaying;

    const bool recOn = dj.isRecording();
    const auto lcdBg = bgCol.darker(0.35f);
    recLcdLabel.setColour(juce::Label::backgroundColourId, lcdBg);
    recLcdLabel.setColour(juce::Label::outlineColourId, recOn ? juce::Colour(0xffe02828) : accentCol.withAlpha(0.55f));
    recLcdLabel.setColour(juce::Label::textColourId, recOn ? accentCol.brighter(0.25f) : (recArmed ? accentCol : accentCol.withAlpha(0.55f)));

    if (recOn)
    {
        const int totalSecs = static_cast<int>(dj.getRecordingSeconds());
        const int hh = totalSecs / 3600;
        const int mm = (totalSecs % 3600) / 60;
        const int ss = totalSecs % 60;
        const juce::String ts = juce::String(hh).paddedLeft('0', 2) + ":"
                              + juce::String(mm).paddedLeft('0', 2) + ":"
                              + juce::String(ss).paddedLeft('0', 2);
        recordBtn.setButtonText("REC");
        recordBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffe02828));
        recordBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
        recLcdLabel.setText(ts, juce::dontSendNotification);
    }
    else if (recArmed)
    {
        ++recBlinkTick;
        const bool blinkBright = ((recBlinkTick / 6) % 2) == 0;
        recordBtn.setButtonText("REC");
        recordBtn.setColour(juce::TextButton::buttonColourId, blinkBright ? juce::Colour(0xffe02828) : juce::Colour(0xff52161b));
        recordBtn.setColour(juce::TextButton::textColourOffId, blinkBright ? juce::Colours::white : juce::Colour(0xffff6b6b));
        recLcdLabel.setText("00:00:00", juce::dontSendNotification);
    }
    else
    {
        recordBtn.setButtonText("REC");
        recordBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff52161b));
        recordBtn.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffff6b6b));
        recLcdLabel.setText("00:00:00", juce::dontSendNotification);
    }
}

void DustyDeckView::paint(juce::Graphics& g)
{
    g.fillAll(bgCol);
    g.setColour(panelCol);
    g.fillRect(0, 0, getWidth(), 44);
    g.setColour(lineCol);
    g.drawHorizontalLine(44, 0.0f, static_cast<float>(getWidth()));

    if (!xfBoxBounds.isEmpty())
    {
        auto box = xfBoxBounds.toFloat();
        g.setColour(panelCol);
        g.fillRoundedRectangle(box, 6.0f);
        g.setColour(lineCol);
        g.drawRoundedRectangle(box.reduced(0.5f), 6.0f, 1.0f);

        // Center detent tick under crossfader track
        const float cx = box.getCentreX();
        g.setColour(dimCol.withAlpha(0.45f));
        g.drawVerticalLine(static_cast<int>(cx), box.getY() + 18.0f, box.getBottom() - 6.0f);
    }
}

void DustyDeckView::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop(44).reduced(10, 8);

    titleLabel.setBounds(top.removeFromLeft(205));
    masterBpmLabel.setBounds(top.removeFromLeft(130));
    syncAllBtn.setBounds(top.removeFromLeft(74));
    top.removeFromLeft(14);

    // Master meter + DJ OUT right side
    masterMeter->setBounds(top.removeFromRight(90).reduced(0, 7));
    top.removeFromRight(6);
    masterGainSlider.setBounds(top.removeFromRight(100));
    top.removeFromRight(4);
    masterGainLabel.setBounds(top.removeFromRight(46));
    top.removeFromRight(14);

    auto body = area.reduced(8, 8);
    const int gap = 8;
    const int mixerW = juce::jlimit(330, 460, static_cast<int>(body.getWidth() * 0.34));
    const int sideW = (body.getWidth() - mixerW - gap * 2) / 2;

    auto leftCol = body.removeFromLeft(sideW);
    body.removeFromLeft(gap);
    auto midCol = body.removeFromLeft(mixerW);
    body.removeFromLeft(gap);
    auto rightCol = body;

    const int deckH = (leftCol.getHeight() - gap) / 2;
    deckCards[0]->setBounds(leftCol.removeFromTop(deckH));
    leftCol.removeFromTop(gap);
    deckCards[2]->setBounds(leftCol);

    deckCards[1]->setBounds(rightCol.removeFromTop(deckH));
    rightCol.removeFromTop(gap);
    deckCards[3]->setBounds(rightCol);

    // Bottom crossfader bay underneath all 4 mixer strips
    xfBoxBounds = midCol.removeFromBottom(50);
    midCol.removeFromBottom(6);
    {
        auto xfInner = xfBoxBounds.reduced(10, 4);
        xfLabel.setBounds(xfInner.removeFromTop(14));
        auto row = xfInner;
        xfLeftLabel.setBounds(row.removeFromLeft(22));
        xfRightLabel.setBounds(row.removeFromRight(22));
        crossfaderSlider.setBounds(row.reduced(6, 0));
    }

    auto midOverlay = midCol;
    const int stripGap = 5;
    const int stripW = (midCol.getWidth() - stripGap * 3) / 4;
    for (int i = 0; i < DustyDeckEngine::kNumDecks; ++i)
    {
        mixerStrips[static_cast<size_t>(i)]->setBounds(midCol.removeFromLeft(stripW));
        if (i < DustyDeckEngine::kNumDecks - 1)
            midCol.removeFromLeft(stripGap);
    }

    // Place live 4-deck scrolling waveform strip & master BPM card in the top mixer headroom
    auto topHeadroom = midOverlay.reduced(4, 5);
    const int liveH = juce::jlimit(64, 96, static_cast<int>(midOverlay.getHeight() * 0.135));
    if (liveWaveforms != nullptr)
        liveWaveforms->setBounds(topHeadroom.removeFromTop(liveH));

    topHeadroom.removeFromTop(6);
    auto topCards = topHeadroom.removeFromTop(54);
    const int cardGap = 5;
    const int cardW = (topCards.getWidth() - cardGap * 3) / 4;
    if (mixerMasterCard != nullptr)
        mixerMasterCard->setBounds(topCards.removeFromLeft(cardW));
    topCards.removeFromLeft(cardGap);
    if (stereoScopeCard != nullptr)
        stereoScopeCard->setBounds(topCards.removeFromLeft(cardW));
    topCards.removeFromLeft(cardGap);
    if (hpLevelCard != nullptr)
        hpLevelCard->setBounds(topCards.removeFromLeft(cardW));
    topCards.removeFromLeft(cardGap);
    const auto recCol = topCards;
    recordBtn.setBounds(recCol.withHeight(32));
    recLcdLabel.setBounds(recCol.withTrimmedTop(35).withHeight(19));
}
} // namespace studio
