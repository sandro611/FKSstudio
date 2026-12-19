#include "StudioEngine.h"

namespace studio
{
//  ---- Lane -------------------------------------------------------------------------------------

Lane::Lane()
{
    processor = std::make_unique<FrankensteinAudioProcessor>();
    processor->setPlayHead(&playHead);
    clips = std::make_shared<const ClipList>();

    // The arranger is the host here: the lane follows its transport.
    if (auto* sync = processor->parameters.getParameter("hostSync"))
        sync->setValueNotifyingHost(1.0f);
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

//  ---- Engine -----------------------------------------------------------------------------------

StudioEngine::StudioEngine()
{
    loadSettings();
    deviceManager.addChangeListener(this);
    deviceManager.addAudioCallback(this);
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

    const juce::ScopedLock scoped(lanesLock);
    lanes.clear();
}

juce::File StudioEngine::settingsFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
             .getChildFile("FKStracker")
             .getChildFile("studio-settings.xml");
}

void StudioEngine::loadSettings()
{
    std::unique_ptr<juce::XmlElement> xml;
    const auto file = settingsFile();
    if (file.existsAsFile())
        xml = juce::XmlDocument::parse(file);

    const juce::XmlElement* audio = xml != nullptr ? xml->getChildByName("AUDIO") : nullptr;
    deviceManager.initialise(0, 2, audio, true);
    settingsLoaded = true;

    if (xml != nullptr)
    {
        setClockInput(xml->getStringAttribute("clockIn"));
        setClockOutput(xml->getStringAttribute("clockOut"));
    }
}

void StudioEngine::saveSettings() const
{
    if (!settingsLoaded)
        return;

    juce::XmlElement root("STUDIO");
    if (auto audio = deviceManager.createStateXml())
        root.addChildElement(audio.release());
    root.setAttribute("clockIn", clockInId);
    root.setAttribute("clockOut", clockOutId);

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
    lane.processor->setRateAndBufferSizeDetails(sampleRate, maxChunk);
    lane.processor->prepareToPlay(sampleRate, maxChunk);
    lane.buffer.setSize(juce::jmax(2, lane.processor->getTotalNumOutputChannels()), maxChunk, false, true, false);
}

Lane* StudioEngine::addLane()
{
    Lane* added = nullptr;
    {
        const juce::ScopedLock scoped(lanesLock);
        if (static_cast<int>(lanes.size()) >= maxLanes)
            return nullptr;
        auto lane = std::make_unique<Lane>();
        lane->name = "LANE " + juce::String(lanes.size() + 1);
        prepareLane(*lane);
        added = lane.get();
        lanes.push_back(std::move(lane));
    }
    if (onLanesChanged)
        onLanesChanged();
    return added;
}

void StudioEngine::removeLane(int index)
{
    {
        const juce::ScopedLock scoped(lanesLock);
        if (index < 0 || index >= static_cast<int>(lanes.size()))
            return;
        lanes.erase(lanes.begin() + index);
    }
    if (onLanesChanged)
        onLanesChanged();
}

//  ---- Transport --------------------------------------------------------------------------------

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
            if (lane == nullptr || lane->processor == nullptr ||
                lane->buffer.getNumChannels() < 2 || lane->buffer.getNumSamples() < maxChunk)
                return;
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
    playing.store(false);
}

void StudioEngine::setPositionBeats(double beats)
{
    beats = juce::jlimit(0.0, static_cast<double>(timelineBeats), beats);
    pendingPosition.store(beats);
    if (!playing.load())
        position.store(beats);
}

double StudioEngine::getTempo() const
{
    if (followingClock.load() && externalTempo.load() > 0.0)
        return externalTempo.load();
    return tempo.load();
}

void StudioEngine::setTempo(double bpm)
{
    tempo.store(juce::jlimit(20.0, 300.0, bpm));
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
    maxChunk = juce::jmax(4096, device->getCurrentBufferSizeSamples());
    for (auto& lane : lanes)
        prepareLane(*lane);
}

void StudioEngine::audioDeviceStopped()
{
    const juce::ScopedLock scoped(lanesLock);
    for (auto& lane : lanes)
        lane->processor->releaseResources();
    sampleRate = 0.0;
}

void StudioEngine::audioDeviceIOCallbackWithContext(const float* const*, int, float* const* out, int numOut,
                                                    int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    if (numSamples <= 0 || numOut <= 0 || out == nullptr)
        return;
    for (int channel = 0; channel < numOut; ++channel)
        if (out[channel] != nullptr)
            juce::FloatVectorOperations::clear(out[channel], numSamples);
        else
            return;

    const juce::ScopedTryLock scoped(lanesLock);
    if (!scoped.isLocked() || sampleRate <= 0.0 || maxChunk <= 0)
        return;

    const auto bpm = getTempo();
    const auto beatsPerSample = bpm / 60.0 / sampleRate;

    auto beat = position.load();
    const auto jump = pendingPosition.exchange(-1.0);
    if (jump >= 0.0)
        beat = jump;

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

    // 24 clock ticks per quarter note while running.
    if (isPlaying && clockOut != nullptr && !followingClock.load())
    {
        const auto firstTick = static_cast<long long>(std::ceil(beat * 24.0 - 1.0e-9));
        const auto endBeat = beat + beatsPerSample * numSamples;
        for (auto tick = firstTick; static_cast<double>(tick) < endBeat * 24.0 - 1.0e-9; ++tick)
        {
            const auto offset = static_cast<int>((static_cast<double>(tick) / 24.0 - beat) / beatsPerSample);
            clockBuffer.addEvent(juce::MidiMessage::midiClock(), juce::jlimit(0, numSamples - 1, offset));
        }
    }

    if (clockOut != nullptr && !clockBuffer.isEmpty())
        clockOut->sendBlockOfMessages(clockBuffer, juce::Time::getMillisecondCounterHiRes() + 3.0, sampleRate);

    int done = 0;
    while (done < numSamples)
    {
        const auto count = juce::jmin(maxChunk, numSamples - done);
        renderChunk(out, numOut, done, count, beat, bpm, isPlaying);
        if (isPlaying)
            beat += beatsPerSample * count;
        done += count;
    }

    position.store(beat);
}

void StudioEngine::renderChunk(float* const* out, int numOut, int offset, int count, double startBeat, double bpm,
                               bool isPlaying)
{
    const auto beatsPerSample = bpm / 60.0 / sampleRate;

    bool anySolo = false;
    for (auto& lane : lanes)
        anySolo = anySolo || lane->solo.load();

    for (auto& lane : lanes)
    {
        if (lane == nullptr || lane->processor == nullptr)
            continue;
        const auto clips = lane->getClips();
        if (clips == nullptr)
            continue;
        const auto audible = !lane->mute.load() && (!anySolo || lane->solo.load());
        const auto channels = lane->buffer.getNumChannels();
        const bool hasAnyClips = !clips->empty();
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

            auto segment = count - done;
            if (isPlaying && boundary < std::numeric_limits<double>::max())
                segment = juce::jlimit(1, segment, static_cast<int>(std::ceil((boundary - beat) / beatsPerSample - 1.0e-9)));

            lane->processor->setArrangerPattern(active != nullptr ? active->pattern : -1);

            auto& info = lane->playHead.info;
            const bool lanePlaying = isPlaying && (active != nullptr || !hasAnyClips || trackerRun);
            info.setIsPlaying(lanePlaying);
            info.setBpm(bpm);
            info.setPpqPosition(active != nullptr
                                    ? beat - static_cast<double>(active->startBeat)
                                    : (lanePlaying ? beat : 0.0));

            juce::AudioBuffer<float> part(lane->buffer.getArrayOfWritePointers(), channels, done, segment);
            part.clear();
            lane->midi.clear();
            lane->processor->processBlock(part, lane->midi);

            if (audible)
            {
                if (numOut >= 2)
                {
                    juce::FloatVectorOperations::add(out[0] + offset + done, part.getReadPointer(0), segment);
                    juce::FloatVectorOperations::add(out[1] + offset + done, part.getReadPointer(channels > 1 ? 1 : 0), segment);
                }
                else if (numOut == 1)
                {
                    juce::FloatVectorOperations::addWithMultiply(out[0] + offset + done, part.getReadPointer(0), 0.5f, segment);
                    juce::FloatVectorOperations::addWithMultiply(out[0] + offset + done, part.getReadPointer(channels > 1 ? 1 : 0), 0.5f, segment);
                }
            }

            done += segment;
        }
    }
}

//  ---- Project ----------------------------------------------------------------------------------

bool StudioEngine::saveProject(const juce::File& file) const
{
    juce::XmlElement root("FKSPROJECT");
    root.setAttribute("version", 1);
    root.setAttribute("tempo", tempo.load());

    {
        const juce::ScopedLock scoped(lanesLock);
        for (const auto& lane : lanes)
        {
            auto* element = root.createNewChildElement("LANE");
            element->setAttribute("name", lane->name);
            element->setAttribute("mute", lane->mute.load());
            element->setAttribute("solo", lane->solo.load());

            for (const auto& clip : *lane->getClips())
            {
                auto* c = element->createNewChildElement("CLIP");
                c->setAttribute("start", clip.startBeat);
                c->setAttribute("length", clip.lengthBeats);
                c->setAttribute("pattern", clip.pattern);
            }

            juce::MemoryBlock state;
            lane->processor->getStateInformation(state);
            element->createNewChildElement("STATE")->addTextElement(state.toBase64Encoding());
        }
    }

    return root.writeTo(file);
}

void StudioEngine::newProject()
{
    stop();
    {
        const juce::ScopedLock scoped(lanesLock);
        lanes.clear();
    }
    setPositionBeats(0.0);
    addLane();
    if (onLanesChanged)
        onLanesChanged();
}

bool StudioEngine::loadProject(const juce::File& file)
{
    const auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr || !xml->hasTagName("FKSPROJECT"))
        return false;

    stop();
    {
        const juce::ScopedLock scoped(lanesLock);
        lanes.clear();
    }

    setTempo(xml->getDoubleAttribute("tempo", 120.0));
    setPositionBeats(0.0);

    for (auto* element : xml->getChildWithTagNameIterator("LANE"))
    {
        if (getNumLanes() >= maxLanes)
            break;

        auto* lane = addLane();
        if (lane == nullptr)
            break;

        lane->name = element->getStringAttribute("name", lane->name);
        lane->mute.store(element->getBoolAttribute("mute"));
        lane->solo.store(element->getBoolAttribute("solo"));

        ClipList list;
        for (auto* c : element->getChildWithTagNameIterator("CLIP"))
        {
            Clip clip;
            clip.id = lane->nextClipId++;
            clip.startBeat = juce::jlimit(0, timelineBeats - 1, c->getIntAttribute("start"));
            clip.lengthBeats = juce::jlimit(1, timelineBeats, c->getIntAttribute("length", 16));
            clip.pattern = juce::jlimit(0, FrankensteinAudioProcessor::patternCount - 1, c->getIntAttribute("pattern"));
            list.push_back(clip);
        }
        lane->setClips(std::move(list));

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

    if (getNumLanes() == 0)
        addLane();

    if (onLanesChanged)
        onLanesChanged();
    return true;
}
}
