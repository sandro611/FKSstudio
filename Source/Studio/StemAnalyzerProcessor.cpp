#include "StemAnalyzerProcessor.h"
#include "StemAnalyzerEditor.h"
#include "CoreEffects.h"
#include <algorithm>

namespace stems
{
StemAnalyzerAudioProcessor::StemAnalyzerAudioProcessor()
    : juce::AudioPluginInstance(
          BusesProperties()
              .withInput("Input", juce::AudioChannelSet::stereo(), true)
              .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    for (int i = 0; i < kNumStems; ++i)
    {
        livePeak[static_cast<size_t>(i)].store(0.0f, std::memory_order_relaxed);
        liveEnergy[static_cast<size_t>(i)].store(0.2f, std::memory_order_relaxed);
        lastFileStats.peakDb[static_cast<size_t>(i)] = -96.0f;
        lastFileStats.energyPct[static_cast<size_t>(i)] = 0.0f;
    }
}

void StemAnalyzerAudioProcessor::fillInPluginDescription(juce::PluginDescription& desc) const
{
    if (const auto* info = studio::findCoreEffect("core_stem_analyzer"))
    {
        desc = studio::makeCoreEffectDescription(*info);
        return;
    }
    desc.name = "StemAnalyzer";
    desc.descriptiveName = "Analyzes lane audio into 5 stems (Drums, Bass, Vocal, Melody, Other) with WAV export.";
    desc.pluginFormatName = studio::coreEffectFormatName;
    desc.category = "Imaging, Metering & Utilities";
    desc.manufacturerName = studio::coreEffectManufacturer;
    desc.version = "1.0.0";
    desc.fileOrIdentifier = "core_stem_analyzer";
    desc.uniqueId = 0x464B0507;
    desc.deprecatedUid = desc.uniqueId;
    desc.isInstrument = false;
    desc.numInputChannels = 2;
    desc.numOutputChannels = 2;
}

bool StemAnalyzerAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void StemAnalyzerAudioProcessor::prepareToPlay(double sampleRate, int)
{
    dsp.prepare(sampleRate);
}

void StemAnalyzerAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    const float f = focus.load(std::memory_order_relaxed);
    const int solo = auditionSolo.load(std::memory_order_relaxed);

    float* pL = buffer.getWritePointer(0);
    float* pR = numCh > 1 ? buffer.getWritePointer(1) : nullptr;

    std::array<float, kNumStems> peaks {};
    std::array<float, kNumStems> sumSq {};
    std::array<float, kNumStems> sL {}, sR {};

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = pL[i];
        const float inR = pR != nullptr ? pR[i] : inL;
        dsp.splitFrame(inL, inR, f, sL, sR);

        for (int s = 0; s < kNumStems; ++s)
        {
            const float mag = juce::jmax(std::abs(sL[static_cast<size_t>(s)]), std::abs(sR[static_cast<size_t>(s)]));
            peaks[static_cast<size_t>(s)] = juce::jmax(peaks[static_cast<size_t>(s)], mag);
            sumSq[static_cast<size_t>(s)] += 0.5f * (sL[static_cast<size_t>(s)] * sL[static_cast<size_t>(s)]
                                                   + sR[static_cast<size_t>(s)] * sR[static_cast<size_t>(s)]);
        }

        if (solo >= 0 && solo < kNumStems)
        {
            pL[i] = sL[static_cast<size_t>(solo)];
            if (pR != nullptr)
                pR[i] = sR[static_cast<size_t>(solo)];
        }
    }

    float totalEnergy = 1.0e-8f;
    for (int s = 0; s < kNumStems; ++s)
        totalEnergy += sumSq[static_cast<size_t>(s)];

    for (int s = 0; s < kNumStems; ++s)
    {
        float prev = livePeak[static_cast<size_t>(s)].load(std::memory_order_relaxed);
        const float cur = peaks[static_cast<size_t>(s)];
        while (cur > prev && !livePeak[static_cast<size_t>(s)].compare_exchange_weak(prev, cur, std::memory_order_relaxed))
        {
        }
        const float pct = (sumSq[static_cast<size_t>(s)] / totalEnergy);
        const float prevE = liveEnergy[static_cast<size_t>(s)].load(std::memory_order_relaxed);
        liveEnergy[static_cast<size_t>(s)].store(prevE * 0.85f + pct * 0.15f, std::memory_order_relaxed);
    }
}

float StemAnalyzerAudioProcessor::consumeStemPeak(int stem)
{
    if (stem < 0 || stem >= kNumStems)
        return 0.0f;
    return livePeak[static_cast<size_t>(stem)].exchange(0.0f, std::memory_order_relaxed);
}

float StemAnalyzerAudioProcessor::getStemEnergyPct(int stem) const
{
    if (stem < 0 || stem >= kNumStems)
        return 0.0f;
    return liveEnergy[static_cast<size_t>(stem)].load(std::memory_order_relaxed) * 100.0f;
}

void StemAnalyzerAudioProcessor::setAuditionSolo(int stem)
{
    auditionSolo.store((stem >= 0 && stem < kNumStems) ? stem : -1, std::memory_order_relaxed);
}

StemAnalysisStats StemAnalyzerAudioProcessor::getLastFileStats() const
{
    const juce::SpinLock::ScopedLockType scoped(statsLock);
    return lastFileStats;
}

bool StemAnalyzerAudioProcessor::analyzeAudioFile(const juce::File& file, StemAnalysisStats& outStats, juce::String& errorOut)
{
    if (!file.existsAsFile())
    {
        errorOut = "Audio file not found.";
        return false;
    }
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
    {
        errorOut = "Unsupported or empty audio file.";
        return false;
    }

    StemSeparatorDSP offlineDsp;
    offlineDsp.prepare(reader->sampleRate);
    const float f = focus.load(std::memory_order_relaxed);

    const int chunkSize = 4096;
    const int numCh = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));
    juce::AudioBuffer<float> block(2, chunkSize);
    std::array<float, kNumStems> peaks {};
    std::array<double, kNumStems> sumSq {};
    std::array<float, kNumStems> sL {}, sR {};

    juce::int64 pos = 0;
    while (pos < reader->lengthInSamples)
    {
        const int n = static_cast<int>(std::min<juce::int64>(chunkSize, reader->lengthInSamples - pos));
        block.clear();
        reader->read(&block, 0, n, pos, true, numCh > 1);
        const float* inL = block.getReadPointer(0);
        const float* inR = numCh > 1 ? block.getReadPointer(1) : inL;

        for (int i = 0; i < n; ++i)
        {
            offlineDsp.splitFrame(inL[i], inR[i], f, sL, sR);
            for (int s = 0; s < kNumStems; ++s)
            {
                const float mag = juce::jmax(std::abs(sL[static_cast<size_t>(s)]), std::abs(sR[static_cast<size_t>(s)]));
                peaks[static_cast<size_t>(s)] = juce::jmax(peaks[static_cast<size_t>(s)], mag);
                sumSq[static_cast<size_t>(s)] += 0.5 * (static_cast<double>(sL[static_cast<size_t>(s)]) * sL[static_cast<size_t>(s)]
                                                      + static_cast<double>(sR[static_cast<size_t>(s)]) * sR[static_cast<size_t>(s)]);
            }
        }
        pos += n;
    }

    double total = 1.0e-12;
    for (int s = 0; s < kNumStems; ++s)
        total += sumSq[static_cast<size_t>(s)];

    StemAnalysisStats stats;
    stats.sourceName = file.getFileName();
    stats.durationSeconds = static_cast<double>(reader->lengthInSamples) / juce::jmax(1.0, reader->sampleRate);
    stats.hasFileAnalysis = true;
    for (int s = 0; s < kNumStems; ++s)
    {
        stats.peakDb[static_cast<size_t>(s)] = juce::Decibels::gainToDecibels(peaks[static_cast<size_t>(s)], -96.0f);
        stats.energyPct[static_cast<size_t>(s)] = static_cast<float>((sumSq[static_cast<size_t>(s)] / total) * 100.0);
    }

    {
        const juce::SpinLock::ScopedLockType scoped(statsLock);
        lastFileStats = stats;
    }
    outStats = stats;
    return true;
}

bool StemAnalyzerAudioProcessor::exportSeparatedStems(const juce::File& sourceFile, const juce::File& outputDir, juce::String& errorOut)
{
    if (!sourceFile.existsAsFile())
    {
        errorOut = "Source audio file not found.";
        return false;
    }
    if (!outputDir.isDirectory() && !outputDir.createDirectory())
    {
        errorOut = "Could not create output directory.";
        return false;
    }
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(sourceFile));
    if (reader == nullptr || reader->lengthInSamples <= 0)
    {
        errorOut = "Unsupported or empty source audio file.";
        return false;
    }

    juce::WavAudioFormat wav;
    std::array<std::unique_ptr<juce::AudioFormatWriter>, kNumStems> writers;
    const juce::String base = sourceFile.getFileNameWithoutExtension();
    const char* suffixes[kNumStems] = { "_drums.wav", "_bass.wav", "_vocal.wav", "_melody.wav", "_other.wav" };

    for (int s = 0; s < kNumStems; ++s)
    {
        juce::File outFile = outputDir.getChildFile(base + suffixes[s]);
        auto stream = std::unique_ptr<juce::FileOutputStream>(outFile.createOutputStream());
        if (stream == nullptr)
        {
            errorOut = "Failed to open output file: " + outFile.getFileName();
            return false;
        }
        auto* raw = wav.createWriterFor(stream.get(), reader->sampleRate, 2, 24, {}, 0);
        if (raw == nullptr)
        {
            errorOut = "Failed to create WAV writer for: " + outFile.getFileName();
            return false;
        }
        stream.release();
        writers[static_cast<size_t>(s)].reset(raw);
    }

    StemSeparatorDSP offlineDsp;
    offlineDsp.prepare(reader->sampleRate);
    const float f = focus.load(std::memory_order_relaxed);
    const int chunkSize = 4096;
    const int numCh = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));

    juce::AudioBuffer<float> inBlock(2, chunkSize);
    std::array<juce::AudioBuffer<float>, kNumStems> stemBlocks;
    for (int s = 0; s < kNumStems; ++s)
        stemBlocks[static_cast<size_t>(s)].setSize(2, chunkSize);

    std::array<float, kNumStems> sL {}, sR {};
    juce::int64 pos = 0;
    while (pos < reader->lengthInSamples)
    {
        const int n = static_cast<int>(std::min<juce::int64>(chunkSize, reader->lengthInSamples - pos));
        inBlock.clear();
        reader->read(&inBlock, 0, n, pos, true, numCh > 1);
        const float* inL = inBlock.getReadPointer(0);
        const float* inR = numCh > 1 ? inBlock.getReadPointer(1) : inL;

        for (int i = 0; i < n; ++i)
        {
            offlineDsp.splitFrame(inL[i], inR[i], f, sL, sR);
            for (int s = 0; s < kNumStems; ++s)
            {
                stemBlocks[static_cast<size_t>(s)].setSample(0, i, sL[static_cast<size_t>(s)]);
                stemBlocks[static_cast<size_t>(s)].setSample(1, i, sR[static_cast<size_t>(s)]);
            }
        }
        for (int s = 0; s < kNumStems; ++s)
            writers[static_cast<size_t>(s)]->writeFromAudioSampleBuffer(stemBlocks[static_cast<size_t>(s)], 0, n);
        pos += n;
    }
    return true;
}

juce::AudioProcessorEditor* StemAnalyzerAudioProcessor::createEditor()
{
    return new StemAnalyzerAudioProcessorEditor(*this);
}

void StemAnalyzerAudioProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    juce::XmlElement root("STEM_ANALYZER");
    root.setAttribute("focus", static_cast<double>(focus.load(std::memory_order_relaxed)));
    root.setAttribute("auditionSolo", auditionSolo.load(std::memory_order_relaxed));
    copyXmlToBinary(root, dest);
}

void StemAnalyzerAudioProcessor::setStateInformation(const void* data, int size)
{
    if (auto xml = getXmlFromBinary(data, size))
    {
        if (!xml->hasTagName("STEM_ANALYZER"))
            return;
        focus.store(juce::jlimit(0.0f, 1.0f, static_cast<float>(xml->getDoubleAttribute("focus", 0.65))), std::memory_order_relaxed);
        auditionSolo.store(juce::jlimit(-1, kNumStems - 1, xml->getIntAttribute("auditionSolo", -1)), std::memory_order_relaxed);
    }
}
} // namespace stems
