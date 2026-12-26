#include "MixerCoreEditor.h"
#include "../Shared.h"

namespace mixercore
{
MixerCoreAudioProcessorEditor::MixerCoreAudioProcessorEditor(MixerCoreAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&localLookAndFeel);
    titleLabel.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
    addAndMakeVisible(titleLabel);

    detectedLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::plain)));
    addAndMakeVisible(detectedLabel);

    rescanBtn.setTooltip("Rescan all live audio inputs across engine lanes");
    rescanBtn.onClick = [this] { refreshLaneLists(); };
    addAndMakeVisible(rescanBtn);

    targetLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    targetLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(targetLabel);

    targetBox.setTooltip("Send the merged signal directly into another lane's audio input");
    targetBox.onChange = [this]
    {
        if (updatingUi)
            return;
        const int sel = targetBox.getSelectedId();
        processor.setTargetLaneIndex(sel <= 1 ? -1 : (sel - 2));
    };
    addAndMakeVisible(targetBox);

    sendOnlyBtn.setClickingTogglesState(true);
    sendOnlyBtn.setToggleState(processor.isLocalOutMuted(), juce::dontSendNotification);
    sendOnlyBtn.setTooltip("When enabled, mutes local lane output and sends only to the target lane");
    sendOnlyBtn.onClick = [this] { processor.setLocalOutMuted(sendOnlyBtn.getToggleState()); };
    addAndMakeVisible(sendOnlyBtn);

    for (int i = 0; i < kMaxPatchInputs; ++i)
    {
        auto& row = rows[static_cast<size_t>(i)];
        row.indexLabel.setText(juce::String(i + 1).paddedLeft('0', 2), juce::dontSendNotification);
        row.indexLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        row.indexLabel.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(row.indexLabel);

        row.sourceBox.setTooltip("Select a live engine lane to patch into slot " + juce::String(i + 1));
        row.sourceBox.onChange = [this, i]
        {
            if (updatingUi)
                return;
            const int sel = rows[static_cast<size_t>(i)].sourceBox.getSelectedId();
            processor.setInputSourceLane(i, sel <= 1 ? -1 : (sel - 2));
        };
        addAndMakeVisible(row.sourceBox);

        row.gainSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        row.gainSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        row.gainSlider.setRange(0.0, 2.0, 0.01);
        row.gainSlider.setValue(static_cast<double>(processor.getInputGain(i)), juce::dontSendNotification);
        row.gainSlider.setTooltip("Input gain (0% to 200%)");
        row.gainSlider.onValueChange = [this, i]
        {
            if (!updatingUi)
                processor.setInputGain(i, static_cast<float>(rows[static_cast<size_t>(i)].gainSlider.getValue()));
        };
        addAndMakeVisible(row.gainSlider);

        row.muteBtn.setClickingTogglesState(true);
        row.muteBtn.setToggleState(processor.isInputMuted(i), juce::dontSendNotification);
        row.muteBtn.setTooltip("Mute this patch input");
        row.muteBtn.onClick = [this, i]
        {
            processor.setInputMuted(i, rows[static_cast<size_t>(i)].muteBtn.getToggleState());
        };
        addAndMakeVisible(row.muteBtn);
    }

    outGainLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    outGainLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(outGainLabel);

    outGainSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    outGainSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 20);
    outGainSlider.setRange(0.0, 200.0, 1.0);
    outGainSlider.setTextValueSuffix("%");
    outGainSlider.setValue(static_cast<double>(processor.getOutputGain() * 100.0f), juce::dontSendNotification);
    outGainSlider.setTooltip("Merged output gain");
    outGainSlider.onValueChange = [this]
    {
        if (!updatingUi)
            processor.setOutputGain(static_cast<float>(outGainSlider.getValue() * 0.01));
    };
    addAndMakeVisible(outGainSlider);

    monoBtn.setClickingTogglesState(true);
    monoBtn.setToggleState(processor.isMonoSum(), juce::dontSendNotification);
    monoBtn.setTooltip("Sum the merged output to mono");
    monoBtn.onClick = [this] { processor.setMonoSum(monoBtn.getToggleState()); };
    addAndMakeVisible(monoBtn);

    statusLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::plain)));
    statusLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(statusLabel);

    applyFksTheme();
    refreshLaneLists();
    setSize(680, 390);
    startTimerHz(20);
}

MixerCoreAudioProcessorEditor::~MixerCoreAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void MixerCoreAudioProcessorEditor::applyFksTheme()
{
    lastBg = background;
    lastAccent = accent;

    const auto onAccentText = accent.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;
    const auto onWarnText = warnColour.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;

    // Theme PopupMenus, ComboBoxes, Sliders, Buttons, and Tooltips globally inside this editor.
    localLookAndFeel.setColour(juce::PopupMenu::backgroundColourId, panel);
    localLookAndFeel.setColour(juce::PopupMenu::textColourId, textColour);
    localLookAndFeel.setColour(juce::PopupMenu::highlightedBackgroundColourId, panelRaised.interpolatedWith(accent, 0.30f));
    localLookAndFeel.setColour(juce::PopupMenu::highlightedTextColourId, textColour);

    localLookAndFeel.setColour(juce::ComboBox::backgroundColourId, panelRaised);
    localLookAndFeel.setColour(juce::ComboBox::textColourId, textColour);
    localLookAndFeel.setColour(juce::ComboBox::outlineColourId, lineColour);
    localLookAndFeel.setColour(juce::ComboBox::arrowColourId, accent);

    localLookAndFeel.setColour(juce::Slider::trackColourId, accent);
    localLookAndFeel.setColour(juce::Slider::backgroundColourId, lineColour);
    localLookAndFeel.setColour(juce::Slider::thumbColourId, accent);
    localLookAndFeel.setColour(juce::Slider::textBoxTextColourId, textColour);
    localLookAndFeel.setColour(juce::Slider::textBoxBackgroundColourId, background.darker(0.10f));
    localLookAndFeel.setColour(juce::Slider::textBoxOutlineColourId, lineColour);

    localLookAndFeel.setColour(juce::TextButton::buttonColourId, panelRaised);
    localLookAndFeel.setColour(juce::TextButton::buttonOnColourId, accent);
    localLookAndFeel.setColour(juce::TextButton::textColourOffId, textColour);
    localLookAndFeel.setColour(juce::TextButton::textColourOnId, onAccentText);

    titleLabel.setColour(juce::Label::textColourId, textColour);
    detectedLabel.setColour(juce::Label::textColourId, dimText);
    targetLabel.setColour(juce::Label::textColourId, dimText);
    outGainLabel.setColour(juce::Label::textColourId, dimText);
    statusLabel.setColour(juce::Label::textColourId, dimText);

    auto styleBtn = [onAccentText, onWarnText](juce::TextButton& b, bool isAccentOn)
    {
        b.setColour(juce::TextButton::buttonColourId, panelRaised);
        b.setColour(juce::TextButton::buttonOnColourId, isAccentOn ? accent : warnColour);
        b.setColour(juce::TextButton::textColourOffId, textColour);
        b.setColour(juce::TextButton::textColourOnId, isAccentOn ? onAccentText : onWarnText);
    };
    styleBtn(rescanBtn, true);
    styleBtn(sendOnlyBtn, true);
    styleBtn(monoBtn, true);

    auto styleBox = [](juce::ComboBox& cb)
    {
        cb.setColour(juce::ComboBox::backgroundColourId, panelRaised);
        cb.setColour(juce::ComboBox::textColourId, textColour);
        cb.setColour(juce::ComboBox::outlineColourId, lineColour);
        cb.setColour(juce::ComboBox::arrowColourId, accent);
    };
    styleBox(targetBox);

    outGainSlider.setColour(juce::Slider::trackColourId, accent);
    outGainSlider.setColour(juce::Slider::thumbColourId, accent);
    outGainSlider.setColour(juce::Slider::backgroundColourId, lineColour);
    outGainSlider.setColour(juce::Slider::textBoxTextColourId, textColour);
    outGainSlider.setColour(juce::Slider::textBoxOutlineColourId, lineColour);
    outGainSlider.setColour(juce::Slider::textBoxBackgroundColourId, background.darker(0.10f));

    for (auto& row : rows)
    {
        row.indexLabel.setColour(juce::Label::textColourId, dimText);
        styleBox(row.sourceBox);
        styleBtn(row.muteBtn, false);
        row.gainSlider.setColour(juce::Slider::trackColourId, accent);
        row.gainSlider.setColour(juce::Slider::thumbColourId, accent);
        row.gainSlider.setColour(juce::Slider::backgroundColourId, lineColour);
    }
    repaint();
}

void MixerCoreAudioProcessorEditor::refreshLaneLists()
{
    const bool prev = updatingUi;
    updatingUi = true;

    cachedSources = processor.queryAvailableSources();
    const int selfIdx = processor.getHostLaneIndex();

    int liveCount = 0;
    for (const auto& s : cachedSources)
        if (s.hasLiveSignal)
            ++liveCount;

    detectedLabel.setText(
        juce::String(static_cast<int>(cachedSources.size())) + " lanes  |  " + juce::String(liveCount) + " live",
        juce::dontSendNotification);

    // Update target destination box
    targetBox.clear(juce::dontSendNotification);
    targetBox.addItem("Local Out (Master)", 1);
    for (const auto& s : cachedSources)
    {
        if (s.laneIndex == selfIdx)
            continue;
        const juce::String label = juce::String(s.laneIndex + 1) + ": " + s.name + (s.hasLiveSignal ? " *" : "");
        targetBox.addItem(label, s.laneIndex + 2);
    }
    const int curTarget = processor.getTargetLaneIndex();
    targetBox.setSelectedId(curTarget >= 0 ? (curTarget + 2) : 1, juce::dontSendNotification);

    // Update all input patch slot source selectors
    int activePatches = 0;
    for (int i = 0; i < kMaxPatchInputs; ++i)
    {
        auto& row = rows[static_cast<size_t>(i)];
        const int curSrc = processor.getInputSourceLane(i);
        if (curSrc >= 0 && !processor.isInputMuted(i))
            ++activePatches;

        row.sourceBox.clear(juce::dontSendNotification);
        row.sourceBox.addItem("-- None --", 1);
        for (const auto& s : cachedSources)
        {
            if (s.laneIndex == selfIdx)
                continue;
            const juce::String label = juce::String(s.laneIndex + 1) + ": " + s.name + (s.hasLiveSignal ? " *" : "");
            row.sourceBox.addItem(label, s.laneIndex + 2);
        }
        row.sourceBox.setSelectedId(curSrc >= 0 ? (curSrc + 2) : 1, juce::dontSendNotification);
    }

    const juce::String destText = curTarget >= 0 ? ("Lane " + juce::String(curTarget + 1)) : "Local";
    statusLabel.setText(juce::String(activePatches) + " patched -> " + destText, juce::dontSendNotification);

    updatingUi = prev;
}

void MixerCoreAudioProcessorEditor::timerCallback()
{
    if (lastBg != background || lastAccent != accent)
        applyFksTheme();

    for (int i = 0; i < kMaxPatchInputs; ++i)
    {
        auto& row = rows[static_cast<size_t>(i)];
        const float p = processor.consumeInputPeak(i);
        row.meterLevel = juce::jmax(p, row.meterLevel * 0.78f);
        row.liveSignal = (row.meterLevel > 0.008f);
    }
    const float op = processor.consumeOutputPeak();
    outMeterLevel = juce::jmax(op, outMeterLevel * 0.78f);

    if (++tickCount >= 20)
    {
        tickCount = 0;
        refreshLaneLists();
    }
    repaint();
}

void MixerCoreAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);

    // Header bar with FKS accent stripe (matches FluxRack styling)
    g.setColour(panel);
    g.fillRect(0, 0, getWidth(), 44);
    g.setColour(accent);
    g.fillRoundedRectangle(8.0f, 10.0f, 4.0f, 24.0f, 2.0f);
    g.setColour(lineColour);
    g.drawHorizontalLine(43, 0.0f, static_cast<float>(getWidth()));

    // Two subtle rounded column containers for the patch bay matrix
    auto body = getLocalBounds().withTrimmedTop(44).withTrimmedBottom(44).reduced(10, 8);
    const int colGap = 14;
    const int colW = (body.getWidth() - colGap) / 2;
    g.setColour(panel);
    const auto colLeft = juce::Rectangle<float>(static_cast<float>(body.getX()),
                                                static_cast<float>(body.getY()),
                                                static_cast<float>(colW),
                                                static_cast<float>(body.getHeight()));
    const auto colRight = colLeft.translated(static_cast<float>(colW + colGap), 0.0f);
    g.fillRoundedRectangle(colLeft, 8.0f);
    g.fillRoundedRectangle(colRight, 8.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(colLeft, 8.0f, 1.0f);
    g.drawRoundedRectangle(colRight, 8.0f, 1.0f);

    // Footer bar
    g.setColour(panel);
    g.fillRect(0, getHeight() - 44, getWidth(), 44);
    g.setColour(lineColour);
    g.drawHorizontalLine(getHeight() - 44, 0.0f, static_cast<float>(getWidth()));
    g.drawRect(getLocalBounds(), 1);

    // Patch slot cards + live LEDs + mini meters
    for (int i = 0; i < kMaxPatchInputs; ++i)
    {
        const auto& row = rows[static_cast<size_t>(i)];
        const auto& led = row.ledBounds;
        g.setColour(row.liveSignal ? accent : dimText.withAlpha(0.35f));
        g.fillEllipse(led.toFloat());

        const auto& mb = row.meterBounds;
        g.setColour(panelRaised);
        g.fillRoundedRectangle(mb.toFloat(), 2.0f);
        if (row.meterLevel > 0.001f)
        {
            const float norm = juce::jlimit(0.0f, 1.0f, row.meterLevel);
            const auto fill = mb.toFloat().withWidth(mb.getWidth() * norm);
            g.setColour(norm > 0.9f ? juce::Colour(0xffe04f4f) : accent);
            g.fillRoundedRectangle(fill, 2.0f);
        }
        g.setColour(lineColour);
        g.drawRoundedRectangle(mb.toFloat(), 2.0f, 1.0f);
    }

    // Output merge meter
    g.setColour(panelRaised);
    g.fillRoundedRectangle(outMeterBounds.toFloat(), 3.0f);
    if (outMeterLevel > 0.001f)
    {
        const float norm = juce::jlimit(0.0f, 1.0f, outMeterLevel);
        const auto fill = outMeterBounds.toFloat().withWidth(outMeterBounds.getWidth() * norm);
        g.setColour(norm > 0.9f ? juce::Colour(0xffe04f4f) : accent);
        g.fillRoundedRectangle(fill, 3.0f);
    }
    g.setColour(lineColour);
    g.drawRoundedRectangle(outMeterBounds.toFloat(), 3.0f, 1.0f);
}

void MixerCoreAudioProcessorEditor::resized()
{
    auto header = getLocalBounds().removeFromTop(44).reduced(10, 8);
    header.removeFromLeft(8); // space for FKS vertical accent bar
    titleLabel.setBounds(header.removeFromLeft(96));
    detectedLabel.setBounds(header.removeFromLeft(118));
    rescanBtn.setBounds(header.removeFromLeft(64));

    sendOnlyBtn.setBounds(header.removeFromRight(80));
    header.removeFromRight(6);
    targetBox.setBounds(header.removeFromRight(176));
    header.removeFromRight(6);
    targetLabel.setBounds(header.removeFromRight(58));

    auto footer = getLocalBounds().removeFromBottom(44).reduced(10, 10);
    outGainLabel.setBounds(footer.removeFromLeft(74));
    footer.removeFromLeft(4);
    outGainSlider.setBounds(footer.removeFromLeft(180));
    footer.removeFromLeft(10);
    monoBtn.setBounds(footer.removeFromLeft(56));
    footer.removeFromLeft(12);
    statusLabel.setBounds(footer.removeFromRight(160));
    footer.removeFromRight(10);
    outMeterBounds = footer.reduced(0, 6);

    // 2 columns x 8 rows patch matrix
    auto body = getLocalBounds().withTrimmedTop(44).withTrimmedBottom(44).reduced(10, 10);
    const int colGap = 14;
    const int colW = (body.getWidth() - colGap) / 2;
    const int rowH = body.getHeight() / 8;

    for (int i = 0; i < kMaxPatchInputs; ++i)
    {
        const int col = i / 8;
        const int r = i % 8;
        auto area = juce::Rectangle<int>(body.getX() + col * (colW + colGap), body.getY() + r * rowH, colW, rowH).reduced(0, 4);
        auto& row = rows[static_cast<size_t>(i)];

        row.ledBounds = area.removeFromLeft(10).withSizeKeepingCentre(8, 8);
        area.removeFromLeft(4);
        row.indexLabel.setBounds(area.removeFromLeft(22));
        area.removeFromLeft(4);
        row.sourceBox.setBounds(area.removeFromLeft(138));
        area.removeFromLeft(6);
        row.muteBtn.setBounds(area.removeFromRight(26));
        area.removeFromRight(6);
        row.meterBounds = area.removeFromRight(42).reduced(0, 7);
        area.removeFromRight(6);
        row.gainSlider.setBounds(area);
    }
}
} // namespace mixercore
