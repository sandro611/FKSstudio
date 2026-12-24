#include "MixerView.h"
#include "../Shared.h"
#include <cstring>

namespace studio
{
namespace
{
constexpr int stripWidth = 152;
constexpr int masterStripWidth = 156;
constexpr int slotRowHeight = 19;
constexpr int slotRowGap = 2;

juce::String formatDb(float linearGain)
{
    if (linearGain <= 0.0001f)
        return "-inf";
    const float db = juce::Decibels::gainToDecibels(linearGain, -60.0f);
    if (db > 0.0f)
        return "+" + juce::String(db, 1) + "dB";
    return juce::String(db, 1) + "dB";
}
} // namespace

//  ---- LevelMeter --------------------------------------------------------------------------------

float LevelMeter::toNormalisedDb(float linear)
{
    if (linear <= 0.0001f)
        return 0.0f;
    const float db = juce::Decibels::gainToDecibels(linear, -60.0f);
    return juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 66.0f); // -60 dB .. +6 dB
}

void LevelMeter::pushPeaks(float newL, float newR)
{
    const float prevL = levelL;
    const float prevR = levelR;

    levelL = juce::jmax(newL, levelL * 0.86f);
    levelR = juce::jmax(newR, levelR * 0.86f);

    if (levelL >= holdL) { holdL = levelL; holdTicksL = 18; }
    else if (holdTicksL > 0) { --holdTicksL; }
    else { holdL *= 0.92f; }

    if (levelR >= holdR) { holdR = levelR; holdTicksR = 18; }
    else if (holdTicksR > 0) { --holdTicksR; }
    else { holdR *= 0.92f; }

    if (std::abs(levelL - prevL) > 0.001f || std::abs(levelR - prevR) > 0.001f
        || holdTicksL == 17 || holdTicksR == 17 || holdL > 0.002f || holdR > 0.002f)
    {
        repaint();
    }
}

void LevelMeter::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(background.darker(0.35f));
    g.fillRoundedRectangle(bounds, 2.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(bounds, 2.0f, 1.0f);

    const auto inner = bounds.reduced(2.0f);
    const float barGap = 2.0f;
    const float barW = (inner.getWidth() - barGap) * 0.5f;

    juce::ColourGradient grad(juce::Colour::fromRGB(56, 176, 0), inner.getX(), inner.getBottom(),
                              juce::Colour::fromRGB(224, 60, 40), inner.getX(), inner.getY(), false);
    grad.addColour(0.76, juce::Colour::fromRGB(240, 190, 90));
    grad.addColour(0.91, juce::Colour::fromRGB(224, 60, 40));

    auto drawBar = [&](float x, float lvl, float hold)
    {
        const float norm = toNormalisedDb(lvl);
        const float h = inner.getHeight() * norm;
        if (h > 0.5f)
        {
            g.setGradientFill(grad);
            g.fillRect(x, inner.getBottom() - h, barW, h);
        }

        const float holdNorm = toNormalisedDb(hold);
        if (holdNorm > 0.01f)
        {
            const float y = inner.getBottom() - inner.getHeight() * holdNorm;
            g.setColour(holdNorm > 0.91f ? juce::Colour::fromRGB(255, 90, 70) : textColour.withAlpha(0.85f));
            g.fillRect(x, juce::jmax(inner.getY(), y - 1.5f), barW, 1.5f);
        }
    };

    drawBar(inner.getX(), levelL, holdL);
    drawBar(inner.getX() + barW + barGap, levelR, holdR);
}

//  ---- ChannelStrip ------------------------------------------------------------------------------

ChannelStrip::ChannelStrip(StudioEngine& engineToUse, int laneIndexOrMaster)
    : engine(engineToUse), laneIndex(laneIndexOrMaster)
{
    nameLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    nameLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(nameLabel);

    addFxBtn.onClick = [this] { showAddEffectMenu(); };
    addAndMakeVisible(addFxBtn);

    fxViewport.setScrollBarsShown(true, false);
    fxViewport.setViewedComponent(&fxListContent, false);
    addAndMakeVisible(fxViewport);

    fader.setSliderStyle(juce::Slider::LinearVertical);
    fader.setRange(0.0, 2.0, 0.005);
    fader.setSkewFactorFromMidPoint(0.75);
    fader.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    fader.setDoubleClickReturnValue(true, 1.0);
    fader.onValueChange = [this]
    {
        const float g = static_cast<float>(fader.getValue());
        if (isMaster())
            engine.setMasterGain(g);
        else if (auto* lane = engine.getLane(laneIndex))
            lane->gain.store(g);
        updateGainLabel();
    };
    addAndMakeVisible(fader);

    gainLabel.setFont(juce::Font(juce::FontOptions(10.0f)));
    gainLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(gainLabel);

    addAndMakeVisible(meter);

    monoBtn.setClickingTogglesState(true);
    monoBtn.setTooltip("Toggle Stereo (ST) / Mono (MO) mode");
    monoBtn.onClick = [this]
    {
        const bool isMono = monoBtn.getToggleState();
        monoBtn.setButtonText(isMono ? "MO" : "ST");
        if (isMaster())
            engine.setMasterMono(isMono);
        else if (auto* lane = engine.getLane(laneIndex))
            lane->mono.store(isMono);
    };
    addAndMakeVisible(monoBtn);

    if (!isMaster())
    {
        panKnob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        panKnob.setRange(-1.0, 1.0, 0.01);
        panKnob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        panKnob.setDoubleClickReturnValue(true, 0.0);
        panKnob.setTooltip("Pan (double-click to center)");
        panKnob.onValueChange = [this]
        {
            if (auto* lane = engine.getLane(laneIndex))
                lane->pan.store(static_cast<float>(panKnob.getValue()));
        };
        addAndMakeVisible(panKnob);

        muteBtn.setClickingTogglesState(true);
        muteBtn.onClick = [this]
        {
            if (auto* lane = engine.getLane(laneIndex))
                lane->mute.store(muteBtn.getToggleState());
        };
        addAndMakeVisible(muteBtn);

        soloBtn.setClickingTogglesState(true);
        soloBtn.onClick = [this]
        {
            if (auto* lane = engine.getLane(laneIndex))
                lane->solo.store(soloBtn.getToggleState());
        };
        addAndMakeVisible(soloBtn);

        inDeviceBox.setTooltip("Input device / audio interface channel");
        inChannelBox.setTooltip("MIDI input channel (ALL or 1-16)");
        outDeviceBox.setTooltip("MIDI output device");
        outChannelBox.setTooltip("MIDI output channel (1-16)");
        monitorBtn.setClickingTogglesState(true);
        monitorBtn.setTooltip("Input monitoring: hear live audio/MIDI input through this channel");
        monitorBtn.onClick = [this]
        {
            engine.setLaneInputMonitor(laneIndex, monitorBtn.getToggleState());
        };

        addChildComponent(inDeviceBox);
        addChildComponent(inChannelBox);
        addChildComponent(outDeviceBox);
        addChildComponent(outChannelBox);
        addChildComponent(monitorBtn);
        rebuildIoControls();
    }

    refreshTheme();
    syncFromEngine();
    rebuildSlots();
}

ChannelStrip::~ChannelStrip()
{
    fxViewport.setViewedComponent(nullptr, false);
}

PluginRack* ChannelStrip::getRack() const
{
    if (isMaster())
        return &engine.getMasterRack();
    if (auto* lane = engine.getLane(laneIndex))
        return &lane->fxRack;
    return nullptr;
}

void ChannelStrip::syncFromEngine()
{
    if (isMaster())
    {
        nameLabel.setText("MASTER", juce::dontSendNotification);
        if (!fader.isMouseButtonDown())
            fader.setValue(engine.getMasterGain(), juce::dontSendNotification);
        const bool mMono = engine.isMasterMono();
        monoBtn.setToggleState(mMono, juce::dontSendNotification);
        monoBtn.setButtonText(mMono ? "MO" : "ST");
        updateGainLabel();
        return;
    }

    if (auto* lane = engine.getLane(laneIndex))
    {
        nameLabel.setText(lane->name, juce::dontSendNotification);
        if (!fader.isMouseButtonDown())
            fader.setValue(lane->gain.load(), juce::dontSendNotification);
        if (!panKnob.isMouseButtonDown())
            panKnob.setValue(lane->pan.load(), juce::dontSendNotification);
        const bool lMono = lane->mono.load();
        monoBtn.setToggleState(lMono, juce::dontSendNotification);
        monoBtn.setButtonText(lMono ? "MO" : "ST");
        muteBtn.setToggleState(lane->mute.load(), juce::dontSendNotification);
        soloBtn.setToggleState(lane->solo.load(), juce::dontSendNotification);
        monitorBtn.setToggleState(lane->inputMonitor.load(), juce::dontSendNotification);
        if (lane->type == LaneType::midi || lane->type == LaneType::vst)
        {
            inChannelBox.setSelectedId(juce::jlimit(0, 16, lane->midiInChannel.load()) + 1, juce::dontSendNotification);
            outChannelBox.setSelectedId(juce::jlimit(1, 16, lane->midiOutChannel.load()), juce::dontSendNotification);
        }
        updateGainLabel();
    }
}

void ChannelStrip::updateMeters()
{
    if (isMaster())
    {
        meter.pushPeaks(engine.consumeMasterPeakL(), engine.consumeMasterPeakR());
    }
    else if (auto* lane = engine.getLane(laneIndex))
    {
        meter.pushPeaks(lane->peakL.exchange(0.0f), lane->peakR.exchange(0.0f));
    }
}

void ChannelStrip::rebuildIoControls()
{
    if (isMaster())
        return;
    auto* lane = engine.getLane(laneIndex);
    if (lane == nullptr)
        return;

    inDeviceBox.clear(juce::dontSendNotification);
    inChannelBox.clear(juce::dontSendNotification);
    outDeviceBox.clear(juce::dontSendNotification);
    outChannelBox.clear(juce::dontSendNotification);
    midiInIds.clear();
    midiOutIds.clear();

    if (lane->type == LaneType::midi || lane->type == LaneType::vst)
    {
        inDeviceBox.setVisible(true);
        inChannelBox.setVisible(true);
        outDeviceBox.setVisible(true);
        outChannelBox.setVisible(true);
        monitorBtn.setVisible(true);

        inDeviceBox.addItem("IN: Off", 1);
        int selIn = 1;
        const auto inDevices = juce::MidiInput::getAvailableDevices();
        for (int d = 0; d < inDevices.size(); ++d)
        {
            midiInIds.add(inDevices[d].identifier);
            inDeviceBox.addItem(inDevices[d].name, d + 2);
            if (lane->midiInId == inDevices[d].identifier)
                selIn = d + 2;
        }
        inDeviceBox.setSelectedId(selIn, juce::dontSendNotification);
        inDeviceBox.onChange = [this]
        {
            const int sel = inDeviceBox.getSelectedId();
            const juce::String devId = (sel >= 2 && sel - 2 < midiInIds.size()) ? midiInIds[sel - 2] : juce::String();
            engine.setLaneMidiInput(laneIndex, devId);
        };

        inChannelBox.addItem("ALL", 1);
        for (int ch = 1; ch <= 16; ++ch)
            inChannelBox.addItem("I:" + juce::String(ch), ch + 1);
        inChannelBox.setSelectedId(juce::jlimit(0, 16, lane->midiInChannel.load()) + 1, juce::dontSendNotification);
        inChannelBox.onChange = [this]
        {
            engine.setLaneMidiInputChannel(laneIndex, inChannelBox.getSelectedId() - 1);
        };

        outDeviceBox.addItem("OUT: Off", 1);
        int selOut = 1;
        const auto outDevices = juce::MidiOutput::getAvailableDevices();
        for (int d = 0; d < outDevices.size(); ++d)
        {
            midiOutIds.add(outDevices[d].identifier);
            outDeviceBox.addItem(outDevices[d].name, d + 2);
            if (lane->midiOutId == outDevices[d].identifier)
                selOut = d + 2;
        }
        outDeviceBox.setSelectedId(selOut, juce::dontSendNotification);
        outDeviceBox.onChange = [this]
        {
            const int sel = outDeviceBox.getSelectedId();
            const juce::String devId = (sel >= 2 && sel - 2 < midiOutIds.size()) ? midiOutIds[sel - 2] : juce::String();
            engine.setLaneMidiOutput(laneIndex, devId);
        };

        for (int ch = 1; ch <= 16; ++ch)
            outChannelBox.addItem("O:" + juce::String(ch), ch);
        outChannelBox.setSelectedId(juce::jlimit(1, 16, lane->midiOutChannel.load()), juce::dontSendNotification);
        outChannelBox.onChange = [this]
        {
            engine.setLaneMidiOutputChannel(laneIndex, outChannelBox.getSelectedId());
        };
    }
    else if (lane->type == LaneType::audio)
    {
        inDeviceBox.setVisible(true);
        inChannelBox.setVisible(false);
        outDeviceBox.setVisible(false);
        outChannelBox.setVisible(false);
        monitorBtn.setVisible(true);

        inDeviceBox.addItem("IN: Off", 1);
        const int numIn = engine.getAvailableAudioInputChannels();
        const int curCh = lane->audioInputChannel.load();
        const bool curStereo = lane->audioInputStereo.load();
        int selId = 1;
        for (int ch = 0; ch < numIn; ++ch)
        {
            const int id = 100 + ch;
            inDeviceBox.addItem("In " + juce::String(ch + 1), id);
            if (!curStereo && curCh == ch)
                selId = id;
        }
        for (int ch = 0; ch + 1 < numIn; ch += 2)
        {
            const int id = 200 + ch;
            inDeviceBox.addItem("In " + juce::String(ch + 1) + "+" + juce::String(ch + 2), id);
            if (curStereo && curCh == ch)
                selId = id;
        }
        inDeviceBox.setSelectedId(selId, juce::dontSendNotification);
        inDeviceBox.onChange = [this]
        {
            const int id = inDeviceBox.getSelectedId();
            if (id >= 200)
                engine.setLaneAudioInput(laneIndex, id - 200, true);
            else if (id >= 100)
                engine.setLaneAudioInput(laneIndex, id - 100, false);
            else
                engine.setLaneAudioInput(laneIndex, -1, false);
        };
    }
    else
    {
        inDeviceBox.setVisible(false);
        inChannelBox.setVisible(false);
        outDeviceBox.setVisible(false);
        outChannelBox.setVisible(false);
        monitorBtn.setVisible(false);
    }
}

void ChannelStrip::updateGainLabel()
{
    gainLabel.setText(formatDb(static_cast<float>(fader.getValue())), juce::dontSendNotification);
}

void ChannelStrip::rebuildSlots()
{
    fxListContent.removeAllChildren();
    slotRows.clear();

    auto* rack = getRack();
    if (rack == nullptr)
        return;

    const int count = rack->getNumSlots();
    const int contentW = juce::jmax(60, fxViewport.getWidth() - (count > 3 ? 10 : 0));

    for (int i = 0; i < count; ++i)
    {
        auto row = std::make_unique<SlotRow>();
        const juce::String name = rack->getPluginName(i);
        const bool bypassed = rack->isBypassed(i);

        row->bypassBtn.setClickingTogglesState(true);
        row->bypassBtn.setToggleState(!bypassed, juce::dontSendNotification);
        row->bypassBtn.setTooltip("Bypass / enable effect");
        row->bypassBtn.setColour(juce::TextButton::buttonColourId, background);
        row->bypassBtn.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.4f));
        row->bypassBtn.setColour(juce::TextButton::textColourOffId, dimText);
        row->bypassBtn.setColour(juce::TextButton::textColourOnId, accent);
        row->bypassBtn.onClick = [this, i]
        {
            if (auto* r = getRack())
                r->setBypassed(i, !slotRows[static_cast<size_t>(i)]->bypassBtn.getToggleState());
        };

        const bool isCoreFx = rack->isCoreEffect(i);
        const bool isCoreInst = rack->isCoreInstrument(i);
        const bool isCore = isCoreFx || isCoreInst;
        row->nameBtn.setButtonText(isCore ? ("* " + name) : name);
        row->nameBtn.setTooltip((isCoreInst ? "Open Core Instrument: " : (isCoreFx ? "Open Core Effect: " : "Open VST3: ")) + name);
        row->nameBtn.setColour(juce::TextButton::buttonColourId, isCore ? panelRaised.brighter(0.06f) : panelRaised);
        row->nameBtn.setColour(juce::TextButton::textColourOffId, bypassed ? dimText : (isCore ? accent.brighter(0.15f) : textColour));
        row->nameBtn.onClick = [this, i]
        {
            if (auto* r = getRack())
                r->openEditor(i);
        };

        row->upBtn.setTooltip("Move effect up");
        row->upBtn.setEnabled(i > 0);
        row->upBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        row->upBtn.setColour(juce::TextButton::textColourOffId, i > 0 ? textColour : dimText.withAlpha(0.4f));
        row->upBtn.onClick = [this, i]
        {
            if (auto* r = getRack())
            {
                r->movePlugin(i, i - 1);
                rebuildSlots();
            }
        };

        row->downBtn.setTooltip("Move effect down");
        row->downBtn.setEnabled(i + 1 < count);
        row->downBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        row->downBtn.setColour(juce::TextButton::textColourOffId, (i + 1 < count) ? textColour : dimText.withAlpha(0.4f));
        row->downBtn.onClick = [this, i]
        {
            if (auto* r = getRack())
            {
                r->movePlugin(i, i + 1);
                rebuildSlots();
            }
        };

        row->removeBtn.setTooltip("Remove effect");
        row->removeBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        row->removeBtn.setColour(juce::TextButton::textColourOffId, dimText);
        row->removeBtn.onClick = [this, i]
        {
            if (auto* r = getRack())
            {
                r->removePlugin(i);
                rebuildSlots();
            }
        };

        const int y = i * (slotRowHeight + slotRowGap);
        row->bypassBtn.setBounds(0, y, 16, slotRowHeight);
        row->removeBtn.setBounds(contentW - 15, y, 15, slotRowHeight);
        row->downBtn.setBounds(contentW - 30, y, 14, slotRowHeight);
        row->upBtn.setBounds(contentW - 45, y, 14, slotRowHeight);
        row->nameBtn.setBounds(17, y, juce::jmax(20, contentW - 63), slotRowHeight);

        fxListContent.addAndMakeVisible(row->bypassBtn);
        fxListContent.addAndMakeVisible(row->nameBtn);
        fxListContent.addAndMakeVisible(row->upBtn);
        fxListContent.addAndMakeVisible(row->downBtn);
        fxListContent.addAndMakeVisible(row->removeBtn);
        slotRows.push_back(std::move(row));
    }

    fxListContent.setSize(contentW, juce::jmax(1, count * (slotRowHeight + slotRowGap)));
}

void ChannelStrip::showAddEffectMenu()
{
    juce::PopupMenu menu;

    // ---- Section 0: Built-in Core Instruments (lane racks only) ----
    const int coreInstIdBase = 2001;
    std::vector<juce::String> coreInstIds;
    if (!isMaster())
    {
        const auto& instCatalog = getCoreInstrumentCatalog();
        const auto& instCats = getCoreInstrumentCategories();
        juce::PopupMenu instMenu;
        for (const char* catName : instCats)
        {
            juce::PopupMenu catMenu;
            for (const auto& inst : instCatalog)
            {
                if (std::strcmp(inst.category, catName) != 0)
                    continue;
                const int itemId = coreInstIdBase + static_cast<int>(coreInstIds.size());
                coreInstIds.emplace_back(inst.id);
                catMenu.addItem(itemId, inst.name);
            }
            if (catMenu.getNumItems() > 0)
                instMenu.addSubMenu(catName, catMenu);
        }
        menu.addSectionHeader("CORE INSTRUMENTS");
        menu.addSubMenu("Core Instruments", instMenu);
        menu.addSeparator();
    }

    // ---- Section 1: Built-in Core Effects (grouped into 7 categories) ----
    const int coreIdBase = 1;
    std::vector<juce::String> coreIds;
    const auto& catalog = getCoreEffectCatalog();
    const auto& categories = getCoreEffectCategories();

    juce::PopupMenu coreMenu;
    for (const char* catName : categories)
    {
        juce::PopupMenu catMenu;
        for (const auto& fx : catalog)
        {
            if (std::strcmp(fx.category, catName) != 0)
                continue;
            const int itemId = coreIdBase + static_cast<int>(coreIds.size());
            coreIds.emplace_back(fx.id);
            catMenu.addItem(itemId, fx.name);
        }
        if (catMenu.getNumItems() > 0)
            coreMenu.addSubMenu(catName, catMenu);
    }
    menu.addSectionHeader("CORE EFFECTS");
    menu.addSubMenu("Core Effects", coreMenu);

    menu.addSeparator();

    // ---- Section 2: External VST3 Effects ----
    menu.addSectionHeader("VST3 EFFECTS");
    const int vstIdBase = 5001;
    std::vector<juce::PluginDescription> selectable;
    juce::PopupMenu vstMenu;
    const auto types = engine.getKnownPlugins().getTypes();
    for (const auto& desc : types)
    {
        if (desc.isInstrument || isCoreEffectDescription(desc))
            continue;
        const int itemId = vstIdBase + static_cast<int>(selectable.size());
        vstMenu.addItem(itemId, desc.name);
        selectable.push_back(desc);
    }
    if (selectable.empty())
        vstMenu.addItem(-1, "(No VST3 plugins scanned)", false);
    menu.addSubMenu("VST3 Effects", vstMenu);

    const int loadFileId = 10001;
    const int scanId = 10002;
    menu.addItem(loadFileId, "Load .vst3 File...");
    menu.addItem(scanId, "Scan VST3 Folders");

    juce::Component::SafePointer<ChannelStrip> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(addFxBtn),
                       [safe,
                        coreInstIds = std::move(coreInstIds),
                        coreIds = std::move(coreIds),
                        selectable = std::move(selectable),
                        coreInstIdBase,
                        coreIdBase,
                        vstIdBase,
                        loadFileId,
                        scanId](int result)
    {
        if (safe == nullptr || result <= 0)
            return;

        if (result == loadFileId)
        {
            safe->browseVst3AndAdd();
            return;
        }
        if (result == scanId)
        {
            const int count = safe->engine.scanDefaultVst3Plugins();
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,
                                                   "VST3 Scan Complete",
                                                   "Scanned " + juce::String(count) + " plugin file(s).");
            return;
        }

        if (result >= coreInstIdBase && result < coreInstIdBase + static_cast<int>(coreInstIds.size()))
        {
            const auto& instId = coreInstIds[static_cast<size_t>(result - coreInstIdBase)];
            juce::String err;
            const bool ok = safe->engine.addLaneCoreInstrument(safe->laneIndex, instId, err);
            if (!ok)
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                       "Core Instrument Load Failed", err);
            safe->rebuildSlots();
            return;
        }

        if (result >= coreIdBase && result < coreIdBase + static_cast<int>(coreIds.size()))
        {
            const auto& coreId = coreIds[static_cast<size_t>(result - coreIdBase)];
            juce::String err;
            const bool ok = safe->isMaster()
                ? safe->engine.addMasterCoreEffect(coreId, err)
                : safe->engine.addLaneCoreEffect(safe->laneIndex, coreId, err);
            if (!ok)
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                       "Core Effect Load Failed", err);
            safe->rebuildSlots();
            return;
        }

        if (result >= vstIdBase && result < vstIdBase + static_cast<int>(selectable.size()))
        {
            const int idx = result - vstIdBase;
            juce::String err;
            const bool ok = safe->isMaster()
                ? safe->engine.addMasterEffect(selectable[static_cast<size_t>(idx)], err)
                : safe->engine.addLaneEffect(safe->laneIndex, selectable[static_cast<size_t>(idx)], err);
            if (!ok)
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                       "VST3 Load Failed", err);
            safe->rebuildSlots();
        }
    });
}

void ChannelStrip::browseVst3AndAdd()
{
    fileChooser = std::make_unique<juce::FileChooser>("Select VST3 Effect", juce::File(), "*.vst3");
    juce::Component::SafePointer<ChannelStrip> safe(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode
                                 | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::canSelectDirectories,
                             [safe](const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;
        const auto file = fc.getResult();
        if (file == juce::File())
            return;

        juce::String err;
        if (!safe->engine.addVst3File(file, err))
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                   "VST3 Load Failed", err);
            return;
        }

        const auto types = safe->engine.getKnownPlugins().getTypes();
        for (int i = types.size() - 1; i >= 0; --i)
        {
            if (types[i].fileOrIdentifier == file.getFullPathName())
            {
                juce::String loadErr;
                const bool ok = safe->isMaster()
                    ? safe->engine.addMasterEffect(types[i], loadErr)
                    : safe->engine.addLaneEffect(safe->laneIndex, types[i], loadErr);
                if (!ok)
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                           "VST3 Load Failed", loadErr);
                break;
            }
        }
        safe->rebuildSlots();
    });
}

void ChannelStrip::refreshTheme()
{
    nameLabel.setColour(juce::Label::textColourId, isMaster() ? accent : textColour);
    gainLabel.setColour(juce::Label::textColourId, dimText);

    addFxBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
    addFxBtn.setColour(juce::TextButton::textColourOffId, accent);

    fader.setColour(juce::Slider::trackColourId, accent);
    fader.setColour(juce::Slider::thumbColourId, textColour);
    fader.setColour(juce::Slider::backgroundColourId, background.darker(0.25f));

    monoBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
    monoBtn.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.4f));
    monoBtn.setColour(juce::TextButton::textColourOffId, dimText);
    monoBtn.setColour(juce::TextButton::textColourOnId, textColour);

    if (!isMaster())
    {
        panKnob.setColour(juce::Slider::rotarySliderFillColourId, accent);
        panKnob.setColour(juce::Slider::rotarySliderOutlineColourId, lineColour);
        panKnob.setColour(juce::Slider::thumbColourId, textColour);

        muteBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        muteBtn.setColour(juce::TextButton::buttonOnColourId, commandColour.darker(0.35f));
        muteBtn.setColour(juce::TextButton::textColourOffId, textColour);
        muteBtn.setColour(juce::TextButton::textColourOnId, commandColour);

        soloBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        soloBtn.setColour(juce::TextButton::buttonOnColourId, warnColour.darker(0.4f));
        soloBtn.setColour(juce::TextButton::textColourOffId, textColour);
        soloBtn.setColour(juce::TextButton::textColourOnId, warnColour);

        monitorBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        monitorBtn.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.45f));
        monitorBtn.setColour(juce::TextButton::textColourOffId, dimText);
        monitorBtn.setColour(juce::TextButton::textColourOnId, juce::Colours::white);

        for (auto* box : { &inDeviceBox, &inChannelBox, &outDeviceBox, &outChannelBox })
        {
            box->setColour(juce::ComboBox::backgroundColourId, panelRaised);
            box->setColour(juce::ComboBox::textColourId, textColour);
            box->setColour(juce::ComboBox::outlineColourId, lineColour);
            box->setColour(juce::ComboBox::arrowColourId, dimText);
        }
    }

    rebuildIoControls();
    rebuildSlots();
    repaint();
}

void ChannelStrip::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.setColour(isMaster() ? panelRaised.darker(0.2f) : panel);
    g.fillRect(bounds);

    g.setColour(isMaster() ? accent : trackColour(laneIndex));
    g.fillRect(0, 0, bounds.getWidth(), 3);

    g.setColour(lineColour);
    g.drawVerticalLine(bounds.getWidth() - 1, 0.0f, static_cast<float>(bounds.getHeight()));
}

void ChannelStrip::resized()
{
    auto area = getLocalBounds().reduced(5, 6);
    area.removeFromTop(2);

    nameLabel.setBounds(area.removeFromTop(18));
    area.removeFromTop(2);

    addFxBtn.setBounds(area.removeFromTop(19));
    area.removeFromTop(3);

    fxViewport.setBounds(area.removeFromTop(54));
    area.removeFromTop(3);

    if (!isMaster())
    {
        if (auto* lane = engine.getLane(laneIndex))
        {
            if (lane->type == LaneType::midi || lane->type == LaneType::vst)
            {
                auto r1 = area.removeFromTop(17);
                inChannelBox.setBounds(r1.removeFromRight(40));
                r1.removeFromRight(2);
                inDeviceBox.setBounds(r1);
                area.removeFromTop(2);
                auto r2 = area.removeFromTop(17);
                monitorBtn.setBounds(r2.removeFromRight(32));
                r2.removeFromRight(2);
                outChannelBox.setBounds(r2.removeFromRight(38));
                r2.removeFromRight(2);
                outDeviceBox.setBounds(r2);
                area.removeFromTop(3);
            }
            else if (lane->type == LaneType::audio)
            {
                auto r1 = area.removeFromTop(17);
                monitorBtn.setBounds(r1.removeFromRight(34));
                r1.removeFromRight(2);
                inDeviceBox.setBounds(r1);
                area.removeFromTop(3);
            }
        }
    }

    gainLabel.setBounds(area.removeFromBottom(14));
    area.removeFromBottom(3);

    // Compact bottom row: M / S buttons (on lanes) and ST / MO mode toggle (on every channel).
    if (!isMaster())
    {
        auto msRow = area.removeFromBottom(18);
        const int halfW = (msRow.getWidth() - 4) / 2;
        muteBtn.setBounds(msRow.removeFromLeft(halfW));
        msRow.removeFromLeft(4);
        soloBtn.setBounds(msRow);
        area.removeFromBottom(3);
    }

    auto modeRow = area.removeFromBottom(17);
    monoBtn.setBounds(modeRow);
    area.removeFromBottom(5);

    auto faderCol = area.removeFromLeft(28);
    fader.setBounds(faderCol);

    area.removeFromLeft(6);
    auto meterCol = area.removeFromLeft(22);
    meter.setBounds(meterCol);

    if (!isMaster())
    {
        area.removeFromLeft(8);
        panKnob.setBounds(area.removeFromTop(40).withSizeKeepingCentre(40, 40));
    }

    rebuildSlots();
}

//  ---- MixerView ---------------------------------------------------------------------------------

MixerView::MixerView(StudioEngine& engineToUse)
    : engine(engineToUse)
{
    lanesViewport.setScrollBarsShown(false, true);
    lanesViewport.setViewedComponent(&lanesContainer, false);
    addAndMakeVisible(lanesViewport);

    masterStrip = std::make_unique<ChannelStrip>(engine, -1);
    addAndMakeVisible(*masterStrip);

    lanesChanged();
    startTimerHz(30);
}

MixerView::~MixerView()
{
    stopTimer();
    lanesViewport.setViewedComponent(nullptr, false);
}

void MixerView::lanesChanged()
{
    lanesContainer.removeAllChildren();
    laneStrips.clear();

    const int count = engine.getNumLanes();
    for (int i = 0; i < count; ++i)
    {
        auto strip = std::make_unique<ChannelStrip>(engine, i);
        lanesContainer.addAndMakeVisible(*strip);
        laneStrips.push_back(std::move(strip));
    }

    if (masterStrip != nullptr)
    {
        masterStrip->syncFromEngine();
        masterStrip->rebuildSlots();
    }

    resized();
}

void MixerView::refreshTheme()
{
    for (auto& strip : laneStrips)
        strip->refreshTheme();
    if (masterStrip != nullptr)
        masterStrip->refreshTheme();
    repaint();
}

void MixerView::timerCallback()
{
    for (auto& strip : laneStrips)
    {
        strip->syncFromEngine();
        strip->updateMeters();
    }
    if (masterStrip != nullptr)
    {
        masterStrip->syncFromEngine();
        masterStrip->updateMeters();
    }
}

void MixerView::paint(juce::Graphics& g)
{
    g.fillAll(background);
    g.setColour(lineColour);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.drawVerticalLine(getWidth() - masterStripWidth - 1, 0.0f, static_cast<float>(getHeight()));
}

void MixerView::resized()
{
    auto area = getLocalBounds().withTrimmedTop(1);
    auto masterArea = area.removeFromRight(masterStripWidth);
    if (masterStrip != nullptr)
        masterStrip->setBounds(masterArea);

    lanesViewport.setBounds(area);

    const int h = juce::jmax(200, area.getHeight());
    const int totalW = static_cast<int>(laneStrips.size()) * stripWidth;
    lanesContainer.setSize(juce::jmax(area.getWidth(), totalW), h);

    for (size_t i = 0; i < laneStrips.size(); ++i)
        laneStrips[i]->setBounds(static_cast<int>(i) * stripWidth, 0, stripWidth, h);
}
} // namespace studio
