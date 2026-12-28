#pragma once

#include <JuceHeader.h>

#include <memory>
#include <vector>

namespace studio
{
inline constexpr const char* coreEffectFormatName = "Core Effects";
inline constexpr const char* coreEffectManufacturer = "FKS Core Effects";

struct CoreEffectInfo
{
    const char* id;
    const char* name;
    const char* category;
    const char* summary;
    int uniqueId;
};

// Returns all 65 built-in Core Effects organized across 8 categories (including MIDI FX).
const std::vector<CoreEffectInfo>& getCoreEffectCatalog();

// Returns the 8 Core Effects category names in display order.
const std::vector<const char*>& getCoreEffectCategories();

// Finds a Core Effect by either its internal id or its display name. Returns nullptr if not found.
const CoreEffectInfo* findCoreEffect(const juce::String& nameOrId);

// True if the PluginDescription refers to a built-in Core Effect.
bool isCoreEffectDescription(const juce::PluginDescription& desc);

// Builds a PluginDescription suitable for PluginRack insertion and XML persistence.
juce::PluginDescription makeCoreEffectDescription(const CoreEffectInfo& info);

// Creates a new built-in AudioPluginInstance for the given Core Effect id or name.
std::unique_ptr<juce::AudioPluginInstance> createCoreEffectInstance(const juce::String& nameOrId);
} // namespace studio
