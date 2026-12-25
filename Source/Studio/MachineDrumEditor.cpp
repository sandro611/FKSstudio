#include "MachineDrumEditor.h"
#include "../Shared.h"
#include <array>

namespace studio::machinedrum
{
namespace
{
class ThemeLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                          juce::Slider&) override
    {
        const float radius = static_cast<float>(juce::jmin(width, height)) * 0.5f - 4.0f;
        const float cx = static_cast<float>(x) + static_cast<float>(width) * 0.5f;
        const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

        // Background track
        juce::Path track;
        track.addCentredArc(cx, cy, radius, radius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(lineColour.brighter(0.18f));
        g.strokePath(track, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Active arc
        juce::Path active;
        active.addCentredArc(cx, cy, radius, radius, 0.0f, rotaryStartAngle, angle, true);
        g.setColour(accent);
        g.strokePath(active, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Inner dial
        const float innerR = radius * 0.68f;
        g.setColour(panelRaised);
        g.fillEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f);
        g.setColour(lineColour);
        g.drawEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f, 1.0f);

        // Pointer tick
        juce::Path ptr;
        ptr.addRectangle(-1.25f, -innerR + 2.0f, 2.5f, innerR * 0.52f);
        ptr.applyTransform(juce::AffineTransform::rotation(angle).translated(cx, cy));
        g.setColour(textColour);
        g.fillPath(ptr);
    }
};

class KnobCell final : public juce::Component
{
public:
    explicit KnobCell(const juce::String& titleIn) : title(titleIn)
    {
        label.setText(title, juce::dontSendNotification);
        label.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(label);

        slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 58, 16);
        addAndMakeVisible(slider);
    }

    void refreshTheme()
    {
        label.setColour(juce::Label::textColourId, dimText);
        slider.setColour(juce::Slider::textBoxTextColourId, textColour);
        slider.setColour(juce::Slider::textBoxBackgroundColourId, background);
        slider.setColour(juce::Slider::textBoxOutlineColourId, lineColour);
        repaint();
    }

    void resized() override
    {
        auto b = getLocalBounds();
        label.setBounds(b.removeFromTop(14));
        slider.setBounds(b);
    }

    juce::Slider slider;

private:
    juce::String title;
    juce::Label label;
};

class PadButton final : public juce::Component
{
public:
    int voiceIndex = 0;
    bool selected = false;
    bool muted = false;
    float flash = 0.0f;
    std::function<void(int)> onSelectAndHit;
    std::function<void(int)> onToggleMute;

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(1.5f);
        const auto bg = selected ? panelRaised.brighter(0.08f) : panelRaised;
        g.setColour(bg);
        g.fillRoundedRectangle(bounds, 5.0f);

        if (flash > 0.02f)
        {
            g.setColour(accent.withAlpha(flash * 0.34f));
            g.fillRoundedRectangle(bounds, 5.0f);
        }

        g.setColour(selected ? accent : lineColour);
        g.drawRoundedRectangle(bounds, 5.0f, selected ? 1.8f : 1.0f);

        // LED indicator dot
        const juce::Rectangle<float> led(bounds.getRight() - 14.0f, bounds.getY() + 8.0f, 7.0f, 7.0f);
        g.setColour(muted ? warnColour.withAlpha(0.75f)
                          : (flash > 0.1f ? accent : dimText.withAlpha(0.35f)));
        g.fillEllipse(led);

        // Track index + note
        g.setColour(dimText);
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.drawText("0" + juce::String(voiceIndex + 1) + "  " + MachineDrumProcessor::voiceNoteNames[voiceIndex],
                   bounds.reduced(8.0f, 6.0f), juce::Justification::topLeft, false);

        // Voice name
        g.setColour(muted ? dimText : (selected ? accent : textColour));
        g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        g.drawText(MachineDrumProcessor::voiceNames[voiceIndex],
                   bounds.reduced(8.0f, 4.0f), juce::Justification::centredLeft, false);

        // Machine type badge
        g.setColour(commandColour.withAlpha(muted ? 0.4f : 0.9f));
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.drawText(muted ? "MUTED" : MachineDrumProcessor::machineNames[voiceIndex],
                   bounds.reduced(8.0f, 6.0f), juce::Justification::bottomLeft, false);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isRightButtonDown())
        {
            if (onToggleMute) onToggleMute(voiceIndex);
            return;
        }
        if (onSelectAndHit) onSelectAndHit(voiceIndex);
    }
};

class MachineDrumEditor final : public juce::AudioProcessorEditor,
                                private juce::Timer
{
public:
    explicit MachineDrumEditor(MachineDrumProcessor& p)
        : AudioProcessorEditor(&p), proc(p)
    {
        setLookAndFeel(&lnf);

        presetBox.addItem("TRX Classic", 1);
        presetBox.addItem("Industrial 12-Bit", 2);
        presetBox.addItem("Minimal Click", 3);
        presetBox.addItem("Acid Electro", 4);
        presetBox.addItem("Deep Dub", 5);
        presetBox.setSelectedId(proc.getCurrentProgram() + 1, juce::dontSendNotification);
        presetBox.onChange = [this]
        {
            proc.applyPreset(presetBox.getSelectedId() - 1);
        };
        addAndMakeVisible(presetBox);

        randBtn.setButtonText("RAND KIT");
        randBtn.onClick = [this] { proc.randomizeKit(); };
        addAndMakeVisible(randBtn);

        muteBtn.setButtonText("MUTE");
        muteBtn.setClickingTogglesState(true);
        muteBtn.onClick = [this]
        {
            if (auto* param = proc.apvts.getParameter(MachineDrumProcessor::paramId(selectedVoice, "mute")))
                param->setValueNotifyingHost(muteBtn.getToggleState() ? 1.0f : 0.0f);
        };
        addAndMakeVisible(muteBtn);

        for (int i = 0; i < MachineDrumProcessor::numVoices; ++i)
        {
            auto& pad = pads[static_cast<size_t>(i)];
            pad.voiceIndex = i;
            pad.selected = (i == 0);
            pad.onSelectAndHit = [this](int idx)
            {
                selectVoice(idx);
                proc.triggerVoiceFromUi(idx, 0.92f);
            };
            pad.onToggleMute = [this](int idx)
            {
                if (auto* param = proc.apvts.getParameter(MachineDrumProcessor::paramId(idx, "mute")))
                {
                    const bool next = param->getValue() < 0.5f;
                    param->setValueNotifyingHost(next ? 1.0f : 0.0f);
                }
            };
            lastTrigCount[static_cast<size_t>(i)] = proc.getTriggerCount(i);
            addAndMakeVisible(pad);
        }

        // Voice knobs
        static const char* vTitles[6] = { "PITCH", "DECAY", "TONE", "DRIVE", "LEVEL", "PAN" };
        for (int k = 0; k < 6; ++k)
        {
            vKnobs[static_cast<size_t>(k)] = std::make_unique<KnobCell>(vTitles[k]);
            addAndMakeVisible(*vKnobs[static_cast<size_t>(k)]);
        }

        // Global master knobs
        static const char* mTitles[4] = { "CRUSH", "DRIVE", "TONE", "MASTER" };
        static const char* mIds[4]    = { "m_crush", "m_drive", "m_tone", "m_master" };
        for (int k = 0; k < 4; ++k)
        {
            mKnobs[static_cast<size_t>(k)] = std::make_unique<KnobCell>(mTitles[k]);
            mAtts[static_cast<size_t>(k)] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
                proc.apvts, mIds[k], mKnobs[static_cast<size_t>(k)]->slider);
            addAndMakeVisible(*mKnobs[static_cast<size_t>(k)]);
        }

        bindVoiceKnobs(0);
        applyTheme();
        setSize(680, 360);
        startTimerHz(30);
    }

    ~MachineDrumEditor() override
    {
        stopTimer();
        for (auto& a : vAtts) a.reset();
        for (auto& a : mAtts) a.reset();
        setLookAndFeel(nullptr);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(background);

        // Header bar
        g.setColour(panel);
        g.fillRect(0, 0, getWidth(), 44);
        g.setColour(lineColour);
        g.drawHorizontalLine(44, 0.0f, static_cast<float>(getWidth()));

        g.setColour(accent);
        g.setFont(juce::Font(juce::FontOptions(15.0f, juce::Font::bold)));
        g.drawText("MechDRUM", 16, 6, 160, 20, juce::Justification::centredLeft, false);

        g.setColour(dimText);
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.drawText("6-VOICE DRUM SYNTH  |  MACHINEDRUM-INSPIRED", 16, 24, 300, 14, juce::Justification::centredLeft, false);

        // Voice synth panel
        g.setColour(panel);
        g.fillRoundedRectangle(12.0f, 128.0f, static_cast<float>(getWidth() - 24), 116.0f, 6.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(12.0f, 128.0f, static_cast<float>(getWidth() - 24), 116.0f, 6.0f, 1.0f);

        g.setColour(accent);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        const juce::String vTitle = "VOICE 0" + juce::String(selectedVoice + 1) + " : "
                                  + MachineDrumProcessor::voiceNames[selectedVoice] + "  ("
                                  + MachineDrumProcessor::machineNames[selectedVoice] + "  -  "
                                  + MachineDrumProcessor::voiceNoteNames[selectedVoice] + ")";
        g.drawText(vTitle, 24, 134, 360, 16, juce::Justification::centredLeft, false);

        // Master bus panel
        g.setColour(panel);
        g.fillRoundedRectangle(12.0f, 254.0f, static_cast<float>(getWidth() - 24), 94.0f, 6.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(12.0f, 254.0f, static_cast<float>(getWidth() - 24), 94.0f, 6.0f, 1.0f);

        g.setColour(commandColour);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText("GLOBAL MASTER BUS  (12-BIT CRUSH / DRIVE / TONE)", 24, 260, 380, 16, juce::Justification::centredLeft, false);
    }

    void resized() override
    {
        // Header controls
        presetBox.setBounds(getWidth() - 268, 10, 160, 24);
        randBtn.setBounds(getWidth() - 98, 10, 84, 24);

        // 6 Trigger pads
        const int padY = 54;
        const int padH = 64;
        const int gap = 6;
        const int padW = (getWidth() - 24 - gap * 5) / 6;
        for (int i = 0; i < MachineDrumProcessor::numVoices; ++i)
            pads[static_cast<size_t>(i)].setBounds(12 + i * (padW + gap), padY, padW, padH);

        // Voice mute button
        muteBtn.setBounds(getWidth() - 80, 132, 56, 20);

        // 6 Voice knobs
        const int vKnobW = (getWidth() - 48) / 6;
        for (int k = 0; k < 6; ++k)
            if (vKnobs[static_cast<size_t>(k)])
                vKnobs[static_cast<size_t>(k)]->setBounds(24 + k * vKnobW, 156, vKnobW, 80);

        // 4 Master knobs
        const int mKnobW = (getWidth() - 48) / 4;
        for (int k = 0; k < 4; ++k)
            if (mKnobs[static_cast<size_t>(k)])
                mKnobs[static_cast<size_t>(k)]->setBounds(24 + k * mKnobW, 276, mKnobW, 66);
    }

private:
    void applyTheme()
    {
        presetBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
        presetBox.setColour(juce::ComboBox::textColourId, textColour);
        presetBox.setColour(juce::ComboBox::outlineColourId, lineColour);
        presetBox.setColour(juce::ComboBox::arrowColourId, accent);

        randBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        randBtn.setColour(juce::TextButton::textColourOffId, accent);

        muteBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        muteBtn.setColour(juce::TextButton::buttonOnColourId, warnColour.withAlpha(0.32f));
        muteBtn.setColour(juce::TextButton::textColourOffId, dimText);
        muteBtn.setColour(juce::TextButton::textColourOnId, warnColour);

        for (auto& kc : vKnobs) if (kc) kc->refreshTheme();
        for (auto& kc : mKnobs) if (kc) kc->refreshTheme();
    }

    void selectVoice(int voiceIndex)
    {
        selectedVoice = juce::jlimit(0, MachineDrumProcessor::numVoices - 1, voiceIndex);
        for (int i = 0; i < MachineDrumProcessor::numVoices; ++i)
            pads[static_cast<size_t>(i)].selected = (i == selectedVoice);
        bindVoiceKnobs(selectedVoice);
        repaint();
    }

    void bindVoiceKnobs(int voiceIndex)
    {
        static const char* vIds[6] = { "pitch", "decay", "tone", "drive", "level", "pan" };
        for (int k = 0; k < 6; ++k)
        {
            vAtts[static_cast<size_t>(k)].reset();
            vAtts[static_cast<size_t>(k)] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
                proc.apvts,
                MachineDrumProcessor::paramId(voiceIndex, vIds[k]),
                vKnobs[static_cast<size_t>(k)]->slider);
        }
        if (auto* param = proc.apvts.getRawParameterValue(MachineDrumProcessor::paramId(voiceIndex, "mute")))
            muteBtn.setToggleState(param->load() > 0.5f, juce::dontSendNotification);
    }

    void timerCallback() override
    {
        // Keep theme synced if user switches FKS theme while editor is open
        if (lastBg != background || lastAccent != accent)
        {
            lastBg = background;
            lastAccent = accent;
            applyTheme();
            repaint();
        }

        // Poll trigger counts for LED flashes & mute states
        for (int i = 0; i < MachineDrumProcessor::numVoices; ++i)
        {
            auto& pad = pads[static_cast<size_t>(i)];
            const uint32_t tc = proc.getTriggerCount(i);
            if (tc != lastTrigCount[static_cast<size_t>(i)])
            {
                lastTrigCount[static_cast<size_t>(i)] = tc;
                pad.flash = 1.0f;
            }
            else if (pad.flash > 0.0f)
            {
                pad.flash = juce::jmax(0.0f, pad.flash - 0.12f);
            }

            bool isMuted = false;
            if (auto* mp = proc.apvts.getRawParameterValue(MachineDrumProcessor::paramId(i, "mute")))
                isMuted = mp->load() > 0.5f;
            pad.muted = isMuted;
            pad.repaint();
        }

        if (auto* mp = proc.apvts.getRawParameterValue(MachineDrumProcessor::paramId(selectedVoice, "mute")))
            muteBtn.setToggleState(mp->load() > 0.5f, juce::dontSendNotification);
    }

    MachineDrumProcessor& proc;
    ThemeLookAndFeel lnf;
    int selectedVoice = 0;
    juce::Colour lastBg = background;
    juce::Colour lastAccent = accent;

    juce::ComboBox presetBox;
    juce::TextButton randBtn;
    juce::TextButton muteBtn;

    std::array<PadButton, MachineDrumProcessor::numVoices> pads {};
    std::array<uint32_t, MachineDrumProcessor::numVoices> lastTrigCount {};

    std::array<std::unique_ptr<KnobCell>, 6> vKnobs {};
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 6> vAtts {};

    std::array<std::unique_ptr<KnobCell>, 4> mKnobs {};
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 4> mAtts {};
};
} // namespace

juce::AudioProcessorEditor* createMachineDrumEditor(MachineDrumProcessor& p)
{
    return new MachineDrumEditor(p);
}
} // namespace studio::machinedrum
