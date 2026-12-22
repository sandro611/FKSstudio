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
#include "AutomationPanel.h"
#include "../Editor.h"
#include "../Shared.h"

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

class AudioPrefsTab final : public juce::Component
{
public:
    AudioPrefsTab(studio::StudioEngine& engineToUse, bool gpuEnabled, std::function<void(bool)> onGpuToggled)
        : engine(engineToUse),
          selector(engineToUse.deviceManager, 0, 32, 2, 2, false, false, true, false)
    {
        addAndMakeVisible(selector);

        setDefaultBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        setDefaultBtn.setColour(juce::TextButton::textColourOffId, accent);
        setDefaultBtn.setTooltip("Save the current audio device, sample rate, and buffer size as the startup default");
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
        gpuToggle.setTooltip("Offloads timeline, waveform, piano roll, and meter drawing to the GPU to leave more CPU headroom for audio and VST3 plugins");
        gpuToggle.onClick = [this, onGpuToggled = std::move(onGpuToggled)]
        {
            if (onGpuToggled)
                onGpuToggled(gpuToggle.getToggleState());
        };
        addAndMakeVisible(gpuToggle);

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
        auto footer = area.removeFromBottom(82);
        selector.setBounds(area);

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
    juce::TextButton setDefaultBtn { "SET AS DEFAULT" };
    juce::Label defaultStatusLabel;
    juce::ToggleButton gpuToggle;
    juce::Label gpuNote;
};

class MidiPrefsTab final : public juce::Component
{
public:
    explicit MidiPrefsTab(studio::StudioEngine& engineToUse) : engine(engineToUse)
    {
        clockInLabel.setText("MIDI CLOCK IN", juce::dontSendNotification);
        clockInLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        clockInLabel.setColour(juce::Label::textColourId, textColour);
        addAndMakeVisible(clockInLabel);

        clockOutLabel.setText("MIDI CLOCK OUT", juce::dontSendNotification);
        clockOutLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        clockOutLabel.setColour(juce::Label::textColourId, textColour);
        addAndMakeVisible(clockOutLabel);

        hintLabel.setText("Select a MIDI Clock In device to slave tempo and transport to external hardware/software. "
                          "Select a MIDI Clock Out device to send 24 PPQN clock, Start, Continue, and Stop.",
                          juce::dontSendNotification);
        hintLabel.setFont(juce::Font(juce::FontOptions(11.0f)));
        hintLabel.setColour(juce::Label::textColourId, dimText);
        addAndMakeVisible(hintLabel);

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
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(18);
        clockInLabel.setBounds(area.removeFromTop(18));
        clockInBox.setBounds(area.removeFromTop(28));
        area.removeFromTop(16);
        clockOutLabel.setBounds(area.removeFromTop(18));
        clockOutBox.setBounds(area.removeFromTop(28));
        area.removeFromTop(18);
        hintLabel.setBounds(area.removeFromTop(48));
    }

private:
    studio::StudioEngine& engine;
    juce::Label clockInLabel, clockOutLabel, hintLabel;
    juce::ComboBox clockInBox, clockOutBox;
};

class PluginsPrefsTab final : public juce::Component
{
public:
    explicit PluginsPrefsTab(studio::StudioEngine& engineToUse)
        : engine(engineToUse),
          dirModel([this]() -> const juce::StringArray& { return dirs; }),
          pluginModel([this]() -> const juce::StringArray& { return pluginNames; })
    {
        dirsLabel.setText("VST3 PLUGIN DIRECTORIES (plus OS default folders)", juce::dontSendNotification);
        dirsLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        dirsLabel.setColour(juce::Label::textColourId, textColour);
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

            juce::Component::SafePointer<PluginsPrefsTab> safe(this);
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
        {
            b->setColour(juce::TextButton::buttonColourId, panelRaised);
            b->setColour(juce::TextButton::textColourOffId, textColour);
            addAndMakeVisible(*b);
        }
        scanBtn.setColour(juce::TextButton::textColourOffId, accent);

        pluginsLabel.setText("DISCOVERED VST3 PLUGINS", juce::dontSendNotification);
        pluginsLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        pluginsLabel.setColour(juce::Label::textColourId, textColour);
        addAndMakeVisible(pluginsLabel);

        pluginList.setModel(&pluginModel);
        pluginList.setColour(juce::ListBox::backgroundColourId, background);
        addAndMakeVisible(pluginList);

        statusLabel.setFont(juce::Font(juce::FontOptions(11.0f)));
        statusLabel.setColour(juce::Label::textColourId, dimText);
        addAndMakeVisible(statusLabel);

        refresh();
    }

    ~PluginsPrefsTab() override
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
        dirsLabel.setBounds(area.removeFromTop(18));
        area.removeFromTop(4);
        dirList.setBounds(area.removeFromTop(120));
        area.removeFromTop(8);

        auto btnRow = area.removeFromTop(26);
        addBtn.setBounds(btnRow.removeFromLeft(110));
        btnRow.removeFromLeft(6);
        removeBtn.setBounds(btnRow.removeFromLeft(100));
        btnRow.removeFromLeft(6);
        clearBlacklistBtn.setBounds(btnRow.removeFromLeft(130));
        scanBtn.setBounds(btnRow.removeFromRight(140));

        area.removeFromTop(12);
        pluginsLabel.setBounds(area.removeFromTop(18));
        area.removeFromTop(4);
        statusLabel.setBounds(area.removeFromBottom(18));
        area.removeFromBottom(4);
        pluginList.setBounds(area);
    }

private:
    void refresh()
    {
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

    void chooseDirectory()
    {
        chooser = std::make_unique<juce::FileChooser>("Add VST3 Plugin Directory", juce::File());
        juce::Component::SafePointer<PluginsPrefsTab> safe(this);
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
            "TOP BAR & NAVIGATION\n"
            "  ARRANGER / TRACKER / BAKE   Switch between the timeline, the 8-track tracker, and offline export.\n"
            "  MIXER                       Toggle the bottom mixer dock inside the Arranger page.\n"
            "  Scale (AUTO / 65%-150%)     Scales the entire Studio UI. AUTO adapts to smaller screens.\n"
            "  UNDO / REDO                 40-step undo/redo stack for arranger edits (Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z).\n"
            "  Lane selector               Pick the active lane to edit in the Tracker page.\n"
            "  |< / PLAY / STOP            Rewind to bar 1 or start/stop transport (Spacebar).\n"
            "  BPM slider                  Project tempo (20.0-300.0 BPM).\n"
            "  NEW / OPEN / SAVE           Create, load, or save .fks studio projects.\n"
            "  PREFERENCES                 Open Audio (incl. ASIO on Windows), MIDI Clock, Plugins, and this Manual.\n"
            "  Theme selector              Switch colour themes across all pages, Mixer, Piano Roll, and Audio panel.\n"
            "\n"
            "MOUSE WHEEL + MODIFIER CONTROLS\n"
            "  Arranger Timeline:\n"
            "    Wheel                     Scroll the timeline horizontally.\n"
            "    Ctrl / Cmd + Wheel        Zoom timeline horizontally around the mouse cursor.\n"
            "    Alt + Drag / Resize       Snap clip moves and edge resizes to 1 beat instead of 1 bar.\n"
            "\n"
            "  Tracker Grid:\n"
            "    Wheel                     Scroll the pattern grid vertically.\n"
            "    Shift + Wheel             Transpose the note under the cursor (or default input note) by +/-1 semitone.\n"
            "    Alt + Wheel               Adjust velocity of the note under the cursor (+/-5, range 1-127).\n"
            "    Ctrl / Cmd + Wheel        Cycle the sample slice index on the note under the cursor.\n"
            "    Effect Key + Wheel        Hold an effect key and scroll to adjust its parameters live.\n"
            "                              The command column highlights with an accent pill and floating badge.\n"
            "                              Tap the same effect key again to cycle to its next parameter.\n"
            "    Right-click / Alt-click   Clear the clicked cell in the Tracker grid.\n"
            "    Ctrl / Cmd + Drag         Copy the dragged cell instead of moving it.\n"
            "\n"
            "KEYBOARD SHORTCUTS\n"
            "  Global / Studio:\n"
            "    Space                     Play / Stop transport.\n"
            "    Ctrl / Cmd + Z            Undo last arranger action.\n"
            "    Ctrl / Cmd + Y            Redo arranger action.\n"
            "    Ctrl / Cmd + Shift + Z    Redo arranger action.\n"
            "\n"
            "  Arranger:\n"
            "    Delete / Backspace        Delete selected clip.\n"
            "    Double-click MIDI/VST     Open the Piano Roll dock at the bottom.\n"
            "    Double-click Audio clip   Open the Audio Clip Controls dock at the bottom.\n"
            "    Drag audio from PC        Drop .wav/.aiff/.flac/.ogg/.mp3/.m4a onto an audio lane\n"
            "                              (or below the last lane to create a new audio lane).\n"
            "    Click iteration 1-4       Jump straight to that clip iteration in the Tracker.\n"
            "\n"
            "  Tracker:\n"
            "    Delete / Backspace        Clear selected cell.\n"
            "    Ctrl / Cmd + C / V        Copy / Paste selected cell.\n"
            "    Ctrl / Cmd + Z            Undo tracker edit.\n"
            "    Ctrl / Cmd + Y / Shift+Z  Redo tracker edit.\n"
            "    Enter                     Apply selected effect command to the current line.\n"
            "    Up / Down arrows          Step through the effect command list.\n"
            "    Click iter square 1-4     Edit that independent clip iteration (click again for main clip).\n"
            "    Right-click iter 1-4      Menu to reset the iteration back to following the main clip.\n"
            "\n"
            "  Piano Roll (MIDI / VST Lanes):\n"
            "    Shift + Click / S         Split note at cursor (Shift+Click) or in half (S / SPLIT).\n"
            "    Right-click note          Menu: Split, Extend, Shorten, Duplicate, Cut, Copy, Delete.\n"
            "    Ctrl+X / C / V            Cut / Copy / Paste note.\n"
            "    + / - or Left / Right     Extend (EXT) / Shorten (SHR) selected note by snap step.\n"
            "    Alt + Wheel               Adjust velocity of the note under the cursor (+/-5, range 1-127).\n"
            "    Delete / Backspace        Delete selected note.\n"
            "\n"
            "TRACKER EFFECT KEYS (PRESS TO APPLY, HOLD + WHEEL TO ADJUST)\n"
            "  1 / X   Extend              Slice count (0 = off, 1-6).\n"
            "  2       Vibrato             Speed (0-15), Depth (0-15).\n"
            "  3       Arpeggio            First semitone (0-15), Second semitone (0-15).\n"
            "  4       Roll                Repeats/line (1-15), Lines (1-15), Volume step %, Pitch step, Gate %.\n"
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
            "  SMO (Solo Memo)             Save/recall per-clip solo state.\n"
            "  MMO (Mute Memo)             Save/recall per-clip mute state.\n"
            "\n"
            "ARRANGER LANES & DOCKED EDITORS\n"
            "  Up to 8 lanes (Tracker, Audio, MIDI, VST). Each lane has Mute (M), Solo (S), and Edit/Roll buttons.\n"
            "  Piano Roll (MIDI & VST)     Matches the Tracker grid look. Use INST: SELECT VST... to load,\n"
            "                              browse, open the editor of, or remove the lane's VST3 instrument.\n"
            "                              Includes SNAP, VEL slider, CLEAR, and close (X).\n"
            "  Audio Clip Controls         Live waveform preview with Gain, Stretch, Offset sliders,\n"
            "                              Reverse & Sync toggles, and LOAD / SPLIT / COPY / JOIN / DEL / X.\n"
            "  Mixer                       Per-lane Gain, Pan, Mute, Solo, peak meters, VST3 FX rack, and Master.\n"
            "\n"
            "BAKE PAGE (OFFLINE EXPORT)\n"
            "  Renders the whole arrangement to a single file.\n"
            "  Formats                     WAV 16/24/32-bit float, AIFF 16/24-bit, FLAC 16/24-bit,\n"
            "                              Ogg Vorbis (64-500 kbps). MP3 is not offered (no encoder included).\n"
            "  Sample Rate & Tail          44.1 / 48 / 88.2 / 96 kHz, plus 0-16 s tail after the last clip.\n"
            "  Loudness (BS.1770-4/R128)   Streaming (-14 LUFS), Podcast (-16 LUFS), Club (-9 LUFS),\n"
            "                              Live broadcast (-23 LUFS), or Raw (no loudness change).\n"
            "  Peak Limiter & Dither       Look-ahead peak limiter keeps sample peaks under -1 dBFS.\n"
            "                              16-bit files automatically apply TPDF dither.\n"
            "  Metadata Tags               Title, Artist, Album, Genre, Year, Comment\n"
            "                              (written to WAV, FLAC, and Ogg Vorbis; AIFF holds no tags here).\n"
            "  EXPORT                      Renders, normalizes, writes the file, and reports LUFS & peak dBFS.\n"
            "\n"
            "PREFERENCES TABS\n"
            "  AUDIO                       Select driver (incl. ASIO on Windows), device, sample rate, buffer size.\n"
            "  MIDI                        Choose MIDI Clock In (slave) and MIDI Clock Out (24 PPQN master).\n"
            "  PLUGINS                     Manage VST3 search folders and scan plugins safely.\n"
            "  MANUAL                      This reference guide.\n";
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
        tabs.addTab("PLUGINS", panelRaised, new PluginsPrefsTab(engineToUse), true);
        tabs.addTab("MANUAL", panelRaised, new ManualPrefsTab(), true);
        addAndMakeVisible(tabs);
        setSize(680, 560);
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

class TransportSymbolButton final : public juce::Button
{
public:
    enum class Symbol { playStop, rec, recAuto, loop };

    TransportSymbolButton(const juce::String& name, Symbol sym)
        : juce::Button(name), symbol(sym)
    {
        setClickingTogglesState(true);
    }

    void setColours(juce::Colour bg, juce::Colour bgOn, juce::Colour fg, juce::Colour fgOn)
    {
        colBg = bg;
        colBgOn = bgOn;
        colFg = fg;
        colFgOn = fgOn;
        repaint();
    }

    void setActiveRecording(bool isRec)
    {
        if (activeRecording != isRec)
        {
            activeRecording = isRec;
            repaint();
        }
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        const bool on = getToggleState();
        juce::Colour bg = on ? colBgOn : colBg;
        if (down)
            bg = bg.darker(0.18f);
        else if (highlighted)
            bg = bg.brighter(0.10f);

        g.setColour(bg);
        g.fillRoundedRectangle(bounds, 4.0f);
        g.setColour(on ? colFgOn.withAlpha(0.65f) : lineColour);
        g.drawRoundedRectangle(bounds, 4.0f, 1.0f);

        const juce::Colour fg = on ? colFgOn : colFg;
        const auto cx = bounds.getCentreX();
        const auto cy = bounds.getCentreY();
        g.setColour(fg);

        switch (symbol)
        {
            case Symbol::playStop:
            {
                if (on)
                {
                    // Stop square
                    g.fillRoundedRectangle(cx - 5.0f, cy - 5.0f, 10.0f, 10.0f, 1.2f);
                }
                else
                {
                    // Play triangle
                    juce::Path p;
                    p.addTriangle(cx - 4.5f, cy - 6.0f, cx - 4.5f, cy + 6.0f, cx + 6.0f, cy);
                    g.fillPath(p);
                }
                break;
            }
            case Symbol::rec:
            {
                const float r = activeRecording ? 6.0f : 5.2f;
                g.setColour(on ? juce::Colours::white : juce::Colour(0xffe04848));
                g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
                if (on && !activeRecording)
                {
                    g.setColour(juce::Colours::white.withAlpha(0.85f));
                    g.drawEllipse(cx - 7.8f, cy - 7.8f, 15.6f, 15.6f, 1.2f);
                }
                break;
            }
            case Symbol::recAuto:
            {
                // Small red rec dot + automation curve underneath
                const juce::Colour dotCol = on ? juce::Colours::white : juce::Colour(0xffe04848);
                g.setColour(dotCol);
                g.fillEllipse(cx - 3.6f, cy - 6.8f, 7.2f, 7.2f);
                juce::Path curve;
                curve.startNewSubPath(cx - 7.5f, cy + 5.8f);
                curve.lineTo(cx - 2.0f, cy + 2.5f);
                curve.lineTo(cx + 3.0f, cy + 6.0f);
                curve.lineTo(cx + 7.5f, cy + 1.8f);
                g.setColour(on ? juce::Colours::white : fg);
                g.strokePath(curve, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.fillEllipse(cx - 3.6f, cy + 1.0f, 3.2f, 3.2f);
                g.fillEllipse(cx + 1.4f, cy + 4.4f, 3.2f, 3.2f);
                break;
            }
            case Symbol::loop:
            {
                juce::Path arc;
                arc.addRoundedRectangle(cx - 7.0f, cy - 4.8f, 14.0f, 9.6f, 3.8f);
                g.strokePath(arc, juce::PathStrokeType(1.6f));
                // Right arrow head on top edge
                juce::Path a1;
                a1.addTriangle(cx + 1.5f, cy - 7.3f, cx + 1.5f, cy - 2.3f, cx + 5.2f, cy - 4.8f);
                g.fillPath(a1);
                // Left arrow head on bottom edge
                juce::Path a2;
                a2.addTriangle(cx - 1.5f, cy + 2.3f, cx - 1.5f, cy + 7.3f, cx - 5.2f, cy + 4.8f);
                g.fillPath(a2);
                break;
            }
        }
    }

private:
    Symbol symbol;
    bool activeRecording = false;
    juce::Colour colBg   { 0xff222832 };
    juce::Colour colBgOn { 0xff3b5250 };
    juce::Colour colFg   { 0xffe6e9ef };
    juce::Colour colFgOn { 0xff4ecdc4 };
};

class StudioMainComponent final : public juce::Component, private juce::Timer
{
public:
    StudioMainComponent()
        : arranger(engine), sequencesView(engine), mixer(engine), pianoRoll(engine), audioClipPanel(engine), automationPanel(engine), bakeView(engine)
    {
        loadSavedColourTheme();
        setSize(1320, 960);

        if (engine.getNumLanes() == 0)
            engine.addLane();

        engine.onLanesChanged = [this] { refreshLanes(); automationPanel.refreshParameterList(); };
        engine.onAutomationChanged = [this] { automationPanel.refreshLaneList(); };

        arrangerBtn.setClickingTogglesState(true);
        seqBtn.setClickingTogglesState(true);
        trackerBtn.setClickingTogglesState(true);
        bakeBtn.setClickingTogglesState(true);
        arrangerBtn.setRadioGroupId(1);
        seqBtn.setRadioGroupId(1);
        trackerBtn.setRadioGroupId(1);
        bakeBtn.setRadioGroupId(1);
        trackerBtn.setToggleState(true, juce::dontSendNotification);
        seqBtn.setTooltip("Live Sequences (Bitwig-style horizontal clip grid linked to every lane's instrument and FX)");
        arrangerBtn.onClick = [this] { showPage(ActivePage::arranger); };
        seqBtn.onClick      = [this] { showPage(ActivePage::sequences); };
        trackerBtn.onClick  = [this] { showPage(ActivePage::tracker); };
        bakeBtn.onClick     = [this] { showPage(ActivePage::bake); };

        mixerBtn.setClickingTogglesState(true);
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
            mixer.setVisible(activePage == ActivePage::arranger && showingMixer && !showingPianoRoll && !showingAudioControls && !showingAutomation);
            resized();
        };

        autoBtn.setClickingTogglesState(true);
        autoBtn.setTooltip("Show or hide the Automation Lanes panel");
        autoBtn.onClick = [this]
        {
            showingAutomation = autoBtn.getToggleState();
            if (showingAutomation)
            {
                showingPianoRoll = false;
                showingAudioControls = false;
                pianoRoll.setVisible(false);
                audioClipPanel.setVisible(false);
                mixer.setVisible(false);
                automationPanel.refreshParameterList();
                automationPanel.refreshLaneList();
            }
            else
            {
                mixer.setVisible(activePage == ActivePage::arranger && showingMixer && !showingPianoRoll && !showingAudioControls);
            }
            automationPanel.setVisible(activePage == ActivePage::arranger && showingAutomation);
            resized();
        };

        recBtn.setTooltip("Arm recording: press Play to record audio inputs on audio lanes and MIDI notes on MIDI/VST lanes");
        recBtn.onClick = [this]
        {
            engine.setRecordArmed(recBtn.getToggleState());
        };

        recAutoBtn.setTooltip("Record ONLY automation while playing (does not overwrite MIDI or audio clips)");
        recAutoBtn.onClick = [this]
        {
            engine.setAutoRecordOnly(recAutoBtn.getToggleState());
            automationPanel.syncRecordOnlyButton();
        };

        loopBtn.setTooltip("Toggle loop playback between the two ruler loop markers (double-click loop bar on ruler)");
        loopBtn.onClick = [this]
        {
            engine.setLoopEnabled(loopBtn.getToggleState());
            arranger.repaint();
        };

        playBtn.setTooltip("Play / Stop (Space)");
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

        cpuMeter.setTooltip("Audio engine CPU utilization");
        newBtn.onClick    = [this] { currentProjectFile = juce::File(); engine.newProject(); updateWindowTitle(); };
        openBtn.onClick   = [this] { openProject(); };
        saveBtn.onClick   = [this] { saveProject(); };
        saveAsBtn.onClick = [this] { saveProjectAs(); };
        audioBtn.onClick = [this] { openAudioSettings(); };

        onTopBtn.setClickingTogglesState(true);
        onTopBtn.setToggleState(false, juce::dontSendNotification);
        onTopBtn.setTooltip("ON: DAW stays always on top. OFF: VST plugin windows stay on top and DAW sits in the background");
        onTopBtn.onClick = [this]
        {
            const bool dawOnTop = onTopBtn.getToggleState();
            if (auto* top = findParentComponentOfClass<juce::DocumentWindow>())
                top->setAlwaysOnTop(dawOnTop);
            engine.setPluginsAlwaysOnTop(!dawOnTop);
        };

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
            pianoRoll.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
            audioClipPanel.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
            sequencesView.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
            bakeView.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
            applyTopBarColours();
            repaint();
        };

        scaleBox.addItem("AUTO", 1);
        scaleBox.addItem("65%", 2);
        scaleBox.addItem("75%", 3);
        scaleBox.addItem("85%", 4);
        scaleBox.addItem("100%", 5);
        scaleBox.addItem("115%", 6);
        scaleBox.addItem("125%", 7);
        scaleBox.addItem("150%", 8);
        scaleBox.setTooltip("UI scale (AUTO adjusts automatically for small screens)");
        scaleBox.setSelectedId(1, juce::dontSendNotification);
        scaleBox.onChange = [this] { applyStudioScale(scaleBox.getSelectedId()); };
        addAndMakeVisible(scaleBox);
        undoBtn.setTooltip("Undo last arranger action (Ctrl+Z)");
        redoBtn.setTooltip("Redo arranger action (Ctrl+Y / Ctrl+Shift+Z)");
        undoBtn.onClick = [this] { performUndo(); };
        redoBtn.onClick = [this] { performRedo(); };
        addAndMakeVisible(undoBtn);
        addAndMakeVisible(redoBtn);
        applyStudioScale(1);

        for (auto* c : std::initializer_list<juce::Component*> {
                 &arrangerBtn, &seqBtn, &trackerBtn, &bakeBtn, &mixerBtn, &autoBtn, &laneBox, &rewindBtn, &playBtn, &recBtn, &recAutoBtn, &loopBtn, &posLabel,
                 &tempoSlider, &cpuMeter, &newBtn, &openBtn, &saveBtn, &saveAsBtn, &audioBtn, &onTopBtn, &themeBox })
            addAndMakeVisible(*c);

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

        arranger.onEditLane = [this](int lane)
        {
            openLane(lane, -1);
            showTracker(true);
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
            showTracker(false);
            mixer.setVisible(false);
            audioClipPanel.setVisible(true);
            resized();
        };

        loadGpuUiSetting();
        applyTopBarColours();
        refreshLanes();
        showPage(ActivePage::tracker);
        startTimerHz(20);
    }

    ~StudioMainComponent() override
    {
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
        trackerBtn.setBounds(top.removeFromLeft(78));
        top.removeFromLeft(4);
        arrangerBtn.setBounds(top.removeFromLeft(84));
        top.removeFromLeft(4);
        seqBtn.setBounds(top.removeFromLeft(46));
        top.removeFromLeft(4);
        mixerBtn.setBounds(top.removeFromLeft(58));
        top.removeFromLeft(4);
        bakeBtn.setBounds(top.removeFromLeft(58));
        top.removeFromLeft(4);
        autoBtn.setBounds(top.removeFromLeft(56));
        top.removeFromLeft(6);
        scaleBox.setBounds(top.removeFromLeft(70));
        top.removeFromLeft(6);
        undoBtn.setBounds(top.removeFromLeft(48));
        top.removeFromLeft(3);
        redoBtn.setBounds(top.removeFromLeft(48));
        top.removeFromLeft(8);
        laneBox.setBounds(top.removeFromLeft(110));
        top.removeFromLeft(14);

        rewindBtn.setBounds(top.removeFromLeft(36));
        top.removeFromLeft(4);
        playBtn.setBounds(top.removeFromLeft(36));
        top.removeFromLeft(4);
        recBtn.setBounds(top.removeFromLeft(36));
        top.removeFromLeft(4);
        recAutoBtn.setBounds(top.removeFromLeft(36));
        top.removeFromLeft(4);
        loopBtn.setBounds(top.removeFromLeft(36));
        top.removeFromLeft(8);
        posLabel.setBounds(top.removeFromLeft(74));
        top.removeFromLeft(8);
        tempoSlider.setBounds(top.removeFromLeft(165));

        themeBox.setBounds(top.removeFromRight(94));
        top.removeFromRight(6);
        onTopBtn.setBounds(top.removeFromRight(62));
        top.removeFromRight(4);
        audioBtn.setBounds(top.removeFromRight(92));
        top.removeFromRight(8);
        saveAsBtn.setBounds(top.removeFromRight(68));
        top.removeFromRight(4);
        saveBtn.setBounds(top.removeFromRight(54));
        top.removeFromRight(4);
        openBtn.setBounds(top.removeFromRight(54));
        top.removeFromRight(4);
        newBtn.setBounds(top.removeFromRight(50));
        top.removeFromRight(8);
        cpuMeter.setBounds(top.removeFromRight(72));

        const auto fullBody = getLocalBounds().withTrimmedTop(44);
        auto arrangerBody = fullBody;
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
        sequencesView.setBounds(fullBody);
        trackerViewport.setBounds(fullBody);
        bakeView.setBounds(fullBody);
        if (trackerEditor != nullptr)
            trackerEditor->setSize(juce::jmax(1100, fullBody.getWidth()), juce::jmax(640, fullBody.getHeight()));
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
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
            if (engine.isPlaying()) engine.stop(); else engine.play();
            return true;
        }
        if (key.getKeyCode() == juce::KeyPress::numberPadDecimalPoint || key.getTextCharacter() == '.')
        {
            engine.setPositionBeats(0.0);
            return true;
        }
        return false;
    }

private:
    enum class ActivePage { arranger, sequences, tracker, bake };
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
        engine.recordAutomationTick();

        const double totalBeats = engine.getPositionBeats();
        const int bar = static_cast<int>(totalBeats / studio::beatsPerBar) + 1;
        const int beat = static_cast<int>(std::floor(totalBeats)) % studio::beatsPerBar + 1;
        posLabel.setText(juce::String(bar).paddedLeft('0', 3) + ":" + juce::String(beat), juce::dontSendNotification);

        undoBtn.setEnabled(engine.canUndo());
        redoBtn.setEnabled(engine.canRedo());
        if (!tempoSlider.isMouseButtonDown())
            tempoSlider.setValue(engine.getTempo(), juce::dontSendNotification);
        cpuMeter.setCpuUsage(engine.deviceManager.getCpuUsage());
        updateWindowTitle();
    }

    void showTracker(bool show)
    {
        showPage(show ? ActivePage::tracker : ActivePage::arranger);
    }

    void showPage(ActivePage page)
    {
        activePage = page;
        const bool isArranger  = (page == ActivePage::arranger);
        const bool isSequences = (page == ActivePage::sequences);
        const bool isTracker   = (page == ActivePage::tracker);
        const bool isBake      = (page == ActivePage::bake);
        showingTracker = isTracker;

        arrangerBtn.setToggleState(isArranger, juce::dontSendNotification);
        seqBtn.setToggleState(isSequences, juce::dontSendNotification);
        trackerBtn.setToggleState(isTracker, juce::dontSendNotification);
        bakeBtn.setToggleState(isBake, juce::dontSendNotification);

        arranger.setVisible(isArranger);
        sequencesView.setVisible(isSequences);
        pianoRoll.setVisible(isArranger && showingPianoRoll);
        audioClipPanel.setVisible(isArranger && showingAudioControls);
        automationPanel.setVisible(isArranger && showingAutomation && !showingPianoRoll && !showingAudioControls);
        mixer.setVisible(isArranger && showingMixer && !showingPianoRoll && !showingAudioControls && !showingAutomation);
        trackerViewport.setVisible(isTracker);
        bakeView.setVisible(isBake);

        if (isSequences)
            sequencesView.lanesChanged();

        if (isTracker && trackerEditor == nullptr && engine.getNumLanes() > 0)
            openLane(juce::jlimit(0, engine.getNumLanes() - 1, currentLane), -1);
        if (isBake)
            bakeView.refreshInfo();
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
    void requestClose()
    {
        if (!engine.hasUnsavedChanges())
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
            return;
        }
        juce::Component::SafePointer<StudioMainComponent> safe(this);
        juce::AlertWindow::showYesNoCancelBox(
            juce::MessageBoxIconType::QuestionIcon,
            "Unsaved Changes",
            "You have unsaved changes. Do you want to save before closing?",
            "Save", "Don't Save", "Cancel",
            this,
            juce::ModalCallbackFunction::create([safe](int result)
            {
                if (safe == nullptr)
                    return;
                if (result == 1) // Save
                    safe->saveProject(true);
                else if (result == 2) // Don't Save
                    juce::JUCEApplication::getInstance()->systemRequestedQuit();
                // result == 0: Cancel -> keep app open
            }));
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

    void openProject()
    {
        chooser = std::make_unique<juce::FileChooser>("Open FKStracker Studio Project", currentProjectFile, "*.fks");
        juce::Component::SafePointer<StudioMainComponent> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safe](const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (f.existsAsFile() && safe->engine.loadProject(f))
            {
                safe->currentProjectFile = f;
                safe->updateWindowTitle();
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
                    juce::JUCEApplication::getInstance()->systemRequestedQuit();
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
                safe->updateWindowTitle();
                if (quitAfterSave)
                    juce::JUCEApplication::getInstance()->systemRequestedQuit();
            }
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

    void applyTopBarColours()
    {
        for (auto* b : std::initializer_list<juce::TextButton*> {
                 &arrangerBtn, &seqBtn, &trackerBtn, &bakeBtn, &mixerBtn, &undoBtn, &redoBtn, &rewindBtn, &newBtn, &openBtn, &saveBtn, &saveAsBtn, &audioBtn, &onTopBtn })
        {
            b->setColour(juce::TextButton::buttonColourId, panelRaised);
            b->setColour(juce::TextButton::buttonOnColourId, accent.darker(0.45f));
            b->setColour(juce::TextButton::textColourOffId, textColour);
            b->setColour(juce::TextButton::textColourOnId, accent);
        }
        playBtn.setColours(panelRaised, accent.darker(0.45f), textColour, accent);
        recBtn.setColours(panelRaised, juce::Colour(0xffc93b3b), textColour, juce::Colours::white);
        recAutoBtn.setColours(panelRaised, juce::Colour(0xffc93b3b), textColour, juce::Colours::white);
        loopBtn.setColours(panelRaised, accent.darker(0.45f), textColour, accent);
        posLabel.setColour(juce::Label::textColourId, accent);
        scaleBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
        scaleBox.setColour(juce::ComboBox::textColourId, textColour);
        scaleBox.setColour(juce::ComboBox::outlineColourId, lineColour);
        tempoSlider.setColour(juce::Slider::trackColourId, accent);
        tempoSlider.setColour(juce::Slider::thumbColourId, textColour);
        tempoSlider.setColour(juce::Slider::backgroundColourId, panelRaised);
        tempoSlider.setColour(juce::Slider::textBoxTextColourId, textColour);
        tempoSlider.setColour(juce::Slider::textBoxBackgroundColourId, panelRaised);
        tempoSlider.setColour(juce::Slider::textBoxOutlineColourId, lineColour);
        pianoRoll.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
        audioClipPanel.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
        sequencesView.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
        bakeView.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
        for (auto* box : { &laneBox, &themeBox, &scaleBox })
        {
            box->setColour(juce::ComboBox::backgroundColourId, panelRaised);
            box->setColour(juce::ComboBox::textColourId, textColour);
            box->setColour(juce::ComboBox::outlineColourId, lineColour);
            box->setColour(juce::ComboBox::arrowColourId, accent);
        }
    }

    studio::StudioEngine engine;
    studio::ArrangerView arranger;
    studio::SequencesView sequencesView;
    studio::MixerView mixer;
    studio::PianoRollView pianoRoll;
    studio::AudioClipPanel audioClipPanel;
    studio::AutomationPanel automationPanel;
    studio::BakeView bakeView;
    juce::Viewport trackerViewport;
    std::unique_ptr<FrankensteinAudioProcessorEditor> trackerEditor;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::TextButton arrangerBtn { "ARRANGER" };
    juce::TextButton seqBtn      { "SEQ" };
    juce::TextButton trackerBtn  { "TRACKER" };
    juce::TextButton bakeBtn     { "BAKE" };
    juce::TextButton mixerBtn    { "MIXER" };
    juce::TextButton autoBtn     { "AUTO" };
    juce::ComboBox laneBox;
    juce::ComboBox scaleBox;
    juce::TextButton rewindBtn   { "|<" };
    TransportSymbolButton playBtn    { "PLAY", TransportSymbolButton::Symbol::playStop };
    TransportSymbolButton recBtn     { "REC", TransportSymbolButton::Symbol::rec };
    TransportSymbolButton recAutoBtn { "REC AUTO", TransportSymbolButton::Symbol::recAuto };
    TransportSymbolButton loopBtn    { "LOOP", TransportSymbolButton::Symbol::loop };
    juce::Label posLabel;
    juce::Slider tempoSlider;
    juce::TextButton undoBtn     { "UNDO" };
    juce::TextButton redoBtn     { "REDO" };
    CpuMeter cpuMeter;
    juce::TextButton newBtn      { "NEW" };
    juce::TextButton openBtn     { "OPEN" };
    juce::TextButton saveBtn     { "SAVE" };
    juce::TextButton saveAsBtn   { "SAVE AS" };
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
    juce::TextButton audioBtn    { "PREFERENCES" };
    juce::TextButton onTopBtn    { "ON TOP" };
    juce::ComboBox themeBox;

    int currentLane = 0;
    bool showingTracker = false;
    bool showingMixer = true;
    bool showingPianoRoll = false;
    bool showingAudioControls = false;
    bool showingAutomation = false;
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
        quit();
    }

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION(FKStrackerStudioApplication)