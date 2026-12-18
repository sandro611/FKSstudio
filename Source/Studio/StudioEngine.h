#pragma once

#include <JuceHeader.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include "../Processor.h"

//  FKStracker Studio: the engine behind the arranger. Every tracker lane is a complete FKStracker
//  (8 tracks, 16 clips, all its effects) and the arranger decides when each of its clips plays.
namespace studio
{
constexpr int maxLanes = 8;                 // 8 lanes x 8 tracks = 64 tracks
constexpr int beatsPerBar = 4;
constexpr int timelineBars = 256;
constexpr int timelineBeats = timelineBars * beatsPerBar;

//  A clip placed on a lane: pattern number 0..15 from the lane's clip launcher.
struct Clip
{
    int id = 0;
    int startBeat = 0;
    int lengthBeats = 16;
    int pattern = 0;

    int endBeat() const { return startBeat + lengthBeats; }
};

using ClipList = std::vector<Clip>;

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
    Lane();

    juce::String name;
    std::unique_ptr<FrankensteinAudioProcessor> processor;
    LanePlayHead playHead;
    std::atomic<bool> mute { false };
    std::atomic<bool> solo { false };
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    int nextClipId = 1;

    std::shared_ptr<const ClipList> getClips() const;
    void setClips(ClipList list);

private:
    mutable juce::SpinLock lock;
    std::shared_ptr<const ClipList> clips;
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
    Lane* addLane();                       // nullptr when all 8 lanes are in use
    void removeLane(int index);

    //  ---- Transport --------------------------------------------------------------------------
    void play();
    void stop();
    bool isPlaying() const { return playing.load(); }
    double getPositionBeats() const { return position.load(); }
    void setPositionBeats(double beats);
    double getTempo() const;                // the tempo in use (the external one while following a clock)
    void setTempo(double bpm);

    //  ---- MIDI sync --------------------------------------------------------------------------
    //  Follow the clock, start, stop and song position of another device ...
    void setClockInput(const juce::String& deviceIdentifier);
    //  ... and/or send them to one.
    void setClockOutput(const juce::String& deviceIdentifier);
    juce::String getClockInputId() const { return clockInId; }
    juce::String getClockOutputId() const { return clockOutId; }

    //  ---- Project ----------------------------------------------------------------------------
    bool saveProject(const juce::File& file) const;
    bool loadProject(const juce::File& file);
    void newProject();

    //  Called on the message thread after lanes were added, removed or replaced.
    std::function<void()> onLanesChanged;

    //  ---- Audio ------------------------------------------------------------------------------
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext(const float* const* inputChannelData, int numInputChannels,
                                          float* const* outputChannelData, int numOutputChannels,
                                          int numSamples, const juce::AudioIODeviceCallbackContext& context) override;

private:
    static juce::File settingsFile();
    void loadSettings();
    void saveSettings() const;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& message) override;

    void prepareLane(Lane& lane) const;
    void renderChunk(float* const* out, int numOut, int offset, int count, double startBeat, double bpm, bool isPlaying);

    juce::CriticalSection lanesLock;
    std::vector<std::unique_ptr<Lane>> lanes;

    std::atomic<bool> playing { false };
    std::atomic<double> position { 0.0 };            // quarter notes; the audio thread owns it while it runs
    std::atomic<double> pendingPosition { -1.0 };
    std::atomic<double> tempo { 120.0 };
    std::atomic<double> externalTempo { 0.0 };
    std::atomic<int> pendingMidiTransport { 0 };     // 1 start, 2 continue, 3 stop (to send)
    std::atomic<bool> followingClock { false };

    double sampleRate = 0.0;
    int maxChunk = 0;

    juce::String clockInId, clockOutId;
    std::unique_ptr<juce::MidiInput> clockIn;
    std::unique_ptr<juce::MidiOutput> clockOut;
    juce::MidiBuffer clockBuffer;
    double lastClockTime = 0.0;
    std::array<double, 24> clockIntervals {};
    int clockIntervalCount = 0, clockIntervalIndex = 0;

    bool settingsLoaded = false;
};
}
