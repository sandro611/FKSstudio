#pragma once

#include <JuceHeader.h>

#include <memory>
#include <vector>

namespace studio
{
inline constexpr const char* coreInstrumentFormatName = "Core Instruments";
inline constexpr const char* coreInstrumentManufacturer = "FKS Core Instruments";

struct CoreInstrumentInfo
{
    const char* id;
    const char* name;
    const char* category;
    const char* summary;
    int uniqueId;
};

// Returns all built-in Core Instruments.
const std::vector<CoreInstrumentInfo>& getCoreInstrumentCatalog();

// Returns the Core Instruments category names in display order.
const std::vector<const char*>& getCoreInstrumentCategories();

// Finds a Core Instrument by either its internal id or its display name. Returns nullptr if not found.
const CoreInstrumentInfo* findCoreInstrument(const juce::String& nameOrId);

// True if the PluginDescription refers to a built-in Core Instrument.
bool isCoreInstrumentDescription(const juce::PluginDescription& desc);

// Builds a PluginDescription suitable for PluginRack insertion and XML persistence.
juce::PluginDescription makeCoreInstrumentDescription(const CoreInstrumentInfo& info);

// Creates a new built-in AudioPluginInstance for the given Core Instrument id or name.
std::unique_ptr<juce::AudioPluginInstance> createCoreInstrumentInstance(const juce::String& nameOrId);
} // namespace studio
