#pragma once

#include "NeverSamplerProcessor.h"

namespace studio::neversampler
{
juce::AudioProcessorEditor* createNeverSamplerEditor(NeverSamplerProcessor& p);
} // namespace studio::neversampler
