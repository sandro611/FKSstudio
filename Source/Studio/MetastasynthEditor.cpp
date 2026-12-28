#include "MetastasynthEditor.h"
#include "../Shared.h"
#include <array>
#include <memory>

namespace studio::metastasynth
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

        juce::Path track;
        track.addCentredArc(cx, cy, radius, radius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(lineColour.brighter(0.18f));
        g.strokePath(track, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path active;
        active.addCentredArc(cx, cy, radius, radius, 0.0f, rotaryStartAngle, angle, true);
        g.setColour(accent);
        g.strokePath(active, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float innerR = radius * 0.68f;
        g.setColour(panelRaised);
        g.fillEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f);
        g.setColour(lineColour);
        g.drawEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f, 1.0f);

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
    explicit KnobCell(const juce::String& titleIn)
    {
        label.setText(titleIn, juce::dontSendNotification);
        label.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(label);

        slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 56, 15);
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
        label.setBounds(b.removeFromTop(13));
        slider.setBounds(b);
    }

    juce::Slider slider;

private:
    juce::Label label;
};

class ComboCell final : public juce::Component
{
public:
    ComboCell(const juce::String& titleIn, const juce::StringArray& items)
    {
        label.setText(titleIn, juce::dontSendNotification);
        label.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        label.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(label);

        for (int i = 0; i < items.size(); ++i)
            combo.addItem(items[i], i + 1);
        addAndMakeVisible(combo);
    }

    void refreshTheme()
    {
        label.setColour(juce::Label::textColourId, dimText);
        combo.setColour(juce::ComboBox::backgroundColourId, background);
        combo.setColour(juce::ComboBox::textColourId, textColour);
        combo.setColour(juce::ComboBox::outlineColourId, lineColour);
        combo.setColour(juce::ComboBox::arrowColourId, accent);
        repaint();
    }

    void resized() override
    {
        auto b = getLocalBounds();
        label.setBounds(b.removeFromTop(13));
        combo.setBounds(b.removeFromTop(22));
    }

    juce::ComboBox combo;

private:
    juce::Label label;
};

class MiniKeyboard final : public juce::Component
{
public:
    static constexpr int baseMidiNote = 48; // C3
    static constexpr int numWhiteKeys = 15; // C3..C5

    std::function<void(int)> onNoteOn;
    std::function<void(int)> onNoteOff;

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        const float wKeyW = bounds.getWidth() / static_cast<float>(numWhiteKeys);

        static const int whiteOffsets[numWhiteKeys] = {
            0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23, 24
        };

        for (int i = 0; i < numWhiteKeys; ++i)
        {
            const int note = baseMidiNote + whiteOffsets[i];
            const bool active = (note == activeNote);
            juce::Rectangle<float> r(bounds.getX() + i * wKeyW, bounds.getY(), wKeyW, bounds.getHeight());
            g.setColour(active ? accent.withAlpha(0.75f) : panelRaised.brighter(0.12f));
            g.fillRoundedRectangle(r.reduced(1.0f, 0.5f), 2.5f);
            g.setColour(lineColour);
            g.drawRoundedRectangle(r.reduced(1.0f, 0.5f), 2.5f, 1.0f);

            if (i == 0 || i == 7 || i == 14)
            {
                g.setColour(active ? background : dimText);
                g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
                g.drawText("C" + juce::String(3 + i / 7), r.reduced(2.0f, 3.0f),
                           juce::Justification::centredBottom, false);
            }
        }

        // Black keys
        static const int blackAfterWhite[] = { 0, 1, 3, 4, 5, 7, 8, 10, 11, 12 };
        static const int blackOffsets[]    = { 1, 3, 6, 8, 10, 13, 15, 18, 20, 22 };
        const float bKeyW = wKeyW * 0.62f;
        const float bKeyH = bounds.getHeight() * 0.58f;

        for (int i = 0; i < 10; ++i)
        {
            const int note = baseMidiNote + blackOffsets[i];
            const bool active = (note == activeNote);
            const float cx = bounds.getX() + static_cast<float>(blackAfterWhite[i] + 1) * wKeyW;
            juce::Rectangle<float> r(cx - bKeyW * 0.5f, bounds.getY(), bKeyW, bKeyH);
            g.setColour(active ? accent : background.darker(0.25f));
            g.fillRoundedRectangle(r, 2.0f);
            g.setColour(lineColour.brighter(0.1f));
            g.drawRoundedRectangle(r, 2.0f, 1.0f);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const int note = hitTestNote(e.position);
        if (note >= 0)
        {
            activeNote = note;
            if (onNoteOn) onNoteOn(note);
            repaint();
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        const int note = hitTestNote(e.position);
        if (note != activeNote)
        {
            if (activeNote >= 0 && onNoteOff) onNoteOff(activeNote);
            activeNote = note;
            if (activeNote >= 0 && onNoteOn) onNoteOn(activeNote);
            repaint();
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (activeNote >= 0)
        {
            if (onNoteOff) onNoteOff(activeNote);
            activeNote = -1;
            repaint();
        }
    }

private:
    int hitTestNote(juce::Point<float> p) const
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        if (!bounds.contains(p))
            return -1;

        const float wKeyW = bounds.getWidth() / static_cast<float>(numWhiteKeys);
        static const int blackAfterWhite[] = { 0, 1, 3, 4, 5, 7, 8, 10, 11, 12 };
        static const int blackOffsets[]    = { 1, 3, 6, 8, 10, 13, 15, 18, 20, 22 };
        const float bKeyW = wKeyW * 0.62f;
        const float bKeyH = bounds.getHeight() * 0.58f;

        if (p.y <= bounds.getY() + bKeyH)
        {
            for (int i = 0; i < 10; ++i)
            {
                const float cx = bounds.getX() + static_cast<float>(blackAfterWhite[i] + 1) * wKeyW;
                juce::Rectangle<float> r(cx - bKeyW * 0.5f, bounds.getY(), bKeyW, bKeyH);
                if (r.contains(p))
                    return baseMidiNote + blackOffsets[i];
            }
        }

        static const int whiteOffsets[numWhiteKeys] = {
            0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23, 24
        };
        const int idx = juce::jlimit(0, numWhiteKeys - 1,
                                     static_cast<int>((p.x - bounds.getX()) / wKeyW));
        return baseMidiNote + whiteOffsets[idx];
    }

    int activeNote = -1;
};

class MetastasynthEditor final : public juce::AudioProcessorEditor,
                                 private juce::Timer
{
public:
    explicit MetastasynthEditor(MetastasynthProcessor& p)
        : AudioProcessorEditor(&p), proc(p)
    {
        setLookAndFeel(&lnf);

        titleLabel.setText("METASTASYNTH", juce::dontSendNotification);
        titleLabel.setFont(juce::Font(juce::FontOptions(17.0f, juce::Font::bold)));
        addAndMakeVisible(titleLabel);

        subtitleLabel.setText("12-VOICE DUAL-OSC SYNTH  //  TPT SVF  //  CHORUS + REVERB", juce::dontSendNotification);
        subtitleLabel.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        addAndMakeVisible(subtitleLabel);

        for (int i = 0; i < MetastasynthProcessor::numPresets; ++i)
            presetBox.addItem(proc.getProgramName(i), i + 1);
        presetBox.setSelectedId(proc.getCurrentProgram() + 1, juce::dontSendNotification);
        presetBox.onChange = [this]()
        {
            const int idx = presetBox.getSelectedId() - 1;
            if (idx >= 0 && idx < MetastasynthProcessor::numPresets)
                proc.applyPreset(idx);
        };
        addAndMakeVisible(presetBox);

        randBtn.setButtonText("RAND");
        randBtn.onClick = [this]() { proc.randomizePatch(); };
        addAndMakeVisible(randBtn);

        // Combos
        oscAWave = std::make_unique<ComboCell>("OSC A WAVE", juce::StringArray { "Sine", "Triangle", "Saw", "Square" });
        oscBWave = std::make_unique<ComboCell>("OSC B WAVE", juce::StringArray { "Sine", "Triangle", "Saw", "Square" });
        filtType = std::make_unique<ComboCell>("TYPE", juce::StringArray { "Lowpass", "Highpass", "Bandpass" });
        lfoWave  = std::make_unique<ComboCell>("WAVE", juce::StringArray { "Sine", "Triangle", "Saw", "Square", "S&H" });
        addAndMakeVisible(*oscAWave);
        addAndMakeVisible(*oscBWave);
        addAndMakeVisible(*filtType);
        addAndMakeVisible(*lfoWave);

        // Knobs
        addKnob(kOscBOct,   "OCT B",     "oscB_oct");
        addKnob(kOscBDet,   "DETUNE",    "oscB_det");
        addKnob(kOscMix,    "MIX",       "osc_mix");
        addKnob(kMaster,    "MASTER",    "master");

        addKnob(kCutoff,    "CUTOFF",    "cutoff");
        addKnob(kRes,       "RES",       "resonance");
        addKnob(kFiltEnv,   "FILT ENV",  "filt_env");
        addKnob(kPitchEnv,  "PITCH ENV", "pitch_env");

        addKnob(kAmpA,      "ATK",       "amp_a");
        addKnob(kAmpD,      "DEC",       "amp_d");
        addKnob(kAmpS,      "SUS",       "amp_s");
        addKnob(kAmpR,      "REL",       "amp_r");

        addKnob(kModA,      "ATK",       "mod_a");
        addKnob(kModD,      "DEC",       "mod_d");
        addKnob(kModS,      "SUS",       "mod_s");
        addKnob(kModR,      "REL",       "mod_r");

        addKnob(kLfoRate,   "RATE",      "lfo_rate");
        addKnob(kLfoPitch,  "TO PITCH",  "lfo_pitch");
        addKnob(kLfoFilt,   "TO FILT",   "lfo_filt");
        addKnob(kLfoAmp,    "TO AMP",    "lfo_amp");

        addKnob(kChorusLvl, "MIX",       "chorus_lvl");
        addKnob(kReverbLvl, "MIX",       "reverb_lvl");

        // FX toggles
        chorusToggle.setButtonText("CHORUS");
        reverbToggle.setButtonText("REVERB");
        addAndMakeVisible(chorusToggle);
        addAndMakeVisible(reverbToggle);

        // APVTS combo & button attachments
        comboAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, "oscA_wave", oscAWave->combo));
        comboAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, "oscB_wave", oscBWave->combo));
        comboAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, "filt_type", filtType->combo));
        comboAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, "lfo_wave",  lfoWave->combo));

        btnAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "chorus_on", chorusToggle));
        btnAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "reverb_on", reverbToggle));

        // Keyboard strip
        keyboard.onNoteOn  = [this](int note) { proc.triggerUiNoteOn(note, 0.85f); };
        keyboard.onNoteOff = [this](int note) { proc.triggerUiNoteOff(note); };
        addAndMakeVisible(keyboard);

        refreshTheme();
        lastThemeHash = computeThemeHash();
        setSize(760, 430);
        startTimerHz(10);
    }

    ~MetastasynthEditor() override
    {
        stopTimer();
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

        // Section panels
        drawSection(g, oscRect,  "OSCILLATORS");
        drawSection(g, filtRect, "FILTER");
        drawSection(g, envRect,  "ENVELOPES");
        drawSection(g, lfoRect,  "LFO");
        drawSection(g, fxRect,   "FX");

        // Sub-labels inside Envelopes
        g.setColour(dimText);
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.drawText("AMP ADSR", envRect.getX() + 12, envRect.getY() + 26, 120, 12, juce::Justification::left);
        g.drawText("MOD ADSR", envRect.getX() + 12, envRect.getY() + 114, 120, 12, juce::Justification::left);
    }

    void resized() override
    {
        auto b = getLocalBounds();
        auto header = b.removeFromTop(44).reduced(12, 8);
        titleLabel.setBounds(header.removeFromLeft(155));
        subtitleLabel.setBounds(header.removeFromLeft(340));
        randBtn.setBounds(header.removeFromRight(62).reduced(2, 1));
        header.removeFromRight(6);
        presetBox.setBounds(header.removeFromRight(150).reduced(0, 1));

        b.reduce(10, 8);
        keyboard.setBounds(b.removeFromBottom(48).reduced(0, 2));
        b.removeFromBottom(8);

        // Two main rows
        auto topRow = b.removeFromTop(static_cast<int>(b.getHeight() * 0.48f));
        b.removeFromTop(8);
        auto botRow = b;

        oscRect  = topRow.removeFromLeft(408);
        topRow.removeFromLeft(8);
        filtRect = topRow;

        envRect = botRow.removeFromLeft(330);
        botRow.removeFromLeft(8);
        lfoRect = botRow.removeFromLeft(258);
        botRow.removeFromLeft(8);
        fxRect  = botRow;

        // OSCILLATORS layout
        {
            auto r = oscRect.reduced(10, 24);
            auto comboRow = r.removeFromTop(38);
            oscAWave->setBounds(comboRow.removeFromLeft(140));
            comboRow.removeFromLeft(10);
            oscBWave->setBounds(comboRow.removeFromLeft(140));

            r.removeFromTop(6);
            const int kw = r.getWidth() / 4;
            kOscBOct->setBounds(r.removeFromLeft(kw));
            kOscBDet->setBounds(r.removeFromLeft(kw));
            kOscMix->setBounds(r.removeFromLeft(kw));
            kMaster->setBounds(r);
        }

        // FILTER layout
        {
            auto r = filtRect.reduced(10, 24);
            auto comboRow = r.removeFromTop(38);
            filtType->setBounds(comboRow.removeFromLeft(150));

            r.removeFromTop(6);
            const int kw = r.getWidth() / 4;
            kCutoff->setBounds(r.removeFromLeft(kw));
            kRes->setBounds(r.removeFromLeft(kw));
            kFiltEnv->setBounds(r.removeFromLeft(kw));
            kPitchEnv->setBounds(r);
        }

        // ENVELOPES layout
        {
            auto r = envRect.reduced(10, 24);
            r.removeFromTop(14);
            auto ampRow = r.removeFromTop(70);
            const int kw = ampRow.getWidth() / 4;
            kAmpA->setBounds(ampRow.removeFromLeft(kw));
            kAmpD->setBounds(ampRow.removeFromLeft(kw));
            kAmpS->setBounds(ampRow.removeFromLeft(kw));
            kAmpR->setBounds(ampRow);

            r.removeFromTop(18);
            auto modRow = r.removeFromTop(70);
            kModA->setBounds(modRow.removeFromLeft(kw));
            kModD->setBounds(modRow.removeFromLeft(kw));
            kModS->setBounds(modRow.removeFromLeft(kw));
            kModR->setBounds(modRow);
        }

        // LFO layout
        {
            auto r = lfoRect.reduced(10, 24);
            auto top = r.removeFromTop(38);
            lfoWave->setBounds(top.removeFromLeft(140));
            r.removeFromTop(8);
            auto kRow = r.removeFromTop(84);
            const int kw = kRow.getWidth() / 4;
            kLfoRate->setBounds(kRow.removeFromLeft(kw));
            kLfoPitch->setBounds(kRow.removeFromLeft(kw));
            kLfoFilt->setBounds(kRow.removeFromLeft(kw));
            kLfoAmp->setBounds(kRow);
        }

        // FX layout
        {
            auto r = fxRect.reduced(10, 24);
            auto cRow = r.removeFromTop(74);
            chorusToggle.setBounds(cRow.removeFromTop(22));
            kChorusLvl->setBounds(cRow.reduced(8, 0));

            r.removeFromTop(8);
            auto revRow = r.removeFromTop(74);
            reverbToggle.setBounds(revRow.removeFromTop(22));
            kReverbLvl->setBounds(revRow.reduced(8, 0));
        }
    }

private:
    void drawSection(juce::Graphics& g, juce::Rectangle<int> rect, const juce::String& title) const
    {
        const auto rf = rect.toFloat();
        g.setColour(panel);
        g.fillRoundedRectangle(rf, 6.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(rf, 6.0f, 1.0f);

        g.setColour(accent);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText(title, rect.getX() + 10, rect.getY() + 6, rect.getWidth() - 20, 14,
                   juce::Justification::left, false);
        g.setColour(lineColour.withAlpha(0.6f));
        g.drawHorizontalLine(rect.getY() + 21, rf.getX() + 8.0f, rf.getRight() - 8.0f);
    }

    void addKnob(std::unique_ptr<KnobCell>& slot, const juce::String& title, const juce::String& paramId)
    {
        slot = std::make_unique<KnobCell>(title);
        addAndMakeVisible(*slot);
        knobs.push_back(slot.get());
        sliderAttachments.push_back(
            std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, paramId, slot->slider));
    }

    uint32_t computeThemeHash() const noexcept
    {
        uint32_t h = 2166136261u;
        auto mix = [&](uint32_t v) { h ^= v; h *= 16777619u; };
        mix(background.getARGB());
        mix(panel.getARGB());
        mix(panelRaised.getARGB());
        mix(accent.getARGB());
        mix(textColour.getARGB());
        mix(dimText.getARGB());
        mix(lineColour.getARGB());
        return h;
    }

    void refreshTheme()
    {
        titleLabel.setColour(juce::Label::textColourId, accent);
        subtitleLabel.setColour(juce::Label::textColourId, dimText);

        presetBox.setColour(juce::ComboBox::backgroundColourId, background);
        presetBox.setColour(juce::ComboBox::textColourId, textColour);
        presetBox.setColour(juce::ComboBox::outlineColourId, lineColour);
        presetBox.setColour(juce::ComboBox::arrowColourId, accent);

        randBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        randBtn.setColour(juce::TextButton::textColourOffId, textColour);

        chorusToggle.setColour(juce::ToggleButton::textColourId, textColour);
        chorusToggle.setColour(juce::ToggleButton::tickColourId, accent);
        reverbToggle.setColour(juce::ToggleButton::textColourId, textColour);
        reverbToggle.setColour(juce::ToggleButton::tickColourId, accent);

        if (oscAWave) oscAWave->refreshTheme();
        if (oscBWave) oscBWave->refreshTheme();
        if (filtType) filtType->refreshTheme();
        if (lfoWave)  lfoWave->refreshTheme();

        for (auto* k : knobs)
            if (k) k->refreshTheme();

        keyboard.repaint();
        repaint();
    }

    void timerCallback() override
    {
        const uint32_t h = computeThemeHash();
        if (h != lastThemeHash)
        {
            lastThemeHash = h;
            refreshTheme();
        }

        const int cur = proc.getCurrentProgram() + 1;
        if (presetBox.getSelectedId() != cur)
            presetBox.setSelectedId(cur, juce::dontSendNotification);
    }

    MetastasynthProcessor& proc;
    ThemeLookAndFeel lnf;
    uint32_t lastThemeHash = 0;

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::ComboBox presetBox;
    juce::TextButton randBtn;
    juce::ToggleButton chorusToggle;
    juce::ToggleButton reverbToggle;
    MiniKeyboard keyboard;

    std::unique_ptr<ComboCell> oscAWave, oscBWave, filtType, lfoWave;
    std::unique_ptr<KnobCell> kOscBOct, kOscBDet, kOscMix, kMaster;
    std::unique_ptr<KnobCell> kCutoff, kRes, kFiltEnv, kPitchEnv;
    std::unique_ptr<KnobCell> kAmpA, kAmpD, kAmpS, kAmpR;
    std::unique_ptr<KnobCell> kModA, kModD, kModS, kModR;
    std::unique_ptr<KnobCell> kLfoRate, kLfoPitch, kLfoFilt, kLfoAmp;
    std::unique_ptr<KnobCell> kChorusLvl, kReverbLvl;

    std::vector<KnobCell*> knobs;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAttachments;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> btnAttachments;

    juce::Rectangle<int> oscRect, filtRect, envRect, lfoRect, fxRect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MetastasynthEditor)
};
} // namespace

juce::AudioProcessorEditor* createMetastasynthEditor(MetastasynthProcessor& p)
{
    return new MetastasynthEditor(p);
}
} // namespace studio::metastasynth
