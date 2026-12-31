#include "FxPanel.h"

#include <utility>
#include <array>
#include <cmath>
#include <algorithm>
#include <initializer_list>

namespace
{
//  The five compressor controls of a band, in the order they are laid out.
const FxPanel::ParamSpec kParams[5] = {
    { "THRESHOLD", -60.0, 0.0, 0.1, -20.0, -20.0, " dB" },
    { "RATIO", 1.0, 20.0, 0.1, 2.0, 4.0, " : 1" },
    { "ATTACK", 0.5, 300.0, 0.1, 10.0, 20.0, " ms" },
    { "RELEASE", 5.0, 2000.0, 1.0, 120.0, 200.0, " ms" },
    { "MAKEUP", -12.0, 24.0, 0.1, 0.0, 0.0, " dB" }
};

const FxPanel::ParamSpec kSatParams[5] = {
    { "DRIVE", 0.0, 36.0, 0.1, 6.0, 0.0, " dB" },
    { "WARMTH (EVEN HARMONICS)", 0.0, 100.0, 1.0, 0.0, 0.0, " %" },
    { "TONE (LOW-PASS)", 500.0, 20000.0, 1.0, 12000.0, 4000.0, " Hz" },
    { "MIX", 0.0, 100.0, 1.0, 100.0, 0.0, " %" },
    { "OUTPUT", -24.0, 12.0, 0.1, 0.0, 0.0, " dB" }
};

const FxPanel::ParamSpec kEchoParams[5] = {
    { "TIME", 5.0, 2000.0, 1.0, 350.0, 300.0, " ms" },
    { "TIME IN LINES", 1.0, 16.0, 1.0, 3.0, 0.0, " lines" },
    { "FEEDBACK", 0.0, 95.0, 1.0, 40.0, 0.0, " %" },
    { "TONE (REPEATS GET DARKER)", 500.0, 20000.0, 1.0, 6000.0, 4000.0, " Hz" },
    { "MIX", 0.0, 100.0, 1.0, 30.0, 0.0, " %" }
};

const FxPanel::ParamSpec kReverbParams[5] = {
    { "SIZE", 0.0, 100.0, 1.0, 50.0, 0.0, " %" },
    { "DAMPING (HIGHS DIE FASTER)", 0.0, 100.0, 1.0, 50.0, 0.0, " %" },
    { "PRE-DELAY", 0.0, 150.0, 1.0, 10.0, 0.0, " ms" },
    { "WIDTH", 0.0, 100.0, 1.0, 100.0, 0.0, " %" },
    { "MIX", 0.0, 100.0, 1.0, 25.0, 0.0, " %" }
};

const FxPanel::ParamSpec kDelayParams[4] = {
    { "TIME", 10.0, 2000.0, 1.0, 250.0, 300.0, " ms" },
    { "FEEDBACK", 0.0, 92.0, 1.0, 35.0, 0.0, " %" },
    { "STEREO SPREAD", 0.0, 100.0, 1.0, 35.0, 0.0, " %" },
    { "MIX", 0.0, 100.0, 1.0, 30.0, 0.0, " %" }
};

const FxPanel::ParamSpec kChorusParams[4] = {
    { "RATE", 0.05, 5.0, 0.01, 0.8, 0.8, " Hz" },
    { "DEPTH", 0.0, 100.0, 1.0, 50.0, 0.0, " %" },
    { "DELAY", 2.0, 30.0, 0.1, 12.0, 10.0, " ms" },
    { "MIX", 0.0, 100.0, 1.0, 35.0, 0.0, " %" }
};

const FxPanel::ParamSpec kPhaserParams[4] = {
    { "RATE", 0.05, 5.0, 0.01, 0.5, 0.6, " Hz" },
    { "DEPTH", 0.0, 100.0, 1.0, 70.0, 0.0, " %" },
    { "FEEDBACK", -90.0, 90.0, 1.0, 45.0, 0.0, " %" },
    { "MIX", 0.0, 100.0, 1.0, 40.0, 0.0, " %" }
};

juce::String formatFreq(double f)
{
    if (f >= 1000.0)
        return juce::String(f / 1000.0, f >= 10000.0 ? 1 : 2) + " kHz";
    return juce::String(juce::roundToInt(f)) + " Hz";
}

class FxFaderLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float, float,
                          const juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearHorizontal)
            return;

        const float fx = static_cast<float>(x);
        const float fw = static_cast<float>(width);
        const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
        const float trackLeft = fx + 5.0f;
        const float trackRight = fx + fw - 5.0f;
        const float trackW = juce::jmax(4.0f, trackRight - trackLeft);

        // Recessed tick marks above and below slot (matching Tracker & Mixer fader style)
        g.setColour(lineColour.brighter(0.28f));
        for (int i = 0; i <= 4; ++i)
        {
            const float tx = trackLeft + trackW * (static_cast<float>(i) / 4.0f);
            const float tickLen = (i == 2) ? 4.2f : 2.6f;
            g.drawVerticalLine(static_cast<int>(std::round(tx)), cy - 3.0f - tickLen, cy - 3.0f);
            g.drawVerticalLine(static_cast<int>(std::round(tx)), cy + 3.0f, cy + 3.0f + tickLen);
        }

        // Dark recessed fader slot
        const juce::Rectangle<float> slot(trackLeft, cy - 2.0f, trackW, 4.0f);
        g.setColour(panelRaised.brighter(0.10f));
        g.fillRoundedRectangle(slot, 2.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(slot, 2.0f, 0.7f);

        // Rounded rectangular fader cap with dark center slit
        const float capW = 9.0f;
        const float capH = juce::jmin(static_cast<float>(height) - 2.0f, 14.0f);
        const float clampedPos = juce::jlimit(trackLeft, trackRight, sliderPos);
        const juce::Rectangle<float> cap(clampedPos - capW * 0.5f, cy - capH * 0.5f, capW, capH);
        const auto capCol = slider.isEnabled() ? accent : dimText;
        g.setColour(capCol);
        g.fillRoundedRectangle(cap, 2.2f);
        g.setColour(juce::Colour(0xff0d1014));
        g.drawLine(clampedPos, cap.getY() + 2.2f, clampedPos, cap.getBottom() - 2.2f, 1.3f);
    }
};

FxFaderLookAndFeel& fxFaderLnf()
{
    static FxFaderLookAndFeel inst;
    return inst;
}

void styleFxSlider(juce::Slider& slider)
{
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setLookAndFeel(&fxFaderLnf());
    slider.setColour(juce::Slider::trackColourId, accent);
    slider.setColour(juce::Slider::thumbColourId, accent);
    slider.setColour(juce::Slider::backgroundColourId, panelRaised);
}

class FxCellButtonLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    void drawButtonBackground(juce::Graphics& g, juce::Button& btn,
                              const juce::Colour&, bool highlighted, bool down) override
    {
        const auto b = btn.getLocalBounds().toFloat().reduced(0.5f);
        const bool on = btn.getToggleState();
        const float radius = 3.5f;

        if (on)
        {
            juce::ColourGradient grad(accent.brighter(down ? -0.10f : (highlighted ? 0.14f : 0.06f)),
                                      b.getX(), b.getY(),
                                      accent.darker(down ? 0.28f : 0.16f),
                                      b.getX(), b.getBottom(), false);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(b, radius);

            g.setColour(juce::Colours::white.withAlpha(0.20f));
            g.drawHorizontalLine(static_cast<int>(b.getY() + 1.0f), b.getX() + 3.0f, b.getRight() - 3.0f);

            g.setColour(accent.brighter(0.28f));
            g.drawRoundedRectangle(b, radius, 1.0f);
        }
        else
        {
            const auto baseTop = panelRaised.brighter(down ? 0.16f : (highlighted ? 0.10f : 0.04f));
            const auto baseBot = background.brighter(0.06f);
            juce::ColourGradient grad(baseTop, b.getX(), b.getY(), baseBot, b.getX(), b.getBottom(), false);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(b, radius);

            g.setColour(juce::Colours::white.withAlpha(highlighted ? 0.10f : 0.05f));
            g.drawHorizontalLine(static_cast<int>(b.getY() + 1.0f), b.getX() + 3.0f, b.getRight() - 3.0f);

            g.setColour(highlighted ? lineColour.brighter(0.32f) : lineColour);
            g.drawRoundedRectangle(b, radius, 0.9f);
        }

        // Tracker cell-style slim top LED slot
        const float ledW = juce::jmin(18.0f, b.getWidth() * 0.42f);
        const juce::Rectangle<float> led(b.getCentreX() - ledW * 0.5f, b.getY() + 2.5f, ledW, 2.2f);
        g.setColour(on ? juce::Colour(0xff0d1014).withAlpha(0.75f)
                       : background.darker(0.30f));
        g.fillRoundedRectangle(led, 1.1f);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& btn, bool highlighted, bool) override
    {
        const bool on = btn.getToggleState();
        const bool isToggle = btn.getClickingTogglesState();
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        const juce::Colour offCol = isToggle ? dimText : textColour;
        g.setColour(on ? juce::Colour(0xff0d1014)
                       : (highlighted ? textColour.brighter(0.15f) : offCol));
        auto r = btn.getLocalBounds().withTrimmedTop(4);
        g.drawFittedText(btn.getButtonText(), r, juce::Justification::centred, 1);
    }
};

FxCellButtonLookAndFeel& fxCellButtonLnf()
{
    static FxCellButtonLookAndFeel inst;
    return inst;
}

void styleFxButton(juce::TextButton& button, bool toggles)
{
    button.setLookAndFeel(&fxCellButtonLnf());
    button.setColour(juce::TextButton::buttonColourId, panelRaised);
    button.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.45f));
    button.setColour(juce::TextButton::textColourOffId, toggles ? dimText : textColour);
    button.setColour(juce::TextButton::textColourOnId, textColour);
    button.setClickingTogglesState(toggles);
}

void styleFxLabel(juce::Label& label)
{
    label.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    label.setColour(juce::Label::textColourId, dimText);
    label.setJustificationType(juce::Justification::centredLeft);
}
} // namespace

//==============================================================================
//  The EQ curve with a draggable point for each of the eight bands.
class FxPanel::EqGraph final : public juce::Component
{
public:
    explicit EqGraph(FxPanel& owner) : panel(owner) {}

    void updateSpectrum()
    {
        panel.processor.copyScope(panel.track, rawScope.data(), fftSize);
        std::fill(fftData.begin(), fftData.end(), 0.0f);
        float energy = 0.0f;
        for (int i = 0; i < fftSize; ++i)
        {
            const float s = rawScope[static_cast<size_t>(i)];
            fftData[static_cast<size_t>(i)] = s;
            energy += std::fabs(s);
        }

        const bool silent = (energy < 1.0e-4f);
        if (!silent)
        {
            window.multiplyWithWindowingTable(fftData.data(), static_cast<size_t>(fftSize));
            fft.performFrequencyOnlyForwardTransform(fftData.data(), true);
        }

        const float sr = static_cast<float>(juce::jmax(8000.0, panel.sampleRate()));
        const float binHz = sr / static_cast<float>(fftSize);
        const int maxBin = fftSize / 2 - 1;
        constexpr float minDb = -72.0f;
        constexpr float maxDb = -3.0f;
        constexpr float invSpan = 1.0f / (maxDb - minDb);
        const int nPts = static_cast<int>(spectrumPoints.size());

        bool anyVisible = false;
        for (int i = 0; i < nPts; ++i)
        {
            float target = 0.0f;
            if (!silent)
            {
                const float norm0 = static_cast<float>(i) / static_cast<float>(nPts - 1);
                const float norm1 = static_cast<float>(juce::jmin(nPts - 1, i + 1)) / static_cast<float>(nPts - 1);
                const float f0 = fx::kMinFreq * std::pow(10.0f, norm0 * 3.0f);
                const float f1 = fx::kMinFreq * std::pow(10.0f, norm1 * 3.0f);
                int b0 = juce::jlimit(1, maxBin, static_cast<int>(std::floor(f0 / binHz)));
                int b1 = juce::jlimit(b0, maxBin, static_cast<int>(std::ceil(f1 / binHz)));
                float peak = 0.0f;
                for (int b = b0; b <= b1; ++b)
                    peak = juce::jmax(peak, fftData[static_cast<size_t>(b)]);
                const float mag = peak * (2.0f / static_cast<float>(fftSize));
                const float db = (mag > 1.0e-6f) ? (20.0f * std::log10(mag)) : minDb;
                target = juce::jlimit(0.0f, 1.0f, (db - minDb) * invSpan);
            }
            float& cur = spectrumPoints[static_cast<size_t>(i)];
            const float coeff = (target > cur) ? 0.55f : 0.16f;
            cur += (target - cur) * coeff;
            if (cur > 0.004f)
                anyVisible = true;
        }
        hasSpectrumEnergy = anyVisible;
        if (anyVisible || wasSpectrumEnergy)
            repaint();
        wasSpectrumEnergy = anyVisible;
    }

    int selectedBand = 3;

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setColour(background);
        g.fillRoundedRectangle(area, 4.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(area.reduced(0.5f), 4.0f, 1.0f);

        const auto plot = plotArea();
        const auto& settings = panel.current;

        // Subtle real-time FFT spectrum behind the grid so the grid stays clearly readable.
        if (hasSpectrumEnergy)
        {
            juce::Path specLine;
            const int nPts = static_cast<int>(spectrumPoints.size());
            const float plotW = juce::jmax(1.0f, plot.getWidth());
            const float plotH = juce::jmax(1.0f, plot.getHeight());
            const float bottomY = plot.getBottom();

            for (int i = 0; i < nPts; ++i)
            {
                const float normX = static_cast<float>(i) / static_cast<float>(nPts - 1);
                const float x = plot.getX() + normX * plotW;
                const float y = bottomY - juce::jlimit(0.0f, 1.0f, spectrumPoints[static_cast<size_t>(i)]) * plotH;
                if (i == 0)
                    specLine.startNewSubPath(x, y);
                else
                    specLine.lineTo(x, y);
            }

            juce::Path specFill(specLine);
            specFill.lineTo(plot.getRight(), bottomY);
            specFill.lineTo(plot.getX(), bottomY);
            specFill.closeSubPath();

            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(plot.toNearestInt());
            juce::ColourGradient specGrad(accent.withAlpha(0.18f), plot.getX(), plot.getY(),
                                          accent.withAlpha(0.02f), plot.getX(), bottomY, false);
            g.setGradientFill(specGrad);
            g.fillPath(specFill);
            g.setColour(accent.withAlpha(0.30f));
            g.strokePath(specLine, juce::PathStrokeType(1.0f));
        }

        // Level lines every 6 dB, frequency lines at the usual marks.
        g.setFont(juce::Font(juce::FontOptions(9.0f)));
        for (int db = -18; db <= 18; db += 6)
        {
            const auto y = gainToY(static_cast<float>(db));
            g.setColour(db == 0 ? lineColour.brighter(0.6f) : lineColour);
            g.drawHorizontalLine(static_cast<int>(y), plot.getX(), plot.getRight());
            g.setColour(dimText);
            g.drawText((db > 0 ? "+" : "") + juce::String(db), 2, static_cast<int>(y) - 6, 24, 12, juce::Justification::centredRight);
        }

        for (const float f : { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f })
        {
            const auto x = freqToX(f);
            g.setColour(lineColour);
            g.drawVerticalLine(static_cast<int>(x), plot.getY(), plot.getBottom());
            g.setColour(dimText);
            g.drawText(f >= 1000.0f ? juce::String(static_cast<int>(f / 1000.0f)) + "k" : juce::String(static_cast<int>(f)),
                       static_cast<int>(x) - 16, static_cast<int>(plot.getBottom()) + 2, 32, 12, juce::Justification::centred);
        }

        // The combined response of all bands: exactly what the filters do to the sound.
        const auto sampleRate = panel.sampleRate();
        juce::Path curve;
        auto first = true;
        for (float x = plot.getX(); x <= plot.getRight(); x += 2.0f)
        {
            const auto db = fx::eqResponseDb(settings, sampleRate, xToFreq(x)) + fx::filterResponseDb(settings, sampleRate, xToFreq(x));
            const auto y = gainToY(static_cast<float>(juce::jlimit(-fx::kMaxEqGain, fx::kMaxEqGain, static_cast<float>(db))));
            if (first)
                curve.startNewSubPath(x, y);
            else
                curve.lineTo(x, y);
            first = false;
        }

        juce::Path filled(curve);
        filled.lineTo(plot.getRight(), gainToY(0.0f));
        filled.lineTo(plot.getX(), gainToY(0.0f));
        filled.closeSubPath();
        g.setColour((settings.eqOn ? accent : dimText).withAlpha(0.16f));
        g.fillPath(filled);
        g.setColour(settings.eqOn ? accent : dimText);
        g.strokePath(curve, juce::PathStrokeType(2.0f));

        // The points.
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        for (int band = 0; band < fx::kEqBands; ++band)
        {
            const auto& b = settings.eq[static_cast<size_t>(band)];
            const auto centre = juce::Point<float>(freqToX(b.freq), gainToY(b.gain));
            const auto radius = band == selectedBand ? 10.0f : 8.0f;
            const auto active = std::fabs(b.gain) >= 0.05f;

            g.setColour(band == selectedBand ? accent : (active ? accent.darker(0.4f) : panelRaised));
            g.fillEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
            g.setColour(band == selectedBand ? textColour : dimText);
            g.drawEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.5f);
            g.setColour(band == selectedBand ? background : textColour);
            g.drawText(juce::String(band + 1), static_cast<int>(centre.x) - 10, static_cast<int>(centre.y) - 7, 20, 14, juce::Justification::centred);
        }
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        const auto band = bandAt(event.position);
        if (band < 0)
            return;

        selectedBand = band;
        dragging = band;
        panel.refreshControls();
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (dragging < 0)
            return;

        auto& b = panel.current.eq[static_cast<size_t>(dragging)];

        // Shift moves only the gain, Ctrl only the frequency.
        if (!event.mods.isCtrlDown() && !event.mods.isCommandDown())
            b.gain = yToGain(event.position.y);
        if (!event.mods.isShiftDown())
            b.freq = xToFreq(event.position.x);

        panel.commit();
    }

    void mouseUp(const juce::MouseEvent&) override { dragging = -1; }

    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        const auto band = bandAt(event.position);
        if (band < 0)
            return;

        selectedBand = band;
        panel.current.eq[static_cast<size_t>(band)].gain = 0.0f;
        panel.commit();
    }

    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        auto band = bandAt(event.position);
        if (band < 0)
            band = selectedBand;

        selectedBand = band;
        auto& b = panel.current.eq[static_cast<size_t>(band)];
        b.q *= wheel.deltaY > 0.0f ? 1.12f : 1.0f / 1.12f;
        panel.commit();
    }

private:
    juce::Rectangle<float> plotArea() const
    {
        return getLocalBounds().toFloat().reduced(6.0f).withTrimmedLeft(26.0f).withTrimmedBottom(12.0f);
    }

    float freqToX(float f) const
    {
        const auto plot = plotArea();
        const auto position = std::log10(juce::jlimit(fx::kMinFreq, fx::kMaxFreq, f) / fx::kMinFreq) / 3.0f;   // 20 Hz to 20 kHz is three decades
        return plot.getX() + position * plot.getWidth();
    }

    float xToFreq(float x) const
    {
        const auto plot = plotArea();
        const auto position = juce::jlimit(0.0f, 1.0f, (x - plot.getX()) / juce::jmax(1.0f, plot.getWidth()));
        return fx::kMinFreq * std::pow(10.0f, position * 3.0f);
    }

    float gainToY(float gain) const
    {
        const auto plot = plotArea();
        return plot.getBottom() - (gain + fx::kMaxEqGain) / (2.0f * fx::kMaxEqGain) * plot.getHeight();
    }

    float yToGain(float y) const
    {
        const auto plot = plotArea();
        return juce::jlimit(-fx::kMaxEqGain, fx::kMaxEqGain,
                            (plot.getBottom() - y) / juce::jmax(1.0f, plot.getHeight()) * 2.0f * fx::kMaxEqGain - fx::kMaxEqGain);
    }

    int bandAt(juce::Point<float> point) const
    {
        auto best = -1;
        auto bestDistance = 14.0f;
        for (int band = 0; band < fx::kEqBands; ++band)
        {
            const auto& b = panel.current.eq[static_cast<size_t>(band)];
            const auto distance = point.getDistanceFrom({ freqToX(b.freq), gainToY(b.gain) });
            if (distance < bestDistance)
            {
                bestDistance = distance;
                best = band;
            }
        }
        return best;
    }

    static constexpr int fftOrder = 10;
    static constexpr int fftSize = 1 << fftOrder;

    FxPanel& panel;
    int dragging = -1;
    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { static_cast<size_t>(fftSize), juce::dsp::WindowingFunction<float>::hann };
    std::array<float, fftSize> rawScope {};
    std::array<float, fftSize * 2> fftData {};
    std::array<float, 160> spectrumPoints {};
    bool hasSpectrumEnergy = false;
    bool wasSpectrumEnergy = false;
};

//==============================================================================
FxPanel::FxPanel(FrankensteinAudioProcessor& processorToUse) : processor(processorToUse)
{
    graph = std::make_unique<EqGraph>(*this);
    addAndMakeVisible(*graph);

    for (int i = 1; i <= FrankensteinAudioProcessor::channelCount; ++i)
        trackBox.addItem("Track " + juce::String(i), i);
    trackBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
    trackBox.setColour(juce::ComboBox::textColourId, textColour);
    trackBox.setColour(juce::ComboBox::outlineColourId, lineColour);
    trackBox.setColour(juce::ComboBox::arrowColourId, accent);
    trackBox.setColour(juce::PopupMenu::backgroundColourId, panel);
    trackBox.setColour(juce::PopupMenu::textColourId, textColour);
    trackBox.setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.darker(0.65f));
    trackBox.setTooltip("Every track has its own EQ and compressor. This is the track being edited");
    trackBox.onChange = [this]
    {
        if (updating)
            return;
        setTrack(trackBox.getSelectedId() - 1);
        if (onTrackChanged)
            onTrackChanged(track);
    };
    addAndMakeVisible(trackBox);

    for (auto* button : { &eqOnButton, &compOnButton })
    {
        styleFxButton(*button, true);
        addAndMakeVisible(*button);
    }
    for (auto* button : { &resetEqButton, &resetCompButton, &closeButton })
    {
        styleFxButton(*button, false);
        addAndMakeVisible(*button);
    }

    eqOnButton.onClick = [this] { if (!updating) { current.eqOn = eqOnButton.getToggleState(); commit(); } };
    compOnButton.onClick = [this] { if (!updating) { current.compOn = compOnButton.getToggleState(); commit(); } };
    resetEqButton.onClick = [this] { current.resetEq(); commit(); };
    resetCompButton.onClick = [this] { current.resetComp(); commit(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };

    // The selected EQ point's own controls, for exact values.
    for (auto* label : { &bandLabel, &freqLabel, &gainLabel, &qLabel })
    {
        styleFxLabel(*label);
        addAndMakeVisible(*label);
    }

    freqSlider.setRange(fx::kMinFreq, fx::kMaxFreq, 1.0);
    freqSlider.setSkewFactorFromMidPoint(1000.0);
    gainSlider.setRange(-fx::kMaxEqGain, fx::kMaxEqGain, 0.1);
    qSlider.setRange(0.2, 10.0, 0.01);
    qSlider.setSkewFactorFromMidPoint(1.0);
    gainSlider.setDoubleClickReturnValue(true, 0.0);
    qSlider.setDoubleClickReturnValue(true, 1.0);
    freqSlider.setDoubleClickReturnValue(true, 1000.0);

    for (auto* slider : { &freqSlider, &gainSlider, &qSlider })
    {
        styleFxSlider(*slider);
        addAndMakeVisible(*slider);
    }

    freqSlider.onValueChange = [this] { if (!updating) { current.eq[static_cast<size_t>(graph->selectedBand)].freq = static_cast<float>(freqSlider.getValue()); commit(false); } };
    gainSlider.onValueChange = [this] { if (!updating) { current.eq[static_cast<size_t>(graph->selectedBand)].gain = static_cast<float>(gainSlider.getValue()); commit(false); } };
    qSlider.onValueChange = [this] { if (!updating) { current.eq[static_cast<size_t>(graph->selectedBand)].q = static_cast<float>(qSlider.getValue()); commit(false); } };

    // Crossover points between the compressor's bands.
    for (size_t i = 0; i < crossoverSliders.size(); ++i)
    {
        styleFxLabel(crossoverLabels[i]);
        addAndMakeVisible(crossoverLabels[i]);
        crossoverSliders[i].setRange(40.0, 18000.0, 1.0);
        crossoverSliders[i].setSkewFactorFromMidPoint(1000.0);
        crossoverSliders[i].setDoubleClickReturnValue(true, i == 0 ? 120.0 : (i == 1 ? 1000.0 : 6000.0));
        styleFxSlider(crossoverSliders[i]);
        addAndMakeVisible(crossoverSliders[i]);
        crossoverSliders[i].onValueChange = [this, i]
        {
            if (updating)
                return;
            current.crossover[i] = static_cast<float>(crossoverSliders[i].getValue());
            commit();      // keeping the crossovers in order can move the others
        };
    }

    // High-pass / low-pass filters (each has a switch, a frequency and a Q).
    for (auto* button : { &hpfOnButton, &lpfOnButton })
    {
        styleFxButton(*button, true);
        addAndMakeVisible(*button);
    }
    hpfOnButton.setTooltip("High-pass filter: cuts everything below the frequency (12 dB per octave)");
    lpfOnButton.setTooltip("Low-pass filter: cuts everything above the frequency (12 dB per octave)");
    for (auto* label : { &hpfFreqLabel, &hpfQLabel, &lpfFreqLabel, &lpfQLabel })
    {
        styleFxLabel(*label);
        addAndMakeVisible(*label);
    }
    for (auto* slider : { &hpfFreqSlider, &lpfFreqSlider })
    {
        slider->setRange(fx::kMinFreq, fx::kMaxFreq, 1.0);
        slider->setSkewFactorFromMidPoint(1000.0);
    }
    for (auto* slider : { &hpfQSlider, &lpfQSlider })
    {
        slider->setRange(0.3, 10.0, 0.01);
        slider->setSkewFactorFromMidPoint(1.0);
        slider->setDoubleClickReturnValue(true, 0.707);
    }
    hpfFreqSlider.setDoubleClickReturnValue(true, 80.0);
    lpfFreqSlider.setDoubleClickReturnValue(true, 12000.0);
    for (auto* slider : { &hpfFreqSlider, &hpfQSlider, &lpfFreqSlider, &lpfQSlider })
    {
        styleFxSlider(*slider);
        addAndMakeVisible(*slider);
    }

    hpfOnButton.onClick = [this] { if (!updating) { current.hpf.on = hpfOnButton.getToggleState(); commit(false); } };
    lpfOnButton.onClick = [this] { if (!updating) { current.lpf.on = lpfOnButton.getToggleState(); commit(false); } };
    hpfFreqSlider.onValueChange = [this] { if (!updating) { current.hpf.freq = static_cast<float>(hpfFreqSlider.getValue()); commit(false); } };
    hpfQSlider.onValueChange = [this] { if (!updating) { current.hpf.q = static_cast<float>(hpfQSlider.getValue()); commit(false); } };
    lpfFreqSlider.onValueChange = [this] { if (!updating) { current.lpf.freq = static_cast<float>(lpfFreqSlider.getValue()); commit(false); } };
    lpfQSlider.onValueChange = [this] { if (!updating) { current.lpf.q = static_cast<float>(lpfQSlider.getValue()); commit(false); } };

    // Four compressor bands, five controls each.
    for (size_t band = 0; band < fx::kCompBands; ++band)
    {
        for (size_t param = 0; param < paramsPerBand; ++param)
        {
            const auto& spec = kParams[param];
            auto& slider = compSliders[band][param];
            slider.setRange(spec.minimum, spec.maximum, spec.step);
            if (spec.skewMidPoint > spec.minimum && spec.skewMidPoint < spec.maximum)
                slider.setSkewFactorFromMidPoint(spec.skewMidPoint);
            slider.setDoubleClickReturnValue(true, spec.defaultValue);
            styleFxSlider(slider);
            addAndMakeVisible(slider);

            styleFxLabel(compLabels[band][param]);
            addAndMakeVisible(compLabels[band][param]);

            slider.onValueChange = [this, band, param]
            {
                if (updating)
                    return;
                auto& b = current.comp[band];
                const auto value = static_cast<float>(compSliders[band][param].getValue());
                switch (param)
                {
                    case 0: b.threshold = value; break;
                    case 1: b.ratio = value; break;
                    case 2: b.attack = value; break;
                    case 3: b.release = value; break;
                    default: b.makeup = value; break;
                }
                commit(false);
            };
        }

        bypassButtons[band].setButtonText("BYPASS");
        styleFxButton(bypassButtons[band], true);
        addAndMakeVisible(bypassButtons[band]);
        bypassButtons[band].onClick = [this, band]
        {
            if (updating)
                return;
            current.comp[band].bypass = bypassButtons[band].getToggleState();
            commit(false);
        };
    }

    // ---- The page switch, the track's own output, and page 2 ----------------------------------
    for (auto* button : { &eqPageButton, &fxPageButton })
    {
        styleFxButton(*button, true);
        addAndMakeVisible(*button);
    }
    eqPageButton.onClick = [this] { showPage(0); };
    fxPageButton.onClick = [this] { showPage(1); };

    styleFxButton(ownOutputButton, true);
    ownOutputButton.setTooltip("Send this track only to its own output (\"Track n\" in your DAW) and take it out of the main mix. "
                               "Needs that output switched on in the DAW; otherwise the track stays in the main mix");
    addAndMakeVisible(ownOutputButton);
    ownOutputButton.onClick = [this]
    {
        if (updating)
            return;
        if (auto* parameter = processor.parameters.getParameter("direct" + juce::String(track + 1)))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(ownOutputButton.getToggleState() ? 1.0f : 0.0f);
            parameter->endChangeGesture();
        }
    };

    styleFxButton(monoButton, true);
    monoButton.setTooltip("Stereo / mono output of this track: in mono both sides carry the average of left and right, after all effects");
    addAndMakeVisible(monoButton);
    monoButton.onClick = [this] { if (!updating) { current.mono = monoButton.getToggleState(); commit(); } };

    styleFxLabel(panLabel);
    addAndMakeVisible(panLabel);
    panSlider.setRange(-1.0, 1.0, 0.01);
    panSlider.setDoubleClickReturnValue(true, 0.0);
    styleFxSlider(panSlider);
    addAndMakeVisible(panSlider);
    panSlider.setTooltip("Pan this track left or right (double-click: centre)");
    panSlider.onValueChange = [this]
    {
        if (updating)
            return;
        current.pan = static_cast<float>(panSlider.getValue());
        panLabel.setText(panText(current.pan), juce::dontSendNotification);
        commit(false);
    };

    styleFxLabel(widthLabel);
    widthLabel.setText("WIDTH: 100%", juce::dontSendNotification);
    addAndMakeVisible(widthLabel);
    widthSlider.setRange(0.0, 2.0, 0.01);
    widthSlider.setValue(1.0, juce::dontSendNotification);
    widthSlider.setDoubleClickReturnValue(true, 1.0);
    styleFxSlider(widthSlider);
    widthSlider.setTooltip("Stereo wideness (0% = mono, 100% = normal, 200% = extra wide)");
    widthSlider.onValueChange = [this]
    {
        if (updating)
            return;
        current.width = static_cast<float>(widthSlider.getValue());
        widthLabel.setText("WIDTH: " + juce::String(juce::roundToInt(current.width * 100.0f)) + "%", juce::dontSendNotification);
    widthMeter.setLevel(current.width * 0.5f);
        widthMeter.setLevel(current.width * 0.5f);
        commit(false);
    };
    addAndMakeVisible(widthSlider);
    addAndMakeVisible(widthMeter);


    styleFxButton(soloButton, true);
    soloButton.setTooltip("Solo this track (the same solo switch as in the main window)");
    addAndMakeVisible(soloButton);
    soloButton.onClick = [this]
    {
        if (updating)
            return;
        if (auto* parameter = processor.parameters.getParameter("solo" + juce::String(track + 1)))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(soloButton.getToggleState() ? 1.0f : 0.0f);
            parameter->endChangeGesture();
        }
    };

    styleFxButton(testToneButton, false);
    testToneButton.setTooltip("Plays a one-second tone on this track's own output only, to check the routing in your DAW");
    testToneButton.onClick = [this] { processor.requestOutputTest(track); };
    addAndMakeVisible(testToneButton);

    outputStatusLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    outputStatusLabel.setJustificationType(juce::Justification::centredRight);
    outputStatusLabel.setTooltip("Whether your DAW has switched on this track's own output. Route it to a mixer channel in the DAW");
    addAndMakeVisible(outputStatusLabel);

    styleFxButton(resetEffectsButton, false);
    addAndMakeVisible(resetEffectsButton);
    resetEffectsButton.onClick = [this] { current.resetEffects(); commit(); };

    for (auto* button : { &satOnButton, &echoOnButton, &reverbOnButton, &echoSyncButton, &echoPingPongButton })
    {
        styleFxButton(*button, true);
        addAndMakeVisible(*button);
    }
    satOnButton.setTooltip("Soft-clipping distortion. Runs at twice the sample rate so it does not alias");
    echoOnButton.setTooltip("Stereo delay. After the compressor, before the reverb");
    reverbOnButton.setTooltip("Reverb. The last effect in the chain");
    echoSyncButton.setTooltip("On: the echo time is a number of tracker lines, so it follows the tempo. Off: the time is in milliseconds");
    echoPingPongButton.setTooltip("The repeats bounce between left and right");

    satOnButton.onClick = [this] { if (!updating) { current.sat.on = satOnButton.getToggleState(); commit(false); } };
    echoOnButton.onClick = [this] { if (!updating) { current.echo.on = echoOnButton.getToggleState(); commit(false); } };
    reverbOnButton.onClick = [this] { if (!updating) { current.reverb.on = reverbOnButton.getToggleState(); commit(false); } };
    echoSyncButton.onClick = [this] { if (!updating) { current.echo.sync = echoSyncButton.getToggleState(); commit(); } };
    echoPingPongButton.onClick = [this] { if (!updating) { current.echo.pingPong = echoPingPongButton.getToggleState(); commit(false); } };

    const auto setUp = [this](auto& sliders, auto& labels, const ParamSpec* specs, auto onChange)
    {
        for (size_t i = 0; i < effectParams; ++i)
        {
            auto& slider = sliders[i];
            slider.setRange(specs[i].minimum, specs[i].maximum, specs[i].step);
            if (specs[i].skewMidPoint > specs[i].minimum && specs[i].skewMidPoint < specs[i].maximum)
                slider.setSkewFactorFromMidPoint(specs[i].skewMidPoint);
            slider.setDoubleClickReturnValue(true, specs[i].defaultValue);
            styleFxSlider(slider);
            addAndMakeVisible(slider);
            styleFxLabel(labels[i]);
            addAndMakeVisible(labels[i]);
            slider.onValueChange = [this, i, onChange, &sliders]
            {
                if (updating)
                    return;
                onChange(i, static_cast<float>(sliders[i].getValue()));
                commit(false);
            };
        }
    };

    setUp(satSliders, satLabels, kSatParams, [this](size_t i, float v)
    {
        auto& s = current.sat;
        switch (i) { case 0: s.drive = v; break; case 1: s.warmth = v; break; case 2: s.tone = v; break; case 3: s.mix = v; break; default: s.output = v; break; }
    });
    setUp(echoSliders, echoLabels, kEchoParams, [this](size_t i, float v)
    {
        auto& e = current.echo;
        switch (i) { case 0: e.timeMs = v; break; case 1: e.lines = juce::roundToInt(v); break; case 2: e.feedback = v; break; case 3: e.tone = v; break; default: e.mix = v; break; }
    });
    setUp(reverbSliders, reverbLabels, kReverbParams, [this](size_t i, float v)
    {
        auto& r = current.reverb;
        switch (i) { case 0: r.size = v; break; case 1: r.damping = v; break; case 2: r.preDelay = v; break; case 3: r.width = v; break; default: r.mix = v; break; }
    });

    for (auto* button : { &delayOnButton, &chorusOnButton, &phaserOnButton })
    {
        styleFxButton(*button, true);
        addAndMakeVisible(*button);
    }
    delayOnButton.setTooltip("Stereo digital delay with left/right time spread. After the reverb");
    chorusOnButton.setTooltip("Stereo modulated chorus for width and movement");
    phaserOnButton.setTooltip("4-stage stereo all-pass phaser with feedback");
    delayOnButton.onClick = [this] { if (!updating) { current.delay.on = delayOnButton.getToggleState(); commit(false); } };
    chorusOnButton.onClick = [this] { if (!updating) { current.chorus.on = chorusOnButton.getToggleState(); commit(false); } };
    phaserOnButton.onClick = [this] { if (!updating) { current.phaser.on = phaserOnButton.getToggleState(); commit(false); } };

    const auto setUpMod = [this](auto& sliders, auto& labels, const ParamSpec* specs, auto onChange)
    {
        for (size_t i = 0; i < modEffectParams; ++i)
        {
            auto& slider = sliders[i];
            slider.setRange(specs[i].minimum, specs[i].maximum, specs[i].step);
            if (specs[i].skewMidPoint > specs[i].minimum && specs[i].skewMidPoint < specs[i].maximum)
                slider.setSkewFactorFromMidPoint(specs[i].skewMidPoint);
            slider.setDoubleClickReturnValue(true, specs[i].defaultValue);
            styleFxSlider(slider);
            addAndMakeVisible(slider);
            styleFxLabel(labels[i]);
            addAndMakeVisible(labels[i]);
            slider.onValueChange = [this, i, onChange, &sliders]
            {
                if (updating)
                    return;
                onChange(i, static_cast<float>(sliders[i].getValue()));
                commit(false);
            };
        }
    };

    setUpMod(delaySliders, delayLabels, kDelayParams, [this](size_t i, float v)
    {
        auto& d = current.delay;
        switch (i) { case 0: d.timeMs = v; break; case 1: d.feedback = v; break; case 2: d.spread = v; break; default: d.mix = v; break; }
    });
    setUpMod(chorusSliders, chorusLabels, kChorusParams, [this](size_t i, float v)
    {
        auto& c = current.chorus;
        switch (i) { case 0: c.rate = v; break; case 1: c.depth = v; break; case 2: c.delayMs = v; break; default: c.mix = v; break; }
    });
    setUpMod(phaserSliders, phaserLabels, kPhaserParams, [this](size_t i, float v)
    {
        auto& p = current.phaser;
        switch (i) { case 0: p.rate = v; break; case 1: p.depth = v; break; case 2: p.feedback = v; break; default: p.mix = v; break; }
    });

    // Which controls belong to which page.
    for (auto* component : std::initializer_list<juce::Component*> { graph.get(), &eqOnButton, &compOnButton, &resetEqButton, &resetCompButton,
                                                                      &bandLabel, &freqLabel, &gainLabel, &qLabel, &freqSlider, &gainSlider, &qSlider })
        pageOne.push_back(component);
    for (auto* component : std::initializer_list<juce::Component*> { &hpfOnButton, &lpfOnButton, &hpfFreqLabel, &hpfQLabel, &lpfFreqLabel, &lpfQLabel,
                                                                      &hpfFreqSlider, &hpfQSlider, &lpfFreqSlider, &lpfQSlider })
        pageOne.push_back(component);
    for (size_t i = 0; i < crossoverSliders.size(); ++i)
    {
        pageOne.push_back(&crossoverSliders[i]);
        pageOne.push_back(&crossoverLabels[i]);
    }
    for (size_t band = 0; band < fx::kCompBands; ++band)
    {
        pageOne.push_back(&bypassButtons[band]);
        for (size_t param = 0; param < paramsPerBand; ++param)
        {
            pageOne.push_back(&compSliders[band][param]);
            pageOne.push_back(&compLabels[band][param]);
        }
    }

    for (auto* component : std::initializer_list<juce::Component*> { &resetEffectsButton, &satOnButton, &echoOnButton, &reverbOnButton, &echoSyncButton, &echoPingPongButton })
        pageTwo.push_back(component);
    for (size_t i = 0; i < effectParams; ++i)
        for (auto* component : std::initializer_list<juce::Component*> { &satSliders[i], &satLabels[i], &echoSliders[i], &echoLabels[i], &reverbSliders[i], &reverbLabels[i] })
            pageTwo.push_back(component);
    for (auto* component : std::initializer_list<juce::Component*> { &delayOnButton, &chorusOnButton, &phaserOnButton })
        pageTwo.push_back(component);
    for (size_t i = 0; i < modEffectParams; ++i)
        for (auto* component : std::initializer_list<juce::Component*> { &delaySliders[i], &delayLabels[i], &chorusSliders[i], &chorusLabels[i], &phaserSliders[i], &phaserLabels[i] })
            pageTwo.push_back(component);

    setTrack(0);
    showPage(0);
}

void FxPanel::showPage(int newPage)
{
    page = juce::jlimit(0, 1, newPage);
    for (auto* component : pageOne)
        component->setVisible(page == 0);
    for (auto* component : pageTwo)
        component->setVisible(page == 1);

    eqPageButton.setToggleState(page == 0, juce::dontSendNotification);
    fxPageButton.setToggleState(page == 1, juce::dontSendNotification);
    refreshControls();       // also decides whether the echo shows its time or its line count
    repaint();
}

FxPanel::~FxPanel()
{
    stopTimer();
    for (auto* s : { &freqSlider, &gainSlider, &qSlider,
                     &hpfFreqSlider, &hpfQSlider, &lpfFreqSlider, &lpfQSlider,
                     &panSlider, &widthSlider })
        s->setLookAndFeel(nullptr);
    for (auto& s : crossoverSliders)
        s.setLookAndFeel(nullptr);
    for (auto& band : compSliders)
        for (auto& s : band)
            s.setLookAndFeel(nullptr);
    for (auto& s : satSliders)
        s.setLookAndFeel(nullptr);
    for (auto& s : echoSliders)
        s.setLookAndFeel(nullptr);
    for (auto& s : reverbSliders)
        s.setLookAndFeel(nullptr);
    for (auto& s : delaySliders)
        s.setLookAndFeel(nullptr);
    for (auto& s : chorusSliders)
        s.setLookAndFeel(nullptr);
    for (auto& s : phaserSliders)
        s.setLookAndFeel(nullptr);
    for (auto* b : { &eqOnButton, &compOnButton, &resetEqButton, &resetCompButton,
                     &closeButton, &hpfOnButton, &lpfOnButton,
                     &eqPageButton, &fxPageButton, &ownOutputButton,
                     &monoButton, &soloButton, &resetEffectsButton, &testToneButton,
                     &satOnButton, &echoOnButton, &reverbOnButton,
                     &echoSyncButton, &echoPingPongButton,
                     &delayOnButton, &chorusOnButton, &phaserOnButton })
        b->setLookAndFeel(nullptr);
    for (auto& b : bypassButtons)
        b.setLookAndFeel(nullptr);
}

void FxPanel::visibilityChanged()
{
    if (isVisible())
        startTimerHz(20);
    else
        stopTimer();
}

void FxPanel::setTrack(int newTrack)
{
    track = juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, newTrack);
    current = processor.getTrackFx(track);
    shownReduction.fill(0.0f);
    refreshControls();
    refreshOutputStatus(true);
}

void FxPanel::commit(bool refresh)
{
    current.sanitize();
    processor.setTrackFx(track, current);
    if (refresh)
        refreshControls();
    else
        refreshLabels();
}

double FxPanel::sampleRate() const
{
    return juce::jmax(1.0, processor.getSampleRate());
}

juce::String FxPanel::bandName(int band) const
{
    static const char* names[] = { "LOW", "LOW MID", "HIGH MID", "HIGH" };
    return names[juce::jlimit(0, 3, band)];
}

juce::String FxPanel::panText(float pan)
{
    if (std::abs(pan) < 0.005f) return "PAN: CENTRE";
    return "PAN: " + juce::String(juce::roundToInt(std::abs(pan) * 100.0f)) + (pan < 0 ? "% L" : "% R");
}

void FxPanel::syncSoloButton()
{
    if (auto* p = processor.parameters.getParameter("solo" + juce::String(track + 1)))
        soloButton.setToggleState(p->getValue() >= 0.5f, juce::dontSendNotification);
}

void FxPanel::refreshOutputStatus(bool force)
{
    const auto* bus = processor.getBus(false, track + 1);
    const bool enabled = bus != nullptr && bus->isEnabled();
    if (force || enabled != outputWasActive)
    {
        outputWasActive = enabled;
        outputStatusLabel.setText(enabled ? "OUTPUT ACTIVE" : "OUTPUT DISABLED IN HOST", juce::dontSendNotification);
        outputStatusLabel.setColour(juce::Label::textColourId, enabled ? accent : dimText);
    }
    const bool newUpdating = updating;
    updating = true;
    if (auto* p = processor.parameters.getParameter("direct" + juce::String(track + 1)))
        ownOutputButton.setToggleState(p->getValue() >= 0.5f, juce::dontSendNotification);
    syncSoloButton();
    updating = newUpdating;
}

void FxPanel::refreshControls()
{
    const bool oldUpdating = updating;
    updating = true;
    trackBox.setSelectedId(track + 1, juce::dontSendNotification);
    eqOnButton.setToggleState(current.eqOn, juce::dontSendNotification);
    compOnButton.setToggleState(current.compOn, juce::dontSendNotification);
    hpfOnButton.setToggleState(current.hpf.on, juce::dontSendNotification);
    lpfOnButton.setToggleState(current.lpf.on, juce::dontSendNotification);
    hpfFreqSlider.setValue(current.hpf.freq, juce::dontSendNotification);
    hpfQSlider.setValue(current.hpf.q, juce::dontSendNotification);
    lpfFreqSlider.setValue(current.lpf.freq, juce::dontSendNotification);
    lpfQSlider.setValue(current.lpf.q, juce::dontSendNotification);
    const auto& eq = current.eq[static_cast<size_t>(juce::jlimit(0, fx::kEqBands - 1, graph->selectedBand))];
    freqSlider.setValue(eq.freq, juce::dontSendNotification);
    gainSlider.setValue(eq.gain, juce::dontSendNotification);
    qSlider.setValue(eq.q, juce::dontSendNotification);
    for (size_t i = 0; i < crossoverSliders.size(); ++i)
        crossoverSliders[i].setValue(current.crossover[i], juce::dontSendNotification);
    for (size_t band = 0; band < compSliders.size(); ++band)
    {
        const auto& b = current.comp[band];
        const double values[5] { b.threshold, b.ratio, b.attack, b.release, b.makeup };
        for (size_t i = 0; i < paramsPerBand; ++i)
            compSliders[band][i].setValue(values[i], juce::dontSendNotification);
        bypassButtons[band].setToggleState(b.bypass, juce::dontSendNotification);
    }
    monoButton.setToggleState(current.mono, juce::dontSendNotification);
    monoButton.setButtonText(current.mono ? "MONO" : "STEREO");
    panSlider.setValue(current.pan, juce::dontSendNotification);
    widthSlider.setValue(current.width, juce::dontSendNotification);
    widthLabel.setText("WIDTH: " + juce::String(juce::roundToInt(current.width * 100.0f)) + "%", juce::dontSendNotification);
    satOnButton.setToggleState(current.sat.on, juce::dontSendNotification);
    echoOnButton.setToggleState(current.echo.on, juce::dontSendNotification);
    reverbOnButton.setToggleState(current.reverb.on, juce::dontSendNotification);
    echoSyncButton.setToggleState(current.echo.sync, juce::dontSendNotification);
    echoPingPongButton.setToggleState(current.echo.pingPong, juce::dontSendNotification);
    const double s[5] { current.sat.drive, current.sat.warmth, current.sat.tone, current.sat.mix, current.sat.output };
    const double e[5] { current.echo.timeMs, static_cast<double>(current.echo.lines), current.echo.feedback, current.echo.tone, current.echo.mix };
    const double r[5] { current.reverb.size, current.reverb.damping, current.reverb.preDelay, current.reverb.width, current.reverb.mix };
    for (size_t i = 0; i < effectParams; ++i)
    {
        satSliders[i].setValue(s[i], juce::dontSendNotification);
        echoSliders[i].setValue(e[i], juce::dontSendNotification);
        reverbSliders[i].setValue(r[i], juce::dontSendNotification);
        echoSliders[i].setVisible(page == 1 && (i != 0 || !current.echo.sync) && (i != 1 || current.echo.sync));
        echoLabels[i].setVisible(echoSliders[i].isVisible());
    }
    delayOnButton.setToggleState(current.delay.on, juce::dontSendNotification);
    chorusOnButton.setToggleState(current.chorus.on, juce::dontSendNotification);
    phaserOnButton.setToggleState(current.phaser.on, juce::dontSendNotification);
    const double d[4] { current.delay.timeMs, current.delay.feedback, current.delay.spread, current.delay.mix };
    const double c[4] { current.chorus.rate, current.chorus.depth, current.chorus.delayMs, current.chorus.mix };
    const double p[4] { current.phaser.rate, current.phaser.depth, current.phaser.feedback, current.phaser.mix };
    for (size_t i = 0; i < modEffectParams; ++i)
    {
        delaySliders[i].setValue(d[i], juce::dontSendNotification);
        chorusSliders[i].setValue(c[i], juce::dontSendNotification);
        phaserSliders[i].setValue(p[i], juce::dontSendNotification);
    }
    widthMeter.setLevel(current.width * 0.5f);
    refreshOutputStatus(false);
    refreshLabels();
    graph->repaint();
    updating = oldUpdating;
}

void FxPanel::refreshLabels()
{
    const auto band = juce::jlimit(0, fx::kEqBands - 1, graph->selectedBand);
    bandLabel.setText("EQ BAND " + juce::String(band + 1), juce::dontSendNotification);
    const auto& b = current.eq[static_cast<size_t>(band)];
    freqLabel.setText("FREQ  " + formatFreq(b.freq), juce::dontSendNotification);
    gainLabel.setText("GAIN  " + juce::String(b.gain, 1) + " dB", juce::dontSendNotification);
    qLabel.setText("Q  " + juce::String(b.q, 2), juce::dontSendNotification);
    hpfFreqLabel.setText("HPF  " + formatFreq(current.hpf.freq), juce::dontSendNotification);
    hpfQLabel.setText("Q " + juce::String(current.hpf.q, 2), juce::dontSendNotification);
    lpfFreqLabel.setText("LPF  " + formatFreq(current.lpf.freq), juce::dontSendNotification);
    lpfQLabel.setText("Q " + juce::String(current.lpf.q, 2), juce::dontSendNotification);
    for (size_t i = 0; i < crossoverLabels.size(); ++i)
        crossoverLabels[i].setText("CROSSOVER " + juce::String(i + 1) + "  " + formatFreq(current.crossover[i]), juce::dontSendNotification);
    for (size_t bandIndex = 0; bandIndex < compLabels.size(); ++bandIndex)
        for (size_t i = 0; i < paramsPerBand; ++i)
            compLabels[bandIndex][i].setText(juce::String(kParams[i].name) + "  " + juce::String(compSliders[bandIndex][i].getValue(), i == 0 || i == 4 ? 1 : 0) + kParams[i].suffix, juce::dontSendNotification);
    panLabel.setText(panText(current.pan), juce::dontSendNotification);
    for (size_t i = 0; i < effectParams; ++i)
    {
        satLabels[i].setText(juce::String(kSatParams[i].name) + "  " + juce::String(satSliders[i].getValue(), 1) + kSatParams[i].suffix, juce::dontSendNotification);
        echoLabels[i].setText(juce::String(kEchoParams[i].name) + "  " + juce::String(echoSliders[i].getValue(), 1) + kEchoParams[i].suffix, juce::dontSendNotification);
        reverbLabels[i].setText(juce::String(kReverbParams[i].name) + "  " + juce::String(reverbSliders[i].getValue(), 1) + kReverbParams[i].suffix, juce::dontSendNotification);
    }
    for (size_t i = 0; i < modEffectParams; ++i)
    {
        delayLabels[i].setText(juce::String(kDelayParams[i].name) + "  " + juce::String(delaySliders[i].getValue(), 1) + kDelayParams[i].suffix, juce::dontSendNotification);
        chorusLabels[i].setText(juce::String(kChorusParams[i].name) + "  " + juce::String(chorusSliders[i].getValue(), i == 0 ? 2 : 1) + kChorusParams[i].suffix, juce::dontSendNotification);
        phaserLabels[i].setText(juce::String(kPhaserParams[i].name) + "  " + juce::String(phaserSliders[i].getValue(), i == 0 ? 2 : 1) + kPhaserParams[i].suffix, juce::dontSendNotification);
    }
    graph->repaint();
}

void FxPanel::timerCallback()
{
    if (!isShowing()) return;
    if (processor.consumeFxUiDirty(track))
    {
        current = processor.getTrackFx(track);
        refreshControls();
    }
    if (page == 0 && graph != nullptr)
        graph->updateSpectrum();
    refreshOutputStatus(false);
}

void FxPanel::paint(juce::Graphics& g)
{
    g.fillAll(background);
    g.setColour(lineColour);
    g.drawRect(getLocalBounds(), 1);
    g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
    g.setColour(textColour);
    if (page == 0)
    {
        g.drawText("EQUALIZER", eqTitleArea, juce::Justification::centredLeft);
        g.drawText("4-BAND COMPRESSOR", compTitleArea, juce::Justification::centredLeft);
        for (size_t i = 0; i < bandHeaders.size(); ++i)
            g.drawText(bandName(static_cast<int>(i)), bandHeaders[i], juce::Justification::centredLeft);
    }
    else
    {
        const char* titles[3] { "SATURATION", "ECHO", "REVERB" };
        for (size_t i = 0; i < effectHeaders.size(); ++i)
            g.drawText(titles[i], effectHeaders[i], juce::Justification::centredLeft);
        g.setColour(lineColour);
        if (!modEffectHeaders[0].isEmpty())
            g.drawHorizontalLine(modEffectHeaders[0].getY() - 10, 12.0f, static_cast<float>(getWidth() - 12));
        g.setColour(textColour);
        const char* modTitles[3] { "DELAY", "CHORUS", "PHASER" };
        for (size_t i = 0; i < modEffectHeaders.size(); ++i)
            g.drawText(modTitles[i], modEffectHeaders[i], juce::Justification::centredLeft);
        g.setColour(dimText);
        g.drawFittedText("SIGNAL: EQ > SATURATION > COMPRESSOR > ECHO > REVERB > DELAY > CHORUS > PHASER", orderNoteArea, juce::Justification::centredLeft, 1);
    }
}


void FxPanel::resized()
{
    const int w = getWidth(), h = getHeight();
    const int margin = 12, gap = 8;
    const int field = juce::jmax(70, (w - margin * 2 - gap * 7) / 8);
    int x = margin;
    trackBox.setBounds(x, 10, juce::jmax(80, field), 26); x += field + gap;
    eqPageButton.setBounds(x, 10, juce::jmax(100, field * 2), 26); x += field * 2 + gap;
    fxPageButton.setBounds(x, 10, juce::jmax(110, field * 2), 26); x += field * 2 + gap;
    closeButton.setBounds(juce::jmax(margin, w - 78), 10, 66, 26);
    int ux = margin;
    const int controlW = juce::jmax(54, (w - margin * 2 - gap * 6) / 7);
    for (auto* control : { &ownOutputButton, &monoButton, &soloButton, &testToneButton })
    {
        control->setBounds(ux, 44, controlW, 25);
        ux += controlW + gap;
    }
    panLabel.setBounds(ux, 44, controlW, 12);
    panSlider.setBounds(ux, 56, controlW, 14); ux += controlW + gap;
    widthLabel.setBounds(ux, 44, controlW, 12);
    widthSlider.setBounds(ux, 56, juce::jmax(30, controlW - 44), 14);
    widthMeter.setBounds(ux + controlW - 40, 58, 40, 10); ux += controlW + gap;
    outputStatusLabel.setBounds(ux, 44, juce::jmax(90, w - ux - margin), 25);
    const int y = 80;
    const int leftW = juce::jmax(160, w * 44 / 100);
    eqTitleArea = {margin, y, leftW, 20};
    graph->setBounds(margin, y + 23, leftW, juce::jmax(75, h / 3));
    const int below = graph->getBottom() + 8;
    const int row = 24;
    bandLabel.setBounds(margin, below, leftW, row);
    std::array<juce::Label*, 3> eqLabs { &freqLabel, &gainLabel, &qLabel };
    std::array<WheelSlider*, 3> eqSliders { &freqSlider, &gainSlider, &qSlider };
    for (int i = 0; i < 3; ++i)
    {
        const int col = margin + i * leftW / 3;
        eqLabs[static_cast<size_t>(i)]->setBounds(col, below + 25, leftW / 3 - 4, 18);
        eqSliders[static_cast<size_t>(i)]->setBounds(col, below + 44, leftW / 3 - 4, row);
    }
    int filterY = below + 74;
    hpfOnButton.setBounds(margin, filterY, 62, 22);
    lpfOnButton.setBounds(margin + leftW / 2, filterY, 62, 22);
    for (int i = 0; i < 4; ++i)
    {
        auto* lab = std::array<juce::Label*, 4> { &hpfFreqLabel, &hpfQLabel, &lpfFreqLabel, &lpfQLabel }[static_cast<size_t>(i)];
        auto* slider = std::array<WheelSlider*, 4> { &hpfFreqSlider, &hpfQSlider, &lpfFreqSlider, &lpfQSlider }[static_cast<size_t>(i)];
        const int cx = margin + i * leftW / 4;
        lab->setBounds(cx, filterY + 25, leftW / 4 - 4, 16);
        slider->setBounds(cx, filterY + 43, leftW / 4 - 4, 20);
    }
    filterY += 74;
    eqOnButton.setBounds(margin, filterY, 80, 23);
    resetEqButton.setBounds(margin + 87, filterY, 90, 23);
    const int rx = margin + leftW + gap * 2;
    const int rightW = juce::jmax(170, w - rx - margin);
    compTitleArea = {rx, y, rightW, 20};
    compOnButton.setBounds(rx, y + 24, rightW / 2 - 4, 23);
    resetCompButton.setBounds(rx + rightW / 2 + 4, y + 24, rightW / 2 - 4, 23);
    for (size_t i = 0; i < crossoverSliders.size(); ++i)
    {
        const int cx = rx + static_cast<int>(i) * rightW / 3;
        crossoverLabels[i].setBounds(cx, y + 54, rightW / 3 - 5, 16);
        crossoverSliders[i].setBounds(cx, y + 73, rightW / 3 - 5, 20);
    }
    const int compStart = y + 103;
    const int bandWidth = juce::jmax(40, rightW / fx::kCompBands);
    for (int band = 0; band < fx::kCompBands; ++band)
    {
        const int cx = rx + band * bandWidth;
        bandHeaders[static_cast<size_t>(band)] = {cx, compStart, bandWidth - 5, 20};
        bypassButtons[static_cast<size_t>(band)].setBounds(cx, compStart + 23, bandWidth - 5, 22);
        for (int i = 0; i < paramsPerBand; ++i)
        {
            const int cy = compStart + 52 + i * 42;
            compLabels[static_cast<size_t>(band)][static_cast<size_t>(i)].setBounds(cx, cy, bandWidth - 5, 16);
            compSliders[static_cast<size_t>(band)][static_cast<size_t>(i)].setBounds(cx, cy + 17, bandWidth - 5, 20);
        }
    }
    // Effects share three responsive columns in two rows on page two.
    const int third = juce::jmax(100, (w - margin * 2 - gap * 2) / 3);
    const int rowStep = (h >= 720) ? 46 : 40;
    std::array<juce::TextButton*, 3> effectOn { &satOnButton, &echoOnButton, &reverbOnButton };
    for (int col = 0; col < 3; ++col)
    {
        const int cx = margin + col * (third + gap);
        effectHeaders[static_cast<size_t>(col)] = {cx, 84, third, 22};
        effectOn[static_cast<size_t>(col)]->setBounds(cx, 108, third, 24);
        for (int i = 0; i < effectParams; ++i)
        {
            auto* lab = col == 0 ? &satLabels[static_cast<size_t>(i)] : (col == 1 ? &echoLabels[static_cast<size_t>(i)] : &reverbLabels[static_cast<size_t>(i)]);
            auto* slider = col == 0 ? &satSliders[static_cast<size_t>(i)] : (col == 1 ? &echoSliders[static_cast<size_t>(i)] : &reverbSliders[static_cast<size_t>(i)]);
            const int cy = 140 + i * rowStep;
            lab->setBounds(cx, cy, third, 16);
            slider->setBounds(cx, cy + 16, third, 21);
        }
    }
    const int row1BtnY = 140 + effectParams * rowStep + 4;
    echoSyncButton.setBounds(margin + third + gap, row1BtnY, third / 2 - 3, 24);
    echoPingPongButton.setBounds(margin + third + gap + third / 2, row1BtnY, third / 2, 24);
    resetEffectsButton.setBounds(margin, row1BtnY, third, 24);

    const int row2HeaderY = row1BtnY + 42;
    std::array<juce::TextButton*, 3> modOn { &delayOnButton, &chorusOnButton, &phaserOnButton };
    for (int col = 0; col < 3; ++col)
    {
        const int cx = margin + col * (third + gap);
        modEffectHeaders[static_cast<size_t>(col)] = {cx, row2HeaderY, third, 22};
        modOn[static_cast<size_t>(col)]->setBounds(cx, row2HeaderY + 24, third, 24);
        for (int i = 0; i < modEffectParams; ++i)
        {
            auto* lab = col == 0 ? &delayLabels[static_cast<size_t>(i)] : (col == 1 ? &chorusLabels[static_cast<size_t>(i)] : &phaserLabels[static_cast<size_t>(i)]);
            auto* slider = col == 0 ? &delaySliders[static_cast<size_t>(i)] : (col == 1 ? &chorusSliders[static_cast<size_t>(i)] : &phaserSliders[static_cast<size_t>(i)]);
            const int cy = row2HeaderY + 56 + i * rowStep;
            lab->setBounds(cx, cy, third, 16);
            slider->setBounds(cx, cy + 16, third, 21);
        }
    }
    const int bottomY = row2HeaderY + 56 + modEffectParams * rowStep + 6;
    orderNoteArea = {margin, juce::jmax(bottomY, h - 28), w - margin * 2, 20};
}
