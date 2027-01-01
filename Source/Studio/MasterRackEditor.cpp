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

        // Slim top LED slot (matching Tracker cell buttons)
        const float ledW = juce::jlimit(8.0f, 18.0f, r.getWidth() * 0.28f);
        const juce::Rectangle<float> led(r.getCentreX() - ledW * 0.5f, r.getY() + 2.5f, ledW, 2.0f);
        g.setColour(on ? juce::Colours::black.withAlpha(0.65f) : juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(led, 1.0f);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        const bool on = button.getToggleState();
        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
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

        // Tick marks
        g.setColour(lineColour.withAlpha(0.75f));
        for (int t = 0; t <= 4; ++t)
        {
            const float tx = left + (right - left) * (static_cast<float>(t) / 4.0f);
            g.drawVerticalLine(static_cast<int>(tx), cy - 7.0f, cy + 7.0f);
        }

        // Recessed dark track slot
        const juce::Rectangle<float> track(left, cy - 2.0f, juce::jmax(1.0f, right - left), 4.0f);
        g.setColour(background.darker(0.35f));
        g.fillRoundedRectangle(track, 2.0f);

        // Filled accent portion
        const float clampedPos = juce::jlimit(left, right, sliderPos);
        const juce::Rectangle<float> fill(left, cy - 1.5f, juce::jmax(0.0f, clampedPos - left), 3.0f);
        g.setColour(accent.withAlpha(0.85f));
        g.fillRoundedRectangle(fill, 1.5f);

        // Hardware cap with center slit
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

    const float norm = juce::jlimit(0.0f, 1.0f, grDb / 18.0f);
    if (norm > 0.005f)
    {
        auto fill = r.reduced(1.5f);
        fill.setWidth(fill.getWidth() * norm);
        g.setColour(grDb > 6.0f ? juce::Colour(0xffe05a47) : accent);
        g.fillRoundedRectangle(fill, 1.5f);
    }
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.setColour(dimText);
    g.drawText(label + " -" + juce::String(grDb, 1) + " dB", bounds.reduced(4, 0), juce::Justification::centredRight, false);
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
        const float norm = (db + 12.0f) / 24.0f;
        return plot.getBottom() - juce::jlimit(0.0f, 1.0f, norm) * plot.getHeight();
    };

    // Subtle real-time FFT spectrum behind grid lines
    {
        juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(plot.toNearestInt());

        juce::Path specPath;
        bool started = false;
        const float nyquist = sr * 0.5f;
        for (int k = 1; k < kBins; ++k)
        {
            const float hz = (static_cast<float>(k) * nyquist) / static_cast<float>(kBins);
            if (hz < 20.0f || hz > 20000.0f)
                continue;
            const float x = freqToX(hz);
            const float norm = juce::jlimit(0.0f, 1.0f, (spectrumDb[static_cast<size_t>(k)] + 72.0f) / 69.0f);
            const float y = plot.getBottom() - norm * plot.getHeight();
            if (!started)
            {
                specPath.startNewSubPath(x, plot.getBottom());
                specPath.lineTo(x, y);
                started = true;
            }
            else
            {
                specPath.lineTo(x, y);
            }
        }
        if (started)
        {
            juce::Path fillPath = specPath;
            fillPath.lineTo(plot.getRight(), plot.getBottom());
            fillPath.closeSubPath();
            g.setGradientFill(juce::ColourGradient(accent.withAlpha(0.18f), plot.getX(), plot.getY(),
                                                   accent.withAlpha(0.02f), plot.getX(), plot.getBottom(), false));
            g.fillPath(fillPath);
            g.setColour(accent.withAlpha(0.30f));
            g.strokePath(specPath, juce::PathStrokeType(1.0f));
        }
    }

    // Frequency & dB grid lines (always readable)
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

    // Approximate composite EQ curve readout
    auto getVal = [&](const char* id, float fb) -> float
    {
        if (auto* v = proc.getAPVTS().getRawParameterValue(id))
            return v->load(std::memory_order_relaxed);
        return fb;
    };

    const bool subOn = getVal("subEqOn", 1.0f) >= 0.5f;
    const bool msOn = getVal("msEqOn", 1.0f) >= 0.5f;
    const float hpfHz = getVal("subHpfHz", 30.0f);
    const float lpfHz = getVal("subLpfHz", 20000.0f);
    const float nHz = getVal("subNotchHz", 250.0f);
    const float nDb = getVal("subNotchDb", 0.0f);
    const float nQ = getVal("subNotchQ", 1.5f);
    const float mlDb = getVal("msMidLowDb", 0.0f);
    const float mhDb = getVal("msMidHighDb", 0.0f);
    const float saDb = getVal("msSideAirDb", 0.0f);

    juce::Path curve;
    const int pts = 128;
    for (int i = 0; i <= pts; ++i)
    {
        const float norm = static_cast<float>(i) / static_cast<float>(pts);
        const float hz = 20.0f * std::pow(10.0f, norm * 3.0f);
        float db = 0.0f;

        if (subOn)
        {
            const float rh = hpfHz / std::max(1.0f, hz);
            db += -10.0f * std::log10(1.0f + rh * rh * rh * rh);
            const float rl = hz / std::max(1000.0f, lpfHz);
            db += -10.0f * std::log10(1.0f + rl * rl * rl * rl);
            const float oct = std::log2(hz / std::max(20.0f, nHz));
            db += nDb * std::exp(-oct * oct * nQ * 2.2f);
        }
        if (msOn)
        {
            if (hz < 300.0f)
                db += mlDb * (1.0f - (hz - 20.0f) / 280.0f);
            const float om = std::log2(hz / 3000.0f);
            db += mhDb * std::exp(-om * om * 1.4f);
            if (hz > 2500.0f)
                db += saDb * 0.5f * juce::jlimit(0.0f, 1.0f, std::log2(hz / 2500.0f) / 2.2f);
        }

        const float x = plot.getX() + norm * plot.getWidth();
        const float y = dbToY(db);
        if (i == 0) curve.startNewSubPath(x, y);
        else curve.lineTo(x, y);
    }
    g.setColour(textColour.withAlpha(0.9f));
    g.strokePath(curve, juce::PathStrokeType(1.8f));

    g.setColour(lineColour);
    g.drawRoundedRectangle(plot, 4.0f, 1.0f);
}

//  ---- MasterRackAudioProcessorEditor -----------------------------------------------------------

MasterRackAudioProcessorEditor::MasterRackAudioProcessorEditor(MasterRackAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), processor(p), eqGraph(p)
{
    cellBtnLnf = std::make_unique<MasterCellButtonLookAndFeel>();
    faderLnf = std::make_unique<MasterFaderLookAndFeel>();

    titleLabel.setText("MASTERRACK  //  7-STAGE MASTERING CHAIN", juce::dontSendNotification);
    titleLabel.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
    addAndMakeVisible(titleLabel);

    for (auto* tb : { &tabEqMbBtn, &tabDynBtn })
    {
        tb->setClickingTogglesState(true);
        tb->setLookAndFeel(cellBtnLnf.get());
        addAndMakeVisible(*tb);
    }
    tabEqMbBtn.onClick = [this] { setPage(0); };
    tabDynBtn.onClick = [this] { setPage(1); };

    setupToggle(bypassBtn, "bypass", "BYPASS");
    setupToggle(monoCheckBtn, "monoCheck", "MONO CHECK");

    resetBtn.setLookAndFeel(cellBtnLnf.get());
    resetBtn.onClick = [this] { processor.resetAllDefaults(); };
    addAndMakeVisible(resetBtn);

    addAndMakeVisible(eqGraph);

    // Page 0: Subtractive EQ
    setupToggle(subEqOn, "subEqOn", "SUBTRACTIVE EQ");
    setupSlider(subHpf, "subHpfHz", "HPF", " Hz");
    setupSlider(subLpf, "subLpfHz", "LPF", " Hz");
    setupSlider(subNotchHz, "subNotchHz", "CUT FREQ", " Hz");
    setupSlider(subNotchDb, "subNotchDb", "CUT GAIN", " dB");
    setupSlider(subNotchQ, "subNotchQ", "CUT Q", "");

    // Page 0: Additive M/S EQ
    setupToggle(msEqOn, "msEqOn", "ADDITIVE M/S EQ");
    setupSlider(monoBelow, "monoBelowHz", "MONO BELOW", " Hz");
    setupSlider(msMidLow, "msMidLowDb", "MID LOW", " dB");
    setupSlider(msMidHigh, "msMidHighDb", "MID PRESENCE", " dB");
    setupSlider(msSideAir, "msSideAirDb", "SIDE AIR", " dB");
    setupSlider(msWidth, "msWidth", "WIDTH", "");

    // Page 0: 3-Band Dynamic Multiband
    setupToggle(mbOn, "mbOn", "MULTIBAND DYNAMICS");
    setupSlider(mbXover1, "mbXover1", "CROSSOVER 1", " Hz");
    setupSlider(mbXover2, "mbXover2", "CROSSOVER 2", " Hz");
    const char* ids[3] = { "Low", "Mid", "High" };
    const char* titles[3] = { "LOW BYP", "MID BYP", "HIGH BYP" };
    for (int b = 0; b < 3; ++b)
    {
        const juce::String pre = juce::String("mb") + ids[b];
        setupToggle(mbBandBypass[static_cast<size_t>(b)], pre + "Bypass", titles[b]);
        setupSlider(mbBandThresh[static_cast<size_t>(b)], pre + "ThreshDb", "THRESH", " dB");
        setupSlider(mbBandRatio[static_cast<size_t>(b)], pre + "Ratio", "RATIO", ":1");
        setupSlider(mbBandGain[static_cast<size_t>(b)], pre + "GainDb", "GAIN", " dB");
    }

    // Page 1: Saturation / Tape Color
    setupToggle(satOn, "satOn", "TAPE SATURATION");
    setupSlider(satDrive, "satDriveDb", "DRIVE", " dB");
    setupSlider(satWarmth, "satWarmth", "WARMTH", "");
    setupSlider(satTone, "satToneHz", "TONE", " Hz");
    setupSlider(satMix, "satMix", "MIX", "");

    // Page 1: Glue Compressor
    setupToggle(glueOn, "glueOn", "GLUE COMPRESSOR");
    setupSlider(glueThresh, "glueThreshDb", "THRESH", " dB");
    setupSlider(glueRatio, "glueRatio", "RATIO", ":1");
    setupSlider(glueAttack, "glueAttackMs", "ATTACK", " ms");
    setupSlider(glueRelease, "glueReleaseMs", "RELEASE", " ms");
    setupSlider(glueMakeup, "glueMakeupDb", "MAKEUP", " dB");
    setupSlider(glueMix, "glueMix", "MIX", "");

    // Page 1: Brickwall Limiter
    setupToggle(limOn, "limOn", "BRICKWALL LIMITER");
    setupSlider(limDrive, "limDriveDb", "INPUT DRIVE", " dB");
    setupSlider(limCeiling, "limCeilingDb", "CEILING", " dBFS");
    setupSlider(limRelease, "limReleaseMs", "RELEASE", " ms");

    applyTheme();
    setPage(0);
    setSize(980, 560);
    startTimerHz(20);
}

MasterRackAudioProcessorEditor::~MasterRackAudioProcessorEditor()
{
    stopTimer();
    tabEqMbBtn.setLookAndFeel(nullptr);
    tabDynBtn.setLookAndFeel(nullptr);
    resetBtn.setLookAndFeel(nullptr);
    bypassBtn.button.setLookAndFeel(nullptr);
    monoCheckBtn.button.setLookAndFeel(nullptr);
    subEqOn.button.setLookAndFeel(nullptr);
    msEqOn.button.setLookAndFeel(nullptr);
    mbOn.button.setLookAndFeel(nullptr);
    satOn.button.setLookAndFeel(nullptr);
    glueOn.button.setLookAndFeel(nullptr);
    limOn.button.setLookAndFeel(nullptr);
    for (auto& b : mbBandBypass) b.button.setLookAndFeel(nullptr);

    auto clearSliders = [](std::initializer_list<ParamSlider*> list)
    {
        for (auto* ps : list)
            ps->slider.setLookAndFeel(nullptr);
    };
    clearSliders({ &subHpf, &subLpf, &subNotchHz, &subNotchDb, &subNotchQ,
                   &monoBelow, &msMidLow, &msMidHigh, &msSideAir, &msWidth,
                   &mbXover1, &mbXover2,
                   &satDrive, &satWarmth, &satTone, &satMix,
                   &glueThresh, &glueRatio, &glueAttack, &glueRelease, &glueMakeup, &glueMix,
                   &limDrive, &limCeiling, &limRelease });
    for (int b = 0; b < 3; ++b)
    {
        mbBandThresh[static_cast<size_t>(b)].slider.setLookAndFeel(nullptr);
        mbBandRatio[static_cast<size_t>(b)].slider.setLookAndFeel(nullptr);
        mbBandGain[static_cast<size_t>(b)].slider.setLookAndFeel(nullptr);
    }
}

void MasterRackAudioProcessorEditor::setupSlider(ParamSlider& ps, const juce::String& paramId,
                                                 const juce::String& title, const juce::String& suffix)
{
    ps.label.setText(title, juce::dontSendNotification);
    ps.label.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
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

void MasterRackAudioProcessorEditor::setPage(int p)
{
    page = p;
    tabEqMbBtn.setToggleState(page == 0, juce::dontSendNotification);
    tabDynBtn.setToggleState(page == 1, juce::dontSendNotification);

    const bool p0 = (page == 0);
    const bool p1 = (page == 1);

    eqGraph.setVisible(p0);
    subEqOn.button.setVisible(p0);
    for (auto* ps : { &subHpf, &subLpf, &subNotchHz, &subNotchDb, &subNotchQ })
    {
        ps->label.setVisible(p0);
        ps->slider.setVisible(p0);
    }
    msEqOn.button.setVisible(p0);
    for (auto* ps : { &monoBelow, &msMidLow, &msMidHigh, &msSideAir, &msWidth })
    {
        ps->label.setVisible(p0);
        ps->slider.setVisible(p0);
    }
    mbOn.button.setVisible(p0);
    for (auto* ps : { &mbXover1, &mbXover2 })
    {
        ps->label.setVisible(p0);
        ps->slider.setVisible(p0);
    }
    for (int b = 0; b < 3; ++b)
    {
        mbBandBypass[static_cast<size_t>(b)].button.setVisible(p0);
        mbBandThresh[static_cast<size_t>(b)].label.setVisible(p0);
        mbBandThresh[static_cast<size_t>(b)].slider.setVisible(p0);
        mbBandRatio[static_cast<size_t>(b)].label.setVisible(p0);
        mbBandRatio[static_cast<size_t>(b)].slider.setVisible(p0);
        mbBandGain[static_cast<size_t>(b)].label.setVisible(p0);
        mbBandGain[static_cast<size_t>(b)].slider.setVisible(p0);
    }

    satOn.button.setVisible(p1);
    for (auto* ps : { &satDrive, &satWarmth, &satTone, &satMix })
    {
        ps->label.setVisible(p1);
        ps->slider.setVisible(p1);
    }
    glueOn.button.setVisible(p1);
    for (auto* ps : { &glueThresh, &glueRatio, &glueAttack, &glueRelease, &glueMakeup, &glueMix })
    {
        ps->label.setVisible(p1);
        ps->slider.setVisible(p1);
    }
    limOn.button.setVisible(p1);
    for (auto* ps : { &limDrive, &limCeiling, &limRelease })
    {
        ps->label.setVisible(p1);
        ps->slider.setVisible(p1);
    }

    resized();
    repaint();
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
    for (auto* ps : { &subHpf, &subLpf, &subNotchHz, &subNotchDb, &subNotchQ,
                      &monoBelow, &msMidLow, &msMidHigh, &msSideAir, &msWidth,
                      &mbXover1, &mbXover2,
                      &satDrive, &satWarmth, &satTone, &satMix,
                      &glueThresh, &glueRatio, &glueAttack, &glueRelease, &glueMakeup, &glueMix,
                      &limDrive, &limCeiling, &limRelease })
    {
        styleSlider(*ps);
    }
    for (int b = 0; b < 3; ++b)
    {
        styleSlider(mbBandThresh[static_cast<size_t>(b)]);
        styleSlider(mbBandRatio[static_cast<size_t>(b)]);
        styleSlider(mbBandGain[static_cast<size_t>(b)]);
    }
}

void MasterRackAudioProcessorEditor::timerCallback()
{
    const float pl = processor.peakL.load(std::memory_order_relaxed);
    const float pr = processor.peakR.load(std::memory_order_relaxed);
    peakLSmoothed = pl > peakLSmoothed ? pl : peakLSmoothed * 0.85f;
    peakRSmoothed = pr > peakRSmoothed ? pr : peakRSmoothed * 0.85f;
    lufsSmoothed = lufsSmoothed + 0.25f * (processor.shortTermLufs.load(std::memory_order_relaxed) - lufsSmoothed);
    corrSmoothed = corrSmoothed + 0.25f * (processor.correlation.load(std::memory_order_relaxed) - corrSmoothed);
    glueGrSmoothed = std::max(processor.glueGrDb.load(std::memory_order_relaxed), glueGrSmoothed * 0.82f);
    limGrSmoothed = std::max(processor.limiterGrDb.load(std::memory_order_relaxed), limGrSmoothed * 0.82f);
    for (int b = 0; b < 3; ++b)
    {
        const float raw = processor.bandGrDb[static_cast<size_t>(b)].load(std::memory_order_relaxed);
        mbGrSmoothed[static_cast<size_t>(b)] = std::max(raw, mbGrSmoothed[static_cast<size_t>(b)] * 0.82f);
    }
    if (page == 0)
        eqGraph.updateSpectrum();
    repaint();
}

void MasterRackAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);

    auto drawCard = [&](juce::Rectangle<int> r)
    {
        if (r.isEmpty())
            return;
        g.setColour(panel);
        g.fillRoundedRectangle(r.toFloat(), 5.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(r.toFloat(), 5.0f, 1.0f);
    };

    if (page == 0)
    {
        drawCard(subBox);
        drawCard(msBox);
        drawCard(mbBox);

        // Multiband GR bars
        if (!mbBox.isEmpty())
        {
            auto grArea = mbBox.reduced(12, 10).removeFromBottom(66);
            const char* names[3] = { "LOW GR", "MID GR", "HIGH GR" };
            for (int b = 0; b < 3; ++b)
                drawGrBar(g, grArea.removeFromTop(18), mbGrSmoothed[static_cast<size_t>(b)], names[b]), grArea.removeFromTop(5);
        }
    }
    else
    {
        drawCard(satBox);
        drawCard(glueBox);
        drawCard(limBox);
        drawCard(meterBox);

        if (!glueBox.isEmpty())
            drawGrBar(g, glueBox.reduced(12, 12).removeFromBottom(20), glueGrSmoothed, "GLUE GR");
        if (!limBox.isEmpty())
            drawGrBar(g, limBox.reduced(12, 12).removeFromBottom(20), limGrSmoothed, "LIMIT GR");

        if (!meterBox.isEmpty())
        {
            auto m = meterBox.reduced(14, 12);
            g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
            g.setColour(textColour);
            g.drawText("METERING & REFERENCE (NON-DESTRUCTIVE)", m.removeFromTop(20), juce::Justification::centredLeft, false);
            m.removeFromTop(8);

            g.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
            g.setColour(accent);
            g.drawText(juce::String(lufsSmoothed, 1) + " LUFS", m.removeFromTop(30), juce::Justification::centredLeft, false);

            const float pDbL = 20.0f * std::log10(std::max(1.0e-5f, peakLSmoothed));
            const float pDbR = 20.0f * std::log10(std::max(1.0e-5f, peakRSmoothed));
            g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
            g.setColour(textColour);
            g.drawText("PEAK L: " + juce::String(pDbL, 1) + " dBFS    R: " + juce::String(pDbR, 1) + " dBFS",
                       m.removeFromTop(22), juce::Justification::centredLeft, false);

            m.removeFromTop(8);
            g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
            g.setColour(dimText);
            g.drawText("PHASE CORRELATION: " + juce::String(corrSmoothed, 2), m.removeFromTop(18), juce::Justification::centredLeft, false);

            auto corrBar = m.removeFromTop(14).toFloat();
            g.setColour(background.darker(0.35f));
            g.fillRoundedRectangle(corrBar, 3.0f);
            const float midX = corrBar.getCentreX();
            const float xPos = corrBar.getX() + (corrSmoothed * 0.5f + 0.5f) * corrBar.getWidth();
            g.setColour(corrSmoothed < 0.0f ? juce::Colour(0xffe05a47) : accent);
            g.fillRoundedRectangle(juce::Rectangle<float>(std::min(midX, xPos), corrBar.getY() + 2.0f,
                                                          std::max(3.0f, std::abs(xPos - midX)), corrBar.getHeight() - 4.0f), 2.0f);
            g.setColour(lineColour);
            g.drawRoundedRectangle(corrBar, 3.0f, 1.0f);
        }
    }

    // Persistent bottom metering strip
    if (!meterStrip.isEmpty())
    {
        g.setColour(panel);
        g.fillRect(meterStrip);
        g.setColour(lineColour);
        g.drawHorizontalLine(meterStrip.getY(), 0.0f, static_cast<float>(getWidth()));

        auto row = meterStrip.reduced(14, 4);
        const float pMaxDb = 20.0f * std::log10(std::max(1.0e-5f, std::max(peakLSmoothed, peakRSmoothed)));
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.setColour(textColour);
        g.drawText("LUFS " + juce::String(lufsSmoothed, 1), row.removeFromLeft(110), juce::Justification::centredLeft, false);
        g.drawText("PEAK " + juce::String(pMaxDb, 1) + " dBFS", row.removeFromLeft(130), juce::Justification::centredLeft, false);
        g.setColour(corrSmoothed < 0.0f ? juce::Colour(0xffe05a47) : dimText);
        g.drawText("CORR " + juce::String(corrSmoothed, 2), row.removeFromLeft(95), juce::Justification::centredLeft, false);
        g.setColour(limGrSmoothed > 0.2f ? accent : dimText);
        g.drawText("LIM GR -" + juce::String(limGrSmoothed, 1) + " dB", row.removeFromLeft(120), juce::Justification::centredLeft, false);
    }
}

void MasterRackAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop(42).reduced(12, 8);
    titleLabel.setBounds(top.removeFromLeft(275));
    tabEqMbBtn.setBounds(top.removeFromLeft(150));
    top.removeFromLeft(6);
    tabDynBtn.setBounds(top.removeFromLeft(165));
    resetBtn.setBounds(top.removeFromRight(68));
    top.removeFromRight(6);
    monoCheckBtn.button.setBounds(top.removeFromRight(102));
    top.removeFromRight(6);
    bypassBtn.button.setBounds(top.removeFromRight(76));

    meterStrip = area.removeFromBottom(30);
    auto body = area.reduced(12, 10);

    auto placeRow = [](juce::Rectangle<int>& r, ParamSlider& ps, int rowH = 22)
    {
        auto row = r.removeFromTop(rowH);
        ps.label.setBounds(row.removeFromLeft(88));
        ps.slider.setBounds(row);
        r.removeFromTop(4);
    };

    if (page == 0)
    {
        const int gap = 12;
        auto left = body.removeFromLeft((body.getWidth() - gap) * 54 / 100);
        body.removeFromLeft(gap);
        auto right = body;

        eqGraph.setBounds(left.removeFromTop(215));
        left.removeFromTop(10);

        const int halfW = (left.getWidth() - 10) / 2;
        subBox = left.removeFromLeft(halfW);
        left.removeFromLeft(10);
        msBox = left;

        auto sIn = subBox.reduced(10, 10);
        subEqOn.button.setBounds(sIn.removeFromTop(24));
        sIn.removeFromTop(8);
        placeRow(sIn, subHpf);
        placeRow(sIn, subLpf);
        placeRow(sIn, subNotchHz);
        placeRow(sIn, subNotchDb);
        placeRow(sIn, subNotchQ);

        auto mIn = msBox.reduced(10, 10);
        msEqOn.button.setBounds(mIn.removeFromTop(24));
        mIn.removeFromTop(8);
        placeRow(mIn, monoBelow);
        placeRow(mIn, msMidLow);
        placeRow(mIn, msMidHigh);
        placeRow(mIn, msSideAir);
        placeRow(mIn, msWidth);

        mbBox = right;
        auto bIn = mbBox.reduced(12, 10);
        mbOn.button.setBounds(bIn.removeFromTop(24));
        bIn.removeFromTop(8);
        placeRow(bIn, mbXover1);
        placeRow(bIn, mbXover2);
        bIn.removeFromTop(6);

        bIn.removeFromBottom(74); // space for GR bars painted in paint()
        const int bw = (bIn.getWidth() - 12) / 3;
        for (int b = 0; b < 3; ++b)
        {
            auto col = bIn.removeFromLeft(bw);
            if (b < 2) bIn.removeFromLeft(6);
            mbBandBypass[static_cast<size_t>(b)].button.setBounds(col.removeFromTop(22));
            col.removeFromTop(6);
            auto placeCol = [&](ParamSlider& ps)
            {
                ps.label.setBounds(col.removeFromTop(14));
                ps.slider.setBounds(col.removeFromTop(22));
                col.removeFromTop(6);
            };
            placeCol(mbBandThresh[static_cast<size_t>(b)]);
            placeCol(mbBandRatio[static_cast<size_t>(b)]);
            placeCol(mbBandGain[static_cast<size_t>(b)]);
        }
    }
    else
    {
        const int gap = 12;
        const int colW = (body.getWidth() - gap) / 2;
        const int rowH = (body.getHeight() - gap) / 2;

        auto topRow = body.removeFromTop(rowH);
        body.removeFromTop(gap);
        satBox = topRow.removeFromLeft(colW);
        topRow.removeFromLeft(gap);
        glueBox = topRow;
        limBox = body.removeFromLeft(colW);
        body.removeFromLeft(gap);
        meterBox = body;

        auto satIn = satBox.reduced(12, 12);
        satOn.button.setBounds(satIn.removeFromTop(24));
        satIn.removeFromTop(10);
        placeRow(satIn, satDrive);
        placeRow(satIn, satWarmth);
        placeRow(satIn, satTone);
        placeRow(satIn, satMix);

        auto gIn = glueBox.reduced(12, 12);
        glueOn.button.setBounds(gIn.removeFromTop(24));
        gIn.removeFromTop(8);
        placeRow(gIn, glueThresh);
        placeRow(gIn, glueRatio);
        placeRow(gIn, glueAttack);
        placeRow(gIn, glueRelease);
        placeRow(gIn, glueMakeup);
        placeRow(gIn, glueMix);

        auto lIn = limBox.reduced(12, 12);
        limOn.button.setBounds(lIn.removeFromTop(24));
        lIn.removeFromTop(12);
        placeRow(lIn, limDrive);
        placeRow(lIn, limCeiling);
        placeRow(lIn, limRelease);
    }
}
} // namespace studio::masterrack
