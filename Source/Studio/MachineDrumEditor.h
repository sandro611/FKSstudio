#pragma once

#include <JuceHeader.h>
#include "MachineDrumProcessor.h"

namespace studio::machinedrum
{
juce::AudioProcessorEditor* createMachineDrumEditor(MachineDrumProcessor& p);
} // namespace studio::machinedrum
