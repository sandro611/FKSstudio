#pragma once

#include <JuceHeader.h>

#include <atomic>
#include <memory>
#include <vector>

#include "CoreEffects.h"
#include "CoreInstruments.h"

namespace studio
{
constexpr int maxInsertSlots = 8;

struct PluginSlot
{
    PluginSlot() = default;
    ~PluginSlot();

    juce::PluginDescription description;
    std::unique_ptr<juce::AudioPluginInstance> instance;
    std::atomic<bool> bypassed { false };
    std::unique_ptr<juce::DocumentWindow> editorWindow;
    // Pre-allocated to match max(2, totalIn, totalOut) x maxBlockSize so sidechain/multi-out/mono
    // VST3 plugins never read or write past the host's stereo buffer.
    juce::AudioBuffer<float> scratchBuffer;
    int numInChannels = 0;
    int numOutChannels = 0;
};

//  Per-channel (or master) VST3 insert effects rack.
//  Thread-safety: the audio thread calls process() with ScopedTryLock so message-thread
//  edits (add/remove/reorder/load) never block or crash the real-time callback.
class PluginRack
{
public:
    PluginRack() = default;
    ~PluginRack();

    PluginRack(const PluginRack&) = delete;
    PluginRack& operator=(const PluginRack&) = delete;

    //  ---- Audio thread / lifecycle ----------------------------------------------------------
    void setPlayHead(juce::AudioPlayHead* newPlayHead);
    void prepare(double sampleRate, int maxBlockSize);
    void release();
    void process(juce::AudioBuffer<float>& buffer);
    void process(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi);
    // True when the most recent process() call ran a plugin that produced/modified MIDI.
    bool lastProcessProducedMidi() const noexcept { return producedMidiFlag; }

    //  ---- Message thread management ---------------------------------------------------------
    int getNumSlots() const;
    int getLatencySamples() const { return cachedLatencySamples.load(std::memory_order_relaxed); }
    juce::String getPluginName(int index) const;
    bool isCoreEffect(int index) const;
    bool isCoreInstrument(int index) const;
    juce::AudioPluginInstance* getSlotInstance(int index) const;
    bool isBypassed(int index) const;
    void setBypassed(int index, bool shouldBypass);
    int getNumPluginParams(int slotIndex) const;
    juce::String getPluginParamName(int slotIndex, int paramIndex) const;
    float getPluginParamValue(int slotIndex, int paramIndex) const;
    void setPluginParamValue(int slotIndex, int paramIndex, float normalizedValue);
    void setPluginParamValueFromAudio(int slotIndex, int paramIndex, float normalizedValue);

    //  Instantiates and appends a plugin from description. Returns true on success.
    bool addPlugin(const juce::PluginDescription& description,
                   juce::AudioPluginFormatManager& formatManager,
                   double sampleRate,
                   int maxBlockSize,
                   juce::String& errorOut);

    bool addCoreEffect(const juce::String& nameOrId,
                       double sampleRate,
                       int maxBlockSize,
                       juce::String& errorOut);

    bool addCoreInstrument(const juce::String& nameOrId,
                           double sampleRate,
                           int maxBlockSize,
                           juce::String& errorOut);

    //  Replaces the plugin at index in-place without deleting the slot first.
    bool replacePlugin(int index,
                       const juce::PluginDescription& description,
                       juce::AudioPluginFormatManager& formatManager,
                       double sampleRate,
                       int maxBlockSize,
                       juce::String& errorOut);

    bool replaceCoreEffect(int index,
                           const juce::String& nameOrId,
                           double sampleRate,
                           int maxBlockSize,
                           juce::String& errorOut);

    bool replaceCoreInstrument(int index,
                               const juce::String& nameOrId,
                               double sampleRate,
                               int maxBlockSize,
                               juce::String& errorOut);

    void removePlugin(int index);
    void movePlugin(int fromIndex, int toIndex);
    void clear();

    void openEditor(int index);
    void closeEditor(int index);
    void toggleEditor(int index);
    bool isEditorOpen(int index) const;
    void closeAllEditors();
    void setEditorsAlwaysOnTop(bool onTop);
    void setGlobalKeyHandler(std::function<bool(const juce::KeyPress&)> handler);

    //  ---- Project XML persistence -----------------------------------------------------------
    void saveToXml(juce::XmlElement& parent) const;
    void loadFromXml(const juce::XmlElement& parent,
                     juce::AudioPluginFormatManager& formatManager,
                     double sampleRate,
                     int maxBlockSize);

private:
    void updateLatencyCacheLocked();
    mutable juce::CriticalSection lock;
    std::vector<std::unique_ptr<PluginSlot>> slots;
    std::atomic<int> cachedLatencySamples { 0 };
    juce::AudioPlayHead* playHead = nullptr;
    juce::MidiBuffer scratchMidi;
    bool producedMidiFlag = false;
    juce::MidiBuffer slotMidi;
    double currentSampleRate = 0.0;
    int currentBlockSize = 0;
    std::atomic<bool> editorsAlwaysOnTop { false };
    std::function<bool(const juce::KeyPress&)> globalKeyHandler;
};
} // namespace studio
