#include <JuceHeader.h>

#include "StudioEngine.h"
#include "ArrangerView.h"
#include "MixerView.h"
#include "../Editor.h"
#include "../Shared.h"

namespace
{
class AudioMidiSettingsPanel final : public juce::Component
{
public:
    explicit AudioMidiSettingsPanel(studio::StudioEngine& engineToUse)
        : engine(engineToUse),
          selector(engine.deviceManager, 0, 0, 2, 2, false, false, true, false)
    {
        addAndMakeVisible(selector);

        clockInLabel.setText("MIDI CLOCK IN", juce::dontSendNotification);
        clockInLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        clockInLabel.setColour(juce::Label::textColourId, textColour);
        addAndMakeVisible(clockInLabel);

        clockOutLabel.setText("MIDI CLOCK OUT", juce::dontSendNotification);
        clockOutLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        clockOutLabel.setColour(juce::Label::textColourId, textColour);
        addAndMakeVisible(clockOutLabel);

        clockInBox.addItem("None (internal tempo)", 1);
        const auto inputs = juce::MidiInput::getAvailableDevices();
        int inSel = 1;
        for (int i = 0; i < inputs.size(); ++i)
        {
            clockInBox.addItem(inputs[i].name, i + 2);
            if (inputs[i].identifier == engine.getClockInputId())
                inSel = i + 2;
        }
        clockInBox.setSelectedId(inSel, juce::dontSendNotification);
        clockInBox.onChange = [this, inputs]
        {
            const int id = clockInBox.getSelectedId();
            engine.setClockInput(id >= 2 ? inputs[id - 2].identifier : juce::String());
        };
        addAndMakeVisible(clockInBox);

        clockOutBox.addItem("None", 1);
        const auto outputs = juce::MidiOutput::getAvailableDevices();
        int outSel = 1;
        for (int i = 0; i < outputs.size(); ++i)
        {
            clockOutBox.addItem(outputs[i].name, i + 2);
            if (outputs[i].identifier == engine.getClockOutputId())
                outSel = i + 2;
        }
        clockOutBox.setSelectedId(outSel, juce::dontSendNotification);
        clockOutBox.onChange = [this, outputs]
        {
            const int id = clockOutBox.getSelectedId();
            engine.setClockOutput(id >= 2 ? outputs[id - 2].identifier : juce::String());
        };
        addAndMakeVisible(clockOutBox);

        setSize(520, 480);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(12);
        auto midiRow = area.removeFromBottom(52);
        area.removeFromBottom(8);
        selector.setBounds(area);

        auto left = midiRow.removeFromLeft(midiRow.getWidth() / 2 - 6);
        midiRow.removeFromLeft(12);
        auto right = midiRow;

        clockInLabel.setBounds(left.removeFromTop(18));
        clockInBox.setBounds(left);
        clockOutLabel.setBounds(right.removeFromTop(18));
        clockOutBox.setBounds(right);
    }

private:
    studio::StudioEngine& engine;
    juce::AudioDeviceSelectorComponent selector;
    juce::Label clockInLabel, clockOutLabel;
    juce::ComboBox clockInBox, clockOutBox;
};

class StudioMainComponent final : public juce::Component, private juce::Timer
{
public:
    StudioMainComponent()
        : arranger(engine), mixer(engine)
    {
        loadSavedColourTheme();
        setSize(1320, 960);

        if (engine.getNumLanes() == 0)
            engine.addLane();

        engine.onLanesChanged = [this] { refreshLanes(); };

        arrangerBtn.setClickingTogglesState(true);
        trackerBtn.setClickingTogglesState(true);
        arrangerBtn.setRadioGroupId(1);
        trackerBtn.setRadioGroupId(1);
        arrangerBtn.setToggleState(true, juce::dontSendNotification);
        arrangerBtn.onClick = [this] { showTracker(false); };
        trackerBtn.onClick  = [this] { showTracker(true); };

        mixerBtn.setClickingTogglesState(true);
        mixerBtn.setToggleState(showingMixer, juce::dontSendNotification);
        mixerBtn.onClick = [this]
        {
            showingMixer = mixerBtn.getToggleState();
            mixer.setVisible(!showingTracker && showingMixer);
            resized();
        };

        playBtn.setClickingTogglesState(true);
        playBtn.onClick = [this]
        {
            if (engine.isPlaying())
                engine.stop();
            else
                engine.play();
        };

        rewindBtn.onClick = [this] { engine.setPositionBeats(0.0); };

        tempoSlider.setRange(20.0, 300.0, 0.1);
        tempoSlider.setValue(engine.getTempo(), juce::dontSendNotification);
        tempoSlider.setTextValueSuffix(" BPM");
        tempoSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 68, 24);
        tempoSlider.onValueChange = [this] { engine.setTempo(tempoSlider.getValue()); };

        posLabel.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        posLabel.setJustificationType(juce::Justification::centred);

        laneBox.onChange = [this]
        {
            const int idx = laneBox.getSelectedId() - 1;
            if (idx >= 0 && idx != currentLane)
                openLane(idx, -1);
        };

        newBtn.onClick  = [this] { engine.newProject(); };
        openBtn.onClick = [this] { openProject(); };
        saveBtn.onClick = [this] { saveProject(); };
        audioBtn.onClick = [this] { openAudioSettings(); };

        for (size_t i = 0; i < colourThemes.size(); ++i)
            themeBox.addItem(colourThemes[i].name, static_cast<int>(i) + 1);
        themeBox.setSelectedId(currentColourTheme + 1, juce::dontSendNotification);
        themeBox.onChange = [this]
        {
            applyColourTheme(themeBox.getSelectedId() - 1);
            saveColourTheme();
            if (trackerEditor != nullptr)
                trackerEditor->remapColours();
            mixer.refreshTheme();
            applyTopBarColours();
            repaint();
        };

        for (auto* c : std::initializer_list<juce::Component*> {
                 &arrangerBtn, &trackerBtn, &mixerBtn, &laneBox, &rewindBtn, &playBtn, &posLabel,
                 &tempoSlider, &newBtn, &openBtn, &saveBtn, &audioBtn, &themeBox })
            addAndMakeVisible(*c);

        addAndMakeVisible(arranger);
        addAndMakeVisible(mixer);
        trackerViewport.setViewedComponent(nullptr, false);
        addChildComponent(trackerViewport);

        arranger.onEditLane = [this](int lane)
        {
            openLane(lane, -1);
            showTracker(true);
        };
        arranger.onOpenClip = [this](int lane, int pattern)
        {
            openLane(lane, pattern);
            showTracker(true);
        };

        applyTopBarColours();
        refreshLanes();
        startTimerHz(20);
    }

    ~StudioMainComponent() override
    {
        stopTimer();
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
        arrangerBtn.setBounds(top.removeFromLeft(88));
        top.removeFromLeft(4);
        trackerBtn.setBounds(top.removeFromLeft(82));
        top.removeFromLeft(4);
        mixerBtn.setBounds(top.removeFromLeft(68));
        top.removeFromLeft(8);
        laneBox.setBounds(top.removeFromLeft(110));
        top.removeFromLeft(14);

        rewindBtn.setBounds(top.removeFromLeft(36));
        top.removeFromLeft(4);
        playBtn.setBounds(top.removeFromLeft(70));
        top.removeFromLeft(8);
        posLabel.setBounds(top.removeFromLeft(74));
        top.removeFromLeft(8);
        tempoSlider.setBounds(top.removeFromLeft(165));

        themeBox.setBounds(top.removeFromRight(94));
        top.removeFromRight(6);
        audioBtn.setBounds(top.removeFromRight(100));
        top.removeFromRight(10);
        saveBtn.setBounds(top.removeFromRight(60));
        top.removeFromRight(4);
        openBtn.setBounds(top.removeFromRight(60));
        top.removeFromRight(4);
        newBtn.setBounds(top.removeFromRight(56));

        const auto fullBody = getLocalBounds().withTrimmedTop(44);
        auto arrangerBody = fullBody;
        if (showingMixer)
        {
            const int mixerH = juce::jlimit(220, 320, arrangerBody.getHeight() / 3);
            auto mixerArea = arrangerBody.removeFromBottom(mixerH);
            mixer.setBounds(mixerArea);
        }
        arranger.setBounds(arrangerBody);
        trackerViewport.setBounds(fullBody);
        if (trackerEditor != nullptr)
            trackerEditor->setSize(juce::jmax(1100, fullBody.getWidth()), juce::jmax(760, fullBody.getHeight()));
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::spaceKey)
        {
            if (engine.isPlaying()) engine.stop(); else engine.play();
            return true;
        }
        return false;
    }

private:
    void timerCallback() override
    {
        const bool playing = engine.isPlaying();
        playBtn.setToggleState(playing, juce::dontSendNotification);
        playBtn.setButtonText(playing ? "STOP" : "PLAY");

        const double totalBeats = engine.getPositionBeats();
        const int bar = static_cast<int>(totalBeats / studio::beatsPerBar) + 1;
        const int beat = static_cast<int>(std::floor(totalBeats)) % studio::beatsPerBar + 1;
        posLabel.setText(juce::String(bar).paddedLeft('0', 3) + ":" + juce::String(beat), juce::dontSendNotification);

        if (!tempoSlider.isMouseButtonDown())
            tempoSlider.setValue(engine.getTempo(), juce::dontSendNotification);
    }

    void showTracker(bool show)
    {
        showingTracker = show;
        arrangerBtn.setToggleState(!show, juce::dontSendNotification);
        trackerBtn.setToggleState(show, juce::dontSendNotification);
        arranger.setVisible(!show);
        mixer.setVisible(!show && showingMixer);
        trackerViewport.setVisible(show);
        if (show && trackerEditor == nullptr && engine.getNumLanes() > 0)
            openLane(juce::jlimit(0, engine.getNumLanes() - 1, currentLane), -1);
    }

    void openLane(int laneIndex, int selectPattern)
    {
        auto* lane = engine.getLane(laneIndex);
        if (lane == nullptr || lane->processor == nullptr)
            return;

        currentLane = laneIndex;
        laneBox.setSelectedId(laneIndex + 1, juce::dontSendNotification);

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
                                   juce::jmax(760, trackerViewport.getHeight()));
            trackerViewport.setViewedComponent(trackerEditor.get(), false);
        }
    }

    void refreshLanes()
    {
        arranger.lanesChanged();
        mixer.lanesChanged();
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

    void openProject()
    {
        chooser = std::make_unique<juce::FileChooser>("Open FKStracker Studio Project", juce::File(), "*.fks");
        juce::Component::SafePointer<StudioMainComponent> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safe](const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (f.existsAsFile())
                safe->engine.loadProject(f);
        });
    }

    void saveProject()
    {
        chooser = std::make_unique<juce::FileChooser>("Save FKStracker Studio Project", juce::File(), "*.fks");
        juce::Component::SafePointer<StudioMainComponent> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                             [safe](const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            auto f = fc.getResult();
            if (f == juce::File()) return;
            if (!f.hasFileExtension(".fks"))
                f = f.withFileExtension(".fks");
            safe->engine.saveProject(f);
        });
    }

    void openAudioSettings()
    {
        juce::DialogWindow::LaunchOptions opts;
        opts.content.setOwned(new AudioMidiSettingsPanel(engine));
        opts.dialogTitle = "Audio & MIDI Settings";
        opts.dialogBackgroundColour = panel;
        opts.escapeKeyTriggersCloseButton = true;
        opts.useNativeTitleBar = true;
        opts.resizable = false;
        opts.launchAsync();
    }

    void applyTopBarColours()
    {
        for (auto* b : std::initializer_list<juce::TextButton*> {
                 &arrangerBtn, &trackerBtn, &mixerBtn, &rewindBtn, &playBtn, &newBtn, &openBtn, &saveBtn, &audioBtn })
        {
            b->setColour(juce::TextButton::buttonColourId, panelRaised);
            b->setColour(juce::TextButton::buttonOnColourId, accent.darker(0.45f));
            b->setColour(juce::TextButton::textColourOffId, textColour);
            b->setColour(juce::TextButton::textColourOnId, accent);
        }
        posLabel.setColour(juce::Label::textColourId, accent);
        tempoSlider.setColour(juce::Slider::trackColourId, accent);
        tempoSlider.setColour(juce::Slider::thumbColourId, textColour);
        tempoSlider.setColour(juce::Slider::backgroundColourId, panelRaised);
        tempoSlider.setColour(juce::Slider::textBoxTextColourId, textColour);
        tempoSlider.setColour(juce::Slider::textBoxBackgroundColourId, panelRaised);
        tempoSlider.setColour(juce::Slider::textBoxOutlineColourId, lineColour);
        for (auto* box : { &laneBox, &themeBox })
        {
            box->setColour(juce::ComboBox::backgroundColourId, panelRaised);
            box->setColour(juce::ComboBox::textColourId, textColour);
            box->setColour(juce::ComboBox::outlineColourId, lineColour);
            box->setColour(juce::ComboBox::arrowColourId, accent);
        }
    }

    studio::StudioEngine engine;
    studio::ArrangerView arranger;
    studio::MixerView mixer;
    juce::Viewport trackerViewport;
    std::unique_ptr<FrankensteinAudioProcessorEditor> trackerEditor;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::TextButton arrangerBtn { "ARRANGER" };
    juce::TextButton trackerBtn  { "TRACKER" };
    juce::TextButton mixerBtn    { "MIXER" };
    juce::ComboBox laneBox;
    juce::TextButton rewindBtn   { "|<" };
    juce::TextButton playBtn     { "PLAY" };
    juce::Label posLabel;
    juce::Slider tempoSlider;
    juce::TextButton newBtn      { "NEW" };
    juce::TextButton openBtn     { "OPEN" };
    juce::TextButton saveBtn     { "SAVE" };
    juce::TextButton audioBtn    { "AUDIO / MIDI" };
    juce::ComboBox themeBox;

    int currentLane = 0;
    bool showingTracker = false;
    bool showingMixer = true;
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
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }

    void closeButtonPressed() override
    {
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

    void initialise(const juce::String&) override
    {
        mainWindow = std::make_unique<MainWindow>(getApplicationName());
    }

    void shutdown() override
    {
        mainWindow.reset();
    }

    void systemRequestedQuit() override
    {
        quit();
    }

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION(FKStrackerStudioApplication)