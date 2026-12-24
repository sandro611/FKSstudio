#pragma once
#include "BeatToMidiProcessor.h"

namespace studio::beattomidi
{
juce::AudioProcessorEditor* createBeatToMidiEditor (BeatToMidiProcessor& p);
} // namespace studio::beattomidi
