#include <JuceHeader.h>
#include <juce_opengl/juce_opengl.h>
#include <atomic>
#include <thread>
#include "StudioEngine.h"
#include "ArrangerView.h"
#include "SequencesView.h"
#include "MixerView.h"
#include "PianoRollView.h"
#include "AudioClipPanel.h"
#include "BakeView.h"
#include "PlasticGenView.h"
#include "DustyDeckView.h"
#include "AutomationPanel.h"
#include "SampleBrowserPanel.h"
#include "../Editor.h"
#include "../Shared.h"

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
#elif JUCE_MAC
 #include <mach/mach.h>
#elif JUCE_LINUX
 #include <cstdio>
#endif

namespace
{
class StringListModel final : public juce::ListBoxModel
{
public:
    explicit StringListModel(std::function<const juce::StringArray&()> getter) : getItems(std::move(getter)) {}
    int getNumRows() override { return getItems().size(); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (selected)
        {
            g.setColour(accent.withAlpha(0.25f));
            g.fillRect(0, 0, width, height);
        }
        const auto& items = getItems();
        if (row >= 0 && row < items.size())
        {
            g.setColour(selected ? accent : textColour);
            g.setFont(juce::Font(juce::FontOptions(12.0f)));
            g.drawText(items[row], 8, 0, width - 16, height, juce::Justification::centredLeft, true);
        }
    }

private:
    std::function<const juce::StringArray&()> getItems;
};

class LatencyMeterPanel final : public juce::Component, private juce::Timer
{
public:
    explicit LatencyMeterPanel(studio::StudioEngine& e) : engine(e)
    {
        resetPeakBtn.setButtonText("RESET PEAK");
        resetPeakBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        resetPeakBtn.setColour(juce::TextButton::textColourOffId, dimText);
        resetPeakBtn.onClick = [this] { engine.resetPeakCallbackMs(); repaint(); };
        addAndMakeVisible(resetPeakBtn);
        startTimerHz(4);
    }
    ~LatencyMeterPanel() override { stopTimer(); }

    void timerCallback() override { repaint(); }

    void resized() override
    {
        auto b = getLocalBounds().reduced(8, 6);
        resetPeakBtn.setBounds(b.removeFromRight(82).removeFromTop(20));
    }

    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour(panelRaised);
        g.fillRoundedRectangle(r, 4.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(r.reduced(0.5f), 4.0f, 1.0f);

        const auto rep = engine.getLatencyReport();
        const double totalMs = rep.totalRoundTripMs;
        const juce::Colour meterCol = (totalMs <= 12.0) ? juce::Colour(0xff4cd964)
                                    : (totalMs <= 25.0) ? juce::Colour(0xfff5a623)
                                                        : warnColour;

        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.setColour(dimText);
        g.drawText("ROUND-TRIP LATENCY", 10, 6, 150, 14, juce::Justification::centredLeft);

        g.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
        g.setColour(rep.sampleRate > 0.0 ? meterCol : dimText);
        const juce::String headline = rep.sampleRate > 0.0
            ? (juce::String(totalMs, 1) + " ms  (" + juce::String(rep.totalRoundTripSamples) + " smp)")
            : "No audio device active";
        g.drawText(headline, 152, 4, getWidth() - 246, 18, juce::Justification::centredLeft);

        // Bar scaled 0..40 ms
        const auto barArea = juce::Rectangle<float>(10.0f, 26.0f, static_cast<float>(getWidth() - 20), 6.0f);
        g.setColour(background);
        g.fillRoundedRectangle(barArea, 3.0f);
        if (rep.sampleRate > 0.0)
        {
            const float frac = static_cast<float>(juce::jlimit(0.0, 1.0, totalMs / 40.0));
            if (frac > 0.0f)
            {
                g.setColour(meterCol);
                g.fillRoundedRectangle(barArea.withWidth(juce::jmax(4.0f, barArea.getWidth() * frac)), 3.0f);
            }
        }

        // Breakdown line
        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        g.setColour(dimText);
        const juce::String detail = rep.sampleRate > 0.0
            ? ("BUF " + juce::String(rep.bufferSizeSamples) + " smp (" + juce::String(rep.bufferMs, 1) + " ms)"
               + "  |  IN " + juce::String(rep.inputMs, 1) + " ms"
               + "  |  OUT " + juce::String(rep.outputMs, 1) + " ms"
               + "  |  FX PDC " + juce::String(rep.pluginMs, 1) + " ms"
               + "  |  DSP " + juce::String(rep.lastCallbackMs, 2) + " ms (pk " + juce::String(rep.peakCallbackMs, 2) + " ms)")
            : "Select an audio device above to measure driver and plugin latency.";
        g.drawText(detail, 10, 35, getWidth() - 20, 15, juce::Justification::centredLeft);
    }

private:
    studio::StudioEngine& engine;
    juce::TextButton resetPeakBtn;
};

class AudioPrefsTab final : public juce::Component
{
public:
    AudioPrefsTab(studio::StudioEngine& engineToUse, bool gpuEnabled, std::function<void(bool)> onGpuToggled)
        : engine(engineToUse),
          selector(engineToUse.deviceManager, 0, 32, 2, 32, false, false, true, false),
          latencyPanel(engineToUse)
    {
        addAndMakeVisible(selector);
        addAndMakeVisible(latencyPanel);

        setDefaultBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        setDefaultBtn.setColour(juce::TextButton::textColourOffId, accent);
        setDefaultBtn.setTooltip("Save as default");
        setDefaultBtn.onClick = [this]
        {
            if (engine.saveAudioSettingsAsDefault())
            {
                defaultStatusLabel.setColour(juce::Label::textColourId, accent);
                defaultStatusLabel.setText("Default audio settings saved.", juce::dontSendNotification);
            }
            else
            {
                defaultStatusLabel.setColour(juce::Label::textColourId, warnColour);
                defaultStatusLabel.setText("Could not save audio settings.", juce::dontSendNotification);
            }
        };
        addAndMakeVisible(setDefaultBtn);

        defaultStatusLabel.setFont(juce::Font(juce::FontOptions(10.5f)));
        defaultStatusLabel.setJustificationType(juce::Justification::centredRight);
        defaultStatusLabel.setColour(juce::Label::textColourId, dimText);
        addAndMakeVisible(defaultStatusLabel);

        gpuToggle.setButtonText("GPU-accelerated UI (OpenGL)");
        gpuToggle.setToggleState(gpuEnabled, juce::dontSendNotification);
        gpuToggle.setColour(juce::ToggleButton::textColourId, textColour);
        gpuToggle.setColour(juce::ToggleButton::tickColourId, accent);
        gpuToggle.setTooltip("Use GPU OpenGL UI");
        gpuToggle.onClick = [this, onGpuToggled = std::move(onGpuToggled)]
        {
            if (onGpuToggled)
                onGpuToggled(gpuToggle.getToggleState());
        };
        addAndMakeVisible(gpuToggle);

        recDelayLabel.setText("REC DELAY", juce::dontSendNotification);
        recDelayLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        recDelayLabel.setColour(juce::Label::textColourId, textColour);
        addAndMakeVisible(recDelayLabel);

        recDelaySlider.setRange(-200.0, 200.0, 1.0);
        recDelaySlider.setValue(static_cast<double>(engine.getRecordingDelayMs()), juce::dontSendNotification);
        recDelaySlider.setTextValueSuffix(" ms");
        recDelaySlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 68, 22);
        recDelaySlider.setTooltip("Recording latency offset");
        recDelaySlider.setColour(juce::Slider::trackColourId, accent);
        recDelaySlider.setColour(juce::Slider::thumbColourId, textColour);
        recDelaySlider.setColour(juce::Slider::textBoxTextColourId, textColour);
        recDelaySlider.setColour(juce::Slider::textBoxBackgroundColourId, panelRaised);
        recDelaySlider.setColour(juce::Slider::textBoxOutlineColourId, lineColour);
        recDelaySlider.onValueChange = [this]
        {
            engine.setRecordingDelayMs(juce::roundToInt(recDelaySlider.getValue()));
        };
        addAndMakeVisible(recDelaySlider);

        hpDevLabel.setText("HP DRIVER", juce::dontSendNotification);
        hpDevLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        hpDevLabel.setColour(juce::Label::textColourId, textColour);
        addAndMakeVisible(hpDevLabel);

        hpDriverBox.setTooltip("1. Select audio driver type for headphones (e.g. ASIO, Windows Audio)");
        hpDriverBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
        hpDriverBox.setColour(juce::ComboBox::textColourId, textColour);
        hpDriverBox.setColour(juce::ComboBox::outlineColourId, lineColour);
        hpDriverBox.setColour(juce::ComboBox::arrowColourId, accent);
        hpDriverBox.onChange = [this]
        {
            const int id = hpDriverBox.getSelectedId();
            if (id <= 1)
            {
                engine.setHeadphoneDevice({}, {});
                refreshInterfaceChoices({});
            }
            else
            {
                const auto tName = hpDriverBox.getText();
                refreshInterfaceChoices(tName);
            }
            refreshOutputChoices();
            hpDevStatus.setText(engine.getHeadphoneDeviceStatus(), juce::dontSendNotification);
        };
        addAndMakeVisible(hpDriverBox);

        hpIfaceLabel.setText("HP INTERFACE", juce::dontSendNotification);
        hpIfaceLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        hpIfaceLabel.setColour(juce::Label::textColourId, textColour);
        addAndMakeVisible(hpIfaceLabel);

        hpIfaceBox.setTooltip("2. Select audio interface/device under the chosen HP DRIVER (e.g. ASIO4ALL v2)");
        hpIfaceBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
        hpIfaceBox.setColour(juce::ComboBox::textColourId, textColour);
        hpIfaceBox.setColour(juce::ComboBox::outlineColourId, lineColour);
        hpIfaceBox.setColour(juce::ComboBox::arrowColourId, accent);
        hpIfaceBox.onChange = [this]
        {
            const int drvId = hpDriverBox.getSelectedId();
            const int ifId = hpIfaceBox.getSelectedId();
            if (drvId <= 1 || ifId <= 0)
            {
                engine.setHeadphoneDevice({}, {});
            }
            else
            {
                engine.setHeadphoneDevice(hpDriverBox.getText(), hpIfaceBox.getText());
            }
            refreshOutputChoices();
            hpDevStatus.setText(engine.getHeadphoneDeviceStatus(), juce::dontSendNotification);
        };
        addAndMakeVisible(hpIfaceBox);

        hpLabel.setText("HP OUTPUT", juce::dontSendNotification);
        hpLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        hpLabel.setColour(juce::Label::textColourId, textColour);
        addAndMakeVisible(hpLabel);

        hpBox.setTooltip("3. Select stereo output pair routed to headphones");
        hpBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
        hpBox.setColour(juce::ComboBox::textColourId, textColour);
        hpBox.setColour(juce::ComboBox::outlineColourId, lineColour);
        hpBox.setColour(juce::ComboBox::arrowColourId, accent);
        hpBox.onChange = [this]
        {
            const int id = hpBox.getSelectedId();
            const bool usingSeparate = (hpDriverBox.getSelectedId() > 1 && engine.getHeadphoneDeviceName().isNotEmpty());
            if (usingSeparate)
                engine.setHeadphoneDeviceOutChannel(juce::jmax(0, (id - 1) * 2));
            else
                engine.setHeadphoneOutChannel(id <= 1 ? -1 : (id - 2) * 2);
        };
        addAndMakeVisible(hpBox);

        hpRefreshBtn.setTooltip("Refresh audio drivers, interfaces, and output channel pairs");
        hpRefreshBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        hpRefreshBtn.setColour(juce::TextButton::textColourOffId, textColour);
        hpRefreshBtn.onClick = [this] { refreshHeadphoneChoices(); };
        addAndMakeVisible(hpRefreshBtn);

        hpModeLabel.setText("HP PAN", juce::dontSendNotification);
        hpModeLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        hpModeLabel.setColour(juce::Label::textColourId, textColour);
        addAndMakeVisible(hpModeLabel);

        hpModeBox.addItem("Stereo (L+R)", 1);
        hpModeBox.addItem("Left Only", 2);
        hpModeBox.addItem("Right Only", 3);
        hpModeBox.addItem("Master Both + Cue Left", 4);
        hpModeBox.addItem("Master Both + Cue Right", 5);
        hpModeBox.setSelectedId(engine.getHeadphoneOutMode() + 1, juce::dontSendNotification);
        hpModeBox.setTooltip("Route headphone cue: Stereo, Left/Right Only, or Single-Headphone Blend (full stereo Master in both ears + Cue added to Left or Right)");
        hpModeBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
        hpModeBox.setColour(juce::ComboBox::textColourId, textColour);
        hpModeBox.setColour(juce::ComboBox::outlineColourId, lineColour);
        hpModeBox.setColour(juce::ComboBox::arrowColourId, accent);
        hpModeBox.onChange = [this] { engine.setHeadphoneOutMode(hpModeBox.getSelectedId() - 1); };
        addAndMakeVisible(hpModeBox);

        hpDevStatus.setFont(juce::Font(juce::FontOptions(10.0f)));
        hpDevStatus.setColour(juce::Label::textColourId, dimText);
        hpDevStatus.setText(engine.getHeadphoneDeviceStatus(), juce::dontSendNotification);
        addAndMakeVisible(hpDevStatus);
        refreshHeadphoneChoices();

        gpuNote.setText("Note: Audio DSP and VST3 plugins always run on the CPU for low latency. OpenGL accelerates UI drawing only.",
                        juce::dontSendNotification);
        gpuNote.setFont(juce::Font(juce::FontOptions(10.5f)));
        gpuNote.setColour(juce::Label::textColourId, dimText);
        addAndMakeVisible(gpuNote);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(12);
        auto footer = area.removeFromBottom(264);
        selector.setBounds(area);

        latencyPanel.setBounds(footer.removeFromTop(54));
        footer.removeFromTop(8);

        auto delayRow = footer.removeFromTop(26);
        recDelayLabel.setBounds(delayRow.removeFromLeft(96));
        recDelaySlider.setBounds(delayRow.removeFromLeft(220));
        footer.removeFromTop(4);

        auto hpDrvRow = footer.removeFromTop(26);
        hpDevLabel.setBounds(hpDrvRow.removeFromLeft(96));
        hpDriverBox.setBounds(hpDrvRow.removeFromLeft(220));
        hpDrvRow.removeFromLeft(8);
        hpRefreshBtn.setBounds(hpDrvRow.removeFromLeft(74));
        hpDrvRow.removeFromLeft(8);
        hpDevStatus.setBounds(hpDrvRow);
        footer.removeFromTop(4);

        auto hpIfRow = footer.removeFromTop(26);
        hpIfaceLabel.setBounds(hpIfRow.removeFromLeft(96));
        hpIfaceBox.setBounds(hpIfRow.removeFromLeft(302));
        footer.removeFromTop(4);

        auto hpRow = footer.removeFromTop(26);
        hpLabel.setBounds(hpRow.removeFromLeft(96));
        hpBox.setBounds(hpRow.removeFromLeft(220));
        hpRow.removeFromLeft(10);
        hpModeLabel.setBounds(hpRow.removeFromLeft(56));
        hpModeBox.setBounds(hpRow.removeFromLeft(120));
        footer.removeFromTop(4);

        auto defaultRow = footer.removeFromTop(26);
        setDefaultBtn.setBounds(defaultRow.removeFromLeft(132));
        defaultRow.removeFromLeft(8);
        defaultStatusLabel.setBounds(defaultRow);

        footer.removeFromTop(4);
        gpuToggle.setBounds(footer.removeFromTop(24));
        gpuNote.setBounds(footer);
    }

private:
    studio::StudioEngine& engine;
    juce::AudioDeviceSelectorComponent selector;
    LatencyMeterPanel latencyPanel;
    void refreshInterfaceChoices(const juce::String& driverType)
    {
        hpIfaceBox.clear(juce::dontSendNotification);
        if (driverType.isEmpty())
        {
            hpIfaceBox.addItem("Using Master Device", 1);
            hpIfaceBox.setSelectedId(1, juce::dontSendNotification);
            hpIfaceBox.setEnabled(false);
            return;
        }
        hpIfaceBox.setEnabled(true);
        const auto savedDev = engine.getHeadphoneDeviceName();
        int selectedId = 1;
        int nextId = 1;
        for (auto* t : engine.deviceManager.getAvailableDeviceTypes())
        {
            if (t == nullptr || t->getTypeName() != driverType)
                continue;
            t->scanForDevices();
            const auto devs = t->getDeviceNames(false); // output devices
            for (const auto& dName : devs)
            {
                hpIfaceBox.addItem(dName, nextId);
                if (dName == savedDev)
                    selectedId = nextId;
                ++nextId;
            }
            break;
        }
        if (nextId == 1)
        {
            hpIfaceBox.addItem("No output interfaces found", 1);
            hpIfaceBox.setSelectedId(1, juce::dontSendNotification);
            hpIfaceBox.setEnabled(false);
        }
        else
        {
            hpIfaceBox.setSelectedId(selectedId, juce::dontSendNotification);
        }
    }

    void refreshOutputChoices()
    {
        hpBox.clear(juce::dontSendNotification);
        const bool usingSeparate = (hpDriverBox.getSelectedId() > 1 && engine.getHeadphoneDeviceName().isNotEmpty());
        if (usingSeparate)
        {
            const auto names = engine.getHeadphoneDeviceOutputChannels();
            const int chCount = names.size();
            const int maxPairs = juce::jmax(1, chCount / 2);
            for (int pair = 0; pair < maxPairs; ++pair)
            {
                const int ch0 = pair * 2;
                juce::String lbl = "Out " + juce::String(ch0 + 1) + "-" + juce::String(ch0 + 2);
                if (ch0 + 1 < chCount)
                    lbl += " (" + names[ch0] + " / " + names[ch0 + 1] + ")";
                hpBox.addItem(lbl, pair + 1);
            }
            const int saved = engine.getHeadphoneDeviceOutChannel();
            const int selId = (saved >= 0 && (saved / 2) < maxPairs) ? ((saved / 2) + 1) : 1;
            hpBox.setSelectedId(selId, juce::dontSendNotification);
            return;
        }

        hpBox.addItem("None (Off)", 1);
        int maxPairs = 4;
        if (auto* dev = engine.deviceManager.getCurrentAudioDevice())
        {
            const int chCount = dev->getOutputChannelNames().size();
            maxPairs = juce::jmax(2, chCount / 2);
        }
        // Pairs start at Out 3-4 (ch index 2) so headphones are always separate from Master Out 1-2.
        for (int pair = 1; pair < maxPairs; ++pair)
        {
            const int ch0 = pair * 2;
            hpBox.addItem("Out " + juce::String(ch0 + 1) + "-" + juce::String(ch0 + 2) + " (Cue Only)", pair + 2);
        }
        const int saved = engine.getHeadphoneOutChannel();
        if (saved >= 2 && (saved / 2) < maxPairs)
            hpBox.setSelectedId((saved / 2) + 2, juce::dontSendNotification);
        else
            hpBox.setSelectedId(1, juce::dontSendNotification);
    }

    void refreshHeadphoneChoices()
    {
        hpDriverBox.clear(juce::dontSendNotification);
        hpDriverBox.addItem("Same as Master", 1);
        const auto savedType = engine.getHeadphoneDeviceType();
        int selectedTypeId = 1;
        int nextId = 2;
        for (auto* t : engine.deviceManager.getAvailableDeviceTypes())
        {
            if (t == nullptr)
                continue;
            const auto tName = t->getTypeName();
            hpDriverBox.addItem(tName, nextId);
            if (tName == savedType)
                selectedTypeId = nextId;
            ++nextId;
        }
        hpDriverBox.setSelectedId(selectedTypeId, juce::dontSendNotification);
        refreshInterfaceChoices(selectedTypeId > 1 ? savedType : juce::String());
        refreshOutputChoices();
        hpDevStatus.setText(engine.getHeadphoneDeviceStatus(), juce::dontSendNotification);
    }

    juce::Label recDelayLabel;
    juce::Slider recDelaySlider;
    juce::Label hpLabel;
    juce::ComboBox hpBox;
    juce::Label hpModeLabel;
    juce::ComboBox hpModeBox;
    juce::Label hpDevLabel;
    juce::ComboBox hpDriverBox;
    juce::Label hpIfaceLabel;
    juce::ComboBox hpIfaceBox;
    juce::Label hpDevStatus;
    juce::TextButton hpRefreshBtn { "REFRESH" };
    juce::TextButton setDefaultBtn { "SET AS DEFAULT" };
    juce::Label defaultStatusLabel;
    juce::ToggleButton gpuToggle;
    juce::Label gpuNote;
};

class MidiPrefsTab final : public juce::Component,
                           private juce::Timer
{
public:
    explicit MidiPrefsTab(studio::StudioEngine& engineToUse) : engine(engineToUse)
    {
        auto styleHeading = [this](juce::Label& l, const juce::String& text)
        {
            l.setText(text, juce::dontSendNotification);
            l.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
            l.setColour(juce::Label::textColourId, textColour);
            addAndMakeVisible(l);
        };
        auto styleBox = [this](juce::ComboBox& cb)
        {
            cb.setColour(juce::ComboBox::backgroundColourId, panelRaised);
            cb.setColour(juce::ComboBox::textColourId, textColour);
            cb.setColour(juce::ComboBox::outlineColourId, lineColour);
            cb.setColour(juce::ComboBox::arrowColourId, accent);
            addAndMakeVisible(cb);
        };
        auto styleBtn = [this](juce::TextButton& b)
        {
            b.setColour(juce::TextButton::buttonColourId, panelRaised);
            b.setColour(juce::TextButton::textColourOffId, textColour);
            addAndMakeVisible(b);
        };

        styleHeading(clockInLabel, "MIDI CLOCK IN");
        styleHeading(clockOutLabel, "MIDI CLOCK OUT");
        styleHeading(djCtrlLabel, "EXTERNAL DJ CONTROLLER");
        styleHeading(djMapLabel, "DJ CONTROLLER MAPPING (MIDI LEARN)");

        hintLabel.setText("Select a MIDI Clock In/Out device for 24 PPQN sync. "
                          "Below, connect an external DJ controller and click LEARN, then move any knob, fader, or button.",
                          juce::dontSendNotification);
        hintLabel.setFont(juce::Font(juce::FontOptions(10.5f)));
        hintLabel.setColour(juce::Label::textColourId, dimText);
        addAndMakeVisible(hintLabel);

        clockInBox.onChange = [this]
        {
            const int id = clockInBox.getSelectedId();
            engine.setClockInput((id >= 2 && id - 2 < clockInputs.size())
                                 ? clockInputs[id - 2].identifier
                                 : juce::String());
        };
        styleBox(clockInBox);

        clockOutBox.onChange = [this]
        {
            const int id = clockOutBox.getSelectedId();
            engine.setClockOutput((id >= 2 && id - 2 < clockOutputs.size())
                                  ? clockOutputs[id - 2].identifier
                                  : juce::String());
        };
        styleBox(clockOutBox);
        refreshClockDevices(true);

        djCtrlBox.onChange = [this]
        {
            const int id = djCtrlBox.getSelectedId();
            if (id <= 1)
                engine.setDjControllerInput({});
            else if (id - 2 < djInputs.size())
                engine.setDjControllerInput(djInputs[id - 2].identifier);
            djStatusLabel.setText(engine.getDjControllerStatus(), juce::dontSendNotification);
        };
        styleBox(djCtrlBox);

        djStatusLabel.setFont(juce::Font(juce::FontOptions(10.0f)));
        djStatusLabel.setColour(juce::Label::textColourId, dimText);
        addAndMakeVisible(djStatusLabel);

        djRefreshBtn.setTooltip("Rescan connected MIDI DJ controllers");
        djRefreshBtn.onClick = [this] { refreshDjInputs(); };
        styleBtn(djRefreshBtn);

        populateTargets();
        styleBox(djTargetBox);

        djLearnBtn.setTooltip("Click to wait for the next MIDI CC or Note on your DJ controller");
        djLearnBtn.onClick = [this]
        {
            if (engine.isDjMidiLearning())
            {
                engine.cancelDjMidiLearn();
            }
            else
            {
                const int idx = djTargetBox.getSelectedId() - 1;
                if (idx >= 0 && idx < static_cast<int>(targets.size()))
                    engine.beginDjMidiLearn(targets[static_cast<size_t>(idx)].first);
            }
            refreshMapDisplay();
        };
        styleBtn(djLearnBtn);

        djClearBtn.setTooltip("Remove MIDI mapping for the selected control");
        djClearBtn.onClick = [this]
        {
            const int idx = djTargetBox.getSelectedId() - 1;
            if (idx >= 0 && idx < static_cast<int>(targets.size()))
                engine.clearDjMidiMapping(targets[static_cast<size_t>(idx)].first);
            refreshMapDisplay();
        };
        styleBtn(djClearBtn);

        djResetBtn.setTooltip("Clear all saved DJ controller MIDI mappings");
        djResetBtn.onClick = [this]
        {
            engine.clearAllDjMidiMappings();
            refreshMapDisplay();
        };
        styleBtn(djResetBtn);

        mapDisplay.setMultiLine(true);
        mapDisplay.setReadOnly(true);
        mapDisplay.setScrollbarsShown(true);
        mapDisplay.setCaretVisible(false);
        mapDisplay.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 10.5f, juce::Font::plain)));
        mapDisplay.setColour(juce::TextEditor::backgroundColourId, background);
        mapDisplay.setColour(juce::TextEditor::textColourId, textColour);
        mapDisplay.setColour(juce::TextEditor::outlineColourId, lineColour);
        addAndMakeVisible(mapDisplay);

        refreshDjInputs();
        refreshMapDisplay();
        startTimerHz(8);
    }

    ~MidiPrefsTab() override { stopTimer(); }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(18);
        clockInLabel.setBounds(area.removeFromTop(18));
        clockInBox.setBounds(area.removeFromTop(26));
        area.removeFromTop(10);
        clockOutLabel.setBounds(area.removeFromTop(18));
        clockOutBox.setBounds(area.removeFromTop(26));
        area.removeFromTop(10);
        hintLabel.setBounds(area.removeFromTop(32));
        area.removeFromTop(10);

        djCtrlLabel.setBounds(area.removeFromTop(18));
        auto ctrlRow = area.removeFromTop(26);
        djCtrlBox.setBounds(ctrlRow.removeFromLeft(280));
        ctrlRow.removeFromLeft(6);
        djRefreshBtn.setBounds(ctrlRow.removeFromLeft(74));
        ctrlRow.removeFromLeft(8);
        djStatusLabel.setBounds(ctrlRow);
        area.removeFromTop(12);

        djMapLabel.setBounds(area.removeFromTop(18));
        auto mapRow = area.removeFromTop(26);
        djTargetBox.setBounds(mapRow.removeFromLeft(220));
        mapRow.removeFromLeft(6);
        djLearnBtn.setBounds(mapRow.removeFromLeft(86));
        mapRow.removeFromLeft(6);
        djClearBtn.setBounds(mapRow.removeFromLeft(66));
        mapRow.removeFromLeft(6);
        djResetBtn.setBounds(mapRow.removeFromLeft(84));
        area.removeFromTop(8);
        mapDisplay.setBounds(area);
    }

private:
    void timerCallback() override
    {
        if (++midiPollCounter >= 8)
        {
            midiPollCounter = 0;
            engine.pollMidiDevices();
            refreshClockDevices(false);
            if (!djCtrlBox.isPopupActive())
                refreshDjInputsIfChanged();
        }
        refreshMapDisplay();
    }

    void refreshClockDevices(bool force)
    {
        if (!force && (clockInBox.isPopupActive() || clockOutBox.isPopupActive()))
            return;

        const auto newInputs = juce::MidiInput::getAvailableDevices();
        bool inChanged = force || (newInputs.size() != clockInputs.size());
        if (!inChanged)
        {
            for (int i = 0; i < newInputs.size(); ++i)
                if (newInputs[i].identifier != clockInputs[i].identifier)
                    { inChanged = true; break; }
        }
        if (inChanged)
        {
            clockInputs = newInputs;
            clockInBox.clear(juce::dontSendNotification);
            clockInBox.addItem("None (internal tempo)", 1);
            int inSel = 1;
            for (int i = 0; i < clockInputs.size(); ++i)
            {
                clockInBox.addItem(clockInputs[i].name, i + 2);
                if (clockInputs[i].identifier == engine.getClockInputId())
                    inSel = i + 2;
            }
            clockInBox.setSelectedId(inSel, juce::dontSendNotification);
        }

        const auto newOutputs = juce::MidiOutput::getAvailableDevices();
        bool outChanged = force || (newOutputs.size() != clockOutputs.size());
        if (!outChanged)
        {
            for (int i = 0; i < newOutputs.size(); ++i)
                if (newOutputs[i].identifier != clockOutputs[i].identifier)
                    { outChanged = true; break; }
        }
        if (outChanged)
        {
            clockOutputs = newOutputs;
            clockOutBox.clear(juce::dontSendNotification);
            clockOutBox.addItem("None", 1);
            int outSel = 1;
            for (int i = 0; i < clockOutputs.size(); ++i)
            {
                clockOutBox.addItem(clockOutputs[i].name, i + 2);
                if (clockOutputs[i].identifier == engine.getClockOutputId())
                    outSel = i + 2;
            }
            clockOutBox.setSelectedId(outSel, juce::dontSendNotification);
        }
    }

    void refreshDjInputsIfChanged()
    {
        const auto newDj = juce::MidiInput::getAvailableDevices();
        bool changed = (newDj.size() != djInputs.size());
        if (!changed)
        {
            for (int i = 0; i < newDj.size(); ++i)
                if (newDj[i].identifier != djInputs[i].identifier)
                    { changed = true; break; }
        }
        if (changed)
            refreshDjInputs();
        else
            djStatusLabel.setText(engine.getDjControllerStatus(), juce::dontSendNotification);
    }

    void populateTargets()
    {
        targets.clear();
        targets.push_back({ "crossfader", "Mixer: Crossfader" });
        targets.push_back({ "hp_level", "Mixer: Headphone Level" });
        targets.push_back({ "master_gain", "Mixer: Master Gain" });
        const char* ids[4] = { "deck_a_", "deck_b_", "deck_c_", "deck_d_" };
        const char* names[4] = { "Deck A", "Deck B", "Deck C", "Deck D" };
        for (int d = 0; d < 4; ++d)
        {
            const juce::String p = ids[d];
            const juce::String n = names[d];
            targets.push_back({ p + "play",    n + ": Play / Pause" });
            targets.push_back({ p + "cue",     n + ": Cue" });
            targets.push_back({ p + "sync",    n + ": Sync" });
            targets.push_back({ p + "master",  n + ": Master Toggle" });
            targets.push_back({ p + "hp",      n + ": Headphone Cue" });
            targets.push_back({ p + "fader",   n + ": Channel Fader" });
            targets.push_back({ p + "gain",    n + ": Gain / Trim" });
            targets.push_back({ p + "filter",  n + ": Filter (LP/HP)" });
            targets.push_back({ p + "eq_hi",   n + ": EQ High" });
            targets.push_back({ p + "eq_mid",  n + ": EQ Mid" });
            targets.push_back({ p + "eq_low",  n + ": EQ Low" });
            targets.push_back({ p + "tempo",   n + ": Tempo Fader" });
            targets.push_back({ p + "dly",     n + ": FX Delay" });
            targets.push_back({ p + "rev",     n + ": FX Reverb" });
            targets.push_back({ p + "grit",    n + ": FX Grit" });
            targets.push_back({ p + "beat_repeat",     n + ": Beat Repeat Active" });
            targets.push_back({ p + "beat_repeat_div", n + ": Beat Repeat Division" });
            targets.push_back({ p + "browse_up",     n + ": Browser Up" });
            targets.push_back({ p + "browse_down",   n + ": Browser Down" });
            targets.push_back({ p + "browse_scroll", n + ": Browser Scroll (Knob/CC)" });
            targets.push_back({ p + "browse_load",   n + ": Browser Load Selected" });
        }
        djTargetBox.clear(juce::dontSendNotification);
        for (size_t i = 0; i < targets.size(); ++i)
            djTargetBox.addItem(targets[i].second, static_cast<int>(i) + 1);
        djTargetBox.setSelectedId(1, juce::dontSendNotification);
    }

    void refreshDjInputs()
    {
        djInputs = juce::MidiInput::getAvailableDevices();
        djCtrlBox.clear(juce::dontSendNotification);
        djCtrlBox.addItem("None (Disabled)", 1);
        int sel = 1;
        for (int i = 0; i < djInputs.size(); ++i)
        {
            djCtrlBox.addItem(djInputs[i].name, i + 2);
            if (djInputs[i].identifier == engine.getDjControllerInputId())
                sel = i + 2;
        }
        djCtrlBox.setSelectedId(sel, juce::dontSendNotification);
        djStatusLabel.setText(engine.getDjControllerStatus(), juce::dontSendNotification);
    }

    void refreshMapDisplay()
    {
        const bool learning = engine.isDjMidiLearning();
        djLearnBtn.setButtonText(learning ? "LISTENING..." : "LEARN");
        djLearnBtn.setColour(juce::TextButton::buttonColourId, learning ? juce::Colour(0xffff9f1c) : panelRaised);
        djLearnBtn.setColour(juce::TextButton::textColourOffId, learning ? juce::Colours::black : textColour);

        const auto mappings = engine.getDjMidiMappings();
        const auto lastEvt = engine.getDjMidiLastEvent();
        juce::String out;
        if (learning)
            out << "Waiting for MIDI input for: " << engine.getDjMidiLearnTarget() << "\n";
        if (lastEvt.isNotEmpty())
            out << "Last MIDI event: " << lastEvt << "\n\n";
        if (mappings.empty())
        {
            out << "No controller mappings saved yet.\nSelect a control above, click LEARN, and move a knob/fader/button on your controller.";
        }
        else
        {
            for (const auto& m : mappings)
            {
                juce::String label = m.targetId;
                for (const auto& t : targets)
                    if (t.first == m.targetId) { label = t.second; break; }
                out << label << "  ->  Ch " << m.channel
                    << (m.type == 1 ? " CC " : " Note ") << m.number << "\n";
            }
        }
        if (mapDisplay.getText() != out)
            mapDisplay.setText(out, false);
    }

    studio::StudioEngine& engine;
    juce::Label clockInLabel, clockOutLabel, hintLabel;
    juce::ComboBox clockInBox, clockOutBox;
    juce::Label djCtrlLabel, djStatusLabel, djMapLabel;
    juce::ComboBox djCtrlBox, djTargetBox;
    juce::TextButton djRefreshBtn { "REFRESH" };
    juce::TextButton djLearnBtn { "LEARN" };
    juce::TextButton djClearBtn { "CLEAR" };
    juce::TextButton djResetBtn { "RESET ALL" };
    juce::TextEditor mapDisplay;
    juce::Array<juce::MidiDeviceInfo> clockInputs;
    juce::Array<juce::MidiDeviceInfo> clockOutputs;
    juce::Array<juce::MidiDeviceInfo> djInputs;
    int midiPollCounter = 0;
    std::vector<std::pair<juce::String, juce::String>> targets;
};

class SorterPrefsTab final : public juce::Component
{
public:
    explicit SorterPrefsTab(studio::StudioEngine& engineToUse)
        : engine(engineToUse),
          dirModel([this]() -> const juce::StringArray& { return dirs; }),
          pluginModel([this]() -> const juce::StringArray& { return pluginNames; })
    {
        auto styleHeading = [](juce::Label& l, const juce::String& text)
        {
            l.setText(text, juce::dontSendNotification);
            l.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
            l.setColour(juce::Label::textColourId, textColour);
        };
        auto stylePathBox = [](juce::TextEditor& te, const juce::String& placeholder)
        {
            te.setReadOnly(true);
            te.setCaretVisible(false);
            te.setTextToShowWhenEmpty(placeholder, dimText);
            te.setColour(juce::TextEditor::backgroundColourId, background);
            te.setColour(juce::TextEditor::textColourId, textColour);
            te.setColour(juce::TextEditor::outlineColourId, lineColour);
        };
        auto styleBtn = [this](juce::TextButton& b)
        {
            b.setColour(juce::TextButton::buttonColourId, panelRaised);
            b.setColour(juce::TextButton::textColourOffId, textColour);
            addAndMakeVisible(b);
        };

        styleHeading(sampleDirLabel, "SAMPLE BROWSING DIRECTORY");
        addAndMakeVisible(sampleDirLabel);
        stylePathBox(sampleDirField, "Not set (defaults to last opened folder)");
        addAndMakeVisible(sampleDirField);
        sampleBrowseBtn.onClick = [this] { chooseSampleDirectory(); };
        sampleClearBtn.onClick = [this]
        {
            engine.setSampleBrowseDirectory({});
            refresh();
        };
        styleBtn(sampleBrowseBtn);
        styleBtn(sampleClearBtn);

        styleHeading(outputDirLabel, "OUTPUT DIRECTORY (RECORDINGS / EXPORTS)");
        addAndMakeVisible(outputDirLabel);
        stylePathBox(outputDirField, "Default: <appData>/FKStrackerStudio/Recordings");
        addAndMakeVisible(outputDirField);
        outputBrowseBtn.onClick = [this] { chooseOutputDirectory(); };
        outputResetBtn.onClick = [this]
        {
            engine.setOutputDirectory({});
            refresh();
        };
        styleBtn(outputBrowseBtn);
        styleBtn(outputResetBtn);

        styleHeading(dirsLabel, "VST3 PLUGIN DIRECTORIES (plus OS default folders)");
        addAndMakeVisible(dirsLabel);

        dirList.setModel(&dirModel);
        dirList.setColour(juce::ListBox::backgroundColourId, background);
        addAndMakeVisible(dirList);

        addBtn.onClick = [this] { chooseDirectory(); };
        removeBtn.onClick = [this]
        {
            const int row = dirList.getSelectedRow();
            if (row >= 0)
            {
                engine.removeVst3Directory(row);
                refresh();
            }
        };
        clearBlacklistBtn.onClick = [this]
        {
            engine.clearVst3Blacklist();
            refresh();
        };
        scanBtn.onClick = [this]
        {
            if (isScanning)
                return;
            isScanning = true;
            cancelScan.store(false);
            scanBtn.setEnabled(false);
            clearBlacklistBtn.setEnabled(false);
            statusLabel.setText("Starting safe out-of-process VST3 scan...", juce::dontSendNotification);

            if (scanThread.joinable())
                scanThread.join();

            juce::Component::SafePointer<SorterPrefsTab> safe(this);
            scanThread = std::thread([safe, this]
            {
                const int found = engine.scanDefaultVst3Plugins(
                    [safe](const juce::String& status)
                    {
                        juce::MessageManager::callAsync([safe, status]
                        {
                            if (safe != nullptr)
                                safe->statusLabel.setText(status, juce::dontSendNotification);
                        });
                    },
                    &cancelScan);

                juce::MessageManager::callAsync([safe, found]
                {
                    if (safe == nullptr)
                        return;
                    safe->isScanning = false;
                    safe->scanBtn.setEnabled(true);
                    safe->clearBlacklistBtn.setEnabled(true);
                    safe->refresh();
                    const int bl = safe->engine.getBlacklistedVst3Count();
                    juce::String msg = "Added " + juce::String(found) + " plugin(s). "
                                     + juce::String(safe->pluginNames.size()) + " known VST3 plugin(s).";
                    if (bl > 0)
                        msg += " " + juce::String(bl) + " skipped (crashed/timed out).";
                    safe->statusLabel.setText(msg, juce::dontSendNotification);
                });
            });
        };
        for (auto* b : { &addBtn, &removeBtn, &clearBlacklistBtn, &scanBtn })
            styleBtn(*b);
        scanBtn.setColour(juce::TextButton::textColourOffId, accent);

        styleHeading(pluginsLabel, "DISCOVERED VST3 PLUGINS");
        addAndMakeVisible(pluginsLabel);

        pluginList.setModel(&pluginModel);
        pluginList.setColour(juce::ListBox::backgroundColourId, background);
        addAndMakeVisible(pluginList);

        statusLabel.setFont(juce::Font(juce::FontOptions(11.0f)));
        statusLabel.setColour(juce::Label::textColourId, dimText);
        addAndMakeVisible(statusLabel);

        refresh();
    }

    ~SorterPrefsTab() override
    {
        cancelScan.store(true);
        if (scanThread.joinable())
            scanThread.join();
        dirList.setModel(nullptr);
        pluginList.setModel(nullptr);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(14);

        sampleDirLabel.setBounds(area.removeFromTop(16));
        area.removeFromTop(3);
        auto sampleRow = area.removeFromTop(24);
        sampleClearBtn.setBounds(sampleRow.removeFromRight(64));
        sampleRow.removeFromRight(6);
        sampleBrowseBtn.setBounds(sampleRow.removeFromRight(92));
        sampleRow.removeFromRight(6);
        sampleDirField.setBounds(sampleRow);

        area.removeFromTop(10);
        outputDirLabel.setBounds(area.removeFromTop(16));
        area.removeFromTop(3);
        auto outputRow = area.removeFromTop(24);
        outputResetBtn.setBounds(outputRow.removeFromRight(64));
        outputRow.removeFromRight(6);
        outputBrowseBtn.setBounds(outputRow.removeFromRight(92));
        outputRow.removeFromRight(6);
        outputDirField.setBounds(outputRow);

        area.removeFromTop(12);
        dirsLabel.setBounds(area.removeFromTop(16));
        area.removeFromTop(4);
        dirList.setBounds(area.removeFromTop(92));
        area.removeFromTop(6);

        auto btnRow = area.removeFromTop(26);
        addBtn.setBounds(btnRow.removeFromLeft(110));
        btnRow.removeFromLeft(6);
        removeBtn.setBounds(btnRow.removeFromLeft(100));
        btnRow.removeFromLeft(6);
        clearBlacklistBtn.setBounds(btnRow.removeFromLeft(130));
        scanBtn.setBounds(btnRow.removeFromRight(140));

        area.removeFromTop(10);
        pluginsLabel.setBounds(area.removeFromTop(16));
        area.removeFromTop(4);
        statusLabel.setBounds(area.removeFromBottom(18));
        area.removeFromBottom(4);
        pluginList.setBounds(area);
    }

private:
    void refresh()
    {
        sampleDirField.setText(engine.getSampleBrowseDirectory(), juce::dontSendNotification);
        outputDirField.setText(engine.getOutputDirectory(), juce::dontSendNotification);

        dirs = engine.getVst3Directories();
        dirList.updateContent();

        pluginNames.clear();
        for (const auto& desc : engine.getKnownPlugins().getTypes())
            pluginNames.add(desc.name + "  -  " + desc.manufacturerName);
        pluginList.updateContent();
        const int bl = engine.getBlacklistedVst3Count();
        juce::String msg = juce::String(pluginNames.size()) + " known VST3 plugin(s).";
        if (bl > 0)
            msg += " " + juce::String(bl) + " blacklisted (crashed/timed out).";
        statusLabel.setText(msg, juce::dontSendNotification);
    }

    void chooseSampleDirectory()
    {
        const juce::File initial = engine.getSampleBrowseDirectory().isNotEmpty()
                                     ? juce::File(engine.getSampleBrowseDirectory())
                                     : juce::File();
        chooser = std::make_unique<juce::FileChooser>("Choose Sample Browsing Directory", initial);
        juce::Component::SafePointer<SorterPrefsTab> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                             [safe](const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;
            const auto dir = fc.getResult();
            if (dir.isDirectory())
            {
                safe->engine.setSampleBrowseDirectory(dir.getFullPathName());
                safe->refresh();
            }
        });
    }

    void chooseOutputDirectory()
    {
        const juce::File initial = engine.getOutputDirectory().isNotEmpty()
                                     ? juce::File(engine.getOutputDirectory())
                                     : engine.getResolvedOutputDirectory();
        chooser = std::make_unique<juce::FileChooser>("Choose Output Directory", initial);
        juce::Component::SafePointer<SorterPrefsTab> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                             [safe](const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;
            const auto dir = fc.getResult();
            if (dir.isDirectory())
            {
                safe->engine.setOutputDirectory(dir.getFullPathName());
                safe->refresh();
            }
        });
    }

    void chooseDirectory()
    {
        chooser = std::make_unique<juce::FileChooser>("Add VST3 Plugin Directory", juce::File());
        juce::Component::SafePointer<SorterPrefsTab> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                             [safe](const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;
            const auto dir = fc.getResult();
            if (dir.isDirectory())
            {
                safe->engine.addVst3Directory(dir.getFullPathName());
                safe->refresh();
            }
        });
    }

    studio::StudioEngine& engine;
    juce::StringArray dirs;
    juce::StringArray pluginNames;
    StringListModel dirModel;
    StringListModel pluginModel;
    juce::Label sampleDirLabel, outputDirLabel;
    juce::TextEditor sampleDirField, outputDirField;
    juce::TextButton sampleBrowseBtn { "BROWSE..." };
    juce::TextButton sampleClearBtn { "CLEAR" };
    juce::TextButton outputBrowseBtn { "BROWSE..." };
    juce::TextButton outputResetBtn { "RESET" };
    juce::Label dirsLabel, pluginsLabel, statusLabel;
    juce::ListBox dirList, pluginList;
    juce::TextButton addBtn { "ADD FOLDER..." };
    juce::TextButton removeBtn { "REMOVE" };
    juce::TextButton clearBlacklistBtn { "CLEAR BLACKLIST" };
    juce::TextButton scanBtn { "SCAN ALL FOLDERS" };
    std::unique_ptr<juce::FileChooser> chooser;
    std::atomic<bool> cancelScan { false };
    bool isScanning = false;
    std::thread scanThread;
};


class ManualPrefsTab final : public juce::Component
{
public:
    ManualPrefsTab()
    {
        headerLabel.setText("FKSTRACKER STUDIO - INSTRUCTION MANUAL", juce::dontSendNotification);
        headerLabel.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
        headerLabel.setColour(juce::Label::textColourId, accent);
        addAndMakeVisible(headerLabel);

        manualText.setMultiLine(true, true);
        manualText.setReadOnly(true);
        manualText.setScrollbarsShown(true);
        manualText.setCaretVisible(false);
        manualText.setPopupMenuEnabled(true);
        manualText.setColour(juce::TextEditor::backgroundColourId, background);
        manualText.setColour(juce::TextEditor::textColourId, textColour);
        manualText.setColour(juce::TextEditor::outlineColourId, lineColour);
        manualText.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain)));
        manualText.setText(getManualText(), false);
        manualText.setCaretPosition(0);
        addAndMakeVisible(manualText);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(12);
        headerLabel.setBounds(area.removeFromTop(20));
        area.removeFromTop(6);
        manualText.setBounds(area);
    }

private:
    static juce::String getManualText()
    {
        return
            "TOP BAR SYMBOLS & HOVER TOOLTIPS\n"
            "  Hover over any symbol button in the top bar, Tracker, or Piano Roll to see\n"
            "  a tooltip describing what it does and its keyboard shortcut.\n"
            "  Views                       ARRANGER, SEQ (Live Sequences), TRACKER, BAKE (export),\n"
            "                              PG (PlasticGen node icon, experimental).\n"
            "  Docks                       MIXER (toggle bottom mixer), AUTO (automation lanes).\n"
            "  Transport                   Rewind (Numpad .), Play/Stop (Space), REC (arm-first),\n"
            "                              REC AUTO (record automation only), LOOP (toggle loop),\n"
            "                              METRONOME icon + click division (1/1, 1/4, 1/8, 1/16).\n"
            "  Time & Meter                Time signature menu (2/4..7/4, 3/8..12/8, 2/2) synced\n"
            "                              across Studio, Standalone, VST3, and Tracker lanes.\n"
            "                              Bar:Beat readout plus hh:mm:ss.mmm playhead / total\n"
            "                              arrangement duration readout.\n"
            "  Editing                     UNDO / REDO (40-step stack, Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z).\n"
            "  Files & App                 NEW, OPEN, SAVE (Ctrl+S), SAVE AS (Ctrl+Shift+S),\n"
            "                              PREFERENCES (gear: Audio, REC DELAY -200..+200 ms,\n"
            "                              Plugins, Manual), and ON TOP (pin window).\n"
            "  Controls                    BPM slider (20.0-300.0), Lane selector, Scale\n"
            "                              (AUTO / 65%-150%), CPU meter, and Theme selector.\n"
            "\n"
            "LIVE SEQUENCES (SEQ PAGE)\n"
            "  Horizontal sequence grid linked to every lane's instrument and FX.\n"
            "  Scenes                      Starts with 8 scenes; expand up to 99 with + SCENE /\n"
            "                              - SCENE or right-click a scene header. Horizontal\n"
            "                              scrollbar and mouse wheel scroll scenes with pinned lanes.\n"
            "  Quantized Start / Stop      QUANT menu: OFF, 1 Beat, 1/2 Bar, 1 Bar (default),\n"
            "                              2 Bars, or 4 Bars. Queued slots blink amber (Q> / Q[]).\n"
            "  Quick Record (R)            Click the red R button on any Audio, MIDI, or VST\n"
            "                              cell (or REC SLOT in the editor) to arm and record\n"
            "                              directly into that slot. Audio saves 24-bit WAV; MIDI\n"
            "                              notes wrap modulo the slot length.\n"
            "  Undo / Redo & Delete        Toolbar UNDO / REDO buttons include scene count and\n"
            "                              slot edits. Delete / Backspace clears the selected slot.\n"
            "  Copy / Paste Cells          Ctrl+C / Ctrl+V copies full cells (all MIDI notes,\n"
            "                              audio, or tracker pattern) between SEQ cells, Arranger\n"
            "                              lanes, and the Piano Roll.\n"
            "  Embedded Piano Roll         Select any MIDI or VST slot to edit with the full\n"
            "                              Piano Roll (vertical scroll, velocity, expression,\n"
            "                              random generator, and live pressed-key highlight).\n"
            "\n"
            "ARRANGER & MIXER\n"
            "  Infinite Timeline           Expands dynamically right as you scroll, zoom, drag,\n"
            "                              paste cells, or advance playback. Playhead displays a\n"
            "                              live hh:mm:ss.mmm badge in the ruler.\n"
            "  Up to 99 Lanes              Tracker, Audio, MIDI, and VST lanes (scroll vertically\n"
            "                              with mouse wheel or the right-hand scrollbar).\n"
            "  Pinned + ADD LANE           Always stays visible at the top-left of the ruler.\n"
            "  Double-click empty space    Left double-click on empty space in Tracker, MIDI, or\n"
            "                              VST lanes adds a new cell (4 bars, clamped to space).\n"
            "  Double-click cell           MIDI/VST opens the Piano Roll; Audio opens Audio Cell\n"
            "                              Controls; Tracker jumps to the pattern in Tracker view.\n"
            "  MIDI Channels & Monitor     MIDI and VST lanes on Arranger and Mixer include IN/OUT\n"
            "                              device, IN/OUT channel (ALL or 1-16), and MON (live\n"
            "                              audio/MIDI monitoring).\n"
            "  Mixer Controls              Compact M / S buttons, ST / MO (stereo/mono) toggle,\n"
            "                              Gain, Pan, peak meters, VST3 FX rack with ^ / v reorder,\n"
            "                              and Master channel.\n"
            "  Loop Markers                Drag the two ruler loop markers; double-click the\n"
            "                              loop bar on the ruler to toggle looping.\n"
            "  Arm-First Recording         Press REC to arm; playback starts recording audio\n"
            "                              inputs and MIDI notes on armed lanes.\n"
            "  VST Lane UI Toggle          Click UI on any VST lane header (or Piano Roll top\n"
            "                              bar) to reopen or close its plugin editor window.\n"
            "  Automation, LFO & REC AUTO  Toggle AUTO to draw curves or click CLEAR ALL to\n"
            "                              remove all lanes. Enable LFO (Sine/Tri/Saw/Square/\n"
            "                              S&H, Rate/Depth/Phase) with SYNC on/off (beat-synced\n"
            "                              cycles/beat vs. free-running Hz) for real-time\n"
            "                              modulation, and use ARM REC + REC AUTO ONLY to record\n"
            "                              the LFO curve without overwriting sequences.\n"
            "  Tracker Sample / MIDI       Set CELL TYPE and TRK TYPE to Sample or MIDI.\n"
            "                              Sample tracks expose 7 time-stretch algorithms;\n"
            "                              MIDI tracks swap edits to ADSR (CC 73/75/79/72),\n"
            "                              Velocity (%), and Octave (-4 to +4), with SEND/\n"
            "                              RECV toggles, channel filter (1-16), and a per-\n"
            "                              track SEND TO list scanning all arranger VST/MIDI/\n"
            "                              FX lanes (plus R button to rescan instantly).\n"
            "\n"
            "MOUSE WHEEL + MODIFIER CONTROLS\n"
            "  Arranger Timeline:\n"
            "    Wheel                     Scroll lanes vertically.\n"
            "    Alt + Wheel               Scroll the timeline horizontally.\n"
            "    Ctrl / Cmd + Wheel        Zoom timeline horizontally around the mouse cursor.\n"
            "    Alt + Drag / Resize       Snap cell moves and edge resizes to 1 beat instead of 1 bar.\n"
            "\n"
            "  Automation Grid:\n"
            "    Middle-Click + Drag       Grab and pan the automation grid horizontally.\n"
            "    Ctrl / Cmd + Wheel        Zoom automation grid horizontally around the mouse cursor.\n"
            "    Shift + Drag              Freehand draw automation points.\n"
            "    Right-Click               Delete automation point under cursor.\n"
            "\n"
            "  Tracker Grid:\n"
            "    Wheel                     Scroll the pattern grid vertically.\n"
            "    Shift + Wheel             Transpose note under cursor by +/-1 semitone.\n"
            "    Alt + Wheel               Adjust velocity of note under cursor (+/-5, 1-127).\n"
            "    Ctrl / Cmd + Wheel        Cycle sample slice index on note under cursor.\n"
            "    Effect Key + Wheel        Hold an effect key and scroll to edit its parameters\n"
            "                              live. Tap again to cycle to the next parameter.\n"
            "    Right-click / Alt-click   Clear the clicked cell in the Tracker grid.\n"
            "    Ctrl / Cmd + Drag         Copy the dragged cell instead of moving it.\n"
            "\n"
            "KEYBOARD SHORTCUTS\n"
            "  Global / Studio:\n"
            "    Space                     Play / Stop transport.\n"
            "    Numpad .                  Rewind playhead to bar 1 (001:1).\n"
            "    Ctrl / Cmd + S            Save project (Ctrl+Shift+S for Save As).\n"
            "    Ctrl / Cmd + Z            Undo last action.\n"
            "    Ctrl / Cmd + Y / Shift+Z  Redo action.\n"
            "\n"
            "  Arranger & SEQ:\n"
            "    Delete / Backspace        Delete selected cell (Arranger) or slot (SEQ).\n"
            "    Drag audio from PC        Drop .wav/.aiff/.flac/.ogg/.mp3/.m4a onto an audio\n"
            "                              lane (or below the last lane to create a new lane).\n"
            "    Click iteration 1-4       Jump straight to that cell iteration in the Tracker.\n"
            "\n"
            "  Tracker:\n"
            "    Delete / Backspace        Clear selected cell.\n"
            "    Ctrl / Cmd + C / V        Copy / Paste selected cell.\n"
            "    Enter                     Apply selected effect command to the current line.\n"
            "    Up / Down arrows          Step through the effect command list.\n"
            "    Click iter square 1-4     Edit independent cell iteration (click again for main).\n"
            "    Right-click iter 1-4      Menu to reset iteration back to the main cell.\n"
            "    Cellection (on/off)       Cycles cell iterations automatically (Main->1->2->3->4,\n"
            "                              Main->1->Main->2->Main->3->Main->4, or Random) and\n"
            "                              highlights the active playing square. Turn OFF to\n"
            "                              automate Cell Iteration from the Arranger.\n"
            "    Tracker icon buttons      COPY, NORMALIZE, REVERSE, PATTERN FOLDER, SAVE/LOAD/\n"
            "                              CLEAR PATTERN, LOAD/CLEAR SAMPLE, EVEN SLICES, WRITE/\n"
            "                              UPDATE COMMAND, CLEAR TRIM, and MIDI rescan are compact\n"
            "                              symbol buttons (hover for tooltips).\n"
            "\n"
            "  Piano Roll (MIDI & VST in Arranger and SEQ):\n"
            "    Always-visible playhead   2 px playhead line and column highlight show position\n"
            "                              both while playing and when paused (synced to velocity lane).\n"
            "    Symbol buttons            SPLIT, EXT, SHR, CUT, CLEAR, CLOSE (top bar) and\n"
            "                              DRAW, BRUSH, JOIN, MUTE, QUANT, RANDOM (side panel).\n"
            "                              Hover any button to see its tooltip and shortcut.\n"
            "    Shift + Click / S         Split note at cursor (Shift+Click) or in half (S).\n"
            "    J / M / Q                 Join adjacent / Mute note / Quantize to snap.\n"
            "    Right-click note          Menu: Split, Extend, Shorten, Duplicate, Cut, Copy, Del.\n"
            "    Ctrl+X / C / V            Cut / Copy / Paste note.\n"
            "    + / - or Left / Right     Extend / Shorten selected note by snap step.\n"
            "    Alt + Wheel               Adjust velocity of note under cursor (+/-5, 1-127).\n"
            "    Delete / Backspace        Delete selected note.\n"
            "\n"
            "TRACKER EFFECT KEYS (PRESS TO APPLY, HOLD + WHEEL TO ADJUST)\n"
            "  1 / X   Extend              Slice count (0 = off, 1-6).\n"
            "  2       Vibrato             Speed (0-15), Depth (0-15).\n"
            "  3       Arpeggio            First semitone (0-15), Second semitone (0-15).\n"
            "  4       Roll                Repeats/line (1-15), Lines (1-15), Vol step %, Pitch, Gate %.\n"
            "  5       Delay               Ticks into the line (0-5).\n"
            "  6       Cut                 Ticks into the line (0-5).\n"
            "  7       Stretch             Amount (0-255), Window (0-5), Start %, Blur %, Mono %.\n"
            "  8       Retrigger           Every N ticks (0-15), Fade per hit (0-15).\n"
            "  9       Reverse             Backwards playback (0 = off, 1 = on).\n"
            "  U       Slide Up            Speed (0-255).\n"
            "  N       Slide Down          Speed (0-255).\n"
            "  T       Tremolo             Speed (0-15), Depth (0-15).\n"
            "  A       Volume Slide        Up per tick (0-15), Down per tick (0-15).\n"
            "  P       Pan                 0-255 (128 = centre).\n"
            "  O       Sample Offset       Start position (0-255).\n"
            "  W       Stretch Window      Window size (0-4).\n"
            "  L       Level               0-255 (255 = full).\n"
            "\n"
            "TRACKER MEMO BUTTONS\n"
            "  SMO (Solo Memo)             Save/recall per-cell solo state.\n"
            "  MMO (Mute Memo)             Save/recall per-cell mute state.\n"
            "\n"
            "THEMES, LIGHT/DARK MODE & BRIGHTNESS\n"
            "  8 colour themes apply across all pages, Mixer, SEQ, Piano Roll, and Audio panel:\n"
            "  Yellow, Blue, Red, Green, Orange, Chalk (#F1F2ED), Pink (#FCBAFF), Gum (#FFBFBF).\n"
            "  Sun/Moon button             Toggle Dark mode and Light mode (light gray with the\n"
            "                              active theme's undertone).\n"
            "  BG Brightness slider        Adjust background brightness (-50% to +50%) independently\n"
            "                              for Dark and Light modes. Double-click to reset.\n"
            "\n"
            "BAKE PAGE (OFFLINE EXPORT)\n"
            "  Formats                     WAV 16/24/32-bit float, AIFF 16/24-bit, FLAC 16/24-bit,\n"
            "                              Ogg Vorbis (64-500 kbps).\n"
            "  Sample Rate & Tail          44.1 / 48 / 88.2 / 96 kHz, plus 0-16 s tail.\n"
            "  Loudness (BS.1770-4/R128)   Streaming (-14 LUFS), Podcast (-16 LUFS), Club (-9 LUFS),\n"
            "                              Live broadcast (-23 LUFS), or Raw.\n"
            "  Peak Limiter & Dither       Look-ahead peak limiter keeps peaks under -1 dBFS.\n"
            "                              16-bit files automatically apply TPDF dither.\n"
            "  Metadata Tags               Title, Artist, Album, Genre, Year, Comment\n"
            "\n"
            "CORE INSTRUMENTS & NEW CORE EFFECTS (+ FX MENU)\n"
            "  CORE INSTRUMENTS (non-Master lanes, shown with * prefix & accent tint):\n"
            "    SliceScrambler            Built-in slice sampler & scrambler (Sampler).\n"
            "    Beat to MIDI              Onset & drum analyzer converting audio to MIDI.\n"
            "  CORE EFFECTS (Multi-Effects):\n"
            "    FluxRack                  Built-in multi-effects rack synced to live theme.\n"
            "    MixerCore                 Live audio patch bay: merges engine lanes and sends to any lane.\n"
            "\n"
            "PLASTICGEN & GENRE BRAINS (PG ICON - EXPERIMENTAL)\n"
            "  Live Analysis & Auto-Fix    4-band spectral split, RMS/peak/crest, correlation,\n"
            "                              K-weighted short-term LUFS, dynamic 250 Hz mud cut,\n"
            "                              and clickable APPLY buttons on suggestion cards.\n"
            "  Interactive Blueprint       Left-click cycles section type; right-click adds\n"
            "                              4 bars; Shift-click removes 4 bars.\n"
            "  Genre Brains (.pgbrain)     LOAD BRAIN loads a JSON genre model (spectral\n"
            "                              targets, arrangement, and per-role section rules).\n"
            "                              SAVE BRAIN exports the current project as .pgbrain.\n"
            "                              CLEAR BRAIN reverts to built-in genre rules.\n"
            "                              Starter brains are in PlasticGenBrains/.\n"
            "  Trainer Script (CLI)        Run tools/train_pgbrain.py on a folder of MIDI\n"
            "                              stems (.mid/.midi) and/or 16/24/32-bit PCM .wav\n"
            "                              files from any DAW to generate a .pgbrain file.\n"
            "                              (written to WAV, FLAC, and Ogg Vorbis).\n"
            "\n"
            "PREFERENCES TABS\n"
            "  AUDIO                       Select driver (incl. ASIO on Windows), device, sample\n"
            "                              rate, buffer size, SET AS DEFAULT, and GPU-accelerated\n"
            "                              OpenGL UI toggle.\n"
            "  MIDI                        Choose MIDI Clock In (slave) and Out (24 PPQN master).\n"
            "  PLUGINS                     Manage VST3 search folders and out-of-process scan.\n"
            "  MANUAL                      This reference guide.\n"
            "\n"
            "LATEST STUDIO UPDATES\n"
            "  Piano Roll Audition         Double-click, brush-paint, click, drag vertically,\n"
            "                              or press/slide the piano keys to audition notes\n"
            "                              instantly (MIDI Out fires immediately with zero\n"
            "                              audio-buffer wait).\n"
            "  MIDI File Drag-and-Drop     Drag .mid/.midi files from your OS or the Sample\n"
            "                              Browser onto MIDI/VST clips to replace notes, or\n"
            "                              onto empty lane space to create a new clip.\n"
            "  Sequences Controls          Click the I/O button on any sequence lane header\n"
            "                              for MIDI In/Out, channels, target lane, Audio In,\n"
            "                              and Monitor. Drag cells to move/swap (Ctrl/Cmd to\n"
            "                              copy). Active sequence MIDI cells send directly to\n"
            "                              external MIDI Out with latency compensation.\n"
            "  Rename & MIDI Memory        Right-click lanes, clips, sequence cells, or scenes\n"
            "                              to rename them. Lanes and cells remember their own\n"
            "                              MIDI settings across undo/redo and saved projects.\n"
            "  MechDRUM v2                 Clean headroom with soft-knee safety limiter, M/S\n"
            "                              mute and solo buttons on every channel, and 4 engine\n"
            "                              modes: TR-808, TR-909, TRX Clean, and MD Grit.\n"
            "  Audio Clip Edit Mode        Toggle EDIT to mark-select on the grid, press\n"
            "                              Ctrl+X to split, and right-click for Split, Join,\n"
            "                              Reverse, Pitch, Silence, Trim, and Beat Detection.\n"
            "  Core MIDI FX & VST MIDI     6 built-in MIDI FX (Arpeggiator, Chord Trigger,\n"
            "                              Transpose, Scale Quantize, Humanizer, Note Echo)\n"
            "                              plus automatic MIDI output routing from VST plugins.\n"
            "  Sub-Lane Sub-Mixer          Click any Tracker sub-lane (T1-T8) in Arranger to\n"
            "                              open the recessed Sub-Mixer drawer at the bottom.\n"
            "                              Each sub-lane supports its own full FX chain (Core\n"
            "                              FX/Instruments and VST3), fader, pan, ST/MO, M/S,\n"
            "                              and stereo green/yellow/red LED meter. Use OPEN\n"
            "                              TRACKER to jump to the Tracker editor anytime.\n"
            "  Bake Lane Stems             On the Bake page, choose Full Arrangement, All\n"
            "                              Individual Lanes, or Selected Lanes using the\n"
            "                              scrollable checklist (ALL / NONE) to export stems\n"
            "                              with full loudness, dither, and tag support.\n"
            "  Mixer & Track FX Polish     Rectangular FX slot buttons (4 visible rows),\n"
            "                              compact ST/M/S under the pan knob, full-height\n"
            "                              faders/meters, lane-matched strip colours, standard\n"
            "                              green/yellow/red LEDs, and unified Track FX faders.\n"
            "  Cell Merge / Replace        Drop a cell onto another cell in Arranger or\n"
            "                              Sequences to choose Merge (deduplicates shared\n"
            "                              notes, combines differences) or Replace. Duplicate\n"
            "                              (Shift+V / menu) overwrites overlapping clips.\n"
            "  MIDI/VST Cell Iterations    Use M (Main) + 1-4 tabs, CYCLE toggle, and cycle\n"
            "                              modes (M>1>2>3>4 or M>1>M>2>M>3>M>4) in Sequences\n"
            "                              (steps C / 1-4 / ALT), Arranger, and Piano Roll.\n"
            "                              Edited iterations persist independently with Undo.\n"
            "  Sub-Lane Copy / Paste       Click any Tracker sub-lane cell (T1-T8) inside a\n"
            "                              clip on Arranger and use Ctrl+C / Ctrl+V / Delete\n"
            "                              to copy/paste track patterns across cells or lanes.\n"
            "  Sequences Tracker Controls  Right-click an empty Tracker cell to place a\n"
            "                              pattern (Place Cell XX); double-click to open it\n"
            "                              in Tracker view. Empty Tracker lanes stay silent\n"
            "                              when playing from Sequences or Arranger.\n"
            "  PlasticGen & Brain v2       PlasticGen writes/preserves 1-4 cell iterations\n"
            "                              and cycle modes. .pgbrain v2 infers octaveLift,\n"
            "                              preDropMute, gainScale, sourceSlot, cycleMode,\n"
            "                              mood, measured dynamics, and arrangement stats.\n"
            "  Piano Roll & DustyDeck      Ctrl/Cmd+wheel zooms the Piano Roll horizontally\n"
            "                              at the cursor. DustyDeck buttons match Tracker's\n"
            "                              tactile beveled hardware buttons (also standalone).\n";
    }

    juce::Label headerLabel;
    juce::TextEditor manualText;
};

class PreferencesPanel final : public juce::Component
{
public:
    PreferencesPanel(studio::StudioEngine& engineToUse, bool gpuEnabled, std::function<void(bool)> onGpuToggled)
        : tabs(juce::TabbedButtonBar::TabsAtTop)
    {
        tabs.setColour(juce::TabbedComponent::backgroundColourId, panel);
        tabs.setColour(juce::TabbedComponent::outlineColourId, lineColour);
        tabs.addTab("AUDIO", panelRaised, new AudioPrefsTab(engineToUse, gpuEnabled, std::move(onGpuToggled)), true);
        tabs.addTab("MIDI", panelRaised, new MidiPrefsTab(engineToUse), true);
        tabs.addTab("SORTER", panelRaised, new SorterPrefsTab(engineToUse), true);
        tabs.addTab("MANUAL", panelRaised, new ManualPrefsTab(), true);
        addAndMakeVisible(tabs);
        setSize(680, 620);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override { tabs.setBounds(getLocalBounds()); }

private:
    juce::TabbedComponent tabs;
};

class CpuMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setCpuUsage(double fraction)
    {
        const float target = juce::jlimit(0.0f, 1.0f, static_cast<float>(fraction));
        smoothed = smoothed * 0.75f + target * 0.25f;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat().reduced(0.5f, 1.5f);
        g.setColour(panelRaised);
        g.fillRoundedRectangle(b, 3.0f);

        const float fillW = (b.getWidth() - 2.0f) * smoothed;
        if (fillW > 0.5f)
        {
            const juce::Colour col = smoothed > 0.85f ? juce::Colour(0xffe04f4f)
                                   : (smoothed > 0.60f ? juce::Colour(0xffe8a93c) : accent.withAlpha(0.75f));
            g.setColour(col);
            g.fillRoundedRectangle(b.getX() + 1.0f, b.getY() + 1.0f, fillW, b.getHeight() - 2.0f, 2.0f);
        }

        g.setColour(lineColour);
        g.drawRoundedRectangle(b, 3.0f, 1.0f);

        g.setColour(textColour);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText("CPU " + juce::String(juce::roundToInt(smoothed * 100.0f)) + "%",
                   getLocalBounds(), juce::Justification::centred, false);
    }

private:
    float smoothed = 0.0f;
};

class RamMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    void updateRamUsage()
    {
        double usedMb = 0.0;
#if JUCE_WINDOWS
        PROCESS_MEMORY_COUNTERS pmc {};
        if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
            usedMb = static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
#elif JUCE_MAC
        mach_task_basic_info info {};
        mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
        if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
            usedMb = static_cast<double>(info.resident_size) / (1024.0 * 1024.0);
#elif JUCE_LINUX
        if (FILE* f = std::fopen("/proc/self/statm", "r"))
        {
            long total = 0, rss = 0;
            if (std::fscanf(f, "%ld %ld", &total, &rss) == 2)
                usedMb = static_cast<double>(rss) * 4096.0 / (1024.0 * 1024.0);
            std::fclose(f);
        }
#endif
        mbUsed = usedMb;
        const float target = juce::jlimit(0.0f, 1.0f, static_cast<float>(usedMb / 4096.0));
        smoothed = smoothed * 0.75f + target * 0.25f;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat().reduced(0.5f, 1.5f);
        g.setColour(panelRaised);
        g.fillRoundedRectangle(b, 3.0f);

        const float fillW = (b.getWidth() - 2.0f) * smoothed;
        if (fillW > 0.5f)
        {
            const auto fillCol = smoothed > 0.85f ? juce::Colour(0xffe05252)
                               : (smoothed > 0.60f ? juce::Colour(0xffe8b447) : accent.interpolatedWith(juce::Colours::cyan, 0.35f));
            g.setColour(fillCol.withAlpha(0.75f));
            g.fillRoundedRectangle(b.getX() + 1.0f, b.getY() + 1.0f, fillW, b.getHeight() - 2.0f, 2.0f);
        }
        g.setColour(lineColour);
        g.drawRoundedRectangle(b, 3.0f, 1.0f);
        g.setColour(textColour);
        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        const juce::String txt = mbUsed >= 1024.0
            ? ("R " + juce::String(mbUsed / 1024.0, 1) + "G")
            : ("R " + juce::String(juce::roundToInt(mbUsed)) + "M");
        g.drawText(txt, getLocalBounds(), juce::Justification::centred, false);
    }

private:
    double mbUsed = 0.0;
    float smoothed = 0.0f;
};


class StartupOverlay final : public juce::Component
{
public:
    explicit StartupOverlay(studio::StudioEngine& eng)
        : engine(eng)
    {
        setWantsKeyboardFocus(true);
        setInterceptsMouseClicks(true, true);

        titleLabel.setText("FKSTRACKER STUDIO", juce::dontSendNotification);
        titleLabel.setFont(juce::Font(juce::FontOptions(20.0f, juce::Font::bold)));
        addAndMakeVisible(titleLabel);

        subtitleLabel.setText("Start a new session, reopen a recent project, or check audio settings", juce::dontSendNotification);
        subtitleLabel.setFont(juce::Font(juce::FontOptions(12.5f)));
        addAndMakeVisible(subtitleLabel);

        closeBtn.setButtonText("X");
        closeBtn.setTooltip("Dismiss startup window");
        closeBtn.onClick = [this]
        {
            if (onDismiss)
                onDismiss();
        };
        addAndMakeVisible(closeBtn);

        recentHeader.setText("RECENT PROJECTS", juce::dontSendNotification);
        recentHeader.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        addAndMakeVisible(recentHeader);

        recentViewport.setViewedComponent(&recentContent, false);
        recentViewport.setScrollBarsShown(true, false);
        addAndMakeVisible(recentViewport);

        demoHeader.setText("DEMO SONG PROJECT", juce::dontSendNotification);
        demoHeader.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        addAndMakeVisible(demoHeader);

        demoTitleLabel.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        addAndMakeVisible(demoTitleLabel);

        demoInfoLabel.setFont(juce::Font(juce::FontOptions(11.5f)));
        demoInfoLabel.setMinimumHorizontalScale(0.8f);
        addAndMakeVisible(demoInfoLabel);

        demoBtn.setButtonText("LOAD DEMO");
        demoBtn.onClick = [this]
        {
            const auto f = findBundledDemoFile();
            if (f.existsAsFile())
            {
                if (onLoadProject)
                    onLoadProject(f);
            }
            else
            {
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,
                    "Demo Song Not Bundled Yet",
                    "Place the demo .fks project and its samples in a 'Demo' folder next to the application (or inside Contents/Resources/Demo on macOS), and it will appear here automatically.");
            }
        };
        addAndMakeVisible(demoBtn);

        actionsHeader.setText("PROJECT", juce::dontSendNotification);
        actionsHeader.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        addAndMakeVisible(actionsHeader);

        newProjectBtn.setButtonText("NEW PROJECT");
        newProjectBtn.onClick = [this]
        {
            if (onNewProject)
                onNewProject();
        };
        addAndMakeVisible(newProjectBtn);

        loadProjectBtn.setButtonText("LOAD PROJECT...");
        loadProjectBtn.onClick = [this]
        {
            if (onOpenProject)
                onOpenProject();
        };
        addAndMakeVisible(loadProjectBtn);

        audioHeader.setText("AUDIO SETTINGS", juce::dontSendNotification);
        audioHeader.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        addAndMakeVisible(audioHeader);

        driverLabel.setText("DRIVER", juce::dontSendNotification);
        driverLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        addAndMakeVisible(driverLabel);

        deviceLabel.setText("OUTPUT DEVICE", juce::dontSendNotification);
        deviceLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        addAndMakeVisible(deviceLabel);

        rateLabel.setText("SAMPLE RATE", juce::dontSendNotification);
        rateLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        addAndMakeVisible(rateLabel);

        bufferLabel.setText("BUFFER SIZE", juce::dontSendNotification);
        bufferLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        addAndMakeVisible(bufferLabel);

        driverBox.onChange = [this] { applyDriverChange(); };
        deviceBox.onChange = [this] { applyDeviceChange(); };
        rateBox.onChange = [this] { applyRateChange(); };
        bufferBox.onChange = [this] { applyBufferChange(); };
        addAndMakeVisible(driverBox);
        addAndMakeVisible(deviceBox);
        addAndMakeVisible(rateBox);
        addAndMakeVisible(bufferBox);

        fullAudioBtn.setButtonText("ALL AUDIO PREFERENCES...");
        fullAudioBtn.onClick = [this]
        {
            if (onOpenAudioPrefs)
                onOpenAudioPrefs();
        };
        addAndMakeVisible(fullAudioBtn);

        applyTheme();
        refreshDemoStatus();
        refreshAudioControls();
        refreshRecentList();
    }

    std::function<void()> onDismiss;
    std::function<void()> onNewProject;
    std::function<void()> onOpenProject;
    std::function<void(const juce::File&)> onLoadProject;
    std::function<void()> onOpenAudioPrefs;

    void setBlurredBackground(const juce::Image& snapshot)
    {
        if (!snapshot.isValid() || snapshot.getWidth() < 8 || snapshot.getHeight() < 8)
        {
            blurredBg = juce::Image();
            return;
        }

        // Fast multi-step downscale blur (Gaussian-like, zero per-pixel CPU stalls).
        const int w1 = juce::jmax(2, snapshot.getWidth() / 4);
        const int h1 = juce::jmax(2, snapshot.getHeight() / 4);
        const int w2 = juce::jmax(2, snapshot.getWidth() / 12);
        const int h2 = juce::jmax(2, snapshot.getHeight() / 12);

        juce::Image pass1(juce::Image::ARGB, w1, h1, true);
        {
            juce::Graphics g1(pass1);
            g1.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            g1.drawImage(snapshot, 0, 0, w1, h1, 0, 0, snapshot.getWidth(), snapshot.getHeight());
        }

        juce::Image pass2(juce::Image::ARGB, w2, h2, true);
        {
            juce::Graphics g2(pass2);
            g2.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            g2.drawImage(pass1, 0, 0, w2, h2, 0, 0, w1, h1);
        }

        blurredBg = juce::Image(juce::Image::ARGB, w1, h1, true);
        {
            juce::Graphics g3(blurredBg);
            g3.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            g3.drawImage(pass2, 0, 0, w1, h1, 0, 0, w2, h2);
        }
        repaint();
    }

    static juce::File recentProjectsFile()
    {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("FKStrackerStudio")
            .getChildFile("recent_projects.xml");
    }

    static juce::Array<juce::File> loadRecentProjects()
    {
        juce::Array<juce::File> out;
        const auto file = recentProjectsFile();
        if (!file.existsAsFile())
            return out;
        if (const auto xml = juce::XmlDocument::parse(file))
        {
            for (auto* child : xml->getChildWithTagNameIterator("Project"))
            {
                const auto path = child->getStringAttribute("path").trim();
                if (path.isEmpty())
                    continue;
                juce::File f(path);
                if (!out.contains(f))
                    out.add(f);
            }
        }
        return out;
    }

    static void recordRecentProject(const juce::File& file)
    {
        if (file == juce::File())
            return;
        juce::Array<juce::File> list = loadRecentProjects();
        list.removeAllInstancesOf(file);
        list.insert(0, file);
        while (list.size() > 12)
            list.removeLast();

        juce::XmlElement root("RecentProjects");
        for (const auto& f : list)
        {
            auto* item = root.createNewChildElement("Project");
            item->setAttribute("path", f.getFullPathName());
        }
        const auto dest = recentProjectsFile();
        dest.getParentDirectory().createDirectory();
        root.writeTo(dest);
    }

    static juce::File findBundledDemoFile()
    {
        juce::Array<juce::File> searchDirs;
        const auto exeDir = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
        searchDirs.add(exeDir.getChildFile("Demo"));
       #if JUCE_MAC
        searchDirs.add(exeDir.getParentDirectory().getChildFile("Resources").getChildFile("Demo"));
       #endif
        searchDirs.add(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                           .getChildFile("FKStrackerStudio")
                           .getChildFile("Demo"));

        for (const auto& dir : searchDirs)
        {
            if (!dir.isDirectory())
                continue;
            const auto found = dir.findChildFiles(juce::File::findFiles, false, "*.fks");
            if (!found.isEmpty())
                return found.getFirst();
        }
        return {};
    }

    void refreshDemoStatus()
    {
        const auto demoFile = findBundledDemoFile();
        if (demoFile.existsAsFile())
        {
            demoTitleLabel.setText(demoFile.getFileNameWithoutExtension(), juce::dontSendNotification);
            demoInfoLabel.setText("Bundled demo project ready to load", juce::dontSendNotification);
            demoBtn.setButtonText("LOAD DEMO");
            demoBtn.setEnabled(true);
        }
        else
        {
            demoTitleLabel.setText("No demo package installed yet", juce::dontSendNotification);
            demoInfoLabel.setText("Ready for bundled demo .fks + samples pack", juce::dontSendNotification);
            demoBtn.setButtonText("DEMO INFO");
            demoBtn.setEnabled(true);
        }
    }

    void refreshRecentList()
    {
        recentButtons.clear();
        recentContent.removeAllChildren();
        const auto list = loadRecentProjects();

        const int rowH = 44;
        const int gap = 4;
        const int pad = 8;
        const int width = juce::jmax(180, recentViewport.getWidth() - (recentViewport.isVerticalScrollBarShown() ? 14 : 0));

        if (list.isEmpty())
        {
            auto* emptyLbl = new juce::Label("emptyRecent", "No recent projects yet. Open or save a .fks project to list it here.");
            emptyLbl->setJustificationType(juce::Justification::centred);
            emptyLbl->setFont(juce::Font(juce::FontOptions(12.0f)));
            emptyLbl->setColour(juce::Label::textColourId, dimText);
            emptyLbl->setBounds(12, 16, juce::jmax(160, width - 24), 48);
            recentContent.addAndMakeVisible(emptyLbl);
            emptyLabelOwned.reset(emptyLbl);
            recentContent.setSize(width, 84);
            return;
        }
        emptyLabelOwned.reset();

        int y = pad;
        for (const auto& f : list)
        {
            auto* row = new RecentRowButton(f, [this, f]
            {
                if (!f.existsAsFile())
                {
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                        "Project Not Found",
                        "This file could not be found:\n" + f.getFullPathName());
                    return;
                }
                if (onLoadProject)
                    onLoadProject(f);
            });
            row->setBounds(pad, y, juce::jmax(120, width - pad * 2), rowH);
            recentContent.addAndMakeVisible(row);
            recentButtons.add(row);
            y += rowH + gap;
        }
        recentContent.setSize(width, y + pad - gap);
    }

    void refreshAudioControls()
    {
        updatingAudio = true;
        driverBox.clear(juce::dontSendNotification);
        deviceBox.clear(juce::dontSendNotification);
        rateBox.clear(juce::dontSendNotification);
        bufferBox.clear(juce::dontSendNotification);

        const auto currentType = engine.deviceManager.getCurrentAudioDeviceType();
        const auto& types = engine.deviceManager.getAvailableDeviceTypes();
        int selectedTypeId = 0;
        for (int i = 0; i < types.size(); ++i)
        {
            if (types[i] == nullptr)
                continue;
            const auto name = types[i]->getTypeName();
            driverBox.addItem(name, i + 1);
            if (name == currentType)
                selectedTypeId = i + 1;
        }
        if (selectedTypeId > 0)
            driverBox.setSelectedId(selectedTypeId, juce::dontSendNotification);

        const auto setup = engine.deviceManager.getAudioDeviceSetup();
        if (auto* typeObj = engine.deviceManager.getCurrentDeviceTypeObject())
        {
            typeObj->scanForDevices();
            const auto outs = typeObj->getDeviceNames(false);
            int selDev = 0;
            for (int i = 0; i < outs.size(); ++i)
            {
                deviceBox.addItem(outs[i], i + 1);
                if (outs[i] == setup.outputDeviceName)
                    selDev = i + 1;
            }
            if (selDev > 0)
                deviceBox.setSelectedId(selDev, juce::dontSendNotification);
        }

        if (auto* dev = engine.deviceManager.getCurrentAudioDevice())
        {
            const auto rates = dev->getAvailableSampleRates();
            const double curRate = dev->getCurrentSampleRate();
            int selRate = 0;
            for (int i = 0; i < rates.size(); ++i)
            {
                const int hz = juce::roundToInt(rates[i]);
                rateBox.addItem(juce::String(hz) + " Hz", i + 1);
                if (std::abs(rates[i] - curRate) < 1.0)
                    selRate = i + 1;
            }
            if (selRate > 0)
                rateBox.setSelectedId(selRate, juce::dontSendNotification);

            const auto sizes = dev->getAvailableBufferSizes();
            const int curBuf = dev->getCurrentBufferSizeSamples();
            int selBuf = 0;
            for (int i = 0; i < sizes.size(); ++i)
            {
                const double ms = curRate > 0.0 ? (1000.0 * static_cast<double>(sizes[i]) / curRate) : 0.0;
                bufferBox.addItem(juce::String(sizes[i]) + " smp (" + juce::String(ms, 1) + " ms)", i + 1);
                if (sizes[i] == curBuf)
                    selBuf = i + 1;
            }
            if (selBuf > 0)
                bufferBox.setSelectedId(selBuf, juce::dontSendNotification);
        }
        else
        {
            rateBox.addItem("No active device", 1);
            rateBox.setSelectedId(1, juce::dontSendNotification);
            bufferBox.addItem("No active device", 1);
            bufferBox.setSelectedId(1, juce::dontSendNotification);
        }

        updatingAudio = false;
    }

    void applyTheme()
    {
        titleLabel.setColour(juce::Label::textColourId, textColour);
        subtitleLabel.setColour(juce::Label::textColourId, dimText);
        recentHeader.setColour(juce::Label::textColourId, dimText);
        demoHeader.setColour(juce::Label::textColourId, dimText);
        demoTitleLabel.setColour(juce::Label::textColourId, textColour);
        demoInfoLabel.setColour(juce::Label::textColourId, dimText);
        actionsHeader.setColour(juce::Label::textColourId, dimText);
        audioHeader.setColour(juce::Label::textColourId, dimText);
        driverLabel.setColour(juce::Label::textColourId, dimText);
        deviceLabel.setColour(juce::Label::textColourId, dimText);
        rateLabel.setColour(juce::Label::textColourId, dimText);
        bufferLabel.setColour(juce::Label::textColourId, dimText);

        newProjectBtn.setColour(juce::TextButton::buttonColourId, accent);
        newProjectBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::black);

        for (auto* b : { &loadProjectBtn, &demoBtn, &fullAudioBtn, &closeBtn })
        {
            b->setColour(juce::TextButton::buttonColourId, panelRaised);
            b->setColour(juce::TextButton::textColourOffId, textColour);
        }

        for (auto* box : { &driverBox, &deviceBox, &rateBox, &bufferBox })
        {
            box->setColour(juce::ComboBox::backgroundColourId, background);
            box->setColour(juce::ComboBox::textColourId, textColour);
            box->setColour(juce::ComboBox::outlineColourId, lineColour);
            box->setColour(juce::ComboBox::arrowColourId, accent);
            box->setColour(juce::PopupMenu::backgroundColourId, panel);
            box->setColour(juce::PopupMenu::textColourId, textColour);
            box->setColour(juce::PopupMenu::highlightedBackgroundColourId, panelRaised.interpolatedWith(accent, 0.30f));
        }

        if (emptyLabelOwned != nullptr)
            emptyLabelOwned->setColour(juce::Label::textColourId, dimText);
        for (auto* r : recentButtons)
            r->repaint();
        repaint();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            if (onDismiss)
                onDismiss();
            return true;
        }
        return false;
    }

    void paint(juce::Graphics& g) override
    {
        if (blurredBg.isValid())
        {
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            g.drawImage(blurredBg, getLocalBounds().toFloat());
            g.setColour(background.withAlpha(0.58f));
            g.fillAll();
        }
        else
        {
            g.setColour(background.withAlpha(0.84f));
            g.fillAll();
        }

        // Centered Bake-tab-style foreground card
        const auto card = getCardBounds().toFloat();
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(card.translated(0.0f, 8.0f).expanded(2.0f), 8.0f);

        g.setColour(panel);
        g.fillRoundedRectangle(card, 6.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(card, 6.0f, 1.0f);

        // Subtle framed boxes matching BakeView
        auto drawBox = [&](juce::Rectangle<int> r)
        {
            if (r.isEmpty())
                return;
            g.setColour(panelRaised);
            g.fillRoundedRectangle(r.toFloat(), 4.0f);
            g.setColour(lineColour);
            g.drawRoundedRectangle(r.toFloat(), 4.0f, 1.0f);
        };

        drawBox(recentBoxBounds);
        drawBox(demoBoxBounds);
        drawBox(audioBoxBounds);
    }

    void resized() override
    {
        auto card = getCardBounds().reduced(26, 22);

        auto header = card.removeFromTop(46);
        closeBtn.setBounds(header.removeFromRight(30).withSizeKeepingCentre(30, 26));
        header.removeFromRight(10);
        titleLabel.setBounds(header.removeFromTop(24));
        subtitleLabel.setBounds(header.removeFromTop(18));
        card.removeFromTop(16);

        const int gap = 24;
        const int rightW = juce::jlimit(270, 340, (card.getWidth() - gap) * 40 / 100);
        auto right = card.removeFromRight(rightW);
        card.removeFromRight(gap);
        auto left = card;

        // Left column: Recent Projects + Demo Song box
        recentHeader.setBounds(left.removeFromTop(16));
        left.removeFromTop(6);
        demoBoxBounds = left.removeFromBottom(86);
        left.removeFromBottom(14);
        demoHeader.setBounds(left.removeFromBottom(16));
        left.removeFromBottom(6);
        recentBoxBounds = left;
        recentViewport.setBounds(recentBoxBounds.reduced(2));

        auto demoInner = demoBoxBounds.reduced(14, 12);
        demoBtn.setBounds(demoInner.removeFromRight(116).withSizeKeepingCentre(116, 30));
        demoInner.removeFromRight(12);
        demoTitleLabel.setBounds(demoInner.removeFromTop(22));
        demoInner.removeFromTop(2);
        demoInfoLabel.setBounds(demoInner);

        // Right column: Primary actions + Major Audio Settings box
        actionsHeader.setBounds(right.removeFromTop(16));
        right.removeFromTop(6);
        auto btnRow = right.removeFromTop(38);
        const int half = (btnRow.getWidth() - 10) / 2;
        newProjectBtn.setBounds(btnRow.removeFromLeft(half));
        btnRow.removeFromLeft(10);
        loadProjectBtn.setBounds(btnRow);
        right.removeFromTop(20);

        audioHeader.setBounds(right.removeFromTop(16));
        right.removeFromTop(6);
        audioBoxBounds = right;

        auto audioInner = audioBoxBounds.reduced(14, 14);
        fullAudioBtn.setBounds(audioInner.removeFromBottom(30));
        audioInner.removeFromBottom(10);

        auto placeField = [&](juce::Label& lbl, juce::ComboBox& box)
        {
            if (audioInner.getHeight() < 46)
                return;
            lbl.setBounds(audioInner.removeFromTop(15));
            audioInner.removeFromTop(2);
            box.setBounds(audioInner.removeFromTop(26));
            audioInner.removeFromTop(10);
        };
        placeField(driverLabel, driverBox);
        placeField(deviceLabel, deviceBox);
        placeField(rateLabel, rateBox);
        placeField(bufferLabel, bufferBox);

        refreshRecentList();
    }

private:
    class RecentRowButton final : public juce::Button
    {
    public:
        RecentRowButton(const juce::File& f, std::function<void()> onPick)
            : juce::Button(f.getFileNameWithoutExtension()), file(f), callback(std::move(onPick))
        {
            setMouseCursor(juce::MouseCursor::PointingHandCursor);
            onClick = [this]
            {
                if (callback)
                    callback();
            };
        }

        void paintButton(juce::Graphics& g, bool isHovered, bool isDown) override
        {
            const auto r = getLocalBounds().toFloat();
            const bool exists = file.existsAsFile();
            auto bg = background.interpolatedWith(panelRaised, 0.55f);
            if (isDown)
                bg = panelRaised.interpolatedWith(accent, 0.25f);
            else if (isHovered)
                bg = panelRaised.interpolatedWith(accent, 0.14f);

            g.setColour(bg);
            g.fillRoundedRectangle(r, 4.0f);
            g.setColour(isHovered ? accent.withAlpha(0.75f) : lineColour);
            g.drawRoundedRectangle(r, 4.0f, 1.0f);

            auto inner = getLocalBounds().reduced(10, 4);
            auto rightBadge = inner.removeFromRight(exists ? 52 : 66);
            g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
            g.setColour(exists ? dimText : juce::Colour(0xffe07a5f));
            g.drawText(exists ? ".fks" : "MISSING", rightBadge, juce::Justification::centredRight, false);

            g.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
            g.setColour(exists ? textColour : dimText);
            g.drawText(file.getFileNameWithoutExtension(), inner.removeFromTop(19), juce::Justification::centredLeft, true);

            g.setFont(juce::Font(juce::FontOptions(10.5f)));
            g.setColour(dimText);
            g.drawText(file.getParentDirectory().getFullPathName(), inner, juce::Justification::centredLeft, true);
        }

    private:
        juce::File file;
        std::function<void()> callback;
    };

    juce::Rectangle<int> getCardBounds() const
    {
        auto area = getLocalBounds().reduced(24);
        const int cardW = juce::jmin(920, area.getWidth());
        const int cardH = juce::jmin(560, area.getHeight());
        return area.withSizeKeepingCentre(cardW, cardH);
    }

    void applyDriverChange()
    {
        if (updatingAudio)
            return;
        const auto name = driverBox.getText();
        if (name.isEmpty())
            return;
        engine.deviceManager.setCurrentAudioDeviceType(name, true);
        refreshAudioControls();
    }

    void applyDeviceChange()
    {
        if (updatingAudio)
            return;
        const auto devName = deviceBox.getText();
        if (devName.isEmpty())
            return;
        auto setup = engine.deviceManager.getAudioDeviceSetup();
        setup.outputDeviceName = devName;
        engine.deviceManager.setAudioDeviceSetup(setup, true);
        refreshAudioControls();
    }

    void applyRateChange()
    {
        if (updatingAudio)
            return;
        auto* dev = engine.deviceManager.getCurrentAudioDevice();
        const int idx = rateBox.getSelectedId() - 1;
        if (dev == nullptr || idx < 0)
            return;
        const auto rates = dev->getAvailableSampleRates();
        if (idx >= rates.size())
            return;
        auto setup = engine.deviceManager.getAudioDeviceSetup();
        setup.sampleRate = rates[idx];
        engine.deviceManager.setAudioDeviceSetup(setup, true);
        refreshAudioControls();
    }

    void applyBufferChange()
    {
        if (updatingAudio)
            return;
        auto* dev = engine.deviceManager.getCurrentAudioDevice();
        const int idx = bufferBox.getSelectedId() - 1;
        if (dev == nullptr || idx < 0)
            return;
        const auto sizes = dev->getAvailableBufferSizes();
        if (idx >= sizes.size())
            return;
        auto setup = engine.deviceManager.getAudioDeviceSetup();
        setup.bufferSize = sizes[idx];
        engine.deviceManager.setAudioDeviceSetup(setup, true);
        refreshAudioControls();
    }

    studio::StudioEngine& engine;
    juce::Image blurredBg;
    bool updatingAudio = false;

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::TextButton closeBtn;

    juce::Label recentHeader;
    juce::Viewport recentViewport;
    juce::Component recentContent;
    juce::OwnedArray<RecentRowButton> recentButtons;
    std::unique_ptr<juce::Label> emptyLabelOwned;

    juce::Label demoHeader;
    juce::Label demoTitleLabel;
    juce::Label demoInfoLabel;
    juce::TextButton demoBtn;

    juce::Label actionsHeader;
    juce::TextButton newProjectBtn;
    juce::TextButton loadProjectBtn;

    juce::Label audioHeader;
    juce::Label driverLabel;
    juce::Label deviceLabel;
    juce::Label rateLabel;
    juce::Label bufferLabel;
    juce::ComboBox driverBox;
    juce::ComboBox deviceBox;
    juce::ComboBox rateBox;
    juce::ComboBox bufferBox;
    juce::TextButton fullAudioBtn;

    juce::Rectangle<int> recentBoxBounds;
    juce::Rectangle<int> demoBoxBounds;
    juce::Rectangle<int> audioBoxBounds;
};


class UnsavedChangesOverlay final : public juce::Component
{
public:
    UnsavedChangesOverlay()
    {
        setWantsKeyboardFocus(true);
        setInterceptsMouseClicks(true, true);

        saveBtn.setButtonText("Save");
        saveBtn.onClick = [this] { finish(1); };
        addAndMakeVisible(saveBtn);

        dontSaveBtn.setButtonText("Don't Save");
        dontSaveBtn.onClick = [this] { finish(2); };
        addAndMakeVisible(dontSaveBtn);

        cancelBtn.setButtonText("Cancel");
        cancelBtn.onClick = [this] { finish(0); };
        addAndMakeVisible(cancelBtn);

        applyTheme();
    }

    std::function<void(int)> onResult;

    void applyTheme()
    {
        saveBtn.setColour(juce::TextButton::buttonColourId, accent);
        saveBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::black);

        for (auto* b : { &dontSaveBtn, &cancelBtn })
        {
            b->setColour(juce::TextButton::buttonColourId, panelRaised);
            b->setColour(juce::TextButton::textColourOffId, textColour);
        }
        repaint();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            finish(0);
            return true;
        }
        if (key == juce::KeyPress::returnKey)
        {
            finish(1);
            return true;
        }
        return false;
    }

    void paint(juce::Graphics& g) override
    {
        g.setColour(background.withAlpha(0.72f));
        g.fillAll();

        const auto card = getCardBounds().toFloat();
        g.setColour(juce::Colours::black.withAlpha(0.50f));
        g.fillRoundedRectangle(card.translated(0.0f, 6.0f).expanded(1.0f), 8.0f);

        g.setColour(panel);
        g.fillRoundedRectangle(card, 6.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(card, 6.0f, 1.0f);

        auto inner = getCardBounds().reduced(24, 22);
        auto top = inner.removeFromTop(52);

        // Compact accent "?" badge matching the active theme
        const auto badge = top.removeFromLeft(36).withSizeKeepingCentre(34, 34).toFloat();
        g.setColour(accent.withAlpha(0.18f));
        g.fillRoundedRectangle(badge, 6.0f);
        g.setColour(accent.withAlpha(0.70f));
        g.drawRoundedRectangle(badge, 6.0f, 1.0f);
        g.setFont(juce::Font(juce::FontOptions(18.0f, juce::Font::bold)));
        g.setColour(accent);
        g.drawText("?", badge, juce::Justification::centred, false);

        top.removeFromLeft(14);
        g.setFont(juce::Font(juce::FontOptions(16.0f, juce::Font::bold)));
        g.setColour(textColour);
        g.drawText("Unsaved Changes", top.removeFromTop(24), juce::Justification::centredLeft, false);

        g.setFont(juce::Font(juce::FontOptions(12.5f)));
        g.setColour(dimText);
        g.drawText("You have unsaved changes. Do you want to save before closing?",
                   top, juce::Justification::centredLeft, false);
    }

    void resized() override
    {
        auto inner = getCardBounds().reduced(24, 22);
        auto btnRow = inner.removeFromBottom(32);
        cancelBtn.setBounds(btnRow.removeFromRight(92));
        btnRow.removeFromRight(8);
        dontSaveBtn.setBounds(btnRow.removeFromRight(106));
        btnRow.removeFromRight(8);
        saveBtn.setBounds(btnRow.removeFromRight(92));
    }

private:
    juce::Rectangle<int> getCardBounds() const
    {
        const int w = juce::jmin(480, juce::jmax(320, getWidth() - 48));
        const int h = 152;
        return getLocalBounds().withSizeKeepingCentre(w, h);
    }

    void finish(int code)
    {
        setVisible(false);
        if (onResult)
            onResult(code);
    }

    juce::TextButton saveBtn;
    juce::TextButton dontSaveBtn;
    juce::TextButton cancelBtn;
};

class StudioMainComponent final : public juce::Component,
                                  public juce::DragAndDropContainer,
                                  private juce::Timer
{
public:
    StudioMainComponent()
        : arranger(engine), sequencesView(engine), mixer(engine), pianoRoll(engine), audioClipPanel(engine), automationPanel(engine), sampleBrowserPanel(engine), bakeView(engine), plasticGenView(engine), dustyDeckView(engine)
    {
        loadSavedColourTheme();
        setSize(1320, 960);

        if (engine.getNumLanes() == 0)
            engine.addLane();

        engine.onBeforeLanesReset = [this]
        {
            trackerViewport.setViewedComponent(nullptr, false);
            trackerEditor.reset();
            showingPianoRoll = false;
            showingAudioControls = false;
            pianoRoll.setVisible(false);
            audioClipPanel.setVisible(false);
        };
        engine.onLanesChanged = [this] { refreshLanes(); automationPanel.refreshParameterList(); };
        engine.onAutomationChanged = [this] { automationPanel.refreshLaneList(); };

        trackerBtn.setTooltip("Tracker");
        arrangerBtn.setTooltip("Arranger");
        seqBtn.setTooltip("Sequences (SEQ)");
        mixerBtn.setTooltip("Mixer");
        bakeBtn.setTooltip("Bake / Export");
        arrangerBtn.setRadioGroupId(1);
        seqBtn.setRadioGroupId(1);
        trackerBtn.setRadioGroupId(1);
        bakeBtn.setRadioGroupId(1);
        plasticGenBtn.setRadioGroupId(1);
        plasticGenBtn.setClickingTogglesState(true);
        plasticGenBtn.setTooltip("PlasticGen");
        dustyDeckBtn.setRadioGroupId(1);
        dustyDeckBtn.setClickingTogglesState(true);
        dustyDeckBtn.setTooltip("DustyDeck (4-Deck DJ Controller)");
        trackerBtn.setToggleState(true, juce::dontSendNotification);
        arrangerBtn.onClick = [this] { showPage(ActivePage::arranger); };
        seqBtn.onClick      = [this] { showPage(ActivePage::sequences); };
        trackerBtn.onClick  = [this] { showPage(ActivePage::tracker); };
        bakeBtn.onClick     = [this] { showPage(ActivePage::bake); };
        plasticGenBtn.onClick = [this] { showPage(ActivePage::plasticgen); };
        dustyDeckBtn.onClick  = [this] { showPage(ActivePage::dustydeck); };
        plasticGenView.onArrangementComposed = [this]
        {
            refreshLanes();
            automationPanel.refreshParameterList();
            automationPanel.refreshLaneList();
            showPage(ActivePage::arranger);
            if (engine.getPlasticGen().getIntensity() > 50)
            {
                showingAutomation = true;
                showingPianoRoll = false;
                showingAudioControls = false;
                showingMixer = false;
                syncBottomDocks();
                resized();
            }
        };

        mixerBtn.setToggleState(showingMixer, juce::dontSendNotification);
        mixerBtn.onClick = [this]
        {
            showingMixer = mixerBtn.getToggleState();
            if (showingMixer)
            {
                showingPianoRoll = false;
                showingAudioControls = false;
                showingAutomation = false;
                pianoRoll.setVisible(false);
                audioClipPanel.setVisible(false);
                automationPanel.setVisible(false);
                autoBtn.setToggleState(false, juce::dontSendNotification);
            }
            syncBottomDocks();
            resized();
        };

        autoBtn.setTooltip("Automation");
        autoBtn.onClick = [this]
        {
            showingAutomation = autoBtn.getToggleState();
            if (showingAutomation)
            {
                showingPianoRoll = false;
                showingAudioControls = false;
                showingMixer = false;
                mixerBtn.setToggleState(false, juce::dontSendNotification);
                pianoRoll.setVisible(false);
                audioClipPanel.setVisible(false);
                automationPanel.refreshParameterList();
                automationPanel.refreshLaneList();
            }
            syncBottomDocks();
            resized();
        };

        samplesBtn.setTooltip("Sample Browser (right dock)");
        samplesBtn.onClick = [this]
        {
            showingSamples = samplesBtn.getToggleState();
            if (showingSamples)
                sampleBrowserPanel.refreshFromSettings();
            syncBottomDocks();
            resized();
        };

        sampleBrowserPanel.onClose = [this]
        {
            showingSamples = false;
            samplesBtn.setToggleState(false, juce::dontSendNotification);
            syncBottomDocks();
            resized();
        };
        sampleBrowserPanel.onSampleActivated = [this](const juce::File& file)
        {
            const int laneIdx = juce::jmax(0, laneBox.getSelectedId() - 1);
            if (auto* lane = engine.getLane(laneIdx); lane != nullptr && lane->type == studio::LaneType::audio)
            {
                const int startBeat = juce::jmax(0, static_cast<int>(std::floor(engine.getPositionBeats())));
                if (engine.loadAudioClip(laneIdx, startBeat, file))
                    arranger.lanesChanged();
            }
        };
        addChildComponent(sampleBrowserPanel);

        recBtn.setTooltip("Arm record");
        recBtn.onClick = [this]
        {
            engine.setRecordArmed(recBtn.getToggleState());
        };

        recAutoBtn.setTooltip("Record automation");
        recAutoBtn.onClick = [this]
        {
            engine.setAutoRecordOnly(recAutoBtn.getToggleState());
            automationPanel.syncRecordOnlyButton();
        };

        loopBtn.setTooltip("Loop");
        loopBtn.onClick = [this]
        {
            engine.setLoopEnabled(loopBtn.getToggleState());
            arranger.repaint();
        };

        metronomeBtn.setToggleState(engine.isMetronomeEnabled(), juce::dontSendNotification);
        metronomeBtn.setTooltip("Metronome (click to toggle and choose beat / time signature)");
        metronomeBtn.onClick = [this]
        {
            // Keep visual toggle synced to engine until user chooses from menu
            metronomeBtn.setToggleState(engine.isMetronomeEnabled(), juce::dontSendNotification);
            juce::PopupMenu menu;
            const bool isOn = engine.isMetronomeEnabled();
            menu.addItem(1, isOn ? "Metronome: ON (Click to Mute)" : "Metronome: OFF (Click to Enable)", true, isOn);
            menu.addSeparator();
            menu.addSectionHeader("Click Beat");
            const int curDiv = engine.getMetronomeDiv();
            menu.addItem(10, "1/1", true, curDiv == 0);
            menu.addItem(11, "1/4", true, curDiv == 1);
            menu.addItem(12, "1/8", true, curDiv == 2);
            menu.addItem(13, "1/16", true, curDiv == 4);
            menu.addSeparator();
            menu.addSectionHeader("Time Signature");
            const int curSig = engine.getTimeSignatureIndex();
            for (size_t i = 0; i < commonTimeSignatures.size(); ++i)
                menu.addItem(100 + static_cast<int>(i), commonTimeSignatures[i].label, true, static_cast<int>(i) == curSig);

            juce::Component::SafePointer<StudioMainComponent> safe(this);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&metronomeBtn),
                               [safe](int result)
            {
                if (safe == nullptr || result <= 0)
                    return;
                if (result == 1)
                {
                    const bool next = !safe->engine.isMetronomeEnabled();
                    safe->engine.setMetronomeEnabled(next);
                    safe->metronomeBtn.setToggleState(next, juce::dontSendNotification);
                }
                else if (result >= 10 && result <= 13)
                {
                    static constexpr int divMap[4] = { 0, 1, 2, 4 };
                    safe->engine.setMetronomeDiv(divMap[result - 10]);
                }
                else if (result >= 100 && result < 100 + static_cast<int>(commonTimeSignatures.size()))
                {
                    safe->engine.setTimeSignatureIndex(result - 100);
                    safe->arranger.lanesChanged();
                    safe->pianoRoll.repaint();
                }
            });
        };

        metronomeDivBox.addItem("1/1", 1);
        metronomeDivBox.addItem("1/4", 2);
        metronomeDivBox.addItem("1/8", 3);
        metronomeDivBox.addItem("1/16", 4);
        const int curDiv = engine.getMetronomeDiv();
        metronomeDivBox.setSelectedId(curDiv == 0 ? 1 : (curDiv == 2 ? 3 : (curDiv == 4 ? 4 : 2)),
                                       juce::dontSendNotification);
        metronomeDivBox.setTooltip("Metronome click time");
        metronomeDivBox.onChange = [this]
        {
            static constexpr int divMap[4] = { 0, 1, 2, 4 };
            const int idx = juce::jlimit(0, 3, metronomeDivBox.getSelectedId() - 1);
            engine.setMetronomeDiv(divMap[idx]);
        };

        playBtn.setTooltip("Play / Stop (Space)");
        playBtn.onClick = [this]
        {
            if (engine.isPlaying())
                engine.stop();
            else
                engine.play();
        };

        rewindBtn.setTooltip("Rewind (Numpad .)");
        newBtn.setTooltip("New project");
        openBtn.setTooltip("Open project");
        saveBtn.setTooltip("Save project (Ctrl+S)");
        saveAsBtn.setTooltip("Save project as (Ctrl+Shift+S)");
        packSaveBtn.setTooltip("Pack and Save project with all audio & MIDI files into a portable folder");
        audioBtn.setTooltip("Preferences");
        rewindBtn.onClick = [this] { engine.setPositionBeats(0.0); };

        tempoSlider.setRange(20.0, 300.0, 0.1);
        tempoSlider.setValue(engine.getTempo(), juce::dontSendNotification);
        tempoSlider.setTextValueSuffix(" BPM");
        tempoSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 68, 24);
        tempoSlider.onValueChange = [this] { engine.setTempo(tempoSlider.getValue()); };

        posLabel.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        posLabel.setJustificationType(juce::Justification::centred);

        timeLabel.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 11.5f, juce::Font::bold)));
        timeLabel.setJustificationType(juce::Justification::centred);
        timeLabel.setTooltip("Playhead time / Arrangement duration");

        for (size_t i = 0; i < commonTimeSignatures.size(); ++i)
            timeSigBox.addItem(commonTimeSignatures[i].label, static_cast<int>(i) + 1);
        timeSigBox.setSelectedId(engine.getTimeSignatureIndex() + 1, juce::dontSendNotification);
        timeSigBox.setTooltip("Time signature");
        timeSigBox.onChange = [this]
        {
            const int idx = juce::jmax(0, timeSigBox.getSelectedId() - 1);
            engine.setTimeSignatureIndex(idx);
            arranger.lanesChanged();
            pianoRoll.repaint();
        };

        laneBox.onChange = [this]
        {
            const int idx = laneBox.getSelectedId() - 1;
            if (idx >= 0 && idx != currentLane)
                openLane(idx, -1);
        };

        cpuMeter.setTooltip("CPU usage");
        ramMeter.setTooltip("RAM usage (app)");
        newBtn.onClick    = [this] { currentProjectFile = juce::File(); engine.newProject(); updateWindowTitle(); };
        openBtn.onClick   = [this] { openProject(); };
        saveBtn.onClick   = [this] { saveProject(); };
        saveAsBtn.onClick = [this] { saveProjectAs(); };
        packSaveBtn.onClick = [this] { packAndSaveProject(); };
        audioBtn.onClick = [this] { openAudioSettings(); };

        onTopBtn.setToggleState(false, juce::dontSendNotification);
        onTopBtn.setTooltip("Keep window on top");
        engine.setGlobalKeyHandler([this](const juce::KeyPress& key) { return keyPressed(key); });

        onTopBtn.onClick = [this]
        {
            const bool dawOnTop = onTopBtn.getToggleState();
            if (auto* top = findParentComponentOfClass<juce::DocumentWindow>())
                top->setAlwaysOnTop(dawOnTop);
            const bool wantPluginsOnTop = dawOnTop || juce::Process::isForegroundProcess();
            lastPluginsOnTop = wantPluginsOnTop;
            engine.setPluginsAlwaysOnTop(wantPluginsOnTop);
        };

        for (size_t i = 0; i < colourThemes.size(); ++i)
            themeBox.addItem(colourThemes[i].name, static_cast<int>(i) + 1);
        themeBox.setSelectedId(currentColourTheme + 1, juce::dontSendNotification);
        themeBox.onChange = [this]
        {
            applyColourTheme(themeBox.getSelectedId() - 1);
            refreshAllThemeColours();
        };

        if (currentColourTheme >= 0 && currentColourTheme < static_cast<int>(colourThemes.size()))
            themeMenuBtn.setButtonText(juce::String(colourThemes[static_cast<size_t>(currentColourTheme)].name) + " v");
        else
            themeMenuBtn.setButtonText("Theme v");
        themeMenuBtn.setTooltip("Choose theme colour and background brightness");
        themeMenuBtn.onClick = [this]
        {
            juce::PopupMenu menu;
            menu.addSectionHeader("Theme Colour");
            for (size_t i = 0; i < colourThemes.size(); ++i)
                menu.addItem(static_cast<int>(i) + 1, colourThemes[i].name, true, static_cast<int>(i) == currentColourTheme);
            menu.addSeparator();
            menu.addSectionHeader("Background Brightness");

            struct BrightRow final : public juce::PopupMenu::CustomComponent
            {
                juce::Slider slider;
                std::function<void(double)> onChanged;
                explicit BrightRow(double initialVal, std::function<void(double)> cb)
                    : juce::PopupMenu::CustomComponent(false), onChanged(std::move(cb))
                {
                    slider.setSliderStyle(juce::Slider::LinearHorizontal);
                    slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 18);
                    slider.setRange(-50.0, 50.0, 1.0);
                    slider.setTextValueSuffix("%");
                    slider.setDoubleClickReturnValue(true, 0.0);
                    slider.setValue(initialVal, juce::dontSendNotification);
                    slider.onValueChange = [this]
                    {
                        if (onChanged)
                            onChanged(slider.getValue());
                    };
                    addAndMakeVisible(slider);
                }
                void getIdealSize(int& w, int& h) override { w = 186; h = 28; }
                void resized() override { slider.setBounds(getLocalBounds().reduced(8, 3)); }
            };

            juce::Component::SafePointer<StudioMainComponent> safe(this);
            menu.addCustomItem(999, std::make_unique<BrightRow>(
                static_cast<double>(juce::roundToInt(getCurrentBgBrightness() * 100.0f)),
                [safe](double v)
                {
                    if (safe == nullptr)
                        return;
                    safe->bgSlider.setValue(v, juce::dontSendNotification);
                    setCurrentBgBrightness(static_cast<float>(v) / 100.0f);
                    safe->refreshAllThemeColours();
                }));

            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&themeMenuBtn),
                               [safe](int result)
            {
                if (safe == nullptr || result <= 0 || result > static_cast<int>(colourThemes.size()))
                    return;
                safe->themeBox.setSelectedId(result, juce::dontSendNotification);
                applyColourTheme(result - 1);
                safe->themeMenuBtn.setButtonText(juce::String(colourThemes[static_cast<size_t>(result - 1)].name) + " v");
                safe->refreshAllThemeColours();
            });
        };

        modeBtn.setToggleState(lightMode, juce::dontSendNotification);
        modeBtn.setTooltip("Dark / Light mode");
        modeBtn.onClick = [this]
        {
            setLightMode(modeBtn.getToggleState());
            bgSlider.setValue(juce::roundToInt(getCurrentBgBrightness() * 100.0f), juce::dontSendNotification);
            refreshAllThemeColours();
        };

        bgSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        bgSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        bgSlider.setRange(-50.0, 50.0, 1.0);
        bgSlider.setDoubleClickReturnValue(true, 0.0);
        bgSlider.setValue(juce::roundToInt(getCurrentBgBrightness() * 100.0f), juce::dontSendNotification);
        bgSlider.setTooltip("Background brightness");
        bgSlider.onValueChange = [this]
        {
            setCurrentBgBrightness(static_cast<float>(bgSlider.getValue()) / 100.0f);
            refreshAllThemeColours();
        };

        scaleBox.addItem("AUTO", 1);
        scaleBox.addItem("65%", 2);
        scaleBox.addItem("75%", 3);
        scaleBox.addItem("85%", 4);
        scaleBox.addItem("100%", 5);
        scaleBox.addItem("115%", 6);
        scaleBox.addItem("125%", 7);
        scaleBox.addItem("150%", 8);
        scaleBox.setTooltip("UI scale");
        scaleBox.setSelectedId(1, juce::dontSendNotification);
        scaleBox.onChange = [this] { applyStudioScale(scaleBox.getSelectedId()); };
        addAndMakeVisible(scaleBox);
        undoBtn.setTooltip("Undo (Ctrl+Z)");
        redoBtn.setTooltip("Redo (Ctrl+Y)");
        undoBtn.onClick = [this] { performUndo(); };
        redoBtn.onClick = [this] { performRedo(); };
        addAndMakeVisible(undoBtn);
        addAndMakeVisible(redoBtn);
        applyStudioScale(1);

        for (auto* c : std::initializer_list<juce::Component*> {
                 &arrangerBtn, &seqBtn, &trackerBtn, &bakeBtn, &mixerBtn, &autoBtn, &samplesBtn, &laneBox, &rewindBtn, &playBtn, &recBtn, &recAutoBtn, &loopBtn, &metronomeBtn, &posLabel, &timeLabel,
                 &tempoSlider, &cpuMeter, &ramMeter, &newBtn, &openBtn, &saveBtn, &saveAsBtn, &packSaveBtn, &audioBtn, &onTopBtn, &modeBtn, &themeMenuBtn })
            addAndMakeVisible(*c);
        metronomeDivBox.setVisible(false);
        timeSigBox.setVisible(false);
        themeBox.setVisible(false);
        bgSlider.setVisible(false);

        sequencesView.onOpenTrackerClip = [this](int lane, int pattern, int iter)
        {
            openLane(lane, pattern, iter);
            showTracker(true);
        };
        sequencesView.onPianoRollToggled = [this](bool)
        {
            if (sequencesView.isVisible())
            {
                syncBottomDocks();
                resized();
            }
        };
        addAndMakeVisible(arranger);
        addAndMakeVisible(mixer);
        pianoRoll.onClose = [this]
        {
            showingPianoRoll = false;
            pianoRoll.setVisible(false);
            mixer.setVisible(activePage == ActivePage::arranger && showingMixer);
            resized();
        };
        pianoRoll.onNotesChanged = [this] { engine.markDirty(); arranger.repaint(); };
        addChildComponent(pianoRoll);
        audioClipPanel.onClose = [this]
        {
            showingAudioControls = false;
            audioClipPanel.setVisible(false);
            mixer.setVisible(activePage == ActivePage::arranger && showingMixer && !showingPianoRoll);
            resized();
        };
        audioClipPanel.onClipChanged = [this] { engine.markDirty(); arranger.repaint(); };
        addChildComponent(audioClipPanel);
        automationPanel.onClose = [this]
        {
            showingAutomation = false;
            autoBtn.setToggleState(false, juce::dontSendNotification);
            automationPanel.setVisible(false);
            mixer.setVisible(activePage == ActivePage::arranger && showingMixer && !showingPianoRoll && !showingAudioControls);
            resized();
        };
        addChildComponent(automationPanel);
        trackerViewport.setViewedComponent(nullptr, false);
        addChildComponent(trackerViewport);
        addChildComponent(sequencesView);
        addChildComponent(bakeView);
        addAndMakeVisible(plasticGenBtn);
        addChildComponent(plasticGenView);
        addAndMakeVisible(dustyDeckBtn);
        addChildComponent(dustyDeckView);

        arranger.onEditLane = [this](int lane)
        {
            openLane(lane, -1);
            showTracker(true);
        };
        arranger.onOpenDustyDeck = [this]
        {
            showPage(ActivePage::dustydeck);
        };
        arranger.onOpenClip = [this](int lane, int pattern, int iter)
        {
            openLane(lane, pattern, iter);
            showTracker(true);
        };
        arranger.onOpenMidiClip = [this](int lane, int clipId)
        {
            showingAudioControls = false;
            showingAutomation = false;
            autoBtn.setToggleState(false, juce::dontSendNotification);
            audioClipPanel.setVisible(false);
            automationPanel.setVisible(false);
            pianoRoll.setTargetClip(lane, clipId);
            showingPianoRoll = true;
            lastEditorWasAudio = false;
            showTracker(false);
            mixer.setVisible(false);
            pianoRoll.setVisible(true);
            resized();
        };
        arranger.onOpenAudioClip = [this](int lane, int clipId)
        {
            showingPianoRoll = false;
            showingAutomation = false;
            autoBtn.setToggleState(false, juce::dontSendNotification);
            pianoRoll.setVisible(false);
            automationPanel.setVisible(false);
            audioClipPanel.setTargetClip(lane, clipId);
            showingAudioControls = true;
            lastEditorWasAudio = true;
            showTracker(false);
            mixer.setVisible(false);
            audioClipPanel.setVisible(true);
            resized();
        };

        loadGpuUiSetting();
        applyTopBarColours();
        refreshLanes();
        showPage(ActivePage::tracker);

        addChildComponent(startupOverlay);
        startupOverlay.onDismiss = [this] { dismissStartupOverlay(); };
        startupOverlay.onNewProject = [this]
        {
            currentProjectFile = juce::File();
            engine.newProject();
            updateWindowTitle();
            dismissStartupOverlay();
        };
        startupOverlay.onOpenProject = [this] { openProject(true); };
        startupOverlay.onLoadProject = [this](const juce::File& f)
        {
            if (f.existsAsFile() && engine.loadProject(f))
            {
                currentProjectFile = f;
                StartupOverlay::recordRecentProject(f);
                updateWindowTitle();
                dismissStartupOverlay();
            }
        };
        startupOverlay.onOpenAudioPrefs = [this] { openAudioSettings(); };
        addChildComponent(unsavedOverlay);
        unsavedOverlay.onResult = [this](int result)
        {
            if (result == 1)
                saveProject(true);
            else if (result == 2)
            {
                allowQuitWithoutPrompt = true;
                juce::JUCEApplication::getInstance()->quit();
            }
        };
        showStartupOverlay();
        startTimerHz(20);
    }

    ~StudioMainComponent() override
    {
        engine.setGlobalKeyHandler({});
        stopTimer();
        if (openGLContext.isAttached())
            openGLContext.detach();
        trackerViewport.setViewedComponent(nullptr, false);
        trackerEditor.reset();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(background);
        g.setColour(panel);
        g.fillRect(0, 0, getWidth(), 44);
        g.setColour(lineColour);
        g.drawHorizontalLine(43, 0.0f, static_cast<float>(getWidth()));
    }

    void resized() override
    {
        auto top = getLocalBounds().removeFromTop(44).reduced(10, 8);
        trackerBtn.setBounds(top.removeFromLeft(34));
        top.removeFromLeft(3);
        arrangerBtn.setBounds(top.removeFromLeft(34));
        top.removeFromLeft(3);
        seqBtn.setBounds(top.removeFromLeft(34));
        top.removeFromLeft(3);
        mixerBtn.setBounds(top.removeFromLeft(34));
        top.removeFromLeft(3);
        bakeBtn.setBounds(top.removeFromLeft(34));
        top.removeFromLeft(3);
        plasticGenBtn.setBounds(top.removeFromLeft(34));
        top.removeFromLeft(3);
        dustyDeckBtn.setBounds(top.removeFromLeft(34));
        top.removeFromLeft(3);
        autoBtn.setBounds(top.removeFromLeft(34));
        top.removeFromLeft(3);
        samplesBtn.setBounds(top.removeFromLeft(34));
        top.removeFromLeft(8);
        scaleBox.setBounds(top.removeFromLeft(68));
        top.removeFromLeft(6);
        undoBtn.setBounds(top.removeFromLeft(34));
        top.removeFromLeft(3);
        redoBtn.setBounds(top.removeFromLeft(34));
        top.removeFromLeft(8);
        laneBox.setBounds(top.removeFromLeft(120));
        top.removeFromLeft(14);

        rewindBtn.setBounds(top.removeFromLeft(34));
        top.removeFromLeft(4);
        playBtn.setBounds(top.removeFromLeft(36));
        top.removeFromLeft(4);
        recBtn.setBounds(top.removeFromLeft(36));
        top.removeFromLeft(4);
        recAutoBtn.setBounds(top.removeFromLeft(36));
        top.removeFromLeft(4);
        loopBtn.setBounds(top.removeFromLeft(36));
        top.removeFromLeft(4);
        metronomeBtn.setBounds(top.removeFromLeft(38));
        metronomeDivBox.setBounds({});
        timeSigBox.setBounds({});
        top.removeFromLeft(6);
        posLabel.setBounds(top.removeFromLeft(68));
        top.removeFromLeft(4);
        timeLabel.setBounds(top.removeFromLeft(184));
        top.removeFromLeft(6);
        tempoSlider.setBounds(top.removeFromLeft(144));

        themeMenuBtn.setBounds(top.removeFromRight(98));
        themeBox.setBounds({});
        bgSlider.setBounds({});
        top.removeFromRight(4);
        modeBtn.setBounds(top.removeFromRight(34));
        top.removeFromRight(3);
        onTopBtn.setBounds(top.removeFromRight(34));
        top.removeFromRight(3);
        audioBtn.setBounds(top.removeFromRight(34));
        top.removeFromRight(8);
        packSaveBtn.setBounds(top.removeFromRight(34));
        top.removeFromRight(3);
        saveAsBtn.setBounds(top.removeFromRight(34));
        top.removeFromRight(3);
        saveBtn.setBounds(top.removeFromRight(34));
        top.removeFromRight(3);
        openBtn.setBounds(top.removeFromRight(34));
        top.removeFromRight(3);
        newBtn.setBounds(top.removeFromRight(34));
        top.removeFromRight(8);
        ramMeter.setBounds(top.removeFromRight(54));
        top.removeFromRight(3);
        cpuMeter.setBounds(top.removeFromRight(54));

        auto fullBody = getLocalBounds().withTrimmedTop(44);
        auto pageBody = fullBody;
        if (sampleBrowserPanel.isVisible())
        {
            const int browserW = juce::jlimit(210, 290, pageBody.getWidth() / 4);
            sampleBrowserPanel.setBounds(pageBody.removeFromRight(browserW));
        }
        auto arrangerBody = pageBody;
        if (showingPianoRoll)
        {
            const int rollH = juce::jlimit(240, 380, arrangerBody.getHeight() / 2);
            pianoRoll.setBounds(arrangerBody.removeFromBottom(rollH));
        }
        else if (showingAudioControls)
        {
            const int panelH = juce::jlimit(220, 340, arrangerBody.getHeight() / 2);
            audioClipPanel.setBounds(arrangerBody.removeFromBottom(panelH));
        }
        else if (showingAutomation)
        {
            const int autoH = juce::jlimit(210, 330, arrangerBody.getHeight() / 2);
            automationPanel.setBounds(arrangerBody.removeFromBottom(autoH));
        }
        else if (showingMixer)
        {
            const int mixerH = juce::jlimit(220, 320, arrangerBody.getHeight() / 3);
            auto mixerArea = arrangerBody.removeFromBottom(mixerH);
            mixer.setBounds(mixerArea);
        }
        arranger.setBounds(arrangerBody);
        auto seqBody = pageBody;
        if (sequencesView.isVisible() && !sequencesView.isShowingFullPianoRoll())
        {
            if (automationPanel.isVisible())
            {
                const int seqAutoH = juce::jlimit(210, 330, seqBody.getHeight() / 2);
                automationPanel.setBounds(seqBody.removeFromBottom(seqAutoH));
            }
            else if (mixer.isVisible())
            {
                const int seqMixerH = juce::jlimit(220, 320, seqBody.getHeight() / 3);
                mixer.setBounds(seqBody.removeFromBottom(seqMixerH));
            }
        }
        sequencesView.setBounds(seqBody);
        trackerViewport.setBounds(fullBody);
        bakeView.setBounds(fullBody);
        plasticGenView.setBounds(fullBody);
        dustyDeckView.setBounds(pageBody);
        if (trackerEditor != nullptr)
            trackerEditor->setSize(juce::jmax(1100, fullBody.getWidth()), juce::jmax(640, fullBody.getHeight()));
        if (startupOverlay.isVisible())
        {
            startupOverlay.setBounds(getLocalBounds());
            startupOverlay.toFront(false);
            if (!capturingStartupBg)
                scheduleStartupSnapshot();
        }
        if (unsavedOverlay.isVisible())
        {
            unsavedOverlay.setBounds(getLocalBounds());
            unsavedOverlay.toFront(false);
        }
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (unsavedOverlay.isVisible())
            return unsavedOverlay.keyPressed(key);
        if (startupOverlay.isVisible())
            return startupOverlay.keyPressed(key);
        if (key == juce::KeyPress('s', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0))
        {
            saveProjectAs();
            return true;
        }
        if (key == juce::KeyPress('s', juce::ModifierKeys::commandModifier, 0))
        {
            saveProject();
            return true;
        }
        if (key == juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0))
            return performUndo();
        if (key == juce::KeyPress('y', juce::ModifierKeys::commandModifier, 0)
            || key == juce::KeyPress('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0))
            return performRedo();
        if (key == juce::KeyPress::spaceKey)
        {
            if (engine.isPlaying())
            {
                engine.stop();
            }
            else
            {
                if (activePage == ActivePage::arranger)
                {
                    const double cellBeat = arranger.getSelectedCellStartBeat();
                    if (cellBeat >= 0.0)
                        engine.setPositionBeats(cellBeat);
                }
                engine.play();
            }
            return true;
        }
        if (key.getKeyCode() == juce::KeyPress::numberPadDecimalPoint || key.getTextCharacter() == '.')
        {
            engine.setPositionBeats(0.0);
            return true;
        }
        if (key.getKeyCode() == juce::KeyPress::tabKey
            && !key.getModifiers().isCommandDown()
            && !key.getModifiers().isCtrlDown()
            && !key.getModifiers().isAltDown())
        {
            // Leave Tab alone when typing inside a TextEditor
            if (dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
                return false;

            if (key.getModifiers().isShiftDown())
            {
                cycleBottomTab();
            }
            else
            {
                ActivePage nextPage = ActivePage::tracker;
                if (activePage == ActivePage::tracker)
                    nextPage = ActivePage::arranger;
                else if (activePage == ActivePage::arranger)
                    nextPage = ActivePage::sequences;
                else
                    nextPage = ActivePage::tracker;
                showPage(nextPage);
            }
            return true;
        }
        return false;
    }

private:
    enum class ActivePage { arranger, sequences, tracker, bake, plasticgen, dustydeck };
    ActivePage activePage = ActivePage::tracker;

    bool performUndo()
    {
        if (!engine.undo())
            return false;
        arranger.repaint();
        sequencesView.lanesChanged();
        pianoRoll.repaint();
        audioClipPanel.repaint();
        return true;
    }

    bool performRedo()
    {
        if (!engine.redo())
            return false;
        arranger.repaint();
        sequencesView.lanesChanged();
        pianoRoll.repaint();
        audioClipPanel.repaint();
        return true;
    }

    void timerCallback() override
    {
        const bool dawOnTop = onTopBtn.getToggleState();
        const bool wantPluginsOnTop = dawOnTop || juce::Process::isForegroundProcess();
        if (wantPluginsOnTop != lastPluginsOnTop)
        {
            lastPluginsOnTop = wantPluginsOnTop;
            if (!dawOnTop)
            {
                if (auto* top = findParentComponentOfClass<juce::DocumentWindow>())
                    top->setAlwaysOnTop(false);
            }
            engine.setPluginsAlwaysOnTop(wantPluginsOnTop);
        }

        const bool playing = engine.isPlaying();
        playBtn.setToggleState(playing, juce::dontSendNotification);
        const bool isRec = engine.isRecording();
        const bool isArmed = engine.isRecordArmed();
        recBtn.setToggleState(isRec || isArmed, juce::dontSendNotification);
        recBtn.setActiveRecording(isRec);
        const bool recOnly = engine.isAutoRecordOnly();
        if (recAutoBtn.getToggleState() != recOnly)
            recAutoBtn.setToggleState(recOnly, juce::dontSendNotification);
        const bool loopOn = engine.isLoopEnabled();
        if (loopBtn.getToggleState() != loopOn)
            loopBtn.setToggleState(loopOn, juce::dontSendNotification);
        const bool metOn = engine.isMetronomeEnabled();
        if (metronomeBtn.getToggleState() != metOn)
            metronomeBtn.setToggleState(metOn, juce::dontSendNotification);
        engine.recordAutomationTick();
        if (++mainMidiPollTick >= 30)
        {
            mainMidiPollTick = 0;
            engine.pollMidiDevices();
        }

        const double totalBeats = juce::jmax(0.0, engine.getPositionBeats());
        const double barLen = juce::jmax(0.25, engine.getBeatsPerBar());
        const int bar = static_cast<int>(std::floor(totalBeats / barLen)) + 1;
        const double beatUnit = 4.0 / static_cast<double>(juce::jmax(1, engine.getTimeSigDenominator()));
        const int beat = static_cast<int>(std::floor(std::fmod(totalBeats, barLen) / beatUnit)) + 1;
        if (!timeSigBox.isPopupActive() && timeSigBox.getSelectedId() != engine.getTimeSignatureIndex() + 1)
            timeSigBox.setSelectedId(engine.getTimeSignatureIndex() + 1, juce::dontSendNotification);
        const auto posStr = juce::String(bar).paddedLeft('0', 3) + ":" + juce::String(beat);
        if (posLabel.getText() != posStr)
            posLabel.setText(posStr, juce::dontSendNotification);
        const double bpmNow = engine.getTempo();
        const auto timeStr = studio::StudioEngine::formatTimeHMSM(totalBeats, bpmNow)
                           + " / "
                           + studio::StudioEngine::formatTimeHMSM(engine.getArrangementEndBeat(), bpmNow);
        if (timeLabel.getText() != timeStr)
            timeLabel.setText(timeStr, juce::dontSendNotification);

        undoBtn.setEnabled(engine.canUndo());
        redoBtn.setEnabled(engine.canRedo());
        if (!tempoSlider.isMouseButtonDown())
            tempoSlider.setValue(engine.getTempo(), juce::dontSendNotification);
        cpuMeter.setCpuUsage(engine.deviceManager.getCpuUsage());
        ramMeter.updateRamUsage();
        updateWindowTitle();
    }

    void showTracker(bool show)
    {
        showPage(show ? ActivePage::tracker : ActivePage::arranger);
    }

    void cycleBottomTab()
    {
        // Bottom docks are visible on Arranger (and Mixer/Auto on Sequences); jump to Arranger if needed
        if (activePage != ActivePage::arranger && activePage != ActivePage::sequences)
            showPage(ActivePage::arranger);

        enum class BottomMode { mixerTab, editor, automation };
        BottomMode current = BottomMode::mixerTab;
        if (showingPianoRoll || showingAudioControls)
            current = BottomMode::editor;
        else if (showingAutomation)
            current = BottomMode::automation;
        else if (showingMixer)
            current = BottomMode::mixerTab;

        const BottomMode next = (current == BottomMode::mixerTab)
                                    ? BottomMode::editor
                                    : (current == BottomMode::editor ? BottomMode::automation : BottomMode::mixerTab);

        // If cycling to Piano Roll / Audio Settings while on Sequences, switch to Arranger so the dock shows
        if (next == BottomMode::editor && activePage != ActivePage::arranger)
            showPage(ActivePage::arranger);

        showingMixer = (next == BottomMode::mixerTab);
        showingAutomation = (next == BottomMode::automation);
        showingPianoRoll = (next == BottomMode::editor && !lastEditorWasAudio);
        showingAudioControls = (next == BottomMode::editor && lastEditorWasAudio);

        mixerBtn.setToggleState(showingMixer, juce::dontSendNotification);
        autoBtn.setToggleState(showingAutomation, juce::dontSendNotification);

        if (showingAutomation)
        {
            automationPanel.refreshParameterList();
            automationPanel.refreshLaneList();
        }
        syncBottomDocks();
        resized();
    }

    void syncBottomDocks()
    {
        const bool isArr = (activePage == ActivePage::arranger);
        const bool isSeq = (activePage == ActivePage::sequences);
        const bool seqRollOpen = sequencesView.isShowingFullPianoRoll();

        pianoRoll.setVisible(isArr && showingPianoRoll);
        audioClipPanel.setVisible(isArr && showingAudioControls);

        const bool showAuto = (isArr && showingAutomation && !showingPianoRoll && !showingAudioControls)
                           || (isSeq && !seqRollOpen && showingAutomation && !showingMixer);
        const bool showMix  = (isArr && showingMixer && !showingPianoRoll && !showingAudioControls && !showingAutomation)
                           || (isSeq && !seqRollOpen && showingMixer);

        automationPanel.setVisible(showAuto);
        mixer.setVisible(showMix);
        if (showAuto)
            automationPanel.toFront(false);
        if (showMix)
            mixer.toFront(false);

        const bool isDD = (activePage == ActivePage::dustydeck);
        const bool showSamples = showingSamples && (isArr || isDD || (isSeq && !seqRollOpen));
        sampleBrowserPanel.setVisible(showSamples);
        if (showSamples)
            sampleBrowserPanel.toFront(false);
    }

    void showPage(ActivePage page)
    {
        activePage = page;
        const bool isArranger  = (page == ActivePage::arranger);
        const bool isSequences = (page == ActivePage::sequences);
        const bool isTracker   = (page == ActivePage::tracker);
        const bool isBake      = (page == ActivePage::bake);
        const bool isPG        = (page == ActivePage::plasticgen);
        const bool isDD        = (page == ActivePage::dustydeck);
        showingTracker = isTracker;
        engine.setTrackerViewActive(isTracker);

        arrangerBtn.setToggleState(isArranger, juce::dontSendNotification);
        seqBtn.setToggleState(isSequences, juce::dontSendNotification);
        trackerBtn.setToggleState(isTracker, juce::dontSendNotification);
        bakeBtn.setToggleState(isBake, juce::dontSendNotification);
        plasticGenBtn.setToggleState(isPG, juce::dontSendNotification);
        dustyDeckBtn.setToggleState(isDD, juce::dontSendNotification);

        arranger.setVisible(isArranger);
        sequencesView.setVisible(isSequences);
        syncBottomDocks();
        trackerViewport.setVisible(isTracker);
        bakeView.setVisible(isBake);
        plasticGenView.setVisible(isPG);
        dustyDeckView.setVisible(isDD);
        if (isPG) plasticGenView.refreshLanes();

        if (isSequences)
            sequencesView.lanesChanged();

        if (isTracker && trackerEditor == nullptr && engine.getNumLanes() > 0)
        {
            int target = juce::jlimit(0, engine.getNumLanes() - 1, currentLane);
            auto* candidate = engine.getLane(target);
            if (candidate == nullptr || candidate->processor == nullptr)
            {
                for (int i = 0; i < engine.getNumLanes(); ++i)
                {
                    if (auto* l = engine.getLane(i); l != nullptr && l->processor != nullptr)
                    {
                        target = i;
                        break;
                    }
                }
            }
            openLane(target, -1);
        }
        if (isBake)
            bakeView.refreshInfo();
        plasticGenView.refreshLanes();
        resized();
    }

    void openLane(int laneIndex, int selectPattern, int selectIteration = -1)
    {
        auto* lane = engine.getLane(laneIndex);
        if (lane == nullptr || lane->processor == nullptr)
            return;

        currentLane = laneIndex;
        laneBox.setSelectedId(laneIndex + 1, juce::dontSendNotification);
        lane->processor->setActiveEditIteration(selectIteration);

        if (selectPattern >= 0 && selectPattern < FrankensteinAudioProcessor::patternCount)
            if (auto* p = lane->processor->parameters.getParameter("pattern"))
                p->setValueNotifyingHost(static_cast<float>(selectPattern)
                                         / static_cast<float>(FrankensteinAudioProcessor::patternCount - 1));

        trackerViewport.setViewedComponent(nullptr, false);
        trackerEditor.reset(dynamic_cast<FrankensteinAudioProcessorEditor*>(lane->processor->createEditor()));
        if (trackerEditor != nullptr)
        {
            trackerEditor->setEmbedded(true);
            trackerEditor->setSize(juce::jmax(1100, trackerViewport.getWidth()),
                                   juce::jmax(640, trackerViewport.getHeight()));
            trackerViewport.setViewedComponent(trackerEditor.get(), false);
        }
    }

    void refreshLanes()
    {
        arranger.lanesChanged();
        sequencesView.lanesChanged();
        mixer.lanesChanged();
        bakeView.refreshInfo();
        laneBox.clear(juce::dontSendNotification);
        const int count = engine.getNumLanes();
        for (int i = 0; i < count; ++i)
            if (auto* l = engine.getLane(i))
                laneBox.addItem(l->name, i + 1);

        if (count > 0)
        {
            currentLane = juce::jlimit(0, count - 1, currentLane);
            laneBox.setSelectedId(currentLane + 1, juce::dontSendNotification);
            if (showingTracker)
                openLane(currentLane, -1);
        }
        else
        {
            trackerViewport.setViewedComponent(nullptr, false);
            trackerEditor.reset();
        }
    }

public:
    bool shouldAllowQuitWithoutPrompt() const noexcept { return allowQuitWithoutPrompt; }

    void requestClose()
    {
        if (allowQuitWithoutPrompt || !engine.hasUnsavedChanges())
        {
            allowQuitWithoutPrompt = true;
            juce::JUCEApplication::getInstance()->quit();
            return;
        }
        if (startupOverlay.isVisible())
            startupOverlay.setVisible(false);
        unsavedOverlay.applyTheme();
        unsavedOverlay.setBounds(getLocalBounds());
        unsavedOverlay.setVisible(true);
        unsavedOverlay.toFront(true);
        unsavedOverlay.grabKeyboardFocus();
    }

private:
    void updateWindowTitle()
    {
        if (auto* top = findParentComponentOfClass<juce::DocumentWindow>())
        {
            const juce::String name = currentProjectFile != juce::File()
                                        ? currentProjectFile.getFileNameWithoutExtension()
                                        : "Untitled";
            const juce::String title = "FKStracker Studio - " + name
                                     + (engine.hasUnsavedChanges() ? " *" : "");
            if (top->getName() != title)
                top->setName(title);
        }
    }

    void openProject(bool dismissStartupOnSuccess = false)
    {
        chooser = std::make_unique<juce::FileChooser>("Open FKStracker Studio Project", currentProjectFile, "*.fks");
        juce::Component::SafePointer<StudioMainComponent> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safe, dismissStartupOnSuccess](const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (f.existsAsFile() && safe->engine.loadProject(f))
            {
                safe->currentProjectFile = f;
                StartupOverlay::recordRecentProject(f);
                safe->updateWindowTitle();
                if (dismissStartupOnSuccess)
                    safe->dismissStartupOverlay();
            }
        });
    }

    void saveProject(bool quitAfterSave = false)
    {
        if (currentProjectFile != juce::File())
        {
            if (engine.saveProject(currentProjectFile))
            {
                updateWindowTitle();
                if (quitAfterSave)
                {
                    allowQuitWithoutPrompt = true;
                    juce::JUCEApplication::getInstance()->quit();
                }
            }
            return;
        }
        saveProjectAs(quitAfterSave);
    }

    void saveProjectAs(bool quitAfterSave = false)
    {
        juce::File initial = currentProjectFile;
        if (initial != juce::File())
        {
            const auto base = initial.getFileNameWithoutExtension();
            initial = initial.getSiblingFile(base + "_v2.fks");
        }
        chooser = std::make_unique<juce::FileChooser>("Save FKStracker Studio Project As", initial, "*.fks");
        juce::Component::SafePointer<StudioMainComponent> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                             [safe, quitAfterSave](const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            auto f = fc.getResult();
            if (f == juce::File()) return;
            if (!f.hasFileExtension(".fks"))
                f = f.withFileExtension(".fks");
            if (safe->engine.saveProject(f))
            {
                safe->currentProjectFile = f;
                StartupOverlay::recordRecentProject(f);
                safe->updateWindowTitle();
                if (quitAfterSave)
                {
                    safe->allowQuitWithoutPrompt = true;
                    juce::JUCEApplication::getInstance()->quit();
                }
            }
        });
    }

    void packAndSaveProject()
    {
        const juce::File initialDir = currentProjectFile != juce::File()
            ? currentProjectFile.getParentDirectory()
            : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        const juce::String defaultName = currentProjectFile != juce::File()
            ? currentProjectFile.getFileNameWithoutExtension()
            : juce::String("FKS_Project_Pack");

        chooser = std::make_unique<juce::FileChooser>("Select Folder for Pack and Save", initialDir, "");
        juce::Component::SafePointer<StudioMainComponent> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                             [safe, defaultName](const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;
            const auto destDir = fc.getResult();
            if (destDir == juce::File())
                return;

            auto* aw = new juce::AlertWindow("Pack and Save",
                "Creates a portable folder containing the .fks project, Audio/, and MIDI/ subfolders.",
                juce::MessageBoxIconType::NoIcon);
            aw->addTextEditor("name", defaultName, "Project folder name:");
            aw->addButton("Pack & Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
            aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
            aw->enterModalState(true, juce::ModalCallbackFunction::create([safe, destDir, aw](int ok)
            {
                if (ok != 1 || safe == nullptr)
                    return;
                const auto name = aw->getTextEditorContents("name").trim();
                juce::File savedFile;
                juce::String err;
                int audioCount = 0;
                int midiCount = 0;
                if (safe->engine.packAndSaveProject(destDir, name, savedFile, err, &audioCount, &midiCount))
                {
                    safe->currentProjectFile = savedFile;
                    StartupOverlay::recordRecentProject(savedFile);
                    safe->updateWindowTitle();
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,
                        "Pack and Save Complete",
                        "Saved to: " + savedFile.getParentDirectory().getFullPathName()
                        + "\nAudio files collected: " + juce::String(audioCount)
                        + "\nMIDI files exported: " + juce::String(midiCount));
                }
                else
                {
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                        "Pack and Save Failed", err);
                }
            }), true);
        });
    }

    void openAudioSettings()
    {
        juce::DialogWindow::LaunchOptions opts;
        juce::Component::SafePointer<StudioMainComponent> safe(this);
        opts.content.setOwned(new PreferencesPanel(engine, gpuUiEnabled, [safe](bool enabled)
        {
            if (safe != nullptr)
                safe->setGpuUiEnabled(enabled);
        }));
        opts.dialogTitle = "Preferences";
        opts.dialogBackgroundColour = panel;
        opts.escapeKeyTriggersCloseButton = true;
        opts.useNativeTitleBar = true;
        opts.resizable = false;
        opts.launchAsync();
    }

    void applyStudioScale(int choiceId)
    {
        float s = 1.0f;
        switch (choiceId)
        {
            case 2: s = 0.65f; break;
            case 3: s = 0.75f; break;
            case 4: s = 0.85f; break;
            case 5: s = 1.00f; break;
            case 6: s = 1.15f; break;
            case 7: s = 1.25f; break;
            case 8: s = 1.50f; break;
            default: // AUTO
            {
                if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
                {
                    const int h = display->userArea.getHeight();
                    if (h < 760) s = 0.72f;
                    else if (h < 860) s = 0.82f;
                    else if (h < 960) s = 0.90f;
                    else s = 1.0f;
                }
                break;
            }
        }
        juce::Desktop::getInstance().setGlobalScaleFactor(s);
        resized();
        repaint();
    }

    void refreshAllThemeColours()
    {
        saveColourTheme();
        if (trackerEditor != nullptr)
            trackerEditor->remapColours();
        mixer.refreshTheme();
        arranger.lanesChanged();
        automationPanel.repaint();
        sampleBrowserPanel.applyFksTheme();
        applyTopBarColours();
        if (auto* top = findParentComponentOfClass<juce::DocumentWindow>())
            top->setBackgroundColour(background);
        repaint();
    }

    void applyTopBarColours()
    {
        for (auto* b : std::initializer_list<SymbolButton*> {
                 &trackerBtn, &arrangerBtn, &seqBtn, &mixerBtn, &bakeBtn, &plasticGenBtn, &dustyDeckBtn, &autoBtn, &samplesBtn,
                 &undoBtn, &redoBtn, &rewindBtn, &playBtn, &loopBtn, &metronomeBtn,
                 &newBtn, &openBtn, &saveBtn, &saveAsBtn, &packSaveBtn, &audioBtn, &onTopBtn, &modeBtn })
        {
            b->setColours(panelRaised, panelRaised.interpolatedWith(accent, 0.24f), textColour, accent);
        }
        recBtn.setColours(panelRaised, juce::Colour(0xffc93b3b), textColour, juce::Colours::white);
        recAutoBtn.setColours(panelRaised, juce::Colour(0xffc93b3b), textColour, juce::Colours::white);
        posLabel.setColour(juce::Label::textColourId, accent);
        timeLabel.setColour(juce::Label::textColourId, textColour);
        timeSigBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
        timeSigBox.setColour(juce::ComboBox::textColourId, textColour);
        timeSigBox.setColour(juce::ComboBox::outlineColourId, lineColour);
        timeSigBox.setColour(juce::ComboBox::arrowColourId, accent);
        scaleBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
        scaleBox.setColour(juce::ComboBox::textColourId, textColour);
        scaleBox.setColour(juce::ComboBox::outlineColourId, lineColour);
        tempoSlider.setColour(juce::Slider::trackColourId, accent);
        tempoSlider.setColour(juce::Slider::thumbColourId, textColour);
        tempoSlider.setColour(juce::Slider::backgroundColourId, panelRaised);
        tempoSlider.setColour(juce::Slider::textBoxTextColourId, textColour);
        tempoSlider.setColour(juce::Slider::textBoxBackgroundColourId, panelRaised);
        tempoSlider.setColour(juce::Slider::textBoxOutlineColourId, lineColour);
        bgSlider.setColour(juce::Slider::trackColourId, accent);
        bgSlider.setColour(juce::Slider::thumbColourId, textColour);
        bgSlider.setColour(juce::Slider::backgroundColourId, panelRaised);
        pianoRoll.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
        audioClipPanel.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
        sequencesView.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
        bakeView.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
        plasticGenView.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
        dustyDeckView.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
        startupOverlay.applyTheme();
        unsavedOverlay.applyTheme();
        themeMenuBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        themeMenuBtn.setColour(juce::TextButton::textColourOffId, textColour);
        for (auto* box : { &laneBox, &themeBox, &scaleBox, &metronomeDivBox, &timeSigBox })
        {
            box->setColour(juce::ComboBox::backgroundColourId, panelRaised);
            box->setColour(juce::ComboBox::textColourId, textColour);
            box->setColour(juce::ComboBox::outlineColourId, lineColour);
            box->setColour(juce::ComboBox::arrowColourId, accent);
            box->setColour(juce::PopupMenu::backgroundColourId, panel);
            box->setColour(juce::PopupMenu::textColourId, textColour);
            box->setColour(juce::PopupMenu::highlightedBackgroundColourId, panelRaised.interpolatedWith(accent, 0.30f));
        }
    }

    studio::StudioEngine engine;
    studio::ArrangerView arranger;
    studio::SequencesView sequencesView;
    studio::MixerView mixer;
    studio::PianoRollView pianoRoll;
    studio::AudioClipPanel audioClipPanel;
    studio::AutomationPanel automationPanel;
    studio::SampleBrowserPanel sampleBrowserPanel;
    studio::BakeView bakeView;
    studio::PlasticGenView plasticGenView;
    studio::DustyDeckView dustyDeckView;
    juce::Viewport trackerViewport;
    std::unique_ptr<FrankensteinAudioProcessorEditor> trackerEditor;
    std::unique_ptr<juce::FileChooser> chooser;

    SymbolButton arrangerBtn { "ARRANGER", SymbolButton::Symbol::arranger, true };
    SymbolButton seqBtn      { "SEQ", SymbolButton::Symbol::seq, true };
    SymbolButton trackerBtn  { "TRACKER", SymbolButton::Symbol::tracker, true };
    SymbolButton bakeBtn     { "BAKE", SymbolButton::Symbol::bake, true };
    SymbolButton plasticGenBtn { "PG", SymbolButton::Symbol::plasticGen, true };
    SymbolButton dustyDeckBtn  { "DD", SymbolButton::Symbol::dustyDeck, true };
    SymbolButton mixerBtn    { "MIXER", SymbolButton::Symbol::mixer, true };
    SymbolButton autoBtn     { "AUTO", SymbolButton::Symbol::autoCurve, true };
    SymbolButton samplesBtn  { "SAMPLES", SymbolButton::Symbol::folder, true };
    juce::ComboBox laneBox;
    juce::ComboBox scaleBox;
    SymbolButton rewindBtn   { "REWIND", SymbolButton::Symbol::rewind };
    SymbolButton playBtn     { "PLAY", SymbolButton::Symbol::playStop, true };
    SymbolButton recBtn      { "REC", SymbolButton::Symbol::rec, true };
    SymbolButton recAutoBtn  { "REC AUTO", SymbolButton::Symbol::recAuto, true };
    SymbolButton loopBtn     { "LOOP", SymbolButton::Symbol::loop, true };
    SymbolButton metronomeBtn { "METRONOME", SymbolButton::Symbol::metronome, true };
    juce::ComboBox metronomeDivBox;
    juce::ComboBox timeSigBox;
    juce::Label posLabel;
    juce::Label timeLabel;
    juce::Slider tempoSlider;
    SymbolButton undoBtn     { "UNDO", SymbolButton::Symbol::undo };
    SymbolButton redoBtn     { "REDO", SymbolButton::Symbol::redo };
    CpuMeter cpuMeter;
    RamMeter ramMeter;
    SymbolButton newBtn      { "NEW", SymbolButton::Symbol::newFile };
    SymbolButton openBtn     { "OPEN", SymbolButton::Symbol::openFile };
    SymbolButton saveBtn     { "SAVE", SymbolButton::Symbol::saveFile };
    SymbolButton saveAsBtn   { "SAVE AS", SymbolButton::Symbol::saveAsFile };
    SymbolButton packSaveBtn { "PACK", SymbolButton::Symbol::packSave };
    juce::File currentProjectFile;
    juce::OpenGLContext openGLContext;
    bool gpuUiEnabled = false;

    static juce::File gpuSettingsFile()
    {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("FKStrackerStudio")
            .getChildFile("gpu_ui.xml");
    }

    void setGpuUiEnabled(bool enabled)
    {
        gpuUiEnabled = enabled;
        if (enabled)
        {
            if (!openGLContext.isAttached())
            {
                openGLContext.setComponentPaintingEnabled(true);
                openGLContext.attachTo(*this);
            }
        }
        else if (openGLContext.isAttached())
        {
            openGLContext.detach();
        }
        juce::XmlElement xml("GPUUI");
        xml.setAttribute("enabled", enabled);
        const auto file = gpuSettingsFile();
        file.getParentDirectory().createDirectory();
        xml.writeTo(file);
    }

    void loadGpuUiSetting()
    {
        const auto file = gpuSettingsFile();
        if (!file.existsAsFile())
            return;
        if (const auto xml = juce::XmlDocument::parse(file))
        {
            if (xml->getBoolAttribute("enabled", false))
                setGpuUiEnabled(true);
        }
    }
    SymbolButton audioBtn    { "PREFERENCES", SymbolButton::Symbol::prefs };
    SymbolButton onTopBtn    { "ON TOP", SymbolButton::Symbol::pin, true };
    SymbolButton modeBtn     { "MODE", SymbolButton::Symbol::themeMode, true };
    juce::Slider bgSlider;
    juce::ComboBox themeBox;
    juce::TextButton themeMenuBtn { "Theme v" };

    int currentLane = 0;
    bool showingTracker = false;
    bool showingMixer = true;
    bool showingPianoRoll = false;
    bool showingAudioControls = false;
    bool showingAutomation = false;
    bool showingSamples = false;
    bool lastPluginsOnTop = false;
    int mainMidiPollTick = 0;
    bool lastEditorWasAudio = false;
    void showStartupOverlay()
    {
        startupOverlay.applyTheme();
        startupOverlay.refreshDemoStatus();
        startupOverlay.refreshAudioControls();
        startupOverlay.refreshRecentList();
        startupOverlay.setBounds(getLocalBounds());
        startupOverlay.setVisible(true);
        startupOverlay.toFront(true);
        scheduleStartupSnapshot();
    }

    void dismissStartupOverlay()
    {
        startupOverlay.setVisible(false);
        grabKeyboardFocus();
    }

    void scheduleStartupSnapshot()
    {
        if (startupSnapshotPending)
            return;
        startupSnapshotPending = true;
        juce::Component::SafePointer<StudioMainComponent> safe(this);
        juce::MessageManager::callAsync([safe]
        {
            if (safe == nullptr)
                return;
            safe->startupSnapshotPending = false;
            if (!safe->startupOverlay.isVisible() || safe->getWidth() < 32 || safe->getHeight() < 32)
                return;
            safe->capturingStartupBg = true;
            safe->startupOverlay.setVisible(false);
            const auto snap = safe->createComponentSnapshot(safe->getLocalBounds(), true, 1.0f);
            safe->startupOverlay.setBlurredBackground(snap);
            safe->startupOverlay.setBounds(safe->getLocalBounds());
            safe->startupOverlay.setVisible(true);
            safe->startupOverlay.toFront(false);
            safe->capturingStartupBg = false;
        });
    }

    StartupOverlay startupOverlay { engine };
    UnsavedChangesOverlay unsavedOverlay;
    bool allowQuitWithoutPrompt = false;
    bool capturingStartupBg = false;
    bool startupSnapshotPending = false;
    juce::TooltipWindow tooltipWindow { this, 2000 };
};

class MainWindow final : public juce::DocumentWindow
{
public:
    explicit MainWindow(const juce::String& name)
        : DocumentWindow(name, background, DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar(true);
        setContentOwned(new StudioMainComponent(), true);
        setResizable(true, true);
        setResizeLimits(1120, 780, 3840, 2160);
        if (const auto* primary = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            setBounds(primary->userArea);
        else
            centreWithSize(getWidth(), getHeight());
        setVisible(true);
#if JUCE_WINDOWS
        if (auto* peer = getPeer())
            ShowWindow(static_cast<HWND>(peer->getNativeHandle()), SW_MAXIMIZE);
#endif
    }

    void closeButtonPressed() override
    {
        if (auto* content = dynamic_cast<StudioMainComponent*>(getContentComponent()))
            content->requestClose();
        else
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }
};
} // namespace

class FKStrackerStudioApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "FKStracker Studio"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override          { return true; }

    void initialise(const juce::String& commandLine) override
    {
        auto args = juce::StringArray::fromTokens(commandLine, true);
        if (args.size() >= 3 && args[0].unquoted() == "--scan-vst3")
        {
            const int code = studio::StudioEngine::runVst3ScanWorker(args[1].unquoted(), args[2].unquoted());
            setApplicationReturnValue(code);
            quit();
            return;
        }
        mainWindow = std::make_unique<MainWindow>(getApplicationName());
    }

    void shutdown() override
    {
        mainWindow.reset();
    }

    void systemRequestedQuit() override
    {
        if (mainWindow != nullptr)
        {
            if (auto* content = dynamic_cast<StudioMainComponent*>(mainWindow->getContentComponent()))
            {
                if (!content->shouldAllowQuitWithoutPrompt())
                {
                    content->requestClose();
                    return;
                }
            }
        }
        quit();
    }

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION(FKStrackerStudioApplication)