#pragma once

#include <JuceHeader.h>
#include "MetastasynthProcessor.h"

namespace studio::metastasynth
{
juce::AudioProcessorEditor* createMetastasynthEditor(MetastasynthProcessor& p);
} // namespace studio::metastasynth
