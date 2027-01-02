#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <deque>
#include <mutex>
#include <memory>
#include <vector>
#include "TrackerEngine.h"
#include "Shared.h"
#include "TrackFx.h"

class FrankensteinAudioProcessor final : public juce::AudioProcessor,
                                         private juce::AudioProcessorValueTreeState::Listener
{
public:
    static constexpr int channelCount   = 8;
    static constexpr int lineCount      = 128;
    static constexpr int patternCount   = 16;
    static constexpr int iterationCount = 4;
    static constexpr int maxSlices      = 32;
    static constexpr int ticksPerLine   = 6;

    static juce::StringArray stretchAlgorithmNames();

    enum Command
    {
        CmdNone = 0,
        CmdExtend,       // Xxy  override slice count (1, 2, 4, 8, 16, 32) for this note only
        CmdVibrato,      // 4xy  x speed, y depth
        CmdArpeggio,     // 0xy  root, +x, +y semitones on successive ticks
        CmdRoll,         // Exy  repeat the note x times per row, for y rows
        CmdDelay,        // Dx   start the note x ticks into the line
        CmdCut,          // Cx   fade the note out x ticks into the line (on an empty line: note off)
        CmdSlideUp,      // 1xy  pitch up, xy/32 semitones per tick
        CmdSlideDown,    // 2xy  pitch down
        CmdTremolo,      // 7xy  x speed, y depth
        CmdVolumeSlide,  // Axy  x up, y down, per tick
        CmdPan,          // 8xy  00 left, 80 centre, FF right
        CmdSampleOffset, // 9xy  start xy/256 of the way into the slice
        CmdRetrigger,    // Rxy  restart the note every x ticks, y fades each hit
        CmdReverse,      // Fxy  00 forward, anything else backwards (stays with the note)
        CmdStretch,      // Sxy  time stretch: 00 off, FF freeze, else 2^(xy/20) (stays with the note)
        CmdStretchWindow,// Wx   stretch window 0 (46 ms) to 4 (740 ms) (stays with the note)
        CmdLevel,        // Lxy  note level, FF full (stays with the note)
        numCommands
    };

    struct CommandCell
    {
        int command = CmdNone;
        int valueX = 0;
        int valueY = 0;
        int extra1 = 0;
        int extra2 = 0;
        int extra3 = 0;
        int extra4 = 0;
    };

    struct Cell
    {
        int note = -1;
        int velocity = 100;
        int slice = 0;
        CommandCell command {};
    };

    enum class ClipType { sample = 0, midi = 1 };
    enum class TrackType { sample = 0, midi = 1 };

    struct SampleSettings
    {
        int startFrame = 0;
        int endFrame = 0;
        float gain = 1.0f;
        float fadeInFrames = 0.0f;
        float fadeOutFrames = 0.0f;
        bool reverse = false;
        bool normalize = false;
        bool loopSlices = true;
        int tuneSemitones = 0;
        int tuneCents = 0;
        int timeMode = 0;
        int stretchAlgo = ft::kAlgoWarper;
        int fitLines = 0;
        float sampleBpm = 0.0f;

        std::array<float, maxSlices + 1> slicePoints {};
        int slicePointCount = 2;
    };

    struct SampleView
    {
        const juce::AudioBuffer<float>* buffer = nullptr;
        juce::String name;
        double sampleRate = 0.0;
        int sliceCount = 0;
        SampleSettings settings;

        int playingSlice = -1;
        float playingPosition = 0.0f;
    };

    FrankensteinAudioProcessor();
    ~FrankensteinAudioProcessor() override;

    void prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "FKStracker"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 5.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destinationData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState parameters;

    Cell getCell(int pattern, int channel, int line) const;
    std::atomic<bool> alwaysOnTop { false };

    Cell clipboardCell {};
    bool hasClipboardCell = false;

    void setCell(int pattern, int channel, int line, Cell cell);
    void clearCurrentPattern();

    // Clip Iterations: 4 independent versions of each clip's pattern.
    // Uncustomized iterations follow the main clip pattern live until edited.
    // Once edited, an iteration forks a copy and no longer follows the main clip.
    bool isClipIterationCustom(int clip, int iter) const;
    void forkClipIteration(int clip, int iter);
    void resetClipIterationToMain(int clip, int iter);
    // PG-Infusion: generate 4 music-theory-guided iterations from the main cell pattern.
    // keyOpt: 0=Auto, 1..12=C..B | scaleOpt: 0=Auto, 1..8=Major..Minor Pentatonic
    bool applyPgInfusionToPattern(int clip, int keyOpt = 0, int scaleOpt = 0);
    int getActiveEditIteration() const { return activeEditIteration.load(std::memory_order_relaxed); }
    void setActiveEditIteration(int iter) { activeEditIteration.store(juce::jlimit(-1, iterationCount - 1, iter), std::memory_order_relaxed); }
    int getPlayingIteration() const { return playingIteration.load(std::memory_order_relaxed); }
    bool isIterationAutoCycleEnabled() const { return iterationAutoCycle.load(std::memory_order_relaxed); }
    void setIterationAutoCycleEnabled(bool enabled)
    {
        iterationAutoCycle.store(enabled, std::memory_order_relaxed);
        if (enabled)
            activeEditIteration.store(-1, std::memory_order_relaxed);
        cycleStepCount = 0;
        lastCycleWrapAbsLine = -1;
        lastCycleLoopIndex = -1;
    }
    int getIterationCycleMode() const { return iterationCycleMode.load(std::memory_order_relaxed); }
    void setIterationCycleMode(int mode) { iterationCycleMode.store(juce::jlimit(0, 2, mode), std::memory_order_relaxed); }

    int getTimeSignatureIndex() const { return timeSigIndex.load(std::memory_order_relaxed); }
    void setTimeSignatureIndex(int idx)
    {
        timeSigIndex.store(juce::jlimit(0, static_cast<int>(commonTimeSignatures.size()) - 1, idx), std::memory_order_relaxed);
    }
    int getTimeSigNumerator() const { return commonTimeSignatures[static_cast<size_t>(getTimeSignatureIndex())].numerator; }
    int getTimeSigDenominator() const { return commonTimeSignatures[static_cast<size_t>(getTimeSignatureIndex())].denominator; }
    double getBeatsPerBar() const { return quarterNotesPerBar(getTimeSigNumerator(), getTimeSigDenominator()); }
    void setArrangerIteration(int iter) { arrangerIteration.store(juce::jlimit(-1, iterationCount - 1, iter), std::memory_order_relaxed); }

    // MuteMemo & SamplMemo: per-clip memorized track mutes and sample settings.
    bool isMuteMemoEnabled() const { return muteMemoEnabled.load(); }
    void setMuteMemoEnabled(bool enabled);
    bool isSampleMemoEnabled() const { return sampleMemoEnabled.load(); }
    void setSampleMemoEnabled(bool enabled);
    void saveMuteMemoForClip(int clip);
    void applyMuteMemoForClip(int clip);
    void saveSampleMemoForClip(int clip);
    void applySampleMemoForClip(int clip);
    void switchClipMemo(int previousClip, int nextClip);

    // Per-track primary/secondary playback (quantized PLAY / immediate STOP).
    bool isTrackPlaybackEnabled(int channel) const;
    bool isTrackPlaybackQueued(int channel) const;
    void requestTrackPlay(int channel);
    void stopTrackPlayback(int channel);

    static constexpr int undoLimit = 15;
    void beginUndoGroup();
    void endUndoGroup();
    bool undo(int& patternChanged);
    bool redo(int& patternChanged);
    bool canUndo() const { return !undoSteps.empty(); }
    bool canRedo() const { return !redoSteps.empty(); }
    int getCurrentPattern() const;
    int getPatternLength() const;
    void setPatternLength(int lines);
    int getPlayingLine() const { return playingLine.load(std::memory_order_relaxed); }
    int getPlayingPattern() const { return playingPattern.load(std::memory_order_relaxed); }
    bool isRunEnabled() const { return parameterPointers.run != nullptr && parameterPointers.run->load() > 0.5f; }

    void setStudioMode(bool enabled) { studioMode.store(enabled, std::memory_order_relaxed); }
    void setArrangerPattern(int pattern) { arrangerPattern.store(pattern, std::memory_order_relaxed); }
    bool isClipChangeQuantized() const { return parameterPointers.clipMode->load() > 0.5f; }

    //  Clip (pattern) and per-track Sample / MIDI types & routing
    ClipType getPatternClipType(int pattern) const;
    void setPatternClipType(int pattern, ClipType type);
    TrackType getTrackType(int pattern, int track) const;
    void setTrackType(int pattern, int track, TrackType type);
    bool isTrackMidi(int pattern, int track) const;
    int getTrackMidiChannel(int track) const;
    void setTrackMidiChannel(int track, int midiChannel);
    int getTrackAudioInputChannel(int track) const;
    void setTrackAudioInputChannel(int track, int inputChoice);
    int getTrackMidiOctave(int track) const;
    void setTrackMidiOctave(int track, int octave);
    int getTrackMidiVelocity(int track) const;
    void setTrackMidiVelocity(int track, int velocityPct);
    int getTrackMidiAttack(int track) const;
    void setTrackMidiAttack(int track, int val);
    int getTrackMidiDecay(int track) const;
    void setTrackMidiDecay(int track, int val);
    int getTrackMidiSustain(int track) const;
    void setTrackMidiSustain(int track, int val);
    int getTrackMidiRelease(int track) const;
    void setTrackMidiRelease(int track, int val);
    bool getTrackMidiSend(int track) const;
    void setTrackMidiSend(int track, bool enabled);
    bool getTrackMidiRecv(int track) const;
    void setTrackMidiRecv(int track, bool enabled);
    int getTrackMidiTargetLane(int track) const;
    void setTrackMidiTargetLane(int track, int laneIndex);
    const juce::MidiBuffer& getTrackMidiOut(int track) const { return trackMidiOut[static_cast<size_t>(juce::jlimit(0, channelCount - 1, track))]; }

    bool loadSample(int channel, const juce::File& file, juce::String& errorMessage);
    bool loadSample(int channel, const juce::File& file, juce::String& errorMessage, bool resetSettings);
    SampleView getSampleView(int channel) const;

    int getPlayingSlice(int channel) const;
    juce::String getSamplePath(int channel) const;

    bool isSampleMissing(int channel) const;
    juce::String getExpectedSampleName(int channel) const;

    std::function<void()> onStateRestored;

    struct MidiTargetInfo
    {
        int laneIndex = -1;
        juce::String label;
    };
    std::function<std::vector<MidiTargetInfo>()> onQueryMidiTargets;
    std::function<int()> onQueryMidiTargetLane;
    std::function<void(int targetLaneIndex)> onMidiTargetSelected;

    //  ---- sample library ----
    static juce::File librarySettingsFile();
    juce::File getLibraryFolder() const;
    void setLibraryFolder(const juce::File& folder, bool saveToDisk);
    void restoreLibraryFolder();
    juce::StringArray getLibraryEntries() const;
    juce::File libraryEntryFile(const juce::String& name) const;
    bool loadLibraryEntry(int channel, const juce::String& name, juce::String& errorMessage);

    juce::String exportCurrentSample(int channel, juce::String& errorMessage);
    juce::String libraryEntryBaseName(int channel) const;

    //  ---- pattern files ----
    static juce::File patternFolderSettingsFile();
    juce::File getPatternFolder() const;
    void setPatternFolder(const juce::File& folder, bool saveToDisk);
    void restorePatternFolder();

    juce::String savePatternToFile(const juce::String& name, juce::String& errorMessage);
    bool loadPatternFromFile(const juce::File& file, juce::String& errorMessage);
    juce::StringArray getPatternFileNames() const;

    void setSliceCount(int channel, int count);
    int getSliceCount(int channel) const;

    bool setSlicePoint(int channel, int index, float fraction);
    float getSlicePoint(int channel, int index) const;

    SampleSettings getSampleSettings(int channel) const;
    void setSampleSettings(int channel, SampleSettings settings);

    void normaliseSample(int channel);
    void reverseSample(int channel);
    void clearTrim(int channel);

    static juce::String commandName(int command);
    static char commandLetter(int command);
    static int extendSliceCountFromValue(int v);

    void clearSample(int channel);

    static constexpr int scopeSize = 4096;
    void copyScope(int channel, float* destination, int count) const;
    float consumeTrackPeak(int channel);
    float getTrackPeakLevel(int channel) const;
    void refreshAllTrackDataMasks();
    bool trackHasData(int channel) const;
    bool trackHasDataInPattern(int pattern, int channel) const;
    bool isTrackMuted(int channel) const;
    void setTrackMuted(int channel, bool muted);
    bool isTrackSoloed(int channel) const;
    void setTrackSoloed(int channel, bool soloed);

    fx::TrackFxSettings getTrackFx(int channel) const;
    void setTrackFx(int channel, const fx::TrackFxSettings& settings);

    using TrackPostFxCallback = void (*)(void* userData, int channel, float* left, float* right, int numSamples);
    void setTrackPostFxCallback(TrackPostFxCallback cb, void* userData) noexcept
    {
        trackPostFxCallback.store(cb, std::memory_order_release);
        trackPostFxUserData.store(userData, std::memory_order_release);
    }

    void beginTrackGesture(int channel, const juce::String& suffix);
    void endTrackGesture(int channel, const juce::String& suffix);
    bool consumeFxUiDirty(int channel);
    bool consumeSampleUiDirty(int channel);

    float getGainReduction(int channel, int band) const
    {
        return gainReduction[static_cast<size_t>(juce::jlimit(0, channelCount - 1, channel))]
                            [static_cast<size_t>(juce::jlimit(0, fx::kCompBands - 1, band))].load(std::memory_order_relaxed);
    }

    bool isTrackOutputActive(int channel) const;

    void requestOutputTest(int channel)
    {
        if (channel >= 0 && channel < channelCount)
            outputTestRequested[static_cast<size_t>(channel)].store(true);
    }

    double getFramesPerLine() const
    {
        const auto bpm = lastBpm.load(std::memory_order_relaxed);
        return bpm > 0.0 ? getSampleRate() * 60.0 / (bpm * 4.0) : 0.0;
    }

private:
    struct Sample;

    using Track = std::array<Cell, lineCount>;
    using Pattern = std::array<Track, channelCount>;
    using PatternBank = std::array<Pattern, patternCount>;
    // Null = follows main clip pattern; non-null = forked independent version.
    std::array<std::array<std::unique_ptr<Pattern>, iterationCount>, patternCount> clipIterationPatterns {};
    std::atomic<int> activeEditIteration { -1 };
    std::atomic<int> playingIteration { -1 };
    std::atomic<bool> iterationAutoCycle { true };
    std::atomic<int> iterationCycleMode { 0 }; // 0: M->1->2->3->4, 1: M->1->M->2->M->3->M->4, 2: Random
    std::atomic<int> timeSigIndex { defaultTimeSignatureIndex };
    int cycleStepCount = 0;
    int lastCycleWrapAbsLine = -1;
    int lastCycleLoopIndex = -1;
    int lastRandomIter = -1;
    std::uint32_t cycleRngState = 0x9e3779b9u;
    std::atomic<int> arrangerIteration { -1 };

    std::atomic<bool> muteMemoEnabled { false };
    std::atomic<bool> sampleMemoEnabled { false };
    std::array<std::array<bool, channelCount>, patternCount> clipMuteMemo {};
    std::array<bool, patternCount> clipMuteMemoValid {};
    std::array<std::array<SampleSettings, channelCount>, patternCount> clipSampleMemo {};
    std::array<bool, patternCount> clipSampleMemoValid {};
    int lastMemoClip = -1;
    std::array<std::atomic<bool>, channelCount> trackPlaybackEnabled {};
    std::array<std::atomic<int>, patternCount> patternClipType {};
    std::array<std::array<std::atomic<int>, channelCount>, patternCount> patternTrackType {};
    std::array<std::atomic<int>, channelCount> trackMidiChannel {};
    std::array<std::atomic<int>, channelCount> trackAudioInputChannel {};
    std::array<std::atomic<int>, channelCount> trackMidiOctave {};
    std::array<std::atomic<int>, channelCount> trackMidiVelocity {};
    std::array<std::atomic<int>, channelCount> trackMidiAttack {};
    std::array<std::atomic<int>, channelCount> trackMidiDecay {};
    std::array<std::atomic<int>, channelCount> trackMidiSustain {};
    std::array<std::atomic<int>, channelCount> trackMidiRelease {};
    std::array<std::atomic<bool>, channelCount> trackMidiAdsrDirty {};
    std::array<std::atomic<bool>, channelCount> trackMidiSend {};
    std::array<std::atomic<bool>, channelCount> trackMidiRecv {};
    std::array<std::atomic<int>, channelCount> trackMidiTargetLane {};
    std::array<juce::MidiBuffer, channelCount> trackMidiOut; // per-track MIDI emitted this block
    juce::AudioBuffer<float> inputSnapshot;
    std::array<std::atomic<bool>, channelCount> trackPlaybackQueued {};

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void initialiseEmptyPatterns();
    void beginLine(int absoluteLine, int sampleOffset, int blockFrames, juce::MidiBuffer& outputMidi, double framesPerLine);
    void stopVoices(juce::MidiBuffer& outputMidi);
    bool isTrackAudible(int channel) const;

    void pushTrackFxToParameters(int channel, const fx::TrackFxSettings& settings);
    void pushSampleSettingsToParameters(int channel, const SampleSettings& settings, int totalFrames);
    fx::TrackFxSettings readTrackFxFromParameters(int channel) const;
    void applyPendingAutomationUpdates();

    std::atomic<double> lastBpm { 0.0 };

    static int lineForPpq(double ppq);
    static double ppqForLine(int line);

    static void buildEqualSlicePoints(SampleSettings& settings, int sliceCount);
    static int sliceCountFromPoints(const SampleSettings& settings);

    mutable juce::SpinLock patternLock;
    PatternBank patternBank {};

    struct UndoStep
    {
        int pattern = 0;
        std::shared_ptr<Pattern> data;
    };
    std::deque<UndoStep> undoSteps, redoSteps;
    int undoGroupDepth = 0;
    std::vector<int> undoGroupPatterns;
    int lastEditPattern = -1, lastEditChannel = -1, lastEditLine = -1;
    juce::uint32 lastEditTime = 0;
    std::shared_ptr<Pattern> snapshotPattern(int pattern) const;
    void recordUndo(int pattern);
    void noteEditForUndo(int pattern, int channel, int line);
    void clearUndoHistory();
    ft::StretchTables stretchTables;
    std::array<ft::TrackEngine, channelCount> engines;
    double lineClock = 0.0;
    int tickIndex = 0;
    bool lineActive = false;
    std::array<int, channelCount> activeMidiNotes {};

    struct TrackSampleParamPointers
    {
        std::atomic<float>* trimStart = nullptr;
        std::atomic<float>* trimEnd = nullptr;
        std::atomic<float>* fadeIn = nullptr;
        std::atomic<float>* fadeOut = nullptr;
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* tuneSemi = nullptr;
        std::atomic<float>* tuneCents = nullptr;
        std::atomic<float>* loop = nullptr;
        std::atomic<float>* reverse = nullptr;
        std::atomic<float>* normalize = nullptr;
        std::atomic<float>* timeMode = nullptr;
        std::atomic<float>* stretchAlgo = nullptr;
        std::atomic<float>* fitLines = nullptr;
        std::atomic<float>* sampleBpm = nullptr;
        std::atomic<float>* slices = nullptr;
    };

    struct TrackFxParamPointers
    {
        std::atomic<float>* mono = nullptr;
        std::atomic<float>* pan = nullptr;
        std::atomic<float>* width = nullptr;
        std::atomic<float>* hpfOn = nullptr;
        std::atomic<float>* hpfFreq = nullptr;
        std::atomic<float>* hpfQ = nullptr;
        std::atomic<float>* lpfOn = nullptr;
        std::atomic<float>* lpfFreq = nullptr;
        std::atomic<float>* lpfQ = nullptr;

        std::atomic<float>* eqOn = nullptr;
        std::array<std::atomic<float>*, fx::kEqBands> eqFreq {};
        std::array<std::atomic<float>*, fx::kEqBands> eqGain {};
        std::array<std::atomic<float>*, fx::kEqBands> eqQ {};

        std::atomic<float>* compOn = nullptr;
        std::array<std::atomic<float>*, fx::kCrossovers> xover {};
        std::array<std::atomic<float>*, fx::kCompBands> compThresh {};
        std::array<std::atomic<float>*, fx::kCompBands> compRatio {};
        std::array<std::atomic<float>*, fx::kCompBands> compAttack {};
        std::array<std::atomic<float>*, fx::kCompBands> compRelease {};
        std::array<std::atomic<float>*, fx::kCompBands> compMakeup {};
        std::array<std::atomic<float>*, fx::kCompBands> compBypass {};

        std::atomic<float>* satOn = nullptr;
        std::atomic<float>* satDrive = nullptr;
        std::atomic<float>* satWarmth = nullptr;
        std::atomic<float>* satTone = nullptr;
        std::atomic<float>* satMix = nullptr;
        std::atomic<float>* satOutput = nullptr;

        std::atomic<float>* echoOn = nullptr;
        std::atomic<float>* echoSync = nullptr;
        std::atomic<float>* echoTime = nullptr;
        std::atomic<float>* echoLines = nullptr;
        std::atomic<float>* echoFeedback = nullptr;
        std::atomic<float>* echoTone = nullptr;
        std::atomic<float>* echoPingPong = nullptr;
        std::atomic<float>* echoMix = nullptr;

        std::atomic<float>* reverbOn = nullptr;
        std::atomic<float>* reverbSize = nullptr;
        std::atomic<float>* reverbDamping = nullptr;
        std::atomic<float>* reverbPreDelay = nullptr;
        std::atomic<float>* reverbWidth = nullptr;
        std::atomic<float>* reverbMix = nullptr;

        std::atomic<float>* delayOn = nullptr;
        std::atomic<float>* delayTime = nullptr;
        std::atomic<float>* delayFeedback = nullptr;
        std::atomic<float>* delaySpread = nullptr;
        std::atomic<float>* delayMix = nullptr;

        std::atomic<float>* chorusOn = nullptr;
        std::atomic<float>* chorusRate = nullptr;
        std::atomic<float>* chorusDepth = nullptr;
        std::atomic<float>* chorusDelay = nullptr;
        std::atomic<float>* chorusMix = nullptr;

        std::atomic<float>* phaserOn = nullptr;
        std::atomic<float>* phaserRate = nullptr;
        std::atomic<float>* phaserDepth = nullptr;
        std::atomic<float>* phaserFeedback = nullptr;
        std::atomic<float>* phaserMix = nullptr;
    };

    struct ParameterPointers
    {
        std::atomic<float>* run = nullptr;
        std::atomic<float>* hostSync = nullptr;
        std::atomic<float>* master = nullptr;
        std::atomic<float>* tempo = nullptr;
        std::atomic<float>* pattern = nullptr;
        std::atomic<float>* clipMode = nullptr;
        std::atomic<float>* length = nullptr;
        std::atomic<float>* stretchAlgo = nullptr;

        std::array<std::atomic<float>*, channelCount> volume {};
        std::array<std::atomic<float>*, channelCount> mute {};
        std::array<std::atomic<float>*, channelCount> solo {};
        std::array<std::atomic<float>*, channelCount> direct {};
        std::array<TrackSampleParamPointers, channelCount> sample {};
        std::array<TrackFxParamPointers, channelCount> fx {};
    };
    ParameterPointers parameterPointers;
    juce::StringArray registeredTrackParamIds;
    void cacheParameterPointers();
    void registerParameterListeners();

    static constexpr int maxBlockFrames = 65536;
    std::array<std::atomic<bool>, channelCount> fxParamDirty {};
    std::array<std::atomic<bool>, channelCount> fxUiDirty {};
    std::array<std::atomic<bool>, channelCount> sampleUiDirty {};
    std::array<std::atomic<bool>, channelCount> sliceAutomationPending {};
    std::array<std::atomic<bool>, channelCount> reverseAutomationPending {};
    std::array<std::atomic<bool>, channelCount> normalizeAutomationPending {};
    std::array<fx::TrackFx, channelCount> fxUnits;
    std::array<std::vector<float>, channelCount * 2> trackBuffers;
    std::array<std::array<std::atomic<float>, fx::kCompBands>, channelCount> gainReduction {};
    void syncTrackFx(int channel);
    std::array<std::atomic<bool>, channelCount> outputTestRequested {};
    std::array<std::atomic<uint16_t>, channelCount> trackPatternDataMask {};
    void refreshTrackDataMaskLocked(int pattern, int channel);
    std::array<int, channelCount> testToneLeft {};
    std::array<double, channelCount> testTonePhase {};
    void finishBlock(juce::AudioBuffer<float>& buffer, int sampleCount, float master);
    double fxFramesPerLine = 5512.5;
    static BusesProperties makeBusesProperties();

    std::array<std::atomic<bool>, channelCount> engineResetRequested {};
    std::array<std::array<float, scopeSize>, channelCount> scopeRing {};
    std::array<int, channelCount> scopeHead {};
    std::array<std::atomic<int>, channelCount> scopePublished {};
    std::array<std::atomic<float>, channelCount> trackPeaks {};
    std::atomic<TrackPostFxCallback> trackPostFxCallback { nullptr };
    std::atomic<void*> trackPostFxUserData { nullptr };
    std::atomic<int> playingLine { -1 };
    std::atomic<bool> studioMode { false };
    std::atomic<int> arrangerPattern { -1 };
    int lastArrangedPattern = -1;
    double lastPpqEnd = -1.0;
    std::atomic<int> playingPattern { 0 };

    std::array<std::atomic<int>, channelCount> playingSlices {};
    std::array<std::atomic<float>, channelCount> playingPositions {};

    void ensureFormatsRegistered();
    std::once_flag formatsOnce;
    double preparedSampleRate = 44100.0;
    double internalPpq = 0.0;
    int lastAbsoluteLine = -1;
    int lastPattern = -1;
    int lastPatternLength = 0;

    std::array<Cell, channelCount> lineSnapshot {};

    juce::AudioFormatManager formatManager;
    mutable juce::SpinLock sampleLock;
    std::vector<std::unique_ptr<Sample>> sampleStorage;
    std::array<std::atomic<Sample*>, channelCount> currentSamples {};
    std::array<std::atomic<int>, channelCount> sliceCounts {};
    std::array<juce::String, channelCount> samplePaths {};
    std::array<SampleSettings, channelCount> sampleSettings {};

    std::array<std::atomic<bool>, channelCount> sampleMissing {};
    std::array<juce::String, channelCount> expectedSampleNames {};

    mutable juce::SpinLock libraryLock;
    juce::File libraryFolder;

    mutable juce::SpinLock patternLockFolder;
    juce::File patternFolder;

    mutable juce::SpinLock settingsLock;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FrankensteinAudioProcessor)
};
