#include "SliceScramblerEditor.h"

namespace studio::slicescr
{
SliceScramblerAudioProcessorEditor::SliceScramblerAudioProcessorEditor(SliceScramblerAudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p)
{
    auto& apvts = audioProcessor.apvts;

    setLookAndFeel(&localLookAndFeel);

    addAndMakeVisible(loadBtn);
    loadBtn.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser>(
            "Select Audio Sample", juce::File{}, "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                 [this](const juce::FileChooser& fc)
                                 {
                                     auto file = fc.getResult();
                                     if (file.existsAsFile())
                                         audioProcessor.loadSampleFile(file);
                                 });
    };

    sliceModeBox.addItemList({ "Equal", "Transient" }, 1);
    addAndMakeVisible(sliceModeBox);
    sliceModeAtt = std::make_unique<ComboAtt>(apvts, "sliceMode", sliceModeBox);

    makeRotary(sliceCountSlider, sliceCountLbl, "Slices");
    sliceCountAtt = std::make_unique<SliderAtt>(apvts, "sliceCount", sliceCountSlider);

    makeRotary(transientSensSlider, transientSensLbl, "Sens");
    transientSensAtt = std::make_unique<SliderAtt>(apvts, "transientSens", transientSensSlider);

    makeRotary(scrambleProbSlider, scrambleProbLbl, "Scramble %");
    scrambleProbAtt = std::make_unique<SliderAtt>(apvts, "scrambleProb", scrambleProbSlider);

    addAndMakeVisible(scrambleBtn);
    scrambleBtn.onClick = [this] { audioProcessor.scrambleSlices(); };

    addAndMakeVisible(resetScrambleBtn);
    resetScrambleBtn.onClick = [this] { audioProcessor.resetScramble(); };

    addAndMakeVisible(waveform);
    waveform.onFileDropped = [this](const juce::File& f) { audioProcessor.loadSampleFile(f); };
    waveform.onSliceSelectedAndTriggered = [this](int idx)
    {
        selectSlice(idx);
        audioProcessor.triggerSliceFromUI(idx);
    };
    waveform.onSliceReleased = [this](int idx)
    {
        audioProcessor.releaseSliceFromUI(idx);
    };

    for (size_t i = 0; i < SliceConfig::kMaxSlices; ++i)
    {
        const int idx = static_cast<int>(i);
        auto& pad = pads[i];
        pad.setButtonText(juce::String(idx + 1));
        pad.onPressDown = [this, idx]
        {
            selectSlice(idx);
            audioProcessor.triggerSliceFromUI(idx);
        };
        pad.onPressUp = [this, idx]
        {
            audioProcessor.releaseSliceFromUI(idx);
        };
        addAndMakeVisible(pad);
    }

    addAndMakeVisible(arpOnBtn);
    arpOnAtt = std::make_unique<ButtonAtt>(apvts, "arpOn", arpOnBtn);

    arpModeBox.addItemList({ "Up", "Down", "Up/Down", "Random All", "Random Held" }, 1);
    addAndMakeVisible(arpModeBox);
    arpModeAtt = std::make_unique<ComboAtt>(apvts, "arpMode", arpModeBox);

    arpRateBox.addItemList({ "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" }, 1);
    addAndMakeVisible(arpRateBox);
    arpRateAtt = std::make_unique<ComboAtt>(apvts, "arpRate", arpRateBox);

    makeRotary(arpGateSlider, arpGateLbl, "Gate");
    arpGateAtt = std::make_unique<SliderAtt>(apvts, "arpGate", arpGateSlider);

    makeRotary(arpBpmSlider, arpBpmLbl, "BPM");
    arpBpmAtt = std::make_unique<SliderAtt>(apvts, "arpBpm", arpBpmSlider);

    addAndMakeVisible(sliceEditorTitle);
    sliceEditorTitle.setFont(juce::FontOptions(15.0f, juce::Font::bold));

    addAndMakeVisible(copyAllBtn);
    copyAllBtn.onClick = [this] { audioProcessor.copySliceParamsToAll(selectedSlice); };

    makeRotary(sAttack, sAttackLbl, "Attack");
    makeRotary(sDecay, sDecayLbl, "Decay");
    makeRotary(sSustain, sSustainLbl, "Sustain");
    makeRotary(sRelease, sReleaseLbl, "Release");

    sFilterType.addItemList({ "Bypass", "LowPass", "HighPass", "BandPass" }, 1);
    addAndMakeVisible(sFilterType);
    makeRotary(sCutoff, sCutoffLbl, "Cutoff");
    makeRotary(sResonance, sResLbl, "Res");

    makeRotary(sPitch, sPitchLbl, "Pitch");
    makeRotary(sDrive, sDriveLbl, "Drive");
    makeRotary(sCrush, sCrushLbl, "Crush");
    makeRotary(sPan, sPanLbl, "Pan");
    makeRotary(sGain, sGainLbl, "Level");

    makeRotary(gDelayTime, gDelayTimeLbl, "Delay ms");
    gDelayTimeAtt = std::make_unique<SliderAtt>(apvts, "delayTime", gDelayTime);
    makeRotary(gDelayFb, gDelayFbLbl, "Feedback");
    gDelayFbAtt = std::make_unique<SliderAtt>(apvts, "delayFeedback", gDelayFb);
    makeRotary(gDelayMix, gDelayMixLbl, "Delay Mix");
    gDelayMixAtt = std::make_unique<SliderAtt>(apvts, "delayMix", gDelayMix);

    makeRotary(gRevSize, gRevSizeLbl, "Rev Size");
    gRevSizeAtt = std::make_unique<SliderAtt>(apvts, "reverbSize", gRevSize);
    makeRotary(gRevDamp, gRevDampLbl, "Rev Damp");
    gRevDampAtt = std::make_unique<SliderAtt>(apvts, "reverbDamp", gRevDamp);
    makeRotary(gRevMix, gRevMixLbl, "Rev Mix");
    gRevMixAtt = std::make_unique<SliderAtt>(apvts, "reverbMix", gRevMix);

    makeRotary(gMasterCutoff, gMasterCutoffLbl, "Master LP");
    gMasterCutoffAtt = std::make_unique<SliderAtt>(apvts, "masterCutoff", gMasterCutoff);
    makeRotary(gMasterGain, gMasterGainLbl, "Master dB");
    gMasterGainAtt = std::make_unique<SliderAtt>(apvts, "masterGain", gMasterGain);

    apvts.addParameterListener("sliceMode", this);
    apvts.addParameterListener("sliceCount", this);
    apvts.addParameterListener("transientSens", this);

    selectSlice(0);
    applyFksTheme();
    setSize(980, 680);
    startTimerHz(30);
}

SliceScramblerAudioProcessorEditor::~SliceScramblerAudioProcessorEditor()
{
    stopTimer();
    audioProcessor.apvts.removeParameterListener("sliceMode", this);
    audioProcessor.apvts.removeParameterListener("sliceCount", this);
    audioProcessor.apvts.removeParameterListener("transientSens", this);
    setLookAndFeel(nullptr);
}

void SliceScramblerAudioProcessorEditor::applyFksTheme()
{
    lastBg = background;
    lastAccent = accent;

    const auto onAccentText = accent.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;
    const auto onWarnText = warnColour.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;

    localLookAndFeel.setColour(juce::Slider::rotarySliderFillColourId, accent);
    localLookAndFeel.setColour(juce::Slider::rotarySliderOutlineColourId, lineColour);
    localLookAndFeel.setColour(juce::Slider::thumbColourId, warnColour);
    localLookAndFeel.setColour(juce::Slider::textBoxTextColourId, textColour);
    localLookAndFeel.setColour(juce::Slider::textBoxBackgroundColourId, background.darker(0.10f));
    localLookAndFeel.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);

    localLookAndFeel.setColour(juce::ComboBox::backgroundColourId, panelRaised);
    localLookAndFeel.setColour(juce::ComboBox::textColourId, textColour);
    localLookAndFeel.setColour(juce::ComboBox::outlineColourId, lineColour);
    localLookAndFeel.setColour(juce::ComboBox::arrowColourId, accent);

    localLookAndFeel.setColour(juce::PopupMenu::backgroundColourId, panel);
    localLookAndFeel.setColour(juce::PopupMenu::textColourId, textColour);
    localLookAndFeel.setColour(juce::PopupMenu::highlightedBackgroundColourId, panelRaised.interpolatedWith(accent, 0.30f));
    localLookAndFeel.setColour(juce::PopupMenu::highlightedTextColourId, textColour);

    localLookAndFeel.setColour(juce::TextButton::buttonColourId, panelRaised);
    localLookAndFeel.setColour(juce::TextButton::textColourOffId, textColour);
    localLookAndFeel.setColour(juce::TextButton::buttonOnColourId, accent);
    localLookAndFeel.setColour(juce::TextButton::textColourOnId, onAccentText);

    localLookAndFeel.setColour(juce::ToggleButton::textColourId, textColour);
    localLookAndFeel.setColour(juce::ToggleButton::tickColourId, accent);
    localLookAndFeel.setColour(juce::ToggleButton::tickDisabledColourId, dimText);

    loadBtn.setColour(juce::TextButton::buttonColourId, accent);
    loadBtn.setColour(juce::TextButton::textColourOffId, onAccentText);

    scrambleBtn.setColour(juce::TextButton::buttonColourId, warnColour);
    scrambleBtn.setColour(juce::TextButton::textColourOffId, onWarnText);

    resetScrambleBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
    resetScrambleBtn.setColour(juce::TextButton::textColourOffId, textColour);

    copyAllBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
    copyAllBtn.setColour(juce::TextButton::textColourOffId, textColour);

    arpOnBtn.setColour(juce::ToggleButton::textColourId, textColour);
    arpOnBtn.setColour(juce::ToggleButton::tickColourId, accent);

    sliceEditorTitle.setColour(juce::Label::textColourId, accent);

    for (auto* l : { &sliceCountLbl, &transientSensLbl, &scrambleProbLbl,
                     &arpGateLbl, &arpBpmLbl,
                     &sAttackLbl, &sDecayLbl, &sSustainLbl, &sReleaseLbl,
                     &sCutoffLbl, &sResLbl,
                     &sPitchLbl, &sDriveLbl, &sCrushLbl, &sPanLbl, &sGainLbl,
                     &gDelayTimeLbl, &gDelayFbLbl, &gDelayMixLbl,
                     &gRevSizeLbl, &gRevDampLbl, &gRevMixLbl,
                     &gMasterCutoffLbl, &gMasterGainLbl })
    {
        l->setColour(juce::Label::textColourId, dimText);
    }

    repaint();
    waveform.repaint();
}

void SliceScramblerAudioProcessorEditor::makeRotary(juce::Slider& s, juce::Label& l, const juce::String& text)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 58, 16);
    s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible(s);

    l.setText(text, juce::dontSendNotification);
    l.setJustificationType(juce::Justification::centred);
    l.setFont(juce::FontOptions(11.5f));
    l.setColour(juce::Label::textColourId, dimText);
    addAndMakeVisible(l);
}

void SliceScramblerAudioProcessorEditor::parameterChanged(const juce::String& parameterID, float)
{
    if (parameterID == "sliceMode" || parameterID == "sliceCount" || parameterID == "transientSens")
    {
        juce::MessageManager::callAsync([safeThis = juce::Component::SafePointer<SliceScramblerAudioProcessorEditor>(this)]
        {
            if (safeThis)
                safeThis->audioProcessor.recomputeSlices();
        });
    }
}

void SliceScramblerAudioProcessorEditor::selectSlice(int index)
{
    selectedSlice = juce::jlimit(0, SliceConfig::kMaxSlices - 1, index);
    sliceEditorTitle.setText("SLICE " + juce::String(selectedSlice + 1) + "  |  ADSR, FILTER & FX",
                             juce::dontSendNotification);

    sAttackAtt.reset();
    sDecayAtt.reset();
    sSustainAtt.reset();
    sReleaseAtt.reset();
    sFilterTypeAtt.reset();
    sCutoffAtt.reset();
    sResAtt.reset();
    sPitchAtt.reset();
    sDriveAtt.reset();
    sCrushAtt.reset();
    sPanAtt.reset();
    sGainAtt.reset();

    auto& apvts = audioProcessor.apvts;
    sAttackAtt     = std::make_unique<SliderAtt>(apvts, SliceConfig::sliceParamId(selectedSlice, "attack"), sAttack);
    sDecayAtt      = std::make_unique<SliderAtt>(apvts, SliceConfig::sliceParamId(selectedSlice, "decay"), sDecay);
    sSustainAtt    = std::make_unique<SliderAtt>(apvts, SliceConfig::sliceParamId(selectedSlice, "sustain"), sSustain);
    sReleaseAtt    = std::make_unique<SliderAtt>(apvts, SliceConfig::sliceParamId(selectedSlice, "release"), sRelease);
    sFilterTypeAtt = std::make_unique<ComboAtt>(apvts, SliceConfig::sliceParamId(selectedSlice, "filterType"), sFilterType);
    sCutoffAtt     = std::make_unique<SliderAtt>(apvts, SliceConfig::sliceParamId(selectedSlice, "cutoff"), sCutoff);
    sResAtt        = std::make_unique<SliderAtt>(apvts, SliceConfig::sliceParamId(selectedSlice, "resonance"), sResonance);
    sPitchAtt      = std::make_unique<SliderAtt>(apvts, SliceConfig::sliceParamId(selectedSlice, "pitch"), sPitch);
    sDriveAtt      = std::make_unique<SliderAtt>(apvts, SliceConfig::sliceParamId(selectedSlice, "drive"), sDrive);
    sCrushAtt      = std::make_unique<SliderAtt>(apvts, SliceConfig::sliceParamId(selectedSlice, "crush"), sCrush);
    sPanAtt        = std::make_unique<SliderAtt>(apvts, SliceConfig::sliceParamId(selectedSlice, "pan"), sPan);
    sGainAtt       = std::make_unique<SliderAtt>(apvts, SliceConfig::sliceParamId(selectedSlice, "gain"), sGain);
}

void SliceScramblerAudioProcessorEditor::timerCallback()
{
    if (lastBg != background || lastAccent != accent)
        applyFksTheme();

    auto sample = audioProcessor.getSampleData();
    auto layout = audioProcessor.getSliceLayoutCopy();
    const uint32_t mask = audioProcessor.getActiveSliceMask();

    waveform.setData(sample, layout, selectedSlice, mask);

    for (size_t i = 0; i < SliceConfig::kMaxSlices; ++i)
    {
        const int idx = static_cast<int>(i);
        const bool enabled = (idx < layout.numSlices);
        pads[i].setEnabled(enabled);
        pads[i].setAlpha(enabled ? 1.0f : 0.3f);

        const int mapped = layout.scrambleOrder[i];
        juce::String txt = juce::String(idx + 1);
        if (enabled && mapped != idx)
            txt += "->" + juce::String(mapped + 1);
        pads[i].setButtonText(txt);
        pads[i].setPadState(idx == selectedSlice, (mask & (1u << idx)) != 0);
    }
}

void SliceScramblerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);

    auto drawCard = [&](juce::Rectangle<int> r, const juce::String& title)
    {
        g.setColour(panel);
        g.fillRoundedRectangle(r.toFloat(), 8.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(r.toFloat(), 8.0f, 1.0f);
        if (title.isNotEmpty())
        {
            g.setColour(dimText);
            g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
            g.drawText(title, r.getX() + 10, r.getY() + 6, r.getWidth() - 20, 18, juce::Justification::left);
        }
    };

    drawCard({ 12, 240, 320, 290 }, "SLICE PADS & ARPEGGIATOR");
    drawCard({ 344, 240, 624, 290 }, "");
    drawCard({ 12, 542, 956, 126 }, "GLOBAL EFFECTS");

    g.setColour(accent);
    g.fillRoundedRectangle(14.0f, 16.0f, 3.0f, 18.0f, 1.5f);
    g.setColour(textColour);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("SLICE SCRAMBLER", 24, 12, 210, 26, juce::Justification::left);
}

void SliceScramblerAudioProcessorEditor::resized()
{
    loadBtn.setBounds(16, 46, 118, 30);
    sliceModeBox.setBounds(144, 46, 108, 30);

    auto placeKnob = [](juce::Slider& s, juce::Label& l, int x, int y, int w, int h)
    {
        l.setBounds(x, y, w, 14);
        s.setBounds(x, y + 14, w, h - 14);
    };

    placeKnob(sliceCountSlider, sliceCountLbl, 264, 10, 74, 74);
    placeKnob(transientSensSlider, transientSensLbl, 344, 10, 74, 74);
    placeKnob(scrambleProbSlider, scrambleProbLbl, 434, 10, 82, 74);

    scrambleBtn.setBounds(530, 30, 106, 34);
    resetScrambleBtn.setBounds(644, 30, 76, 34);

    waveform.setBounds(12, 92, getWidth() - 24, 136);

    int padX = 24, padY = 270, padW = 68, padH = 28;
    for (size_t i = 0; i < SliceConfig::kMaxSlices; ++i)
    {
        const int idx = static_cast<int>(i);
        const int col = idx % 4;
        const int row = idx / 4;
        pads[i].setBounds(padX + col * (padW + 8), padY + row * (padH + 6), padW, padH);
    }

    arpOnBtn.setBounds(24, 412, 82, 26);
    arpModeBox.setBounds(110, 412, 126, 26);
    arpRateBox.setBounds(242, 412, 76, 26);
    placeKnob(arpGateSlider, arpGateLbl, 42, 444, 84, 78);
    placeKnob(arpBpmSlider, arpBpmLbl, 162, 444, 84, 78);

    sliceEditorTitle.setBounds(358, 248, 360, 22);
    copyAllBtn.setBounds(818, 246, 136, 26);

    placeKnob(sAttack, sAttackLbl, 360, 286, 72, 84);
    placeKnob(sDecay, sDecayLbl, 436, 286, 72, 84);
    placeKnob(sSustain, sSustainLbl, 512, 286, 72, 84);
    placeKnob(sRelease, sReleaseLbl, 588, 286, 72, 84);

    sFilterType.setBounds(682, 314, 108, 26);
    placeKnob(sCutoff, sCutoffLbl, 800, 286, 76, 84);
    placeKnob(sResonance, sResLbl, 882, 286, 72, 84);

    placeKnob(sPitch, sPitchLbl, 372, 414, 90, 92);
    placeKnob(sDrive, sDriveLbl, 488, 414, 90, 92);
    placeKnob(sCrush, sCrushLbl, 604, 414, 90, 92);
    placeKnob(sPan, sPanLbl, 720, 414, 90, 92);
    placeKnob(sGain, sGainLbl, 836, 414, 90, 92);

    const int gx = 28, gy = 568, gw = 92, gh = 92, gap = 114;
    placeKnob(gDelayTime, gDelayTimeLbl, gx + gap * 0, gy, gw, gh);
    placeKnob(gDelayFb, gDelayFbLbl, gx + gap * 1, gy, gw, gh);
    placeKnob(gDelayMix, gDelayMixLbl, gx + gap * 2, gy, gw, gh);
    placeKnob(gRevSize, gRevSizeLbl, gx + gap * 3 + 18, gy, gw, gh);
    placeKnob(gRevDamp, gRevDampLbl, gx + gap * 4 + 18, gy, gw, gh);
    placeKnob(gRevMix, gRevMixLbl, gx + gap * 5 + 18, gy, gw, gh);
    placeKnob(gMasterCutoff, gMasterCutoffLbl, gx + gap * 6 + 36, gy, gw, gh);
    placeKnob(gMasterGain, gMasterGainLbl, gx + gap * 7 + 36, gy, gw, gh);
}
} // namespace studio::slicescr
