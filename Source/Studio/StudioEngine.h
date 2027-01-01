#pragma once

#include <JuceHeader.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include "../Processor.h"
#include "PluginRack.h"
#include "Loudness.h"
#include "PlasticGenEngine.h"
#include "DustyDeckEngine.h"

//  FKStracker Studio: the engine behind the arranger. Every tracker lane is a complete FKStracker
//  (8 tracks, 16 clips, all its effects) and the arranger decides when each of its clips plays.
namespace mixercore
{
class MixerCoreAudioProcessor;
}

namespace studio
{
constexpr int maxLanes = 99;                // up to 99 lanes
constexpr int beatsPerBar = 4;
constexpr int timelineBars = 256;
constexpr int timelineBeats = timelineBars * beatsPerBar;
constexpr int maxTimelineBeats = 1048576; // effectively infinite timeline ceiling (262,144 bars)
constexpr float defaultMasterGain = 0.70794578f; // -3.0 dB
constexpr int defaultSequenceScenes = 8;
constexpr int maxSequenceSlots = 99;


enum class BakeFormat
{
    wav16 = 0,
    wav24,
    wav32f,
    aiff16,
    aiff24,
    flac16,
    flac24,
    ogg
};

struct BakeOptions
{
    BakeFormat format = BakeFormat::wav24;
    int oggBitrateKbps = 192; // 64..500 kbps (used when format == ogg)
    double sampleRate = 48000.0;
    double tailSeconds = 2.0;
    loudness::Preset loudnessPreset = loudness::Preset::streaming;
    bool includeMasterFx = true;
    juce::String title;
    juce::String artist;
    juce::String album;
    juce::String genre;
    juce::String year;
    juce::String comment;
};

struct BakeResult
{
    bool ok = false;
    juce::String error;
    double measuredLufs = -std::numeric_limits<double>::infinity();
    double peakDbfs = -std::numeric_limits<double>::infinity();
    double durationSeconds = 0.0;
    juce::int64 totalFrames = 0;
    int exportedCount = 0;
    juce::File outputDirectory;
};

enum class LaneType
{
    tracker = 0,
    audio   = 1,
    midi    = 2,
    vst     = 3,
    dusty   = 4
};

struct MidiNote
{
    int id = 0;
    int note = 60;          // 0..127 MIDI note number
    int velocity = 100;     // 1..127
    double startBeat = 0.0; // relative to clip start
    double lengthBeats = 0.5;
    bool muted = false;     // mute note without deleting it
    int pitchBend = 0;      // -8192..8191 per-note pitch wheel
    int modulation = 0;     // 0..127 per-note CC1 modulation
};

//  A clip placed on a lane: pattern number 0..15 (tracker), audio file region (audio), or MIDI clip.
struct Clip
{
    static constexpr int iterationCount = 4;

    int id = 0;
    juce::String name;
    int startBeat = 0;
    int lengthBeats = 16;
    int pattern = 0;
    // -1 = follow main clip pattern; 0..15 = customized iteration pattern
    std::array<int, iterationCount> iterations { -1, -1, -1, -1 };

    int endBeat() const { return startBeat + lengthBeats; }
    int patternForIteration(int iter) const
    {
        if (iter < 0 || iter >= iterationCount)
            return pattern;
        const int p = iterations[static_cast<size_t>(iter)];
        return p >= 0 ? p : pattern;
    }

    // Audio clip properties (used on LaneType::audio).
    juce::File audioFile;
    double audioOffsetSeconds = 0.0;
    double audioSampleRate = 44100.0;
    float gain = 1.0f;
    bool reverse = false;
    float stretchRatio = 1.0f;
    bool syncToTempo = false;
    std::shared_ptr<const juce::AudioBuffer<float>> audioData;

    // Piecewise-linear warp markers for marker-to-marker audio stretching.
    struct WarpMarker
    {
        double srcNorm = 0.0; // fixed anchor in source audio [0..1]
        double dstNorm = 0.0; // timeline position within clip [0..1]
        bool active = true;   // false = detected beat candidate (double-click to activate)
    };
    std::vector<WarpMarker> warpMarkers;

    double mapDstToSrc(double dstNorm) const noexcept
    {
        const double d = juce::jlimit(0.0, 1.0, dstNorm);
        if (warpMarkers.empty())
            return d;
        double prevDst = 0.0;
        double prevSrc = 0.0;
        for (const auto& m : warpMarkers)
        {
            if (!m.active)
                continue;
            if (d <= m.dstNorm)
            {
                const double span = m.dstNorm - prevDst;
                const double t = (span > 1.0e-6) ? ((d - prevDst) / span) : 0.0;
                return prevSrc + t * (m.srcNorm - prevSrc);
            }
            prevDst = m.dstNorm;
            prevSrc = m.srcNorm;
        }
        const double span = 1.0 - prevDst;
        const double t = (span > 1.0e-6) ? ((d - prevDst) / span) : 0.0;
        return prevSrc + t * (1.0 - prevSrc);
    }

    // MIDI notes (used on LaneType::midi and LaneType::vst).
    std::vector<MidiNote> midiNotes;
    int nextNoteId = 1;
    std::array<std::vector<MidiNote>, iterationCount> iterationNotes {};
    std::array<bool, iterationCount> iterationCustom {};
    int selectedIteration = -1;       // -1 = Main, 0..3 = Iteration 1..4
    bool iterationAutoCycle = false;  // true = auto-cycle per iterationCycleMode
    int iterationCycleMode = 0;       // 0 = Main->1->2->3->4, 1 = Main->1->Main->2->Main->3->Main->4

    static int cycleIterationForLoop(int loopIndex, int mode) noexcept
    {
        if (mode == 1)
        {
            static constexpr int seqAlt[8] = { -1, 0, -1, 1, -1, 2, -1, 3 };
            return seqAlt[((loopIndex % 8) + 8) % 8];
        }
        static constexpr int seqLinear[5] = { -1, 0, 1, 2, 3 };
        return seqLinear[((loopIndex % 5) + 5) % 5];
    }

    const std::vector<MidiNote>& getIterationNotes(int iter) const
    {
        if (iter >= 0 && iter < iterationCount && iterationCustom[static_cast<size_t>(iter)])
            return iterationNotes[static_cast<size_t>(iter)];
        return midiNotes;
    }

    // Memorized per-cell MIDI settings state.
    bool hasMidiSettings = false;
    int midiInChannel = 0;
    int midiOutChannel = 1;
    int midiRouteChannel = 0;
    int midiTargetLane = -1;
    int midiSnapIndex = 0;
    int midiDefaultVelocity = 100;
};

using ClipList = std::vector<Clip>;

//  A live sequence slot tied directly to a lane's instrument and FX chain.
struct SequenceSlot
{
    juce::String name;
    double lengthBeats = 16.0;
    bool hasContent = false;

    // MIDI / VST notes
    std::vector<MidiNote> midiNotes;
    int nextNoteId = 1;
    std::array<std::vector<MidiNote>, Clip::iterationCount> iterationNotes {};
    std::array<bool, Clip::iterationCount> iterationCustom {};
    int selectedIteration = -1;       // -1 = Main, 0..3 = Iteration 1..4
    bool iterationAutoCycle = false;  // true = auto-cycle per iterationCycleMode
    int iterationCycleMode = 0;       // 0 = Main->1->2->3->4, 1 = Main->1->Main->2->Main->3->Main->4

    const std::vector<MidiNote>& getIterationNotes(int iter) const
    {
        if (iter >= 0 && iter < Clip::iterationCount && iterationCustom[static_cast<size_t>(iter)])
            return iterationNotes[static_cast<size_t>(iter)];
        return midiNotes;
    }

    // Audio sample properties
    juce::File audioFile;
    double audioSampleRate = 44100.0;
    float gain = 1.0f;
    bool syncToTempo = true;
    bool reverse = false;
    std::shared_ptr<const juce::AudioBuffer<float>> audioData;

    // Tracker pattern (0..15)
    int pattern = 0;

    // Memorized per-cell MIDI settings state.
    bool hasMidiSettings = false;
    int midiInChannel = 0;
    int midiOutChannel = 1;
    int midiRouteChannel = 0;
    int midiTargetLane = -1;
    int midiSnapIndex = 0;
    int midiDefaultVelocity = 100;
};

struct AutomationPoint
{
    double beat = 0.0;
    float value = 0.0f; // normalized 0.0 .. 1.0
};

enum class AutomationParamKind
{
    masterGain = 0,
    laneGain,
    lanePan,
    laneMute,
    pluginParam,
    trackerIteration,
    masterBpm
};

struct AutomationParamDesc
{
    AutomationParamKind kind = AutomationParamKind::masterGain;
    int laneIndex = -1;       // -1 = master rack / master gain, 0..7 = lane
    int pluginSlot = -1;
    int pluginParamIndex = -1;
    juce::String label;

    bool matches(const AutomationParamDesc& other) const
    {
        return kind == other.kind && laneIndex == other.laneIndex
            && pluginSlot == other.pluginSlot && pluginParamIndex == other.pluginParamIndex;
    }
};

struct AutomationLane
{
    int id = 0;
    AutomationParamDesc target;
    bool enabled = true;
    bool armed = false;
    bool lfoEnabled = false;
    bool lfoHostSync = true;   // true = locked to host beats, false = free-running Hz
    int lfoShape = 0;          // 0=Sine, 1=Tri, 2=Saw, 3=Square, 4=S&H
    float lfoRateBeats = 1.0f; // cycles per beat (when synced)
    float lfoRateHz = 1.0f;    // cycles per second (when free-running)
    float lfoDepth = 0.25f;    // 0.0 .. 1.0
    float lfoPhase = 0.0f;     // 0.0 .. 1.0
    float lfoCenter = 0.5f;    // captured center used while recording LFO
    std::vector<AutomationPoint> points;
};

using AutomationLaneList = std::vector<AutomationLane>;

//  What a lane's tracker sees as "the host": the arranger's transport, with the position counted
//  from the start of the clip that is playing.
class LanePlayHead final : public juce::AudioPlayHead
{
public:
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};

class Lane
{
public:
    explicit Lane(LaneType laneType = LaneType::tracker);
    ~Lane();

    LaneType type = LaneType::tracker;
    int dustyDeckIndex = 0; // 0..3 for LaneType::dusty (Decks A..D)
    juce::String name;
    std::unique_ptr<FrankensteinAudioProcessor> processor;
    LanePlayHead playHead;
    std::atomic<bool> mute { false };
    std::atomic<bool> solo { false };
    std::atomic<bool> mono { false };
    std::atomic<float> gain { 1.0f };        // linear (0.0 .. 2.0, approx -inf .. +6 dB)
    std::atomic<float> pan { 0.0f };         // -1.0 (left) .. 0.0 (centre) .. +1.0 (right)
    std::atomic<float> peakL { 0.0f };       // audio thread writes max; UI consumes via exchange(0)
    std::atomic<float> peakR { 0.0f };
    PluginRack fxRack;
    std::array<PluginRack, FrankensteinAudioProcessor::channelCount> subTrackRacks;
    std::array<std::atomic<float>, FrankensteinAudioProcessor::channelCount> subTrackGain {};
    std::array<std::atomic<float>, FrankensteinAudioProcessor::channelCount> subTrackPan {};
    std::array<std::atomic<bool>, FrankensteinAudioProcessor::channelCount> subTrackMono {};
    std::array<std::atomic<float>, FrankensteinAudioProcessor::channelCount> subTrackPeakL {};
    std::array<std::atomic<float>, FrankensteinAudioProcessor::channelCount> subTrackPeakR {};
    static void processSubTrackPostFx(void* userData, int channel, float* left, float* right, int numSamples);
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    int nextClipId = 1;
    bool wasPlayingMidi = false;
    std::atomic<bool> pendingAllNotesOff { false };
    uint64_t activeNoteMaskLow = 0;   // MIDI notes 0..63 currently turned on by sequencer/clips
    uint64_t activeNoteMaskHigh = 0;  // MIDI notes 64..127 currently turned on by sequencer/clips
    int lastSeqSlotRendered = -1;
    double lastRenderBeat = -1.0;
    juce::MidiBuffer filteredMidiScratch;

    // External MIDI I/O routing (for midi and vst lanes).
    juce::String midiInId;
    juce::String midiOutId;
    std::atomic<int> midiInChannel { 0 };  // 0 = ALL, 1..16 = specific input channel
    std::atomic<int> midiOutChannel { 1 }; // 1..16 = output channel
    std::atomic<int> midiTargetLane { -1 }; // -1 = none, 0..N-1 = specific MIDI/VST target lane (tracker routing)
    std::atomic<int> midiRouteChannel { 0 }; // 0 = ALL, 1..16 = channel filter for tracker MIDI output
    std::unique_ptr<juce::MidiInput> midiIn;
    std::unique_ptr<juce::MidiOutput> midiOut;
    std::unique_ptr<juce::MidiInputCallback> midiInCallback;
    juce::SpinLock midiInLock;
    juce::MidiBuffer liveMidiIn;
    juce::MidiBuffer internalMidiIn; // tracker/internal routed MIDI (always passed to lane regardless of MON/REC)
    juce::MidiBuffer auditionMidiIn; // UI piano-roll audition notes (internal audio only; midiOut sent immediately)
    std::array<std::atomic<bool>, 128> liveKeysHeld {};
    std::atomic<bool> hasAutomatedIteration { false };
    std::atomic<int> automatedIteration { -1 };
    juce::MidiBuffer outgoingMidi;

    // Audio interface input routing (for audio lanes).
    std::atomic<int> audioInputChannel { -1 }; // -1 = off, >= 0 = 0-based input channel
    std::atomic<bool> audioInputStereo { false };
    std::atomic<bool> inputMonitor { false };

    // Live audio / MIDI recording state (disk-streamed via ThreadedWriter; zero audio-thread allocations).
    struct RecordedMidiEvent
    {
        double beat = 0.0;
        int note = 60;
        int velocity = 100;
        bool isNoteOn = false;
    };
    std::atomic<bool> recArm { false };
    std::atomic<bool> recordActive { false };
    juce::SpinLock recLock;
    double recStartBeat = 0.0;
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> recThreadedWriter;
    juce::File recAudioFile;
    int64_t recAudioSamples = 0;
    int recAudioChannels = 0;
    std::vector<RecordedMidiEvent> recMidiEvents;

    std::shared_ptr<const ClipList> getClips() const;
    void setClips(ClipList list);

    // Live sequence slots (connected to this lane's instrument, FX rack, mono, gain, pan, mute/solo).
    std::atomic<int> activeSeqSlot { -1 };  // -1 = follow arranger timeline, 0..maxSequenceSlots-1 = looping slot
    std::atomic<int> pendingSeqSlot { -2 }; // -2 = none pending, -1 = queued stop, >= 0 = queued launch
    std::atomic<double> seqSwitchBeat { -1.0 };
    std::atomic<double> seqStartBeat { 0.0 };
    std::atomic<int> recSeqSlot { -1 }; // >= 0 when quick-recording directly into a SEQ slot

    // MixerCore live patch-bay routing buffers (pre-allocated off audio thread).
    juce::AudioBuffer<float> sendInBuffer;
    std::atomic<bool> hasSendIn { false };
    std::atomic<float> lastLivePeak { 0.0f };
    std::atomic<mixercore::MixerCoreAudioProcessor*> cachedMixerCore { nullptr };
    std::shared_ptr<const SequenceSlot> getSequenceSlot(int slotIndex) const;
    void setSequenceSlot(int slotIndex, std::shared_ptr<const SequenceSlot> slot);
    void clearSequenceSlot(int slotIndex);

private:
    mutable juce::SpinLock lock;
    std::shared_ptr<const ClipList> clips;
    mutable juce::SpinLock seqLock;
    std::array<std::shared_ptr<const SequenceSlot>, maxSequenceSlots> seqSlots;
};

class StudioEngine final : public juce::AudioIODeviceCallback,
                           private juce::MidiInputCallback,
                           private juce::ChangeListener
{
public:
    StudioEngine();
    ~StudioEngine() override;

    juce::AudioDeviceManager deviceManager;

    //  ---- Lanes (message thread) ------------------------------------------------------------
    int getNumLanes() const;
    Lane* getLane(int index) const;
    Lane* addLane(LaneType type = LaneType::tracker); // nullptr when all 8 lanes are in use
    int addDustyLanes(); // Adds separate Dusty Deck lanes A..D routed to the mixer
    bool loadAudioClip(int laneIndex, int startBeat, const juce::File& file);
    bool loadMidiClip(int laneIndex, int startBeat, const juce::File& file, int targetClipId = -1);
    bool consolidateAudioLane(int laneIndex);
    void removeLane(int index);
    int duplicateLane(int index);

    //  ---- Live Sequences (horizontal sequence grid) -----------------------------------------
    int getNumScenes() const { return numScenes.load(); }
    juce::String getSceneName(int slotIndex) const;
    void setSceneName(int slotIndex, const juce::String& name);
    void addScene();
    void removeScene(int slotIndex);
    void setSequenceQuantizeBeats(double beats);
    double getSequenceQuantizeBeats() const { return seqQuantizeBeats.load(); }
    std::shared_ptr<const SequenceSlot> getSequenceSlot(int laneIndex, int slotIndex) const;
    void setSequenceSlot(int laneIndex, int slotIndex, SequenceSlot slot);
    void clearSequenceSlot(int laneIndex, int slotIndex);
    bool loadSequenceAudio(int laneIndex, int slotIndex, const juce::File& file);
    void triggerSequence(int laneIndex, int slotIndex);
    void triggerSequenceImmediate(int laneIndex, int slotIndex);
    void stopLaneSequence(int laneIndex);
    void triggerScene(int slotIndex);
    void stopScene(int slotIndex);
    void stopAllSequences();
    int getActiveSequenceSlot(int laneIndex) const;
    int getPendingSequenceSlot(int laneIndex) const;
    double getSequenceSwitchBeat(int laneIndex) const;
    void toggleSequenceRecord(int laneIndex, int slotIndex);
    void stopSequenceRecord(int laneIndex);
    bool isSequenceRecording(int laneIndex, int slotIndex) const;
    bool isAnySequenceRecording() const;

    //  ---- Per-lane External MIDI I/O & Audio Interface Input --------------------------------
    void setLaneMidiInput(int laneIndex, const juce::String& deviceIdentifier);
    void setLaneMidiOutput(int laneIndex, const juce::String& deviceIdentifier);
    void setLaneMidiInputChannel(int laneIndex, int channel);
    void setLaneMidiOutputChannel(int laneIndex, int channel);
    void setLaneMidiTarget(int laneIndex, int targetLaneIndex);
    void setLaneMidiRouteChannel(int laneIndex, int channel);
    void setLaneAudioInput(int laneIndex, int startChannel, bool stereo);
    void setLaneInputMonitor(int laneIndex, bool shouldMonitor);
    int getAvailableAudioInputChannels() const;
    bool saveAudioSettingsAsDefault();

    struct LatencyReport
    {
        double sampleRate = 0.0;
        int bufferSizeSamples = 0;
        int driverInputLatencySamples = 0;
        int driverOutputLatencySamples = 0;
        int maxPluginLatencySamples = 0;
        int masterPluginLatencySamples = 0;
        int totalRoundTripSamples = 0;
        double bufferMs = 0.0;
        double inputMs = 0.0;
        double outputMs = 0.0;
        double pluginMs = 0.0;
        double totalRoundTripMs = 0.0;
        float lastCallbackMs = 0.0f;
        float peakCallbackMs = 0.0f;
    };
    LatencyReport getLatencyReport() const;
    void resetPeakCallbackMs() { peakCallbackMs.store(0.0f, std::memory_order_relaxed); }

    //  ---- Arranger Undo / Redo (message thread) ---------------------------------------------
    void pushUndoSnapshot();
    void clearUndoHistory();
    bool canUndo() const { return !undoStack.empty(); }
    bool canRedo() const { return !redoStack.empty(); }
    bool undo();
    bool redo();

    //  ---- Transport --------------------------------------------------------------------------
    void play();
    void stop();
    bool isPlaying() const { return playing.load(); }
    void setTrackerViewActive(bool active) noexcept { trackerViewActive.store(active, std::memory_order_relaxed); }
    bool isTrackerViewActive() const noexcept { return trackerViewActive.load(std::memory_order_relaxed); }
    void setRecordArmed(bool armed);
    bool isRecordArmed() const { return recordArmed.load(); }
    bool isRecording() const { return recording.load(); }
    void setLoopEnabled(bool enabled);
    bool isLoopEnabled() const { return loopEnabled.load(); }
    void setLoopRange(double startBeat, double endBeat);
    double getLoopStartBeat() const { return loopStartBeat.load(); }
    double getLoopEndBeat() const { return loopEndBeat.load(); }
    double getPositionBeats() const { return position.load(); }
    void setPositionBeats(double beats);
    double getEffectiveTimelineBeats() const;
    static juce::String formatTimeHMSM(double beats, double bpm);
    double getTempo() const;                // the tempo in use (the external one while following a clock)
    void setTempo(double bpm);
    int getTimeSignatureIndex() const { return timeSigIndex.load(std::memory_order_relaxed); }
    void setTimeSignatureIndex(int idx);
    int getTimeSigNumerator() const { return commonTimeSignatures[static_cast<size_t>(getTimeSignatureIndex())].numerator; }
    int getTimeSigDenominator() const { return commonTimeSignatures[static_cast<size_t>(getTimeSignatureIndex())].denominator; }
    double getBeatsPerBar() const { return quarterNotesPerBar(getTimeSigNumerator(), getTimeSigDenominator()); }

    //  ---- Mixer ------------------------------------------------------------------------------
    float getMasterGain() const { return masterGain.load(); }
    void setMasterGain(float linearGain);
    bool isMasterMono() const { return masterMono.load(); }
    void setMasterMono(bool shouldBeMono);
    float consumeMasterPeakL() { return masterPeakL.exchange(0.0f); }
    float consumeMasterPeakR() { return masterPeakR.exchange(0.0f); }

    //  ---- VST3 effects -----------------------------------------------------------------------
    PluginRack& getMasterRack() { return masterRack; }
    void ensureDefaultMasterRack();
    plasticgen::PlasticGenEngine& getPlasticGen() { return plasticGen; }
    const plasticgen::PlasticGenEngine& getPlasticGen() const { return plasticGen; }
    DustyDeckEngine& getDustyDeck() { return dustyDeck; }
    const DustyDeckEngine& getDustyDeck() const { return dustyDeck; }
    void setPluginsAlwaysOnTop(bool onTop);
    void setGlobalKeyHandler(std::function<bool(const juce::KeyPress&)> handler);
    juce::AudioPluginFormatManager& getPluginFormatManager() { return pluginFormatManager; }
    juce::KnownPluginList& getKnownPlugins() { return knownPlugins; }
    juce::StringArray getVst3Directories() const { return vst3Directories; }
    juce::String getSampleBrowseDirectory() const { return sampleBrowseDirectory; }
    void setHeadphoneOutChannel(int firstChannelIndex);
    int getHeadphoneOutChannel() const { return headphoneOutChannel.load(std::memory_order_relaxed); }
    // 0 = Stereo (L+R), 1 = Left Only (Mono), 2 = Right Only (Mono)
    void setHeadphoneOutMode(int mode);
    int getHeadphoneOutMode() const { return headphoneOutMode.load(std::memory_order_relaxed); }
    void setHeadphoneDevice(const juce::String& typeName, const juce::String& deviceName);
    void setHeadphoneDeviceOutChannel(int firstChannelIndex);
    int getHeadphoneDeviceOutChannel() const { return headphoneDeviceOutChannel.load(std::memory_order_relaxed); }
    juce::StringArray getHeadphoneDeviceOutputChannels() const;
    juce::String getHeadphoneDeviceType() const { return headphoneDeviceType; }
    juce::String getHeadphoneDeviceName() const { return headphoneDeviceName; }
    juce::String getHeadphoneDeviceStatus() const { return headphoneDeviceStatus; }
    void setSampleBrowseDirectory(const juce::String& path);
    juce::String getOutputDirectory() const { return outputDirectory; }
    void setOutputDirectory(const juce::String& path);
    juce::File getResolvedOutputDirectory() const;
    void addVst3Directory(const juce::String& path);
    void removeVst3Directory(int index);
    // Headless child-process worker invoked with "--scan-vst3 <file> <outXml>".
    static int runVst3ScanWorker(const juce::String& vst3Path, const juce::String& outXmlPath);

    int scanDefaultVst3Plugins(std::function<void(const juce::String& status)> onProgress = nullptr,
                               const std::atomic<bool>* cancelFlag = nullptr);
    bool addVst3File(const juce::File& file, juce::String& errorOut);
    int getBlacklistedVst3Count() const { return knownPlugins.getBlacklistedFiles().size(); }
    void clearVst3Blacklist();
    bool addLaneEffect(int laneIndex, const juce::PluginDescription& desc, juce::String& errorOut);
    bool addMasterEffect(const juce::PluginDescription& desc, juce::String& errorOut);
    bool addLaneCoreEffect(int laneIndex, const juce::String& nameOrId, juce::String& errorOut);
    bool addMasterCoreEffect(const juce::String& nameOrId, juce::String& errorOut);
    bool addLaneCoreInstrument(int laneIndex, const juce::String& nameOrId, juce::String& errorOut);
    bool replaceLaneEffect(int laneIndex, int slotIndex, const juce::PluginDescription& desc, juce::String& errorOut);
    bool replaceMasterEffect(int slotIndex, const juce::PluginDescription& desc, juce::String& errorOut);
    bool replaceLaneCoreEffect(int laneIndex, int slotIndex, const juce::String& nameOrId, juce::String& errorOut);
    bool replaceMasterCoreEffect(int slotIndex, const juce::String& nameOrId, juce::String& errorOut);
    bool replaceLaneCoreInstrument(int laneIndex, int slotIndex, const juce::String& nameOrId, juce::String& errorOut);
    bool addSubTrackEffect(int laneIndex, int subTrackIndex, const juce::PluginDescription& desc, juce::String& errorOut);
    bool addSubTrackCoreEffect(int laneIndex, int subTrackIndex, const juce::String& nameOrId, juce::String& errorOut);
    bool addSubTrackCoreInstrument(int laneIndex, int subTrackIndex, const juce::String& nameOrId, juce::String& errorOut);
    bool replaceSubTrackEffect(int laneIndex, int subTrackIndex, int slotIndex, const juce::PluginDescription& desc, juce::String& errorOut);
    bool replaceSubTrackCoreEffect(int laneIndex, int subTrackIndex, int slotIndex, const juce::String& nameOrId, juce::String& errorOut);
    bool replaceSubTrackCoreInstrument(int laneIndex, int subTrackIndex, int slotIndex, const juce::String& nameOrId, juce::String& errorOut);

    //  ---- MIDI sync --------------------------------------------------------------------------
    //  Follow the clock, start, stop and song position of another device ...
    void setClockInput(const juce::String& deviceIdentifier);
    //  ... and/or send them to one.
    void sendAuditionNoteOn(int laneIndex, int noteNumber, int velocity = 100);
    void sendAuditionNoteOff(int laneIndex, int noteNumber);

    void setClockOutput(const juce::String& deviceIdentifier);
    juce::String getClockInputId() const { return clockInId; }
    juce::String getClockOutputId() const { return clockOutId; }
    // Poll OS MIDI devices for hot-plug/power-on and auto-reconnect assigned ports.
    void pollMidiDevices();
    void saveSettings() const;

    // External DJ controller connection and MIDI Learn mapping
    struct DjMidiMapping
    {
        juce::String targetId;
        int channel = 1; // 1..16
        int type = 1;    // 0 = Note, 1 = CC
        int number = -1; // 0..127
    };
    void setDjControllerInput(const juce::String& deviceIdentifier);
    juce::String getDjControllerInputId() const { return djControllerId; }
    juce::String getDjControllerStatus() const { return djControllerStatus; }
    void beginDjMidiLearn(const juce::String& targetId);
    void cancelDjMidiLearn();
    bool isDjMidiLearning() const;
    juce::String getDjMidiLearnTarget() const;
    void clearDjMidiMapping(const juce::String& targetId);
    void clearAllDjMidiMappings();
    std::vector<DjMidiMapping> getDjMidiMappings() const;
    juce::String getDjMidiLastEvent() const;

    //  ---- Automation lanes & record-only mode ------------------------------------------------
    void setAutoRecordOnly(bool shouldRecordOnly) { autoRecordOnly.store(shouldRecordOnly); }
    bool isAutoRecordOnly() const { return autoRecordOnly.load(); }
    std::vector<AutomationParamDesc> listAutomatableParameters() const;
    std::shared_ptr<const AutomationLaneList> getAutomationLanes() const;
    int addAutomationLane(const AutomationParamDesc& target);
    void removeAutomationLane(int autoId);
    void clearAutomationLanePoints(int autoId);
    void clearAllAutomationLanes();
    void setAutomationLaneEnabled(int autoId, bool enabled);
    void setAutomationLaneArmed(int autoId, bool armed);
    void setAutomationLaneLfo(int autoId, bool enabled, int shape, float rateBeats, float depth, float phase, bool hostSync = true, float rateHz = 1.0f);
    void setAutomationLanePoints(int autoId, std::vector<AutomationPoint> points);
    float readAutomationTargetValue(const AutomationParamDesc& target) const;
    void recordAutomationTick(); // call from message-thread timer while playing
    static float evaluateLfo(int shape, double beat, float rateBeats, float phase);
    static float evaluateAutomation(const std::vector<AutomationPoint>& points, double beat, float fallback);
    static float evaluateAutomationWithLfo(const AutomationLane& lane, double beat, float fallback);
    static float evaluateAutomationWithLfo(const AutomationLane& lane, double beat, double freeTimeSec, float fallback);
    double getFreeLfoTimeSec() const { return freeLfoTimeSec.load(); }

    //  ---- Metronome & Recording Delay -------------------------------------------------------
    void setMetronomeEnabled(bool enabled) { metronomeEnabled.store(enabled); }
    bool isMetronomeEnabled() const { return metronomeEnabled.load(); }
    void setMetronomeDiv(int div) { metronomeDiv.store(div); } // 0=1/1, 1=1/4, 2=1/8, 4=1/16
    int getMetronomeDiv() const { return metronomeDiv.load(); }
    void setRecordingDelayMs(int ms) { recordingDelayMs.store(juce::jlimit(-200, 200, ms)); }
    int getRecordingDelayMs() const { return recordingDelayMs.load(); }

    //  ---- Sequence <-> Arranger Clipboard ---------------------------------------------------
    bool hasClipClipboard() const { return clipClipboardValid.load(); }
    int getClipClipboardSourceLane() const;
    LaneType getClipClipboardType() const;
    static bool areLaneTypesClipboardCompatible(LaneType a, LaneType b);
    bool copySequenceToClipboard(int laneIndex, int slotIndex);
    bool pasteClipboardToSequence(int laneIndex, int slotIndex);
    bool copyArrangerClipToClipboard(int laneIndex, int clipId);
    bool pasteClipboardToArranger(int laneIndex, double startBeat);
    std::function<void()> onAutomationChanged;

    //  ---- Bake / offline export --------------------------------------------------------------
    double getArrangementEndBeat() const;
    BakeResult bakeArrangement(const BakeOptions& options, const juce::File& outputFile,
                               std::function<void(float)> onProgress = nullptr);
    BakeResult bakeLanes(const std::vector<int>& laneIndices, const BakeOptions& options,
                         const juce::File& outputDir, const juce::String& filePrefix = {},
                         std::function<void(float, const juce::String&)> onProgress = nullptr);
    int bounceLaneCellsToNewLane(int laneIndex, const std::vector<int>& clipIds);

    //  ---- Project ----------------------------------------------------------------------------
    bool saveProject(const juce::File& file);
    bool packAndSaveProject(const juce::File& destinationDir, const juce::String& projectName,
                            juce::File& savedProjectFileOut, juce::String& errorOut,
                            int* copiedAudioCountOut = nullptr, int* exportedMidiCountOut = nullptr);
    bool loadProject(const juce::File& file);
    void newProject();
    bool hasUnsavedChanges() const { return dirty.load(); }
    void markDirty() { dirty.store(true); }
    void clearDirty() { dirty.store(false); }

    //  Called on the message thread after lanes were added, removed or replaced.
    std::function<void()> onBeforeLanesReset;
    std::function<void()> onLanesChanged;

    //  ---- Audio ------------------------------------------------------------------------------
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext(const float* const* inputChannelData, int numInputChannels,
                                          float* const* outputChannelData, int numOutputChannels,
                                          int numSamples, const juce::AudioIODeviceCallbackContext& context) override;

private:
    static juce::File settingsFile();
    static juce::File pluginsFile();
    void loadKnownPlugins();
    void saveKnownPlugins() const;
    void loadSettings();
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& message) override;

    void prepareLane(Lane& lane) const;
    void renderChunk(float* const* out, int numOut, int offset, int count, double startBeat, double bpm, bool isPlaying);

    juce::CriticalSection lanesLock;
    std::vector<std::unique_ptr<Lane>> lanes;
    plasticgen::PlasticGenEngine plasticGen;
    DustyDeckEngine dustyDeck;
    std::array<juce::AudioBuffer<float>, DustyDeckEngine::kNumDecks> dustyDeckTaps;

    std::atomic<bool> playing { false };
    std::atomic<bool> trackerViewActive { true };
    std::atomic<int> numScenes { defaultSequenceScenes };
    std::array<juce::String, maxSequenceSlots> sceneNames {};
    std::atomic<double> seqQuantizeBeats { 4.0 };
    std::atomic<bool> loopEnabled { false };
    std::atomic<double> loopStartBeat { 0.0 };
    std::atomic<double> loopEndBeat { 16.0 };
    std::atomic<bool> recordArmed { false };
    std::atomic<bool> recording { false };
    double recordStartBeat = 0.0;
    juce::TimeSliceThread audioRecThread { "FKSAudioRecWriter" };
    bool startLaneAudioWriter(Lane& lane, const juce::String& filePrefix, double sr);
    void finalizeRecording(double stopBeat);
    void wireMixerCoreHosts();
    std::atomic<bool> autoRecordOnly { false };
    std::atomic<double> freeLfoTimeSec { 0.0 };
    std::atomic<bool> metronomeEnabled { false };
    std::atomic<int> metronomeDiv { 1 };
    std::atomic<int> recordingDelayMs { 0 };
    std::atomic<int> cachedRtLatencySamples { 0 };
    int64_t lastMetroStep = -1;
    int metroSamplesLeft = 0;
    double metroPhase = 0.0;
    float metroFreq = 1000.0f;

    struct ClipClipboardData
    {
        int sourceLane = -1;
        LaneType type = LaneType::midi;
        juce::String name;
        int pattern = 0;
        double lengthBeats = 4.0;
        std::vector<MidiNote> midiNotes;
        juce::File audioFile;
        double audioOffsetSeconds = 0.0;
        double audioSampleRate = 44100.0;
        float stretchRatio = 1.0f;
        std::shared_ptr<const juce::AudioBuffer<float>> audioData;
        bool syncToTempo = false;
        bool reverse = false;
        float gain = 1.0f;
    };
    juce::SpinLock clipboardLock;
    ClipClipboardData clipClipboard;
    std::atomic<bool> clipClipboardValid { false };
    mutable juce::SpinLock automationLock;
    std::shared_ptr<const AutomationLaneList> automationLanes = std::make_shared<const AutomationLaneList>();
    int nextAutomationId = 1;
    std::atomic<double> position { 0.0 };            // quarter notes; the audio thread owns it while it runs
    std::atomic<double> pendingPosition { -1.0 };
    std::atomic<double> tempo { 120.0 };
    std::atomic<int> timeSigIndex { defaultTimeSignatureIndex };
    std::atomic<double> externalTempo { 0.0 };
    std::atomic<int> pendingMidiTransport { 0 };     // 1 start, 2 continue, 3 stop (to send)
    std::atomic<bool> followingClock { false };
    std::atomic<float> masterGain { defaultMasterGain };
    std::atomic<bool> masterMono { false };
    std::atomic<float> masterPeakL { 0.0f };
    std::atomic<float> masterPeakR { 0.0f };
    PluginRack masterRack;
    juce::AudioBuffer<float> masterBuffer;
    juce::AudioPluginFormatManager pluginFormatManager;
    juce::KnownPluginList knownPlugins;
    juce::AudioFormatManager audioFormatManager;
    juce::StringArray vst3Directories;
    juce::String sampleBrowseDirectory;
    std::atomic<int> headphoneOutChannel { -1 }; // -1 = Off, 2 = Out 3-4, 4 = Out 5-6, etc.
    std::atomic<int> headphoneOutMode { 0 };     // 0 = Stereo, 1 = Left Only, 2 = Right Only, 3 = Cue +L (Master Both), 4 = Cue +R (Master Both)
    std::atomic<int> headphoneDeviceOutChannel { 0 }; // 0 = Out 1-2, 2 = Out 3-4, etc. on separate HP interface
    juce::String headphoneDeviceType;
    juce::String headphoneDeviceName;
    juce::String headphoneDeviceStatus { "Same as Master" };
    struct HeadphoneOutputBridge;
    std::unique_ptr<HeadphoneOutputBridge> headphoneBridge;
    struct DjControllerBridge;
    std::unique_ptr<DjControllerBridge> djControllerBridge;
    juce::String djControllerId;
    juce::String djControllerStatus { "Not connected" };
    mutable juce::CriticalSection djMidiLock;
    std::vector<DjMidiMapping> djMidiMappings;
    juce::String djMidiLearnTarget;
    juce::String djMidiLastEvent;
    void applyDjMidiMapping(const juce::String& targetId, float normValue, bool triggered);
    juce::AudioBuffer<float> headphoneScratch { 2, 2048 };
    juce::String outputDirectory;

    struct LaneSnapshot
    {
        LaneType type = LaneType::tracker;
        juce::String name;
        bool mute = false;
        bool solo = false;
        float gain = 1.0f;
        float pan = 0.0f;
        int nextClipId = 1;
        juce::String midiInId;
        juce::String midiOutId;
        int midiInChannel = 0;
        int midiOutChannel = 1;
        int midiRouteChannel = 0;
        int midiTargetLane = -1;
        bool inputMonitor = false;
        ClipList clips;
        std::array<std::shared_ptr<const SequenceSlot>, maxSequenceSlots> seqSlots;
    };
    struct UndoSnapshot
    {
        double tempo = 120.0;
        float masterGain = defaultMasterGain;
        int numScenes = defaultSequenceScenes;
        std::array<juce::String, maxSequenceSlots> sceneNames {};
        std::vector<LaneSnapshot> lanes;
    };
    static constexpr size_t maxUndoSteps = 40;
    UndoSnapshot captureSnapshot() const;
    void restoreSnapshot(const UndoSnapshot& snap);
    std::vector<UndoSnapshot> undoStack;
    std::vector<UndoSnapshot> redoStack;
    bool restoringUndo = false;

    double sampleRate = 0.0;
    int maxChunk = 0;
    const float* const* liveInputData = nullptr;
    int liveInputChannels = 0;
    std::atomic<int> lastKnownInputChannels { 0 };

    juce::String clockInId, clockOutId;
    juce::StringArray lastKnownMidiInIds, lastKnownMidiOutIds;
    std::unique_ptr<juce::MidiInput> clockIn;
    std::unique_ptr<juce::MidiOutput> clockOut;
    juce::MidiBuffer clockBuffer;
    double lastClockTime = 0.0;
    std::array<double, 24> clockIntervals {};
    int clockIntervalCount = 0, clockIntervalIndex = 0;

    std::atomic<float> lastCallbackMs { 0.0f };
    std::atomic<float> peakCallbackMs { 0.0f };
    std::function<bool(const juce::KeyPress&)> globalKeyHandler;
    bool pluginsAlwaysOnTop = false;

    bool settingsLoaded = false;
    std::atomic<bool> dirty { false };
};
}
