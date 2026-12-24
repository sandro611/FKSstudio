#include "FluxRackEditor.h"

namespace studio::fluxrack
{
namespace
{
const juce::StringArray fxNames { "GRAIN PITCH", "PHASER", "RUNCITER", "DELAY", "REVERB", "FLANGER", "MODULATION", "ECHO" };
const juce::StringArray enableIds { "grainOn", "phaserOn", "runciterOn", "delayOn", "reverbOn", "flangerOn", "modOn", "echoOn" };
const juce::StringArray localIds[8] = {
    { "wet0", "grainPitch", "grainSize" }, { "wet1", "phaserRate", "phaserDepth" },
    { "wet2", "drive", "ringAmount" }, { "wet3", "delayTime", "delayFeedback" },
    { "wet4", "reverbDecay", "reverbDamp" }, { "wet5", "flangerRate", "flangerDepth" },
    { "wet6", "modRate", "modDepth" }, { "wet7", "echoTime", "echoFeedback" }
};
const juce::StringArray localNames[8] = {
    { "MIX", "PITCH", "SIZE" }, { "MIX", "RATE", "DEPTH" },
    { "MIX", "DRIVE", "RING" }, { "MIX", "TIME", "FEEDBACK" },
    { "MIX", "DECAY", "DAMP" }, { "MIX", "RATE", "DEPTH" },
    { "MIX", "RATE", "DEPTH" }, { "MIX", "TIME", "FEEDBACK" }
};
const juce::StringArray globalIds { "pitch", "grain", "rate", "depth", "time", "feedback", "tone" };
const juce::StringArray globalNames { "PITCH OFFSET", "GRAIN SCALE", "MOD RATE", "MOD DEPTH", "TIME SCALE", "FB SCALE", "TONE" };
} // namespace

FluxRackAudioProcessorEditor::FluxRackAudioProcessorEditor(FluxRackAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&localLookAndFeel);
    setSize(900, 710);

    title.setText("FLUXRACK", juce::dontSendNotification);
    title.setFont(juce::Font(juce::FontOptions(28.0f, juce::Font::bold)));
    addAndMakeVisible(title);

    subtitle.setText("CREATIVE MULTI-EFFECTS  /  CORE EFFECT", juce::dontSendNotification);
    subtitle.setFont(juce::Font(juce::FontOptions(12.0f)));
    addAndMakeVisible(subtitle);

    for (int i = 0; i < 8; ++i)
    {
        effectNames[static_cast<size_t>(i)].setText(fxNames[i], juce::dontSendNotification);
        effectNames[static_cast<size_t>(i)].setJustificationType(juce::Justification::centred);
        addAndMakeVisible(effectNames[static_cast<size_t>(i)]);

        on[static_cast<size_t>(i)].setButtonText("ON");
        addAndMakeVisible(on[static_cast<size_t>(i)]);
        onAttachments[static_cast<size_t>(i)] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            processor.parameters, enableIds[i], on[static_cast<size_t>(i)]);

        for (int j = 0; j < 3; ++j)
        {
            auto& label = effectLabels[static_cast<size_t>(i)][static_cast<size_t>(j)];
            label.setText(localNames[i][j], juce::dontSendNotification);
            label.setFont(juce::Font(juce::FontOptions(9.0f)));
            label.setJustificationType(juce::Justification::centred);
            addAndMakeVisible(label);

            auto& sl = effectSliders[static_cast<size_t>(i)][static_cast<size_t>(j)];
            sl.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            sl.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 58, 17);
            addAndMakeVisible(sl);
            effectAttachments[static_cast<size_t>(i)][static_cast<size_t>(j)] =
                std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
                    processor.parameters, localIds[i][j], sl);
        }
    }

    const juce::StringArray syncIds { "delaySync", "echoSync" };
    const juce::StringArray divisionIds { "delayDivision", "echoDivision" };
    for (int i = 0; i < 2; ++i)
    {
        auto& button = syncButtons[static_cast<size_t>(i)];
        button.setButtonText("SYNC");
        addAndMakeVisible(button);

        syncDivisions[static_cast<size_t>(i)].addItem("1/4", 1);
        syncDivisions[static_cast<size_t>(i)].addItem("1/8", 2);
        syncDivisions[static_cast<size_t>(i)].addItem("1/16", 3);
        syncDivisions[static_cast<size_t>(i)].addItem("2/4", 4);
        addAndMakeVisible(syncDivisions[static_cast<size_t>(i)]);

        syncButtonAttachments[static_cast<size_t>(i)] =
            std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
                processor.parameters, syncIds[i], button);
        syncDivisionAttachments[static_cast<size_t>(i)] =
            std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
                processor.parameters, divisionIds[i], syncDivisions[static_cast<size_t>(i)]);
    }

    for (int i = 0; i < 7; ++i)
    {
        auto& label = globalLabels[static_cast<size_t>(i)];
        label.setText(globalNames[i], juce::dontSendNotification);
        label.setFont(juce::Font(juce::FontOptions(9.0f)));
        label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(label);

        auto& sl = globals[static_cast<size_t>(i)];
        sl.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        sl.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 65, 18);
        addAndMakeVisible(sl);
        globalAttachments[static_cast<size_t>(i)] =
            std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
                processor.parameters, globalIds[i], sl);
    }

    master.setSliderStyle(juce::Slider::LinearHorizontal);
    master.setTextBoxStyle(juce::Slider::TextBoxRight, false, 55, 20);
    addAndMakeVisible(master);
    masterAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.parameters, "masterMix", master);

    randomizeButton.setButtonText("RANDOMIZE ALL");
    randomizeButton.onClick = [this]
    {
        const juce::StringArray ids {
            "masterMix",
            "grainOn", "wet0", "grainPitch", "grainSize",
            "phaserOn", "wet1", "phaserRate", "phaserDepth",
            "runciterOn", "wet2", "drive", "ringAmount",
            "delayOn", "wet3", "delayTime", "delayFeedback", "delaySync", "delayDivision",
            "reverbOn", "wet4", "reverbDecay", "reverbDamp",
            "flangerOn", "wet5", "flangerRate", "flangerDepth",
            "modOn", "wet6", "modRate", "modDepth",
            "echoOn", "wet7", "echoTime", "echoFeedback", "echoSync", "echoDivision",
            "pitch", "grain", "rate", "depth", "time", "feedback", "tone"
        };
        auto& rng = juce::Random::getSystemRandom();
        for (const auto& id : ids)
        {
            if (auto* parameter = processor.parameters.getParameter(id))
            {
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost(rng.nextFloat());
                parameter->endChangeGesture();
            }
        }
    };
    addAndMakeVisible(randomizeButton);

    applyFksTheme();
    startTimerHz(15);
}

FluxRackAudioProcessorEditor::~FluxRackAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void FluxRackAudioProcessorEditor::timerCallback()
{
    if (lastBg != background || lastAccent != accent)
        applyFksTheme();
}

void FluxRackAudioProcessorEditor::applyFksTheme()
{
    lastBg = background;
    lastAccent = accent;

    const auto onAccentText = accent.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;
    const auto secondaryAccent = accent.interpolatedWith(textColour, 0.28f);

    localLookAndFeel.setColour(juce::Slider::rotarySliderFillColourId, accent);
    localLookAndFeel.setColour(juce::Slider::rotarySliderOutlineColourId, lineColour);
    localLookAndFeel.setColour(juce::Slider::trackColourId, accent);
    localLookAndFeel.setColour(juce::Slider::backgroundColourId, lineColour);
    localLookAndFeel.setColour(juce::Slider::thumbColourId, accent);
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

    localLookAndFeel.setColour(juce::ToggleButton::textColourId, textColour);
    localLookAndFeel.setColour(juce::ToggleButton::tickColourId, accent);
    localLookAndFeel.setColour(juce::ToggleButton::tickDisabledColourId, dimText);

    title.setColour(juce::Label::textColourId, textColour);
    subtitle.setColour(juce::Label::textColourId, dimText);

    for (int i = 0; i < 8; ++i)
    {
        effectNames[static_cast<size_t>(i)].setColour(juce::Label::textColourId, textColour);
        on[static_cast<size_t>(i)].setColour(juce::ToggleButton::textColourId, textColour);
        on[static_cast<size_t>(i)].setColour(juce::ToggleButton::tickColourId, accent);
        for (int j = 0; j < 3; ++j)
        {
            effectLabels[static_cast<size_t>(i)][static_cast<size_t>(j)].setColour(juce::Label::textColourId, dimText);
            effectSliders[static_cast<size_t>(i)][static_cast<size_t>(j)].setColour(
                juce::Slider::rotarySliderFillColourId, j == 0 ? accent : secondaryAccent);
        }
    }

    for (int i = 0; i < 2; ++i)
    {
        syncButtons[static_cast<size_t>(i)].setColour(juce::ToggleButton::textColourId, textColour);
        syncButtons[static_cast<size_t>(i)].setColour(juce::ToggleButton::tickColourId, accent);
        syncDivisions[static_cast<size_t>(i)].setColour(juce::ComboBox::backgroundColourId, panelRaised);
        syncDivisions[static_cast<size_t>(i)].setColour(juce::ComboBox::textColourId, textColour);
        syncDivisions[static_cast<size_t>(i)].setColour(juce::ComboBox::outlineColourId, lineColour);
    }

    for (int i = 0; i < 7; ++i)
    {
        globalLabels[static_cast<size_t>(i)].setColour(juce::Label::textColourId, dimText);
        globals[static_cast<size_t>(i)].setColour(juce::Slider::rotarySliderFillColourId, secondaryAccent);
    }

    master.setColour(juce::Slider::thumbColourId, accent);
    master.setColour(juce::Slider::trackColourId, accent);

    randomizeButton.setColour(juce::TextButton::buttonColourId, accent);
    randomizeButton.setColour(juce::TextButton::textColourOffId, onAccentText);

    repaint();
}

void FluxRackAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);
    g.setColour(panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(14.0f), 14.0f);
    g.setColour(accent);
    g.fillRoundedRectangle(28.0f, 27.0f, 5.0f, 46.0f, 2.5f);

    g.setColour(lineColour);
    for (int i = 0; i < 8; ++i)
    {
        const int x = 26 + (i % 4) * 216;
        const int y = 102 + (i / 4) * 194;
        g.drawRoundedRectangle(static_cast<float>(x), static_cast<float>(y), 204.0f, 184.0f, 9.0f, 1.0f);
    }
    g.drawRoundedRectangle(26.0f, 494.0f, 848.0f, 171.0f, 9.0f, 1.0f);

    g.setColour(dimText);
    g.setFont(12.0f);
    g.drawText("GLOBAL CONTROLS", 36, 499, 200, 18, juce::Justification::centredLeft);
    g.drawText("OUTPUT", 36, 677, 62, 20, juce::Justification::centredLeft);
}

void FluxRackAudioProcessorEditor::resized()
{
    title.setBounds(44, 24, 250, 38);
    subtitle.setBounds(46, 60, 300, 22);
    randomizeButton.setBounds(680, 29, 188, 34);

    for (int i = 0; i < 8; ++i)
    {
        const int x = 26 + (i % 4) * 216;
        const int y = 102 + (i / 4) * 194;
        effectNames[static_cast<size_t>(i)].setBounds(x + 8, y + 7, 188, 18);
        on[static_cast<size_t>(i)].setBounds(x + 72, y + 27, 60, 21);
        for (int j = 0; j < 3; ++j)
        {
            const int cx = x + 7 + j * 64;
            effectLabels[static_cast<size_t>(i)][static_cast<size_t>(j)].setBounds(cx, y + 52, 60, 15);
            effectSliders[static_cast<size_t>(i)][static_cast<size_t>(j)].setBounds(cx + 2, y + 66, 56, 91);
        }
    }

    for (int i = 0; i < 2; ++i)
    {
        const int fx = i == 0 ? 3 : 7;
        const int x = 26 + (fx % 4) * 216;
        const int y = 102 + (fx / 4) * 194;
        syncButtons[static_cast<size_t>(i)].setBounds(x + 16, y + 159, 64, 20);
        syncDivisions[static_cast<size_t>(i)].setBounds(x + 88, y + 159, 100, 20);
    }

    for (int i = 0; i < 7; ++i)
    {
        const int x = 34 + i * 118;
        globalLabels[static_cast<size_t>(i)].setBounds(x, 521, 104, 16);
        globals[static_cast<size_t>(i)].setBounds(x + 9, 537, 86, 99);
    }

    master.setBounds(99, 674, 230, 28);
}
} // namespace studio::fluxrack
