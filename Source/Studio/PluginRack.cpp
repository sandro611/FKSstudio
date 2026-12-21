#include "PluginRack.h"

namespace studio
{
namespace
{
class PluginEditorWindow final : public juce::DocumentWindow
{
public:
    PluginEditorWindow(const juce::String& title,
                       std::unique_ptr<juce::AudioProcessorEditor> editor,
                       std::function<void()> onClose)
        : juce::DocumentWindow(title, juce::Colours::darkgrey, juce::DocumentWindow::closeButton),
          closeCallback(std::move(onClose))
    {
        setUsingNativeTitleBar(true);
        setContentOwned(editor.release(), true);
        setResizable(false, false);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }

    void closeButtonPressed() override
    {
        if (closeCallback)
            closeCallback();
    }

private:
    std::function<void()> closeCallback;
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
            slot->instance->setRateAndBufferSizeDetails(sampleRate, maxBlockSize);
            slot->instance->prepareToPlay(sampleRate, maxBlockSize);
        }
    }
}

void PluginRack::release()
{
    const juce::ScopedLock scoped(lock);
    for (auto& slot : slots)
        if (slot != nullptr && slot->instance != nullptr)
            slot->instance->releaseResources();
    currentSampleRate = 0.0;
}

void PluginRack::process(juce::AudioBuffer<float>& buffer)
{
    scratchMidi.clear();
    process(buffer, scratchMidi);
}

void PluginRack::process(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    if (buffer.getNumSamples() <= 0 || buffer.getNumChannels() <= 0)
        return;

    const juce::ScopedTryLock scoped(lock);
    if (!scoped.isLocked())
        return;

    for (auto& slot : slots)
    {
        if (slot == nullptr || slot->instance == nullptr || slot->bypassed.load())
            continue;

        slot->instance->processBlock(buffer, midi);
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

    auto instance = formatManager.createPluginInstance(description, sr, bs, errorOut);
    if (instance == nullptr)
        return false;

    instance->setRateAndBufferSizeDetails(sr, bs);
    instance->prepareToPlay(sr, bs);

    auto slot = std::make_unique<PluginSlot>();
    slot->description = description;
    slot->instance = std::move(instance);

    const juce::ScopedLock scoped(lock);
    if (static_cast<int>(slots.size()) >= maxInsertSlots)
    {
        errorOut = "Maximum of " + juce::String(maxInsertSlots) + " effects reached.";
        return false;
    }
    slots.push_back(std::move(slot));
    return true;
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
        [slot] { slot->editorWindow.reset(); });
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
                const juce::ScopedLock scoped(lock);
                if (idx >= 0 && idx < static_cast<int>(slots.size()) && slots[static_cast<size_t>(idx)]->instance != nullptr)
                    slots[static_cast<size_t>(idx)]->instance->setStateInformation(block.getData(),
                                                                                   static_cast<int>(block.getSize()));
            }
        }
    }
}
} // namespace studio
