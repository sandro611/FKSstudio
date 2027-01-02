#include "MasterRackEditor.h"
#include <cmath>
#include <algorithm>

namespace studio::masterrack
{
namespace
{
class MasterCellButtonLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour&, bool isHighlighted, bool isDown) override
    {
        auto r = button.getLocalBounds().toFloat().reduced(0.5f);
        const bool on = button.getToggleState();
        const float corner = 3.0f;

        if (on)
        {
            const juce::Colour top = isDown ? accent.darker(0.18f) : accent.brighter(isHighlighted ? 0.14f : 0.05f);
            const juce::Colour bot = accent.darker(isDown ? 0.30f : 0.18f);
            g.setGradientFill(juce::ColourGradient(top, r.getX(), r.getY(), bot, r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle(r, corner);
            g.setColour(juce::Colours::white.withAlpha(0.28f));
            g.drawHorizontalLine(static_cast<int>(r.getY() + 1.0f), r.getX() + 2.0f, r.getRight() - 2.0f);
            g.setColour(accent.darker(0.38f));
            g.drawRoundedRectangle(r, corner, 1.0f);
        }
        else
        {
            const juce::Colour base = panelRaised.interpolatedWith(background, isDown ? 0.45f : 0.15f);
            const juce::Colour top = isHighlighted ? base.brighter(0.12f) : base.brighter(0.05f);
            const juce::Colour bot = base.darker(0.22f);
            g.setGradientFill(juce::ColourGradient(top, r.getX(), r.getY(), bot, r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle(r, corner);
            g.setColour(juce::Colours::white.withAlpha(isHighlighted ? 0.14f : 0.08f));
            g.drawHorizontalLine(static_cast<int>(r.getY() + 1.0f), r.getX() + 2.0f, r.getRight() - 2.0f);
            g.setColour(isHighlighted ? accent.withAlpha(0.55f) : lineColour);
            g.drawRoundedRectangle(r, corner, 1.0f);
        }

        const float ledW = juce::jlimit(8.0f, 18.0f, r.getWidth() * 0.28f);
        const juce::Rectangle<float> led(r.getCentreX() - ledW * 0.5f, r.getY() + 2.5f, ledW, 2.0f);
        g.setColour(on ? juce::Colours::black.withAlpha(0.65f) : juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(led, 1.0f);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        const bool on = button.getToggleState();
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(on ? juce::Colours::black : textColour);
        auto r = button.getLocalBounds();
        r.removeFromTop(2);
        g.drawText(button.getButtonText(), r, juce::Justification::centred, false);
    }
};

class MasterFaderLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float, float,
                          juce::Slider::SliderStyle, juce::Slider&) override
    {
        const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
        const float left = static_cast<float>(x) + 4.0f;
        const float right = static_cast<float>(x + width) - 4.0f;

        g.setColour(lineColour.withAlpha(0.75f));
        for (int t = 0; t <= 4; ++t)
        {
            const float tx = left + (right - left) * (static_cast<float>(t) / 4.0f);
            g.drawVerticalLine(static_cast<int>(tx), cy - 7.0f, cy + 7.0f);
        }

        const juce::Rectangle<float> track(left, cy - 2.0f, juce::jmax(1.0f, right - left), 4.0f);
        g.setColour(background.darker(0.35f));
        g.fillRoundedRectangle(track, 2.0f);

        const float clampedPos = juce::jlimit(left, right, sliderPos);
        const juce::Rectangle<float> fill(left, cy - 1.5f, juce::jmax(0.0f, clampedPos - left), 3.0f);
        g.setColour(accent.withAlpha(0.85f));
        g.fillRoundedRectangle(fill, 1.5f);

        const juce::Rectangle<float> cap(clampedPos - 5.0f, cy - 7.5f, 10.0f, 15.0f);
        g.setColour(textColour.brighter(0.15f));
        g.fillRoundedRectangle(cap, 2.0f);
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.drawVerticalLine(static_cast<int>(clampedPos), cy - 5.0f, cy + 5.0f);
    }
};

void drawGrBar(juce::Graphics& g, juce::Rectangle<int> bounds, float grDb, const juce::String& label)
{
    const auto r = bounds.toFloat();
    g.setColour(background.darker(0.3f));
    g.fillRoundedRectangle(r, 2.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(r, 2.0f, 1.0f);

    const float norm = juce::jlimit(0.0f, 1.0f, grDb / 14.0f);
    if (norm > 0.005f)
    {
        auto fill = r.reduced(1.5f);
        fill.setWidth(fill.getWidth() * norm);
        g.setColour(grDb > 6.0f ? juce::Colour(0xffe05a47) : accent);
        g.fillRoundedRectangle(fill, 1.5f);
    }
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(dimText);
    g.drawText(label + " -" + juce::String(grDb, 1) + " dB", bounds.reduced(6, 0), juce::Justification::centredRight, false);
}

inline float linToDbtp(float lin) noexcept
{
    return 20.0f * std::log10(std::max(1.0e-5f, lin));
}
} // namespace

//  ---- SpectrumEqGraph --------------------------------------------------------------------------

MasterRackAudioProcessorEditor::SpectrumEqGraph::SpectrumEqGraph(MasterRackAudioProcessor& p)
    : proc(p)
{
    spectrumDb.fill(-72.0f);
    const double twoPi = 6.283185307179586;
    for (int i = 0; i < kFftSize; ++i)
        window[static_cast<size_t>(i)] = static_cast<float>(0.5 * (1.0 - std::cos(twoPi * i / (kFftSize - 1))));
}

void MasterRackAudioProcessorEditor::SpectrumEqGraph::updateSpectrum()
{
    proc.copyScope(scope.data(), kFftSize);
    fftBuf.fill(0.0f);
    for (int i = 0; i < kFftSize; ++i)
        fftBuf[static_cast<size_t>(i)] = scope[static_cast<size_t>(i)] * window[static_cast<size_t>(i)];

    fft.performFrequencyOnlyForwardTransform(fftBuf.data());
    const float invNorm = 2.0f / static_cast<float>(kFftSize);
    for (int k = 1; k < kBins; ++k)
    {
        const float mag = fftBuf[static_cast<size_t>(k)] * invNorm;
        const float db = juce::jlimit(-72.0f, -3.0f, 20.0f * std::log10(std::max(1.0e-5f, mag)));
        float& prev = spectrumDb[static_cast<size_t>(k)];
        prev = (db > prev) ? (prev + 0.45f * (db - prev)) : (prev + 0.14f * (db - prev));
    }
    repaint();
}

void MasterRackAudioProcessorEditor::SpectrumEqGraph::paint(juce::Graphics& g)
{
    const auto plot = getLocalBounds().toFloat().reduced(1.0f);
    g.setColour(background.darker(0.35f));
    g.fillRoundedRectangle(plot, 4.0f);

    const float sr = static_cast<float>(std::max(8000.0, proc.getLastSampleRate()));
    auto freqToX = [&](float hz) -> float
    {
        const float norm = std::log10(juce::jlimit(20.0f, 20000.0f, hz) / 20.0f) / 3.0f;
        return plot.getX() + norm * plot.getWidth();
    };
    auto dbToY = [&](float db) -> float
    {
        const float norm = (db + 10.0f) / 20.0f;
        return plot.getBottom() - juce::jlimit(0.0f, 1.0f, norm) * plot.getHeight();
    };

    {
        juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(plot.toNearestInt());

        juce::Path specPath;
        constexpr int kPlotPts = 256;
        const float nyquist = sr * 0.5f;
        const float hzToBin = static_cast<float>(kBins) / std::max(1.0f, nyquist);
        auto sampleDbAt = [&](float hz) -> float
        {
            const float fBin = juce::jlimit(1.0f, static_cast<float>(kBins - 1), hz * hzToBin);
            const int i0 = juce::jlimit(1, kBins - 2, static_cast<int>(fBin));
            const float frac = fBin - static_cast<float>(i0);
            const float db0 = spectrumDb[static_cast<size_t>(i0)];
            const float db1 = spectrumDb[static_cast<size_t>(i0 + 1)];
            return db0 + frac * (db1 - db0);
        };

        specPath.startNewSubPath(plot.getX(), plot.getBottom());
        for (int i = 0; i <= kPlotPts; ++i)
        {
            const float normX0 = static_cast<float>(std::max(0, i - 1)) / static_cast<float>(kPlotPts);
            const float normX  = static_cast<float>(i) / static_cast<float>(kPlotPts);
            const float hz0 = 20.0f * std::pow(10.0f, normX0 * 3.0f);
            const float hz  = 20.0f * std::pow(10.0f, normX * 3.0f);

            const int b0 = static_cast<int>(std::ceil(hz0 * hzToBin));
            const int b1 = static_cast<int>(std::floor(hz * hzToBin));
            float db = sampleDbAt(hz);
            if (b1 > b0)
            {
                const int lo = juce::jlimit(1, kBins - 1, b0);
                const int hi = juce::jlimit(lo, kBins - 1, b1);
                for (int k = lo; k <= hi; ++k)
                    db = std::max(db, spectrumDb[static_cast<size_t>(k)]);
            }

            const float x = plot.getX() + normX * plot.getWidth();
            const float normY = juce::jlimit(0.0f, 1.0f, (db + 72.0f) / 69.0f);
            const float y = plot.getBottom() - normY * plot.getHeight();
            specPath.lineTo(x, y);
        }
        const bool started = true;
        if (started)
        {
            juce::Path fillPath = specPath;
            fillPath.lineTo(plot.getRight(), plot.getBottom());
            fillPath.closeSubPath();
            g.setGradientFill(juce::ColourGradient(accent.withAlpha(0.18f), plot.getX(), plot.getY(),
                                                   accent.withAlpha(0.02f), plot.getX(), plot.getBottom(), false));
            g.fillPath(fillPath);
            g.setColour(accent.withAlpha(0.32f));
            g.strokePath(specPath, juce::PathStrokeType(1.0f));
        }
    }

    g.setFont(juce::Font(juce::FontOptions(9.0f)));
    const float freqs[] = { 30.0f, 60.0f, 120.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
    for (float f : freqs)
    {
        const float x = freqToX(f);
        g.setColour(lineColour.withAlpha(0.55f));
        g.drawVerticalLine(static_cast<int>(x), plot.getY(), plot.getBottom());
        g.setColour(dimText.withAlpha(0.8f));
        const juce::String txt = f >= 1000.0f ? (juce::String(f / 1000.0f, 0) + "k") : juce::String(static_cast<int>(f));
        g.drawText(txt, static_cast<int>(x) - 14, static_cast<int>(plot.getBottom()) - 13, 28, 12, juce::Justification::centred, false);
    }

    for (float db : { -6.0f, 0.0f, 6.0f })
    {
        const float y = dbToY(db);
        g.setColour(db == 0.0f ? lineColour : lineColour.withAlpha(0.45f));
        g.drawHorizontalLine(static_cast<int>(y), plot.getX(), plot.getRight());
    }

    auto getVal = [&](const char* id, float fb) -> float
    {
        if (auto* v = proc.getAPVTS().getRawParameterValue(id))
            return v->load(std::memory_order_relaxed);
        return fb;
    };

    const float tiltDb = (getVal("foundation", 0.0f) / 100.0f) * 4.5f;
    const float bDb = getVal("toneBassDb", 0.0f);
    const float mDb = getVal("toneMidDb", 0.0f);
    const float tDb = getVal("toneTrebleDb", 0.0f);
    const float pDb = getVal("tonePresDb", 0.0f);
    const int rlMode = static_cast<int>(std::lround(getVal("resLowMode", 0.0f)));
    const int rhMode = static_cast<int>(std::lround(getVal("resHighMode", 0.0f)));

    juce::Path curve;
    const int pts = 160;
    for (int i = 0; i <= pts; ++i)
    {
        const float norm = static_cast<float>(i) / static_cast<float>(pts);
        const float hz = 20.0f * std::pow(10.0f, norm * 3.0f);
        float db = 0.0f;

        if (std::abs(tiltDb) > 0.05f)
        {
            db += tiltDb * (1.0f / (1.0f + std::pow(hz / 650.0f, 1.5f)));
            db -= tiltDb * (1.0f / (1.0f + std::pow(650.0f / hz, 1.5f)));
        }
        if (std::abs(bDb) > 0.02f)
            db += bDb * (1.0f / (1.0f + std::pow(hz / 90.0f, 2.0f)));
        if (std::abs(mDb) > 0.02f)
        {
            const float oct = std::log2(hz / 700.0f);
            db += mDb * std::exp(-oct * oct * 1.1f);
        }
        if (std::abs(tDb) > 0.02f)
            db += tDb * (1.0f / (1.0f + std::pow(6500.0f / hz, 2.0f)));
        if (std::abs(pDb) > 0.02f)
        {
            const float oct = std::log2(hz / 3200.0f);
            db += pDb * std::exp(-oct * oct * 1.8f);
        }
        if (rlMode > 0)
        {
            const float fCut = rlMode == 1 ? 160.0f : 315.0f;
            const float oct = std::log2(hz / fCut);
            db += -3.5f * std::exp(-oct * oct * 22.0f);
        }
        if (rhMode > 0)
        {
            const float fCut = rhMode == 1 ? 3150.0f : 6666.0f;
            const float oct = std::log2(hz / fCut);
            db += -3.0f * std::exp(-oct * oct * 26.0f);
        }

        const float x = freqToX(hz);
        const float y = dbToY(db);
        if (i == 0) curve.startNewSubPath(x, y);
        else curve.lineTo(x, y);
    }

    g.setColour(accent);
    g.strokePath(curve, juce::PathStrokeType(2.0f));
    g.setColour(lineColour);
    g.drawRoundedRectangle(plot, 4.0f, 1.0f);
}

//  ---- MasterRackAudioProcessorEditor -----------------------------------------------------------

MasterRackAudioProcessorEditor::MasterRackAudioProcessorEditor(MasterRackAudioProcessor& p)
    : juce::AudioProcessorEditor(&p),
      processor(p),
      eqGraph(p)
{
    cellBtnLnf = std::make_unique<MasterCellButtonLookAndFeel>();
    faderLnf = std::make_unique<MasterFaderLookAndFeel>();

    titleLabel.setText("MASTERRACK  |  1. VOLUME  ->  2. TONE  ->  3. CLEANUP / M-S  ->  COMP / 4x TP LIMITER",
                       juce::dontSendNotification);
    titleLabel.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    addAndMakeVisible(titleLabel);

    setupToggle(bypassBtn, "bypass", "BYPASS");
    setupToggle(bypassMatchBtn, "bypassMatch", "A/B MATCH");
    setupToggle(monoCheckBtn, "monoCheck", "MONO CHECK");

    resetMetersBtn.setLookAndFeel(cellBtnLnf.get());
    resetMetersBtn.onClick = [this]
    {
        processor.resetMeters();
        tpHold = 0.0f;
        lufsISmoothed = -70.0f;
        drSmoothed = 12.0f;
    };
    addAndMakeVisible(resetMetersBtn);

    resetBtn.setLookAndFeel(cellBtnLnf.get());
    resetBtn.onClick = [this] { processor.resetAllDefaults(); };
    addAndMakeVisible(resetBtn);

    addAndMakeVisible(eqGraph);

    // 1. Input / Foundation / THD
    setupSlider(inVolume, "inVolumeDb", "Volume", " dB");
    setupSlider(foundation, "foundation", "Foundation", "%");
    setupSlider(thdAmount, "thdAmount", "THD", "%");

    // 2. Calibrated Tone Stack
    setupSlider(toneBass, "toneBassDb", "Bass", " dB");
    setupSlider(toneMid, "toneMidDb", "Mid", " dB");
    setupSlider(toneTreble, "toneTrebleDb", "Treble", " dB");
    setupSlider(tonePres, "tonePresDb", "Presence", " dB");

    // 3. Resonance Cuts, De-Esser & M/S
    setupChoice(resLowChoice, "resLowMode", "Low Res", { "Off", "160 Hz", "315 Hz" });
    setupChoice(resHighChoice, "resHighMode", "High Res", { "Off", "3.15 kHz", "6.67 kHz" });
    setupSlider(deEsser, "deEsser", "De-Esser", "%");
    setupSlider(monoBelow, "monoBelowHz", "Mono <", " Hz");
    setupSlider(stereoEnhance, "stereoEnhance", "Enhance", "%");

    // 4. 4-Mode Bus Compressor
    setupToggle(glueOn, "glueOn", "GLUE COMP");
    setupToggle(compLink, "compLink", "LINK");
    setupChoice(compModeChoice, "compMode", "Mode",
                { "Mode 1 (Firm)", "Mode 2 (Balanced)", "Mode 3 (Gentle)", "Mode 4 (Soft)" });
    setupSlider(compMix, "compMix", "Mix", "%");

    // 5. 4x True-Peak Brickwall Limiter + Turbo
    setupToggle(limOn, "limOn", "4x TP LIMITER");
    setupToggle(limTurbo, "limTurbo", "TURBO (+2dB)");
    setupSlider(limCeiling, "limCeilingDb", "Ceiling", " dBTP");
    setupSlider(limRelease, "limReleaseMs", "Release", " ms");

    applyTheme();
    setSize(1060, 590);
    startTimerHz(25);
}

MasterRackAudioProcessorEditor::~MasterRackAudioProcessorEditor()
{
    stopTimer();
    bypassBtn.button.setLookAndFeel(nullptr);
    bypassMatchBtn.button.setLookAndFeel(nullptr);
    monoCheckBtn.button.setLookAndFeel(nullptr);
    resetMetersBtn.setLookAndFeel(nullptr);
    resetBtn.setLookAndFeel(nullptr);
    glueOn.button.setLookAndFeel(nullptr);
    compLink.button.setLookAndFeel(nullptr);
    limOn.button.setLookAndFeel(nullptr);
    limTurbo.button.setLookAndFeel(nullptr);
    for (auto* ps : { &inVolume, &foundation, &thdAmount,
                      &toneBass, &toneMid, &toneTreble, &tonePres,
                      &deEsser, &monoBelow, &stereoEnhance,
                      &compMix, &limCeiling, &limRelease })
    {
        ps->slider.setLookAndFeel(nullptr);
    }
}

void MasterRackAudioProcessorEditor::setupSlider(ParamSlider& ps, const juce::String& paramId,
                                                  const juce::String& title, const juce::String& suffix)
{
    ps.label.setText(title, juce::dontSendNotification);
    ps.label.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    ps.label.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(ps.label);

    ps.slider.setSliderStyle(juce::Slider::LinearHorizontal);
    ps.slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 18);
    ps.slider.setTextValueSuffix(suffix);
    ps.slider.setLookAndFeel(faderLnf.get());
    addAndMakeVisible(ps.slider);

    ps.att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.getAPVTS(), paramId, ps.slider);
}

void MasterRackAudioProcessorEditor::setupToggle(ParamToggle& pt, const juce::String& paramId, const juce::String& title)
{
    pt.button.setButtonText(title);
    pt.button.setClickingTogglesState(true);
    pt.button.setLookAndFeel(cellBtnLnf.get());
    addAndMakeVisible(pt.button);

    pt.att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(processor.getAPVTS(), paramId, pt.button);
}

void MasterRackAudioProcessorEditor::setupChoice(ParamChoice& pc, const juce::String& paramId,
                                                  const juce::String& title, const juce::StringArray& items)
{
    pc.label.setText(title, juce::dontSendNotification);
    pc.label.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    pc.label.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(pc.label);

    int id = 1;
    for (const auto& s : items)
        pc.box.addItem(s, id++);
    addAndMakeVisible(pc.box);

    pc.att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(processor.getAPVTS(), paramId, pc.box);
}

void MasterRackAudioProcessorEditor::applyTheme()
{
    titleLabel.setColour(juce::Label::textColourId, textColour);
    auto styleSlider = [](ParamSlider& ps)
    {
        ps.label.setColour(juce::Label::textColourId, dimText);
        ps.slider.setColour(juce::Slider::textBoxTextColourId, textColour);
        ps.slider.setColour(juce::Slider::textBoxBackgroundColourId, background.darker(0.25f));
        ps.slider.setColour(juce::Slider::textBoxOutlineColourId, lineColour);
    };
    auto styleChoice = [](ParamChoice& pc)
    {
        pc.label.setColour(juce::Label::textColourId, dimText);
        pc.box.setColour(juce::ComboBox::backgroundColourId, background.darker(0.25f));
        pc.box.setColour(juce::ComboBox::textColourId, textColour);
        pc.box.setColour(juce::ComboBox::outlineColourId, lineColour);
        pc.box.setColour(juce::ComboBox::arrowColourId, accent);
    };
    for (auto* ps : { &inVolume, &foundation, &thdAmount,
                      &toneBass, &toneMid, &toneTreble, &tonePres,
                      &deEsser, &monoBelow, &stereoEnhance,
                      &compMix, &limCeiling, &limRelease })
    {
        styleSlider(*ps);
    }
    for (auto* pc : { &resLowChoice, &resHighChoice, &compModeChoice })
        styleChoice(*pc);
}

void MasterRackAudioProcessorEditor::timerCallback()
{
    const float tpl = processor.truePeakL.load(std::memory_order_relaxed);
    const float tpr = processor.truePeakR.load(std::memory_order_relaxed);
    tpLSmoothed = tpl > tpLSmoothed ? tpl : tpLSmoothed * 0.85f;
    tpRSmoothed = tpr > tpRSmoothed ? tpr : tpRSmoothed * 0.85f;
    tpHold = processor.truePeakMaxHold.load(std::memory_order_relaxed);
    lufsSSmoothed = lufsSSmoothed + 0.22f * (processor.shortTermLufs.load(std::memory_order_relaxed) - lufsSSmoothed);
    lufsISmoothed = lufsISmoothed + 0.25f * (processor.integratedLufs.load(std::memory_order_relaxed) - lufsISmoothed);
    drSmoothed = drSmoothed + 0.20f * (processor.dynamicRangeDb.load(std::memory_order_relaxed) - drSmoothed);
    corrSmoothed = corrSmoothed + 0.25f * (processor.correlation.load(std::memory_order_relaxed) - corrSmoothed);
    matchDbSmoothed = matchDbSmoothed + 0.25f * (processor.matchGainDb.load(std::memory_order_relaxed) - matchDbSmoothed);
    glueGrSmoothed = std::max(processor.glueGrDb.load(std::memory_order_relaxed), glueGrSmoothed * 0.82f);
    deEssGrSmoothed = std::max(processor.deEssGrDb.load(std::memory_order_relaxed), deEssGrSmoothed * 0.82f);
    limGrSmoothed = std::max(processor.limiterGrDb.load(std::memory_order_relaxed), limGrSmoothed * 0.82f);
    eqGraph.updateSpectrum();
    repaint();
}

void MasterRackAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);

    auto drawCard = [&](juce::Rectangle<int> r, const juce::String& header)
    {
        if (r.isEmpty())
            return;
        g.setColour(panel);
        g.fillRoundedRectangle(r.toFloat(), 5.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(r.toFloat(), 5.0f, 1.0f);
        if (header.isNotEmpty())
        {
            g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
            g.setColour(accent);
            g.drawText(header, r.reduced(12, 8).removeFromTop(16), juce::Justification::centredLeft, false);
        }
    };

    drawCard(inputBox, "1. INPUT / FOUNDATION / THD");
    drawCard(toneBox, "2. TONE STACK (CALIBRATED)");
    drawCard(cleanBox, "3. CLEANUP / DE-ESSER / M-S");
    drawCard(compBox, {});
    drawCard(limBox, {});

    // Dynamic Range target gauge inside card 1
    if (!drMeterRect.isEmpty())
    {
        const auto r = drMeterRect.toFloat();
        g.setColour(background.darker(0.35f));
        g.fillRoundedRectangle(r, 3.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(r, 3.0f, 1.0f);

        const float norm = juce::jlimit(0.0f, 1.0f, (16.0f - drSmoothed) / 12.0f);
        auto fill = r.reduced(2.0f);
        fill.setWidth(fill.getWidth() * norm);
        g.setColour(drSmoothed < 5.5f ? juce::Colour(0xffe05a47) : accent.withAlpha(0.85f));
        g.fillRoundedRectangle(fill, 2.0f);

        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(textColour);
        g.drawText("DR " + juce::String(drSmoothed, 1) + "   (8 STREAM | 6 CLUB)",
                   drMeterRect.reduced(6, 0), juce::Justification::centred, false);
    }

    if (!cleanBox.isEmpty())
        drawGrBar(g, cleanBox.reduced(12, 10).removeFromBottom(18), deEssGrSmoothed, "DE-ESS GR");

    if (!compBox.isEmpty())
        drawGrBar(g, compBox.reduced(12, 10).removeFromBottom(20), glueGrSmoothed, "COMP GR");

    if (!limBox.isEmpty())
    {
        auto lFoot = limBox.reduced(12, 10);
        drawGrBar(g, lFoot.removeFromBottom(20), limGrSmoothed, "LIMIT GR");
        lFoot.removeFromBottom(6);
        auto corrRow = lFoot.removeFromBottom(16);
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.setColour(dimText);
        g.drawText("CORR " + juce::String(corrSmoothed, 2), corrRow.removeFromLeft(74), juce::Justification::centredLeft, false);
        auto corrBar = corrRow.toFloat().reduced(0.0f, 2.5f);
        g.setColour(background.darker(0.35f));
        g.fillRoundedRectangle(corrBar, 2.0f);
        const float midX = corrBar.getCentreX();
        const float xPos = corrBar.getX() + (corrSmoothed * 0.5f + 0.5f) * corrBar.getWidth();
        g.setColour(corrSmoothed < 0.0f ? juce::Colour(0xffe05a47) : accent);
        g.fillRoundedRectangle(juce::Rectangle<float>(std::min(midX, xPos), corrBar.getY() + 1.0f,
                                                      std::max(3.0f, std::abs(xPos - midX)), corrBar.getHeight() - 2.0f), 1.5f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(corrBar, 2.0f, 1.0f);
    }

    // Persistent bottom metering bar (DR, ITU LUFS-S/I, 4x True Peak dBTP, Hold, Corr, Lim GR, A/B Trim)
    if (!meterStrip.isEmpty())
    {
        g.setColour(panel);
        g.fillRect(meterStrip);
        g.setColour(lineColour);
        g.drawHorizontalLine(meterStrip.getY(), 0.0f, static_cast<float>(getWidth()));

        auto row = meterStrip.reduced(14, 4);
        const float tpL = linToDbtp(tpLSmoothed);
        const float tpR = linToDbtp(tpRSmoothed);
        const float tpH = linToDbtp(tpHold);

        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.setColour(drSmoothed < 5.5f ? juce::Colour(0xffe05a47) : accent);
        g.drawText("DR " + juce::String(drSmoothed, 1), row.removeFromLeft(78), juce::Justification::centredLeft, false);
        g.setColour(accent);
        g.drawText("LUFS-S " + juce::String(lufsSSmoothed, 1), row.removeFromLeft(112), juce::Justification::centredLeft, false);
        g.setColour(textColour);
        g.drawText("LUFS-I " + juce::String(lufsISmoothed, 1), row.removeFromLeft(112), juce::Justification::centredLeft, false);
        g.setColour(tpL > -0.2f || tpR > -0.2f ? juce::Colour(0xffe05a47) : textColour);
        g.drawText("TP L " + juce::String(tpL, 1) + "  R " + juce::String(tpR, 1) + " dBTP", row.removeFromLeft(190), juce::Justification::centredLeft, false);
        g.setColour(tpH > -0.1f ? juce::Colour(0xffe05a47) : dimText);
        g.drawText("HOLD " + juce::String(tpH, 1), row.removeFromLeft(92), juce::Justification::centredLeft, false);
        g.setColour(corrSmoothed < 0.0f ? juce::Colour(0xffe05a47) : dimText);
        g.drawText("CORR " + juce::String(corrSmoothed, 2), row.removeFromLeft(92), juce::Justification::centredLeft, false);
        g.setColour(limGrSmoothed > 0.2f ? accent : dimText);
        g.drawText("LIM GR -" + juce::String(limGrSmoothed, 1) + " dB", row.removeFromLeft(115), juce::Justification::centredLeft, false);
        g.setColour(dimText);
        g.drawText("A/B TRIM " + juce::String(matchDbSmoothed, 1) + " dB", row, juce::Justification::centredRight, false);
    }
}

void MasterRackAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop(42).reduced(12, 8);
    titleLabel.setBounds(top.removeFromLeft(560));
    resetBtn.setBounds(top.removeFromRight(64));
    top.removeFromRight(6);
    resetMetersBtn.setBounds(top.removeFromRight(72));
    top.removeFromRight(6);
    monoCheckBtn.button.setBounds(top.removeFromRight(98));
    top.removeFromRight(6);
    bypassMatchBtn.button.setBounds(top.removeFromRight(88));
    top.removeFromRight(6);
    bypassBtn.button.setBounds(top.removeFromRight(72));

    meterStrip = area.removeFromBottom(32);
    auto body = area.reduced(12, 10);

    eqGraph.setBounds(body.removeFromTop(164));
    body.removeFromTop(10);

    const int gap = 10;
    auto midRow = body.removeFromTop(196);
    body.removeFromTop(10);
    auto botRow = body;

    const int thirdW = (midRow.getWidth() - gap * 2) / 3;
    inputBox = midRow.removeFromLeft(thirdW);
    midRow.removeFromLeft(gap);
    toneBox = midRow.removeFromLeft(thirdW);
    midRow.removeFromLeft(gap);
    cleanBox = midRow;

    const int halfW = (botRow.getWidth() - gap) / 2;
    compBox = botRow.removeFromLeft(halfW);
    botRow.removeFromLeft(gap);
    limBox = botRow;

    auto placeRow = [](juce::Rectangle<int>& r, ParamSlider& ps, int labelW = 74, int rowH = 22)
    {
        auto row = r.removeFromTop(rowH);
        ps.label.setBounds(row.removeFromLeft(labelW));
        ps.slider.setBounds(row);
        r.removeFromTop(7);
    };
    auto placeChoice = [](juce::Rectangle<int>& r, ParamChoice& pc, int labelW = 74, int rowH = 22)
    {
        auto row = r.removeFromTop(rowH);
        pc.label.setBounds(row.removeFromLeft(labelW));
        pc.box.setBounds(row);
        r.removeFromTop(7);
    };

    // Card 1: Input / Foundation / DR / THD
    auto iIn = inputBox.reduced(12, 10);
    iIn.removeFromTop(22);
    placeRow(iIn, inVolume);
    placeRow(iIn, foundation);
    placeRow(iIn, thdAmount);
    iIn.removeFromTop(6);
    drMeterRect = iIn.removeFromTop(28);

    // Card 2: Tone Stack
    auto tIn = toneBox.reduced(12, 10);
    tIn.removeFromTop(22);
    placeRow(tIn, toneBass);
    placeRow(tIn, toneMid);
    placeRow(tIn, toneTreble);
    placeRow(tIn, tonePres);

    // Card 3: Cleanup / De-Esser / M/S
    auto cIn = cleanBox.reduced(12, 10);
    cIn.removeFromTop(22);
    placeChoice(cIn, resLowChoice, 68, 21);
    placeChoice(cIn, resHighChoice, 68, 21);
    placeRow(cIn, deEsser, 68, 20);
    placeRow(cIn, monoBelow, 68, 20);
    placeRow(cIn, stereoEnhance, 68, 20);

    // Bottom Left: 4-Mode Glue Comp
    auto gIn = compBox.reduced(12, 10);
    auto gTop = gIn.removeFromTop(24);
    glueOn.button.setBounds(gTop.removeFromLeft(120));
    gTop.removeFromLeft(8);
    compLink.button.setBounds(gTop.removeFromLeft(84));
    gIn.removeFromTop(10);
    placeChoice(gIn, compModeChoice, 64, 22);
    placeRow(gIn, compMix, 64, 22);

    // Bottom Right: 4x True-Peak Limiter + Turbo
    auto lIn = limBox.reduced(12, 10);
    auto lTop = lIn.removeFromTop(24);
    limOn.button.setBounds(lTop.removeFromLeft(130));
    lTop.removeFromLeft(8);
    limTurbo.button.setBounds(lTop.removeFromLeft(116));
    lIn.removeFromTop(10);
    placeRow(lIn, limCeiling, 64, 22);
    placeRow(lIn, limRelease, 64, 22);
}
} // namespace studio::masterrack
