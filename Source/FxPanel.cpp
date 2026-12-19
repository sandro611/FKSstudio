#include "FxPanel.h"

#include <utility>
#include <array>
#include <cmath>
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

juce::String formatFreq(double f)
{
    if (f >= 1000.0)
        return juce::String(f / 1000.0, f >= 10000.0 ? 1 : 2) + " kHz";
    return juce::String(juce::roundToInt(f)) + " Hz";
}

void styleFxSlider(juce::Slider& slider)
{
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setColour(juce::Slider::trackColourId, accent);
    slider.setColour(juce::Slider::thumbColourId, textColour);
    slider.setColour(juce::Slider::backgroundColourId, panelRaised);
}

void styleFxButton(juce::TextButton& button, bool toggles)
{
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

    FxPanel& panel;
    int dragging = -1;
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
   