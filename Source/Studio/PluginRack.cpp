#include "PluginRack.h"

namespace studio
{
namespace
{
class PluginEditorWindow final : public juce::DocumentWindow,
                                 private juce::KeyListener
{
public:
    PluginEditorWindow(const juce::String& title,
                       std::unique_ptr<juce::AudioProcessorEditor> editor,
                       std::function<void()> onClose,
                       std::function<bool(const juce::KeyPress&)> onKey)
        : juce::DocumentWindow(title, juce::Colours::darkgrey, juce::DocumentWindow::closeButton),
          closeCallback(std::move(onClose)),
          keyCallback(std::move(onKey))
    {
        setUsingNativeTitleBar(true);
        setContentOwned(editor.release(), true);
        setResizable(false, false);
        centreWithSize(getWidth(), getHeight());
        addKeyListener(this);
        if (auto* c = getContentComponent())
            c->addKeyListener(this);
        setVisible(true);
    }

    ~PluginEditorWindow() override
    {
        if (auto* c = getContentComponent())
            c->removeKeyListener(this);
        removeKeyListener(this);
    }

    void closeButtonPressed() override
    {
        if (closeCallback)
            closeCallback();
    }

    bool keyPressed(const juce::KeyPress& key, juce::Component* originatingComponent) override
    {
        if (dynamic_cast<juce::TextEditor*>(originatingComponent) != nullptr)
            return false;
        if (keyCallback)
            return keyCallback(key);
        return false;
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
            return false;
        if (keyCallback)
            return keyCallback(key);
        return juce::DocumentWindow::keyPressed(key);
    }

private:
    std::function<void()> closeCallback;
    std::function<bool(const juce::KeyPress&)> keyCallback;
};
} // namespace

PluginSlot::~PluginSlot()
{
    editorWindow.reset();
    if (instance != nullptr)
        instance->releaseResources();
    instance.reset();
}

PluginRack::~PluginRack()
{
    clear();
}

namespace
{
void configurePluginBuses(juce::AudioPluginInstance& instance, bool isInstrument)
{
    // First enable all buses so plugins that default to disabled main output produce audio.
    instance.enableAllBuses();

    // Try a clean stereo main bus layout if supported by the plugin.
    juce::AudioProcessor::BusesLayout layout = instance.getBusesLayout();
    if (layout.outputBuses.size() > 0 && instance.checkBusesLayoutSupported(layout))
    {
        if (layout.getMainOutputChannelSet().isDisabled())
        {
            layout.getMainOutputChannelSet() = juce::AudioChannelSet::stereo();
            if (isInstrument && layout.inputBuses.size() > 0)
                layout.getMainInputChannelSet() = juce::AudioChannelSet::disabled();
            if (instance.checkBusesLayoutSupported(layout))
                instance.setBusesLayout(layout);
        }
    }
    else
    {
        juce::AudioProcessor::BusesLayout stereoLayout;
        if (!isInstrument)
            stereoLayout.inputBuses.add(juce::AudioChannelSet::stereo());
        stereoLayout.outputBuses.add(juce::AudioChannelSet::stereo());
        if (instance.checkBusesLayoutSupported(stereoLayout))
            instance.setBusesLayout(stereoLayout);
    }
}

void prepareSlotBuffers(PluginSlot& slot, int blockSize)
{
    if (slot.instance == nullptr)
        return;
    slot.numInChannels = juce::jmax(0, slot.instance->getTotalNumInputChannels());
    slot.numOutChannels = juce::jmax(0, slot.instance->getTotalNumOutputChannels());
    const int neededCh = juce::jmax(2, juce::jmax(slot.numInChannels, slot.numOutChannels));
    slot.scratchBuffer.setSize(neededCh, juce::jmax(64, blockSize), false, true, false);
}
} // namespace

void PluginRack::setPlayHead(juce::AudioPlayHead* newPlayHead)
{
    const juce::ScopedLock scoped(lock);
    playHead = newPlayHead;
    for (auto& slot : slots)
        if (slot != nullptr && slot->instance != nullptr)
            slot->instance->setPlayHead(playHead);
}

void PluginRack::prepare(double sampleRate, int maxBlockSize)
{
    const juce::ScopedLock scoped(lock);
    currentSampleRate = sampleRate;
    currentBlockSize = maxBlockSize;
    if (sampleRate <= 0.0 || maxBlockSize <= 0)
        return;

    for (auto& slot : slots)
    {
        if (slot != nullptr && slot->instance != nullptr)
        {
            slot->instance->setPlayHead(playHead);
            slot->instance->setRateAndBufferSizeDetails(sampleRate, maxBlockSize);
            slot->instance->prepareToPlay(sampleRate, maxBlockSize);
            prepareSlotBuffers(*slot, maxBlockSize);
        }
    }
    updateLatencyCacheLocked();
}

void PluginRack::updateLatencyCacheLocked()
{
    int total = 0;
    for (const auto& slot : slots)
    {
        if (slot != nullptr && slot->instance != nullptr && !slot->bypassed.load(std::memory_order_relaxed))
            total += juce::jmax(0, slot->instance->getLatencySamples());
    }
    cachedLatencySamples.store(total, std::memory_order_relaxed);
}

void PluginRack::release()
{
    const juce::ScopedLock scoped(lock);
    for (auto& slot : slots)
        if (slot != nullptr && slot->instance != nullptr)
            slot->instance->releaseResources();
    currentSampleRate = 0.0;
    cachedLatencySamples.store(0, std::memory_order_relaxed);
}

void PluginRack::process(juce::AudioBuffer<float>& buffer)
{
    scratchMidi.clear();
    process(buffer, scratchMidi);
}

void PluginRack::process(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    producedMidiFlag = false;
    const int numSamples = buffer.getNumSamples();
    const int hostCh = buffer.getNumChannels();
    if (numSamples <= 0 || hostCh <= 0)
        return;

    const juce::ScopedTryLock scoped(lock);
    if (!scoped.isLocked())
        return;

    for (auto& slot : slots)
    {
        if (slot == nullptr || slot->instance == nullptr || slot->bypassed.load())
            continue;

        const int slotCh = slot->scratchBuffer.getNumChannels();
        if (slotCh <= 0 || slot->scratchBuffer.getNumSamples() < numSamples)
            continue;

        // Clear full plugin buffer (including sidechain inputs and extra multi-out buses).
        slot->scratchBuffer.clear(0, numSamples);

        // Copy host L/R audio into the plugin's input channels.
        const int copyIn = juce::jmin(hostCh, juce::jmin(slot->numInChannels, slotCh));
        for (int c = 0; c < copyIn; ++c)
            slot->scratchBuffer.copyFrom(c, 0, buffer, c, 0, numSamples);

        // Pass MIDI to plugin and propagate generated/modified MIDI back out for
        // VST MIDI FX, arpeggiators, chord generators, and Core MIDI Effects.
        slotMidi = midi;
        const int preMidiEvents = midi.getNumEvents();

        juce::AudioBuffer<float> slice(slot->scratchBuffer.getArrayOfWritePointers(), slotCh, 0, numSamples);
        slot->instance->processBlock(slice, slotMidi);

        if (slot->instance->producesMidi() || (!slotMidi.isEmpty() && slotMidi.getNumEvents() != preMidiEvents))
        {
            midi.swapWith(slotMidi);
            producedMidiFlag = true;
        }

        // Copy plugin output back to host buffer (center mono plugins onto stereo L/R).
        if (slot->numOutChannels >= 2)
        {
            const int copyOut = juce::jmin(hostCh, juce::jmin(slot->numOutChannels, slotCh));
            for (int c = 0; c < copyOut; ++c)
                buffer.copyFrom(c, 0, slice, c, 0, numSamples);
        }
        else if (slot->numOutChannels == 1)
        {
            buffer.copyFrom(0, 0, slice, 0, 0, numSamples);
            if (hostCh > 1)
                buffer.copyFrom(1, 0, slice, 0, 0, numSamples);
        }
    }
}

int PluginRack::getNumSlots() const
{
    const juce::ScopedLock scoped(lock);
    return static_cast<int>(slots.size());
}

juce::String PluginRack::getPluginName(int index) const
{
    const juce::ScopedLock scoped(lock);
    if (index < 0 || index >= static_cast<int>(slots.size()))
        return {};
    return slots[static_cast<size_t>(index)]->description.name;
}

bool PluginRack::isCoreEffect(int index) const
{
    const juce::ScopedLock scoped(lock);
    if (index < 0 || index >= static_cast<int>(slots.size()))
        return false;
    return isCoreEffectDescription(slots[static_cast<size_t>(index)]->description);
}

bool PluginRack::isCoreInstrument(int index) const
{
    const juce::ScopedLock scoped(lock);
    if (index < 0 || index >= static_cast<int>(slots.size()))
        return false;
    return isCoreInstrumentDescription(slots[static_cast<size_t>(index)]->description);
}

juce::AudioPluginInstance* PluginRack::getSlotInstance(int index) const
{
    const juce::ScopedLock scoped(lock);
    if (index < 0 || index >= static_cast<int>(slots.size()))
        return nullptr;
    return slots[static_cast<size_t>(index)]->instance.get();
}

bool PluginRack::isBypassed(int index) const
{
    const juce::ScopedLock scoped(lock);
    if (index < 0 || index >= static_cast<int>(slots.size()))
        return false;
    return slots[static_cast<size_t>(index)]->bypassed.load();
}

void PluginRack::setBypassed(int index, bool shouldBypass)
{
    const juce::ScopedLock scoped(lock);
    if (index < 0 || index >= static_cast<int>(slots.size()))
        return;
    slots[static_cast<size_t>(index)]->bypassed.store(shouldBypass);
    updateLatencyCacheLocked();
}

int PluginRack::getNumPluginParams(int slotIndex) const
{
    const juce::ScopedLock scoped(lock);
    if (slotIndex < 0 || slotIndex >= static_cast<int>(slots.size()))
        return 0;
    auto* inst = slots[static_cast<size_t>(slotIndex)]->instance.get();
    return inst != nullptr ? inst->getParameters().size() : 0;
}

juce::String PluginRack::getPluginParamName(int slotIndex, int paramIndex) const
{
    const juce::ScopedLock scoped(lock);
    if (slotIndex < 0 || slotIndex >= static_cast<int>(slots.size()))
        return {};
    auto* inst = slots[static_cast<size_t>(slotIndex)]->instance.get();
    if (inst == nullptr)
        return {};
    const auto& params = inst->getParameters();
    if (paramIndex < 0 || paramIndex >= params.size())
        return {};
    return params[paramIndex]->getName(64);
}

float PluginRack::getPluginParamValue(int slotIndex, int paramIndex) const
{
    const juce::ScopedLock scoped(lock);
    if (slotIndex < 0 || slotIndex >= static_cast<int>(slots.size()))
        return 0.0f;
    auto* inst = slots[static_cast<size_t>(slotIndex)]->instance.get();
    if (inst == nullptr)
        return 0.0f;
    const auto& params = inst->getParameters();
    if (paramIndex < 0 || paramIndex >= params.size())
        return 0.0f;
    return juce::jlimit(0.0f, 1.0f, params[paramIndex]->getValue());
}

void PluginRack::setPluginParamValue(int slotIndex, int paramIndex, float normalizedValue)
{
    const juce::ScopedLock scoped(lock);
    if (slotIndex < 0 || slotIndex >= static_cast<int>(slots.size()))
        return;
    auto* inst = slots[static_cast<size_t>(slotIndex)]->instance.get();
    if (inst == nullptr)
        return;
    const auto& params = inst->getParameters();
    if (paramIndex < 0 || paramIndex >= params.size())
        return;
    params[paramIndex]->setValue(juce::jlimit(0.0f, 1.0f, normalizedValue));
}

void PluginRack::setPluginParamValueFromAudio(int slotIndex, int paramIndex, float normalizedValue)
{
    const juce::ScopedTryLock scoped(lock);
    if (!scoped.isLocked())
        return;
    if (slotIndex < 0 || slotIndex >= static_cast<int>(slots.size()))
        return;
    auto* inst = slots[static_cast<size_t>(slotIndex)]->instance.get();
    if (inst == nullptr)
        return;
    const auto& params = inst->getParameters();
    if (paramIndex < 0 || paramIndex >= params.size())
        return;
    params[paramIndex]->setValue(juce::jlimit(0.0f, 1.0f, normalizedValue));
}

bool PluginRack::addPlugin(const juce::PluginDescription& description,
                           juce::AudioPluginFormatManager& formatManager,
                           double sampleRate,
                           int maxBlockSize,
                           juce::String& errorOut)
{
    if (getNumSlots() >= maxInsertSlots)
    {
        errorOut = "Maximum of " + juce::String(maxInsertSlots) + " effects reached.";
        return false;
    }

    const double sr = sampleRate > 0.0 ? sampleRate : (currentSampleRate > 0.0 ? currentSampleRate : 44100.0);
    const int bs = maxBlockSize > 0 ? maxBlockSize : (currentBlockSize > 0 ? currentBlockSize : 512);

    std::unique_ptr<juce::AudioPluginInstance> instance;
    if (isCoreEffectDescription(description))
    {
        instance = createCoreEffectInstance(description.fileOrIdentifier.isNotEmpty()
                                                ? description.fileOrIdentifier
                                                : description.name);
        if (instance == nullptr)
            instance = createCoreEffectInstance(description.name);
        if (instance == nullptr)
        {
            errorOut = "Unknown Core Effect: " + description.name;
            return false;
        }
    }
    else if (isCoreInstrumentDescription(description))
    {
        instance = createCoreInstrumentInstance(description.fileOrIdentifier.isNotEmpty()
                                                    ? description.fileOrIdentifier
                                                    : description.name);
        if (instance == nullptr)
            instance = createCoreInstrumentInstance(description.name);
        if (instance == nullptr)
        {
            errorOut = "Unknown Core Instrument: " + description.name;
            return false;
        }
    }
    else
    {
        instance = formatManager.createPluginInstance(description, sr, bs, errorOut);
        if (instance == nullptr)
            return false;
    }

    configurePluginBuses(*instance, description.isInstrument);
    instance->setPlayHead(playHead);
    instance->setRateAndBufferSizeDetails(sr, bs);
    instance->prepareToPlay(sr, bs);

    auto slot = std::make_unique<PluginSlot>();
    slot->description = description;
    slot->instance = std::move(instance);
    prepareSlotBuffers(*slot, bs);

    const juce::ScopedLock scoped(lock);
    if (static_cast<int>(slots.size()) >= maxInsertSlots)
    {
        errorOut = "Maximum of " + juce::String(maxInsertSlots) + " effects reached.";
        return false;
    }
    slots.push_back(std::move(slot));
    updateLatencyCacheLocked();
    return true;
}

bool PluginRack::addCoreEffect(const juce::String& nameOrId,
                               double sampleRate,
                               int maxBlockSize,
                               juce::String& errorOut)
{
    const auto* info = findCoreEffect(nameOrId);
    if (info == nullptr)
    {
        errorOut = "Unknown Core Effect: " + nameOrId;
        return false;
    }
    juce::AudioPluginFormatManager unusedFm;
    return addPlugin(makeCoreEffectDescription(*info), unusedFm, sampleRate, maxBlockSize, errorOut);
}

bool PluginRack::addCoreInstrument(const juce::String& nameOrId,
                                   double sampleRate,
                                   int maxBlockSize,
                                   juce::String& errorOut)
{
    const auto* info = findCoreInstrument(nameOrId);
    if (info == nullptr)
    {
        errorOut = "Unknown Core Instrument: " + nameOrId;
        return false;
    }
    juce::AudioPluginFormatManager unusedFm;
    return addPlugin(makeCoreInstrumentDescription(*info), unusedFm, sampleRate, maxBlockSize, errorOut);
}

bool PluginRack::replacePlugin(int index,
                               const juce::PluginDescription& description,
                               juce::AudioPluginFormatManager& formatManager,
                               double sampleRate,
                               int maxBlockSize,
                               juce::String& errorOut)
{
    if (index < 0 || index >= getNumSlots())
    {
        errorOut = "Invalid slot index.";
        return false;
    }

    const double sr = sampleRate > 0.0 ? sampleRate : (currentSampleRate > 0.0 ? currentSampleRate : 44100.0);
    const int bs = maxBlockSize > 0 ? maxBlockSize : (currentBlockSize > 0 ? currentBlockSize : 512);

    std::unique_ptr<juce::AudioPluginInstance> instance;
    if (isCoreEffectDescription(description))
    {
        instance = createCoreEffectInstance(description.fileOrIdentifier.isNotEmpty()
                                                ? description.fileOrIdentifier
                                                : description.name);
        if (instance == nullptr)
            instance = createCoreEffectInstance(description.name);
        if (instance == nullptr)
        {
            errorOut = "Unknown Core Effect: " + description.name;
            return false;
        }
    }
    else if (isCoreInstrumentDescription(description))
    {
        instance = createCoreInstrumentInstance(description.fileOrIdentifier.isNotEmpty()
                                                    ? description.fileOrIdentifier
                                                    : description.name);
        if (instance == nullptr)
            instance = createCoreInstrumentInstance(description.name);
        if (instance == nullptr)
        {
            errorOut = "Unknown Core Instrument: " + description.name;
            return false;
        }
    }
    else
    {
        instance = formatManager.createPluginInstance(description, sr, bs, errorOut);
        if (instance == nullptr)
            return false;
    }

    configurePluginBuses(*instance, description.isInstrument);
    instance->setPlayHead(playHead);
    instance->setRateAndBufferSizeDetails(sr, bs);
    instance->prepareToPlay(sr, bs);

    auto newSlot = std::make_unique<PluginSlot>();
    newSlot->description = description;
    newSlot->instance = std::move(instance);
    prepareSlotBuffers(*newSlot, bs);

    std::unique_ptr<PluginSlot> oldSlot;
    {
        const juce::ScopedLock scoped(lock);
        if (index < 0 || index >= static_cast<int>(slots.size()))
        {
            errorOut = "Invalid slot index.";
            return false;
        }
        newSlot->bypassed.store(slots[static_cast<size_t>(index)]->bypassed.load());
        oldSlot = std::move(slots[static_cast<size_t>(index)]);
        slots[static_cast<size_t>(index)] = std::move(newSlot);
        updateLatencyCacheLocked();
    }

    // Close and destroy old editor/plugin safely outside the lock
    if (oldSlot != nullptr)
    {
        oldSlot->editorWindow.reset();
        if (oldSlot->instance != nullptr)
            oldSlot->instance->releaseResources();
    }
    return true;
}

bool PluginRack::replaceCoreEffect(int index,
                                   const juce::String& nameOrId,
                                   double sampleRate,
                                   int maxBlockSize,
                                   juce::String& errorOut)
{
    const auto* info = findCoreEffect(nameOrId);
    if (info == nullptr)
    {
        errorOut = "Unknown Core Effect: " + nameOrId;
        return false;
    }
    juce::AudioPluginFormatManager unusedFm;
    return replacePlugin(index, makeCoreEffectDescription(*info), unusedFm, sampleRate, maxBlockSize, errorOut);
}

bool PluginRack::replaceCoreInstrument(int index,
                                       const juce::String& nameOrId,
                                       double sampleRate,
                                       int maxBlockSize,
                                       juce::String& errorOut)
{
    const auto* info = findCoreInstrument(nameOrId);
    if (info == nullptr)
    {
        errorOut = "Unknown Core Instrument: " + nameOrId;
        return false;
    }
    juce::AudioPluginFormatManager unusedFm;
    return replacePlugin(index, makeCoreInstrumentDescription(*info), unusedFm, sampleRate, maxBlockSize, errorOut);
}

void PluginRack::removePlugin(int index)
{
    std::unique_ptr<PluginSlot> removed;
    {
        const juce::ScopedLock scoped(lock);
        if (index < 0 || index >= static_cast<int>(slots.size()))
            return;
        slots[static_cast<size_t>(index)]->editorWindow.reset();
        removed = std::move(slots[static_cast<size_t>(index)]);
        slots.erase(slots.begin() + index);
        updateLatencyCacheLocked();
    }
    // Destroy outside the lock.
    removed.reset();
}

void PluginRack::movePlugin(int fromIndex, int toIndex)
{
    const juce::ScopedLock scoped(lock);
    const int n = static_cast<int>(slots.size());
    if (fromIndex < 0 || fromIndex >= n || toIndex < 0 || toIndex >= n || fromIndex == toIndex)
        return;

    auto item = std::move(slots[static_cast<size_t>(fromIndex)]);
    slots.erase(slots.begin() + fromIndex);
    slots.insert(slots.begin() + toIndex, std::move(item));
}

void PluginRack::clear()
{
    std::vector<std::unique_ptr<PluginSlot>> old;
    {
        const juce::ScopedLock scoped(lock);
        for (auto& slot : slots)
            if (slot != nullptr)
                slot->editorWindow.reset();
        old.swap(slots);
        cachedLatencySamples.store(0, std::memory_order_relaxed);
    }
    old.clear();
}

void PluginRack::openEditor(int index)
{
    PluginSlot* slot = nullptr;
    {
        const juce::ScopedLock scoped(lock);
        if (index < 0 || index >= static_cast<int>(slots.size()))
            return;
        slot = slots[static_cast<size_t>(index)].get();
    }

    if (slot == nullptr || slot->instance == nullptr)
        return;

    if (slot->editorWindow != nullptr)
    {
        slot->editorWindow->toFront(true);
        return;
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor(slot->instance->createEditorIfNeeded());
    if (editor == nullptr)
        return;

    slot->editorWindow = std::make_unique<PluginEditorWindow>(
        slot->description.name,
        std::move(editor),
        [slot] { slot->editorWindow.reset(); },
        globalKeyHandler);
    slot->editorWindow->setAlwaysOnTop(editorsAlwaysOnTop.load());
}

bool PluginRack::isEditorOpen(int index) const
{
    const juce::ScopedLock scoped(lock);
    if (index < 0 || index >= static_cast<int>(slots.size()))
        return false;
    const auto* slot = slots[static_cast<size_t>(index)].get();
    return slot != nullptr && slot->editorWindow != nullptr;
}

void PluginRack::closeEditor(int index)
{
    const juce::ScopedLock scoped(lock);
    if (index < 0 || index >= static_cast<int>(slots.size()))
        return;
    if (auto* slot = slots[static_cast<size_t>(index)].get())
        slot->editorWindow.reset();
}

void PluginRack::toggleEditor(int index)
{
    if (isEditorOpen(index))
        closeEditor(index);
    else
        openEditor(index);
}

void PluginRack::closeAllEditors()
{
    const juce::ScopedLock scoped(lock);
    for (auto& slot : slots)
        if (slot != nullptr)
            slot->editorWindow.reset();
}

void PluginRack::saveToXml(juce::XmlElement& parent) const
{
    auto* rackXml = parent.createNewChildElement("FXRACK");
    const juce::ScopedLock scoped(lock);

    for (const auto& slot : slots)
    {
        if (slot == nullptr || slot->instance == nullptr)
            continue;

        auto* pluginXml = rackXml->createNewChildElement("SLOT");
        pluginXml->setAttribute("bypassed", slot->bypassed.load());

        if (auto descXml = slot->description.createXml())
            pluginXml->addChildElement(descXml.release());

        juce::MemoryBlock state;
        slot->instance->getStateInformation(state);
        if (state.getSize() > 0)
            pluginXml->createNewChildElement("STATE")->addTextElement(state.toBase64Encoding());
    }
}

void PluginRack::loadFromXml(const juce::XmlElement& parent,
                             juce::AudioPluginFormatManager& formatManager,
                             double sampleRate,
                             int maxBlockSize)
{
    clear();

    const auto* rackXml = parent.getChildByName("FXRACK");
    if (rackXml == nullptr)
        return;

    for (auto* pluginXml : rackXml->getChildWithTagNameIterator("SLOT"))
    {
        auto* descXml = pluginXml->getChildByName("PLUGIN");
        if (descXml == nullptr)
            continue;

        juce::PluginDescription desc;
        if (!desc.loadFromXml(*descXml))
            continue;

        juce::String error;
        if (!addPlugin(desc, formatManager, sampleRate, maxBlockSize, error))
            continue;

        const int idx = getNumSlots() - 1;
        setBypassed(idx, pluginXml->getBoolAttribute("bypassed"));

        if (auto* stateXml = pluginXml->getChildByName("STATE"))
        {
            juce::MemoryBlock block;
            if (block.fromBase64Encoding(stateXml->getAllSubText()) && block.getSize() > 0)
            {
                juce::AudioPluginInstance* inst = nullptr;
                {
                    const juce::ScopedLock scoped(lock);
                    if (idx >= 0 && idx < static_cast<int>(slots.size()) && slots[static_cast<size_t>(idx)] != nullptr)
                        inst = slots[static_cast<size_t>(idx)]->instance.get();
                }
                if (inst != nullptr)
                    inst->setStateInformation(block.getData(), static_cast<int>(block.getSize()));
            }
        }
    }
}

void PluginRack::setEditorsAlwaysOnTop(bool onTop)
{
    editorsAlwaysOnTop.store(onTop);
    const juce::ScopedLock scoped(lock);
    for (auto& slot : slots)
    {
        if (slot != nullptr && slot->editorWindow != nullptr)
            slot->editorWindow->setAlwaysOnTop(onTop);
    }
}

void PluginRack::setGlobalKeyHandler(std::function<bool(const juce::KeyPress&)> handler)
{
    const juce::ScopedLock scoped(lock);
    globalKeyHandler = std::move(handler);
}
} // namespace studio
