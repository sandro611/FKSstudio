#include "SliceScramblerProcessor.h"
#include "SliceScramblerEditor.h"
#include "CoreInstruments.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace studio::slicescr
{
SliceScramblerAudioProcessor::SliceScramblerAudioProcessor()
    : AudioPluginInstance(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMETERS", createParameterLayout())
{
    formatManager.registerBasicFormats();
    heldNotes.reserve(128);

    pSliceMode = apvts.getRawParameterValue("sliceMode");
    pSliceCount = apvts.getRawParameterValue("sliceCount");
    pTransientSens = apvts.getRawParameterValue("transientSens");
    pScrambleProb = apvts.getRawParameterValue("scrambleProb");

    pArpOn = apvts.getRawParameterValue("arpOn");
    pArpMode = apvts.getRawParameterValue("arpMode");
    pArpRate = apvts.getRawParameterValue("arpRate");
    pArpGate = apvts.getRawParameterValue("arpGate");
    pArpBpm = apvts.getRawParameterValue("arpBpm");

    pDelayTimeMs = apvts.getRawParameterValue("delayTime");
    pDelayFeedback = apvts.getRawParameterValue("delayFeedback");
    pDelayMix = apvts.getRawParameterValue("delayMix");
    pReverbSize = apvts.getRawParameterValue("reverbSize");
    pReverbDamp = apvts.getRawParameterValue("reverbDamp");
    pReverbMix = apvts.getRawParameterValue("reverbMix");
    pMasterCutoff = apvts.getRawParameterValue("masterCutoff");
    pMasterGainDb = apvts.getRawParameterValue("masterGain");

    for (size_t i = 0; i < SliceConfig::kMaxSlices; ++i)
    {
        auto& sp = sliceParamPtrs[i];
        const int idx = static_cast<int>(i);
        sp.attack     = apvts.getRawParameterValue(SliceConfig::sliceParamId(idx, "attack"));
        sp.decay      = apvts.getRawParameterValue(SliceConfig::sliceParamId(idx, "decay"));
        sp.sustain    = apvts.getRawParameterValue(SliceConfig::sliceParamId(idx, "sustain"));
        sp.release    = apvts.getRawParameterValue(SliceConfig::sliceParamId(idx, "release"));
        sp.filterType = apvts.getRawParameterValue(SliceConfig::sliceParamId(idx, "filterType"));
        sp.cutoff     = apvts.getRawParameterValue(SliceConfig::sliceParamId(idx, "cutoff"));
        sp.resonance  = apvts.getRawParameterValue(SliceConfig::sliceParamId(idx, "resonance"));
        sp.drive      = apvts.getRawParameterValue(SliceConfig::sliceParamId(idx, "drive"));
        sp.crush      = apvts.getRawParameterValue(SliceConfig::sliceParamId(idx, "crush"));
        sp.pitch      = apvts.getRawParameterValue(SliceConfig::sliceParamId(idx, "pitch"));
        sp.pan        = apvts.getRawParameterValue(SliceConfig::sliceParamId(idx, "pan"));
        sp.gain       = apvts.getRawParameterValue(SliceConfig::sliceParamId(idx, "gain"));
    }

    startTimerHz(10);
}

SliceScramblerAudioProcessor::~SliceScramblerAudioProcessor()
{
    stopTimer();
}

void SliceScramblerAudioProcessor::fillInPluginDescription(juce::PluginDescription& desc) const
{
    if (const auto* info = studio::findCoreInstrument("core.slicescrambler"))
    {
        desc = studio::makeCoreInstrumentDescription(*info);
        return;
    }

    desc.name = "SliceScrambler";
    desc.descriptiveName = "Sample slicer, scrambler, per-slice FX and tempo-synced arpeggiator";
    desc.pluginFormatName = studio::coreInstrumentFormatName;
    desc.category = "Sampler";
    desc.manufacturerName = studio::coreInstrumentManufacturer;
    desc.version = "1.0.0";
    desc.fileOrIdentifier = "core.slicescrambler";
    desc.uniqueId = 0x464B5301;
    desc.deprecatedUid = 0x464B5301;
    desc.isInstrument = true;
    desc.numInputChannels = 0;
    desc.numOutputChannels = 2;
}

juce::AudioProcessorValueTreeState::ParameterLayout SliceScramblerAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "sliceMode", 1 }, "Slice Mode", juce::StringArray{ "Equal", "Transient" }, 0));
    params.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{ "sliceCount", 1 }, "Slice Count", 2, SliceConfig::kMaxSlices, 8));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "transientSens", 1 }, "Transient Sensitivity",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.55f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "scrambleProb", 1 }, "Scramble Prob %",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "arpOn", 1 }, "Arp On", false));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "arpMode", 1 }, "Arp Mode",
        juce::StringArray{ "Up", "Down", "Up/Down", "Random All", "Random Held" }, 3));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "arpRate", 1 }, "Arp Rate",
        juce::StringArray{ "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" }, 3));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "arpGate", 1 }, "Arp Gate",
        juce::NormalisableRange<float>(0.1f, 1.0f, 0.01f), 0.75f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "arpBpm", 1 }, "Internal BPM",
        juce::NormalisableRange<float>(50.0f, 220.0f, 0.1f), 120.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "delayTime", 1 }, "Delay Time (ms)",
        juce::NormalisableRange<float>(20.0f, 1200.0f, 1.0f, 0.5f), 280.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "delayFeedback", 1 }, "Delay Feedback",
        juce::NormalisableRange<float>(0.0f, 0.90f, 0.01f), 0.35f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "delayMix", 1 }, "Delay Mix",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.15f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "reverbSize", 1 }, "Reverb Size",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.45f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "reverbDamp", 1 }, "Reverb Damping",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.5f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "reverbMix", 1 }, "Reverb Mix",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.18f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "masterCutoff", 1 }, "Master Filter",
        juce::NormalisableRange<float>(100.0f, 20000.0f, 1.0f, 0.3f), 20000.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "masterGain", 1 }, "Master Gain (dB)",
        juce::NormalisableRange<float>(-24.0f, 12.0f, 0.1f), 0.0f));

    for (int i = 0; i < SliceConfig::kMaxSlices; ++i)
    {
        auto pfx = "Slice " + juce::String(i + 1) + " ";

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ SliceConfig::sliceParamId(i, "attack"), 1 }, pfx + "Attack",
            juce::NormalisableRange<float>(0.001f, 2.0f, 0.001f, 0.4f), 0.004f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ SliceConfig::sliceParamId(i, "decay"), 1 }, pfx + "Decay",
            juce::NormalisableRange<float>(0.01f, 3.0f, 0.001f, 0.4f), 0.25f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ SliceConfig::sliceParamId(i, "sustain"), 1 }, pfx + "Sustain",
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.85f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ SliceConfig::sliceParamId(i, "release"), 1 }, pfx + "Release",
            juce::NormalisableRange<float>(0.005f, 3.0f, 0.001f, 0.4f), 0.12f));

        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{ SliceConfig::sliceParamId(i, "filterType"), 1 }, pfx + "Filter Type",
            juce::StringArray{ "Bypass", "LowPass", "HighPass", "BandPass" }, 0));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ SliceConfig::sliceParamId(i, "cutoff"), 1 }, pfx + "Cutoff",
            juce::NormalisableRange<float>(40.0f, 20000.0f, 1.0f, 0.3f), 16000.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ SliceConfig::sliceParamId(i, "resonance"), 1 }, pfx + "Resonance",
            juce::NormalisableRange<float>(0.5f, 10.0f, 0.01f, 0.6f), 0.71f));

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ SliceConfig::sliceParamId(i, "drive"), 1 }, pfx + "Drive",
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ SliceConfig::sliceParamId(i, "crush"), 1 }, pfx + "Crush",
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ SliceConfig::sliceParamId(i, "pitch"), 1 }, pfx + "Pitch",
            juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ SliceConfig::sliceParamId(i, "pan"), 1 }, pfx + "Pan",
            juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ SliceConfig::sliceParamId(i, "gain"), 1 }, pfx + "Level",
            juce::NormalisableRange<float>(0.0f, 1.5f, 0.01f), 1.0f));
    }

    return { params.begin(), params.end() };
}

void SliceScramblerAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    hostSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;

    for (auto& v : voices)
        v.prepare(hostSampleRate);

    const int maxDelaySamples = static_cast<int>(hostSampleRate * 2.5);
    delayBufferL.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
    delayBufferR.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
    delayWritePos = 0;

    juce::dsp::ProcessSpec spec{};
    spec.sampleRate = hostSampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32>(juce::jmax(1, samplesPerBlock));
    spec.numChannels = 2;

    globalReverb.prepare(spec);
    globalReverb.reset();

    masterFilter.prepare(spec);
    masterFilter.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
    masterFilter.setResonance(0.707f);
    masterFilter.reset();

    heldNotes.clear();
    samplesUntilNextStep = 0.0;
    samplesUntilGateOff = -1.0;
}

void SliceScramblerAudioProcessor::releaseResources()
{
    for (auto& v : voices)
        v.reset();
}

bool SliceScramblerAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void SliceScramblerAudioProcessor::timerCallback()
{
    retiredSamples.erase(
        std::remove_if(retiredSamples.begin(), retiredSamples.end(),
                       [](const auto& ptr) { return ptr.use_count() == 1; }),
        retiredSamples.end());
}

bool SliceScramblerAudioProcessor::loadSampleFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (!reader || reader->lengthInSamples <= 0)
        return false;

    const int maxLoadSamples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, static_cast<juce::int64>(44100) * 120));
    auto newSample = std::make_shared<SampleData>();
    newSample->sampleRate = reader->sampleRate;
    newSample->filePath = file.getFullPathName();
    newSample->buffer.setSize(juce::jlimit(1, 2, static_cast<int>(reader->numChannels)), maxLoadSamples);
    reader->read(&newSample->buffer, 0, maxLoadSamples, 0, true, newSample->buffer.getNumChannels() > 1);

    newSample->minPeaks.resize(SliceConfig::kWaveformPoints, 0.0f);
    newSample->maxPeaks.resize(SliceConfig::kWaveformPoints, 0.0f);
    const int total = newSample->getNumSamples();
    const float* ch0 = newSample->buffer.getReadPointer(0);
    for (int i = 0; i < SliceConfig::kWaveformPoints; ++i)
    {
        const int s0 = (i * total) / SliceConfig::kWaveformPoints;
        const int s1 = juce::jmax(s0 + 1, ((i + 1) * total) / SliceConfig::kWaveformPoints);
        float mn = 0.0f, mx = 0.0f;
        for (int s = s0; s < s1 && s < total; ++s)
        {
            const float val = ch0[s];
            if (val < mn) mn = val;
            if (val > mx) mx = val;
        }
        newSample->minPeaks[static_cast<size_t>(i)] = mn;
        newSample->maxPeaks[static_cast<size_t>(i)] = mx;
    }

    {
        const juce::SpinLock::ScopedLockType sl(sampleLock);
        if (currentSample)
            retiredSamples.push_back(currentSample);
        currentSample = std::move(newSample);
    }

    recomputeSlices();
    return true;
}

void SliceScramblerAudioProcessor::recomputeSlices()
{
    auto sample = getSampleData();
    const int count = juce::jlimit(2, SliceConfig::kMaxSlices, static_cast<int>(std::lround(pSliceCount->load())));
    const int mode = static_cast<int>(std::lround(pSliceMode->load()));
    const float sens = pTransientSens->load();

    SliceLayout nextLayout;
    {
        const juce::SpinLock::ScopedLockType sl(layoutLock);
        nextLayout = currentLayout;
    }
    nextLayout.numSlices = count;

    if (!sample || !sample->isValid())
    {
        for (size_t i = 0; i < SliceConfig::kMaxSlices; ++i)
        {
            nextLayout.starts[i] = 0;
            nextLayout.ends[i] = 0;
        }
    }
    else
    {
        const int total = sample->getNumSamples();
        if (mode == 0 || total < count * 64)
        {
            for (size_t i = 0; i < static_cast<size_t>(count); ++i)
            {
                const int idx = static_cast<int>(i);
                nextLayout.starts[i] = (idx * total) / count;
                nextLayout.ends[i] = ((idx + 1) * total) / count;
            }
        }
        else
        {
            const int hop = juce::jmax(128, static_cast<int>(sample->sampleRate * 0.01));
            const int numFrames = total / hop;
            const float* ch0 = sample->buffer.getReadPointer(0);

            std::vector<float> rms(static_cast<size_t>(numFrames), 0.0f);
            float maxRms = 1e-6f;
            for (int f = 0; f < numFrames; ++f)
            {
                const int start = f * hop;
                const int end = juce::jmin(total, start + hop);
                double sum = 0.0;
                for (int s = start; s < end; ++s)
                    sum += static_cast<double>(ch0[s]) * ch0[s];
                rms[static_cast<size_t>(f)] = static_cast<float>(std::sqrt(sum / juce::jmax(1, end - start)));
                maxRms = juce::jmax(maxRms, rms[static_cast<size_t>(f)]);
            }

            struct Peak { int samplePos; float flux; };
            std::vector<Peak> candidates;
            const float threshold = (1.0f - sens) * 0.35f * maxRms + 0.01f * maxRms;
            const int minGapSamples = static_cast<int>(sample->sampleRate * 0.05);

            for (int f = 1; f < numFrames - 1; ++f)
            {
                const float diff = rms[static_cast<size_t>(f)] - rms[static_cast<size_t>(f - 1)];
                if (diff > threshold && rms[static_cast<size_t>(f)] >= rms[static_cast<size_t>(f + 1)])
                    candidates.push_back({ f * hop, diff });
            }

            std::sort(candidates.begin(), candidates.end(),
                      [](const Peak& a, const Peak& b) { return a.flux > b.flux; });

            std::vector<int> boundaries;
            boundaries.push_back(0);
            for (const auto& c : candidates)
            {
                if (static_cast<int>(boundaries.size()) >= count)
                    break;
                bool farEnough = true;
                for (int existing : boundaries)
                {
                    if (std::abs(c.samplePos - existing) < minGapSamples || (total - c.samplePos) < minGapSamples)
                    {
                        farEnough = false;
                        break;
                    }
                }
                if (farEnough)
                    boundaries.push_back(c.samplePos);
            }

            while (static_cast<int>(boundaries.size()) < count)
            {
                std::sort(boundaries.begin(), boundaries.end());
                int bestIdx = 0;
                int bestSpan = 0;
                for (size_t i = 0; i < boundaries.size(); ++i)
                {
                    const int nextB = (i + 1 < boundaries.size()) ? boundaries[i + 1] : total;
                    const int span = nextB - boundaries[i];
                    if (span > bestSpan)
                    {
                        bestSpan = span;
                        bestIdx = boundaries[i] + span / 2;
                    }
                }
                boundaries.push_back(bestIdx);
            }

            std::sort(boundaries.begin(), boundaries.end());
            for (size_t i = 0; i < static_cast<size_t>(count); ++i)
            {
                nextLayout.starts[i] = boundaries[i];
                nextLayout.ends[i] = (i + 1 < static_cast<size_t>(count)) ? boundaries[i + 1] : total;
            }
        }
    }

    const juce::SpinLock::ScopedLockType sl(layoutLock);
    currentLayout = nextLayout;
}

void SliceScramblerAudioProcessor::scrambleSlices()
{
    const juce::SpinLock::ScopedLockType sl(layoutLock);
    const int n = juce::jlimit(2, SliceConfig::kMaxSlices, currentLayout.numSlices);
    for (int i = 0; i < SliceConfig::kMaxSlices; ++i)
        currentLayout.scrambleOrder[static_cast<size_t>(i)] = i;

    std::shuffle(currentLayout.scrambleOrder.begin(),
                 currentLayout.scrambleOrder.begin() + n,
                 rng);
}

void SliceScramblerAudioProcessor::resetScramble()
{
    const juce::SpinLock::ScopedLockType sl(layoutLock);
    for (int i = 0; i < SliceConfig::kMaxSlices; ++i)
        currentLayout.scrambleOrder[static_cast<size_t>(i)] = i;
}

void SliceScramblerAudioProcessor::copySliceParamsToAll(int sourceSlice)
{
    if (sourceSlice < 0 || sourceSlice >= SliceConfig::kMaxSlices)
        return;

    static constexpr const char* suffixes[] = {
        "attack", "decay", "sustain", "release",
        "filterType", "cutoff", "resonance",
        "drive", "crush", "pitch", "pan", "gain"
    };

    for (const char* sfx : suffixes)
    {
        auto* srcParam = apvts.getParameter(SliceConfig::sliceParamId(sourceSlice, sfx));
        if (!srcParam)
            continue;
        const float normVal = srcParam->getValue();

        for (int dst = 0; dst < SliceConfig::kMaxSlices; ++dst)
        {
            if (dst == sourceSlice)
                continue;
            if (auto* dstParam = apvts.getParameter(SliceConfig::sliceParamId(dst, sfx)))
                dstParam->setValueNotifyingHost(normVal);
        }
    }
}

void SliceScramblerAudioProcessor::triggerSliceFromUI(int sliceIndex)
{
    if (sliceIndex >= 0 && sliceIndex < SliceConfig::kMaxSlices)
        pendingUiTriggers.fetch_or(1u << sliceIndex, std::memory_order_release);
}

void SliceScramblerAudioProcessor::releaseSliceFromUI(int sliceIndex)
{
    if (sliceIndex >= 0 && sliceIndex < SliceConfig::kMaxSlices)
        pendingUiReleases.fetch_or(1u << sliceIndex, std::memory_order_release);
}

std::shared_ptr<const SampleData> SliceScramblerAudioProcessor::getSampleData() const
{
    const juce::SpinLock::ScopedLockType sl(sampleLock);
    return currentSample;
}

SliceLayout SliceScramblerAudioProcessor::getSliceLayoutCopy() const
{
    const juce::SpinLock::ScopedLockType sl(layoutLock);
    return currentLayout;
}

int SliceScramblerAudioProcessor::noteToSlice(int midiNote, int numSlices) const noexcept
{
    const int offset = midiNote - 36;
    return ((offset % numSlices) + numSlices) % numSlices;
}

int SliceScramblerAudioProcessor::resolveScrambledSlice(int logicalSlice, const SliceLayout& layout, float scrambleProbPct)
{
    const int numSlices = juce::jlimit(2, SliceConfig::kMaxSlices, layout.numSlices);
    int mapped = layout.scrambleOrder[static_cast<size_t>(logicalSlice % numSlices)] % numSlices;
    if (scrambleProbPct > 0.01f)
    {
        std::uniform_real_distribution<float> dist(0.0f, 100.0f);
        if (dist(rng) < scrambleProbPct)
        {
            std::uniform_int_distribution<int> sDist(0, numSlices - 1);
            mapped = sDist(rng);
        }
    }
    return mapped;
}

void SliceScramblerAudioProcessor::triggerVoice(int sliceIndex,
                                                int midiNote,
                                                bool fromArp,
                                                const std::shared_ptr<const SampleData>& sample,
                                                const SliceLayout& layout)
{
    if (!sample || !sample->isValid())
        return;

    const int n = juce::jlimit(2, SliceConfig::kMaxSlices, layout.numSlices);
    const int sIdx = juce::jlimit(0, n - 1, sliceIndex);
    const int startS = layout.starts[static_cast<size_t>(sIdx)];
    const int endS = layout.ends[static_cast<size_t>(sIdx)];

    SliceVoice* chosen = nullptr;
    uint64_t oldestAge = std::numeric_limits<uint64_t>::max();
    for (auto& v : voices)
    {
        if (!v.active)
        {
            chosen = &v;
            break;
        }
        if (v.age < oldestAge)
        {
            oldestAge = v.age;
            chosen = &v;
        }
    }

    if (chosen)
    {
        chosen->trigger(sIdx, startS, endS, midiNote, fromArp, sample->sampleRate,
                        sliceParamPtrs[static_cast<size_t>(sIdx)], ++voiceAgeCounter);
    }
}

void SliceScramblerAudioProcessor::releaseMidiNoteVoices(int midiNote)
{
    for (auto& v : voices)
        if (v.active && !v.isArpVoice && v.midiNote == midiNote)
            v.releaseNote();
}

void SliceScramblerAudioProcessor::releaseArpVoices()
{
    for (auto& v : voices)
        if (v.active && v.isArpVoice)
            v.releaseNote();
}

int SliceScramblerAudioProcessor::pickNextArpSlice(int numSlices, int arpMode)
{
    if (arpMode == 3)
    {
        std::uniform_int_distribution<int> dist(0, numSlices - 1);
        return dist(rng);
    }

    if (heldNotes.size() <= 1)
    {
        if (arpMode == 4)
        {
            std::uniform_int_distribution<int> dist(0, numSlices - 1);
            return dist(rng);
        }
        if (arpMode == 0)
        {
            const int s = arpStep % numSlices;
            ++arpStep;
            return s;
        }
        if (arpMode == 1)
        {
            const int s = (numSlices - 1) - (arpStep % numSlices);
            ++arpStep;
            return s;
        }

        arpStep = juce::jlimit(0, numSlices - 1, arpStep);
        const int s = arpStep;
        arpStep += arpPingPongDir;
        if (arpStep >= numSlices - 1)
        {
            arpStep = numSlices - 1;
            arpPingPongDir = -1;
        }
        else if (arpStep <= 0)
        {
            arpStep = 0;
            arpPingPongDir = 1;
        }
        return s;
    }

    const int heldCount = static_cast<int>(heldNotes.size());
    if (arpMode == 4)
    {
        std::uniform_int_distribution<int> dist(0, heldCount - 1);
        return noteToSlice(heldNotes[static_cast<size_t>(dist(rng))], numSlices);
    }
    if (arpMode == 0)
    {
        const int note = heldNotes[static_cast<size_t>(arpStep % heldCount)];
        ++arpStep;
        return noteToSlice(note, numSlices);
    }
    if (arpMode == 1)
    {
        const int idx = (heldCount - 1) - (arpStep % heldCount);
        ++arpStep;
        return noteToSlice(heldNotes[static_cast<size_t>(idx)], numSlices);
    }

    arpStep = juce::jlimit(0, heldCount - 1, arpStep);
    const int note = heldNotes[static_cast<size_t>(arpStep)];
    arpStep += arpPingPongDir;
    if (arpStep >= heldCount - 1)
    {
        arpStep = heldCount - 1;
        arpPingPongDir = -1;
    }
    else if (arpStep <= 0)
    {
        arpStep = 0;
        arpPingPongDir = 1;
    }
    return noteToSlice(note, numSlices);
}

double SliceScramblerAudioProcessor::getBeatsPerArpStep(int rateIdx) const noexcept
{
    switch (rateIdx)
    {
        case 0: return 1.0;
        case 1: return 0.5;
        case 2: return 1.0 / 3.0;
        case 3: return 0.25;
        case 4: return 1.0 / 6.0;
        case 5: return 0.125;
        default: return 0.25;
    }
}

void SliceScramblerAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const int numSamples = buffer.getNumSamples();
    if (numSamples == 0)
        return;

    std::shared_ptr<const SampleData> blockSample;
    {
        const juce::SpinLock::ScopedTryLockType sl(sampleLock);
        if (sl.isLocked())
            blockSample = currentSample;
    }
    {
        const juce::SpinLock::ScopedTryLockType sl(layoutLock);
        if (sl.isLocked())
            audioLayout = currentLayout;
    }

    const int numSlices = juce::jlimit(2, SliceConfig::kMaxSlices, audioLayout.numSlices);
    const float scrambleProb = pScrambleProb->load();

    for (auto& v : voices)
        if (v.active)
            v.updateParams(sliceParamPtrs[static_cast<size_t>(v.sliceIndex)]);

    const uint32_t uiTrig = pendingUiTriggers.exchange(0, std::memory_order_acq_rel);
    const uint32_t uiRel  = pendingUiReleases.exchange(0, std::memory_order_acq_rel);
    if (blockSample && blockSample->isValid())
    {
        for (int i = 0; i < numSlices; ++i)
        {
            if (uiTrig & (1u << i))
            {
                const int target = resolveScrambledSlice(i, audioLayout, scrambleProb);
                triggerVoice(target, 1000 + i, false, blockSample, audioLayout);
            }
            if (uiRel & (1u << i))
                releaseMidiNoteVoices(1000 + i);
        }
    }

    const bool arpEnabled = pArpOn->load() > 0.5f;
    const int arpMode = static_cast<int>(std::lround(pArpMode->load()));
    const int arpRate = static_cast<int>(std::lround(pArpRate->load()));
    const float arpGate = pArpGate->load();

    double bpm = static_cast<double>(pArpBpm->load());
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (pos->getBpm().hasValue() && *pos->getBpm() > 10.0)
                bpm = *pos->getBpm();
        }
    }
    const double stepSamples = (60.0 / bpm) * getBeatsPerArpStep(arpRate) * hostSampleRate;

    if (!arpEnabled && !heldNotes.empty())
        heldNotes.clear();

    auto midiIt = midiMessages.cbegin();
    const auto midiEnd = midiMessages.cend();

    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : outL;

    const float delayTimeMs = pDelayTimeMs->load();
    const float delayFeedback = pDelayFeedback->load();
    const float delayMix = pDelayMix->load();
    const int delayBufSize = static_cast<int>(delayBufferL.size());
    const float delaySamplesL = juce::jlimit(1.0f, static_cast<float>(delayBufSize - 2),
                                             static_cast<float>(delayTimeMs * 0.001 * hostSampleRate));
    const float delaySamplesR = juce::jlimit(1.0f, static_cast<float>(delayBufSize - 2),
                                             delaySamplesL * 1.12f);

    masterFilter.setCutoffFrequency(juce::jlimit(80.0f, static_cast<float>(hostSampleRate * 0.45), pMasterCutoff->load()));
    const float masterGain = juce::Decibels::decibelsToGain(pMasterGainDb->load());

    uint32_t activeMask = 0;

    for (int sampleIdx = 0; sampleIdx < numSamples; ++sampleIdx)
    {
        while (midiIt != midiEnd && (*midiIt).samplePosition <= sampleIdx)
        {
            const auto msg = (*midiIt).getMessage();
            ++midiIt;

            if (msg.isNoteOn())
            {
                const int note = msg.getNoteNumber();
                if (arpEnabled)
                {
                    const bool wasEmpty = heldNotes.empty();
                    if (std::find(heldNotes.begin(), heldNotes.end(), note) == heldNotes.end())
                    {
                        heldNotes.push_back(note);
                        std::sort(heldNotes.begin(), heldNotes.end());
                    }
                    if (wasEmpty)
                    {
                        arpStep = 0;
                        arpPingPongDir = 1;
                        samplesUntilNextStep = 0.0;
                        samplesUntilGateOff = -1.0;
                    }
                }
                else
                {
                    const int logical = noteToSlice(note, numSlices);
                    const int target = resolveScrambledSlice(logical, audioLayout, scrambleProb);
                    if (blockSample && blockSample->isValid())
                        triggerVoice(target, note, false, blockSample, audioLayout);
                }
            }
            else if (msg.isNoteOff())
            {
                const int note = msg.getNoteNumber();
                if (arpEnabled)
                {
                    heldNotes.erase(std::remove(heldNotes.begin(), heldNotes.end(), note), heldNotes.end());
                    if (heldNotes.empty())
                    {
                        releaseArpVoices();
                        samplesUntilGateOff = -1.0;
                    }
                }
                else
                {
                    releaseMidiNoteVoices(note);
                }
            }
            else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            {
                heldNotes.clear();
                for (auto& v : voices)
                    v.releaseNote();
            }
        }

        if (arpEnabled && !heldNotes.empty())
        {
            if (samplesUntilGateOff >= 0.0)
            {
                samplesUntilGateOff -= 1.0;
                if (samplesUntilGateOff <= 0.0)
                {
                    releaseArpVoices();
                    samplesUntilGateOff = -1.0;
                }
            }

            if (samplesUntilNextStep <= 0.0)
            {
                releaseArpVoices();
                const int logical = pickNextArpSlice(numSlices, arpMode);
                const int target = resolveScrambledSlice(logical, audioLayout, scrambleProb);
                if (blockSample && blockSample->isValid())
                    triggerVoice(target, -2, true, blockSample, audioLayout);

                samplesUntilNextStep += stepSamples;
                samplesUntilGateOff = stepSamples * static_cast<double>(arpGate);
            }
            samplesUntilNextStep -= 1.0;
        }

        float mixL = 0.0f;
        float mixR = 0.0f;
        if (blockSample && blockSample->isValid())
        {
            for (auto& v : voices)
            {
                if (v.active)
                {
                    float vl = 0.0f, vr = 0.0f;
                    v.renderSample(*blockSample, vl, vr);
                    mixL += vl;
                    mixR += vr;
                    if (v.active)
                        activeMask |= (1u << v.sliceIndex);
                }
            }
        }

        if (delayBufSize > 4)
        {
            auto readDelay = [&](const std::vector<float>& buf, float delaySamps) -> float
            {
                float rp = static_cast<float>(delayWritePos) - delaySamps;
                if (rp < 0.0f) rp += static_cast<float>(delayBufSize);
                const int i0 = static_cast<int>(rp) % delayBufSize;
                const int i1 = (i0 + 1) % delayBufSize;
                const float frac = rp - std::floor(rp);
                return buf[static_cast<size_t>(i0)] + (buf[static_cast<size_t>(i1)] - buf[static_cast<size_t>(i0)]) * frac;
            };

            const float dL = readDelay(delayBufferL, delaySamplesL);
            const float dR = readDelay(delayBufferR, delaySamplesR);

            delayBufferL[static_cast<size_t>(delayWritePos)] = mixL + dR * delayFeedback;
            delayBufferR[static_cast<size_t>(delayWritePos)] = mixR + dL * delayFeedback;
            delayWritePos = (delayWritePos + 1) % delayBufSize;

            mixL = mixL * (1.0f - delayMix * 0.5f) + dL * delayMix;
            mixR = mixR * (1.0f - delayMix * 0.5f) + dR * delayMix;
        }

        mixL = masterFilter.processSample(0, mixL);
        mixR = masterFilter.processSample(1, mixR);

        outL[sampleIdx] = mixL;
        if (buffer.getNumChannels() > 1)
            outR[sampleIdx] = mixR;
    }

    activeSliceMask.store(activeMask, std::memory_order_relaxed);

    const float revMix = pReverbMix->load();
    if (revMix > 0.001f)
    {
        juce::dsp::Reverb::Parameters rp;
        rp.roomSize = pReverbSize->load();
        rp.damping = pReverbDamp->load();
        rp.wetLevel = revMix;
        rp.dryLevel = 1.0f - revMix * 0.4f;
        rp.width = 1.0f;
        rp.freezeMode = 0.0f;
        globalReverb.setParameters(rp);

        juce::dsp::AudioBlock<float> block(buffer);
        juce::dsp::ProcessContextReplacing<float> ctx(block);
        globalReverb.process(ctx);
    }

    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        float* ptr = buffer.getWritePointer(ch);
        for (int s = 0; s < numSamples; ++s)
            ptr[s] = std::tanh(ptr[s] * masterGain);
    }
}

void SliceScramblerAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());

    if (auto sample = getSampleData())
        xml->setAttribute("sampleFilePath", sample->filePath);

    auto layout = getSliceLayoutCopy();
    juce::StringArray orderStr;
    for (size_t i = 0; i < SliceConfig::kMaxSlices; ++i)
        orderStr.add(juce::String(layout.scrambleOrder[i]));
    xml->setAttribute("scrambleOrder", orderStr.joinIntoString(","));

    copyXmlToBinary(*xml, destData);
}

void SliceScramblerAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (!xmlState)
        return;

    const auto filePath = xmlState->getStringAttribute("sampleFilePath");
    const auto orderCsv = xmlState->getStringAttribute("scrambleOrder");

    if (xmlState->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));

    if (filePath.isNotEmpty())
        loadSampleFile(juce::File(filePath));

    if (orderCsv.isNotEmpty())
    {
        juce::StringArray tokens;
        tokens.addTokens(orderCsv, ",", "");
        const juce::SpinLock::ScopedLockType sl(layoutLock);
        for (int i = 0; i < juce::jmin(SliceConfig::kMaxSlices, tokens.size()); ++i)
            currentLayout.scrambleOrder[static_cast<size_t>(i)] = tokens[i].getIntValue();
    }
}

juce::AudioProcessorEditor* SliceScramblerAudioProcessor::createEditor()
{
    return new SliceScramblerAudioProcessorEditor(*this);
}
} // namespace studio::slicescr
