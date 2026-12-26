#include "StemDJMixerProcessor.h"
#include "StemDJMixerEditor.h"
#include "CoreEffects.h"

namespace stems
{
StemDJMixerAudioProcessor::StemDJMixerAudioProcessor()
    : juce::AudioPluginInstance(
          BusesProperties()
              .withInput("Input", juce::AudioChannelSet::stereo(), true)
              .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    for (int i = 0; i < kNumStems; ++i)
    {
        stemGain[static_cast<size_t>(i)].store(1.0f, std::memory_order_relaxed);
        stemKill[static_cast<size_t>(i)].store(false, std::memory_order_relaxed);
        stemSolo[static_cast<size_t>(i)].store(false, std::memory_order_relaxed);
        stemPeak[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
        smoothedGain[static_cast<size_t>(i)] = 1.0f;
    }
}

void StemDJMixerAudioProcessor::fillInPluginDescription(juce::PluginDescription& desc) const
{
    if (const auto* info = studio::findCoreEffect("core_stem_djmixer"))
    {
        desc = studio::makeCoreEffectDescription(*info);
        return;
    }
    desc.name = "StemDJMixer";
    desc.descriptiveName = "Real-time 5-stem DJ mixer (Drums, Bass, Vocal, Melody, Other) with kill/solo & macros.";
    desc.pluginFormatName = studio::coreEffectFormatName;
    desc.category = "Multi-Effects";
    desc.manufacturerName = studio::coreEffectManufacturer;
    desc.version = "1.0.0";
    desc.fileOrIdentifier = "core_stem_djmixer";
    desc.uniqueId = 0x464B0508;
    desc.deprecatedUid = desc.uniqueId;
    desc.isInstrument = false;
    desc.numInputChannels = 2;
    desc.numOutputChannels = 2;
}

bool StemDJMixerAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void StemDJMixerAudioProcessor::prepareToPlay(double sampleRate, int)
{
    dsp.prepare(sampleRate);
    for (int i = 0; i < kNumStems; ++i)
        smoothedGain[static_cast<size_t>(i)] = stemGain[static_cast<size_t>(i)].load(std::memory_order_relaxed);
}

void StemDJMixerAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    bool anySolo = false;
    for (int s = 0; s < kNumStems; ++s)
        anySolo = anySolo || stemSolo[static_cast<size_t>(s)].load(std::memory_order_relaxed);

    std::array<float, kNumStems> targetGains {};
    for (int s = 0; s < kNumStems; ++s)
    {
        const bool audible = !stemKill[static_cast<size_t>(s)].load(std::memory_order_relaxed)
                          && (!anySolo || stemSolo[static_cast<size_t>(s)].load(std::memory_order_relaxed));
        targetGains[static_cast<size_t>(s)] = audible ? stemGain[static_cast<size_t>(s)].load(std::memory_order_relaxed) : 0.0f;
    }

    const float f = focus.load(std::memory_order_relaxed);
    const float outG = outputGain.load(std::memory_order_relaxed);
    float* pL = buffer.getWritePointer(0);
    float* pR = numCh > 1 ? buffer.getWritePointer(1) : nullptr;

    std::array<float, kNumStems> peaks {};
    float maxOut = 0.0f;
    std::array<float, kNumStems> sL {}, sR {};
    const float smooth = 0.008f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = pL[i];
        const float inR = pR != nullptr ? pR[i] : inL;
        dsp.splitFrame(inL, inR, f, sL, sR);

        float sumL = 0.0f;
        float sumR = 0.0f;
        for (int s = 0; s < kNumStems; ++s)
        {
            const auto idx = static_cast<size_t>(s);
            smoothedGain[idx] += (targetGains[idx] - smoothedGain[idx]) * smooth;
            const float g = smoothedGain[idx];
            const float ol = sL[idx] * g;
            const float or_ = sR[idx] * g;
            sumL += ol;
            sumR += or_;
            peaks[idx] = juce::jmax(peaks[idx], juce::jmax(std::abs(ol), std::abs(or_)));
        }

        sumL *= outG;
        sumR *= outG;
        pL[i] = sumL;
        if (pR != nullptr)
            pR[i] = sumR;
        maxOut = juce::jmax(maxOut, juce::jmax(std::abs(sumL), std::abs(sumR)));
    }

    for (int s = 0; s < kNumStems; ++s)
    {
        float prev = stemPeak[static_cast<size_t>(s)].load(std::memory_order_relaxed);
        const float cur = peaks[static_cast<size_t>(s)];
        while (cur > prev && !stemPeak[static_cast<size_t>(s)].compare_exchange_weak(prev, cur, std::memory_order_relaxed))
        {
        }
    }
    float prevOut = outPeak.load(std::memory_order_relaxed);
    while (maxOut > prevOut && !outPeak.compare_exchange_weak(prevOut, maxOut, std::memory_order_relaxed))
    {
    }
}

float StemDJMixerAudioProcessor::getStemGain(int stem) const
{
    return (stem >= 0 && stem < kNumStems) ? stemGain[static_cast<size_t>(stem)].load(std::memory_order_relaxed) : 1.0f;
}

void StemDJMixerAudioProcessor::setStemGain(int stem, float g)
{
    if (stem >= 0 && stem < kNumStems)
        stemGain[static_cast<size_t>(stem)].store(juce::jlimit(0.0f, 1.5f, g), std::memory_order_relaxed);
}

bool StemDJMixerAudioProcessor::isStemKilled(int stem) const
{
    return (stem >= 0 && stem < kNumStems) ? stemKill[static_cast<size_t>(stem)].load(std::memory_order_relaxed) : false;
}

void StemDJMixerAudioProcessor::setStemKilled(int stem, bool killed)
{
    if (stem >= 0 && stem < kNumStems)
        stemKill[static_cast<size_t>(stem)].store(killed, std::memory_order_relaxed);
}

bool StemDJMixerAudioProcessor::isStemSoloed(int stem) const
{
    return (stem >= 0 && stem < kNumStems) ? stemSolo[static_cast<size_t>(stem)].load(std::memory_order_relaxed) : false;
}

void StemDJMixerAudioProcessor::setStemSoloed(int stem, bool soloed)
{
    if (stem >= 0 && stem < kNumStems)
        stemSolo[static_cast<size_t>(stem)].store(soloed, std::memory_order_relaxed);
}

void StemDJMixerAudioProcessor::applyMacroInstrumental()
{
    for (int s = 0; s < kNumStems; ++s)
    {
        stemSolo[static_cast<size_t>(s)].store(false, std::memory_order_relaxed);
        stemKill[static_cast<size_t>(s)].store(s == StemVocal, std::memory_order_relaxed);
        stemGain[static_cast<size_t>(s)].store(1.0f, std::memory_order_relaxed);
    }
}

void StemDJMixerAudioProcessor::applyMacroAcapella()
{
    for (int s = 0; s < kNumStems; ++s)
    {
        stemKill[static_cast<size_t>(s)].store(false, std::memory_order_relaxed);
        stemSolo[static_cast<size_t>(s)].store(s == StemVocal, std::memory_order_relaxed);
        stemGain[static_cast<size_t>(s)].store(1.0f, std::memory_order_relaxed);
    }
}

void StemDJMixerAudioProcessor::applyMacroBeatOnly()
{
    for (int s = 0; s < kNumStems; ++s)
    {
        stemSolo[static_cast<size_t>(s)].store(false, std::memory_order_relaxed);
        stemKill[static_cast<size_t>(s)].store(!(s == StemDrums || s == StemBass), std::memory_order_relaxed);
        stemGain[static_cast<size_t>(s)].store(1.0f, std::memory_order_relaxed);
    }
}

void StemDJMixerAudioProcessor::resetAllStems()
{
    for (int s = 0; s < kNumStems; ++s)
    {
        stemSolo[static_cast<size_t>(s)].store(false, std::memory_order_relaxed);
        stemKill[static_cast<size_t>(s)].store(false, std::memory_order_relaxed);
        stemGain[static_cast<size_t>(s)].store(1.0f, std::memory_order_relaxed);
    }
    outputGain.store(1.0f, std::memory_order_relaxed);
}

float StemDJMixerAudioProcessor::consumeStemPeak(int stem)
{
    return (stem >= 0 && stem < kNumStems) ? stemPeak[static_cast<size_t>(stem)].exchange(0.0f, std::memory_order_relaxed) : 0.0f;
}

float StemDJMixerAudioProcessor::consumeOutputPeak()
{
    return outPeak.exchange(0.0f, std::memory_order_relaxed);
}

juce::AudioProcessorEditor* StemDJMixerAudioProcessor::createEditor()
{
    return new StemDJMixerAudioProcessorEditor(*this);
}

void StemDJMixerAudioProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    juce::XmlElement root("STEM_DJ_MIXER");
    root.setAttribute("focus", static_cast<double>(focus.load(std::memory_order_relaxed)));
    root.setAttribute("outputGain", static_cast<double>(outputGain.load(std::memory_order_relaxed)));
    for (int s = 0; s < kNumStems; ++s)
    {
        auto* el = root.createNewChildElement("STEM");
        el->setAttribute("id", s);
        el->setAttribute("gain", static_cast<double>(stemGain[static_cast<size_t>(s)].load(std::memory_order_relaxed)));
        el->setAttribute("kill", stemKill[static_cast<size_t>(s)].load(std::memory_order_relaxed));
        el->setAttribute("solo", stemSolo[static_cast<size_t>(s)].load(std::memory_order_relaxed));
    }
    copyXmlToBinary(root, dest);
}

void StemDJMixerAudioProcessor::setStateInformation(const void* data, int size)
{
    if (auto xml = getXmlFromBinary(data, size))
    {
        if (!xml->hasTagName("STEM_DJ_MIXER"))
            return;
        focus.store(juce::jlimit(0.0f, 1.0f, static_cast<float>(xml->getDoubleAttribute("focus", 0.65))), std::memory_order_relaxed);
        outputGain.store(juce::jlimit(0.0f, 2.0f, static_cast<float>(xml->getDoubleAttribute("outputGain", 1.0))), std::memory_order_relaxed);
        for (auto* child : xml->getChildWithTagNameIterator("STEM"))
        {
            const int s = child->getIntAttribute("id", -1);
            if (s < 0 || s >= kNumStems)
                continue;
            stemGain[static_cast<size_t>(s)].store(juce::jlimit(0.0f, 1.5f, static_cast<float>(child->getDoubleAttribute("gain", 1.0))), std::memory_order_relaxed);
            stemKill[static_cast<size_t>(s)].store(child->getBoolAttribute("kill", false), std::memory_order_relaxed);
            stemSolo[static_cast<size_t>(s)].store(child->getBoolAttribute("solo", false), std::memory_order_relaxed);
        }
    }
}
} // namespace stems
