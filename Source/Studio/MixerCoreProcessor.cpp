#include "MixerCoreProcessor.h"
#include "MixerCoreEditor.h"
#include "CoreEffects.h"

namespace mixercore
{
MixerCoreAudioProcessor::MixerCoreAudioProcessor()
    : juce::AudioPluginInstance(
          BusesProperties()
              .withInput("Input", juce::AudioChannelSet::stereo(), true)
              .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
}

void MixerCoreAudioProcessor::fillInPluginDescription(juce::PluginDescription& desc) const
{
    if (const auto* info = studio::findCoreEffect("core_mixercore"))
    {
        desc = studio::makeCoreEffectDescription(*info);
        return;
    }
    desc.name = "MixerCore";
    desc.descriptiveName = "Live audio patch bay: sums multiple engine lane inputs and sends to any target lane.";
    desc.pluginFormatName = studio::coreEffectFormatName;
    desc.category = "Imaging, Metering & Utilities";
    desc.manufacturerName = studio::coreEffectManufacturer;
    desc.version = "1.0.0";
    desc.fileOrIdentifier = "core_mixercore";
    desc.uniqueId = 0x464B0506;
    desc.deprecatedUid = desc.uniqueId;
    desc.isInstrument = false;
    desc.numInputChannels = 2;
    desc.numOutputChannels = 2;
}

bool MixerCoreAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void MixerCoreAudioProcessor::prepareToPlay(double, int)
{
    for (auto& s : inputs)
        s.peak.store(0.0f, std::memory_order_relaxed);
    outPeak.store(0.0f, std::memory_order_relaxed);
}

void MixerCoreAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // StudioEngine performs the lock-free patch-bay summing directly before/around FX processing.
    // Here we apply MixerCore's merge output trim and optional mono sum, and track output peak.
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    if (monoSum.load(std::memory_order_relaxed) && numCh >= 2)
    {
        float* l = buffer.getWritePointer(0);
        float* r = buffer.getWritePointer(1);
        for (int i = 0; i < numSamples; ++i)
        {
            const float m = (l[i] + r[i]) * 0.5f;
            l[i] = m;
            r[i] = m;
        }
    }

    const float g = juce::jlimit(0.0f, 2.0f, outputGain.load(std::memory_order_relaxed));
    if (std::abs(g - 1.0f) > 1.0e-5f)
        buffer.applyGain(g);

    float mag = 0.0f;
    for (int c = 0; c < numCh; ++c)
        mag = juce::jmax(mag, buffer.getMagnitude(c, 0, numSamples));
    reportOutputPeakFromAudio(mag);
}

int MixerCoreAudioProcessor::getInputSourceLane(int slot) const
{
    if (slot < 0 || slot >= kMaxPatchInputs)
        return -1;
    return inputs[static_cast<size_t>(slot)].sourceLaneIndex.load(std::memory_order_relaxed);
}

void MixerCoreAudioProcessor::setInputSourceLane(int slot, int laneIndex)
{
    if (slot < 0 || slot >= kMaxPatchInputs)
        return;
    inputs[static_cast<size_t>(slot)].sourceLaneIndex.store(laneIndex, std::memory_order_relaxed);
}

float MixerCoreAudioProcessor::getInputGain(int slot) const
{
    if (slot < 0 || slot >= kMaxPatchInputs)
        return 1.0f;
    return inputs[static_cast<size_t>(slot)].gain.load(std::memory_order_relaxed);
}

void MixerCoreAudioProcessor::setInputGain(int slot, float newGain)
{
    if (slot < 0 || slot >= kMaxPatchInputs)
        return;
    inputs[static_cast<size_t>(slot)].gain.store(juce::jlimit(0.0f, 2.0f, newGain), std::memory_order_relaxed);
}

bool MixerCoreAudioProcessor::isInputMuted(int slot) const
{
    if (slot < 0 || slot >= kMaxPatchInputs)
        return false;
    return inputs[static_cast<size_t>(slot)].mute.load(std::memory_order_relaxed);
}

void MixerCoreAudioProcessor::setInputMuted(int slot, bool shouldMute)
{
    if (slot < 0 || slot >= kMaxPatchInputs)
        return;
    inputs[static_cast<size_t>(slot)].mute.store(shouldMute, std::memory_order_relaxed);
}

float MixerCoreAudioProcessor::consumeInputPeak(int slot)
{
    if (slot < 0 || slot >= kMaxPatchInputs)
        return 0.0f;
    return inputs[static_cast<size_t>(slot)].peak.exchange(0.0f, std::memory_order_relaxed);
}

void MixerCoreAudioProcessor::reportInputPeakFromAudio(int slot, float mag)
{
    if (slot < 0 || slot >= kMaxPatchInputs)
        return;
    float prev = inputs[static_cast<size_t>(slot)].peak.load(std::memory_order_relaxed);
    while (mag > prev && !inputs[static_cast<size_t>(slot)].peak.compare_exchange_weak(prev, mag, std::memory_order_relaxed))
    {
    }
}

void MixerCoreAudioProcessor::reportOutputPeakFromAudio(float mag)
{
    float prev = outPeak.load(std::memory_order_relaxed);
    while (mag > prev && !outPeak.compare_exchange_weak(prev, mag, std::memory_order_relaxed))
    {
    }
}

float MixerCoreAudioProcessor::consumeOutputPeak()
{
    return outPeak.exchange(0.0f, std::memory_order_relaxed);
}

juce::AudioProcessorEditor* MixerCoreAudioProcessor::createEditor()
{
    return new MixerCoreAudioProcessorEditor(*this);
}

void MixerCoreAudioProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    juce::XmlElement root("MIXERCORE");
    root.setAttribute("targetLaneIndex", targetLaneIndex.load(std::memory_order_relaxed));
    root.setAttribute("muteLocalOut", muteLocalOut.load(std::memory_order_relaxed));
    root.setAttribute("outputGain", static_cast<double>(outputGain.load(std::memory_order_relaxed)));
    root.setAttribute("monoSum", monoSum.load(std::memory_order_relaxed));

    for (int i = 0; i < kMaxPatchInputs; ++i)
    {
        auto* el = root.createNewChildElement("IN");
        el->setAttribute("slot", i);
        el->setAttribute("src", inputs[static_cast<size_t>(i)].sourceLaneIndex.load(std::memory_order_relaxed));
        el->setAttribute("gain", static_cast<double>(inputs[static_cast<size_t>(i)].gain.load(std::memory_order_relaxed)));
        el->setAttribute("mute", inputs[static_cast<size_t>(i)].mute.load(std::memory_order_relaxed));
    }

    copyXmlToBinary(root, dest);
}

void MixerCoreAudioProcessor::setStateInformation(const void* data, int size)
{
    if (auto xml = getXmlFromBinary(data, size))
    {
        if (!xml->hasTagName("MIXERCORE"))
            return;
        targetLaneIndex.store(xml->getIntAttribute("targetLaneIndex", -1), std::memory_order_relaxed);
        muteLocalOut.store(xml->getBoolAttribute("muteLocalOut", false), std::memory_order_relaxed);
        outputGain.store(juce::jlimit(0.0f, 2.0f, static_cast<float>(xml->getDoubleAttribute("outputGain", 1.0))), std::memory_order_relaxed);
        monoSum.store(xml->getBoolAttribute("monoSum", false), std::memory_order_relaxed);

        for (auto* child : xml->getChildIterator())
        {
            if (!child->hasTagName("IN"))
                continue;
            const int slot = child->getIntAttribute("slot", -1);
            if (slot < 0 || slot >= kMaxPatchInputs)
                continue;
            inputs[static_cast<size_t>(slot)].sourceLaneIndex.store(child->getIntAttribute("src", -1), std::memory_order_relaxed);
            inputs[static_cast<size_t>(slot)].gain.store(juce::jlimit(0.0f, 2.0f, static_cast<float>(child->getDoubleAttribute("gain", 1.0))), std::memory_order_relaxed);
            inputs[static_cast<size_t>(slot)].mute.store(child->getBoolAttribute("mute", false), std::memory_order_relaxed);
        }
    }
}
} // namespace mixercore
