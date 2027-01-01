#include "StudioEngine.h"
#include <cmath>
#include "MixerCoreProcessor.h"
#include <algorithm>

namespace studio
{
//  ---- Lane -------------------------------------------------------------------------------------

class LaneMidiReceiver final : public juce::MidiInputCallback
{
public:
    explicit LaneMidiReceiver(Lane& target) : lane(target) {}
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) override
    {
        if (message.isActiveSense() || message.isMidiClock())
            return;
        if (message.isNoteOn() && message.getVelocity() > 0)
            lane.liveKeysHeld[static_cast<size_t>(juce::jlimit(0, 127, message.getNoteNumber()))].store(true, std::memory_order_relaxed);
        else if (message.isNoteOff() || (message.isNoteOn() && message.getVelocity() == 0))
            lane.liveKeysHeld[static_cast<size_t>(juce::jlimit(0, 127, message.getNoteNumber()))].store(false, std::memory_order_relaxed);
        else if (message.isAllNotesOff() || message.isAllSoundOff())
            for (auto& k : lane.liveKeysHeld) k.store(false, std::memory_order_relaxed);
        const juce::SpinLock::ScopedLockType scoped(lane.midiInLock);
        lane.liveMidiIn.addEvent(message, 0);
    }
private:
    Lane& lane;
};

Lane::~Lane()
{
    if (processor != nullptr)
        processor->setTrackPostFxCallback(nullptr, nullptr);
    if (midiIn != nullptr)
        midiIn->stop();
    midiIn.reset();
    midiInCallback.reset();
    midiOut.reset();
}

Lane::Lane(LaneType laneType) : type(laneType)
{
    clips = std::make_shared<const ClipList>();
    fxRack.setPlayHead(&playHead);
    for (auto& k : liveKeysHeld) k.store(false, std::memory_order_relaxed);
    for (int ch = 0; ch < FrankensteinAudioProcessor::channelCount; ++ch)
    {
        const auto idx = static_cast<size_t>(ch);
        subTrackGain[idx].store(1.0f, std::memory_order_relaxed);
        subTrackPan[idx].store(0.0f, std::memory_order_relaxed);
        subTrackMono[idx].store(false, std::memory_order_relaxed);
        subTrackPeakL[idx].store(0.0f, std::memory_order_relaxed);
        subTrackPeakR[idx].store(0.0f, std::memory_order_relaxed);
        subTrackRacks[idx].setPlayHead(&playHead);
    }
    if (type == LaneType::tracker)
    {
        processor = std::make_unique<FrankensteinAudioProcessor>();
        processor->setPlayHead(&playHead);
        // The arranger is the host here: the lane follows its transport.
        if (auto* sync = processor->parameters.getParameter("hostSync"))
            sync->setValueNotifyingHost(1.0f);
        processor->setTrackPostFxCallback(&Lane::processSubTrackPostFx, this);
    }
}

void Lane::processSubTrackPostFx(void* userData, int channel, float* left, float* right, int numSamples)
{
    auto* lane = static_cast<Lane*>(userData);
    if (lane == nullptr || left == nullptr || right == nullptr || numSamples <= 0)
        return;
    if (channel < 0 || channel >= FrankensteinAudioProcessor::channelCount)
        return;

    const auto idx = static_cast<size_t>(channel);

    // Apply per-sub-lane FX insert chain (Core Effects / Core Instruments / VST3).
    if (lane->subTrackRacks[idx].getNumSlots() > 0)
    {
        float* ptrs[2] = { left, right };
        juce::AudioBuffer<float> slice(ptrs, 2, numSamples);
        lane->subTrackRacks[idx].process(slice);
    }

    // Apply ST / MO mode.
    if (lane->subTrackMono[idx].load(std::memory_order_relaxed))
    {
        for (int s = 0; s < numSamples; ++s)
        {
            const float m = (left[s] + right[s]) * 0.5f;
            left[s] = m;
            right[s] = m;
        }
    }

    // Apply sub-lane fader gain and constant-power pan.
    const float g = juce::jlimit(0.0f, 2.0f, lane->subTrackGain[idx].load(std::memory_order_relaxed));
    const float pan = juce::jlimit(-1.0f, 1.0f, lane->subTrackPan[idx].load(std::memory_order_relaxed));
    const float angle = (pan + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
    const float gL = g * std::cos(angle) * juce::MathConstants<float>::sqrt2;
    const float gR = g * std::sin(angle) * juce::MathConstants<float>::sqrt2;

    float pkL = 0.0f;
    float pkR = 0.0f;
    const bool applyGainPan = (std::abs(g - 1.0f) > 1.0e-5f || std::abs(pan) > 1.0e-5f);
    for (int s = 0; s < numSamples; ++s)
    {
        float l = left[s];
        float r = right[s];
        if (applyGainPan)
        {
            l *= gL;
            r *= gR;
            left[s] = l;
            right[s] = r;
        }
        pkL = juce::jmax(pkL, std::abs(l));
        pkR = juce::jmax(pkR, std::abs(r));
    }

    if (pkL > lane->subTrackPeakL[idx].load(std::memory_order_relaxed))
        lane->subTrackPeakL[idx].store(pkL, std::memory_order_relaxed);
    if (pkR > lane->subTrackPeakR[idx].load(std::memory_order_relaxed))
        lane->subTrackPeakR[idx].store(pkR, std::memory_order_relaxed);
}

std::shared_ptr<const ClipList> Lane::getClips() const
{
    const juce::SpinLock::ScopedLockType scoped(lock);
    return clips;
}

void Lane::setClips(ClipList list)
{
    std::sort(list.begin(), list.end(), [](const Clip& a, const Clip& b) { return a.startBeat < b.startBeat; });
    auto fresh = std::make_shared<const ClipList>(std::move(list));
    const juce::SpinLock::ScopedLockType scoped(lock);
    clips = std::move(fresh);
}

std::shared_ptr<const SequenceSlot> Lane::getSequenceSlot(int slotIndex) const
{
    if (slotIndex < 0 || slotIndex >= maxSequenceSlots)
        return {};
    const juce::SpinLock::ScopedLockType scoped(seqLock);
    return seqSlots[static_cast<size_t>(slotIndex)];
}

void Lane::setSequenceSlot(int slotIndex, std::shared_ptr<const SequenceSlot> slot)
{
    if (slotIndex < 0 || slotIndex >= maxSequenceSlots)
        return;
    const juce::SpinLock::ScopedLockType scoped(seqLock);
    seqSlots[static_cast<size_t>(slotIndex)] = std::move(slot);
}

void Lane::clearSequenceSlot(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= maxSequenceSlots)
        return;
    if (activeSeqSlot.load() == slotIndex)
        activeSeqSlot.store(-1);
    if (pendingSeqSlot.load() == slotIndex)
    {
        pendingSeqSlot.store(-2);
        seqSwitchBeat.store(-1.0);
    }
    const juce::SpinLock::ScopedLockType scoped(seqLock);
    seqSlots[static_cast<size_t>(slotIndex)].reset();
}

//  ---- Engine -----------------------------------------------------------------------------------

StudioEngine::StudioEngine()
{
    audioFormatManager.registerBasicFormats();
    pluginFormatManager.addDefaultFormats();
    loadKnownPlugins();
    loadSettings();
    audioRecThread.startThread();
    deviceManager.addChangeListener(this);
    deviceManager.addAudioCallback(this);
    ensureDefaultMasterRack();
}

void StudioEngine::ensureDefaultMasterRack()
{
    for (int i = 0; i < masterRack.getNumSlots(); ++i)
        if (masterRack.getPluginName(i).equalsIgnoreCase("MasterRack"))
            return;
    juce::String err;
    masterRack.addCoreEffect("core_masterrack", sampleRate, maxChunk, err);
}

StudioEngine::~StudioEngine()
{
    deviceManager.removeAudioCallback(this);
    deviceManager.removeChangeListener(this);
    saveSettings();

    if (clockIn != nullptr)
        clockIn->stop();
    clockIn.reset();
    clockOut.reset();

    masterRack.clear();
    {
        const juce::ScopedLock scoped(lanesLock);
        for (auto& lane : lanes)
            if (lane != nullptr)
            {
                lane->recordActive.store(false);
                if (auto* mc = lane->cachedMixerCore.load(std::memory_order_relaxed))
                    mc->setHostLaneListProvider(nullptr);
                lane->cachedMixerCore.store(nullptr, std::memory_order_relaxed);
            }
        lanes.clear();
    }
    audioRecThread.stopThread(5000);
}

juce::File StudioEngine::settingsFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
             .getChildFile("FKStracker")
             .getChildFile("studio-settings.xml");
}

juce::File StudioEngine::pluginsFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
             .getChildFile("FKStracker")
             .getChildFile("vst3-plugins.xml");
}

void StudioEngine::loadKnownPlugins()
{
    const auto file = pluginsFile();
    if (file.existsAsFile())
        if (auto xml = juce::XmlDocument::parse(file))
            knownPlugins.recreateFromXml(*xml);
}

void StudioEngine::saveKnownPlugins() const
{
    if (auto xml = knownPlugins.createXml())
    {
        const auto file = pluginsFile();
        file.getParentDirectory().createDirectory();
        xml->writeTo(file);
    }
}

void StudioEngine::addVst3Directory(const juce::String& path)
{
    if (path.isEmpty() || vst3Directories.contains(path))
        return;
    vst3Directories.add(path);
    saveSettings();
}

void StudioEngine::removeVst3Directory(int index)
{
    if (index < 0 || index >= vst3Directories.size())
        return;
    vst3Directories.remove(index);
    saveSettings();
}

void StudioEngine::setSampleBrowseDirectory(const juce::String& path)
{
    sampleBrowseDirectory = path.trim();
    saveSettings();
}

struct StudioEngine::HeadphoneOutputBridge final : public juce::AudioIODeviceCallback
{
    static constexpr int kCap = 8192;
    juce::AudioDeviceManager manager;
    juce::AbstractFifo fifo { kCap };
    juce::AudioBuffer<float> ring { 2, kCap };
    std::atomic<bool> active { false };
    std::atomic<int> outChannel { 0 };

    HeadphoneOutputBridge() { ring.clear(); }
    ~HeadphoneOutputBridge() override { close(); }

    void close()
    {
        active.store(false, std::memory_order_relaxed);
        manager.removeAudioCallback(this);
        manager.closeAudioDevice();
        fifo.reset();
        ring.clear();
    }

    juce::String open(const juce::String& typeName, const juce::String& deviceName, double preferredSr, int preferredBuf)
    {
        close();
        if (deviceName.isEmpty())
            return "Same as Master";

        if (typeName.isNotEmpty())
            manager.setCurrentAudioDeviceType(typeName, true);

        juce::AudioDeviceManager::AudioDeviceSetup setup;
        manager.getAudioDeviceSetup(setup);
        setup.outputDeviceName = deviceName;
        setup.inputDeviceName.clear();
        setup.useDefaultInputChannels = false;
        setup.useDefaultOutputChannels = true;
        setup.sampleRate = preferredSr > 8000.0 ? preferredSr : setup.sampleRate;
        if (preferredBuf >= 64 && preferredBuf <= 4096)
            setup.bufferSize = preferredBuf;

        const auto err = manager.setAudioDeviceSetup(setup, true);
        if (err.isNotEmpty())
            return "Error: " + err;

        if (manager.getCurrentAudioDevice() == nullptr)
            return "Device unavailable";

        manager.addAudioCallback(this);
        active.store(true, std::memory_order_relaxed);
        return "Active: " + deviceName;
    }

    void push(const float* inL, const float* inR, int numSamples) noexcept
    {
        if (!active.load(std::memory_order_relaxed) || numSamples <= 0)
            return;
        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        fifo.prepareToWrite(numSamples, start1, size1, start2, size2);
        if (size1 > 0)
        {
            ring.copyFrom(0, start1, inL, size1);
            ring.copyFrom(1, start1, inR, size1);
        }
        if (size2 > 0)
        {
            ring.copyFrom(0, start2, inL + size1, size2);
            ring.copyFrom(1, start2, inR + size1, size2);
        }
        fifo.finishedWrite(size1 + size2);
    }

    void audioDeviceAboutToStart(juce::AudioIODevice*) override
    {
        fifo.reset();
        ring.clear();
    }

    void audioDeviceStopped() override {}

    void audioDeviceIOCallbackWithContext(const float* const*, int,
                                          float* const* out, int numOut,
                                          int numSamples,
                                          const juce::AudioIODeviceCallbackContext&) override
    {
        for (int c = 0; c < numOut; ++c)
            if (out[c] != nullptr)
                juce::FloatVectorOperations::clear(out[c], numSamples);

        if (numOut <= 0 || out[0] == nullptr)
            return;

        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        fifo.prepareToRead(numSamples, start1, size1, start2, size2);
        const int total = size1 + size2;
        const int ch0 = juce::jlimit(0, juce::jmax(0, numOut - 1), outChannel.load(std::memory_order_relaxed));
        const int ch1 = (ch0 + 1 < numOut) ? (ch0 + 1) : ch0;
        float* dL = out[ch0];
        float* dR = (ch1 != ch0) ? out[ch1] : nullptr;
        if (dL == nullptr)
        {
            fifo.finishedRead(total);
            return;
        }
        if (size1 > 0)
        {
            juce::FloatVectorOperations::copy(dL, ring.getReadPointer(0, start1), size1);
            if (dR != nullptr)
                juce::FloatVectorOperations::copy(dR, ring.getReadPointer(1, start1), size1);
        }
        if (size2 > 0)
        {
            juce::FloatVectorOperations::copy(dL + size1, ring.getReadPointer(0, start2), size2);
            if (dR != nullptr)
                juce::FloatVectorOperations::copy(dR + size1, ring.getReadPointer(1, start2), size2);
        }
        fifo.finishedRead(total);
    }
};

void StudioEngine::setHeadphoneOutChannel(int firstChannelIndex)
{
    headphoneOutChannel.store(firstChannelIndex >= 0 ? firstChannelIndex : -1, std::memory_order_relaxed);
    saveSettings();
}

void StudioEngine::setHeadphoneOutMode(int mode)
{
    headphoneOutMode.store(juce::jlimit(0, 4, mode), std::memory_order_relaxed);
    saveSettings();
}

void StudioEngine::setHeadphoneDeviceOutChannel(int firstChannelIndex)
{
    const int ch0 = juce::jmax(0, firstChannelIndex);
    headphoneDeviceOutChannel.store(ch0, std::memory_order_relaxed);
    if (headphoneBridge != nullptr)
        headphoneBridge->outChannel.store(ch0, std::memory_order_relaxed);
    saveSettings();
}

juce::StringArray StudioEngine::getHeadphoneDeviceOutputChannels() const
{
    if (headphoneBridge != nullptr)
    {
        if (auto* d = headphoneBridge->manager.getCurrentAudioDevice())
            return d->getOutputChannelNames();
    }
    return {};
}

void StudioEngine::setHeadphoneDevice(const juce::String& typeName, const juce::String& deviceName)
{
    headphoneDeviceType = typeName;
    headphoneDeviceName = deviceName;
    if (deviceName.isEmpty())
    {
        if (headphoneBridge != nullptr)
            headphoneBridge->close();
        headphoneDeviceStatus = "Same as Master";
    }
    else
    {
        if (headphoneBridge == nullptr)
            headphoneBridge = std::make_unique<HeadphoneOutputBridge>();
        headphoneBridge->outChannel.store(headphoneDeviceOutChannel.load(std::memory_order_relaxed), std::memory_order_relaxed);
        double sr = 44100.0;
        int bs = 512;
        if (auto* d = deviceManager.getCurrentAudioDevice())
        {
            sr = d->getCurrentSampleRate();
            bs = d->getCurrentBufferSizeSamples();
        }
        headphoneDeviceStatus = headphoneBridge->open(typeName, deviceName, sr, bs);
    }
    saveSettings();
}

void StudioEngine::setOutputDirectory(const juce::String& path)
{
    outputDirectory = path.trim();
    saveSettings();
}

juce::File StudioEngine::getResolvedOutputDirectory() const
{
    if (outputDirectory.isNotEmpty())
    {
        juce::File custom(outputDirectory);
        if (custom.isDirectory() || custom.createDirectory())
            return custom;
    }
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("FKStrackerStudio")
        .getChildFile("Recordings");
}

void StudioEngine::clearVst3Blacklist()
{
    knownPlugins.clearBlacklistedFiles();
    saveKnownPlugins();
}

int StudioEngine::runVst3ScanWorker(const juce::String& vst3Path, const juce::String& outXmlPath)
{
    if (vst3Path.isEmpty() || outXmlPath.isEmpty())
        return 2;

    juce::AudioPluginFormatManager formats;
    formats.addDefaultFormats();

    juce::OwnedArray<juce::PluginDescription> results;
    for (int i = 0; i < formats.getNumFormats(); ++i)
    {
        auto* format = formats.getFormat(i);
        if (format == nullptr)
            continue;

        if (!format->fileMightContainThisPluginType(vst3Path))
            continue;

        format->findAllTypesForFile(results, vst3Path);
    }

    juce::XmlElement root("VST3_SCAN_RESULT");
    for (auto* desc : results)
    {
        if (desc != nullptr)
            if (auto xml = desc->createXml())
                root.addChildElement(xml.release());
    }

    const juce::File outFile(outXmlPath);
    outFile.getParentDirectory().createDirectory();
    if (!root.writeTo(outFile))
        return 3;
    return 0;
}

namespace
{
// Launches a hidden child copy of this executable to probe one VST3 file in isolation.
// If the plugin crashes, aborts, hits __fastfail, corrupts memory, or hangs on a dialog,
// only the child process dies - FKStracker Studio stays alive.
bool probeVst3OutOfProcess(const juce::String& vst3Path,
                           juce::OwnedArray<juce::PluginDescription>& outResults,
                           bool& outTimedOut,
                           juce::String& outError)
{
    outResults.clear();
    outTimedOut = false;

    const auto selfExe = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    if (!selfExe.existsAsFile())
    {
        outError = "Cannot locate host executable for safe plugin scanning.";
        return false;
    }

    const auto tempXml = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("fks-vst3-scan-" + juce::Uuid().toString() + ".xml");
    if (tempXml.existsAsFile())
        tempXml.deleteFile();

    juce::StringArray args;
    args.add(selfExe.getFullPathName());
    args.add("--scan-vst3");
    args.add(vst3Path);
    args.add(tempXml.getFullPathName());

    juce::ChildProcess child;
    if (!child.start(args, 0))
    {
        outError = "Failed to start plugin scan worker process.";
        return false;
    }

    const int timeoutMs = 15000;
    const bool finished = child.waitForProcessToFinish(timeoutMs);
    if (!finished)
    {
        child.kill();
        tempXml.deleteFile();
        outTimedOut = true;
        outError = "Timed out while scanning plugin.";
        return false;
    }

    const auto exitCode = child.getExitCode();
    if (exitCode != 0)
    {
        tempXml.deleteFile();
        outError = "Plugin crashed scan worker (exit code " + juce::String(static_cast<int>(exitCode)) + ").";
        return false;
    }

    if (tempXml.existsAsFile())
    {
        if (auto root = juce::XmlDocument::parse(tempXml))
        {
            for (auto* childXml : root->getChildIterator())
            {
                auto desc = std::make_unique<juce::PluginDescription>();
                if (desc->loadFromXml(*childXml))
                    outResults.add(desc.release());
            }
        }
        tempXml.deleteFile();
    }
    return true;
}
} // namespace

int StudioEngine::scanDefaultVst3Plugins(std::function<void(const juce::String& status)> onProgress,
                                         const std::atomic<bool>* cancelFlag)
{
    juce::StringArray candidates;
    juce::StringArray knownFiles;
    for (const auto& desc : knownPlugins.getTypes())
        knownFiles.addIfNotAlreadyThere(desc.fileOrIdentifier);

    const auto blacklisted = knownPlugins.getBlacklistedFiles();

    for (int i = 0; i < pluginFormatManager.getNumFormats(); ++i)
    {
        auto* format = pluginFormatManager.getFormat(i);
        if (format == nullptr)
            continue;

        auto searchPaths = format->getDefaultLocationsToSearch();
        for (const auto& custom : vst3Directories)
        {
            const juce::File dir(custom);
            if (dir.isDirectory())
                searchPaths.addIfNotAlreadyThere(dir);
        }

        const auto foundFiles = format->searchPathsForPlugins(searchPaths, true, false);
        for (const auto& path : foundFiles)
        {
            if (path.isEmpty())
                continue;
            // Skip our own plugin inside the host process.
            if (juce::File(path).getFileName().containsIgnoreCase("FKStracker"))
                continue;
            if (blacklisted.contains(path) || knownFiles.contains(path))
                continue;
            candidates.addIfNotAlreadyThere(path);
        }
    }

    int found = 0;
    const int total = candidates.size();
    for (int i = 0; i < total; ++i)
    {
        if (cancelFlag != nullptr && cancelFlag->load())
            break;

        const auto& path = candidates[i];
        const auto name = juce::File(path).getFileName();
        if (onProgress != nullptr)
            onProgress("Scanning " + juce::String(i + 1) + "/" + juce::String(total) + ": " + name);

        juce::OwnedArray<juce::PluginDescription> results;
        bool timedOut = false;
        juce::String err;
        if (!probeVst3OutOfProcess(path, results, timedOut, err))
        {
            // Crash or hang isolated in worker process: blacklist and keep going.
            knownPlugins.addToBlacklist(path);
            saveKnownPlugins();
            continue;
        }

        for (auto* desc : results)
        {
            knownPlugins.addType(*desc);
            ++found;
        }
        if (results.size() > 0)
            saveKnownPlugins();
    }

    saveKnownPlugins();
    return found;
}

bool StudioEngine::addVst3File(const juce::File& file, juce::String& errorOut)
{
    if (!file.exists())
    {
        errorOut = "Selected plugin file does not exist.";
        return false;
    }

    juce::OwnedArray<juce::PluginDescription> results;
    bool timedOut = false;
    if (!probeVst3OutOfProcess(file.getFullPathName(), results, timedOut, errorOut))
    {
        knownPlugins.addToBlacklist(file.getFullPathName());
        saveKnownPlugins();
        return false;
    }

    bool added = false;
    for (auto* desc : results)
    {
        knownPlugins.addType(*desc);
        added = true;
    }

    if (added)
        saveKnownPlugins();
    else
        errorOut = "No supported plugin found in " + file.getFileName();
    return added;
}

bool StudioEngine::addLaneEffect(int laneIndex, const juce::PluginDescription& desc, juce::String& errorOut)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr)
    {
        errorOut = "Lane not found.";
        return false;
    }
    return lane->fxRack.addPlugin(desc, pluginFormatManager, sampleRate, maxChunk, errorOut);
}

bool StudioEngine::addMasterEffect(const juce::PluginDescription& desc, juce::String& errorOut)
{
    const bool ok = masterRack.addPlugin(desc, pluginFormatManager, sampleRate, maxChunk, errorOut);
    if (ok) dirty.store(true);
    return ok;
}

void StudioEngine::wireMixerCoreHosts()
{
    const juce::ScopedLock scoped(lanesLock);
    for (size_t i = 0; i < lanes.size(); ++i)
    {
        auto* lane = lanes[i].get();
        if (lane == nullptr)
            continue;
        mixercore::MixerCoreAudioProcessor* found = nullptr;
        const int nSlots = lane->fxRack.getNumSlots();
        for (int s = 0; s < nSlots; ++s)
        {
            if (auto* mc = dynamic_cast<mixercore::MixerCoreAudioProcessor*>(lane->fxRack.getSlotInstance(s)))
            {
                found = mc;
                mc->setHostLaneIndex(static_cast<int>(i));
                mc->setHostLaneListProvider([this]
                {
                    std::vector<mixercore::PatchSourceInfo> out;
                    const juce::ScopedLock l(lanesLock);
                    out.reserve(lanes.size());
                    for (size_t li = 0; li < lanes.size(); ++li)
                    {
                        if (lanes[li] == nullptr)
                            continue;
                        mixercore::PatchSourceInfo info;
                        info.laneIndex = static_cast<int>(li);
                        info.name = lanes[li]->name;
                        info.peak = lanes[li]->lastLivePeak.load(std::memory_order_relaxed);
                        info.hasLiveSignal = (info.peak > 0.008f);
                        out.push_back(std::move(info));
                    }
                    return out;
                });
            }
        }
        lane->cachedMixerCore.store(found, std::memory_order_release);
    }
}

bool StudioEngine::addLaneCoreEffect(int laneIndex, const juce::String& nameOrId, juce::String& errorOut)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr)
    {
        errorOut = "Lane not found.";
        return false;
    }
    const bool ok = lane->fxRack.addCoreEffect(nameOrId, sampleRate, maxChunk, errorOut);
    if (ok)
        wireMixerCoreHosts();
    return ok;
}

bool StudioEngine::addMasterCoreEffect(const juce::String& nameOrId, juce::String& errorOut)
{
    const bool ok = masterRack.addCoreEffect(nameOrId, sampleRate, maxChunk, errorOut);
    if (ok) dirty.store(true);
    return ok;
}

bool StudioEngine::addLaneCoreInstrument(int laneIndex, const juce::String& nameOrId, juce::String& errorOut)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr)
    {
        errorOut = "Invalid lane index.";
        return false;
    }
    return lane->fxRack.addCoreInstrument(nameOrId, sampleRate, maxChunk, errorOut);
}

bool StudioEngine::replaceLaneEffect(int laneIndex, int slotIndex, const juce::PluginDescription& desc, juce::String& errorOut)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr)
    {
        errorOut = "Lane not found.";
        return false;
    }
    return lane->fxRack.replacePlugin(slotIndex, desc, pluginFormatManager, sampleRate, maxChunk, errorOut);
}

bool StudioEngine::replaceMasterEffect(int slotIndex, const juce::PluginDescription& desc, juce::String& errorOut)
{
    const bool ok = masterRack.replacePlugin(slotIndex, desc, pluginFormatManager, sampleRate, maxChunk, errorOut);
    if (ok) dirty.store(true);
    return ok;
}

bool StudioEngine::replaceLaneCoreEffect(int laneIndex, int slotIndex, const juce::String& nameOrId, juce::String& errorOut)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr)
    {
        errorOut = "Lane not found.";
        return false;
    }
    const bool ok = lane->fxRack.replaceCoreEffect(slotIndex, nameOrId, sampleRate, maxChunk, errorOut);
    if (ok)
        wireMixerCoreHosts();
    return ok;
}

bool StudioEngine::replaceMasterCoreEffect(int slotIndex, const juce::String& nameOrId, juce::String& errorOut)
{
    const bool ok = masterRack.replaceCoreEffect(slotIndex, nameOrId, sampleRate, maxChunk, errorOut);
    if (ok) dirty.store(true);
    return ok;
}

bool StudioEngine::replaceLaneCoreInstrument(int laneIndex, int slotIndex, const juce::String& nameOrId, juce::String& errorOut)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr)
    {
        errorOut = "Invalid lane index.";
        return false;
    }
    return lane->fxRack.replaceCoreInstrument(slotIndex, nameOrId, sampleRate, maxChunk, errorOut);
}

bool StudioEngine::addSubTrackEffect(int laneIndex, int subTrackIndex, const juce::PluginDescription& desc, juce::String& errorOut)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || subTrackIndex < 0 || subTrackIndex >= FrankensteinAudioProcessor::channelCount)
    {
        errorOut = "Sub-lane not found.";
        return false;
    }
    return lane->subTrackRacks[static_cast<size_t>(subTrackIndex)].addPlugin(desc, pluginFormatManager, sampleRate, maxChunk, errorOut);
}

bool StudioEngine::addSubTrackCoreEffect(int laneIndex, int subTrackIndex, const juce::String& nameOrId, juce::String& errorOut)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || subTrackIndex < 0 || subTrackIndex >= FrankensteinAudioProcessor::channelCount)
    {
        errorOut = "Sub-lane not found.";
        return false;
    }
    return lane->subTrackRacks[static_cast<size_t>(subTrackIndex)].addCoreEffect(nameOrId, sampleRate, maxChunk, errorOut);
}

bool StudioEngine::addSubTrackCoreInstrument(int laneIndex, int subTrackIndex, const juce::String& nameOrId, juce::String& errorOut)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || subTrackIndex < 0 || subTrackIndex >= FrankensteinAudioProcessor::channelCount)
    {
        errorOut = "Sub-lane not found.";
        return false;
    }
    return lane->subTrackRacks[static_cast<size_t>(subTrackIndex)].addCoreInstrument(nameOrId, sampleRate, maxChunk, errorOut);
}

bool StudioEngine::replaceSubTrackEffect(int laneIndex, int subTrackIndex, int slotIndex, const juce::PluginDescription& desc, juce::String& errorOut)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || subTrackIndex < 0 || subTrackIndex >= FrankensteinAudioProcessor::channelCount)
    {
        errorOut = "Sub-lane not found.";
        return false;
    }
    return lane->subTrackRacks[static_cast<size_t>(subTrackIndex)].replacePlugin(slotIndex, desc, pluginFormatManager, sampleRate, maxChunk, errorOut);
}

bool StudioEngine::replaceSubTrackCoreEffect(int laneIndex, int subTrackIndex, int slotIndex, const juce::String& nameOrId, juce::String& errorOut)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || subTrackIndex < 0 || subTrackIndex >= FrankensteinAudioProcessor::channelCount)
    {
        errorOut = "Sub-lane not found.";
        return false;
    }
    return lane->subTrackRacks[static_cast<size_t>(subTrackIndex)].replaceCoreEffect(slotIndex, nameOrId, sampleRate, maxChunk, errorOut);
}

bool StudioEngine::replaceSubTrackCoreInstrument(int laneIndex, int subTrackIndex, int slotIndex, const juce::String& nameOrId, juce::String& errorOut)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || subTrackIndex < 0 || subTrackIndex >= FrankensteinAudioProcessor::channelCount)
    {
        errorOut = "Sub-lane not found.";
        return false;
    }
    return lane->subTrackRacks[static_cast<size_t>(subTrackIndex)].replaceCoreInstrument(slotIndex, nameOrId, sampleRate, maxChunk, errorOut);
}

void StudioEngine::loadSettings()
{
    std::unique_ptr<juce::XmlElement> xml;
    const auto file = settingsFile();
    if (file.existsAsFile())
        xml = juce::XmlDocument::parse(file);

    const juce::XmlElement* audio = nullptr;
    if (xml != nullptr)
    {
        audio = xml->getChildByName("DEVICESETUP");
        if (audio == nullptr)
            audio = xml->getChildByName("AUDIO");
    }
    deviceManager.initialise(2, 2, audio, true);
    settingsLoaded = true;

    if (xml != nullptr)
    {
        setRecordingDelayMs(xml->getIntAttribute("recordingDelayMs", 0));
        setClockInput(xml->getStringAttribute("clockIn"));
        setClockOutput(xml->getStringAttribute("clockOut"));
        sampleBrowseDirectory = xml->getStringAttribute("sampleBrowseDir");
        outputDirectory = xml->getStringAttribute("outputDir");
        headphoneOutChannel.store(xml->getIntAttribute("headphoneOutChannel", -1), std::memory_order_relaxed);
        headphoneOutMode.store(juce::jlimit(0, 4, xml->getIntAttribute("headphoneOutMode", 0)), std::memory_order_relaxed);
        dustyDeck.setMonitorMode(xml->getIntAttribute("djMonitorMode", 0));
        headphoneDeviceOutChannel.store(juce::jmax(0, xml->getIntAttribute("headphoneDeviceOutChannel", 0)), std::memory_order_relaxed);
        headphoneDeviceType = xml->getStringAttribute("headphoneDeviceType");
        headphoneDeviceName = xml->getStringAttribute("headphoneDeviceName");
        setDjControllerInput(xml->getStringAttribute("djControllerId"));
        if (auto* mapEl = xml->getChildByName("djMidiMap"))
        {
            const juce::ScopedLock sl(djMidiLock);
            djMidiMappings.clear();
            for (auto* item : mapEl->getChildWithTagNameIterator("map"))
            {
                DjMidiMapping m;
                m.targetId = item->getStringAttribute("target");
                m.channel = juce::jlimit(1, 16, item->getIntAttribute("ch", 1));
                m.type = item->getIntAttribute("type", 1);
                m.number = item->getIntAttribute("num", -1);
                if (m.targetId.isNotEmpty() && m.number >= 0 && m.number <= 127)
                    djMidiMappings.push_back(m);
            }
        }
        vst3Directories.clear();
        for (auto* dirXml : xml->getChildWithTagNameIterator("VST3DIR"))
        {
            const auto path = dirXml->getStringAttribute("path");
            if (path.isNotEmpty() && !vst3Directories.contains(path))
                vst3Directories.add(path);
        }
    }
}

bool StudioEngine::saveAudioSettingsAsDefault()
{
    settingsLoaded = true;
    juce::XmlElement root("STUDIO");
    if (auto audio = deviceManager.createStateXml())
        root.addChildElement(audio.release());
    root.setAttribute("recordingDelayMs", recordingDelayMs.load());
    root.setAttribute("clockIn", clockInId);
    root.setAttribute("clockOut", clockOutId);
    root.setAttribute("sampleBrowseDir", sampleBrowseDirectory);
    root.setAttribute("outputDir", outputDirectory);
    root.setAttribute("headphoneOutChannel", headphoneOutChannel.load(std::memory_order_relaxed));
    root.setAttribute("headphoneOutMode", headphoneOutMode.load(std::memory_order_relaxed));
    root.setAttribute("djMonitorMode", dustyDeck.getMonitorMode());
    root.setAttribute("headphoneDeviceOutChannel", headphoneDeviceOutChannel.load(std::memory_order_relaxed));
    root.setAttribute("headphoneDeviceType", headphoneDeviceType);
    root.setAttribute("headphoneDeviceName", headphoneDeviceName);
    root.setAttribute("djControllerId", djControllerId);
    {
        auto* mapEl = root.createNewChildElement("djMidiMap");
        const juce::ScopedLock sl(djMidiLock);
        for (const auto& m : djMidiMappings)
        {
            auto* item = mapEl->createNewChildElement("map");
            item->setAttribute("target", m.targetId);
            item->setAttribute("ch", m.channel);
            item->setAttribute("type", m.type);
            item->setAttribute("num", m.number);
        }
    }
    for (const auto& dir : vst3Directories)
        root.createNewChildElement("VST3DIR")->setAttribute("path", dir);

    const auto file = settingsFile();
    file.getParentDirectory().createDirectory();
    return root.writeTo(file);
}

void StudioEngine::saveSettings() const
{
    if (!settingsLoaded)
        return;

    juce::XmlElement root("STUDIO");
    if (auto audio = deviceManager.createStateXml())
        root.addChildElement(audio.release());
    root.setAttribute("recordingDelayMs", recordingDelayMs.load());
    root.setAttribute("clockIn", clockInId);
    root.setAttribute("clockOut", clockOutId);
    root.setAttribute("sampleBrowseDir", sampleBrowseDirectory);
    root.setAttribute("outputDir", outputDirectory);
    root.setAttribute("headphoneOutChannel", headphoneOutChannel.load(std::memory_order_relaxed));
    root.setAttribute("headphoneOutMode", headphoneOutMode.load(std::memory_order_relaxed));
    root.setAttribute("djMonitorMode", dustyDeck.getMonitorMode());
    root.setAttribute("headphoneDeviceOutChannel", headphoneDeviceOutChannel.load(std::memory_order_relaxed));
    root.setAttribute("headphoneDeviceType", headphoneDeviceType);
    root.setAttribute("headphoneDeviceName", headphoneDeviceName);
    root.setAttribute("djControllerId", djControllerId);
    {
        auto* mapEl = root.createNewChildElement("djMidiMap");
        const juce::ScopedLock sl(djMidiLock);
        for (const auto& m : djMidiMappings)
        {
            auto* item = mapEl->createNewChildElement("map");
            item->setAttribute("target", m.targetId);
            item->setAttribute("ch", m.channel);
            item->setAttribute("type", m.type);
            item->setAttribute("num", m.number);
        }
    }
    for (const auto& dir : vst3Directories)
        root.createNewChildElement("VST3DIR")->setAttribute("path", dir);

    const auto file = settingsFile();
    file.getParentDirectory().createDirectory();
    root.writeTo(file);
}

void StudioEngine::changeListenerCallback(juce::ChangeBroadcaster*)
{
    saveSettings();
}

//  ---- Lanes ------------------------------------------------------------------------------------

int StudioEngine::getNumLanes() const
{
    const juce::ScopedLock scoped(lanesLock);
    return static_cast<int>(lanes.size());
}

Lane* StudioEngine::getLane(int index) const
{
    const juce::ScopedLock scoped(lanesLock);
    if (index < 0 || index >= static_cast<int>(lanes.size()))
        return nullptr;
    return lanes[static_cast<size_t>(index)].get();
}

void StudioEngine::prepareLane(Lane& lane) const
{
    if (sampleRate <= 0.0)
        return;
    int ch = 2;
    if (lane.processor != nullptr)
    {
        lane.processor->setRateAndBufferSizeDetails(sampleRate, maxChunk);
        lane.processor->prepareToPlay(sampleRate, maxChunk);
        ch = juce::jmax(2, lane.processor->getTotalNumOutputChannels());
    }
    lane.fxRack.prepare(sampleRate, maxChunk);
    lane.fxRack.setEditorsAlwaysOnTop(pluginsAlwaysOnTop);
    if (globalKeyHandler)
        lane.fxRack.setGlobalKeyHandler(globalKeyHandler);
    for (auto& rack : lane.subTrackRacks)
    {
        rack.prepare(sampleRate, maxChunk);
        rack.setEditorsAlwaysOnTop(pluginsAlwaysOnTop);
        if (globalKeyHandler)
            rack.setGlobalKeyHandler(globalKeyHandler);
    }
    lane.buffer.setSize(ch, maxChunk, false, true, false);
    lane.sendInBuffer.setSize(2, maxChunk, false, true, false);
    lane.hasSendIn.store(false, std::memory_order_relaxed);
}

Lane* StudioEngine::addLane(LaneType type)
{
    if (!restoringUndo) pushUndoSnapshot();
    Lane* added = nullptr;
    {
        const juce::ScopedLock scoped(lanesLock);
        if (static_cast<int>(lanes.size()) >= maxLanes)
            return nullptr;
        auto lane = std::make_unique<Lane>(type);
        const char* prefix = type == LaneType::dusty ? "DUSTY " : (type == LaneType::audio ? "AUDIO " : (type == LaneType::midi ? "MIDI " : (type == LaneType::vst ? "VST " : "LANE ")));
        lane->name = juce::String(prefix) + juce::String(lanes.size() + 1);
        prepareLane(*lane);
        if (lane->processor != nullptr)
        {
            Lane* selfLane = lane.get();
            lane->processor->onQueryMidiTargets = [this, selfLane]()
            {
                std::vector<FrankensteinAudioProcessor::MidiTargetInfo> out;
                const juce::ScopedLock sl(lanesLock);
                for (int t = 0; t < static_cast<int>(lanes.size()); ++t)
                {
                    auto* tl = lanes[static_cast<size_t>(t)].get();
                    if (tl == nullptr || tl == selfLane)
                        continue;
                    const int numSlots = tl->fxRack.getNumSlots();
                    if (tl->type != LaneType::midi && tl->type != LaneType::vst && numSlots <= 0)
                        continue;
                    const juce::String targetPrefix = (tl->type == LaneType::vst) ? "VST: "
                                                    : (tl->type == LaneType::midi) ? "MIDI: "
                                                    : "FX: ";
                    juce::String label = targetPrefix + tl->name;
                    if (numSlots > 0)
                    {
                        const auto pName = tl->fxRack.getPluginName(0);
                        if (pName.isNotEmpty())
                            label << " (" << pName << ")";
                    }
                    out.push_back({ t, label });
                }
                return out;
            };
            lane->processor->onQueryMidiTargetLane = [selfLane]()
            {
                return selfLane->midiTargetLane.load();
            };
            lane->processor->onMidiTargetSelected = [this, selfLane](int targetLaneIndex)
            {
                selfLane->midiTargetLane.store(targetLaneIndex);
                dirty.store(true);
                if (onLanesChanged)
                    onLanesChanged();
            };
        }
        added = lane.get();
        lanes.push_back(std::move(lane));
    }
    if (onLanesChanged)
        onLanesChanged();
    return added;
}

int StudioEngine::addDustyLanes()
{
    static const char* const kDeckNames[DustyDeckEngine::kNumDecks] = {
        "DUSTY A", "DUSTY B", "DUSTY C", "DUSTY D"
    };
    int addedCount = 0;
    std::array<bool, DustyDeckEngine::kNumDecks> exists {};
    {
        const juce::ScopedLock scoped(lanesLock);
        for (const auto& l : lanes)
        {
            if (l != nullptr && l->type == LaneType::dusty
                && l->dustyDeckIndex >= 0 && l->dustyDeckIndex < DustyDeckEngine::kNumDecks)
            {
                exists[static_cast<size_t>(l->dustyDeckIndex)] = true;
            }
        }
    }

    pushUndoSnapshot();
    restoringUndo = true;
    for (int d = 0; d < DustyDeckEngine::kNumDecks; ++d)
    {
        if (exists[static_cast<size_t>(d)])
            continue;
        if (auto* lane = addLane(LaneType::dusty))
        {
            lane->dustyDeckIndex = d;
            lane->name = kDeckNames[d];
            ++addedCount;
        }
    }
    restoringUndo = false;
    if (addedCount > 0)
    {
        markDirty();
        if (onLanesChanged)
            onLanesChanged();
    }
    return addedCount;
}

bool StudioEngine::loadAudioClip(int laneIndex, int startBeat, const juce::File& file)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || (lane->type != LaneType::audio && lane->type != LaneType::dusty) || !file.existsAsFile())
        return false;

    std::unique_ptr<juce::AudioFormatReader> reader(audioFormatManager.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    const int numCh = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));
    const int numSamples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, static_cast<juce::int64>(48000 * 60 * 10)));
    auto buf = std::make_shared<juce::AudioBuffer<float>>(numCh, numSamples);
    reader->read(buf.get(), 0, numSamples, 0, true, numCh > 1);

    const double seconds = static_cast<double>(numSamples) / juce::jmax(1.0, reader->sampleRate);
    const double beats = seconds * getTempo() / 60.0;

    Clip clip;
    clip.id = lane->nextClipId++;
    clip.startBeat = juce::jlimit(0, maxTimelineBeats - 1, startBeat);
    clip.lengthBeats = juce::jlimit(1, maxTimelineBeats - clip.startBeat, juce::roundToInt(std::ceil(beats)));
    clip.audioFile = file;
    clip.audioSampleRate = reader->sampleRate;
    clip.audioData = buf;

    auto list = *lane->getClips();
    list.push_back(std::move(clip));
    lane->setClips(std::move(list));
    return true;
}

bool StudioEngine::loadMidiClip(int laneIndex, int startBeat, const juce::File& file, int targetClipId)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || (lane->type != LaneType::midi && lane->type != LaneType::vst) || !file.existsAsFile())
        return false;

    juce::FileInputStream stream(file);
    if (!stream.openedOk())
        return false;

    juce::MidiFile midiFile;
    if (!midiFile.readFrom(stream))
        return false;

    const short timeFormat = midiFile.getTimeFormat();
    const bool usePpq = (timeFormat > 0);
    const double tpq = usePpq ? static_cast<double>(timeFormat) : 480.0;
    const double currentBpm = juce::jmax(20.0, getTempo());
    if (!usePpq)
        midiFile.convertTimestampTicksToSeconds();

    auto toBeats = [&](double ts) -> double
    {
        return usePpq ? (ts / tpq) : (ts * (currentBpm / 60.0));
    };

    struct OpenNote
    {
        double startBeat = 0.0;
        int velocity = 100;
        int pitchBend = 0;
        int modulation = 0;
    };

    // Collect all events across tracks sorted by timestamp
    std::vector<juce::MidiMessage> allEvents;
    for (int t = 0; t < midiFile.getNumTracks(); ++t)
    {
        if (const auto* seq = midiFile.getTrack(t))
        {
            for (int e = 0; e < seq->getNumEvents(); ++e)
            {
                const auto& m = seq->getEventPointer(e)->message;
                if (m.isNoteOnOrOff() || m.isPitchWheel() || (m.isController() && m.getControllerNumber() == 1))
                    allEvents.push_back(m);
            }
        }
    }
    std::stable_sort(allEvents.begin(), allEvents.end(),
        [](const juce::MidiMessage& a, const juce::MidiMessage& b) { return a.getTimeStamp() < b.getTimeStamp(); });

    std::vector<OpenNote> active[16][128];
    int lastBend[16] = {};
    int lastMod[16] = {};

    std::vector<MidiNote> parsedNotes;
    int nextId = 1;
    double maxEndBeat = 0.0;

    for (const auto& msg : allEvents)
    {
        const int ch = juce::jlimit(0, 15, msg.getChannel() - 1);
        const double evtBeat = juce::jmax(0.0, toBeats(msg.getTimeStamp()));

        if (msg.isPitchWheel())
        {
            lastBend[ch] = juce::jlimit(-8192, 8191, msg.getPitchWheelValue() - 8192);
            continue;
        }
        if (msg.isController() && msg.getControllerNumber() == 1)
        {
            lastMod[ch] = juce::jlimit(0, 127, msg.getControllerValue());
            continue;
        }

        const int noteNum = juce::jlimit(0, 127, msg.getNoteNumber());
        if (msg.isNoteOn() && msg.getVelocity() > 0)
        {
            active[ch][noteNum].push_back(OpenNote { evtBeat, juce::jlimit(1, 127, static_cast<int>(msg.getVelocity())), lastBend[ch], lastMod[ch] });
        }
        else if (msg.isNoteOff() || (msg.isNoteOn() && msg.getVelocity() == 0))
        {
            auto& stack = active[ch][noteNum];
            if (!stack.empty())
            {
                const auto open = stack.back();
                stack.pop_back();
                MidiNote mn;
                mn.id = nextId++;
                mn.note = noteNum;
                mn.velocity = open.velocity;
                mn.startBeat = open.startBeat;
                mn.lengthBeats = juce::jmax(0.0625, evtBeat - open.startBeat);
                mn.pitchBend = open.pitchBend;
                mn.modulation = open.modulation;
                maxEndBeat = juce::jmax(maxEndBeat, mn.startBeat + mn.lengthBeats);
                parsedNotes.push_back(mn);
            }
        }
    }

    // Close any dangling note-ons cleanly
    const double fallbackEnd = juce::jmax(maxEndBeat, 1.0);
    for (int ch = 0; ch < 16; ++ch)
    {
        for (int n = 0; n < 128; ++n)
        {
            for (const auto& open : active[ch][n])
            {
                MidiNote mn;
                mn.id = nextId++;
                mn.note = n;
                mn.velocity = open.velocity;
                mn.startBeat = open.startBeat;
                mn.lengthBeats = juce::jmax(0.125, fallbackEnd - open.startBeat);
                mn.pitchBend = open.pitchBend;
                mn.modulation = open.modulation;
                maxEndBeat = juce::jmax(maxEndBeat, mn.startBeat + mn.lengthBeats);
                parsedNotes.push_back(mn);
            }
        }
    }

    if (parsedNotes.empty())
        return false;

    std::sort(parsedNotes.begin(), parsedNotes.end(),
        [](const MidiNote& a, const MidiNote& b)
        {
            if (std::abs(a.startBeat - b.startBeat) > 1.0e-6)
                return a.startBeat < b.startBeat;
            return a.note < b.note;
        });

    const int bpb = juce::jmax(1, static_cast<int>(std::round(getBeatsPerBar())));
    const int neededBeats = juce::jmax(bpb, static_cast<int>(std::ceil(maxEndBeat / static_cast<double>(bpb))) * bpb);

    ClipList list = lane->getClips() != nullptr ? *lane->getClips() : ClipList {};
    if (targetClipId >= 0)
    {
        for (auto& existing : list)
        {
            if (existing.id == targetClipId)
            {
                existing.midiNotes = std::move(parsedNotes);
                existing.nextNoteId = nextId;
                existing.lengthBeats = juce::jmax(existing.lengthBeats, neededBeats);
                lane->setClips(std::move(list));
                return true;
            }
        }
    }

    Clip clip;
    clip.id = lane->nextClipId++;
    clip.startBeat = juce::jmax(0, startBeat);
    clip.lengthBeats = neededBeats;
    clip.midiNotes = std::move(parsedNotes);
    clip.nextNoteId = nextId;
    list.push_back(std::move(clip));
    std::sort(list.begin(), list.end(),
        [](const Clip& a, const Clip& b) { return a.startBeat < b.startBeat; });
    lane->setClips(std::move(list));
    return true;
}

bool StudioEngine::consolidateAudioLane(int laneIndex)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || lane->type != LaneType::audio)
        return false;

    const auto clips = lane->getClips();
    if (clips == nullptr || clips->size() < 2)
        return false;

    int minBeat = maxTimelineBeats;
    int maxBeat = 0;
    for (const auto& c : *clips)
    {
        minBeat = juce::jmin(minBeat, c.startBeat);
        maxBeat = juce::jmax(maxBeat, c.endBeat());
    }
    if (maxBeat <= minBeat)
        return false;

    const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    const double bpm = getTempo();
    const double secPerBeat = 60.0 / juce::jmax(1.0, bpm);
    const int totalSamples = juce::jlimit(1, static_cast<int>(sr * 60.0 * 10.0),
                                          static_cast<int>(std::ceil((maxBeat - minBeat) * secPerBeat * sr)));

    auto merged = std::make_shared<juce::AudioBuffer<float>>(2, totalSamples);
    merged->clear();

    for (const auto& c : *clips)
    {
        if (c.audioData == nullptr || c.audioData->getNumSamples() <= 0)
            continue;
        const int srcLen = c.audioData->getNumSamples();
        const int srcCh = c.audioData->getNumChannels();
        const int dstStart = static_cast<int>((c.startBeat - minBeat) * secPerBeat * sr);
        const int dstLen = static_cast<int>(c.lengthBeats * secPerBeat * sr);
        const double rateRatio = (c.audioSampleRate / sr) / juce::jmax(0.1f, c.stretchRatio);
        const double offsetSamples = c.audioOffsetSeconds * c.audioSampleRate;

        for (int i = 0; i < dstLen; ++i)
        {
            const int dstIdx = dstStart + i;
            if (dstIdx < 0 || dstIdx >= totalSamples)
                continue;
            double srcPos = offsetSamples + i * rateRatio;
            if (c.reverse)
                srcPos = (srcLen - 1) - srcPos;
            const int s0 = static_cast<int>(std::floor(srcPos));
            if (s0 < 0 || s0 >= srcLen)
                continue;
            const float vL = c.audioData->getSample(0, s0) * c.gain;
            const float vR = c.audioData->getSample(srcCh > 1 ? 1 : 0, s0) * c.gain;
            merged->addSample(0, dstIdx, vL);
            merged->addSample(1, dstIdx, vR);
        }
    }

    Clip joined;
    joined.id = lane->nextClipId++;
    joined.startBeat = minBeat;
    joined.lengthBeats = maxBeat - minBeat;
    joined.audioSampleRate = sr;
    joined.audioData = merged;

    ClipList next;
    next.push_back(std::move(joined));
    lane->setClips(std::move(next));
    return true;
}

std::shared_ptr<const SequenceSlot> StudioEngine::getSequenceSlot(int laneIndex, int slotIndex) const
{
    if (auto* lane = getLane(laneIndex))
        return lane->getSequenceSlot(slotIndex);
    return {};
}

void StudioEngine::setSequenceSlot(int laneIndex, int slotIndex, SequenceSlot slot)
{
    if (auto* lane = getLane(laneIndex))
    {
        if (slotIndex < 0 || slotIndex >= maxSequenceSlots)
            return;
        slot.lengthBeats = juce::jmax(1.0, slot.lengthBeats);
        lane->setSequenceSlot(slotIndex, std::make_shared<SequenceSlot>(std::move(slot)));
        dirty.store(true);
    }
}

void StudioEngine::clearSequenceSlot(int laneIndex, int slotIndex)
{
    if (auto* lane = getLane(laneIndex))
    {
        lane->clearSequenceSlot(slotIndex);
        dirty.store(true);
    }
}

bool StudioEngine::loadSequenceAudio(int laneIndex, int slotIndex, const juce::File& file)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || slotIndex < 0 || slotIndex >= maxSequenceSlots || !file.existsAsFile())
        return false;

    std::unique_ptr<juce::AudioFormatReader> reader(audioFormatManager.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    const int numCh = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));
    const int numSamples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples,
                                                                   static_cast<juce::int64>(48000 * 60 * 5)));
    auto buf = std::make_shared<juce::AudioBuffer<float>>(numCh, numSamples);
    reader->read(buf.get(), 0, numSamples, 0, true, numCh > 1);

    SequenceSlot slot;
    if (auto existing = lane->getSequenceSlot(slotIndex))
        slot = *existing;
    slot.name = file.getFileNameWithoutExtension();
    slot.audioFile = file;
    slot.audioSampleRate = reader->sampleRate;
    slot.audioData = buf;
    slot.hasContent = true;
    if (slot.lengthBeats <= 0.0)
        slot.lengthBeats = 16.0;

    lane->setSequenceSlot(slotIndex, std::make_shared<SequenceSlot>(std::move(slot)));
    dirty.store(true);
    return true;
}

juce::String StudioEngine::getSceneName(int slotIndex) const
{
    if (slotIndex >= 0 && slotIndex < maxSequenceSlots)
    {
        const auto& n = sceneNames[static_cast<size_t>(slotIndex)];
        if (n.isNotEmpty())
            return n;
    }
    return "SCENE " + juce::String(slotIndex + 1);
}

void StudioEngine::setSceneName(int slotIndex, const juce::String& name)
{
    if (slotIndex < 0 || slotIndex >= maxSequenceSlots)
        return;
    sceneNames[static_cast<size_t>(slotIndex)] = name.trim();
    dirty.store(true);
}

void StudioEngine::addScene()
{
    const int current = numScenes.load();
    if (current >= maxSequenceSlots)
        return;
    pushUndoSnapshot();
    numScenes.store(current + 1);
    dirty.store(true);
}

void StudioEngine::removeScene(int slotIndex)
{
    const int current = numScenes.load();
    if (current <= 1 || slotIndex < 0 || slotIndex >= current)
        return;
    pushUndoSnapshot();
    {
        const juce::ScopedLock scoped(lanesLock);
        for (auto& lane : lanes)
        {
            if (lane == nullptr)
                continue;
            const int active = lane->activeSeqSlot.load();
            if (active == slotIndex)
                lane->activeSeqSlot.store(-1);
            else if (active > slotIndex)
                lane->activeSeqSlot.store(active - 1);

            const int pend = lane->pendingSeqSlot.load();
            if (pend == slotIndex)
            {
                lane->pendingSeqSlot.store(-2);
                lane->seqSwitchBeat.store(-1.0);
            }
            else if (pend > slotIndex)
            {
                lane->pendingSeqSlot.store(pend - 1);
            }

            for (int s = slotIndex; s + 1 < current; ++s)
                lane->setSequenceSlot(s, lane->getSequenceSlot(s + 1));
            lane->clearSequenceSlot(current - 1);
        }
    }
    numScenes.store(current - 1);
    dirty.store(true);
}

void StudioEngine::setSequenceQuantizeBeats(double beats)
{
    seqQuantizeBeats.store(beats <= 0.0 ? 0.0 : juce::jlimit(0.25, 32.0, beats));
    dirty.store(true);
}

static void queueLaneSequenceSwitch(Lane& lane, int targetSlot, bool isPlaying, double currentBeat, double qBeats, double forcedBoundary = -1.0)
{
    if (!isPlaying || (qBeats <= 0.0 && forcedBoundary < 0.0))
    {
        lane.pendingSeqSlot.store(-2, std::memory_order_release);
        lane.seqSwitchBeat.store(-1.0, std::memory_order_release);
        lane.activeSeqSlot.store(targetSlot, std::memory_order_release);
        lane.seqStartBeat.store(targetSlot >= 0 ? juce::jmax(0.0, currentBeat) : 0.0, std::memory_order_release);
        lane.pendingAllNotesOff.store(true, std::memory_order_relaxed);
        return;
    }
    const double nextBoundary = forcedBoundary >= 0.0
        ? forcedBoundary
        : std::ceil((juce::jmax(0.0, currentBeat) + 1.0e-6) / qBeats) * qBeats;
    // Publish switch beat BEFORE pendingSeqSlot so the audio thread never sees a stale boundary.
    lane.seqSwitchBeat.store(nextBoundary, std::memory_order_release);
    lane.pendingSeqSlot.store(targetSlot, std::memory_order_release);
}

void StudioEngine::triggerSequence(int laneIndex, int slotIndex)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || slotIndex < 0 || slotIndex >= numScenes.load())
        return;
    if (lane->getSequenceSlot(slotIndex) == nullptr)
        return;
    const int activeSlot = lane->activeSeqSlot.load(std::memory_order_acquire);
    const int target = (activeSlot == slotIndex) ? -1 : slotIndex;
    const bool isPlay = playing.load();
    const double curBeat = position.load();

    double qBeats = seqQuantizeBeats.load();
    double forcedBoundary = -1.0;
    // When global quantize is OFF, align switches to the active cell's own end boundary
    // (relative to seqStartBeat) so cells always finish cleanly and switch on beat 0.
    if (qBeats <= 0.0 && isPlay && activeSlot >= 0)
    {
        double cellLen = 4.0;
        if (const auto cur = lane->getSequenceSlot(activeSlot))
            cellLen = cur->lengthBeats > 0.0 ? cur->lengthBeats : 4.0;
        const double origin = lane->seqStartBeat.load(std::memory_order_acquire);
        const double elapsed = juce::jmax(0.0, curBeat - origin);
        forcedBoundary = origin + std::ceil((elapsed + 1.0e-6) / cellLen) * cellLen;
    }
    queueLaneSequenceSwitch(*lane, target, isPlay, curBeat, qBeats, forcedBoundary);
}

void StudioEngine::triggerSequenceImmediate(int laneIndex, int slotIndex)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || slotIndex < 0 || slotIndex >= numScenes.load())
        return;
    if (lane->getSequenceSlot(slotIndex) == nullptr)
        return;
    const int activeSlot = lane->activeSeqSlot.load();
    const int target = (activeSlot == slotIndex) ? -1 : slotIndex;
    if (target != activeSlot)
        lane->pendingAllNotesOff.store(true, std::memory_order_relaxed);
    queueLaneSequenceSwitch(*lane, target, playing.load(), position.load(), 0.0);
}

static void trackLaneActiveNote(Lane& lane, int note, bool isOn) noexcept
{
    if (note < 0 || note > 127)
        return;
    const uint64_t bit = (note < 64) ? (uint64_t(1) << note) : (uint64_t(1) << (note - 64));
    uint64_t& mask = (note < 64) ? lane.activeNoteMaskLow : lane.activeNoteMaskHigh;
    if (isOn)
        mask |= bit;
    else
        mask &= ~bit;
}

static void flushLaneActiveNotes(Lane& lane, int sampleOffset, int channel)
{
    const int ch = juce::jlimit(1, 16, channel);
    // Explicit note-offs for every held note so VST3 instruments that ignore CC 123 release cleanly.
    uint64_t lo = lane.activeNoteMaskLow;
    for (int n = 0; lo != 0 && n < 64; ++n)
    {
        if (lo & (uint64_t(1) << n))
            lane.midi.addEvent(juce::MidiMessage::noteOff(ch, n), sampleOffset);
        lo &= ~(uint64_t(1) << n);
    }
    uint64_t hi = lane.activeNoteMaskHigh;
    for (int n = 0; hi != 0 && n < 64; ++n)
    {
        if (hi & (uint64_t(1) << n))
            lane.midi.addEvent(juce::MidiMessage::noteOff(ch, n + 64), sampleOffset);
        hi &= ~(uint64_t(1) << n);
    }
    lane.activeNoteMaskLow = 0;
    lane.activeNoteMaskHigh = 0;
    lane.midi.addEvent(juce::MidiMessage::pitchWheel(ch, 8192), sampleOffset);
    lane.midi.addEvent(juce::MidiMessage::controllerEvent(ch, 64, 0), sampleOffset);
    lane.midi.addEvent(juce::MidiMessage::allNotesOff(ch), sampleOffset);
}

void StudioEngine::stopLaneSequence(int laneIndex)
{
    if (auto* lane = getLane(laneIndex))
    {
        queueLaneSequenceSwitch(*lane, -1, playing.load(), position.load(), seqQuantizeBeats.load());
        lane->pendingAllNotesOff.store(true, std::memory_order_relaxed);
    }
}

void StudioEngine::triggerScene(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= numScenes.load())
        return;
    const bool isPlay = playing.load();
    const double pos = position.load();
    const double q = seqQuantizeBeats.load();
    const int count = getNumLanes();
    for (int i = 0; i < count; ++i)
    {
        if (auto* lane = getLane(i))
        {
            const auto slot = lane->getSequenceSlot(slotIndex);
            const int target = (slot != nullptr && slot->hasContent) ? slotIndex : -1;
            queueLaneSequenceSwitch(*lane, target, isPlay, pos, q);
        }
    }
}

void StudioEngine::stopScene(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= numScenes.load())
        return;
    const bool isPlay = playing.load();
    const double pos = position.load();
    const double q = seqQuantizeBeats.load();
    const int count = getNumLanes();
    for (int i = 0; i < count; ++i)
    {
        if (auto* lane = getLane(i))
        {
            if (lane->activeSeqSlot.load() == slotIndex || lane->pendingSeqSlot.load() == slotIndex)
            {
                queueLaneSequenceSwitch(*lane, -1, isPlay, pos, q);
                lane->pendingAllNotesOff.store(true, std::memory_order_relaxed);
            }
        }
    }
}

void StudioEngine::stopAllSequences()
{
    const bool isPlay = playing.load();
    const double pos = position.load();
    const double q = seqQuantizeBeats.load();
    const int count = getNumLanes();
    for (int i = 0; i < count; ++i)
        if (auto* lane = getLane(i))
        {
            queueLaneSequenceSwitch(*lane, -1, isPlay, pos, q);
            lane->pendingAllNotesOff.store(true, std::memory_order_relaxed);
        }
}

int StudioEngine::getActiveSequenceSlot(int laneIndex) const
{
    if (auto* lane = getLane(laneIndex))
        return lane->activeSeqSlot.load();
    return -1;
}

int StudioEngine::getPendingSequenceSlot(int laneIndex) const
{
    if (auto* lane = getLane(laneIndex))
        return lane->pendingSeqSlot.load();
    return -2;
}

double StudioEngine::getSequenceSwitchBeat(int laneIndex) const
{
    if (auto* lane = getLane(laneIndex))
        return lane->seqSwitchBeat.load();
    return -1.0;
}

bool StudioEngine::startLaneAudioWriter(Lane& lane, const juce::String& filePrefix, double sr)
{
    auto recordingsDir = getResolvedOutputDirectory();
    recordingsDir.createDirectory();
    const juce::String stamp = juce::Time::getCurrentTime().formatted("%Y%m%d_%H%M%S");
    juce::File wavFile = recordingsDir.getChildFile(filePrefix + "_" + stamp + ".wav");
    int suffix = 1;
    while (wavFile.existsAsFile())
        wavFile = recordingsDir.getChildFile(filePrefix + "_" + stamp + "_" + juce::String(suffix++) + ".wav");

    const int channels = (lane.type == LaneType::dusty || lane.audioInputStereo.load()) ? 2 : 1;
    auto outStream = std::unique_ptr<juce::FileOutputStream>(wavFile.createOutputStream());
    if (outStream == nullptr)
        return false;

    juce::WavAudioFormat wav;
    auto* rawWriter = wav.createWriterFor(outStream.get(), sr, static_cast<unsigned int>(channels), 24, {}, 0);
    if (rawWriter == nullptr)
    {
        outStream.reset();
        wavFile.deleteFile();
        return false;
    }

    outStream.release(); // owned by rawWriter
    auto threaded = std::make_unique<juce::AudioFormatWriter::ThreadedWriter>(rawWriter, audioRecThread, 131072);
    lane.recAudioChannels = channels;
    lane.recAudioSamples = 0;
    lane.recAudioFile = wavFile;
    lane.recThreadedWriter = std::move(threaded);
    return true;
}

void StudioEngine::toggleSequenceRecord(int laneIndex, int slotIndex)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || slotIndex < 0 || slotIndex >= numScenes.load())
        return;

    if (lane->recSeqSlot.load() == slotIndex)
    {
        stopSequenceRecord(laneIndex);
        return;
    }

    // Stop any previous quick-record on this lane first.
    if (lane->recSeqSlot.load() >= 0)
        stopSequenceRecord(laneIndex);

    // Ensure slot exists for MIDI/VST lanes.
    if (lane->getSequenceSlot(slotIndex) == nullptr && (lane->type == LaneType::midi || lane->type == LaneType::vst))
    {
        pushUndoSnapshot();
        SequenceSlot slot;
        slot.name = "SEQ " + juce::String(slotIndex + 1);
        slot.lengthBeats = 16.0;
        slot.hasContent = true;
        setSequenceSlot(laneIndex, slotIndex, std::move(slot));
    }

    const double sr = sampleRate > 8000.0 ? sampleRate : 44100.0;
    {
        const juce::SpinLock::ScopedLockType recScoped(lane->recLock);
        lane->recStartBeat = position.load();
        lane->recAudioSamples = 0;
        lane->recThreadedWriter.reset();
        lane->recAudioFile = juce::File();
        lane->recMidiEvents.clear();
        if (lane->type == LaneType::audio && lane->audioInputChannel.load() >= 0)
        {
            const juce::String prefix = "seq_lane" + juce::String(laneIndex + 1) + "_s" + juce::String(slotIndex + 1);
            if (!startLaneAudioWriter(*lane, prefix, sr))
                return;
        }
        else if (lane->type == LaneType::midi || lane->type == LaneType::vst)
        {
            lane->recMidiEvents.reserve(8192);
        }
    }

    lane->recSeqSlot.store(slotIndex);
    lane->recordActive.store(true);
    lane->pendingSeqSlot.store(-2);
    lane->seqSwitchBeat.store(-1.0);
    lane->activeSeqSlot.store(slotIndex);

    if (!playing.load())
    {
        if (!followingClock.load())
            pendingMidiTransport.store(position.load() < 1.0e-6 ? 1 : 2);
        playing.store(true);
    }
}

void StudioEngine::stopSequenceRecord(int laneIndex)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr)
        return;

    const int slotIdx = lane->recSeqSlot.exchange(-1);
    if (slotIdx < 0)
        return;
    lane->recordActive.store(false);

    const double stopBeat = position.load();

    if (lane->type == LaneType::audio)
    {
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
        juce::File wavFile;
        int64_t nSamp = 0;
        {
            const juce::SpinLock::ScopedLockType recScoped(lane->recLock);
            writer = std::move(lane->recThreadedWriter);
            wavFile = lane->recAudioFile;
            nSamp = lane->recAudioSamples;
            lane->recAudioSamples = 0;
            lane->recAudioFile = juce::File();
        }
        // Flush and close WAV file before reading it back into the sequence slot.
        writer.reset();

        if (nSamp > 0 && wavFile.existsAsFile())
        {
            pushUndoSnapshot();
            loadSequenceAudio(laneIndex, slotIdx, wavFile);
        }
        else if (wavFile.existsAsFile())
        {
            wavFile.deleteFile();
        }
    }
    else if (lane->type == LaneType::midi || lane->type == LaneType::vst)
    {
        std::vector<Lane::RecordedMidiEvent> events;
        {
            const juce::SpinLock::ScopedLockType recScoped(lane->recLock);
            events.swap(lane->recMidiEvents);
        }

        if (!events.empty())
        {
            pushUndoSnapshot();
            SequenceSlot slot;
            if (auto existing = lane->getSequenceSlot(slotIdx))
                slot = *existing;
            else
                slot.name = "SEQ " + juce::String(slotIdx + 1);
            slot.hasContent = true;
            const double loopLen = juce::jmax(1.0, slot.lengthBeats);

            struct ActiveNote { double startRel; int vel; };
            std::array<std::vector<ActiveNote>, 128> active;

            for (const auto& ev : events)
            {
                const int noteNum = juce::jlimit(0, 127, ev.note);
                const double relBeat = std::fmod(juce::jmax(0.0, ev.beat), loopLen);
                if (ev.isNoteOn)
                {
                    active[static_cast<size_t>(noteNum)].push_back({ relBeat, juce::jlimit(1, 127, ev.velocity) });
                }
                else
                {
                    auto& stack = active[static_cast<size_t>(noteNum)];
                    if (!stack.empty())
                    {
                        const auto on = stack.back();
                        stack.pop_back();
                        double dur = relBeat - on.startRel;
                        if (dur < 0.0)
                            dur += loopLen;
                        MidiNote mn;
                        mn.id = slot.nextNoteId++;
                        mn.note = noteNum;
                        mn.velocity = on.vel;
                        mn.startBeat = on.startRel;
                        mn.lengthBeats = juce::jlimit(0.0625, loopLen - on.startRel, juce::jmax(0.0625, dur));
                        slot.midiNotes.push_back(mn);
                    }
                }
            }

            const double endRel = std::fmod(juce::jmax(0.0, stopBeat), loopLen);
            for (int noteNum = 0; noteNum < 128; ++noteNum)
            {
                for (const auto& on : active[static_cast<size_t>(noteNum)])
                {
                    double dur = endRel - on.startRel;
                    if (dur < 0.0)
                        dur += loopLen;
                    MidiNote mn;
                    mn.id = slot.nextNoteId++;
                    mn.note = noteNum;
                    mn.velocity = on.vel;
                    mn.startBeat = on.startRel;
                    mn.lengthBeats = juce::jlimit(0.0625, loopLen - on.startRel, juce::jmax(0.0625, dur));
                    slot.midiNotes.push_back(mn);
                }
            }

            setSequenceSlot(laneIndex, slotIdx, std::move(slot));
        }
    }

    dirty.store(true);
    if (onLanesChanged)
        onLanesChanged();
}

bool StudioEngine::isSequenceRecording(int laneIndex, int slotIndex) const
{
    if (auto* lane = getLane(laneIndex))
        return lane->recSeqSlot.load() == slotIndex;
    return false;
}

bool StudioEngine::isAnySequenceRecording() const
{
    const int count = getNumLanes();
    for (int i = 0; i < count; ++i)
        if (auto* lane = getLane(i); lane != nullptr && lane->recSeqSlot.load() >= 0)
            return true;
    return false;
}

int StudioEngine::duplicateLane(int index)
{
    if (index < 0 || index >= getNumLanes() || getNumLanes() >= 99)
        return -1;
    pushUndoSnapshot();

    LaneType srcType = LaneType::tracker;
    juce::String srcName;
    float srcGain = 1.0f, srcPan = 0.0f;
    bool srcMute = false, srcSolo = false, srcMono = false;
    ClipList srcClips;
    {
        const auto* src = getLane(index);
        if (src == nullptr) return -1;
        srcType = src->type;
        srcName = src->name + " Copy";
        srcGain = src->gain.load();
        srcPan = src->pan.load();
        srcMute = src->mute.load();
        srcSolo = src->solo.load();
        srcMono = src->mono.load();
        if (auto c = src->getClips())
            srcClips = *c;
    }

    Lane* dst = addLane(srcType);
    if (dst == nullptr) return -1;
    const int newIdx = getNumLanes() - 1;
    dst->name = srcName;
    dst->gain.store(srcGain);
    dst->pan.store(srcPan);
    dst->mute.store(srcMute);
    dst->solo.store(srcSolo);
    dst->mono.store(srcMono);
    ClipList copyClips = srcClips;
    int maxId = 1;
    for (const auto& c : copyClips)
        if (c.id >= maxId) maxId = c.id + 1;
    dst->nextClipId = maxId;
    dst->setClips(std::move(copyClips));

    if (const auto* src = getLane(index))
    {
        for (int s = 0; s < maxSequenceSlots; ++s)
            if (auto slot = src->getSequenceSlot(s); slot != nullptr && slot->hasContent)
                dst->setSequenceSlot(s, std::make_shared<SequenceSlot>(*slot));
    }
    if (onLanesChanged) onLanesChanged();
    return newIdx;
}

void StudioEngine::removeLane(int index)
{
    if (!restoringUndo) pushUndoSnapshot();
    {
        const juce::ScopedLock scoped(lanesLock);
        if (index < 0 || index >= static_cast<int>(lanes.size()))
            return;
        lanes.erase(lanes.begin() + index);
    }
    if (onLanesChanged)
        onLanesChanged();
}


//  ---- Arranger Undo / Redo ---------------------------------------------------------------------

StudioEngine::UndoSnapshot StudioEngine::captureSnapshot() const
{
    UndoSnapshot snap;
    snap.tempo = getTempo();
    snap.masterGain = masterGain.load();
    snap.numScenes = numScenes.load();
    snap.sceneNames = sceneNames;
    const juce::ScopedLock scoped(lanesLock);
    snap.lanes.reserve(lanes.size());
    for (const auto& lane : lanes)
    {
        LaneSnapshot ls;
        ls.type = lane->type;
        ls.name = lane->name;
        ls.mute = lane->mute.load();
        ls.solo = lane->solo.load();
        ls.gain = lane->gain.load();
        ls.pan = lane->pan.load();
        ls.nextClipId = lane->nextClipId;
        ls.midiInId = lane->midiInId;
        ls.midiOutId = lane->midiOutId;
        ls.midiInChannel = lane->midiInChannel.load();
        ls.midiOutChannel = lane->midiOutChannel.load();
        ls.midiRouteChannel = lane->midiRouteChannel.load();
        ls.midiTargetLane = lane->midiTargetLane.load();
        ls.inputMonitor = lane->inputMonitor.load();
        ls.clips = *lane->getClips();
        for (int s = 0; s < maxSequenceSlots; ++s)
            ls.seqSlots[static_cast<size_t>(s)] = lane->getSequenceSlot(s);
        snap.lanes.push_back(std::move(ls));
    }
    return snap;
}

void StudioEngine::restoreSnapshot(const UndoSnapshot& snap)
{
    restoringUndo = true;
    setTempo(snap.tempo);
    setMasterGain(snap.masterGain);
    numScenes.store(juce::jlimit(1, maxSequenceSlots, snap.numScenes));
    sceneNames = snap.sceneNames;

    {
        const juce::ScopedLock scoped(lanesLock);
        // Adjust lane count if a lane was added/removed.
        while (lanes.size() > snap.lanes.size())
            lanes.pop_back();
        while (lanes.size() < snap.lanes.size())
        {
            const auto& ls = snap.lanes[lanes.size()];
            auto lane = std::make_unique<Lane>(ls.type);
            prepareLane(*lane);
            lanes.push_back(std::move(lane));
        }

        for (size_t i = 0; i < snap.lanes.size(); ++i)
        {
            const auto& ls = snap.lanes[i];
            auto& lane = *lanes[i];
            lane.type = ls.type;
            lane.name = ls.name;
            lane.mute.store(ls.mute);
            lane.solo.store(ls.solo);
            lane.gain.store(ls.gain);
            lane.pan.store(ls.pan);
            lane.nextClipId = ls.nextClipId;
            lane.midiInChannel.store(ls.midiInChannel);
            lane.midiOutChannel.store(ls.midiOutChannel);
            lane.midiRouteChannel.store(ls.midiRouteChannel);
            lane.midiTargetLane.store(ls.midiTargetLane);
            lane.inputMonitor.store(ls.inputMonitor);
            lane.setClips(ls.clips);
            for (int s = 0; s < maxSequenceSlots; ++s)
                lane.setSequenceSlot(s, ls.seqSlots[static_cast<size_t>(s)]);
            if (lane.activeSeqSlot.load() >= snap.numScenes)
                lane.activeSeqSlot.store(-1);
        }
    }

    restoringUndo = false;
    if (onLanesChanged)
        onLanesChanged();
}

void StudioEngine::pushUndoSnapshot()
{
    if (restoringUndo)
        return;
    dirty.store(true);
    undoStack.push_back(captureSnapshot());
    if (undoStack.size() > maxUndoSteps)
        undoStack.erase(undoStack.begin());
    redoStack.clear();
}

void StudioEngine::clearUndoHistory()
{
    undoStack.clear();
    redoStack.clear();
}

bool StudioEngine::undo()
{
    if (undoStack.empty())
        return false;
    redoStack.push_back(captureSnapshot());
    auto snap = std::move(undoStack.back());
    undoStack.pop_back();
    restoreSnapshot(snap);
    return true;
}

bool StudioEngine::redo()
{
    if (redoStack.empty())
        return false;
    undoStack.push_back(captureSnapshot());
    auto snap = std::move(redoStack.back());
    redoStack.pop_back();
    restoreSnapshot(snap);
    return true;
}

//  ---- Transport --------------------------------------------------------------------------------

void StudioEngine::setLoopEnabled(bool enabled)
{
    loopEnabled.store(enabled);
    dirty.store(true);
}

void StudioEngine::setLoopRange(double startBeat, double endBeat)
{
    const double maxB = static_cast<double>(maxTimelineBeats);
    startBeat = juce::jlimit(0.0, maxB - 1.0, startBeat);
    endBeat = juce::jlimit(startBeat + 1.0, maxB, endBeat);
    loopStartBeat.store(startBeat);
    loopEndBeat.store(endBeat);
    dirty.store(true);
}

void StudioEngine::setRecordArmed(bool armed)
{
    recordArmed.store(armed);
    if (!armed && !playing.load())
        recording.store(false);
}

void StudioEngine::play()
{
    if (playing.load())
        return;
    // Transport must not start before the device and lane buffers are prepared.
    {
        const juce::ScopedLock lock(lanesLock);
        if (sampleRate <= 0.0 || maxChunk <= 0 || lanes.empty())
            return;
        for (const auto& lane : lanes)
            if (lane == nullptr ||
                (lane->type == LaneType::tracker && lane->processor == nullptr) ||
                lane->buffer.getNumChannels() < 2 || lane->buffer.getNumSamples() < maxChunk)
                return;

        if (recordArmed.load())
        {
            recordStartBeat = position.load();
            const double sr = sampleRate > 8000.0 ? sampleRate : 44100.0;
            for (size_t li = 0; li < lanes.size(); ++li)
            {
                auto& lane = lanes[li];
                const juce::SpinLock::ScopedLockType recScoped(lane->recLock);
                lane->recStartBeat = recordStartBeat;
                lane->recAudioSamples = 0;
                lane->recThreadedWriter.reset();
                lane->recAudioFile = juce::File();
                lane->recMidiEvents.clear();
                if (!lane->recArm.load())
                {
                    lane->recordActive.store(false);
                }
                else if (lane->type == LaneType::audio && lane->audioInputChannel.load() >= 0)
                {
                    const juce::String prefix = "rec_lane" + juce::String(static_cast<int>(li) + 1);
                    if (startLaneAudioWriter(*lane, prefix, sr))
                        lane->recordActive.store(true);
                    else
                        lane->recordActive.store(false);
                }
                else if (lane->type == LaneType::dusty)
                {
                    const juce::String prefix = "dusty_lane" + juce::String(static_cast<int>(li) + 1);
                    if (startLaneAudioWriter(*lane, prefix, sr))
                        lane->recordActive.store(true);
                    else
                        lane->recordActive.store(false);
                }
                else if (lane->type == LaneType::midi || lane->type == LaneType::vst)
                {
                    lane->recMidiEvents.reserve(8192);
                    lane->recordActive.store(true);
                }
                else
                {
                    lane->recordActive.store(false);
                }
            }
            recording.store(true);
        }
    }
    {
        const double startPos = juce::jmax(0.0, position.load());
        const juce::ScopedLock lock(lanesLock);
        for (auto& lane : lanes)
            if (lane != nullptr && lane->activeSeqSlot.load() >= 0)
                lane->seqStartBeat.store(startPos);
    }
    if (!followingClock.load())
        pendingMidiTransport.store(position.load() < 1.0e-6 ? 1 : 2);
    playing.store(true);
}

void StudioEngine::stop()
{
    if (!playing.load())
        return;
    if (!followingClock.load())
        pendingMidiTransport.store(3);
    const double stopBeat = position.load();
    playing.store(false);
    {
        const juce::ScopedLock scoped(lanesLock);
        for (auto& lane : lanes)
        {
            if (lane == nullptr)
                continue;
            const int pend = lane->pendingSeqSlot.load();
            if (pend != -2)
            {
                lane->activeSeqSlot.store(pend);
                lane->pendingSeqSlot.store(-2);
                lane->seqSwitchBeat.store(-1.0);
                lane->seqStartBeat.store(pend >= 0 ? juce::jmax(0.0, stopBeat) : 0.0);
            }
            if (lane->type == LaneType::tracker && lane->processor != nullptr)
            {
                lane->processor->setArrangerPattern(-1);
                lane->processor->setArrangerIteration(-1);
            }
            lane->pendingAllNotesOff.store(true, std::memory_order_relaxed);
        }
    }
    if (recording.load())
    {
        recording.store(false);
        recordArmed.store(false);
        finalizeRecording(stopBeat);
    }
    const int nLanes = getNumLanes();
    for (int i = 0; i < nLanes; ++i)
        if (auto* lane = getLane(i); lane != nullptr && lane->recSeqSlot.load() >= 0)
            stopSequenceRecord(i);
}

void StudioEngine::finalizeRecording(double stopBeat)
{
    bool anyRecorded = false;
    bool pushedUndo = false;
    const double recDelaySec = static_cast<double>(recordingDelayMs.load()) * 0.001;
    const double recDelayBeats = recDelaySec * (getTempo() / 60.0);

    const int numLanes = getNumLanes();
    for (int i = 0; i < numLanes; ++i)
    {
        Lane* lane = getLane(i);
        if (lane == nullptr)
            continue;

        lane->recordActive.store(false);

        if (lane->type == LaneType::audio || lane->type == LaneType::dusty)
        {
            std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
            juce::File wavFile;
            int64_t nSamp = 0;
            double startB = 0.0;
            {
                const juce::SpinLock::ScopedLockType recScoped(lane->recLock);
                writer = std::move(lane->recThreadedWriter);
                wavFile = lane->recAudioFile;
                nSamp = lane->recAudioSamples;
                startB = lane->recStartBeat;
                lane->recAudioSamples = 0;
                lane->recAudioFile = juce::File();
            }
            // Flush and close WAV file before loading it as an arranger cell.
            writer.reset();

            if (nSamp > 0 && wavFile.existsAsFile())
            {
                if (!pushedUndo)
                {
                    pushUndoSnapshot();
                    pushedUndo = true;
                }
                const int startBeatInt = juce::jmax(0, static_cast<int>(std::floor(startB + recDelayBeats)));
                if (loadAudioClip(i, startBeatInt, wavFile))
                {
                    const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
                    const int totalRt = cachedRtLatencySamples.load(std::memory_order_relaxed)
                                        + juce::jmax(0, masterRack.getLatencySamples());
                    const double rtSec = static_cast<double>(totalRt) / sr;
                    const double compSec = juce::jmax(0.0, rtSec - recDelaySec);
                    if (compSec > 0.0005)
                    {
                        ClipList list = *lane->getClips();
                        for (int ci = static_cast<int>(list.size()) - 1; ci >= 0; --ci)
                        {
                            auto& recClip = list[static_cast<size_t>(ci)];
                            if (recClip.startBeat == startBeatInt && recClip.audioFile == wavFile)
                            {
                                recClip.audioOffsetSeconds = compSec;
                                lane->setClips(std::move(list));
                                break;
                            }
                        }
                    }
                    anyRecorded = true;
                }
            }
            else if (wavFile.existsAsFile())
            {
                wavFile.deleteFile();
            }
        }
        else if (lane->type == LaneType::midi || lane->type == LaneType::vst)
        {
            std::vector<Lane::RecordedMidiEvent> events;
            double startB = 0.0;
            {
                const juce::SpinLock::ScopedLockType recScoped(lane->recLock);
                events.swap(lane->recMidiEvents);
                startB = lane->recStartBeat;
            }

            if (!events.empty())
            {
                if (!pushedUndo)
                {
                    pushUndoSnapshot();
                    pushedUndo = true;
                }

                const int clipStartBeat = juce::jmax(0, static_cast<int>(std::floor(startB + recDelayBeats)));
                const double endB = juce::jmax(static_cast<double>(clipStartBeat + 1), stopBeat);
                Clip newClip;
                newClip.id = lane->nextClipId++;
                newClip.startBeat = clipStartBeat;
                newClip.lengthBeats = juce::jmax(1, static_cast<int>(std::ceil(endB - static_cast<double>(clipStartBeat))));

                struct ActiveNote { double startRel; int vel; };
                std::array<std::vector<ActiveNote>, 128> active;
                int nextNoteId = 1;

                for (const auto& ev : events)
                {
                    const int noteNum = juce::jlimit(0, 127, ev.note);
                    const double relBeat = juce::jmax(0.0, (ev.beat + recDelayBeats) - static_cast<double>(clipStartBeat));
                    if (ev.isNoteOn)
                    {
                        active[static_cast<size_t>(noteNum)].push_back({ relBeat, juce::jlimit(1, 127, ev.velocity) });
                    }
                    else
                    {
                        auto& stack = active[static_cast<size_t>(noteNum)];
                        if (!stack.empty())
                        {
                            const auto on = stack.back();
                            stack.pop_back();
                            MidiNote mn;
                            mn.id = nextNoteId++;
                            mn.note = noteNum;
                            mn.velocity = on.vel;
                            mn.startBeat = on.startRel;
                            mn.lengthBeats = juce::jmax(0.0625, relBeat - on.startRel);
                            newClip.midiNotes.push_back(mn);
                        }
                    }
                }

                // Close any still-held notes at stopBeat
                const double endRel = juce::jmax(0.0625, endB - static_cast<double>(clipStartBeat));
                for (int noteNum = 0; noteNum < 128; ++noteNum)
                {
                    for (const auto& on : active[static_cast<size_t>(noteNum)])
                    {
                        MidiNote mn;
                        mn.id = nextNoteId++;
                        mn.note = noteNum;
                        mn.velocity = on.vel;
                        mn.startBeat = on.startRel;
                        mn.lengthBeats = juce::jmax(0.0625, endRel - on.startRel);
                        newClip.midiNotes.push_back(mn);
                    }
                }
                newClip.nextNoteId = nextNoteId;

                if (!newClip.midiNotes.empty())
                {
                    ClipList list = *lane->getClips();
                    list.push_back(std::move(newClip));
                    lane->setClips(std::move(list));
                    anyRecorded = true;
                }
            }
        }
    }

    if (anyRecorded)
    {
        dirty.store(true);
        if (onLanesChanged)
            onLanesChanged();
    }
}

void StudioEngine::setPositionBeats(double beats)
{
    beats = juce::jlimit(0.0, static_cast<double>(maxTimelineBeats), beats);
    pendingPosition.store(beats);
    if (!playing.load())
        position.store(beats);
}

double StudioEngine::getEffectiveTimelineBeats() const
{
    double maxBeat = juce::jmax(getArrangementEndBeat(), getPositionBeats());
    maxBeat = juce::jmax(maxBeat, getLoopEndBeat());
    {
        const juce::SpinLock::ScopedLockType scoped(automationLock);
        if (automationLanes != nullptr)
        {
            for (const auto& al : *automationLanes)
            {
                if (!al.points.empty())
                    maxBeat = juce::jmax(maxBeat, al.points.back().beat);
            }
        }
    }
    const double padded = maxBeat + 128.0;
    const double rounded = std::ceil(padded / 64.0) * 64.0;
    return juce::jlimit(static_cast<double>(timelineBeats), static_cast<double>(maxTimelineBeats), rounded);
}

juce::String StudioEngine::formatTimeHMSM(double beats, double bpm)
{
    const double safeBpm = juce::jmax(1.0, bpm);
    const double totalSeconds = juce::jmax(0.0, beats) * 60.0 / safeBpm;
    const auto totalMs = static_cast<juce::int64>(std::llround(totalSeconds * 1000.0));
    const auto hours = totalMs / 3600000;
    const auto minutes = (totalMs / 60000) % 60;
    const auto seconds = (totalMs / 1000) % 60;
    const auto millis = totalMs % 1000;
    return juce::String(hours).paddedLeft('0', 2) + ":"
         + juce::String(minutes).paddedLeft('0', 2) + ":"
         + juce::String(seconds).paddedLeft('0', 2) + "."
         + juce::String(millis).paddedLeft('0', 3);
}

double StudioEngine::getTempo() const
{
    if (followingClock.load() && externalTempo.load() > 0.0)
        return externalTempo.load();
    return tempo.load();
}

void StudioEngine::setTimeSignatureIndex(int idx)
{
    const int clamped = juce::jlimit(0, static_cast<int>(commonTimeSignatures.size()) - 1, idx);
    timeSigIndex.store(clamped, std::memory_order_relaxed);
    const juce::ScopedLock scoped(lanesLock);
    for (const auto& lane : lanes)
        if (lane != nullptr && lane->processor != nullptr)
            lane->processor->setTimeSignatureIndex(clamped);
    dirty.store(true);
}

void StudioEngine::setTempo(double bpm)
{
    dirty.store(true);
    tempo.store(juce::jlimit(20.0, 300.0, bpm));
}

void StudioEngine::setMasterMono(bool shouldBeMono)
{
    dirty.store(true);
    masterMono.store(shouldBeMono);
}

void StudioEngine::setMasterGain(float linearGain)
{
    dirty.store(true);
    masterGain.store(juce::jlimit(0.0f, 2.0f, linearGain));
}

//  ---- MIDI sync --------------------------------------------------------------------------------

void StudioEngine::setClockInput(const juce::String& deviceIdentifier)
{
    if (clockIn != nullptr)
        clockIn->stop();
    clockIn.reset();
    clockInId = {};
    followingClock.store(false);
    externalTempo.store(0.0);
    clockIntervalCount = 0;
    clockIntervalIndex = 0;
    lastClockTime = 0.0;

    if (deviceIdentifier.isEmpty())
        return;

    clockIn = juce::MidiInput::openDevice(deviceIdentifier, this);
    if (clockIn != nullptr)
    {
        clockInId = deviceIdentifier;
        clockIn->start();
        followingClock.store(true);
    }
}

void StudioEngine::sendAuditionNoteOn(int laneIndex, int noteNumber, int velocity)
{
    const juce::ScopedLock scoped(lanesLock);
    if (laneIndex < 0 || laneIndex >= static_cast<int>(lanes.size()) || lanes[static_cast<size_t>(laneIndex)] == nullptr)
        return;
    auto& lane = *lanes[static_cast<size_t>(laneIndex)];
    const int n = juce::jlimit(0, 127, noteNumber);
    const int v = juce::jlimit(1, 127, velocity);
    const int ch = juce::jlimit(1, 16, lane.midiOutChannel.load(std::memory_order_relaxed));
    const auto msg = juce::MidiMessage::noteOn(ch, n, static_cast<juce::uint8>(v));
    if (lane.midiOut != nullptr)
        lane.midiOut->sendMessageNow(msg);
    lane.liveKeysHeld[static_cast<size_t>(n)].store(true, std::memory_order_relaxed);
    const juce::SpinLock::ScopedLockType midiScoped(lane.midiInLock);
    lane.auditionMidiIn.addEvent(msg, 0);
}

void StudioEngine::sendAuditionNoteOff(int laneIndex, int noteNumber)
{
    const juce::ScopedLock scoped(lanesLock);
    if (laneIndex < 0 || laneIndex >= static_cast<int>(lanes.size()) || lanes[static_cast<size_t>(laneIndex)] == nullptr)
        return;
    auto& lane = *lanes[static_cast<size_t>(laneIndex)];
    const int n = juce::jlimit(0, 127, noteNumber);
    const int ch = juce::jlimit(1, 16, lane.midiOutChannel.load(std::memory_order_relaxed));
    const auto msg = juce::MidiMessage::noteOff(ch, n);
    if (lane.midiOut != nullptr)
        lane.midiOut->sendMessageNow(msg);
    lane.liveKeysHeld[static_cast<size_t>(n)].store(false, std::memory_order_relaxed);
    const juce::SpinLock::ScopedLockType midiScoped(lane.midiInLock);
    lane.auditionMidiIn.addEvent(msg, 0);
}

void StudioEngine::setClockOutput(const juce::String& deviceIdentifier)
{
    clockOut.reset();
    clockOutId = {};
    if (deviceIdentifier.isEmpty())
        return;

    clockOut = juce::MidiOutput::openDevice(deviceIdentifier);
    if (clockOut != nullptr)
    {
        clockOutId = deviceIdentifier;
        clockOut->startBackgroundThread();
    }
}

struct StudioEngine::DjControllerBridge final : public juce::MidiInputCallback
{
    StudioEngine& owner;
    std::unique_ptr<juce::MidiInput> input;

    explicit DjControllerBridge(StudioEngine& o) : owner(o) {}
    ~DjControllerBridge() override { close(); }

    void close()
    {
        if (input != nullptr)
            input->stop();
        input.reset();
    }

    bool open(const juce::String& deviceId)
    {
        close();
        if (deviceId.isEmpty())
            return false;
        input = juce::MidiInput::openDevice(deviceId, this);
        if (input == nullptr)
            return false;
        input->start();
        return true;
    }

    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& msg) override
    {
        int type = -1;
        int number = -1;
        float value = 0.0f;
        bool triggered = false;
        if (msg.isController())
        {
            type = 1;
            number = msg.getControllerNumber();
            value = static_cast<float>(msg.getControllerValue()) / 127.0f;
            triggered = (msg.getControllerValue() >= 64);
        }
        else if (msg.isNoteOn())
        {
            type = 0;
            number = msg.getNoteNumber();
            value = static_cast<float>(msg.getVelocity()) / 127.0f;
            triggered = (msg.getVelocity() > 0);
        }
        else
        {
            return;
        }

        const int ch = msg.getChannel();
        const juce::String eventDesc = "Ch " + juce::String(ch) + (type == 1 ? " CC " : " Note ") + juce::String(number);

        juce::String learnedTarget;
        std::vector<juce::String> matchedTargets;
        {
            const juce::ScopedLock sl(owner.djMidiLock);
            owner.djMidiLastEvent = eventDesc;
            if (owner.djMidiLearnTarget.isNotEmpty() && (type == 1 || triggered))
            {
                learnedTarget = owner.djMidiLearnTarget;
                owner.djMidiLearnTarget.clear();
                bool updated = false;
                for (auto& m : owner.djMidiMappings)
                {
                    if (m.targetId == learnedTarget)
                    {
                        m.channel = ch;
                        m.type = type;
                        m.number = number;
                        updated = true;
                        break;
                    }
                }
                if (!updated)
                    owner.djMidiMappings.push_back({ learnedTarget, ch, type, number });
            }
            else
            {
                for (const auto& m : owner.djMidiMappings)
                {
                    if (m.channel == ch && m.type == type && m.number == number)
                        matchedTargets.push_back(m.targetId);
                }
            }
        }

        if (learnedTarget.isNotEmpty())
        {
            juce::MessageManager::callAsync([&o = owner] { o.saveSettings(); });
            return;
        }
        for (const auto& tid : matchedTargets)
            owner.applyDjMidiMapping(tid, value, triggered);
    }
};

void StudioEngine::applyDjMidiMapping(const juce::String& targetId, float normValue, bool triggered)
{
    auto& dj = dustyDeck;
    if (targetId == "crossfader")   { dj.setCrossfader(normValue * 2.0f - 1.0f); return; }
    if (targetId == "hp_level")     { dj.setHeadphoneGain(normValue * 1.5f); return; }
    if (targetId == "master_gain")  { dj.setMasterGain(normValue * 1.5f); return; }

    int deck = -1;
    juce::String param;
    if (targetId.startsWith("deck_a_"))      { deck = 0; param = targetId.substring(7); }
    else if (targetId.startsWith("deck_b_")) { deck = 1; param = targetId.substring(7); }
    else if (targetId.startsWith("deck_c_")) { deck = 2; param = targetId.substring(7); }
    else if (targetId.startsWith("deck_d_")) { deck = 3; param = targetId.substring(7); }
    if (deck < 0)
        return;

    if (param == "play" && triggered)   { dj.togglePlay(deck); }
    else if (param == "cue" && triggered)  { dj.setMainCue(deck); }
    else if (param == "sync" && triggered) { dj.syncDeckToMaster(deck, getTempo()); }
    else if (param == "master" && triggered) { dj.toggleMasterDeck(deck); }
    else if (param == "hp" && triggered)   { dj.setPfl(deck, !dj.isPfl(deck)); }
    else if (param == "fader")   { dj.setFader(deck, normValue); }
    else if (param == "gain")    { dj.setGain(deck, normValue * 1.5f); }
    else if (param == "eq_hi")   { dj.setEqHigh(deck, normValue); }
    else if (param == "eq_mid")  { dj.setEqMid(deck, normValue); }
    else if (param == "eq_low")  { dj.setEqLow(deck, normValue); }
    else if (param == "filter")  { dj.setFilter(deck, normValue * 2.0f - 1.0f); }
    else if (param == "tempo")   { dj.setTempoRatio(deck, 0.50f + normValue * 1.00f); }
    else if (param == "dly")     { dj.setDelayMix(deck, normValue); }
    else if (param == "rev")     { dj.setReverbMix(deck, normValue); }
    else if (param == "grit")    { dj.setGritMix(deck, normValue); }
    else if (param == "beat_repeat")     { dj.setBeatRepeatActive(deck, normValue > 0.5f); }
    else if (param == "beat_repeat_div") { dj.setBeatRepeatDiv(deck, juce::jlimit(0, 5, static_cast<int>(std::round(normValue * 5.0f)))); }
    else if (param == "browse_up" && triggered)   { dj.postBrowseDelta(deck, -1); }
    else if (param == "browse_down" && triggered) { dj.postBrowseDelta(deck, 1); }
    else if (param == "browse_scroll")            { dj.postBrowseScrollNorm(deck, normValue); }
    else if (param == "browse_load" && triggered) { dj.postBrowseLoad(deck); }
}

void StudioEngine::setDjControllerInput(const juce::String& deviceIdentifier)
{
    if (djControllerBridge == nullptr)
        djControllerBridge = std::make_unique<DjControllerBridge>(*this);
    djControllerId = deviceIdentifier;
    if (deviceIdentifier.isEmpty())
    {
        djControllerBridge->close();
        djControllerStatus = "Not connected";
    }
    else if (djControllerBridge->open(deviceIdentifier))
    {
        djControllerStatus = "Connected";
        for (const auto& info : juce::MidiInput::getAvailableDevices())
            if (info.identifier == deviceIdentifier)
                djControllerStatus = "Connected: " + info.name;
    }
    else
    {
        djControllerStatus = "Device unavailable";
    }
    saveSettings();
}

void StudioEngine::pollMidiDevices()
{
    const auto inDevs = juce::MidiInput::getAvailableDevices();
    const auto outDevs = juce::MidiOutput::getAvailableDevices();

    auto findDeviceName = [](const juce::Array<juce::MidiDeviceInfo>& devs,
                             const juce::String& id) -> juce::String
    {
        for (const auto& d : devs)
            if (d.identifier == id)
                return d.name;
        return {};
    };
    auto hasDevice = [](const juce::Array<juce::MidiDeviceInfo>& devs,
                        const juce::String& id) -> bool
    {
        for (const auto& d : devs)
            if (d.identifier == id)
                return true;
        return false;
    };

    // Detect whether the available input/output list changed (power-on, unplug, replug)
    juce::StringArray curInIds, curOutIds;
    for (const auto& d : inDevs)  curInIds.add(d.identifier);
    for (const auto& d : outDevs) curOutIds.add(d.identifier);
    const bool inListChanged  = (curInIds != lastKnownMidiInIds);
    const bool outListChanged = (curOutIds != lastKnownMidiOutIds);
    lastKnownMidiInIds = curInIds;
    lastKnownMidiOutIds = curOutIds;

    // 1. MIDI Clock In
    if (clockInId.isNotEmpty())
    {
        const bool present = hasDevice(inDevs, clockInId);
        if (present && (clockIn == nullptr || inListChanged))
        {
            if (clockIn == nullptr)
            {
                clockIn = juce::MidiInput::openDevice(clockInId, this);
                if (clockIn != nullptr)
                {
                    clockIn->start();
                    followingClock.store(true);
                }
            }
        }
        else if (!present && clockIn != nullptr)
        {
            clockIn->stop();
            clockIn.reset();
            followingClock.store(false);
        }
    }

    // 2. MIDI Clock Out
    if (clockOutId.isNotEmpty())
    {
        const bool present = hasDevice(outDevs, clockOutId);
        if (present && clockOut == nullptr)
        {
            clockOut = juce::MidiOutput::openDevice(clockOutId);
            if (clockOut != nullptr)
                clockOut->startBackgroundThread();
        }
        else if (!present && clockOut != nullptr)
        {
            clockOut.reset();
        }
    }

    // 3. External DJ Controller
    if (djControllerId.isNotEmpty())
    {
        const bool present = hasDevice(inDevs, djControllerId);
        if (djControllerBridge == nullptr)
            djControllerBridge = std::make_unique<DjControllerBridge>(*this);
        if (present && djControllerBridge->input == nullptr)
        {
            if (djControllerBridge->open(djControllerId))
            {
                const auto name = findDeviceName(inDevs, djControllerId);
                djControllerStatus = name.isNotEmpty() ? ("Connected: " + name) : "Connected";
            }
        }
        else if (!present && djControllerBridge->input != nullptr)
        {
            djControllerBridge->close();
            djControllerStatus = "Device disconnected (waiting...)";
        }
    }

    // 4. Per-lane MIDI In / Out (keep saved IDs across disconnects for auto-reconnect)
    const juce::ScopedLock scoped(lanesLock);
    for (auto& lanePtr : lanes)
    {
        if (lanePtr == nullptr)
            continue;
        auto& lane = *lanePtr;

        if (lane.midiInId.isNotEmpty())
        {
            const bool present = hasDevice(inDevs, lane.midiInId);
            if (present && lane.midiIn == nullptr)
            {
                lane.midiInCallback = std::make_unique<LaneMidiReceiver>(lane);
                lane.midiIn = juce::MidiInput::openDevice(lane.midiInId, lane.midiInCallback.get());
                if (lane.midiIn != nullptr)
                {
                    lane.midiIn->start();
                    if (lane.type == LaneType::midi || lane.type == LaneType::vst)
                        lane.inputMonitor.store(true);
                }
                else
                {
                    lane.midiInCallback.reset();
                }
            }
            else if (!present && lane.midiIn != nullptr)
            {
                lane.midiIn->stop();
                lane.midiIn.reset();
                lane.midiInCallback.reset();
            }
        }

        if (lane.midiOutId.isNotEmpty())
        {
            const bool present = hasDevice(outDevs, lane.midiOutId);
            if (present && lane.midiOut == nullptr)
            {
                lane.midiOut = juce::MidiOutput::openDevice(lane.midiOutId);
                if (lane.midiOut != nullptr)
                    lane.midiOut->startBackgroundThread();
            }
            else if (!present && lane.midiOut != nullptr)
            {
                lane.midiOut.reset();
            }
        }
    }
    (void) outListChanged;
}


void StudioEngine::beginDjMidiLearn(const juce::String& targetId)
{
    const juce::ScopedLock sl(djMidiLock);
    djMidiLearnTarget = targetId;
}

void StudioEngine::cancelDjMidiLearn()
{
    const juce::ScopedLock sl(djMidiLock);
    djMidiLearnTarget.clear();
}

bool StudioEngine::isDjMidiLearning() const
{
    const juce::ScopedLock sl(djMidiLock);
    return djMidiLearnTarget.isNotEmpty();
}

juce::String StudioEngine::getDjMidiLearnTarget() const
{
    const juce::ScopedLock sl(djMidiLock);
    return djMidiLearnTarget;
}

void StudioEngine::clearDjMidiMapping(const juce::String& targetId)
{
    {
        const juce::ScopedLock sl(djMidiLock);
        djMidiMappings.erase(std::remove_if(djMidiMappings.begin(), djMidiMappings.end(),
                                            [&](const DjMidiMapping& m) { return m.targetId == targetId; }),
                             djMidiMappings.end());
    }
    saveSettings();
}

void StudioEngine::clearAllDjMidiMappings()
{
    {
        const juce::ScopedLock sl(djMidiLock);
        djMidiMappings.clear();
    }
    saveSettings();
}

std::vector<StudioEngine::DjMidiMapping> StudioEngine::getDjMidiMappings() const
{
    const juce::ScopedLock sl(djMidiLock);
    return djMidiMappings;
}

juce::String StudioEngine::getDjMidiLastEvent() const
{
    const juce::ScopedLock sl(djMidiLock);
    return djMidiLastEvent;
}

void StudioEngine::handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message)
{
    if (!followingClock.load())
        return;

    if (message.isMidiClock())
    {
        const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        if (lastClockTime > 0.0)
        {
            const auto interval = now - lastClockTime;
            if (interval > 0.0005 && interval < 0.25)
            {
                clockIntervals[static_cast<size_t>(clockIntervalIndex)] = interval;
                clockIntervalIndex = (clockIntervalIndex + 1) % static_cast<int>(clockIntervals.size());
                clockIntervalCount = juce::jmin(clockIntervalCount + 1, static_cast<int>(clockIntervals.size()));

                if (clockIntervalCount >= 6)
                {
                    double sum = 0.0;
                    for (int i = 0; i < clockIntervalCount; ++i)
                        sum += clockIntervals[static_cast<size_t>(i)];
                    const auto average = sum / clockIntervalCount;     // seconds per 1/24 beat
                    externalTempo.store(juce::jlimit(20.0, 300.0, 60.0 / (average * 24.0)));
                }
            }
        }
        lastClockTime = now;
    }
    else if (message.isMidiStart())
    {
        pendingPosition.store(0.0);
        playing.store(true);
    }
    else if (message.isMidiContinue())
    {
        playing.store(true);
    }
    else if (message.isMidiStop())
    {
        playing.store(false);
    }
    else if (message.isSongPositionPointer())
    {
        // One MIDI beat is a sixteenth note: four of them make a quarter note.
        pendingPosition.store(static_cast<double>(message.getSongPositionPointerMidiBeat()) / 4.0);
    }
}

//  ---- Audio ------------------------------------------------------------------------------------

void StudioEngine::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    const juce::ScopedLock scoped(lanesLock);
    sampleRate = device->getCurrentSampleRate();
    const int devBuf = juce::jmax(64, device->getCurrentBufferSizeSamples());
    maxChunk = devBuf;
    const int inLat = juce::jmax(0, device->getInputLatencyInSamples());
    const int outLat = juce::jmax(0, device->getOutputLatencyInSamples());
    // Fall back to reported buffer size if a shared/virtual driver reports 0 latency,
    // and keep compensation scaled accurately across every sample rate (44.1k-192kHz).
    const int rawRt = (inLat + outLat > 0) ? (inLat + outLat) : (devBuf * 2);
    cachedRtLatencySamples.store(rawRt, std::memory_order_relaxed);
    masterBuffer.setSize(2, maxChunk, false, true, false);
    masterRack.prepare(sampleRate, maxChunk);
    plasticGen.prepare(sampleRate, maxChunk);
    dustyDeck.prepare(sampleRate, maxChunk);
    for (auto& tap : dustyDeckTaps)
        tap.setSize(2, maxChunk, false, true, false);
    for (auto& lane : lanes)
        prepareLane(*lane);
}

void StudioEngine::audioDeviceStopped()
{
    const juce::ScopedLock scoped(lanesLock);
    masterRack.release();
    for (auto& lane : lanes)
    {
        lane->fxRack.release();
        if (lane->processor != nullptr) lane->processor->releaseResources();
    }
    sampleRate = 0.0;
}

void StudioEngine::audioDeviceIOCallbackWithContext(const float* const* inData, int numIn, float* const* out, int numOut,
                                                    int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    if (numSamples <= 0 || numOut <= 0 || out == nullptr)
        return;
    for (int channel = 0; channel < numOut; ++channel)
        if (out[channel] != nullptr)
            juce::FloatVectorOperations::clear(out[channel], numSamples);
        else
            return;

    const double cbStartMs = juce::Time::getMillisecondCounterHiRes();
    const juce::ScopedTryLock scoped(lanesLock);
    if (!scoped.isLocked() || sampleRate <= 0.0 || maxChunk <= 0)
        return;

    const auto bpm = getTempo();
    const auto beatsPerSample = bpm / 60.0 / sampleRate;
    const double curFreeTime = freeLfoTimeSec.load() + (sampleRate > 0.0 ? static_cast<double>(numSamples) / sampleRate : 0.0);
    freeLfoTimeSec.store(curFreeTime);

    auto beat = position.load();
    const auto jump = pendingPosition.exchange(-1.0);
    if (jump >= 0.0)
    {
        beat = jump;
        for (auto& l : lanes)
            if (l != nullptr)
                l->pendingAllNotesOff.store(true, std::memory_order_relaxed);
    }

    bool isPlaying = playing.load();

    // Transport messages for a device that follows us.
    clockBuffer.clear();
    if (const auto request = pendingMidiTransport.exchange(0); request != 0 && clockOut != nullptr)
    {
        if (request == 1)
            clockBuffer.addEvent(juce::MidiMessage::midiStart(), 0);
        else if (request == 2)
        {
            clockBuffer.addEvent(juce::MidiMessage::songPositionPointer(static_cast<int>(beat * 4.0)), 0);
            clockBuffer.addEvent(juce::MidiMessage::midiContinue(), 0);
        }
        else
            clockBuffer.addEvent(juce::MidiMessage::midiStop(), 0);
    }

    if (clockOut != nullptr && !clockBuffer.isEmpty())
    {
        for (const auto meta : clockBuffer)
            clockOut->sendMessageNow(meta.getMessage());
    }

    liveInputData = inData;
    liveInputChannels = numIn;
    if (numIn > 0 && lastKnownInputChannels.load() != numIn)
        lastKnownInputChannels.store(numIn);

    int done = 0;
    while (done < numSamples)
    {
        const auto count = juce::jmin(maxChunk, numSamples - done);
        if (isPlaying && clockOut != nullptr && !followingClock.load())
        {
            const auto firstTick = static_cast<long long>(std::ceil(beat * 24.0 - 1.0e-9));
            const auto endBeat = beat + beatsPerSample * count;
            for (auto tick = firstTick; static_cast<double>(tick) < endBeat * 24.0 - 1.0e-9; ++tick)
                clockOut->sendMessageNow(juce::MidiMessage::midiClock());
        }
        if (isPlaying)
        {
            for (auto& lane : lanes)
            {
                if (lane == nullptr)
                    continue;
                const int pend = lane->pendingSeqSlot.load(std::memory_order_acquire);
                if (pend != -2)
                {
                    const double sw = lane->seqSwitchBeat.load(std::memory_order_acquire);
                    if (sw < 0.0 || beat >= sw - 1.0e-6)
                    {
                        lane->activeSeqSlot.store(pend, std::memory_order_release);
                        lane->pendingSeqSlot.store(-2, std::memory_order_release);
                        lane->seqSwitchBeat.store(-1.0, std::memory_order_release);
                        lane->seqStartBeat.store(pend >= 0 ? juce::jmax(0.0, beat) : 0.0, std::memory_order_release);
                        lane->pendingAllNotesOff.store(true, std::memory_order_relaxed);
                    }
                }
            }
        }
        renderChunk(out, numOut, done, count, beat, bpm, isPlaying);
        if (isPlaying)
        {
            beat += beatsPerSample * count;
            if (loopEnabled.load())
            {
                const double ls = loopStartBeat.load();
                const double le = loopEndBeat.load();
                if (le > ls + 0.25 && beat >= le)
                {
                    beat = ls + std::fmod(beat - ls, le - ls);
                    for (auto& lane : lanes)
                    {
                        if (lane == nullptr)
                            continue;
                        // Fire any pending cell switch queued at or past the loop end so it never gets stranded.
                        const int pend = lane->pendingSeqSlot.load(std::memory_order_acquire);
                        if (pend != -2 && lane->seqSwitchBeat.load(std::memory_order_acquire) >= le - 1.0e-5)
                        {
                            lane->activeSeqSlot.store(pend, std::memory_order_release);
                            lane->pendingSeqSlot.store(-2, std::memory_order_release);
                            lane->seqSwitchBeat.store(-1.0, std::memory_order_release);
                            lane->seqStartBeat.store(pend >= 0 ? ls : 0.0, std::memory_order_release);
                            lane->pendingAllNotesOff.store(true, std::memory_order_relaxed);
                        }
                        else if (lane->activeSeqSlot.load(std::memory_order_acquire) >= 0)
                        {
                            lane->seqStartBeat.store(ls, std::memory_order_release);
                        }
                    }
                }
            }
        }
        done += count;
    }

    liveInputData = nullptr;
    liveInputChannels = 0;

    // Mix DustyDeck 4-deck DJ controller directly into stereo output before master FX.
    // Route headphone-only cue decks exclusively to the selected separate headphone output pair.
    const int hpCh = headphoneOutChannel.load(std::memory_order_relaxed);
    const int hpMode = headphoneOutMode.load(std::memory_order_relaxed);
    auto applyHpPan = [hpMode](float* l, float* r, int n) noexcept
    {
        if (hpMode == 1)
        {
            for (int i = 0; i < n; ++i)
            {
                const float m = 0.5f * (l[i] + r[i]);
                l[i] = m;
                r[i] = 0.0f;
            }
        }
        else if (hpMode == 2)
        {
            for (int i = 0; i < n; ++i)
            {
                const float m = 0.5f * (l[i] + r[i]);
                l[i] = 0.0f;
                r[i] = m;
            }
        }
    };
    // Detect which Dusty Deck channels (A..D) have a dedicated Dusty Lane routed through the Mixer.
    std::array<bool, DustyDeckEngine::kNumDecks> dustyRouted {};
    std::array<juce::AudioBuffer<float>*, DustyDeckEngine::kNumDecks> dustyTapPtrs {};
    bool anyDustyLane = false;
    bool anySoloForDusty = false;
    {
        const juce::ScopedTryLock dl(lanesLock);
        if (dl.isLocked())
        {
            for (const auto& l : lanes)
            {
                if (l == nullptr) continue;
                anySoloForDusty = anySoloForDusty || l->solo.load();
                if (l->type == LaneType::dusty
                    && l->dustyDeckIndex >= 0 && l->dustyDeckIndex < DustyDeckEngine::kNumDecks)
                {
                    const auto di = static_cast<size_t>(l->dustyDeckIndex);
                    if (dustyDeckTaps[di].getNumChannels() >= 2 && dustyDeckTaps[di].getNumSamples() >= numSamples)
                    {
                        dustyDeckTaps[di].clear(0, numSamples);
                        dustyRouted[di] = true;
                        dustyTapPtrs[di] = &dustyDeckTaps[di];
                        anyDustyLane = true;
                    }
                }
            }
        }
    }

    const bool isSplitCue = (hpMode == 3 || hpMode == 4) && (dustyDeck.getMonitorMode() == 0);
    bool splitCueReady = false;
    if (numOut >= 2)
    {
        float* djPtrs[2] = { out[0], out[1] };
        juce::AudioBuffer<float> djSlice(djPtrs, 2, numSamples);
        const bool canUseScratch = (numSamples <= headphoneScratch.getNumSamples());
        const bool useBridge = (headphoneBridge != nullptr && headphoneBridge->active.load(std::memory_order_relaxed)
                                && canUseScratch && !isSplitCue);
        if (isSplitCue && canUseScratch)
        {
            headphoneScratch.clear(0, numSamples);
            float* bPtrs[2] = { headphoneScratch.getWritePointer(0), headphoneScratch.getWritePointer(1) };
            juce::AudioBuffer<float> hpSlice(bPtrs, 2, numSamples);
            dustyDeck.process(djSlice, &hpSlice, dustyTapPtrs, dustyRouted);
            splitCueReady = true;
        }
        else if (useBridge)
        {
            headphoneScratch.clear(0, numSamples);
            float* bPtrs[2] = { headphoneScratch.getWritePointer(0), headphoneScratch.getWritePointer(1) };
            juce::AudioBuffer<float> hpSlice(bPtrs, 2, numSamples);
            dustyDeck.process(djSlice, &hpSlice, dustyTapPtrs, dustyRouted);
            applyHpPan(bPtrs[0], bPtrs[1], numSamples);
            headphoneBridge->push(bPtrs[0], bPtrs[1], numSamples);
        }
        else if (hpCh >= 2 && hpCh + 1 < numOut && out[hpCh] != nullptr && out[hpCh + 1] != nullptr)
        {
            float* hpPtrs[2] = { out[hpCh], out[hpCh + 1] };
            juce::AudioBuffer<float> hpSlice(hpPtrs, 2, numSamples);
            dustyDeck.process(djSlice, &hpSlice, dustyTapPtrs, dustyRouted);
            applyHpPan(hpPtrs[0], hpPtrs[1], numSamples);
        }
        else
        {
            dustyDeck.process(djSlice, nullptr, dustyTapPtrs, dustyRouted);
        }
    }
    else if (numOut == 1)
    {
        float* djPtrs[1] = { out[0] };
        juce::AudioBuffer<float> djSlice(djPtrs, 1, numSamples);
        dustyDeck.process(djSlice, nullptr, dustyTapPtrs, dustyRouted);
    }

    // Process each Dusty Lane through its Mixer channel strip (FX rack, mono, gain, pan, mute/solo, metering).
    if (anyDustyLane)
    {
        const juce::ScopedTryLock dl(lanesLock);
        if (dl.isLocked())
        {
            for (size_t li = 0; li < lanes.size(); ++li)
            {
                auto* lane = lanes[li].get();
                if (lane == nullptr || lane->type != LaneType::dusty)
                    continue;
                if (lane->dustyDeckIndex < 0 || lane->dustyDeckIndex >= DustyDeckEngine::kNumDecks)
                    continue;
                const auto di = static_cast<size_t>(lane->dustyDeckIndex);
                if (!dustyRouted[di])
                    continue;

                auto& tap = dustyDeckTaps[di];
                float* tapPtrs[2] = { tap.getWritePointer(0), tap.getWritePointer(1) };
                juce::AudioBuffer<float> part(tapPtrs, 2, numSamples);
                lane->fxRack.process(part);
                for (int ch = 0; ch < 2; ++ch)
                {
                    float* ptr = part.getWritePointer(ch);
                    for (int s = 0; s < numSamples; ++s)
                        if (!std::isfinite(ptr[s]))
                            ptr[s] = 0.0f;
                }
                lane->lastLivePeak.store(juce::jmax(part.getMagnitude(0, 0, numSamples),
                                                    part.getMagnitude(1, 0, numSamples)),
                                         std::memory_order_relaxed);

                if (playing.load(std::memory_order_relaxed) && lane->recordActive.load(std::memory_order_relaxed))
                {
                    const juce::SpinLock::ScopedTryLockType recScoped(lane->recLock);
                    if (recScoped.isLocked() && lane->recThreadedWriter != nullptr && numSamples > 0)
                    {
                        const float* chans[2] = { part.getReadPointer(0), part.getReadPointer(1) };
                        lane->recThreadedWriter->write(chans, numSamples);
                        lane->recAudioSamples += numSamples;
                    }
                }

                const bool audible = !lane->mute.load() && (!anySoloForDusty || lane->solo.load());
                if (audible)
                {
                    if (lane->mono.load())
                    {
                        float* pL = part.getWritePointer(0);
                        float* pR = part.getWritePointer(1);
                        for (int s = 0; s < numSamples; ++s)
                        {
                            const float m = (pL[s] + pR[s]) * 0.5f;
                            pL[s] = m;
                            pR[s] = m;
                        }
                    }
                    const float g = juce::jlimit(0.0f, 2.0f, lane->gain.load());
                    const float p = juce::jlimit(-1.0f, 1.0f, lane->pan.load());
                    const float angle = (p + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
                    const float gainL = g * std::cos(angle) * juce::MathConstants<float>::sqrt2;
                    const float gainR = g * std::sin(angle) * juce::MathConstants<float>::sqrt2;
                    const float magL = part.getMagnitude(0, 0, numSamples) * gainL;
                    const float magR = part.getMagnitude(1, 0, numSamples) * gainR;
                    float prevL = lane->peakL.load();
                    while (magL > prevL && !lane->peakL.compare_exchange_weak(prevL, magL)) {}
                    float prevR = lane->peakR.load();
                    while (magR > prevR && !lane->peakR.compare_exchange_weak(prevR, magR)) {}

                    if (numOut >= 2)
                    {
                        juce::FloatVectorOperations::addWithMultiply(out[0], part.getReadPointer(0), gainL, numSamples);
                        juce::FloatVectorOperations::addWithMultiply(out[1], part.getReadPointer(1), gainR, numSamples);
                    }
                    else if (numOut == 1)
                    {
                        juce::FloatVectorOperations::addWithMultiply(out[0], part.getReadPointer(0), gainL * 0.5f, numSamples);
                        juce::FloatVectorOperations::addWithMultiply(out[0], part.getReadPointer(1), gainR * 0.5f, numSamples);
                    }
                }
            }
        }
    }

    // Run master VST3 insert chain in-place across stereo output.
    if (numOut >= 2)
    {
        float* masterPtrs[2] = { out[0], out[1] };
        juce::AudioBuffer<float> masterSlice(masterPtrs, 2, numSamples);
        masterRack.process(masterSlice);
    }
    else if (numOut == 1)
    {
        float* masterPtrs[1] = { out[0] };
        juce::AudioBuffer<float> masterSlice(masterPtrs, 1, numSamples);
        masterRack.process(masterSlice);
    }

    if (numOut >= 2)
    {
        float* pgPtrs[2] = { out[0], out[1] };
        juce::AudioBuffer<float> pgSlice(pgPtrs, 2, numSamples);
        plasticGen.processMaster(pgSlice);
    }
    else if (numOut == 1)
    {
        float* pgPtrs[1] = { out[0] };
        juce::AudioBuffer<float> pgSlice(pgPtrs, 1, numSamples);
        plasticGen.processMaster(pgSlice);
    }

    if (masterMono.load() && numOut >= 2)
    {
        for (int s = 0; s < numSamples; ++s)
        {
            const float m = (out[0][s] + out[1][s]) * 0.5f;
            out[0][s] = m;
            out[1][s] = m;
        }
    }

    // Apply master gain and update master peak meters.
    const float mGain = juce::jlimit(0.0f, 2.0f, masterGain.load());
    if (std::abs(mGain - 1.0f) > 1.0e-5f)
    {
        for (int ch = 0; ch < numOut; ++ch)
            juce::FloatVectorOperations::multiply(out[ch], mGain, numSamples);
    }

    auto updatePeak = [](std::atomic<float>& target, float value)
    {
        float prev = target.load();
        while (value > prev && !target.compare_exchange_weak(prev, value)) {}
    };

    const auto rangeL = juce::FloatVectorOperations::findMinAndMax(out[0], numSamples);
    const float mPeakL = juce::jmax(std::abs(rangeL.getStart()), std::abs(rangeL.getEnd()));
    updatePeak(masterPeakL, mPeakL);

    if (numOut >= 2)
    {
        const auto rangeR = juce::FloatVectorOperations::findMinAndMax(out[1], numSamples);
        const float mPeakR = juce::jmax(std::abs(rangeR.getStart()), std::abs(rangeR.getEnd()));
        updatePeak(masterPeakR, mPeakR);
    }
    else
    {
        updatePeak(masterPeakR, mPeakL);
    }

    // Single-headphone Cue Blend: keep full stereo Master in BOTH ears and add mono Cue (HP) to Left or Right ear.
    // Applied after recording, master FX, and master meters so WAV recording and meters remain pure stereo Master.
    if (splitCueReady && numOut >= 2)
    {
        const float* cueL = headphoneScratch.getReadPointer(0);
        const float* cueR = headphoneScratch.getReadPointer(1);
        const bool cueOnLeft = (hpMode == 3);
        for (int s = 0; s < numSamples; ++s)
        {
            const float cueMono = 0.5f * (cueL[s] + cueR[s]);
            if (cueOnLeft)
                out[0][s] = juce::jlimit(-1.0f, 1.0f, out[0][s] + cueMono);
            else
                out[1][s] = juce::jlimit(-1.0f, 1.0f, out[1][s] + cueMono);
        }
    }

    position.store(beat);

    const float cbElapsedMs = static_cast<float>(juce::Time::getMillisecondCounterHiRes() - cbStartMs);
    lastCallbackMs.store(cbElapsedMs, std::memory_order_relaxed);
    float prevPeak = peakCallbackMs.load(std::memory_order_relaxed);
    while (cbElapsedMs > prevPeak && !peakCallbackMs.compare_exchange_weak(prevPeak, cbElapsedMs, std::memory_order_relaxed)) {}
}

void StudioEngine::renderChunk(float* const* out, int numOut, int offset, int count, double startBeat, double bpm,
                               bool isPlaying)
{
    const auto beatsPerSample = bpm / 60.0 / sampleRate;

    for (auto& l : lanes)
        if (l != nullptr)
            l->hasAutomatedIteration.store(false, std::memory_order_relaxed);

    // Apply automation playback (skip armed lanes when record-only mode is active).
    if (isPlaying)
    {
        std::shared_ptr<const AutomationLaneList> autoSnap;
        {
            const juce::SpinLock::ScopedTryLockType scoped(automationLock);
            if (scoped.isLocked())
                autoSnap = automationLanes;
        }
        if (autoSnap != nullptr)
        {
            const double curFreeTime = freeLfoTimeSec.load();
            const bool recOnly = autoRecordOnly.load();
            for (const auto& al : *autoSnap)
            {
                if (!al.enabled || (al.points.empty() && !al.lfoEnabled))
                    continue;
                if (recOnly && al.armed && !al.lfoEnabled)
                    continue;
                float val = 0.0f;
                if (recOnly && al.armed && al.lfoEnabled)
                {
                    const double lfoPos = al.lfoHostSync ? startBeat : curFreeTime;
                    const float lfoRate = al.lfoHostSync ? al.lfoRateBeats : al.lfoRateHz;
                    const float mod = evaluateLfo(al.lfoShape, lfoPos, lfoRate, al.lfoPhase) * (al.lfoDepth * 0.5f);
                    val = juce::jlimit(0.0f, 1.0f, al.lfoCenter + mod);
                }
                else
                {
                    val = evaluateAutomationWithLfo(al, startBeat, curFreeTime, 0.5f);
                }
                switch (al.target.kind)
                {
                    case AutomationParamKind::masterGain:
                        masterGain.store(juce::jlimit(0.0f, 2.0f, val * 2.0f));
                        break;
                    case AutomationParamKind::masterBpm:
                        tempo.store(juce::jlimit(20.0, 300.0, 20.0 + static_cast<double>(val) * 280.0));
                        break;
                    case AutomationParamKind::laneGain:
                        if (al.target.laneIndex >= 0 && al.target.laneIndex < static_cast<int>(lanes.size()))
                            if (auto* l = lanes[static_cast<size_t>(al.target.laneIndex)].get())
                                l->gain.store(juce::jlimit(0.0f, 2.0f, val * 2.0f));
                        break;
                    case AutomationParamKind::lanePan:
                        if (al.target.laneIndex >= 0 && al.target.laneIndex < static_cast<int>(lanes.size()))
                            if (auto* l = lanes[static_cast<size_t>(al.target.laneIndex)].get())
                                l->pan.store(juce::jlimit(-1.0f, 1.0f, val * 2.0f - 1.0f));
                        break;
                    case AutomationParamKind::laneMute:
                        if (al.target.laneIndex >= 0 && al.target.laneIndex < static_cast<int>(lanes.size()))
                            if (auto* l = lanes[static_cast<size_t>(al.target.laneIndex)].get())
                                l->mute.store(val >= 0.5f);
                        break;
                    case AutomationParamKind::pluginParam:
                        if (al.target.laneIndex == -1)
                            masterRack.setPluginParamValueFromAudio(al.target.pluginSlot, al.target.pluginParamIndex, val);
                        else if (al.target.laneIndex >= 0 && al.target.laneIndex < static_cast<int>(lanes.size()))
                            if (auto* l = lanes[static_cast<size_t>(al.target.laneIndex)].get())
                                l->fxRack.setPluginParamValueFromAudio(al.target.pluginSlot, al.target.pluginParamIndex, val);
                        break;
                    case AutomationParamKind::trackerIteration:
                        if (al.target.laneIndex >= 0 && al.target.laneIndex < static_cast<int>(lanes.size()))
                            if (auto* l = lanes[static_cast<size_t>(al.target.laneIndex)].get())
                                if (l->processor != nullptr && !l->processor->isIterationAutoCycleEnabled())
                                {
                                    const int iter = juce::jlimit(-1, FrankensteinAudioProcessor::iterationCount - 1,
                                                                  static_cast<int>(std::floor(val * 5.0f)) - 1);
                                    l->automatedIteration.store(iter, std::memory_order_relaxed);
                                    l->hasAutomatedIteration.store(true, std::memory_order_relaxed);
                                }
                        break;
                }
            }
        }
    }

    bool anySolo = false;
    for (auto& lane : lanes)
        anySolo = anySolo || lane->solo.load();

    for (size_t pgLaneIdx = 0; pgLaneIdx < lanes.size(); ++pgLaneIdx)
    {
        auto& lane = lanes[pgLaneIdx];
        if (lane == nullptr)
            continue;
        const auto clips = lane->getClips();
        if (clips == nullptr)
            continue;

        if (lane->type == LaneType::dusty)
            continue;

        const auto audible = !lane->mute.load() && (!anySolo || lane->solo.load());
        const auto channels = lane->buffer.getNumChannels();

        if (lane->type == LaneType::audio)
        {
            juce::AudioBuffer<float> part(lane->buffer.getArrayOfWritePointers(), channels, 0, count);
            part.clear();

            if (isPlaying)
            {
                const double secPerBeat = 60.0 / juce::jmax(1.0, bpm);
                const int activeSeqIdx = lane->activeSeqSlot.load();
                const auto seqSlot = activeSeqIdx >= 0 ? lane->getSequenceSlot(activeSeqIdx) : nullptr;
                if (seqSlot != nullptr && seqSlot->audioData != nullptr && seqSlot->audioData->getNumSamples() > 0)
                {
                    const int srcLen = seqSlot->audioData->getNumSamples();
                    const int srcCh = seqSlot->audioData->getNumChannels();
                    const double loopLen = juce::jmax(1.0, seqSlot->lengthBeats);
                    const double clipLenSec = loopLen * secPerBeat;
                    const double srcDurSec = static_cast<double>(srcLen) / juce::jmax(1.0, seqSlot->audioSampleRate);
                    const double ratio = seqSlot->syncToTempo && clipLenSec > 0.001
                                           ? (srcDurSec / clipLenSec) : 1.0;
                    const double seqOrigin = lane->seqStartBeat.load(std::memory_order_relaxed);

                    for (int i = 0; i < count; ++i)
                    {
                        const double b = startBeat + beatsPerSample * i;
                        const double relBeat = std::fmod(juce::jmax(0.0, b - seqOrigin), loopLen);
                        const double relSec = relBeat * secPerBeat;
                        double srcPos = relSec * ratio * seqSlot->audioSampleRate;
                        if (seqSlot->reverse)
                            srcPos = static_cast<double>(srcLen - 1) - srcPos;
                        const int s0 = static_cast<int>(std::floor(srcPos));
                        if (s0 >= 0 && s0 < srcLen)
                        {
                            const int s1 = juce::jmin(srcLen - 1, s0 + 1);
                            const float frac = static_cast<float>(srcPos - static_cast<double>(s0));
                            const float l0 = seqSlot->audioData->getSample(0, s0);
                            const float l1 = seqSlot->audioData->getSample(0, s1);
                            const float r0 = seqSlot->audioData->getSample(srcCh > 1 ? 1 : 0, s0);
                            const float r1 = seqSlot->audioData->getSample(srcCh > 1 ? 1 : 0, s1);
                            part.addSample(0, i, (l0 + (l1 - l0) * frac) * seqSlot->gain);
                            if (channels > 1)
                                part.addSample(1, i, (r0 + (r1 - r0) * frac) * seqSlot->gain);
                        }
                    }
                }
                else for (const auto& c : *clips)
                {
                    if (c.audioData == nullptr || c.audioData->getNumSamples() <= 0)
                        continue;
                    const int srcLen = c.audioData->getNumSamples();
                    const int srcCh = c.audioData->getNumChannels();
                    const double clipStart = static_cast<double>(c.startBeat);
                    const double clipEnd = static_cast<double>(c.endBeat());
                    const double clipLenSec = static_cast<double>(c.lengthBeats) * secPerBeat;
                    const double srcDurSec = static_cast<double>(srcLen) / juce::jmax(1.0, c.audioSampleRate);
                    const double ratio = c.syncToTempo && clipLenSec > 0.001
                                           ? (srcDurSec / clipLenSec)
                                           : (1.0 / juce::jmax(0.1f, c.stretchRatio));
                    const double srcRateRatio = (c.audioSampleRate / sampleRate) * ratio;

                    for (int i = 0; i < count; ++i)
                    {
                        const double b = startBeat + beatsPerSample * i;
                        if (b < clipStart - 1.0e-9 || b >= clipEnd - 1.0e-9)
                            continue;
                        const double relSec = (b - clipStart) * secPerBeat;
                        double srcPos = 0.0;
                        if (!c.warpMarkers.empty() && clipLenSec > 0.001)
                        {
                            const double dstNorm = juce::jlimit(0.0, 1.0, relSec / clipLenSec);
                            const double srcNorm = c.mapDstToSrc(dstNorm);
                            srcPos = srcNorm * static_cast<double>(srcLen - 1);
                        }
                        else
                        {
                            srcPos = (c.audioOffsetSeconds + relSec * ratio) * c.audioSampleRate;
                        }
                        if (c.reverse)
                            srcPos = static_cast<double>(srcLen - 1) - srcPos;
                        const int s0 = static_cast<int>(std::floor(srcPos));
                        if (s0 >= 0 && s0 < srcLen)
                        {
                            const int s1 = juce::jmin(srcLen - 1, s0 + 1);
                            const float frac = static_cast<float>(srcPos - static_cast<double>(s0));
                            const float l0 = c.audioData->getSample(0, s0);
                            const float l1 = c.audioData->getSample(0, s1);
                            const float r0 = c.audioData->getSample(srcCh > 1 ? 1 : 0, s0);
                            const float r1 = c.audioData->getSample(srcCh > 1 ? 1 : 0, s1);
                            part.addSample(0, i, (l0 + (l1 - l0) * frac) * c.gain);
                            if (channels > 1)
                                part.addSample(1, i, (r0 + (r1 - r0) * frac) * c.gain);
                        }
                    }
                    juce::ignoreUnused(srcRateRatio);
                }
            }

            if (liveInputData != nullptr && liveInputChannels > 0)
            {
                const int inCh = lane->audioInputChannel.load();
                const bool stereo = lane->audioInputStereo.load();
                if (inCh >= 0 && inCh < liveInputChannels && liveInputData[inCh] != nullptr)
                {
                    const int rCh = (stereo && inCh + 1 < liveInputChannels && liveInputData[inCh + 1] != nullptr)
                                      ? (inCh + 1) : inCh;
                    if (lane->inputMonitor.load())
                    {
                        part.addFrom(0, 0, liveInputData[inCh] + offset, count, 1.0f);
                        if (channels > 1)
                            part.addFrom(1, 0, liveInputData[rCh] + offset, count, 1.0f);
                    }
                    if (isPlaying && lane->recordActive.load())
                    {
                        const juce::SpinLock::ScopedTryLockType recScoped(lane->recLock);
                        if (recScoped.isLocked() && lane->recThreadedWriter != nullptr && count > 0)
                        {
                            const float* chans[2] = { liveInputData[inCh] + offset, liveInputData[rCh] + offset };
                            lane->recThreadedWriter->write(chans, count);
                            lane->recAudioSamples += count;
                        }
                    }
                }
            }

            lane->midi.clear();
            {
                const juce::SpinLock::ScopedTryLockType midiScoped(lane->midiInLock);
                if (midiScoped.isLocked() && !lane->internalMidiIn.isEmpty())
                {
                    lane->midi.addEvents(lane->internalMidiIn, 0, count, 0);
                    lane->internalMidiIn.clear();
                }
            }
            // MixerCore patch bay: pull and merge live audio from selected engine lanes.
            auto* mcProc = lane->cachedMixerCore.load(std::memory_order_acquire);
            if (mcProc != nullptr)
            {
                for (int slot = 0; slot < mixercore::kMaxPatchInputs; ++slot)
                {
                    const int srcIdx = mcProc->getInputSourceLane(slot);
                    if (srcIdx < 0 || srcIdx == static_cast<int>(pgLaneIdx) || srcIdx >= static_cast<int>(lanes.size()))
                        continue;
                    auto* srcLane = lanes[static_cast<size_t>(srcIdx)].get();
                    if (srcLane == nullptr || srcLane->buffer.getNumSamples() < count || srcLane->buffer.getNumChannels() <= 0)
                        continue;
                    if (mcProc->isInputMuted(slot))
                        continue;
                    const float sg = mcProc->getInputGain(slot);
                    const int srcCh = srcLane->buffer.getNumChannels();
                    const float* sL = srcLane->buffer.getReadPointer(0);
                    const float* sR = srcLane->buffer.getReadPointer(srcCh > 1 ? 1 : 0);
                    const float mag = juce::jmax(srcLane->buffer.getMagnitude(0, 0, count),
                                                 srcCh > 1 ? srcLane->buffer.getMagnitude(1, 0, count) : 0.0f) * sg;
                    mcProc->reportInputPeakFromAudio(slot, mag);
                    if (channels > 0)
                        juce::FloatVectorOperations::addWithMultiply(part.getWritePointer(0), sL, sg, count);
                    if (channels > 1)
                        juce::FloatVectorOperations::addWithMultiply(part.getWritePointer(1), sR, sg, count);
                }
            }

            // Receive audio sent from another lane's MixerCore.
            if (lane->hasSendIn.exchange(false, std::memory_order_acq_rel)
                && lane->sendInBuffer.getNumSamples() >= count && lane->sendInBuffer.getNumChannels() >= 2)
            {
                if (channels > 0)
                    juce::FloatVectorOperations::add(part.getWritePointer(0), lane->sendInBuffer.getReadPointer(0), count);
                if (channels > 1)
                    juce::FloatVectorOperations::add(part.getWritePointer(1), lane->sendInBuffer.getReadPointer(1), count);
                lane->sendInBuffer.clear(0, count);
            }

            if (!lane->midi.isEmpty())
            {
                for (const auto meta : lane->midi)
                {
                    const auto msg = meta.getMessage();
                    if (msg.isNoteOn() && msg.getVelocity() > 0)
                        lane->liveKeysHeld[static_cast<size_t>(juce::jlimit(0, 127, msg.getNoteNumber()))].store(true, std::memory_order_relaxed);
                    else if (msg.isNoteOff() || (msg.isNoteOn() && msg.getVelocity() == 0))
                        lane->liveKeysHeld[static_cast<size_t>(juce::jlimit(0, 127, msg.getNoteNumber()))].store(false, std::memory_order_relaxed);
                    else if (msg.isAllNotesOff() || msg.isAllSoundOff())
                        for (auto& k : lane->liveKeysHeld) k.store(false, std::memory_order_relaxed);
                }
                lane->fxRack.process(part, lane->midi);
            }
            else
                lane->fxRack.process(part);

            // Track live lane peak for MixerCore signal detection.
            const float liveAudioMag = juce::jmax(part.getMagnitude(0, 0, count),
                                                  channels > 1 ? part.getMagnitude(1, 0, count) : 0.0f);
            lane->lastLivePeak.store(liveAudioMag, std::memory_order_relaxed);

            // MixerCore send routing to target lane.
            if (mcProc != nullptr)
            {
                const int targetIdx = mcProc->getTargetLaneIndex();
                if (targetIdx >= 0 && targetIdx != static_cast<int>(pgLaneIdx) && targetIdx < static_cast<int>(lanes.size()))
                {
                    auto* dstLane = lanes[static_cast<size_t>(targetIdx)].get();
                    if (dstLane != nullptr && dstLane->sendInBuffer.getNumSamples() >= count && dstLane->sendInBuffer.getNumChannels() >= 2)
                    {
                        juce::FloatVectorOperations::add(dstLane->sendInBuffer.getWritePointer(0), part.getReadPointer(0), count);
                        juce::FloatVectorOperations::add(dstLane->sendInBuffer.getWritePointer(1), part.getReadPointer(channels > 1 ? 1 : 0), count);
                        dstLane->hasSendIn.store(true, std::memory_order_release);
                    }
                }
                if (mcProc->isLocalOutMuted())
                    part.clear();
            }
            if (audible)
            {
                if (lane->mono.load() && channels > 1)
                {
                    float* pL = part.getWritePointer(0);
                    float* pR = part.getWritePointer(1);
                    for (int s = 0; s < count; ++s)
                    {
                        const float m = (pL[s] + pR[s]) * 0.5f;
                        pL[s] = m;
                        pR[s] = m;
                    }
                }
                const float g = juce::jlimit(0.0f, 2.0f, lane->gain.load());
                const float p = juce::jlimit(-1.0f, 1.0f, lane->pan.load());
                const float angle = (p + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
                const float gainL = g * std::cos(angle) * juce::MathConstants<float>::sqrt2;
                const float gainR = g * std::sin(angle) * juce::MathConstants<float>::sqrt2;
                const float magL = part.getMagnitude(0, 0, count) * gainL;
                const float magR = part.getMagnitude(channels > 1 ? 1 : 0, 0, count) * gainR;
                float prevL = lane->peakL.load();
                while (magL > prevL && !lane->peakL.compare_exchange_weak(prevL, magL)) {}
                float prevR = lane->peakR.load();
                while (magR > prevR && !lane->peakR.compare_exchange_weak(prevR, magR)) {}
                if (numOut >= 2)
                {
                    juce::FloatVectorOperations::addWithMultiply(out[0] + offset, part.getReadPointer(0), gainL, count);
                    juce::FloatVectorOperations::addWithMultiply(out[1] + offset, part.getReadPointer(channels > 1 ? 1 : 0), gainR, count);
                }
                else if (numOut == 1)
                {
                    juce::FloatVectorOperations::addWithMultiply(out[0] + offset, part.getReadPointer(0), gainL * 0.5f, count);
                    juce::FloatVectorOperations::addWithMultiply(out[0] + offset, part.getReadPointer(channels > 1 ? 1 : 0), gainR * 0.5f, count);
                }
            }
            continue;
        }

        if (lane->type == LaneType::midi || lane->type == LaneType::vst || lane->processor == nullptr)
        {
            juce::AudioBuffer<float> part(lane->buffer.getArrayOfWritePointers(), channels, 0, count);
            part.clear();
            lane->midi.clear();

            const bool forceFlushNotes = lane->pendingAllNotesOff.exchange(false, std::memory_order_relaxed);
            if (forceFlushNotes)
            {
                flushLaneActiveNotes(*lane, 0, 1);
                lane->lastSeqSlotRendered = -1;
                lane->lastRenderBeat = -1.0;
                lane->wasPlayingMidi = false;
            }

            if (isPlaying)
            {
                const double endBeat = startBeat + beatsPerSample * count;
                const int activeSeqIdx = lane->activeSeqSlot.load();
                const bool slotChanged = (activeSeqIdx != lane->lastSeqSlotRendered);
                const bool jumped = (lane->lastRenderBeat >= 0.0) &&
                                    (startBeat < lane->lastRenderBeat - 1.0e-5 || startBeat > lane->lastRenderBeat + 0.5);
                if (slotChanged || jumped)
                    flushLaneActiveNotes(*lane, 0, 1);
                lane->lastSeqSlotRendered = activeSeqIdx;
                lane->lastRenderBeat = endBeat;
                const auto seqSlot = activeSeqIdx >= 0 ? lane->getSequenceSlot(activeSeqIdx) : nullptr;
                if (seqSlot != nullptr && seqSlot->hasContent)
                {
                    const double seqOrigin = lane->seqStartBeat.load(std::memory_order_relaxed);
                    const double relStart = juce::jmax(0.0, startBeat - seqOrigin);
                    const double relEnd = relStart + beatsPerSample * count;
                    const double loopLen = juce::jmax(1.0, seqSlot->lengthBeats);
                    const double baseCycle = std::floor(relStart / loopLen);
                    for (int cyc = 0; cyc < 2; ++cyc)
                    {
                        const double cycleOffset = (baseCycle + static_cast<double>(cyc)) * loopLen;
                        if (cycleOffset >= relEnd + 1.0e-9)
                            break;
                        const int cycIdx = static_cast<int>(baseCycle) + cyc;
                        const int activeIter = seqSlot->iterationAutoCycle
                            ? Clip::cycleIterationForLoop(cycIdx, seqSlot->iterationCycleMode)
                            : juce::jlimit(-1, Clip::iterationCount - 1, seqSlot->selectedIteration);
                        for (const auto& mn : seqSlot->getIterationNotes(activeIter))
                        {
                            if (mn.muted)
                                continue;
                            const double noteOn = cycleOffset + mn.startBeat;
                            const double noteOff = noteOn + juce::jmax(0.01, mn.lengthBeats);
                            if (noteOn >= relStart - 1.0e-9 && noteOn < relEnd - 1.0e-9 && noteOn < cycleOffset + loopLen)
                            {
                                const int evtOffset = juce::jlimit(0, count - 1,
                                    static_cast<int>(std::round((noteOn - relStart) / beatsPerSample)));
                                if (mn.pitchBend != 0)
                                    lane->midi.addEvent(juce::MidiMessage::pitchWheel(1,
                                        juce::jlimit(0, 16383, 8192 + mn.pitchBend)), evtOffset);
                                if (mn.modulation > 0)
                                    lane->midi.addEvent(juce::MidiMessage::controllerEvent(1, 1,
                                        juce::jlimit(0, 127, mn.modulation)), evtOffset);
                                const int nNum = juce::jlimit(0, 127, mn.note);
                                lane->midi.addEvent(juce::MidiMessage::noteOn(1, nNum,
                                    static_cast<juce::uint8>(juce::jlimit(1, 127, mn.velocity))), evtOffset);
                                trackLaneActiveNote(*lane, nNum, true);
                            }
                            const double clampedOff = juce::jmin(noteOff, cycleOffset + loopLen);
                            if (clampedOff >= relStart - 1.0e-9 && clampedOff < relEnd - 1.0e-9)
                            {
                                const int evtOffset = juce::jlimit(0, count - 1,
                                    static_cast<int>(std::round((clampedOff - relStart) / beatsPerSample)));
                                const int nNum = juce::jlimit(0, 127, mn.note);
                                lane->midi.addEvent(juce::MidiMessage::noteOff(1, nNum), evtOffset);
                                trackLaneActiveNote(*lane, nNum, false);
                                if (mn.pitchBend != 0)
                                    lane->midi.addEvent(juce::MidiMessage::pitchWheel(1, 8192), evtOffset);
                            }
                        }
                    }
                }
                else for (const auto& clip : *clips)
                {
                    const double clipStart = static_cast<double>(clip.startBeat);
                    const double clipEnd = static_cast<double>(clip.endBeat());
                    if (clipEnd <= startBeat - 1.0e-9 || clipStart >= endBeat + 1.0e-9)
                        continue;

                    const int clipIter = juce::jlimit(-1, Clip::iterationCount - 1, clip.selectedIteration);
                    for (const auto& mn : clip.getIterationNotes(clipIter))
                    {
                        if (mn.muted)
                            continue;
                        const double noteOn = clipStart + mn.startBeat;
                        const double noteOff = noteOn + juce::jmax(0.01, mn.lengthBeats);
                        if (noteOn >= startBeat - 1.0e-9 && noteOn < endBeat - 1.0e-9 && noteOn < clipEnd)
                        {
                            const int evtOffset = juce::jlimit(0, count - 1,
                                static_cast<int>(std::round((noteOn - startBeat) / beatsPerSample)));
                            if (mn.pitchBend != 0)
                                lane->midi.addEvent(juce::MidiMessage::pitchWheel(1,
                                    juce::jlimit(0, 16383, 8192 + mn.pitchBend)), evtOffset);
                            if (mn.modulation > 0)
                                lane->midi.addEvent(juce::MidiMessage::controllerEvent(1, 1,
                                    juce::jlimit(0, 127, mn.modulation)), evtOffset);
                            const int nNum = juce::jlimit(0, 127, mn.note);
                            lane->midi.addEvent(juce::MidiMessage::noteOn(1, nNum,
                                static_cast<juce::uint8>(juce::jlimit(1, 127, mn.velocity))), evtOffset);
                            trackLaneActiveNote(*lane, nNum, true);
                        }
                        const double clampedOff = juce::jmin(noteOff, clipEnd);
                        if (clampedOff >= startBeat - 1.0e-9 && clampedOff < endBeat - 1.0e-9)
                        {
                            const int evtOffset = juce::jlimit(0, count - 1,
                                static_cast<int>(std::round((clampedOff - startBeat) / beatsPerSample)));
                            const int nNum = juce::jlimit(0, 127, mn.note);
                            lane->midi.addEvent(juce::MidiMessage::noteOff(1, nNum), evtOffset);
                            trackLaneActiveNote(*lane, nNum, false);
                            if (mn.pitchBend != 0)
                                lane->midi.addEvent(juce::MidiMessage::pitchWheel(1, 8192), evtOffset);
                        }
                    }
                }
                lane->wasPlayingMidi = true;
            }
            else if (lane->wasPlayingMidi || lane->activeNoteMaskLow != 0 || lane->activeNoteMaskHigh != 0)
            {
                flushLaneActiveNotes(*lane, 0, 1);
                lane->lastSeqSlotRendered = -1;
                lane->lastRenderBeat = -1.0;
                lane->wasPlayingMidi = false;
            }

            const int inCh = lane->midiInChannel.load();
            const int outCh = juce::jlimit(1, 16, lane->midiOutChannel.load());
            const bool monitorOn = lane->inputMonitor.load();
            const bool sameDevice = lane->midiInId.isNotEmpty() && lane->midiInId == lane->midiOutId;
            if (lane->midiOut != nullptr)
            {
                lane->outgoingMidi.clear();
                const double srOut = sampleRate > 0.0 ? sampleRate : 44100.0;
                const int totalRt = cachedRtLatencySamples.load(std::memory_order_relaxed)
                                    + juce::jmax(0, masterRack.getLatencySamples());
                const double rtCompSec = static_cast<double>(totalRt) / srOut
                                         - static_cast<double>(recordingDelayMs.load(std::memory_order_relaxed)) * 0.001;
                const double extLookaheadBeats = juce::jlimit(0.0, 2.0, rtCompSec * (bpm / 60.0));
                if (isPlaying && extLookaheadBeats > 1.0e-5)
                {
                    // Pre-send external MIDI notes early by the interface round-trip latency
                    // so returning audio aligns on the beat with internal core instruments.
                    const double extStart = startBeat + extLookaheadBeats;
                    const double extEnd = extStart + beatsPerSample * static_cast<double>(count);
                    const int extSeqIdx = lane->activeSeqSlot.load();
                    const auto extSeqSlot = extSeqIdx >= 0 ? lane->getSequenceSlot(extSeqIdx) : nullptr;
                    const auto extClips = lane->getClips();
                    if (extSeqSlot != nullptr && extSeqSlot->hasContent)
                    {
                        const double seqOrigin = lane->seqStartBeat.load(std::memory_order_relaxed);
                        const double relExtStart = juce::jmax(0.0, extStart - seqOrigin);
                        const double relExtEnd = relExtStart + beatsPerSample * static_cast<double>(count);
                        const double loopLen = juce::jmax(1.0, extSeqSlot->lengthBeats);
                        const double baseCycle = std::floor(relExtStart / loopLen);
                        for (int cyc = 0; cyc < 2; ++cyc)
                        {
                            const double cycleOffset = (baseCycle + static_cast<double>(cyc)) * loopLen;
                            if (cycleOffset >= relExtEnd + 1.0e-9)
                                break;
                            const int extCycIdx = static_cast<int>(baseCycle) + cyc;
                            const int extIter = extSeqSlot->iterationAutoCycle
                                ? Clip::cycleIterationForLoop(extCycIdx, extSeqSlot->iterationCycleMode)
                                : juce::jlimit(-1, Clip::iterationCount - 1, extSeqSlot->selectedIteration);
                            for (const auto& mn : extSeqSlot->getIterationNotes(extIter))
                            {
                                if (mn.muted)
                                    continue;
                                const double noteOn = cycleOffset + mn.startBeat;
                                const double noteOff = noteOn + juce::jmax(0.01, mn.lengthBeats);
                                if (noteOn >= relExtStart - 1.0e-9 && noteOn < relExtEnd - 1.0e-9 && noteOn < cycleOffset + loopLen)
                                {
                                    const int evtOffset = juce::jlimit(0, count - 1,
                                        static_cast<int>(std::round((noteOn - relExtStart) / beatsPerSample)));
                                    if (mn.pitchBend != 0)
                                        lane->outgoingMidi.addEvent(juce::MidiMessage::pitchWheel(outCh,
                                            juce::jlimit(0, 16383, 8192 + mn.pitchBend)), evtOffset);
                                    if (mn.modulation > 0)
                                        lane->outgoingMidi.addEvent(juce::MidiMessage::controllerEvent(outCh, 1,
                                            juce::jlimit(0, 127, mn.modulation)), evtOffset);
                                    lane->outgoingMidi.addEvent(juce::MidiMessage::noteOn(outCh,
                                        juce::jlimit(0, 127, mn.note),
                                        static_cast<juce::uint8>(juce::jlimit(1, 127, mn.velocity))), evtOffset);
                                }
                                const double clampedOff = juce::jmin(noteOff, cycleOffset + loopLen);
                                if (clampedOff >= relExtStart - 1.0e-9 && clampedOff < relExtEnd - 1.0e-9)
                                {
                                    const int evtOffset = juce::jlimit(0, count - 1,
                                        static_cast<int>(std::round((clampedOff - relExtStart) / beatsPerSample)));
                                    lane->outgoingMidi.addEvent(juce::MidiMessage::noteOff(outCh,
                                        juce::jlimit(0, 127, mn.note)), evtOffset);
                                    if (mn.pitchBend != 0)
                                        lane->outgoingMidi.addEvent(juce::MidiMessage::pitchWheel(outCh, 8192), evtOffset);
                                }
                            }
                        }
                    }
                    else if (extClips != nullptr)
                    {
                        for (const auto& clip : *extClips)
                        {
                            const double clipStart = static_cast<double>(clip.startBeat);
                            const double clipEnd = static_cast<double>(clip.endBeat());
                            if (clipEnd <= extStart - 1.0e-9 || clipStart >= extEnd + 1.0e-9)
                                continue;
                            const int extClipIter = juce::jlimit(-1, Clip::iterationCount - 1, clip.selectedIteration);
                            for (const auto& mn : clip.getIterationNotes(extClipIter))
                            {
                                if (mn.muted)
                                    continue;
                                const double noteOn = clipStart + mn.startBeat;
                                const double noteOff = noteOn + juce::jmax(0.01, mn.lengthBeats);
                                if (noteOn >= extStart - 1.0e-9 && noteOn < extEnd - 1.0e-9 && noteOn < clipEnd)
                                {
                                    const int evtOffset = juce::jlimit(0, count - 1,
                                        static_cast<int>(std::round((noteOn - extStart) / beatsPerSample)));
                                    if (mn.pitchBend != 0)
                                        lane->outgoingMidi.addEvent(juce::MidiMessage::pitchWheel(outCh,
                                            juce::jlimit(0, 16383, 8192 + mn.pitchBend)), evtOffset);
                                    if (mn.modulation > 0)
                                        lane->outgoingMidi.addEvent(juce::MidiMessage::controllerEvent(outCh, 1,
                                            juce::jlimit(0, 127, mn.modulation)), evtOffset);
                                    lane->outgoingMidi.addEvent(juce::MidiMessage::noteOn(outCh,
                                        juce::jlimit(0, 127, mn.note),
                                        static_cast<juce::uint8>(juce::jlimit(1, 127, mn.velocity))), evtOffset);
                                }
                                const double clampedOff = juce::jmin(noteOff, clipEnd);
                                if (clampedOff >= extStart - 1.0e-9 && clampedOff < extEnd - 1.0e-9)
                                {
                                    const int evtOffset = juce::jlimit(0, count - 1,
                                        static_cast<int>(std::round((clampedOff - extStart) / beatsPerSample)));
                                    lane->outgoingMidi.addEvent(juce::MidiMessage::noteOff(outCh,
                                        juce::jlimit(0, 127, mn.note)), evtOffset);
                                    if (mn.pitchBend != 0)
                                        lane->outgoingMidi.addEvent(juce::MidiMessage::pitchWheel(outCh, 8192), evtOffset);
                                }
                            }
                        }
                    }
                }
                else
                {
                    for (const auto meta : lane->midi)
                    {
                        auto msg = meta.getMessage();
                        if (msg.getChannel() > 0)
                            msg.setChannel(outCh);
                        lane->outgoingMidi.addEvent(msg, meta.samplePosition);
                    }
                }
            }
            {
                const juce::SpinLock::ScopedTryLockType midiScoped(lane->midiInLock);
                if (midiScoped.isLocked() && !lane->internalMidiIn.isEmpty())
                {
                    for (const auto meta : lane->internalMidiIn)
                    {
                        auto msg = meta.getMessage();
                        if (inCh > 0 && msg.getChannel() > 0 && msg.getChannel() != inCh)
                            continue;
                        if (msg.getChannel() > 0 && inCh > 0)
                            msg.setChannel(outCh);
                        lane->midi.addEvent(msg, meta.samplePosition);
                        if (lane->midiOut != nullptr)
                            lane->outgoingMidi.addEvent(msg, meta.samplePosition);
                    }
                    lane->internalMidiIn.clear();
                }
                if (midiScoped.isLocked() && !lane->auditionMidiIn.isEmpty())
                {
                    for (const auto meta : lane->auditionMidiIn)
                        lane->midi.addEvent(meta.getMessage(), meta.samplePosition);
                    lane->auditionMidiIn.clear();
                }
                if (midiScoped.isLocked() && !lane->liveMidiIn.isEmpty())
                {
                    const bool recActive = isPlaying && lane->recordActive.load();
                    const bool passToLane = monitorOn || recActive;
                    for (const auto meta : lane->liveMidiIn)
                    {
                        auto msg = meta.getMessage();
                        if (inCh > 0 && msg.getChannel() > 0 && msg.getChannel() != inCh)
                            continue;

                        if (recActive)
                        {
                            const juce::SpinLock::ScopedTryLockType recScoped(lane->recLock);
                            if (recScoped.isLocked())
                            {
                                const double evtBeat = startBeat + beatsPerSample * static_cast<double>(meta.samplePosition);
                                if (msg.isNoteOn() && msg.getVelocity() > 0)
                                    lane->recMidiEvents.push_back({ evtBeat, msg.getNoteNumber(), msg.getVelocity(), true });
                                else if (msg.isNoteOff() || (msg.isNoteOn() && msg.getVelocity() == 0))
                                    lane->recMidiEvents.push_back({ evtBeat, msg.getNoteNumber(), 0, false });
                            }
                        }

                        if (passToLane)
                        {
                            auto laneMsg = msg;
                            if (laneMsg.getChannel() > 0)
                                laneMsg.setChannel(outCh);
                            lane->midi.addEvent(laneMsg, meta.samplePosition);
                            if (lane->midiOut != nullptr && !sameDevice)
                                lane->outgoingMidi.addEvent(laneMsg, meta.samplePosition);
                        }
                    }
                    lane->liveMidiIn.clear();
                }
            }
            if (lane->midiOut != nullptr && !lane->outgoingMidi.isEmpty())
            {
                for (const auto meta : lane->outgoingMidi)
                    lane->midiOut->sendMessageNow(meta.getMessage());
            }

            lane->playHead.info.setBpm(bpm);
            lane->playHead.info.setIsPlaying(isPlaying);
            lane->playHead.info.setPpqPosition(startBeat);
            lane->playHead.info.setTimeSignature(juce::AudioPlayHead::TimeSignature { getTimeSigNumerator(), getTimeSigDenominator() });
            if (!lane->midi.isEmpty())
            {
                for (const auto meta : lane->midi)
                {
                    const auto msg = meta.getMessage();
                    if (msg.isNoteOn() && msg.getVelocity() > 0)
                        lane->liveKeysHeld[static_cast<size_t>(juce::jlimit(0, 127, msg.getNoteNumber()))].store(true, std::memory_order_relaxed);
                    else if (msg.isNoteOff() || (msg.isNoteOn() && msg.getVelocity() == 0))
                        lane->liveKeysHeld[static_cast<size_t>(juce::jlimit(0, 127, msg.getNoteNumber()))].store(false, std::memory_order_relaxed);
                    else if (msg.isAllNotesOff() || msg.isAllSoundOff())
                        for (auto& k : lane->liveKeysHeld) k.store(false, std::memory_order_relaxed);
                }
            }
            if (lane->hasSendIn.exchange(false, std::memory_order_acq_rel)
                && lane->sendInBuffer.getNumSamples() >= count && lane->sendInBuffer.getNumChannels() >= 2)
            {
                if (channels > 0)
                    juce::FloatVectorOperations::add(part.getWritePointer(0), lane->sendInBuffer.getReadPointer(0), count);
                if (channels > 1)
                    juce::FloatVectorOperations::add(part.getWritePointer(1), lane->sendInBuffer.getReadPointer(1), count);
                lane->sendInBuffer.clear(0, count);
            }
            lane->fxRack.process(part, lane->midi);
            if (lane->fxRack.lastProcessProducedMidi() && !lane->midi.isEmpty())
            {
                const bool recFxMidi = isPlaying && lane->recordActive.load();
                lane->outgoingMidi.clear();
                for (const auto meta : lane->midi)
                {
                    auto msg = meta.getMessage();
                    if (msg.isNoteOn() && msg.getVelocity() > 0)
                        lane->liveKeysHeld[static_cast<size_t>(juce::jlimit(0, 127, msg.getNoteNumber()))].store(true, std::memory_order_relaxed);
                    else if (msg.isNoteOff() || (msg.isNoteOn() && msg.getVelocity() == 0))
                        lane->liveKeysHeld[static_cast<size_t>(juce::jlimit(0, 127, msg.getNoteNumber()))].store(false, std::memory_order_relaxed);
                    else if (msg.isAllNotesOff() || msg.isAllSoundOff())
                        for (auto& k : lane->liveKeysHeld) k.store(false, std::memory_order_relaxed);

                    if (recFxMidi)
                    {
                        const juce::SpinLock::ScopedTryLockType recScoped(lane->recLock);
                        if (recScoped.isLocked())
                        {
                            const double evtBeat = startBeat + beatsPerSample * static_cast<double>(meta.samplePosition);
                            if (msg.isNoteOn() && msg.getVelocity() > 0)
                                lane->recMidiEvents.push_back({ evtBeat, msg.getNoteNumber(), msg.getVelocity(), true });
                            else if (msg.isNoteOff() || (msg.isNoteOn() && msg.getVelocity() == 0))
                                lane->recMidiEvents.push_back({ evtBeat, msg.getNoteNumber(), 0, false });
                        }
                    }

                    if (lane->midiOut != nullptr)
                    {
                        if (msg.getChannel() > 0)
                            msg.setChannel(outCh);
                        lane->outgoingMidi.addEvent(msg, meta.samplePosition);
                    }
                }
                if (lane->midiOut != nullptr && !lane->outgoingMidi.isEmpty())
                {
                    for (const auto meta : lane->outgoingMidi)
                        lane->midiOut->sendMessageNow(meta.getMessage());
                }
            }
            lane->lastLivePeak.store(juce::jmax(part.getMagnitude(0, 0, count),
                                                channels > 1 ? part.getMagnitude(1, 0, count) : 0.0f),
                                     std::memory_order_relaxed);

            if (audible)
            {
                if (lane->mono.load() && channels > 1)
                {
                    float* pL = part.getWritePointer(0);
                    float* pR = part.getWritePointer(1);
                    for (int s = 0; s < count; ++s)
                    {
                        const float m = (pL[s] + pR[s]) * 0.5f;
                        pL[s] = m;
                        pR[s] = m;
                    }
                }
                const float g = juce::jlimit(0.0f, 2.0f, lane->gain.load());
                const float p = juce::jlimit(-1.0f, 1.0f, lane->pan.load());
                const float angle = (p + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
                const float gainL = g * std::cos(angle) * juce::MathConstants<float>::sqrt2;
                const float gainR = g * std::sin(angle) * juce::MathConstants<float>::sqrt2;

                const float* srcL = part.getReadPointer(0);
                const float* srcR = part.getReadPointer(channels > 1 ? 1 : 0);
                float maxL = 0.0f, maxR = 0.0f;
                for (int i = 0; i < count; ++i)
                {
                    const float l = srcL[i] * gainL;
                    const float r = srcR[i] * gainR;
                    if (numOut > 0 && out[0] != nullptr)
                        out[0][offset + i] += l;
                    if (numOut > 1 && out[1] != nullptr)
                        out[1][offset + i] += r;
                    maxL = juce::jmax(maxL, std::abs(l));
                    maxR = juce::jmax(maxR, std::abs(r));
                }
                float prevL = lane->peakL.load();
                while (maxL > prevL && !lane->peakL.compare_exchange_weak(prevL, maxL)) {}
                float prevR = lane->peakR.load();
                while (maxR > prevR && !lane->peakR.compare_exchange_weak(prevR, maxR)) {}
            }
            continue;
        }
        const int activeSeqIdx = lane->activeSeqSlot.load();
        const auto activeSeqSlot = activeSeqIdx >= 0 ? lane->getSequenceSlot(activeSeqIdx) : nullptr;
        const bool trackerViewOn = trackerViewActive.load(std::memory_order_relaxed);
        const bool trackerRun = lane->processor->isRunEnabled();

        int done = 0;
        while (done < count)
        {
            const auto beat = isPlaying ? startBeat + beatsPerSample * done : startBeat;

            // The clip at this moment, and where the next change comes.
            const Clip* active = nullptr;
            auto boundary = std::numeric_limits<double>::max();
            for (const auto& clip : *clips)
            {
                const auto start = static_cast<double>(clip.startBeat);
                const auto end = static_cast<double>(clip.endBeat());
                if (active == nullptr && beat >= start - 1.0e-9 && beat < end - 1.0e-9)
                {
                    active = &clip;
                    boundary = juce::jmin(boundary, end);
                }
                else if (start > beat)
                {
                    boundary = juce::jmin(boundary, start);
                }
            }

            int activePattern = -1;
            int activeIter = -1;
            if (active != nullptr)
            {
                const double iterLen = static_cast<double>(active->lengthBeats) / static_cast<double>(Clip::iterationCount);
                const double relBeat = juce::jmax(0.0, beat - static_cast<double>(active->startBeat));
                activeIter = juce::jlimit(0, Clip::iterationCount - 1,
                                          static_cast<int>(std::floor(relBeat / iterLen + 1.0e-9)));
                const double iterEnd = static_cast<double>(active->startBeat) + static_cast<double>(activeIter + 1) * iterLen;
                if (iterEnd > beat + 1.0e-9)
                    boundary = juce::jmin(boundary, iterEnd);
                activePattern = active->pattern;
            }

            auto segment = count - done;
            if (isPlaying && boundary < std::numeric_limits<double>::max())
                segment = juce::jlimit(1, segment, static_cast<int>(std::ceil((boundary - beat) / beatsPerSample - 1.0e-9)));

            if (activeSeqSlot != nullptr && activeSeqSlot->hasContent)
            {
                const double seqOrigin = lane->seqStartBeat.load(std::memory_order_relaxed);
                const double loopLen = juce::jmax(1.0, activeSeqSlot->lengthBeats);
                lane->processor->setArrangerPattern(activeSeqSlot->pattern);
                lane->processor->setArrangerIteration(0);
                auto& info = lane->playHead.info;
                info.setIsPlaying(isPlaying);
                info.setBpm(bpm);
                info.setPpqPosition(isPlaying ? std::fmod(juce::jmax(0.0, beat - seqOrigin), loopLen) : 0.0);
            }
            else
            {
                lane->processor->setArrangerPattern(activePattern);
                const int finalIter = (!lane->processor->isIterationAutoCycleEnabled() && lane->hasAutomatedIteration.load(std::memory_order_relaxed))
                                          ? lane->automatedIteration.load(std::memory_order_relaxed)
                                          : activeIter;
                lane->processor->setArrangerIteration(finalIter);

                auto& info = lane->playHead.info;
                const bool lanePlaying = isPlaying && (active != nullptr || trackerViewOn || trackerRun);
                info.setIsPlaying(lanePlaying);
                info.setBpm(bpm);
                info.setPpqPosition(active != nullptr
                                        ? beat - static_cast<double>(active->startBeat)
                                        : (lanePlaying ? beat : 0.0));
            }

            juce::AudioBuffer<float> part(lane->buffer.getArrayOfWritePointers(), channels, done, segment);
            part.clear();
            lane->midi.clear();
            lane->processor->processBlock(part, lane->midi);
            if (!lane->midi.isEmpty())
            {
                const int routeCh = lane->midiRouteChannel.load(); // 0 = ALL, 1..16 = specific channel
                const int targetIdx = lane->midiTargetLane.load(); // -1 = none (external only)

                const juce::MidiBuffer* toSend = &lane->midi;
                if (routeCh >= 1 && routeCh <= 16)
                {
                    lane->filteredMidiScratch.clear();
                    for (const auto meta : lane->midi)
                    {
                        const auto msg = meta.getMessage();
                        if (!msg.isNoteOnOrOff() && !msg.isController())
                            lane->filteredMidiScratch.addEvent(msg, meta.samplePosition);
                        else if (msg.getChannel() == routeCh)
                            lane->filteredMidiScratch.addEvent(msg, meta.samplePosition);
                    }
                    toSend = &lane->filteredMidiScratch;
                }

                if (!toSend->isEmpty() && lane->midiOut != nullptr)
                {
                    for (const auto meta : *toSend)
                        lane->midiOut->sendMessageNow(meta.getMessage());
                }

                // Route each tracker track independently to its own selected target lane (falling back to lane-level targetIdx).
                for (int trk = 0; trk < FrankensteinAudioProcessor::channelCount; ++trk)
                {
                    const auto& tBuf = lane->processor->getTrackMidiOut(trk);
                    if (tBuf.isEmpty())
                        continue;
                    int trkTarget = lane->processor->getTrackMidiTargetLane(trk);
                    if (trkTarget < 0)
                        trkTarget = targetIdx;
                    if (trkTarget < 0 || trkTarget >= static_cast<int>(lanes.size()))
                        continue;
                    auto& targetPtr = lanes[static_cast<size_t>(trkTarget)];
                    if (targetPtr == nullptr || targetPtr.get() == lane.get())
                        continue;
                    const int targetInCh = targetPtr->midiInChannel.load();
                    const juce::SpinLock::ScopedTryLockType tLock(targetPtr->midiInLock);
                    if (!tLock.isLocked())
                        continue;
                    for (const auto meta : tBuf)
                    {
                        const auto msg = meta.getMessage();
                        if (routeCh >= 1 && routeCh <= 16 && (msg.isNoteOnOrOff() || msg.isController()) && msg.getChannel() != routeCh)
                            continue;
                        if (targetInCh == 0 || !msg.isNoteOnOrOff() || msg.getChannel() == targetInCh)
                            targetPtr->internalMidiIn.addEvent(msg, meta.samplePosition);
                    }
                }
            }
            if (lane->hasSendIn.exchange(false, std::memory_order_acq_rel)
                && lane->sendInBuffer.getNumSamples() >= done + segment && lane->sendInBuffer.getNumChannels() >= 2)
            {
                if (channels > 0)
                    juce::FloatVectorOperations::add(part.getWritePointer(0), lane->sendInBuffer.getReadPointer(0, done), segment);
                if (channels > 1)
                    juce::FloatVectorOperations::add(part.getWritePointer(1), lane->sendInBuffer.getReadPointer(1, done), segment);
                lane->sendInBuffer.clear(done, segment);
            }
            lane->fxRack.process(part);
            for (int ch = 0; ch < channels; ++ch)
            {
                float* chPtr = part.getWritePointer(ch);
                for (int s = 0; s < segment; ++s)
                {
                    if (!std::isfinite(chPtr[s]))
                        chPtr[s] = 0.0f;
                }
            }
            lane->lastLivePeak.store(juce::jmax(part.getMagnitude(0, 0, segment),
                                                channels > 1 ? part.getMagnitude(1, 0, segment) : 0.0f),
                                     std::memory_order_relaxed);
            plasticGen.processLane(static_cast<int>(pgLaneIdx), part, lane->midi, startBeat, getBeatsPerBar(), isPlaying);

            if (audible)
            {
                if (lane->mono.load() && channels > 1)
                {
                    float* pL = part.getWritePointer(0);
                    float* pR = part.getWritePointer(1);
                    for (int s = 0; s < segment; ++s)
                    {
                        const float m = (pL[s] + pR[s]) * 0.5f;
                        pL[s] = m;
                        pR[s] = m;
                    }
                }
                const float g = juce::jlimit(0.0f, 2.0f, lane->gain.load());
                const float p = juce::jlimit(-1.0f, 1.0f, lane->pan.load());
                const float angle = (p + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
                // Equal-power pan scaled so centre (p = 0) gives unity gain (1.0) on both sides.
                const float gainL = g * std::cos(angle) * juce::MathConstants<float>::sqrt2;
                const float gainR = g * std::sin(angle) * juce::MathConstants<float>::sqrt2;

                const float* srcL = part.getReadPointer(0);
                const float* srcR = part.getReadPointer(channels > 1 ? 1 : 0);

                // Post-fader peak metering per lane (max-hold until UI consumes it).
                const float magL = part.getMagnitude(0, 0, segment) * gainL;
                const float magR = part.getMagnitude(channels > 1 ? 1 : 0, 0, segment) * gainR;
                float prevL = lane->peakL.load();
                while (magL > prevL && !lane->peakL.compare_exchange_weak(prevL, magL)) {}
                float prevR = lane->peakR.load();
                while (magR > prevR && !lane->peakR.compare_exchange_weak(prevR, magR)) {}

                if (numOut >= 2)
                {
                    juce::FloatVectorOperations::addWithMultiply(out[0] + offset + done, srcL, gainL, segment);
                    juce::FloatVectorOperations::addWithMultiply(out[1] + offset + done, srcR, gainR, segment);
                }
                else if (numOut == 1)
                {
                    juce::FloatVectorOperations::addWithMultiply(out[0] + offset + done, srcL, gainL * 0.5f, segment);
                    juce::FloatVectorOperations::addWithMultiply(out[0] + offset + done, srcR, gainR * 0.5f, segment);
                }
            }

            done += segment;
        }
    }

    if (isPlaying && metronomeEnabled.load() && sampleRate > 0.0 && numOut > 0)
    {
        const int div = metronomeDiv.load();
        const double barLenBeats = getBeatsPerBar();
        const double stepBeats = (div == 0) ? barLenBeats
                               : (div == 2) ? 0.5
                               : (div == 4) ? 0.25
                               : 1.0;
        const int clickLen = juce::jmax(1, static_cast<int>(sampleRate * 0.022));
        for (int s = 0; s < count; ++s)
        {
            const double b = startBeat + beatsPerSample * static_cast<double>(s);
            const auto step = static_cast<int64_t>(std::floor(b / stepBeats));
            if (step != lastMetroStep)
            {
                lastMetroStep = step;
                const double barPos = std::fmod(std::max(0.0, b), barLenBeats);
                const bool isDownbeat = (barPos < stepBeats * 0.5);
                metroFreq = isDownbeat ? 1500.0f : 950.0f;
                metroSamplesLeft = clickLen;
                metroPhase = 0.0;
            }
            if (metroSamplesLeft > 0)
            {
                const float env = static_cast<float>(metroSamplesLeft) / static_cast<float>(clickLen);
                const float click = static_cast<float>(std::sin(metroPhase * juce::MathConstants<double>::twoPi)) * env * env * 0.25f;
                metroPhase += static_cast<double>(metroFreq) / sampleRate;
                --metroSamplesLeft;
                for (int ch = 0; ch < numOut; ++ch)
                    out[ch][offset + s] += click;
            }
        }
    }
    else if (!isPlaying)
    {
        lastMetroStep = -1;
        metroSamplesLeft = 0;
    }
}

StudioEngine::LatencyReport StudioEngine::getLatencyReport() const
{
    LatencyReport r;
    if (auto* dev = deviceManager.getCurrentAudioDevice())
    {
        r.sampleRate = dev->getCurrentSampleRate();
        r.bufferSizeSamples = dev->getCurrentBufferSizeSamples();
        r.driverInputLatencySamples = juce::jmax(0, dev->getInputLatencyInSamples());
        r.driverOutputLatencySamples = juce::jmax(0, dev->getOutputLatencyInSamples());
    }
    else
    {
        r.sampleRate = sampleRate;
    }

    int maxLanePdc = 0;
    {
        const juce::ScopedTryLock sl(lanesLock);
        if (sl.isLocked())
        {
            for (const auto& lane : lanes)
                if (lane != nullptr)
                    maxLanePdc = juce::jmax(maxLanePdc, lane->fxRack.getLatencySamples());
        }
    }
    r.maxPluginLatencySamples = maxLanePdc;
    r.masterPluginLatencySamples = masterRack.getLatencySamples();
    const int totalPluginSamples = maxLanePdc + r.masterPluginLatencySamples;

    r.totalRoundTripSamples = r.driverInputLatencySamples + r.driverOutputLatencySamples + totalPluginSamples;
    if (r.totalRoundTripSamples <= 0 && r.bufferSizeSamples > 0)
        r.totalRoundTripSamples = r.bufferSizeSamples * 2 + totalPluginSamples;

    if (r.sampleRate > 0.0)
    {
        const double toMs = 1000.0 / r.sampleRate;
        r.bufferMs = r.bufferSizeSamples * toMs;
        r.inputMs = r.driverInputLatencySamples * toMs;
        r.outputMs = r.driverOutputLatencySamples * toMs;
        r.pluginMs = totalPluginSamples * toMs;
        r.totalRoundTripMs = r.totalRoundTripSamples * toMs;
    }
    r.lastCallbackMs = lastCallbackMs.load(std::memory_order_relaxed);
    r.peakCallbackMs = peakCallbackMs.load(std::memory_order_relaxed);
    return r;
}

//  ---- Project ----------------------------------------------------------------------------------

bool StudioEngine::saveProject(const juce::File& file)
{
    juce::XmlElement root("FKSPROJECT");
    root.setAttribute("version", 1);
    root.setAttribute("tempo", tempo.load());
    root.setAttribute("timeSigIndex", timeSigIndex.load(std::memory_order_relaxed));
    root.setAttribute("recordingDelayMs", recordingDelayMs.load());
    if (auto audioXml = deviceManager.createStateXml())
        root.addChildElement(audioXml.release());
    root.setAttribute("masterGain", masterGain.load());
    root.setAttribute("masterMono", masterMono.load());
    root.setAttribute("loopEnabled", loopEnabled.load());
    root.setAttribute("loopStart", loopStartBeat.load());
    root.setAttribute("loopEnd", loopEndBeat.load());
    root.setAttribute("numScenes", numScenes.load());
    auto* sceneNamesXml = root.createNewChildElement("SCENE_NAMES");
    for (int sn = 0; sn < maxSequenceSlots; ++sn)
    {
        if (sceneNames[static_cast<size_t>(sn)].isNotEmpty())
        {
            auto* sni = sceneNamesXml->createNewChildElement("SN");
            sni->setAttribute("idx", sn);
            sni->setAttribute("name", sceneNames[static_cast<size_t>(sn)]);
        }
    }
    root.setAttribute("seqQuantize", seqQuantizeBeats.load());

    {
        const juce::ScopedLock scoped(lanesLock);
        for (const auto& lane : lanes)
        {
            auto* element = root.createNewChildElement("LANE");
            element->setAttribute("type", static_cast<int>(lane->type));
            if (lane->type == LaneType::dusty)
                element->setAttribute("dustyDeckIndex", lane->dustyDeckIndex);
            element->setAttribute("name", lane->name);
            element->setAttribute("mute", lane->mute.load());
            element->setAttribute("solo", lane->solo.load());
            element->setAttribute("mono", lane->mono.load());
            element->setAttribute("gain", lane->gain.load());
            element->setAttribute("pan", lane->pan.load());
            if (lane->midiInId.isNotEmpty())
                element->setAttribute("midiIn", lane->midiInId);
            if (lane->midiOutId.isNotEmpty())
                element->setAttribute("midiOut", lane->midiOutId);
            element->setAttribute("midiInCh", lane->midiInChannel.load());
            element->setAttribute("midiOutCh", lane->midiOutChannel.load());
            element->setAttribute("midiTargetLane", lane->midiTargetLane.load());
            element->setAttribute("midiRouteCh", lane->midiRouteChannel.load());
            element->setAttribute("audioInCh", lane->audioInputChannel.load());
            element->setAttribute("audioInStereo", lane->audioInputStereo.load());
            element->setAttribute("monitor", lane->inputMonitor.load());

            for (const auto& clip : *lane->getClips())
            {
                auto* c = element->createNewChildElement("CLIP");
                if (clip.name.isNotEmpty())
                    c->setAttribute("name", clip.name);
                c->setAttribute("start", clip.startBeat);
                c->setAttribute("length", clip.lengthBeats);
                c->setAttribute("pattern", clip.pattern);
                if (clip.hasMidiSettings)
                {
                    c->setAttribute("hasMidiSet", 1);
                    c->setAttribute("mInCh", clip.midiInChannel);
                    c->setAttribute("mOutCh", clip.midiOutChannel);
                    c->setAttribute("mRouteCh", clip.midiRouteChannel);
                    c->setAttribute("mTarget", clip.midiTargetLane);
                    c->setAttribute("mSnap", clip.midiSnapIndex);
                    c->setAttribute("mVel", clip.midiDefaultVelocity);
                }
                if (clip.audioFile.existsAsFile())
                    c->setAttribute("audioFile", clip.audioFile.getFullPathName());
                c->setAttribute("audioOffset", clip.audioOffsetSeconds);
                c->setAttribute("clipGain", clip.gain);
                c->setAttribute("reverse", clip.reverse);
                c->setAttribute("stretch", clip.stretchRatio);
                c->setAttribute("sync", clip.syncToTempo);
                for (const auto& wm : clip.warpMarkers)
                {
                    auto* w = c->createNewChildElement("WARP");
                    w->setAttribute("src", wm.srcNorm);
                    w->setAttribute("dst", wm.dstNorm);
                    w->setAttribute("active", wm.active ? 1 : 0);
                }
                for (int it = 0; it < Clip::iterationCount; ++it)
                    c->setAttribute("iter" + juce::String(it), clip.iterations[static_cast<size_t>(it)]);
                for (const auto& mn : clip.midiNotes)
                {
                    auto* n = c->createNewChildElement("NOTE");
                    n->setAttribute("id", mn.id);
                    n->setAttribute("n", mn.note);
                    n->setAttribute("v", mn.velocity);
                    n->setAttribute("s", mn.startBeat);
                    n->setAttribute("l", mn.lengthBeats);
                if (mn.muted) n->setAttribute("m", 1);
                if (mn.pitchBend != 0) n->setAttribute("pb", mn.pitchBend);
                if (mn.modulation > 0) n->setAttribute("mod", mn.modulation);
                }
            }

            {
                juce::XmlElement* seqRoot = nullptr;
                for (int si = 0; si < maxSequenceSlots; ++si)
                {
                    const auto slot = lane->getSequenceSlot(si);
                    if (slot == nullptr || !slot->hasContent)
                        continue;
                    if (seqRoot == nullptr)
                        seqRoot = element->createNewChildElement("SEQUENCES");
                    auto* se = seqRoot->createNewChildElement("SLOT");
                    se->setAttribute("index", si);
                    se->setAttribute("name", slot->name);
                    se->setAttribute("length", slot->lengthBeats);
                    se->setAttribute("pattern", slot->pattern);
                    se->setAttribute("gain", slot->gain);
                    se->setAttribute("sync", slot->syncToTempo);
                    se->setAttribute("reverse", slot->reverse);
                    if (slot->hasMidiSettings)
                    {
                        se->setAttribute("hasMidiSet", 1);
                        se->setAttribute("mInCh", slot->midiInChannel);
                        se->setAttribute("mOutCh", slot->midiOutChannel);
                        se->setAttribute("mRouteCh", slot->midiRouteChannel);
                        se->setAttribute("mTarget", slot->midiTargetLane);
                        se->setAttribute("mSnap", slot->midiSnapIndex);
                        se->setAttribute("mVel", slot->midiDefaultVelocity);
                    }
                    if (slot->audioFile.existsAsFile())
                        se->setAttribute("audioFile", slot->audioFile.getFullPathName());
                    for (const auto& mn : slot->midiNotes)
                    {
                        auto* n = se->createNewChildElement("NOTE");
                        n->setAttribute("id", mn.id);
                        n->setAttribute("n", mn.note);
                        n->setAttribute("v", mn.velocity);
                        n->setAttribute("s", mn.startBeat);
                        n->setAttribute("l", mn.lengthBeats);
                        if (mn.muted) n->setAttribute("m", 1);
                        if (mn.pitchBend != 0) n->setAttribute("pb", mn.pitchBend);
                        if (mn.modulation > 0) n->setAttribute("mod", mn.modulation);
                    }
                }
            }

            if (lane->processor != nullptr)
            {
                juce::MemoryBlock state;
                lane->processor->getStateInformation(state);
                element->createNewChildElement("STATE")->addTextElement(state.toBase64Encoding());
            }
            lane->fxRack.saveToXml(*element);
        }
    }
    masterRack.saveToXml(root);

    if (const auto autoSnap = getAutomationLanes(); autoSnap != nullptr && !autoSnap->empty())
    {
        auto* autoRoot = root.createNewChildElement("AUTOMATION");
        for (const auto& al : *autoSnap)
        {
            auto* ae = autoRoot->createNewChildElement("AUTOLANE");
            ae->setAttribute("id", al.id);
            ae->setAttribute("kind", static_cast<int>(al.target.kind));
            ae->setAttribute("lane", al.target.laneIndex);
            ae->setAttribute("slot", al.target.pluginSlot);
            ae->setAttribute("param", al.target.pluginParamIndex);
            ae->setAttribute("label", al.target.label);
            ae->setAttribute("enabled", al.enabled);
            ae->setAttribute("armed", al.armed);
            ae->setAttribute("lfoOn", al.lfoEnabled);
            ae->setAttribute("lfoSync", al.lfoHostSync);
            ae->setAttribute("lfoHz", static_cast<double>(al.lfoRateHz));
            ae->setAttribute("lfoShape", al.lfoShape);
            ae->setAttribute("lfoRate", static_cast<double>(al.lfoRateBeats));
            ae->setAttribute("lfoDepth", static_cast<double>(al.lfoDepth));
            ae->setAttribute("lfoPhase", static_cast<double>(al.lfoPhase));
            for (const auto& pt : al.points)
            {
                auto* pe = ae->createNewChildElement("PT");
                pe->setAttribute("b", pt.beat);
                pe->setAttribute("v", pt.value);
            }
        }
    }

    {
        auto* pgXml = root.createNewChildElement("PLASTICGEN");
        pgXml->setAttribute("genre", static_cast<int>(plasticGen.getGenre()));
        pgXml->setAttribute("mood", static_cast<int>(plasticGen.getMood()));
        pgXml->setAttribute("durationSec", plasticGen.getTargetDurationSec());
        pgXml->setAttribute("purpose", static_cast<int>(plasticGen.getPurpose()));
        pgXml->setAttribute("autoCorrect", plasticGen.isGlobalAutoCorrectEnabled());
        pgXml->setAttribute("liveAnalysis", plasticGen.isLiveAnalysisEnabled());
        pgXml->setAttribute("composeMode", static_cast<int>(plasticGen.getComposeMode()));
        pgXml->setAttribute("intensity", plasticGen.getIntensity());
        pgXml->setAttribute("patternVariation", plasticGen.getPatternVariation());
        for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
        {
            auto* lp = pgXml->createNewChildElement("LANE");
            lp->setAttribute("index", i);
            lp->setAttribute("role", static_cast<int>(plasticGen.getLaneRoleOverride(i)));
            lp->setAttribute("allowAuto", plasticGen.getLaneAllowAutoCorrect(i));
        }
    }

    const bool ok = root.writeTo(file);
    if (ok)
        dirty.store(false);
    return ok;
}

void StudioEngine::newProject()
{
    stop();
    clearUndoHistory();
    if (onBeforeLanesReset)
        onBeforeLanesReset();
    masterRack.clear();
    {
        const juce::ScopedLock scoped(lanesLock);
        lanes.clear();
    }
    masterRack.clear();
    ensureDefaultMasterRack();
    {
        const juce::SpinLock::ScopedLockType scoped(automationLock);
        automationLanes = std::make_shared<const AutomationLaneList>();
        nextAutomationId = 1;
    }
    if (onAutomationChanged)
        onAutomationChanged();
    setPositionBeats(0.0);
    setMasterGain(defaultMasterGain);
    numScenes.store(defaultSequenceScenes);
    setSequenceQuantizeBeats(4.0);
    addLane();
    dirty.store(false);
    if (onLanesChanged)
        onLanesChanged();
}

bool StudioEngine::packAndSaveProject(const juce::File& destinationDir, const juce::String& projectName,
                                      juce::File& savedProjectFileOut, juce::String& errorOut,
                                      int* copiedAudioCountOut, int* exportedMidiCountOut)
{
    if (destinationDir == juce::File())
    {
        errorOut = "No destination directory selected.";
        return false;
    }

    auto sanitizeName = [](const juce::String& raw) -> juce::String
    {
        juce::String s = juce::File::createLegalFileName(raw.trim());
        s = s.replaceCharacters(" ", "_");
        return s.isNotEmpty() ? s : juce::String("FKS_Project");
    };

    const juce::String safeName = sanitizeName(projectName);
    const juce::File packDir = destinationDir.getChildFile(safeName);
    const juce::File audioDir = packDir.getChildFile("Audio");
    const juce::File midiDir = packDir.getChildFile("MIDI");

    if (!packDir.createDirectory() || !audioDir.createDirectory() || !midiDir.createDirectory())
    {
        errorOut = "Could not create pack folders in: " + destinationDir.getFullPathName();
        return false;
    }

    const juce::File projFile = packDir.getChildFile(safeName + ".fks");

    // Helper to copy a source audio file once into Audio/ and return its relative path.
    std::map<juce::String, juce::String> copiedMap;
    int copiedAudio = 0;
    auto collectAudioFile = [&](const juce::File& src) -> juce::File
    {
        if (!src.existsAsFile())
            return src;
        const juce::String key = src.getFullPathName();
        if (auto it = copiedMap.find(key); it != copiedMap.end())
            return packDir.getChildFile(it->second);

        const juce::String base = src.getFileNameWithoutExtension();
        const juce::String ext = src.getFileExtension();
        juce::File dst = audioDir.getChildFile(src.getFileName());
        if (dst != src && dst.existsAsFile())
        {
            int suffix = 1;
            while (dst.existsAsFile() && dst != src && suffix < 1000)
            {
                dst = audioDir.getChildFile(base + "_" + juce::String(suffix) + ext);
                ++suffix;
            }
        }
        if (dst != src)
        {
            if (!src.copyFileTo(dst))
                return src;
            ++copiedAudio;
        }
        const juce::String rel = dst.getRelativePathFrom(packDir).replaceCharacter('\\', '/');
        copiedMap[key] = rel;
        return dst;
    };

    // Helper to write a MIDI clip/slot note vector out to MIDI/<filename>.mid
    int exportedMidi = 0;
    auto exportMidiNotes = [&](const std::vector<MidiNote>& notes, const juce::String& fileBase)
    {
        if (notes.empty())
            return;
        constexpr double tpq = 480.0;
        juce::MidiMessageSequence seq;
        for (const auto& mn : notes)
        {
            if (mn.muted)
                continue;
            const double startTick = juce::jmax(0.0, mn.startBeat) * tpq;
            const double endTick = startTick + juce::jmax(0.0625, mn.lengthBeats) * tpq;
            const int n = juce::jlimit(0, 127, mn.note);
            const int v = juce::jlimit(1, 127, mn.velocity);
            if (mn.pitchBend != 0)
                seq.addEvent(juce::MidiMessage::pitchWheel(1, juce::jlimit(0, 16383, 8192 + mn.pitchBend)), startTick);
            if (mn.modulation > 0)
                seq.addEvent(juce::MidiMessage::controllerEvent(1, 1, juce::jlimit(0, 127, mn.modulation)), startTick);
            seq.addEvent(juce::MidiMessage::noteOn(1, n, static_cast<juce::uint8>(v)), startTick);
            seq.addEvent(juce::MidiMessage::noteOff(1, n), endTick);
            if (mn.pitchBend != 0)
                seq.addEvent(juce::MidiMessage::pitchWheel(1, 8192), endTick);
        }
        seq.sort();
        seq.updateMatchedPairs();

        juce::MidiFile mf;
        mf.setTicksPerQuarterNote(static_cast<int>(tpq));
        mf.addTrack(seq);

        const juce::File outMid = midiDir.getChildFile(sanitizeName(fileBase) + ".mid");
        if (outMid.existsAsFile())
            outMid.deleteFile();
        juce::FileOutputStream outStream(outMid);
        if (outStream.openedOk())
        {
            mf.writeTo(outStream);
            outStream.flush();
            ++exportedMidi;
        }
    };

    // Collect audio files & export MIDI files across all lanes/clips/sequence slots.
    {
        const juce::ScopedLock scoped(lanesLock);
        for (int li = 0; li < static_cast<int>(lanes.size()); ++li)
        {
            auto& lane = *lanes[static_cast<size_t>(li)];
            const juce::String laneTag = "L" + juce::String(li + 1) + "_" + sanitizeName(lane.name);

            auto clips = lane.getClips() != nullptr ? *lane.getClips() : ClipList {};
            bool clipsChanged = false;
            for (auto& clip : clips)
            {
                if (clip.audioFile.existsAsFile())
                {
                    const juce::File newAf = collectAudioFile(clip.audioFile);
                    if (newAf != clip.audioFile)
                    {
                        clip.audioFile = newAf;
                        clipsChanged = true;
                    }
                }
                if (!clip.midiNotes.empty())
                {
                    const juce::String tag = laneTag + "_clip_" + juce::String(clip.id)
                                           + (clip.name.isNotEmpty() ? ("_" + clip.name) : juce::String());
                    exportMidiNotes(clip.midiNotes, tag);
                }
            }
            if (clipsChanged)
                lane.setClips(std::move(clips));

            for (int si = 0; si < maxSequenceSlots; ++si)
            {
                if (auto slot = lane.getSequenceSlot(si))
                {
                    bool slotChanged = false;
                    SequenceSlot updated = *slot;
                    if (updated.audioFile.existsAsFile())
                    {
                        const juce::File newAf = collectAudioFile(updated.audioFile);
                        if (newAf != updated.audioFile)
                        {
                            updated.audioFile = newAf;
                            slotChanged = true;
                        }
                    }
                    if (!updated.midiNotes.empty())
                    {
                        const juce::String tag = laneTag + "_seq_" + juce::String(si + 1)
                                               + (updated.name.isNotEmpty() ? ("_" + updated.name) : juce::String());
                        exportMidiNotes(updated.midiNotes, tag);
                    }
                    if (slotChanged)
                        lane.setSequenceSlot(si, std::make_shared<const SequenceSlot>(std::move(updated)));
                }
            }
        }
    }

    // Save the project XML inside packDir, then rewrite audioFile attributes to portable relative paths.
    if (!saveProject(projFile))
    {
        errorOut = "Failed to write project file: " + projFile.getFullPathName();
        return false;
    }

    if (auto xml = juce::XmlDocument::parse(projFile))
    {
        auto rewriteRelative = [&packDir](juce::XmlElement* el)
        {
            if (el == nullptr)
                return;
            const auto ap = el->getStringAttribute("audioFile");
            if (ap.isNotEmpty())
            {
                juce::File f(ap);
                if (f.existsAsFile() && f.isAChildOf(packDir))
                    el->setAttribute("audioFile", f.getRelativePathFrom(packDir).replaceCharacter('\\', '/'));
            }
        };
        for (auto* laneEl : xml->getChildWithTagNameIterator("LANE"))
        {
            for (auto* cEl : laneEl->getChildWithTagNameIterator("CLIP"))
                rewriteRelative(cEl);
            if (auto* seqRoot = laneEl->getChildByName("SEQUENCES"))
                for (auto* sEl : seqRoot->getChildWithTagNameIterator("SLOT"))
                    rewriteRelative(sEl);
        }
        xml->writeTo(projFile);
    }

    savedProjectFileOut = projFile;
    if (copiedAudioCountOut != nullptr) *copiedAudioCountOut = copiedAudio;
    if (exportedMidiCountOut != nullptr) *exportedMidiCountOut = exportedMidi;
    return true;
}

bool StudioEngine::loadProject(const juce::File& file)
{
    const auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr || !xml->hasTagName("FKSPROJECT"))
        return false;

    const juce::File projectDir = file.getParentDirectory();
    auto resolveProjectAsset = [&projectDir](const juce::String& pathStr) -> juce::File
    {
        if (pathStr.isEmpty())
            return {};
        if (juce::File::isAbsolutePath(pathStr))
        {
            juce::File abs(pathStr);
            if (abs.existsAsFile())
                return abs;
            const juce::File local = projectDir.getChildFile("Audio").getChildFile(abs.getFileName());
            if (local.existsAsFile())
                return local;
            return abs;
        }
        return projectDir.getChildFile(pathStr);
    };

    stop();
    clearUndoHistory();
    if (onBeforeLanesReset)
        onBeforeLanesReset();
    auto savedOnLanesChanged = std::move(onLanesChanged);
    onLanesChanged = nullptr;
    {
        const juce::ScopedLock scoped(lanesLock);
        lanes.clear();
    }

    setTempo(xml->getDoubleAttribute("tempo", 120.0));
    setTimeSignatureIndex(xml->getIntAttribute("timeSigIndex", defaultTimeSignatureIndex));
    if (xml->hasAttribute("recordingDelayMs"))
        setRecordingDelayMs(xml->getIntAttribute("recordingDelayMs", 0));
    if (const auto* audioXml = xml->getChildByName("DEVICESETUP"))
        deviceManager.initialise(2, 2, audioXml, true);
    else if (const auto* legacyAudioXml = xml->getChildByName("AUDIO"))
        deviceManager.initialise(2, 2, legacyAudioXml, true);
    setMasterGain(static_cast<float>(xml->getDoubleAttribute("masterGain", static_cast<double>(defaultMasterGain))));
    setMasterMono(xml->getBoolAttribute("masterMono", false));
    setLoopEnabled(xml->getBoolAttribute("loopEnabled", false));
    setLoopRange(xml->getDoubleAttribute("loopStart", 0.0), xml->getDoubleAttribute("loopEnd", 16.0));
    numScenes.store(juce::jlimit(1, maxSequenceSlots, xml->getIntAttribute("numScenes", defaultSequenceScenes)));
    sceneNames.fill({});
    if (auto* sceneNamesXml = xml->getChildByName("SCENE_NAMES"))
    {
        for (auto* sni : sceneNamesXml->getChildWithTagNameIterator("SN"))
        {
            const int idx = sni->getIntAttribute("idx", -1);
            if (idx >= 0 && idx < maxSequenceSlots)
                sceneNames[static_cast<size_t>(idx)] = sni->getStringAttribute("name");
        }
    }
    setSequenceQuantizeBeats(xml->getDoubleAttribute("seqQuantize", 4.0));
    setPositionBeats(0.0);

    for (auto* element : xml->getChildWithTagNameIterator("LANE"))
    {
        if (getNumLanes() >= maxLanes)
            break;

        const auto laneType = static_cast<LaneType>(juce::jlimit(0, 4, element->getIntAttribute("type", 0)));
        restoringUndo = true;
        auto* lane = addLane(laneType);
        restoringUndo = false;
        if (lane == nullptr)
            break;

        lane->name = element->getStringAttribute("name", lane->name);
        if (laneType == LaneType::dusty)
            lane->dustyDeckIndex = juce::jlimit(0, DustyDeckEngine::kNumDecks - 1, element->getIntAttribute("dustyDeckIndex", 0));
        lane->mute.store(element->getBoolAttribute("mute"));
        lane->solo.store(element->getBoolAttribute("solo"));
        lane->mono.store(element->getBoolAttribute("mono", false));
        lane->gain.store(juce::jlimit(0.0f, 2.0f, static_cast<float>(element->getDoubleAttribute("gain", 1.0))));
        lane->pan.store(juce::jlimit(-1.0f, 1.0f, static_cast<float>(element->getDoubleAttribute("pan", 0.0))));
        const int laneIdx = getNumLanes() - 1;
        setLaneMidiInput(laneIdx, element->getStringAttribute("midiIn"));
        setLaneMidiOutput(laneIdx, element->getStringAttribute("midiOut"));
        setLaneMidiInputChannel(laneIdx, element->getIntAttribute("midiInCh", 0));
        setLaneMidiOutputChannel(laneIdx, element->getIntAttribute("midiOutCh", 1));
        setLaneMidiTarget(laneIdx, element->getIntAttribute("midiTargetLane", -1));
        setLaneMidiRouteChannel(laneIdx, element->getIntAttribute("midiRouteCh", 0));
        setLaneAudioInput(laneIdx, element->getIntAttribute("audioInCh", -1), element->getBoolAttribute("audioInStereo", false));
        setLaneInputMonitor(laneIdx, element->getBoolAttribute("monitor", false));

        ClipList list;
        for (auto* c : element->getChildWithTagNameIterator("CLIP"))
        {
            Clip clip;
            clip.id = lane->nextClipId++;
            clip.name = c->getStringAttribute("name");
            clip.startBeat = juce::jlimit(0, maxTimelineBeats - 1, c->getIntAttribute("start"));
            clip.lengthBeats = juce::jlimit(1, maxTimelineBeats, c->getIntAttribute("length", 16));
            clip.pattern = juce::jlimit(0, FrankensteinAudioProcessor::patternCount - 1, c->getIntAttribute("pattern"));
            if (c->getIntAttribute("hasMidiSet", 0) != 0)
            {
                clip.hasMidiSettings = true;
                clip.midiInChannel = juce::jlimit(0, 16, c->getIntAttribute("mInCh", 0));
                clip.midiOutChannel = juce::jlimit(1, 16, c->getIntAttribute("mOutCh", 1));
                clip.midiRouteChannel = juce::jlimit(0, 16, c->getIntAttribute("mRouteCh", 0));
                clip.midiTargetLane = c->getIntAttribute("mTarget", -1);
                clip.midiSnapIndex = c->getIntAttribute("mSnap", 0);
                clip.midiDefaultVelocity = juce::jlimit(1, 127, c->getIntAttribute("mVel", 100));
            }
            for (int it = 0; it < Clip::iterationCount; ++it)
            {
                const int val = c->getIntAttribute("iter" + juce::String(it), -1);
                clip.iterations[static_cast<size_t>(it)] =
                    (val >= 0 && val < FrankensteinAudioProcessor::patternCount) ? val : -1;
            }
            clip.audioOffsetSeconds = c->getDoubleAttribute("audioOffset", 0.0);
            clip.gain = juce::jlimit(0.0f, 4.0f, static_cast<float>(c->getDoubleAttribute("clipGain", 1.0)));
            clip.reverse = c->getBoolAttribute("reverse", false);
            clip.stretchRatio = juce::jlimit(0.25f, 4.0f, static_cast<float>(c->getDoubleAttribute("stretch", 1.0)));
            clip.syncToTempo = c->getBoolAttribute("sync", false);
            clip.warpMarkers.clear();
            for (auto* w : c->getChildWithTagNameIterator("WARP"))
            {
                Clip::WarpMarker wm;
                wm.srcNorm = juce::jlimit(0.0, 1.0, w->getDoubleAttribute("src", 0.0));
                wm.dstNorm = juce::jlimit(0.0, 1.0, w->getDoubleAttribute("dst", 0.0));
                wm.active = w->getIntAttribute("active", 1) != 0;
                clip.warpMarkers.push_back(wm);
            }
            std::sort(clip.warpMarkers.begin(), clip.warpMarkers.end(),
                      [](const Clip::WarpMarker& a, const Clip::WarpMarker& b) { return a.dstNorm < b.dstNorm; });
            const auto audioPath = c->getStringAttribute("audioFile");
            if (audioPath.isNotEmpty())
            {
                juce::File af = resolveProjectAsset(audioPath);
                if (af.existsAsFile())
                {
                    std::unique_ptr<juce::AudioFormatReader> reader(audioFormatManager.createReaderFor(af));
                    if (reader != nullptr && reader->lengthInSamples > 0)
                    {
                        const int numCh = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));
                        const int numSamples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, static_cast<juce::int64>(48000 * 60 * 10)));
                        auto buf = std::make_shared<juce::AudioBuffer<float>>(numCh, numSamples);
                        reader->read(buf.get(), 0, numSamples, 0, true, numCh > 1);
                        clip.audioFile = af;
                        clip.audioSampleRate = reader->sampleRate;
                        clip.audioData = buf;
                    }
                }
            }
            for (auto* n : c->getChildWithTagNameIterator("NOTE"))
            {
                MidiNote mn;
                mn.id = n->getIntAttribute("id", clip.nextNoteId);
                clip.nextNoteId = juce::jmax(clip.nextNoteId, mn.id + 1);
                mn.note = juce::jlimit(0, 127, n->getIntAttribute("n", 60));
                mn.velocity = juce::jlimit(1, 127, n->getIntAttribute("v", 100));
                mn.startBeat = juce::jmax(0.0, n->getDoubleAttribute("s", 0.0));
                mn.lengthBeats = juce::jmax(0.03125, n->getDoubleAttribute("l", 0.5));
                mn.muted = n->getIntAttribute("m", 0) != 0;
                mn.pitchBend = juce::jlimit(-8192, 8191, n->getIntAttribute("pb", 0));
                mn.modulation = juce::jlimit(0, 127, n->getIntAttribute("mod", 0));
                clip.midiNotes.push_back(mn);
            }
            list.push_back(clip);
        }
        lane->setClips(std::move(list));

        if (auto* seqRoot = element->getChildByName("SEQUENCES"))
        {
            for (auto* se : seqRoot->getChildWithTagNameIterator("SLOT"))
            {
                const int si = se->getIntAttribute("index", -1);
                if (si < 0 || si >= maxSequenceSlots)
                    continue;
                SequenceSlot slot;
                slot.hasContent = true;
                slot.name = se->getStringAttribute("name", "SEQ " + juce::String(si + 1));
                slot.lengthBeats = juce::jmax(1.0, se->getDoubleAttribute("length", 16.0));
                slot.pattern = juce::jlimit(0, FrankensteinAudioProcessor::patternCount - 1, se->getIntAttribute("pattern", 0));
                slot.gain = juce::jlimit(0.0f, 4.0f, static_cast<float>(se->getDoubleAttribute("gain", 1.0)));
                slot.syncToTempo = se->getBoolAttribute("sync", true);
                slot.reverse = se->getBoolAttribute("reverse", false);
                if (se->getIntAttribute("hasMidiSet", 0) != 0)
                {
                    slot.hasMidiSettings = true;
                    slot.midiInChannel = juce::jlimit(0, 16, se->getIntAttribute("mInCh", 0));
                    slot.midiOutChannel = juce::jlimit(1, 16, se->getIntAttribute("mOutCh", 1));
                    slot.midiRouteChannel = juce::jlimit(0, 16, se->getIntAttribute("mRouteCh", 0));
                    slot.midiTargetLane = se->getIntAttribute("mTarget", -1);
                    slot.midiSnapIndex = se->getIntAttribute("mSnap", 0);
                    slot.midiDefaultVelocity = juce::jlimit(1, 127, se->getIntAttribute("mVel", 100));
                }
                const auto audioPath = se->getStringAttribute("audioFile");
                if (audioPath.isNotEmpty())
                {
                    juce::File af = resolveProjectAsset(audioPath);
                    if (af.existsAsFile())
                    {
                        std::unique_ptr<juce::AudioFormatReader> reader(audioFormatManager.createReaderFor(af));
                        if (reader != nullptr && reader->lengthInSamples > 0)
                        {
                            const int numCh = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));
                            const int numSamples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples,
                                                                                           static_cast<juce::int64>(48000 * 60 * 5)));
                            auto buf = std::make_shared<juce::AudioBuffer<float>>(numCh, numSamples);
                            reader->read(buf.get(), 0, numSamples, 0, true, numCh > 1);
                            slot.audioFile = af;
                            slot.audioSampleRate = reader->sampleRate;
                            slot.audioData = buf;
                        }
                    }
                }
                for (auto* n : se->getChildWithTagNameIterator("NOTE"))
                {
                    MidiNote mn;
                    mn.id = n->getIntAttribute("id", slot.nextNoteId);
                    slot.nextNoteId = juce::jmax(slot.nextNoteId, mn.id + 1);
                    mn.note = juce::jlimit(0, 127, n->getIntAttribute("n", 60));
                    mn.velocity = juce::jlimit(1, 127, n->getIntAttribute("v", 100));
                    mn.startBeat = juce::jmax(0.0, n->getDoubleAttribute("s", 0.0));
                    mn.lengthBeats = juce::jmax(0.03125, n->getDoubleAttribute("l", 0.5));
                    mn.muted = n->getIntAttribute("m", 0) != 0;
                    mn.pitchBend = juce::jlimit(-8192, 8191, n->getIntAttribute("pb", 0));
                    mn.modulation = juce::jlimit(0, 127, n->getIntAttribute("mod", 0));
                    slot.midiNotes.push_back(mn);
                }
                lane->setSequenceSlot(si, std::make_shared<SequenceSlot>(std::move(slot)));
            }
        }

        if (lane->processor != nullptr)
        {
            if (auto* state = element->getChildByName("STATE"))
            {
                juce::MemoryBlock block;
                if (block.fromBase64Encoding(state->getAllSubText()) && block.getSize() > 0)
                    lane->processor->setStateInformation(block.getData(), static_cast<int>(block.getSize()));
            }
            // The arranger is the host: keep the lane following it, whatever the saved state says.
            if (auto* sync = lane->processor->parameters.getParameter("hostSync"))
                sync->setValueNotifyingHost(1.0f);
        }

        lane->fxRack.loadFromXml(*element, pluginFormatManager, sampleRate, maxChunk);
    }

    masterRack.loadFromXml(*xml, pluginFormatManager, sampleRate, maxChunk);
    ensureDefaultMasterRack();
    wireMixerCoreHosts();

    if (getNumLanes() == 0)
        addLane();

    {
        AutomationLaneList loaded;
        int maxId = 0;
        if (auto* pgXml = xml->getChildByName("PLASTICGEN"))
        {
            plasticGen.setGenre(static_cast<plasticgen::Genre>(juce::jlimit(0, 11, pgXml->getIntAttribute("genre", 2))));
            plasticGen.setMood(static_cast<plasticgen::Mood>(juce::jlimit(0, 5, pgXml->getIntAttribute("mood", 0))));
            plasticGen.setTargetDurationSec(pgXml->getIntAttribute("durationSec", 0));
            plasticGen.setPurpose(static_cast<plasticgen::UsePurpose>(juce::jlimit(0, 3, pgXml->getIntAttribute("purpose", 0))));
            plasticGen.setGlobalAutoCorrect(pgXml->getBoolAttribute("autoCorrect", false));
            plasticGen.setLiveAnalysis(pgXml->getBoolAttribute("liveAnalysis", true));
            plasticGen.setComposeMode(static_cast<plasticgen::ComposeMode>(juce::jlimit(0, 1, pgXml->getIntAttribute("composeMode", 0))));
            plasticGen.setIntensity(pgXml->getIntAttribute("intensity", 50));
            plasticGen.setPatternVariation(pgXml->getIntAttribute("patternVariation", 50));
            for (auto* lp : pgXml->getChildWithTagNameIterator("LANE"))
            {
                const int idx = lp->getIntAttribute("index", -1);
                if (idx >= 0 && idx < plasticgen::kMaxLanes)
                {
                    plasticGen.setLaneRoleOverride(idx, static_cast<plasticgen::TrackRole>(juce::jlimit(0, 6, lp->getIntAttribute("role", 0))));
                    plasticGen.setLaneAllowAutoCorrect(idx, lp->getBoolAttribute("allowAuto", true));
                }
            }
        }

        if (auto* autoRoot = xml->getChildByName("AUTOMATION"))
        {
            for (auto* ae : autoRoot->getChildWithTagNameIterator("AUTOLANE"))
            {
                AutomationLane al;
                al.id = ae->getIntAttribute("id", maxId + 1);
                maxId = juce::jmax(maxId, al.id);
                al.target.kind = static_cast<AutomationParamKind>(juce::jlimit(0, 5, ae->getIntAttribute("kind", 0)));
                al.target.laneIndex = ae->getIntAttribute("lane", -1);
                al.target.pluginSlot = ae->getIntAttribute("slot", -1);
                al.target.pluginParamIndex = ae->getIntAttribute("param", -1);
                al.target.label = ae->getStringAttribute("label", "Automation");
                al.enabled = ae->getBoolAttribute("enabled", true);
                al.armed = ae->getBoolAttribute("armed", false);
                al.lfoEnabled = ae->getBoolAttribute("lfoOn", false);
                al.lfoHostSync = ae->getBoolAttribute("lfoSync", true);
                al.lfoRateHz = juce::jlimit(0.05f, 20.0f, static_cast<float>(ae->getDoubleAttribute("lfoHz", 1.0)));
                al.lfoShape = juce::jlimit(0, 4, ae->getIntAttribute("lfoShape", 0));
                al.lfoRateBeats = juce::jlimit(0.0625f, 16.0f, static_cast<float>(ae->getDoubleAttribute("lfoRate", 1.0)));
                al.lfoDepth = juce::jlimit(0.0f, 1.0f, static_cast<float>(ae->getDoubleAttribute("lfoDepth", 0.25)));
                al.lfoPhase = juce::jlimit(0.0f, 1.0f, static_cast<float>(ae->getDoubleAttribute("lfoPhase", 0.0)));
                for (auto* pe : ae->getChildWithTagNameIterator("PT"))
                {
                    AutomationPoint pt;
                    pt.beat = juce::jlimit(0.0, static_cast<double>(maxTimelineBeats), pe->getDoubleAttribute("b", 0.0));
                    pt.value = juce::jlimit(0.0f, 1.0f, static_cast<float>(pe->getDoubleAttribute("v", 0.0)));
                    al.points.push_back(pt);
                }
                std::sort(al.points.begin(), al.points.end(),
                          [](const AutomationPoint& a, const AutomationPoint& b) { return a.beat < b.beat; });
                loaded.push_back(std::move(al));
            }
        }
        const juce::SpinLock::ScopedLockType scoped(automationLock);
        automationLanes = std::make_shared<const AutomationLaneList>(std::move(loaded));
        nextAutomationId = maxId + 1;
    }
    onLanesChanged = std::move(savedOnLanesChanged);
    if (onLanesChanged)
        onLanesChanged();
    dirty.store(false);
    if (onAutomationChanged)
        onAutomationChanged();
    return true;
}

double StudioEngine::getArrangementEndBeat() const
{
    const juce::ScopedLock scoped(lanesLock);
    int maxBeat = 0;
    for (const auto& lane : lanes)
    {
        if (lane == nullptr)
            continue;
        if (auto clips = lane->getClips())
            for (const auto& clip : *clips)
                maxBeat = juce::jmax(maxBeat, clip.endBeat());
    }
    return static_cast<double>(maxBeat);
}

namespace
{
float oggQualityFromBitrate(int kbps)
{
    // Map 64..500 kbps to JUCE OggVorbisAudioFormat quality index [0.0, 1.0].
    const int clamped = juce::jlimit(64, 500, kbps);
    return static_cast<float>(clamped - 64) / static_cast<float>(500 - 64);
}
juce::String bakeExtensionForFormat(BakeFormat fmt)
{
    switch (fmt)
    {
        case BakeFormat::wav16:
        case BakeFormat::wav24:
        case BakeFormat::wav32f: return ".wav";
        case BakeFormat::aiff16:
        case BakeFormat::aiff24: return ".aiff";
        case BakeFormat::flac16:
        case BakeFormat::flac24: return ".flac";
        case BakeFormat::ogg:    return ".ogg";
    }
    return ".wav";
}

bool writeBakedBufferToFile(juce::AudioBuffer<float>& rendered,
                            double targetRate,
                            double totalSeconds,
                            const BakeOptions& options,
                            const juce::File& outputFile,
                            const juce::String& titleOverride,
                            BakeResult& result)
{
    float* chPtrs[2] = { rendered.getWritePointer(0), rendered.getWritePointer(1) };
    const juce::int64 frames64 = rendered.getNumSamples();

    if (options.loudnessPreset != loudness::Preset::raw)
    {
        const double targetLufs = loudness::targetLufsForPreset(options.loudnessPreset);
        result.measuredLufs = loudness::normalizeToLufs(
            chPtrs, 2, frames64, targetRate, targetLufs, loudness::kPeakCeilingLinear);
    }
    else
    {
        result.measuredLufs = loudness::measureIntegratedLufs(
            const_cast<const float* const*>(chPtrs), 2, frames64, targetRate);
    }

    result.peakDbfs = loudness::linearToDbfs(
        loudness::measurePeakLinear(const_cast<const float* const*>(chPtrs), 2, frames64));
    result.durationSeconds = totalSeconds;
    result.totalFrames = frames64;

    // 16-bit integer formats receive TPDF dither.
    const bool is16Bit = (options.format == BakeFormat::wav16
                       || options.format == BakeFormat::aiff16
                       || options.format == BakeFormat::flac16);
    if (is16Bit)
        loudness::applyTpdfDither16Bit(chPtrs, 2, frames64);

    // Pick JUCE AudioFormat + bit depth / quality + metadata tags.
    std::unique_ptr<juce::AudioFormat> format;
    int bitsPerSample = 24;
    int qualityOptionIndex = 0;
    juce::StringPairArray metadata;
    const juce::String effectiveTitle = titleOverride.isNotEmpty() ? titleOverride : options.title;

    auto setVorbisTags = [&]()
    {
        if (effectiveTitle.isNotEmpty())  metadata.set("TITLE",   effectiveTitle);
        if (options.artist.isNotEmpty())  metadata.set("ARTIST",  options.artist);
        if (options.album.isNotEmpty())   metadata.set("ALBUM",   options.album);
        if (options.genre.isNotEmpty())   metadata.set("GENRE",   options.genre);
        if (options.year.isNotEmpty())    metadata.set("DATE",    options.year);
        if (options.comment.isNotEmpty()) metadata.set("COMMENT", options.comment);
    };

    switch (options.format)
    {
        case BakeFormat::wav16:
        case BakeFormat::wav24:
        case BakeFormat::wav32f:
            format = std::make_unique<juce::WavAudioFormat>();
            bitsPerSample = (options.format == BakeFormat::wav16) ? 16
                          : (options.format == BakeFormat::wav24) ? 24 : 32;
            if (effectiveTitle.isNotEmpty())  metadata.set("INAM", effectiveTitle);
            if (options.artist.isNotEmpty())  metadata.set("IART", options.artist);
            if (options.album.isNotEmpty())   metadata.set("IPRD", options.album);
            if (options.genre.isNotEmpty())   metadata.set("IGNR", options.genre);
            if (options.year.isNotEmpty())    metadata.set("ICRD", options.year);
            if (options.comment.isNotEmpty()) metadata.set("ICMT", options.comment);
            break;

        case BakeFormat::aiff16:
        case BakeFormat::aiff24:
            // AIFF holds no tags here.
            format = std::make_unique<juce::AiffAudioFormat>();
            bitsPerSample = (options.format == BakeFormat::aiff16) ? 16 : 24;
            break;

        case BakeFormat::flac16:
        case BakeFormat::flac24:
            format = std::make_unique<juce::FlacAudioFormat>();
            bitsPerSample = (options.format == BakeFormat::flac16) ? 16 : 24;
            setVorbisTags();
            break;

        case BakeFormat::ogg:
        {
            auto ogg = std::make_unique<juce::OggVorbisAudioFormat>();
            bitsPerSample = 32;
            const auto qOptions = ogg->getQualityOptions();
            const float normQ = oggQualityFromBitrate(options.oggBitrateKbps);
            if (qOptions.size() > 1)
                qualityOptionIndex = juce::jlimit(0, qOptions.size() - 1,
                                                  static_cast<int>(std::llround(normQ * (qOptions.size() - 1))));
            setVorbisTags();
            format = std::move(ogg);
            break;
        }
    }

    if (format == nullptr)
    {
        result.error = "Selected audio format is unavailable.";
        return false;
    }

    outputFile.getParentDirectory().createDirectory();
    if (outputFile.existsAsFile())
        outputFile.deleteFile();

    std::unique_ptr<juce::FileOutputStream> outStream(outputFile.createOutputStream());
    if (outStream == nullptr || !outStream->openedOk())
    {
        result.error = "Could not open output file for writing: " + outputFile.getFileName();
        return false;
    }

    std::unique_ptr<juce::AudioFormatWriter> writer(
        format->createWriterFor(outStream.get(), targetRate, 2, bitsPerSample, metadata, qualityOptionIndex));
    if (writer == nullptr)
    {
        result.error = "Could not create audio writer for the selected format.";
        return false;
    }
    outStream.release(); // writer now owns the stream

    if (!writer->writeFromAudioSampleBuffer(rendered, 0, rendered.getNumSamples()))
    {
        result.error = "Failed while writing audio samples to file: " + outputFile.getFileName();
        return false;
    }

    return true;
}
} // namespace

BakeResult StudioEngine::bakeArrangement(const BakeOptions& options, const juce::File& outputFile,
                                         std::function<void(float)> onProgress)
{
    BakeResult result;
    if (outputFile == juce::File())
    {
        result.error = "No output file selected.";
        return result;
    }

    const double bpm = juce::jlimit(20.0, 300.0, getTempo());
    const double endBeat = getArrangementEndBeat();
    if (endBeat <= 0.0)
    {
        result.error = "The arrangement has no cells to export.";
        return result;
    }

    const double targetRate = juce::jlimit(8000.0, 192000.0, options.sampleRate);
    const double tailSeconds = juce::jlimit(0.0, 60.0, options.tailSeconds);
    const double clipSeconds = endBeat * (60.0 / bpm);
    const double totalSeconds = clipSeconds + tailSeconds;
    const auto totalFrames = static_cast<juce::int64>(std::llround(totalSeconds * targetRate));
    if (totalFrames <= 0)
    {
        result.error = "Invalid render duration.";
        return result;
    }

    // Stop live transport before rendering offline.
    stop();

    const int renderBlock = 1024;
    juce::AudioBuffer<float> rendered;
    rendered.setSize(2, static_cast<int>(totalFrames), false, true, false);
    rendered.clear();

    const double prevSampleRate = sampleRate;
    const int prevMaxChunk = maxChunk;
    const double prevPosition = position.load();

    {
        const juce::ScopedLock scoped(lanesLock);

        sampleRate = targetRate;
        maxChunk = juce::jmax(prevMaxChunk, renderBlock);
        masterBuffer.setSize(2, maxChunk, false, true, false);
        masterRack.prepare(sampleRate, maxChunk);
        for (auto& lane : lanes)
            if (lane != nullptr)
                prepareLane(*lane);

        const double beatsPerSample = bpm / 60.0 / sampleRate;
        const float mGain = juce::jlimit(0.0f, 2.0f, masterGain.load());

        double beat = 0.0;
        juce::int64 done = 0;

        while (done < totalFrames)
        {
            const int count = static_cast<int>(std::min<juce::int64>(renderBlock, totalFrames - done));
            float* outPtrs[2] = { rendered.getWritePointer(0) + done,
                                  rendered.getWritePointer(1) + done };

            // Keep playing state active through the end beat, then let tails ring out.
            const bool active = (beat < endBeat);
            renderChunk(outPtrs, 2, 0, count, beat, bpm, active);

            if (options.includeMasterFx)
            {
                juce::AudioBuffer<float> slice(outPtrs, 2, count);
                masterRack.process(slice);
            }
            if (masterMono.load())
            {
                for (int s = 0; s < count; ++s)
                {
                    const float m = (outPtrs[0][s] + outPtrs[1][s]) * 0.5f;
                    outPtrs[0][s] = m;
                    outPtrs[1][s] = m;
                }
            }

            if (std::abs(mGain - 1.0f) > 1.0e-5f)
            {
                juce::FloatVectorOperations::multiply(outPtrs[0], mGain, count);
                juce::FloatVectorOperations::multiply(outPtrs[1], mGain, count);
            }

            beat += beatsPerSample * count;
            done += count;

            if (onProgress != nullptr && (done % (renderBlock * 8) == 0 || done == totalFrames))
                onProgress(static_cast<float>(done) / static_cast<float>(totalFrames) * 0.8f);
        }

        // Restore live audio device preparation.
        sampleRate = prevSampleRate;
        maxChunk = prevMaxChunk;
        if (sampleRate > 0.0 && maxChunk > 0)
        {
            masterBuffer.setSize(2, maxChunk, false, true, false);
            masterRack.prepare(sampleRate, maxChunk);
            for (auto& lane : lanes)
                if (lane != nullptr)
                    prepareLane(*lane);
        }
    }

    position.store(prevPosition);
    pendingPosition.store(-1.0);

    if (onProgress != nullptr)
        onProgress(0.9f);

    if (!writeBakedBufferToFile(rendered, targetRate, totalSeconds, options, outputFile, {}, result))
        return result;

    if (onProgress != nullptr)
        onProgress(1.0f);

    result.ok = true;
    result.exportedCount = 1;
    result.outputDirectory = outputFile.getParentDirectory();
    return result;
}

BakeResult StudioEngine::bakeLanes(const std::vector<int>& laneIndices,
                                   const BakeOptions& options,
                                   const juce::File& outputDir,
                                   const juce::String& filePrefix,
                                   std::function<void(float, const juce::String&)> onProgress)
{
    BakeResult result;
    if (outputDir == juce::File())
    {
        result.error = "No output folder selected.";
        return result;
    }

    std::vector<int> validIndices;
    validIndices.reserve(laneIndices.size());
    {
        const juce::ScopedLock scoped(lanesLock);
        for (int idx : laneIndices)
        {
            if (idx >= 0 && idx < static_cast<int>(lanes.size()) && lanes[static_cast<size_t>(idx)] != nullptr)
            {
                if (std::find(validIndices.begin(), validIndices.end(), idx) == validIndices.end())
                    validIndices.push_back(idx);
            }
        }
    }

    if (validIndices.empty())
    {
        result.error = "No lanes selected to export.";
        return result;
    }

    const double bpm = juce::jlimit(20.0, 300.0, getTempo());
    const double endBeat = getArrangementEndBeat();
    if (endBeat <= 0.0)
    {
        result.error = "The arrangement has no cells to export.";
        return result;
    }

    const double targetRate = juce::jlimit(8000.0, 192000.0, options.sampleRate);
    const double tailSeconds = juce::jlimit(0.0, 60.0, options.tailSeconds);
    const double clipSeconds = endBeat * (60.0 / bpm);
    const double totalSeconds = clipSeconds + tailSeconds;
    const auto totalFrames = static_cast<juce::int64>(std::llround(totalSeconds * targetRate));
    if (totalFrames <= 0)
    {
        result.error = "Invalid render duration.";
        return result;
    }

    outputDir.createDirectory();
    if (!outputDir.isDirectory())
    {
        result.error = "Could not create output folder.";
        return result;
    }

    // Stop live transport before rendering offline.
    stop();

    const int renderBlock = 1024;
    juce::AudioBuffer<float> rendered;
    rendered.setSize(2, static_cast<int>(totalFrames), false, true, false);

    const double prevSampleRate = sampleRate;
    const int prevMaxChunk = maxChunk;
    const double prevPosition = position.load();
    const juce::String ext = bakeExtensionForFormat(options.format);
    const juce::String safePrefix = filePrefix.trim().isNotEmpty()
        ? (juce::File::createLegalFileName(filePrefix.trim()) + "_")
        : juce::String();

    const int totalLanesToExport = static_cast<int>(validIndices.size());
    int exportedCount = 0;
    double maxPeakDbfs = -std::numeric_limits<double>::infinity();
    juce::String errorMsg;

    {
        const juce::ScopedLock scoped(lanesLock);

        std::vector<std::pair<bool, bool>> savedMuteSolo;
        savedMuteSolo.reserve(lanes.size());
        for (auto& lane : lanes)
        {
            if (lane != nullptr)
                savedMuteSolo.push_back({ lane->mute.load(), lane->solo.load() });
            else
                savedMuteSolo.push_back({ false, false });
        }

        sampleRate = targetRate;
        maxChunk = juce::jmax(prevMaxChunk, renderBlock);
        masterBuffer.setSize(2, maxChunk, false, true, false);
        masterRack.prepare(sampleRate, maxChunk);
        for (auto& lane : lanes)
            if (lane != nullptr)
                prepareLane(*lane);

        const double beatsPerSample = bpm / 60.0 / sampleRate;
        const float mGain = juce::jlimit(0.0f, 2.0f, masterGain.load());

        for (int li = 0; li < totalLanesToExport; ++li)
        {
            const int targetLaneIdx = validIndices[static_cast<size_t>(li)];
            if (targetLaneIdx < 0 || targetLaneIdx >= static_cast<int>(lanes.size())
                || lanes[static_cast<size_t>(targetLaneIdx)] == nullptr)
                continue;

            const juce::String rawName = lanes[static_cast<size_t>(targetLaneIdx)]->name;
            const juce::String laneName = rawName.trim().isNotEmpty() ? rawName.trim() : ("Lane " + juce::String(targetLaneIdx + 1));
            const juce::String safeLaneName = juce::File::createLegalFileName(laneName).replaceCharacter(' ', '_');
            const juce::String stemTitle = options.title.isNotEmpty()
                ? (options.title + " - " + laneName)
                : laneName;
            const juce::String fileBase = safePrefix
                + juce::String(targetLaneIdx + 1).paddedLeft('0', 2)
                + "_" + safeLaneName;
            const juce::File outFile = outputDir.getChildFile(fileBase + ext);

            if (onProgress != nullptr)
                onProgress(static_cast<float>(li) / static_cast<float>(totalLanesToExport), laneName);

            for (size_t i = 0; i < lanes.size(); ++i)
            {
                if (lanes[i] != nullptr)
                {
                    lanes[i]->mute.store(static_cast<int>(i) != targetLaneIdx);
                    lanes[i]->solo.store(static_cast<int>(i) == targetLaneIdx);
                }
            }

            rendered.clear();
            double beat = 0.0;
            juce::int64 done = 0;

            while (done < totalFrames)
            {
                const int count = static_cast<int>(std::min<juce::int64>(renderBlock, totalFrames - done));
                float* outPtrs[2] = { rendered.getWritePointer(0) + done,
                                      rendered.getWritePointer(1) + done };

                const bool active = (beat < endBeat);
                renderChunk(outPtrs, 2, 0, count, beat, bpm, active);

                if (options.includeMasterFx)
                {
                    juce::AudioBuffer<float> slice(outPtrs, 2, count);
                    masterRack.process(slice);
                }
                if (masterMono.load())
                {
                    for (int s = 0; s < count; ++s)
                    {
                        const float m = (outPtrs[0][s] + outPtrs[1][s]) * 0.5f;
                        outPtrs[0][s] = m;
                        outPtrs[1][s] = m;
                    }
                }

                if (std::abs(mGain - 1.0f) > 1.0e-5f)
                {
                    juce::FloatVectorOperations::multiply(outPtrs[0], mGain, count);
                    juce::FloatVectorOperations::multiply(outPtrs[1], mGain, count);
                }

                beat += beatsPerSample * count;
                done += count;
            }

            BakeResult laneResult;
            if (!writeBakedBufferToFile(rendered, targetRate, totalSeconds, options, outFile, stemTitle, laneResult))
            {
                errorMsg = laneResult.error;
                break;
            }

            result.measuredLufs = laneResult.measuredLufs;
            if (laneResult.peakDbfs > maxPeakDbfs)
                maxPeakDbfs = laneResult.peakDbfs;
            ++exportedCount;
        }

        // Restore original mute/solo states.
        for (size_t i = 0; i < lanes.size() && i < savedMuteSolo.size(); ++i)
        {
            if (lanes[i] != nullptr)
            {
                lanes[i]->mute.store(savedMuteSolo[i].first);
                lanes[i]->solo.store(savedMuteSolo[i].second);
            }
        }

        // Restore live audio device preparation.
        sampleRate = prevSampleRate;
        maxChunk = prevMaxChunk;
        if (sampleRate > 0.0 && maxChunk > 0)
        {
            masterBuffer.setSize(2, maxChunk, false, true, false);
            masterRack.prepare(sampleRate, maxChunk);
            for (auto& lane : lanes)
                if (lane != nullptr)
                    prepareLane(*lane);
        }
    }

    position.store(prevPosition);
    pendingPosition.store(-1.0);

    if (errorMsg.isNotEmpty())
    {
        result.error = errorMsg;
        result.exportedCount = exportedCount;
        return result;
    }

    if (onProgress != nullptr)
        onProgress(1.0f, {});

    result.ok = (exportedCount > 0);
    result.exportedCount = exportedCount;
    result.peakDbfs = maxPeakDbfs;
    result.durationSeconds = totalSeconds;
    result.totalFrames = totalFrames;
    result.outputDirectory = outputDir;
    return result;
}

std::vector<AutomationParamDesc> StudioEngine::listAutomatableParameters() const
{
    std::vector<AutomationParamDesc> out;

    AutomationParamDesc mg;
    mg.kind = AutomationParamKind::masterGain;
    mg.laneIndex = -1;
    mg.label = "Master: Gain";
    out.push_back(std::move(mg));

    AutomationParamDesc mb;
    mb.kind = AutomationParamKind::masterBpm;
    mb.laneIndex = -1;
    mb.label = "Master: BPM";
    out.push_back(std::move(mb));

    const int masterSlots = masterRack.getNumSlots();
    for (int s = 0; s < masterSlots; ++s)
    {
        const auto pName = masterRack.getPluginName(s);
        const int numParams = juce::jmin(64, masterRack.getNumPluginParams(s));
        for (int p = 0; p < numParams; ++p)
        {
            AutomationParamDesc desc;
            desc.kind = AutomationParamKind::pluginParam;
            desc.laneIndex = -1;
            desc.pluginSlot = s;
            desc.pluginParamIndex = p;
            desc.label = "Master [" + pName + "]: " + masterRack.getPluginParamName(s, p);
            out.push_back(std::move(desc));
        }
    }

    const juce::ScopedLock scoped(lanesLock);
    for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
    {
        const auto* lane = lanes[static_cast<size_t>(i)].get();
        if (lane == nullptr)
            continue;
        const auto lname = lane->name.isNotEmpty() ? lane->name : ("Lane " + juce::String(i + 1));

        for (auto kind : { AutomationParamKind::laneGain, AutomationParamKind::lanePan, AutomationParamKind::laneMute })
        {
            AutomationParamDesc desc;
            desc.kind = kind;
            desc.laneIndex = i;
            desc.label = lname + (kind == AutomationParamKind::laneGain ? ": Gain"
                                : (kind == AutomationParamKind::lanePan ? ": Pan" : ": Mute"));
            out.push_back(std::move(desc));
        }

        if (lane->type == LaneType::tracker && lane->processor != nullptr)
        {
            AutomationParamDesc desc;
            desc.kind = AutomationParamKind::trackerIteration;
            desc.laneIndex = i;
            desc.label = lname + ": Cell Iteration";
            out.push_back(std::move(desc));
        }

        const int slots = lane->fxRack.getNumSlots();
        for (int s = 0; s < slots; ++s)
        {
            const auto pName = lane->fxRack.getPluginName(s);
            const int numParams = juce::jmin(64, lane->fxRack.getNumPluginParams(s));
            for (int p = 0; p < numParams; ++p)
            {
                AutomationParamDesc desc;
                desc.kind = AutomationParamKind::pluginParam;
                desc.laneIndex = i;
                desc.pluginSlot = s;
                desc.pluginParamIndex = p;
                desc.label = lname + " [" + pName + "]: " + lane->fxRack.getPluginParamName(s, p);
                out.push_back(std::move(desc));
            }
        }
    }
    return out;
}

std::shared_ptr<const AutomationLaneList> StudioEngine::getAutomationLanes() const
{
    const juce::SpinLock::ScopedLockType scoped(automationLock);
    return automationLanes;
}

int StudioEngine::addAutomationLane(const AutomationParamDesc& target)
{
    int createdId = -1;
    {
        const juce::SpinLock::ScopedLockType scoped(automationLock);
        auto copy = automationLanes != nullptr ? *automationLanes : AutomationLaneList {};
        for (const auto& existing : copy)
        {
            if (existing.target.matches(target))
                return existing.id;
        }
        AutomationLane al;
        al.id = nextAutomationId++;
        al.target = target;
        al.enabled = true;
        al.armed = true;
        createdId = al.id;
        copy.push_back(std::move(al));
        automationLanes = std::make_shared<const AutomationLaneList>(std::move(copy));
    }
    if (onAutomationChanged)
        onAutomationChanged();
    return createdId;
}

void StudioEngine::removeAutomationLane(int autoId)
{
    {
        const juce::SpinLock::ScopedLockType scoped(automationLock);
        if (automationLanes == nullptr)
            return;
        auto copy = *automationLanes;
        copy.erase(std::remove_if(copy.begin(), copy.end(),
                                  [autoId](const AutomationLane& l) { return l.id == autoId; }),
                   copy.end());
        automationLanes = std::make_shared<const AutomationLaneList>(std::move(copy));
    }
    if (onAutomationChanged)
        onAutomationChanged();
}

void StudioEngine::clearAutomationLanePoints(int autoId)
{
    {
        const juce::SpinLock::ScopedLockType scoped(automationLock);
        if (automationLanes == nullptr)
            return;
        auto copy = *automationLanes;
        for (auto& al : copy)
            if (al.id == autoId)
                al.points.clear();
        automationLanes = std::make_shared<const AutomationLaneList>(std::move(copy));
    }
    if (onAutomationChanged)
        onAutomationChanged();
}

void StudioEngine::clearAllAutomationLanes()
{
    {
        const juce::SpinLock::ScopedLockType scoped(automationLock);
        automationLanes = std::make_shared<const AutomationLaneList>();
    }
    dirty.store(true);
    if (onAutomationChanged)
        onAutomationChanged();
}

void StudioEngine::setAutomationLaneEnabled(int autoId, bool enabled)
{
    {
        const juce::SpinLock::ScopedLockType scoped(automationLock);
        if (automationLanes == nullptr)
            return;
        auto copy = *automationLanes;
        for (auto& al : copy)
            if (al.id == autoId)
                al.enabled = enabled;
        automationLanes = std::make_shared<const AutomationLaneList>(std::move(copy));
    }
    if (onAutomationChanged)
        onAutomationChanged();
}

void StudioEngine::setAutomationLaneArmed(int autoId, bool armed)
{
    {
        const juce::SpinLock::ScopedLockType scoped(automationLock);
        if (automationLanes == nullptr)
            return;
        auto copy = *automationLanes;
        for (auto& al : copy)
        {
            if (al.id == autoId)
            {
                if (armed && !al.armed)
                    al.lfoCenter = juce::jlimit(0.0f, 1.0f, readAutomationTargetValue(al.target));
                al.armed = armed;
            }
        }
        automationLanes = std::make_shared<const AutomationLaneList>(std::move(copy));
    }
    if (onAutomationChanged)
        onAutomationChanged();
}

void StudioEngine::setAutomationLaneLfo(int autoId, bool enabled, int shape, float rateBeats, float depth, float phase, bool hostSync, float rateHz)
{
    {
        const juce::SpinLock::ScopedLockType scoped(automationLock);
        if (automationLanes == nullptr)
            return;
        auto copy = *automationLanes;
        for (auto& al : copy)
        {
            if (al.id == autoId)
            {
                if (enabled && !al.lfoEnabled)
                    al.lfoCenter = juce::jlimit(0.0f, 1.0f, readAutomationTargetValue(al.target));
                al.lfoEnabled = enabled;
                al.lfoHostSync = hostSync;
                al.lfoRateHz = juce::jlimit(0.05f, 20.0f, rateHz);
                al.lfoShape = juce::jlimit(0, 4, shape);
                al.lfoRateBeats = juce::jlimit(0.0625f, 16.0f, rateBeats);
                al.lfoDepth = juce::jlimit(0.0f, 1.0f, depth);
                al.lfoPhase = juce::jlimit(0.0f, 1.0f, phase);
                break;
            }
        }
        automationLanes = std::make_shared<const AutomationLaneList>(std::move(copy));
    }
    dirty.store(true);
    if (onAutomationChanged)
        onAutomationChanged();
}

void StudioEngine::setAutomationLanePoints(int autoId, std::vector<AutomationPoint> points)
{
    dirty.store(true);
    std::sort(points.begin(), points.end(),
              [](const AutomationPoint& a, const AutomationPoint& b) { return a.beat < b.beat; });
    {
        const juce::SpinLock::ScopedLockType scoped(automationLock);
        if (automationLanes == nullptr)
            return;
        auto copy = *automationLanes;
        for (auto& al : copy)
        {
            if (al.id == autoId)
            {
                al.points = std::move(points);
                break;
            }
        }
        automationLanes = std::make_shared<const AutomationLaneList>(std::move(copy));
    }
    if (onAutomationChanged)
        onAutomationChanged();
}

float StudioEngine::readAutomationTargetValue(const AutomationParamDesc& target) const
{
    switch (target.kind)
    {
        case AutomationParamKind::masterGain:
            return juce::jlimit(0.0f, 1.0f, masterGain.load() * 0.5f);
        case AutomationParamKind::masterBpm:
            return static_cast<float>(juce::jlimit(0.0, 1.0, (tempo.load() - 20.0) / 280.0));
        case AutomationParamKind::laneGain:
            if (auto* l = getLane(target.laneIndex))
                return juce::jlimit(0.0f, 1.0f, l->gain.load() * 0.5f);
            return 0.5f;
        case AutomationParamKind::lanePan:
            if (auto* l = getLane(target.laneIndex))
                return juce::jlimit(0.0f, 1.0f, (l->pan.load() + 1.0f) * 0.5f);
            return 0.5f;
        case AutomationParamKind::laneMute:
            if (auto* l = getLane(target.laneIndex))
                return l->mute.load() ? 1.0f : 0.0f;
            return 0.0f;
        case AutomationParamKind::pluginParam:
            if (target.laneIndex == -1)
                return masterRack.getPluginParamValue(target.pluginSlot, target.pluginParamIndex);
            if (auto* l = getLane(target.laneIndex))
                return l->fxRack.getPluginParamValue(target.pluginSlot, target.pluginParamIndex);
            return 0.0f;
        case AutomationParamKind::trackerIteration:
            if (auto* l = getLane(target.laneIndex))
                if (l->processor != nullptr)
                    return juce::jlimit(0.0f, 1.0f, static_cast<float>(l->processor->getPlayingIteration() + 1) / 4.0f);
            return 0.0f;
    }
    return 0.0f;
}

void StudioEngine::recordAutomationTick()
{
    if (!playing.load() || !autoRecordOnly.load())
        return;

    const double beat = juce::jlimit(0.0, static_cast<double>(maxTimelineBeats), position.load());
    bool changed = false;

    const juce::SpinLock::ScopedLockType scoped(automationLock);
    if (automationLanes == nullptr)
        return;

    AutomationLaneList copy = *automationLanes;
    for (auto& al : copy)
    {
        if (!al.armed)
            continue;
        float val = readAutomationTargetValue(al.target);
        if (al.lfoEnabled && al.lfoDepth > 0.0f)
        {
            const float mod = evaluateLfo(al.lfoShape, beat, al.lfoRateBeats, al.lfoPhase) * (al.lfoDepth * 0.5f);
            val = juce::jlimit(0.0f, 1.0f, al.lfoCenter + mod);
        }

        auto it = std::lower_bound(al.points.begin(), al.points.end(), beat - 0.04,
                                   [](const AutomationPoint& pt, double b) { return pt.beat < b; });
        if (it != al.points.end() && std::abs(it->beat - beat) <= 0.04)
        {
            if (std::abs(it->value - val) > 0.002f)
            {
                it->value = val;
                changed = true;
            }
        }
        else
        {
            al.points.insert(it, AutomationPoint { beat, val });
            changed = true;
        }
    }

    if (changed)
    {
        automationLanes = std::make_shared<const AutomationLaneList>(std::move(copy));
        dirty.store(true);
    }
}

float StudioEngine::evaluateLfo(int shape, double beat, float rateBeats, float phase)
{
    const double cycles = beat * static_cast<double>(juce::jlimit(0.0625f, 16.0f, rateBeats))
                        + static_cast<double>(phase);
    const double p = cycles - std::floor(cycles);

    switch (shape)
    {
        case 0: // Sine
            return static_cast<float>(std::sin(p * juce::MathConstants<double>::twoPi));
        case 1: // Triangle
            if (p < 0.25) return static_cast<float>(p * 4.0);
            if (p < 0.75) return static_cast<float>(2.0 - p * 4.0);
            return static_cast<float>(p * 4.0 - 4.0);
        case 2: // Sawtooth
            return static_cast<float>(2.0 * p - 1.0);
        case 3: // Square
            return p < 0.5 ? 1.0f : -1.0f;
        case 4: // Random S&H (deterministic per cycle step)
        {
            const auto step = static_cast<int64_t>(std::floor(cycles));
            uint64_t h = static_cast<uint64_t>(step) * 0x9e3779b97f4a7c15ULL;
            h ^= (h >> 30);
            h *= 0xbf58476d1ce4e5b9ULL;
            h ^= (h >> 27);
            h *= 0x94d049bb133111ebULL;
            h ^= (h >> 31);
            return static_cast<float>(static_cast<double>(h & 0xFFFFFFu) / static_cast<double>(0x7FFFFFu) - 1.0);
        }
        default:
            return 0.0f;
    }
}

float StudioEngine::evaluateAutomationWithLfo(const AutomationLane& lane, double beat, float fallback)
{
    return evaluateAutomationWithLfo(lane, beat, beat, fallback);
}

float StudioEngine::evaluateAutomationWithLfo(const AutomationLane& lane, double beat, double freeTimeSec, float fallback)
{
    const float base = evaluateAutomation(lane.points, beat, fallback);
    if (!lane.lfoEnabled || lane.lfoDepth <= 0.0f)
        return base;
    const double lfoPos = lane.lfoHostSync ? beat : freeTimeSec;
    const float lfoRate = lane.lfoHostSync ? lane.lfoRateBeats : lane.lfoRateHz;
    const float mod = evaluateLfo(lane.lfoShape, lfoPos, lfoRate, lane.lfoPhase) * (lane.lfoDepth * 0.5f);
    return juce::jlimit(0.0f, 1.0f, base + mod);
}

float StudioEngine::evaluateAutomation(const std::vector<AutomationPoint>& points, double beat, float fallback)
{
    if (points.empty())
        return fallback;
    if (beat <= points.front().beat)
        return points.front().value;
    if (beat >= points.back().beat)
        return points.back().value;

    auto upper = std::lower_bound(points.begin(), points.end(), beat,
                                  [](const AutomationPoint& pt, double b) { return pt.beat < b; });
    if (upper == points.begin())
        return upper->value;
    const auto& p1 = *upper;
    const auto& p0 = *std::prev(upper);
    const double span = p1.beat - p0.beat;
    if (span <= 1.0e-9)
        return p1.value;
    const float t = static_cast<float>((beat - p0.beat) / span);
    return p0.value + (p1.value - p0.value) * t;
}

void StudioEngine::setLaneMidiInput(int laneIndex, const juce::String& deviceIdentifier)
{
    const juce::ScopedLock scoped(lanesLock);
    if (laneIndex < 0 || laneIndex >= static_cast<int>(lanes.size()))
        return;
    auto* lane = lanes[static_cast<size_t>(laneIndex)].get();
    if (lane == nullptr)
        return;

    if (lane->midiIn != nullptr)
        lane->midiIn->stop();
    lane->midiIn.reset();
    lane->midiInCallback.reset();
    lane->midiInId = {};

    if (deviceIdentifier.isEmpty())
        return;

    lane->midiInCallback = std::make_unique<LaneMidiReceiver>(*lane);
    lane->midiIn = juce::MidiInput::openDevice(deviceIdentifier, lane->midiInCallback.get());
    if (lane->midiIn != nullptr)
    {
        lane->midiInId = deviceIdentifier;
        lane->midiIn->start();
        if (lane->type == LaneType::midi || lane->type == LaneType::vst)
            lane->inputMonitor.store(true);
    }
    else
    {
        lane->midiInCallback.reset();
    }
}

void StudioEngine::setLaneMidiOutput(int laneIndex, const juce::String& deviceIdentifier)
{
    const juce::ScopedLock scoped(lanesLock);
    if (laneIndex < 0 || laneIndex >= static_cast<int>(lanes.size()))
        return;
    auto* lane = lanes[static_cast<size_t>(laneIndex)].get();
    if (lane == nullptr)
        return;

    lane->midiOut.reset();
    lane->midiOutId = {};

    if (deviceIdentifier.isEmpty())
        return;

    lane->midiOut = juce::MidiOutput::openDevice(deviceIdentifier);
    if (lane->midiOut != nullptr)
    {
        lane->midiOutId = deviceIdentifier;
        lane->midiOut->startBackgroundThread();
    }
}

void StudioEngine::setLaneMidiInputChannel(int laneIndex, int channel)
{
    if (auto* lane = getLane(laneIndex))
    {
        lane->midiInChannel.store(juce::jlimit(0, 16, channel));
        dirty.store(true);
    }
}

void StudioEngine::setLaneMidiOutputChannel(int laneIndex, int channel)
{
    if (auto* lane = getLane(laneIndex))
    {
        lane->midiOutChannel.store(juce::jlimit(1, 16, channel));
        dirty.store(true);
    }
}

void StudioEngine::setLaneMidiTarget(int laneIndex, int targetLaneIndex)
{
    if (auto* lane = getLane(laneIndex))
    {
        lane->midiTargetLane.store(targetLaneIndex);
        dirty.store(true);
    }
}

void StudioEngine::setLaneMidiRouteChannel(int laneIndex, int channel)
{
    if (auto* lane = getLane(laneIndex))
    {
        lane->midiRouteChannel.store(juce::jlimit(0, 16, channel));
        dirty.store(true);
    }
}

void StudioEngine::setLaneAudioInput(int laneIndex, int startChannel, bool stereo)
{
    dirty.store(true);
    auto* lane = getLane(laneIndex);
    if (lane == nullptr)
        return;
    lane->audioInputChannel.store(startChannel);
    lane->audioInputStereo.store(stereo);
}

void StudioEngine::setLaneInputMonitor(int laneIndex, bool shouldMonitor)
{
    dirty.store(true);
    auto* lane = getLane(laneIndex);
    if (lane == nullptr)
        return;
    lane->inputMonitor.store(shouldMonitor);
}

int StudioEngine::getAvailableAudioInputChannels() const
{
    const int live = lastKnownInputChannels.load();
    if (live > 0)
        return live;
    if (auto* dev = deviceManager.getCurrentAudioDevice())
        return dev->getInputChannelNames().size();
    return 2; // fallback so In 1 / In 2 / In 1+2 are selectable before audio starts
}

void StudioEngine::setPluginsAlwaysOnTop(bool onTop)
{
    pluginsAlwaysOnTop = onTop;
    masterRack.setEditorsAlwaysOnTop(onTop);
    const juce::ScopedLock scoped(lanesLock);
    for (auto& lane : lanes)
        if (lane != nullptr)
            lane->fxRack.setEditorsAlwaysOnTop(onTop);
}

void StudioEngine::setGlobalKeyHandler(std::function<bool(const juce::KeyPress&)> handler)
{
    globalKeyHandler = std::move(handler);
    masterRack.setGlobalKeyHandler(globalKeyHandler);
    const juce::ScopedLock scoped(lanesLock);
    for (auto& lane : lanes)
        if (lane != nullptr)
            lane->fxRack.setGlobalKeyHandler(globalKeyHandler);
}

int StudioEngine::getClipClipboardSourceLane() const
{
    if (!clipClipboardValid.load()) return -1;
    const juce::SpinLock::ScopedLockType scoped(clipboardLock);
    return clipClipboard.sourceLane;
}

LaneType StudioEngine::getClipClipboardType() const
{
    const juce::SpinLock::ScopedLockType scoped(clipboardLock);
    return clipClipboard.type;
}

bool StudioEngine::areLaneTypesClipboardCompatible(LaneType a, LaneType b)
{
    if (a == b) return true;
    const bool aMidi = (a == LaneType::midi || a == LaneType::vst);
    const bool bMidi = (b == LaneType::midi || b == LaneType::vst);
    return aMidi && bMidi;
}

int StudioEngine::bounceLaneCellsToNewLane(int laneIndex, const std::vector<int>& clipIds)
{
    const double bpm = juce::jlimit(20.0, 300.0, getTempo());
    const double targetRate = sampleRate > 1000.0 ? sampleRate : 44100.0;
    const int safeMaxChunk = maxChunk > 0 ? maxChunk : 512;
    const int renderBlock = juce::jlimit(64, safeMaxChunk, 512);

    int minBeat = 0;
    int maxBeat = 0;
    bool foundAny = false;
    juce::String sourceName;

    std::shared_ptr<const ClipList> savedClips;
    {
        auto* lane = getLane(laneIndex);
        if (lane == nullptr)
            return -1;
        sourceName = lane->name;
        savedClips = lane->getClips();
        if (savedClips == nullptr || savedClips->empty())
            return -1;

        ClipList subset;
        for (const auto& c : *savedClips)
        {
            const bool match = clipIds.empty()
                               || std::find(clipIds.begin(), clipIds.end(), c.id) != clipIds.end();
            if (!match)
                continue;
            if (!foundAny)
            {
                minBeat = c.startBeat;
                maxBeat = c.endBeat();
                foundAny = true;
            }
            else
            {
                minBeat = juce::jmin(minBeat, c.startBeat);
                maxBeat = juce::jmax(maxBeat, c.endBeat());
            }
            subset.push_back(c);
        }
        if (!foundAny || maxBeat <= minBeat)
            return -1;

        if (!clipIds.empty() && subset.size() != savedClips->size())
            lane->setClips(std::move(subset));
    }

    const int lengthBeats = juce::jmax(1, maxBeat - minBeat);
    const double totalSeconds = juce::jlimit(0.05, 120.0, static_cast<double>(lengthBeats) * (60.0 / bpm));
    const auto totalFrames = static_cast<juce::int64>(std::llround(totalSeconds * targetRate));
    if (totalFrames <= 0)
    {
        if (auto* lane = getLane(laneIndex); lane != nullptr && savedClips != nullptr)
            lane->setClips(*savedClips);
        return -1;
    }

    stop();

    auto rendered = std::make_shared<juce::AudioBuffer<float>>();
    rendered->setSize(2, static_cast<int>(totalFrames), false, true, false);
    rendered->clear();

    const double prevPosition = position.load();

    // Zero-reprepare capture: hold lanesLock and render at the already-prepared sampleRate/maxChunk.
    // Never calls prepareToPlay() on live VST3 plugins or resizes live lane buffers.
    {
        const juce::ScopedLock scoped(lanesLock);

        std::vector<std::pair<bool, bool>> savedMuteSolo;
        savedMuteSolo.reserve(lanes.size());
        for (size_t i = 0; i < lanes.size(); ++i)
        {
            if (lanes[i] != nullptr)
            {
                savedMuteSolo.push_back({ lanes[i]->mute.load(), lanes[i]->solo.load() });
                lanes[i]->mute.store(static_cast<int>(i) != laneIndex);
                lanes[i]->solo.store(static_cast<int>(i) == laneIndex);
            }
            else
            {
                savedMuteSolo.push_back({ false, false });
            }
        }

        // Only render if buffers are actually prepared (safety guard)
        bool buffersReady = true;
        for (auto& l : lanes)
            if (l != nullptr && l->buffer.getNumSamples() < renderBlock)
                buffersReady = false;

        if (buffersReady && sampleRate > 1000.0)
        {
            const double beatsPerSample = bpm / 60.0 / sampleRate;
            double beat = static_cast<double>(minBeat);
            juce::int64 done = 0;
            while (done < totalFrames)
            {
                const int count = static_cast<int>(std::min<juce::int64>(renderBlock, totalFrames - done));
                float* outPtrs[2] = { rendered->getWritePointer(0) + done,
                                      rendered->getWritePointer(1) + done };
                renderChunk(outPtrs, 2, 0, count, beat, bpm, true);
                beat += beatsPerSample * count;
                done += count;
            }
        }

        // Restore mute/solo and original clips.
        for (size_t i = 0; i < lanes.size(); ++i)
        {
            if (lanes[i] != nullptr)
            {
                lanes[i]->mute.store(savedMuteSolo[i].first);
                lanes[i]->solo.store(savedMuteSolo[i].second);
            }
        }
        if (laneIndex >= 0 && laneIndex < static_cast<int>(lanes.size())
            && lanes[static_cast<size_t>(laneIndex)] != nullptr && savedClips != nullptr)
        {
            lanes[static_cast<size_t>(laneIndex)]->setClips(*savedClips);
        }
    }
    position.store(prevPosition);

    // Save 24-bit WAV under <appData>/FKStrackerStudio/Bounces/
    auto bounceDir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                         .getChildFile("FKStrackerStudio")
                         .getChildFile("Bounces");
    bounceDir.createDirectory();
    const juce::String safeBase = juce::File::createLegalFileName(sourceName.isNotEmpty() ? sourceName : "Lane");
    const juce::String stamp = juce::Time::getCurrentTime().formatted("%Y%m%d_%H%M%S");
    const juce::File outFile = bounceDir.getNonexistentChildFile(safeBase + "_bounce_" + stamp, ".wav");

    juce::WavAudioFormat wav;
    if (auto stream = std::unique_ptr<juce::FileOutputStream>(outFile.createOutputStream()))
    {
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), targetRate, 2, 24, {}, 0));
        if (writer != nullptr)
        {
            stream.release();
            writer->writeFromAudioSampleBuffer(*rendered, 0, rendered->getNumSamples());
        }
    }

    Lane* dst = addLane(LaneType::audio);
    if (dst == nullptr)
        return -1;

    dst->name = (sourceName.isNotEmpty() ? sourceName : "LANE") + " BOUNCE";
    Clip c;
    c.id = dst->nextClipId++;
    c.startBeat = minBeat;
    c.lengthBeats = lengthBeats;
    c.audioFile = outFile;
    c.audioOffsetSeconds = 0.0;
    c.audioSampleRate = targetRate;
    c.stretchRatio = 1.0f;
    c.audioData = rendered;
    c.syncToTempo = true;
    c.gain = 1.0f;
    dst->setClips(ClipList { std::move(c) });

    dirty.store(true);
    if (onLanesChanged)
        onLanesChanged();
    return getNumLanes() - 1;
}

bool StudioEngine::copySequenceToClipboard(int laneIndex, int slotIndex)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr) return false;
    const auto slot = lane->getSequenceSlot(slotIndex);
    if (slot == nullptr || (!slot->hasContent && slot->midiNotes.empty() && slot->audioData == nullptr)) return false;

    const juce::SpinLock::ScopedLockType scoped(clipboardLock);
    clipClipboard = {};
    clipClipboard.sourceLane = laneIndex;
    clipClipboard.type = lane->type;
    clipClipboard.name = slot->name;
    clipClipboard.pattern = slot->pattern;
    clipClipboard.lengthBeats = slot->lengthBeats > 0.0 ? slot->lengthBeats : 4.0;
    clipClipboard.midiNotes = slot->midiNotes;
    clipClipboard.audioFile = slot->audioFile;
    clipClipboard.audioSampleRate = slot->audioSampleRate;
    clipClipboard.audioData = slot->audioData;
    clipClipboard.syncToTempo = slot->syncToTempo;
    clipClipboard.reverse = slot->reverse;
    clipClipboard.gain = slot->gain;
    clipClipboardValid.store(true);
    return true;
}

bool StudioEngine::pasteClipboardToSequence(int laneIndex, int slotIndex)
{
    if (!clipClipboardValid.load()) return false;
    auto* lane = getLane(laneIndex);
    if (lane == nullptr || slotIndex < 0 || slotIndex >= maxSequenceSlots) return false;

    ClipClipboardData data;
    {
        const juce::SpinLock::ScopedLockType scoped(clipboardLock);
        data = clipClipboard;
    }
    if (!areLaneTypesClipboardCompatible(lane->type, data.type))
        return false;

    pushUndoSnapshot();
    SequenceSlot s;
    s.hasContent = true;
    s.name = data.name.isNotEmpty() ? data.name : ("SEQ " + juce::String(slotIndex + 1));
    s.pattern = data.pattern;
    s.lengthBeats = data.lengthBeats > 0.0 ? data.lengthBeats : 4.0;
    s.midiNotes = data.midiNotes;
    int maxId = 0;
    for (const auto& n : s.midiNotes)
        if (n.id > maxId) maxId = n.id;
    s.nextNoteId = maxId + 1;
    s.audioFile = data.audioFile;
    s.audioSampleRate = data.audioSampleRate;
    s.audioData = data.audioData;
    s.syncToTempo = data.syncToTempo;
    s.reverse = data.reverse;
    s.gain = data.gain;
    setSequenceSlot(laneIndex, slotIndex, std::move(s));
    return true;
}

bool StudioEngine::copyArrangerClipToClipboard(int laneIndex, int clipId)
{
    auto* lane = getLane(laneIndex);
    if (lane == nullptr) return false;
    const auto clips = lane->getClips();
    if (clips == nullptr) return false;
    for (const auto& c : *clips)
    {
        if (c.id == clipId)
        {
            const juce::SpinLock::ScopedLockType scoped(clipboardLock);
            clipClipboard = {};
            clipClipboard.sourceLane = laneIndex;
            clipClipboard.type = lane->type;
            clipClipboard.name = c.audioFile.existsAsFile() ? c.audioFile.getFileNameWithoutExtension() : (lane->name + " CELL");
            clipClipboard.pattern = c.pattern;
            clipClipboard.lengthBeats = c.lengthBeats > 0 ? static_cast<double>(c.lengthBeats) : 4.0;
            clipClipboard.midiNotes = c.midiNotes;
            clipClipboard.audioFile = c.audioFile;
            clipClipboard.audioOffsetSeconds = c.audioOffsetSeconds;
            clipClipboard.audioSampleRate = c.audioSampleRate;
            clipClipboard.stretchRatio = c.stretchRatio;
            clipClipboard.audioData = c.audioData;
            clipClipboard.syncToTempo = c.syncToTempo;
            clipClipboard.reverse = c.reverse;
            clipClipboard.gain = c.gain;
            clipClipboardValid.store(true);
            return true;
        }
    }
    return false;
}

bool StudioEngine::pasteClipboardToArranger(int laneIndex, double startBeat)
{
    if (!clipClipboardValid.load()) return false;
    auto* lane = getLane(laneIndex);
    if (lane == nullptr) return false;

    ClipClipboardData data;
    {
        const juce::SpinLock::ScopedLockType scoped(clipboardLock);
        data = clipClipboard;
    }
    if (!areLaneTypesClipboardCompatible(lane->type, data.type))
        return false;

    pushUndoSnapshot();
    auto copy = lane->getClips() != nullptr ? *lane->getClips() : std::vector<Clip>();
    Clip c;
    c.id = lane->nextClipId++;
    c.startBeat = juce::jmax(0, static_cast<int>(std::round(startBeat)));
    c.lengthBeats = juce::jmax(1, static_cast<int>(std::round(data.lengthBeats)));
    c.pattern = data.pattern;
    c.midiNotes = data.midiNotes;
    int maxId = 0;
    for (const auto& n : c.midiNotes)
        if (n.id > maxId) maxId = n.id;
    c.nextNoteId = maxId + 1;
    c.audioFile = data.audioFile;
    c.audioOffsetSeconds = data.audioOffsetSeconds;
    c.audioSampleRate = data.audioSampleRate;
    c.stretchRatio = data.stretchRatio;
    c.audioData = data.audioData;
    c.syncToTempo = data.syncToTempo;
    c.reverse = data.reverse;
    c.gain = data.gain;
    copy.push_back(std::move(c));
    lane->setClips(std::move(copy));
    dirty.store(true);
    if (onLanesChanged)
        onLanesChanged();
    return true;
}

}
