#include <JuceHeader.h>

#include <memory>

#include "../Editor.h"
#include "../Shared.h"
#include "ArrangerView.h"
#include "StudioEngine.h"

namespace studio
{
//  The tracker page: the lane's own FKStracker window, exactly as it is in the plugin.
class TrackerPage final : public juce::Component
{
public:
    explicit TrackerPage(StudioEngine& engineToUse) : engine(engineToUse) {}
    ~TrackerPage() override { closeEditor(); }

    void showLane(int laneIndex)
    {
        closeEditor();
        shownLane = laneIndex;

        if (auto* lane = engine.getLane(laneIndex))
        {
            editor.reset(lane->processor->createEditor());
            if (editor != nullptr)
            {
                if (auto* tracker = dynamic_cast<FrankensteinAudioProcessorEditor*>(editor.get()))
                    tracker->setEmbedded(true);
                addAndMakeVisible(*editor);
                resized();
            }
        }
    }

    void closeEditor()
    {
        if (editor != nullptr)
            removeChildComponent(editor.get());
        editor.reset();
        shownLane = -1;
    }

    int getShownLane() const { return shownLane; }

    void resized() override
    {
        if (editor != nullptr)
            editor->setBounds(getLocalBounds());
    }

    void paint(juce::Graphics& g) override { g.fillAll(background); }

private:
    StudioEngine& engine;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    int shownLane = -1;
};

//  Preferences: output driver, device, sample rate, buffer, channels and MIDI clock.
//  The JUCE device selector lists only options supported by the active driver.
class PreferencesPanel final : public juce::Component, private juce::Timer
{
public:
    explicit PreferencesPanel(StudioEngine& engineToUse)
      : engine(engineToUse),
        audioSelector(engineToUse.deviceManager, 0, 0, 2, 2, false, false, true, false)
    {
        setSize(620, 685);
        for (auto* label : { &audioTitle, &midiTitle, &deviceStatus, &midiHelp })
        {
            label->setColour(juce::Label::textColourId, textColour);
            addAndMakeVisible(*label);
        }
        audioTitle.setText("AUDIO DEVICE / DRIVER / SAMPLE RATE / BUFFER", juce::dontSendNotification);
        audioTitle.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
        midiTitle.setText("MIDI CLOCK SYNC", juce::dontSendNotification);
        midiTitle.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
        midiHelp.setText("Receive or transmit MIDI clock, Start, Stop and Continue.", juce::dontSendNotification);
        midiHelp.setColour(juce::Label::textColourId, dimText);
        for (auto* box : { &clockInput, &clockOutput })
        {
            box->setColour(juce::ComboBox::backgroundColourId, panelRaised);
            box->setColour(juce::ComboBox::textColourId, textColour);
            box->setColour(juce::ComboBox::outlineColourId, lineColour);
            addAndMakeVisible(*box);
        }
        clockInput.onChange = [this]
        {
            if (updating) return;
            const int i = clockInput.getSelectedId() - 2;
            engine.setClockInput(i >= 0 && i < static_cast<int>(inputs.size()) ? inputs[static_cast<size_t>(i)].identifier : juce::String());
        };
        clockOutput.onChange = [this]
        {
            if (updating) return;
            const int i = clockOutput.getSelectedId() - 2;
            engine.setClockOutput(i >= 0 && i < static_cast<int>(outputs.size()) ? outputs[static_cast<size_t>(i)].identifier : juce::String());
        };
        refreshMidi.setButtonText("REFRESH MIDI DEVICES");
        refreshMidi.onClick = [this] { reloadMidiDevices(); };
        refreshMidi.setColour(juce::TextButton::buttonColourId, panelRaised);
        addAndMakeVisible(refreshMidi);
        resetAudio.setButtonText("RESET AUDIO TO DEFAULTS");
        resetAudio.setColour(juce::TextButton::buttonColourId, panelRaised);
        resetAudio.onClick = [this]
        {
            engine.stop();
            const auto error = engine.deviceManager.initialiseWithDefaultDevices(0, 2);
            if (error.isNotEmpty())
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                        "Audio device", error);
            updateDeviceStatus();
        };
        addAndMakeVisible(resetAudio);
        addAndMakeVisible(audioSelector);
        reloadMidiDevices();
        startTimerHz(2);
    }
    ~PreferencesPanel() override { stopTimer(); }

    void resized() override
    {
        const auto width = getWidth() - 32;
        audioTitle.setBounds(16, 10, width, 24);
        audioSelector.setBounds(16, 40, width, 405);
        deviceStatus.setBounds(16, 450, width, 22);
        midiTitle.setBounds(16, 482, width, 24);
        midiHelp.setBounds(16, 508, width, 22);
        clockInput.setBounds(16, 538, (width - 12) / 2, 30);
        clockOutput.setBounds(28 + (width - 12) / 2, 538, (width - 12) / 2, 30);
        refreshMidi.setBounds(16, 590, (width - 12) / 2, 30);
        resetAudio.setBounds(28 + (width - 12) / 2, 590, (width - 12) / 2, 30);
    }
    void paint(juce::Graphics& g) override { g.fillAll(background); }

private:
    void timerCallback() override { updateDeviceStatus(); }
    void updateDeviceStatus()
    {
        if (const auto* device = engine.deviceManager.getCurrentAudioDevice())
            deviceStatus.setText("ACTIVE: " + device->getName()
                                     + "  |  " + juce::String(device->getCurrentSampleRate(), 0) + " Hz"
                                     + "  |  " + juce::String(device->getCurrentBufferSizeSamples()) + " samples",
                                 juce::dontSendNotification);
        else
            deviceStatus.setText("NO AUDIO DEVICE ACTIVE", juce::dontSendNotification);
    }
    void reloadMidiDevices()
    {
        updating = true;
        inputs = juce::MidiInput::getAvailableDevices();
        outputs = juce::MidiOutput::getAvailableDevices();
        clockInput.clear(juce::dontSendNotification);
        clockOutput.clear(juce::dontSendNotification);
        clockInput.addItem("MIDI CLOCK IN: OFF", 1);
        clockOutput.addItem("MIDI CLOCK OUT: OFF", 1);
        int selectedIn = 1, selectedOut = 1;
        for (int i = 0; i < inputs.size(); ++i)
        {
            clockInput.addItem(inputs[i].name, i + 2);
            if (inputs[i].identifier == engine.getClockInputId()) selectedIn = i + 2;
        }
        for (int i = 0; i < outputs.size(); ++i)
        {
            clockOutput.addItem(outputs[i].name, i + 2);
            if (outputs[i].identifier == engine.getClockOutputId()) selectedOut = i + 2;
        }
        clockInput.setSelectedId(selectedIn, juce::dontSendNotification);
        clockOutput.setSelectedId(selectedOut, juce::dontSendNotification);
        updating = false;
        updateDeviceStatus();
    }
    StudioEngine& engine;
    juce::AudioDeviceSelectorComponent audioSelector;
    juce::Label audioTitle, midiTitle, midiHelp, deviceStatus;
    juce::ComboBox clockInput, clockOutput;
    juce::TextButton refreshMidi, resetAudio;
    juce::Array<juce::MidiDeviceInfo> inputs, outputs;
    bool updating = false;
};

class MainComponent final : public juce::Component, private juce::Timer
{
public:
    MainComponent() : arranger(engine), trackerPage(engine)
    {
        setSize(1300, barHeight + 900);

        styleButton(arrangerTab);
        styleButton(trackerTab);
        arrangerTab.setClickingTogglesState(true);
        trackerTab.setClickingTogglesState(true);
        arrangerTab.setRadioGroupId(7);
        trackerTab.setRadioGroupId(7);
        arrangerTab.setToggleState(true, juce::dontSendNotification);
        arrangerTab.onClick = [this] { showPage(false); };
        trackerTab.onClick = [this] { showPage(true); };
        addAndMakeVisible(arrangerTab);
        addAndMakeVisible(trackerTab);

        for (auto* button : { &playButton, &rewindButton, &syncButton, &audioButton, &newButton, &openButton, &saveButton })
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        playButton.onClick = [this] { if (engine.isPlaying()) engine.stop(); else engine.play(); };
        rewindButton.onClick = [this] { engine.setPositionBeats(0.0); };
        rewindButton.setTooltip("Back to the start");
        syncButton.onClick = [this] { showSyncMenu(); };
        syncButton.setTooltip("MIDI clock: follow another device, or send the clock, start and stop to one");
        audioButton.onClick = [this] { showAudioSettings(); };
        audioButton.setButtonText("PREFS");
        audioButton.setTooltip("Preferences: audio driver, device, channels, sample rate, buffer and MIDI clock");
        newButton.onClick = [this] { engine.newProject(); };
        openButton.onClick = [this] { openProject(); };
        saveButton.onClick = [this] { saveProject(); };

        positionLabel.setFont(juce::Font(juce::FontOptions(16.0f, juce::Font::bold)));
        positionLabel.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(positionLabel);

        tempoLabel.setText("TEMPO", juce::dontSendNotification);
        tempoLabel.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        addAndMakeVisible(tempoLabel);
        tempoSlider.setRange(20.0, 300.0, 0.1);
        tempoSlider.setValue(engine.getTempo(), juce::dontSendNotification);
        tempoSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        tempoSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 66, 24);
        tempoSlider.setTextValueSuffix(" BPM");
        tempoSlider.setDoubleClickReturnValue(true, 120.0);
        tempoSlider.onValueChange = [this] { engine.setTempo(tempoSlider.getValue()); };
        addAndMakeVisible(tempoSlider);

        laneLabel.setText("LANE", juce::dontSendNotification);
        laneLabel.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        addAndMakeVisible(laneLabel);
        laneBox.onChange = [this] { if (trackerTab.getToggleState() && laneBox.getSelectedId() > 0) trackerPage.showLane(laneBox.getSelectedId() - 1); };
        addAndMakeVisible(laneBox);

        addAndMakeVisible(arranger);
        addChildComponent(trackerPage);

        arranger.onOpenClip = [this](int lane, int pattern) { openLane(lane, pattern); };
        arranger.onEditLane = [this](int lane) { openLane(lane, -1); };

        engine.onLanesChanged = [this] { lanesChanged(); };
        engine.addLane();

        restyle();
        startTimerHz(20);
    }

    ~MainComponent() override
    {
        stopTimer();
        engine.onLanesChanged = nullptr;
        trackerPage.closeEditor();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(background);
        g.setColour(panel);
        g.fillRect(0, 0, getWidth(), barHeight);
        g.setColour(lineColour);
        g.drawHorizontalLine(barHeight - 1, 0.0f, static_cast<float>(getWidth()));
    }

    void resized() override
    {
        auto bar = juce::Rectangle<int>(0, 0, getWidth(), barHeight).reduced(12, 8);

        arrangerTab.setBounds(bar.removeFromLeft(104));
        bar.removeFromLeft(4);
        trackerTab.setBounds(bar.removeFromLeft(104));
        bar.removeFromLeft(22);

        playButton.setBounds(bar.removeFromLeft(80));
        bar.removeFromLeft(4);
        rewindButton.setBounds(bar.removeFromLeft(44));
        bar.removeFromLeft(10);
        positionLabel.setBounds(bar.removeFromLeft(132));
        bar.removeFromLeft(14);

        auto tempo = bar.removeFromLeft(248);
        tempoLabel.setBounds(tempo.removeFromLeft(48));
        tempoSlider.setBounds(tempo);
        bar.removeFromLeft(14);

        laneLabel.setBounds(bar.removeFromLeft(34));
        laneBox.setBounds(bar.removeFromLeft(112));

        saveButton.setBounds(bar.removeFromRight(60));
        bar.removeFromRight(4);
        openButton.setBounds(bar.removeFromRight(60));
        bar.removeFromRight(4);
        newButton.setBounds(bar.removeFromRight(52));
        bar.removeFromRight(14);
        audioButton.setBounds(bar.removeFromRight(78));
        bar.removeFromRight(4);
        syncButton.setBounds(bar.removeFromRight(100));

        const auto content = juce::Rectangle<int>(0, barHeight, getWidth(), getHeight() - barHeight);
        arranger.setBounds(content);
        trackerPage.setBounds(content);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::spaceKey && arrangerTab.getToggleState())
        {
            playButton.triggerClick();
            return true;
        }
        return false;
    }

private:
    static constexpr int barHeight = 50;

    void styleButton(juce::TextButton& button)
    {
        button.setColour(juce::TextButton::buttonColourId, panelRaised);
        button.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.5f));
        button.setColour(juce::TextButton::textColourOffId, textColour);
        button.setColour(juce::TextButton::textColourOnId, textColour);
    }

    void restyle()
    {
        for (auto* button : { &arrangerTab, &trackerTab, &playButton, &rewindButton, &syncButton, &audioButton,
                              &newButton, &openButton, &saveButton })
            styleButton(*button);

        for (auto* label : { &tempoLabel, &laneLabel })
            label->setColour(juce::Label::textColourId, dimText);
        positionLabel.setColour(juce::Label::textColourId, accent);

        tempoSlider.setColour(juce::Slider::trackColourId, accent);
        tempoSlider.setColour(juce::Slider::thumbColourId, textColour);
        tempoSlider.setColour(juce::Slider::backgroundColourId, panelRaised);
        tempoSlider.setColour(juce::Slider::textBoxTextColourId, textColour);
        tempoSlider.setColour(juce::Slider::textBoxBackgroundColourId, panelRaised);
        tempoSlider.setColour(juce::Slider::textBoxOutlineColourId, lineColour);

        laneBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
        laneBox.setColour(juce::ComboBox::textColourId, textColour);
        laneBox.setColour(juce::ComboBox::outlineColourId, lineColour);
        laneBox.setColour(juce::ComboBox::arrowColourId, accent);

        shownTheme = currentColourTheme;
        shownAccent = accent;
        repaint();
    }

    void timerCallback() override
    {
        if (shownTheme != currentColourTheme || shownAccent != accent)
            restyle();

        const auto beats = engine.getPositionBeats();
        const auto bar = static_cast<int>(std::floor(beats / beatsPerBar)) + 1;
        const auto inBar = std::fmod(beats, static_cast<double>(beatsPerBar));
        const auto beat = static_cast<int>(std::floor(inBar)) + 1;
        const auto sixteenth = static_cast<int>(std::floor((inBar - std::floor(inBar)) * 4.0)) + 1;
        positionLabel.setText(juce::String(bar).paddedLeft('0', 3) + " . " + juce::String(beat) + " . "
                                  + juce::String(sixteenth).paddedLeft('0', 2),
                              juce::dontSendNotification);

        const auto playing = engine.isPlaying();
        if (playButton.getButtonText() != (playing ? "STOP" : "PLAY"))
            playButton.setButtonText(playing ? "STOP" : "PLAY");

        // While following another device's clock, the tempo is theirs.
        const auto following = engine.getClockInputId().isNotEmpty();
        tempoSlider.setEnabled(!following);
        if (following)
            tempoSlider.setValue(engine.getTempo(), juce::dontSendNotification);
    }

    void showPage(bool tracker)
    {
        arranger.setVisible(!tracker);
        trackerPage.setVisible(tracker);

        if (tracker)
        {
            const auto lane = laneBox.getSelectedId() > 0 ? laneBox.getSelectedId() - 1 : 0;
            trackerPage.showLane(lane);
        }
        else
        {
            trackerPage.closeEditor();
            grabKeyboardFocus();
        }
    }

    void openLane(int lane, int pattern)
    {
        if (auto* laneObject = engine.getLane(lane))
        {
            if (pattern >= 0)
                if (auto* parameter = laneObject->processor->parameters.getParameter("pattern"))
                    parameter->setValueNotifyingHost(parameter->convertTo0to1(static_cast<float>(pattern)));

            laneBox.setSelectedId(lane + 1, juce::dontSendNotification);
            trackerTab.setToggleState(true, juce::dontSendNotification);
            showPage(true);
        }
    }

    void lanesChanged()
    {
        const auto selected = laneBox.getSelectedId();
        laneBox.clear(juce::dontSendNotification);
        for (int i = 0; i < engine.getNumLanes(); ++i)
            if (auto* lane = engine.getLane(i))
                laneBox.addItem(lane->name, i + 1);
        laneBox.setSelectedId(juce::jlimit(1, juce::jmax(1, engine.getNumLanes()), selected > 0 ? selected : 1),
                              juce::dontSendNotification);

        // A lane that is gone cannot stay open.
        const auto tracker = trackerTab.getToggleState();
        trackerPage.closeEditor();
        arranger.lanesChanged();
        if (tracker)
            trackerPage.showLane(laneBox.getSelectedId() - 1);
    }

    void showSyncMenu()
    {
        juce::PopupMenu menu;
        menu.addSectionHeader("Follow a clock (receive)");
        menu.addItem(1000, "Off", true, engine.getClockInputId().isEmpty());
        const auto inputs = juce::MidiInput::getAvailableDevices();
        for (int i = 0; i < inputs.size(); ++i)
            menu.addItem(1001 + i, inputs[i].name, true, inputs[i].identifier == engine.getClockInputId());

        menu.addSeparator();
        menu.addSectionHeader("Send clock, start and stop");
        menu.addItem(2000, "Off", true, engine.getClockOutputId().isEmpty());
        const auto outputs = juce::MidiOutput::getAvailableDevices();
        for (int i = 0; i < outputs.size(); ++i)
            menu.addItem(2001 + i, outputs[i].name, true, outputs[i].identifier == engine.getClockOutputId());

        juce::Component::SafePointer<MainComponent> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(syncButton), [safe, inputs, outputs](int result)
        {
            if (safe == nullptr || result == 0)
                return;
            if (result == 1000)
                safe->engine.setClockInput({});
            else if (result > 1000 && result < 2000)
                safe->engine.setClockInput(inputs[result - 1001].identifier);
            else if (result == 2000)
                safe->engine.setClockOutput({});
            else if (result > 2000)
                safe->engine.setClockOutput(outputs[result - 2001].identifier);
        });
    }

    void showAudioSettings()
    {
        // Changing drivers and buffer sizes while rolling risks a device restart mid-render.
        engine.stop();
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(new PreferencesPanel(engine));
        options.dialogTitle = "FKStracker Studio - Preferences";
        options.dialogBackgroundColour = panel;
        options.componentToCentreAround = this;
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = false;
        options.launchAsync();
    }

    void saveProject()
    {
        chooser = std::make_unique<juce::FileChooser>("Save the project", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.fksproj");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::warnAboutOverwriting,
                             [this](const juce::FileChooser& fc)
                             {
                                 auto file = fc.getResult();
                                 if (file == juce::File())
                                     return;
                                 file = file.withFileExtension("fksproj");
                                 if (!engine.saveProject(file))
                                     juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Save", "The project could not be saved.");
                             });
    }

    void openProject()
    {
        chooser = std::make_unique<juce::FileChooser>("Open a project", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.fksproj");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [this](const juce::FileChooser& fc)
                             {
                                 const auto file = fc.getResult();
                                 if (file == juce::File())
                                     return;
                                 if (!engine.loadProject(file))
                                     juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Open", "This is not an FKStracker project.");
                                 else
                                     tempoSlider.setValue(engine.getTempo(), juce::dontSendNotification);
                             });
    }

    StudioEngine engine;
    ArrangerView arranger;
    TrackerPage trackerPage;

    juce::TextButton arrangerTab { "ARRANGER" }, trackerTab { "TRACKER" };
    juce::TextButton playButton { "PLAY" }, rewindButton { "|<" };
    juce::TextButton syncButton { "MIDI SYNC" }, audioButton { "AUDIO" };
    juce::TextButton newButton { "NEW" }, openButton { "OPEN" }, saveButton { "SAVE" };
    juce::Label positionLabel, tempoLabel, laneLabel;
    WheelSlider tempoSlider;
    juce::ComboBox laneBox;
    std::unique_ptr<juce::FileChooser> chooser;

    int shownTheme = -1;
    juce::Colour shownAccent;
};
}

class StudioApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "FKStracker Studio"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String&) override
    {
        loadSavedColourTheme();
        window = std::make_unique<MainWindow>(getApplicationName());
    }

    void shutdown() override { window.reset(); }
    void systemRequestedQuit() override { quit(); }

private:
    class MainWindow final : public juce::DocumentWindow
    {
    public:
        explicit MainWindow(const juce::String& name)
            : DocumentWindow(name, background, juce::DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar(true);
            setContentOwned(new studio::MainComponent(), true);
            setResizable(false, false);
            centreWithSize(getWidth(), getHeight());
            setVisible(true);
        }

        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };

    std::unique_ptr<MainWindow> window;
};

START_JUCE_APPLICATION(StudioApplication)
