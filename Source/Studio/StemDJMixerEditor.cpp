#include "StemDJMixerEditor.h"
#include "../Shared.h"

namespace stems
{
StemDJMixerAudioProcessorEditor::StemDJMixerAudioProcessorEditor(StemDJMixerAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&localLookAndFeel);

    titleLabel.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
    addAndMakeVisible(titleLabel);

    instBtn.setTooltip("Instrumental mode: mute vocals, keep everything else");
    instBtn.onClick = [this] { processor.applyMacroInstrumental(); syncFromProcessor(); };
    addAndMakeVisible(instBtn);

    acapBtn.setTooltip("Acapella mode: solo vocals");
    acapBtn.onClick = [this] { processor.applyMacroAcapella(); syncFromProcessor(); };
    addAndMakeVisible(acapBtn);

    beatBtn.setTooltip("Beat only: keep Drums and Bass");
    beatBtn.onClick = [this] { processor.applyMacroBeatOnly(); syncFromProcessor(); };
    addAndMakeVisible(beatBtn);

    resetBtn.setTooltip("Reset all 5 stem faders, mutes, and solos");
    resetBtn.onClick = [this] { processor.resetAllStems(); syncFromProcessor(); };
    addAndMakeVisible(resetBtn);

    for (int i = 0; i < kNumStems; ++i)
    {
        auto& st = strips[static_cast<size_t>(i)];
        st.nameLabel.setText(getStemName(i), juce::dontSendNotification);
        st.nameLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        st.nameLabel.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(st.nameLabel);

        st.fader.setSliderStyle(juce::Slider::LinearVertical);
        st.fader.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 52, 18);
        st.fader.setRange(0.0, 150.0, 1.0);
        st.fader.setTextValueSuffix("%");
        st.fader.setValue(static_cast<double>(processor.getStemGain(i) * 100.0f), juce::dontSendNotification);
        st.fader.setTooltip(juce::String(getStemName(i)) + " stem level (0% to 150%)");
        st.fader.onValueChange = [this, i]
        {
            if (!updatingUi)
                processor.setStemGain(i, static_cast<float>(strips[static_cast<size_t>(i)].fader.getValue() * 0.01));
        };
        addAndMakeVisible(st.fader);

        st.killBtn.setClickingTogglesState(true);
        st.killBtn.setToggleState(processor.isStemKilled(i), juce::dontSendNotification);
        st.killBtn.setTooltip(juce::String("Kill / mute ") + getStemName(i) + " stem");
        st.killBtn.onClick = [this, i]
        {
            if (!updatingUi)
                processor.setStemKilled(i, strips[static_cast<size_t>(i)].killBtn.getToggleState());
        };
        addAndMakeVisible(st.killBtn);

        st.soloBtn.setClickingTogglesState(true);
        st.soloBtn.setToggleState(processor.isStemSoloed(i), juce::dontSendNotification);
        st.soloBtn.setTooltip(juce::String("Solo ") + getStemName(i) + " stem");
        st.soloBtn.onClick = [this, i]
        {
            if (!updatingUi)
                processor.setStemSoloed(i, strips[static_cast<size_t>(i)].soloBtn.getToggleState());
        };
        addAndMakeVisible(st.soloBtn);
    }

    focusLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    focusLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(focusLabel);

    focusSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    focusSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 18);
    focusSlider.setRange(0.0, 100.0, 1.0);
    focusSlider.setTextValueSuffix("%");
    focusSlider.setValue(static_cast<double>(processor.getFocus() * 100.0f), juce::dontSendNotification);
    focusSlider.setTooltip("Real-time separation focus / sharpness");
    focusSlider.onValueChange = [this]
    {
        if (!updatingUi)
            processor.setFocus(static_cast<float>(focusSlider.getValue() * 0.01));
    };
    addAndMakeVisible(focusSlider);

    outLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    outLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(outLabel);

    outSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    outSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 18);
    outSlider.setRange(0.0, 200.0, 1.0);
    outSlider.setTextValueSuffix("%");
    outSlider.setValue(static_cast<double>(processor.getOutputGain() * 100.0f), juce::dontSendNotification);
    outSlider.setTooltip("Master output level");
    outSlider.onValueChange = [this]
    {
        if (!updatingUi)
            processor.setOutputGain(static_cast<float>(outSlider.getValue() * 0.01));
    };
    addAndMakeVisible(outSlider);

    applyFksTheme();
    setSize(560, 380);
    startTimerHz(20);
}

StemDJMixerAudioProcessorEditor::~StemDJMixerAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void StemDJMixerAudioProcessorEditor::syncFromProcessor()
{
    const bool prev = updatingUi;
    updatingUi = true;
    for (int i = 0; i < kNumStems; ++i)
    {
        auto& st = strips[static_cast<size_t>(i)];
        st.fader.setValue(static_cast<double>(processor.getStemGain(i) * 100.0f), juce::dontSendNotification);
        st.killBtn.setToggleState(processor.isStemKilled(i), juce::dontSendNotification);
        st.soloBtn.setToggleState(processor.isStemSoloed(i), juce::dontSendNotification);
    }
    outSlider.setValue(static_cast<double>(processor.getOutputGain() * 100.0f), juce::dontSendNotification);
    updatingUi = prev;
}

void StemDJMixerAudioProcessorEditor::applyFksTheme()
{
    lastBg = background;
    lastAccent = accent;
    const auto onAccentText = accent.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;
    const auto killRed = juce::Colour(0xffe04f4f);

    localLookAndFeel.setColour(juce::TextButton::buttonColourId, panelRaised);
    localLookAndFeel.setColour(juce::TextButton::buttonOnColourId, accent);
    localLookAndFeel.setColour(juce::TextButton::textColourOffId, textColour);
    localLookAndFeel.setColour(juce::TextButton::textColourOnId, onAccentText);

    localLookAndFeel.setColour(juce::Slider::trackColourId, accent);
    localLookAndFeel.setColour(juce::Slider::backgroundColourId, lineColour);
    localLookAndFeel.setColour(juce::Slider::thumbColourId, accent);
    localLookAndFeel.setColour(juce::Slider::textBoxTextColourId, textColour);
    localLookAndFeel.setColour(juce::Slider::textBoxBackgroundColourId, background.darker(0.10f));
    localLookAndFeel.setColour(juce::Slider::textBoxOutlineColourId, lineColour);

    titleLabel.setColour(juce::Label::textColourId, textColour);
    focusLabel.setColour(juce::Label::textColourId, dimText);
    outLabel.setColour(juce::Label::textColourId, dimText);

    for (auto& st : strips)
    {
        st.nameLabel.setColour(juce::Label::textColourId, textColour);
        st.killBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        st.killBtn.setColour(juce::TextButton::buttonOnColourId, killRed);
        st.killBtn.setColour(juce::TextButton::textColourOffId, textColour);
        st.killBtn.setColour(juce::TextButton::textColourOnId, juce::Colours::white);

        st.soloBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        st.soloBtn.setColour(juce::TextButton::buttonOnColourId, accent);
        st.soloBtn.setColour(juce::TextButton::textColourOffId, textColour);
        st.soloBtn.setColour(juce::TextButton::textColourOnId, onAccentText);
    }
    repaint();
}

void StemDJMixerAudioProcessorEditor::timerCallback()
{
    if (lastBg != background || lastAccent != accent)
        applyFksTheme();

    for (int i = 0; i < kNumStems; ++i)
    {
        auto& st = strips[static_cast<size_t>(i)];
        st.meterLevel = juce::jmax(processor.consumeStemPeak(i), st.meterLevel * 0.78f);
    }
    outMeterLevel = juce::jmax(processor.consumeOutputPeak(), outMeterLevel * 0.78f);
    repaint();
}

void StemDJMixerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);

    // Header
    g.setColour(panel);
    g.fillRect(0, 0, getWidth(), 44);
    g.setColour(accent);
    g.fillRoundedRectangle(8.0f, 10.0f, 4.0f, 24.0f, 2.0f);
    g.setColour(lineColour);
    g.drawHorizontalLine(43, 0.0f, static_cast<float>(getWidth()));

    // Stem strips
    for (int i = 0; i < kNumStems; ++i)
    {
        const auto& st = strips[static_cast<size_t>(i)];
        const auto cb = st.cardBounds.toFloat();
        g.setColour(panel);
        g.fillRoundedRectangle(cb, 8.0f);
        g.setColour(st.killBtn.getToggleState() ? juce::Colour(0xffe04f4f).withAlpha(0.6f)
                    : (st.soloBtn.getToggleState() ? accent : lineColour));
        g.drawRoundedRectangle(cb, 8.0f, 1.0f);

        // Vertical live meter bar
        const auto mb = st.meterBounds.toFloat();
        g.setColour(panelRaised);
        g.fillRoundedRectangle(mb, 2.0f);
        if (st.meterLevel > 0.001f)
        {
            const float norm = juce::jlimit(0.0f, 1.0f, st.meterLevel);
            const float fh = mb.getHeight() * norm;
            g.setColour(norm > 0.92f ? juce::Colour(0xffe04f4f) : accent);
            g.fillRoundedRectangle(mb.getX(), mb.getBottom() - fh, mb.getWidth(), fh, 2.0f);
        }
        g.setColour(lineColour);
        g.drawRoundedRectangle(mb, 2.0f, 1.0f);
    }

    // Footer
    g.setColour(panel);
    g.fillRect(0, getHeight() - 44, getWidth(), 44);
    g.setColour(lineColour);
    g.drawHorizontalLine(getHeight() - 44, 0.0f, static_cast<float>(getWidth()));

    const auto om = outMeterBounds.toFloat();
    g.setColour(panelRaised);
    g.fillRoundedRectangle(om, 3.0f);
    if (outMeterLevel > 0.001f)
    {
        const float norm = juce::jlimit(0.0f, 1.0f, outMeterLevel);
        g.setColour(norm > 0.92f ? juce::Colour(0xffe04f4f) : accent);
        g.fillRoundedRectangle(om.withWidth(om.getWidth() * norm), 3.0f);
    }
    g.setColour(lineColour);
    g.drawRoundedRectangle(om, 3.0f, 1.0f);
    g.drawRect(getLocalBounds(), 1);
}

void StemDJMixerAudioProcessorEditor::resized()
{
    auto header = getLocalBounds().removeFromTop(44).reduced(10, 8);
    header.removeFromLeft(8);
    titleLabel.setBounds(header.removeFromLeft(136));

    resetBtn.setBounds(header.removeFromRight(58));
    header.removeFromRight(6);
    beatBtn.setBounds(header.removeFromRight(54));
    header.removeFromRight(4);
    acapBtn.setBounds(header.removeFromRight(54));
    header.removeFromRight(4);
    instBtn.setBounds(header.removeFromRight(54));

    auto footer = getLocalBounds().removeFromBottom(44).reduced(10, 11);
    focusLabel.setBounds(footer.removeFromLeft(78));
    footer.removeFromLeft(4);
    focusSlider.setBounds(footer.removeFromLeft(152));
    footer.removeFromLeft(12);
    outLabel.setBounds(footer.removeFromLeft(30));
    footer.removeFromLeft(4);
    outSlider.setBounds(footer.removeFromLeft(152));
    footer.removeFromLeft(10);
    outMeterBounds = footer.reduced(0, 5);

    auto body = getLocalBounds().withTrimmedTop(44).withTrimmedBottom(44).reduced(10, 10);
    const int gap = 8;
    const int stripW = (body.getWidth() - gap * (kNumStems - 1)) / kNumStems;

    for (int i = 0; i < kNumStems; ++i)
    {
        auto& st = strips[static_cast<size_t>(i)];
        st.cardBounds = juce::Rectangle<int>(body.getX() + i * (stripW + gap), body.getY(), stripW, body.getHeight());
        auto inner = st.cardBounds.reduced(8, 8);
        st.nameLabel.setBounds(inner.removeFromTop(20));
        inner.removeFromTop(6);
        auto btnRow = inner.removeFromBottom(24);
        st.soloBtn.setBounds(btnRow.removeFromRight(30));
        btnRow.removeFromRight(4);
        st.killBtn.setBounds(btnRow);
        inner.removeFromBottom(8);
        st.meterBounds = inner.removeFromRight(10).reduced(0, 12);
        inner.removeFromRight(4);
        st.fader.setBounds(inner);
    }
}
} // namespace stems
