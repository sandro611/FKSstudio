#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <vector>

#include "Loudness.h"

class FrankensteinAudioProcessor;

namespace studio
{
class StudioEngine;
struct Clip;
struct SequenceSlot;

namespace plasticgen
{

constexpr int kMaxLanes = 99;
constexpr int kMaxSections = 64; // 64 x 4-bar blocks = 256 bars
constexpr int kMaxComposeSections = 16;

enum class Genre : int
{
    Rock = 0, Pop, Electronic, Techno, House, Trance,
    RnB, Dubstep, DrumAndBass, Electro, HipHop, Hardcore
};

enum class Mood : int
{
    Neutral = 0, Dark, Uplifting, Aggressive, Minimal, Chill
};

enum class UsePurpose : int
{
    Streaming = 0, Club, Broadcast, Demo
};

enum class TrackRole : int
{
    Auto = 0, KickDrums, BassSub, ChordsKeys,
    LeadSynth, Vocals, FXAmbience, MasterBus
};

enum class ComposeTemplate : int
{
    QuickSketch = 0,  // 32 bars
    StandardSong,     // 64 bars
    ClubExtended      // 96 bars
};

enum class ComposeMode : int
{
    Arranger = 0,   // Arrange composition strictly from existing cells / SEQ slots
    Writer,         // Generate new cells using built-in RandomGens, then arrange
    TheoryWriter    // Write new cells using conventional music theory, then arrange
};

enum class ComposeSectionType : int
{
    Intro = 0,
    Verse,
    Build,
    DropChorus,
    Breakdown,
    Outro
};

namespace SectionFlags
{
    constexpr uint8_t Active      = 1 << 0;
    constexpr uint8_t BuildHPF    = 1 << 1;
    constexpr uint8_t OctaveLift  = 1 << 2;
    constexpr uint8_t PreDropMute = 1 << 3;
}

struct GenreTargetProfile
{
    const char* name;
    float targetSubRatio;
    float targetLowMidRatio;
    float targetHighMidRatio;
    float targetAirRatio;
    float idealCrestDb;
    float maxLowMidMudDb;
    bool requiresTightMonoSub;
};

struct PurposeTarget
{
    const char* name;
    float targetLufsApprox;
    float limiterCeilingDb;
};

struct SuggestionItem
{
    enum class Category { Arrangement, Mixing, Mastering };
    enum class ActionKind
    {
        None = 0,
        ApplyLaneGain,
        ApplyLaneWidth,
        ApplyLaneMudCut,
        ApplyLaneAir,
        TransposeMidiUp,
        ApplyMasterLoudness
    };

    Category category = Category::Mixing;
    juce::String title;
    juce::String detail;
    ActionKind action = ActionKind::None;
    int targetLane = -1;
    float actionValue = 0.0f;
};

struct ComposeSectionInfo
{
    ComposeSectionType type = ComposeSectionType::Intro;
    int startBar = 0;
    int lengthBars = 4;
};

struct BrainRoleRule
{
    bool active = true;
    bool buildHpf = false;
    bool octaveLift = false;
    bool preDropMute = false;
    float gainScale = 1.0f;
    int sourceSlot = -1;      // -1 = automatic variation pick
    int cycleMode = -1;       // -1 = auto, 0 = M>1>2>3>4, 1 = M>1>M>2>M>3>M>4
    bool useIterations = false;
};

struct GenreBrain
{
    bool valid = false;
    int version = 1;
    juce::String name;
    juce::String genreName;
    juce::String moodName;
    juce::String author;
    int bpmMin = 110;
    int bpmMax = 140;
    int totalBars = 0;
    int activeRoleCount = 0;
    int ruleCount = 0;

    bool hasComposerDefaults = false;
    ComposeMode defaultComposeMode = ComposeMode::Arranger;
    int defaultIntensity = 50;
    int defaultPatternVariation = 50;
    int defaultMood = -1; // -1 = unchanged
    int defaultTheoryKey = 0;   // 0 = Auto, 1..12 = C..B
    int defaultTheoryScale = 0; // 0 = Auto, 1..8 = scale

    bool hasTarget = false;
    float targetSubRatio = 0.32f;
    float targetLowMidRatio = 0.18f;
    float targetHighMidRatio = 0.25f;
    float targetAirRatio = 0.25f;
    float idealCrestDb = 7.5f;
    float maxLowMidMudDb = -21.0f;
    bool requiresTightMonoSub = true;

    std::vector<ComposeSectionInfo> arrangement;
    // roleRules[roleIndex 0..6][sectionIndex 0..5]
    std::array<std::array<BrainRoleRule, 6>, 7> roleRules {};
    std::array<std::array<bool, 6>, 7> hasRoleRule {};
};


struct LaneTelemetrySnapshot
{
    int laneIndex = 0;
    TrackRole resolvedRole = TrackRole::Auto;
    TrackRole roleOverride = TrackRole::Auto;
    bool allowAutoCorrect = true;
    float rmsDb = -90.0f;
    float peakDb = -90.0f;
    float crestDb = 0.0f;
    float stereoCorrelation = 1.0f;
    float stereoWidth = 0.0f;
    float bandSubDb = -90.0f;
    float bandLowMidDb = -90.0f;
    float bandHighMidDb = -90.0f;
    float bandHighDb = -90.0f;
    float cmdGainTrimDb = 0.0f;
    float cmdLowMidCutDb = 0.0f;
    float cmdHighShelfDb = 0.0f;
    float cmdStereoWidthScale = 1.0f;
};

struct MasterTelemetrySnapshot
{
    float rmsDb = -90.0f;
    float peakDb = -90.0f;
    float shortTermLufs = -70.0f;
    float crestDb = 0.0f;
    float stereoCorrelation = 1.0f;
    float stereoWidth = 0.0f;
    float bandSubDb = -90.0f;
    float bandLowMidDb = -90.0f;
    float bandHighMidDb = -90.0f;
    float bandHighDb = -90.0f;
    float cmdGainTrimDb = 0.0f;
    float cmdLowMidCutDb = 0.0f;
    float cmdHighShelfDb = 0.0f;
    float cmdCeilingDb = -1.0f;
    bool limiterActive = false;
};

GenreTargetProfile getGenreProfile(Genre g);
juce::StringArray getGenreNames();
juce::StringArray getMoodNames();
PurposeTarget getPurposeTarget(UsePurpose p);
juce::StringArray getPurposeNames();
juce::StringArray getRoleNames();
juce::StringArray getTheoryKeyNames();
juce::StringArray getTheoryScaleNames();
const char* getSectionName(ComposeSectionType t);

//  Native in-process PlasticGen engine hooked directly into StudioEngine.
//  Zero shared memory, zero temp files, lock-free on the audio thread.
class PlasticGenEngine
{
public:
    PlasticGenEngine();
    ~PlasticGenEngine() = default;

    void prepare(double sampleRate, int maxBlockSize);

    //  Audio thread hooks (lock-free, zero allocations).
    void processLane(int laneIndex, juce::AudioBuffer<float>& buffer,
                     const juce::MidiBuffer& midi, double startBeat,
                     double barBeats, bool isPlaying);
    void processMaster(juce::AudioBuffer<float>& buffer);

    //  Controls (message thread safe via atomics).
    void setGenre(Genre g) { selectedGenre.store(static_cast<int>(g)); }
    Genre getGenre() const { return static_cast<Genre>(selectedGenre.load()); }

    void setMood(Mood m) { selectedMood.store(static_cast<int>(m)); }
    Mood getMood() const { return static_cast<Mood>(selectedMood.load()); }

    void setTargetDurationSec(int seconds) { targetDurationSec.store(juce::jlimit(0, 1200, seconds)); }
    int getTargetDurationSec() const { return targetDurationSec.load(); }

    void setPurpose(UsePurpose p) { selectedPurpose.store(static_cast<int>(p)); }
    UsePurpose getPurpose() const { return static_cast<UsePurpose>(selectedPurpose.load()); }

    void setComposeMode(ComposeMode m) { composeMode.store(static_cast<int>(m)); }
    ComposeMode getComposeMode() const { return static_cast<ComposeMode>(composeMode.load()); }

    // 0 = Auto (from genre/mood), 1..12 = C..B
    void setTheoryKey(int keyIdx) { theoryKeyIndex.store(juce::jlimit(0, 12, keyIdx)); }
    int getTheoryKey() const { return theoryKeyIndex.load(); }

    // 0 = Auto (from genre/mood), 1..8 = Major, Nat Minor, Harm Minor, Dorian, Phrygian, Lydian, Mixolydian, Min Pent
    void setTheoryScale(int scaleIdx) { theoryScaleIndex.store(juce::jlimit(0, 8, scaleIdx)); }
    int getTheoryScale() const { return theoryScaleIndex.load(); }

    void setIntensity(int percent) { intensityPercent.store(juce::jlimit(0, 100, percent)); }
    int getIntensity() const { return intensityPercent.load(); }

    void setPatternVariation(int percent) { patternVariationPercent.store(juce::jlimit(0, 100, percent)); }
    int getPatternVariation() const { return patternVariationPercent.load(); }

    void setGlobalAutoCorrect(bool enabled) { globalAutoCorrect.store(enabled); }
    bool isGlobalAutoCorrectEnabled() const { return globalAutoCorrect.load(); }

    void setLiveAnalysis(bool enabled) { liveAnalysis.store(enabled); }
    bool isLiveAnalysisEnabled() const { return liveAnalysis.load(); }

    void setLaneRoleOverride(int laneIndex, TrackRole role);
    TrackRole getLaneRoleOverride(int laneIndex) const;

    void setLaneAllowAutoCorrect(int laneIndex, bool allow);
    bool getLaneAllowAutoCorrect(int laneIndex) const;

    //  Analysis (message thread).
    void runAnalysis(const StudioEngine& engine);
    void resetTimeline(StudioEngine* engine = nullptr);
    bool applySuggestion(StudioEngine& engine, size_t suggestionIndex);

    //  Editable section blueprint (message thread).
    void rebuildEditablePlan(ComposeTemplate tmpl, double bpm, int barBeats);
    void cyclePlanSectionType(int index);
    void adjustPlanSectionBars(int index, int deltaBars);
    std::vector<ComposeSectionInfo> getEditablePlan() const;

    //  Snapshots for PlasticGenView.
    std::vector<SuggestionItem> getSuggestions() const;
    std::array<float, kMaxSections> getAggregatedTimeline() const;
    int getMaxSectionSeen() const;
    std::vector<LaneTelemetrySnapshot> getLaneSnapshots(int numLanes) const;
    MasterTelemetrySnapshot getMasterSnapshot() const;
    std::vector<ComposeSectionInfo> getLastComposePlan() const;

    //  Genre Brain (.pgbrain JSON) loader & saver (message thread).
    bool loadBrainFromFile(const juce::File& file, juce::String& errorOut);
    bool saveBrainFromProject(const StudioEngine& engine, const juce::File& file,
                              const juce::String& brainName, juce::String& errorOut) const;
    void clearLoadedBrain();
    bool hasLoadedBrain() const;
    juce::String getLoadedBrainName() const;
    GenreBrain getLoadedBrain() const;

    //  Native Whole-Song Composer: uses multiple cells/SEQ slots, tracker iterations,
    //  BuildHPF automation sweeps, MIDI velocity ramps, and the editable blueprint.
    bool composeArrangement(StudioEngine& engine, Genre genre, ComposeTemplate tmpl);

    //  PG-Infusion: generate 4 music-theory-guided iterations from a cell's main content.
    bool infuseMidiClip(Clip& clip, const juce::String& laneName, int laneIndex, int bpb) const;
    bool infuseSequenceSlot(SequenceSlot& slot, const juce::String& laneName, int laneIndex, int bpb) const;
    bool infuseTrackerCell(FrankensteinAudioProcessor& tracker, int patternIndex) const;

private:
    struct LaneSlot
    {
        std::atomic<int> roleOverride { 0 };
        std::atomic<bool> allowAutoCorrect { true };

        // Telemetry (written by audio thread, read by analysis)
        std::atomic<float> rmsDb { -90.0f };
        std::atomic<float> peakDb { -90.0f };
        std::atomic<float> crestDb { 0.0f };
        std::atomic<float> stereoCorrelation { 1.0f };
        std::atomic<float> stereoWidth { 0.0f };
        std::atomic<float> bandSubDb { -90.0f };
        std::atomic<float> bandLowMidDb { -90.0f };
        std::atomic<float> bandHighMidDb { -90.0f };
        std::atomic<float> bandHighDb { -90.0f };
        std::atomic<bool> hasSeenMidi { false };
        std::atomic<float> midiAvgPitch { 60.0f };
        std::atomic<float> midiPolyphony { 0.0f };
        std::atomic<float> midiNotesPerSec { 0.0f };
        std::atomic<float> midiAvgVelocity { 0.0f };
        std::atomic<int> highestSectionSeen { -1 };
        std::array<std::atomic<float>, kMaxSections> sectionEnergy {};
        std::array<std::atomic<float>, kMaxSections> sectionMidiDensity {};
        std::array<std::atomic<float>, kMaxSections> sectionAvgPitch {};

        // Commands (written by analysis, read by audio thread)
        std::atomic<float> cmdGainTrimDb { 0.0f };
        std::atomic<float> cmdLowMidCutDb { 0.0f };
        std::atomic<float> cmdHighShelfDb { 0.0f };
        std::atomic<float> cmdStereoWidthScale { 1.0f };
        std::atomic<int> resolvedRole { 0 };
    };

    struct BandSplitState
    {
        juce::dsp::StateVariableTPTFilter<float> lp100;
        juce::dsp::StateVariableTPTFilter<float> lp400;
        juce::dsp::StateVariableTPTFilter<float> lp3000;
        std::array<juce::dsp::IIR::Filter<float>, 2> mudCutEq;
        std::array<juce::dsp::IIR::Filter<float>, 2> airShelfEq;
        juce::SmoothedValue<float> smoothedGainLin;
        juce::SmoothedValue<float> smoothedWidth;
        float lastAppliedMudDb = 0.0f;
        float lastAppliedAirDb = 0.0f;
        float dynamicMudEnv = 0.0f;
        int activeMidiNotes = 0;
        float smoothedNotesPerSec = 0.0f;
        float lastMidiPitchAvg = 60.0f;
        float lastMidiVelAvg = 0.0f;
        bool prepared = false;

        void prepare(double sr, int blockSize);
        void updateEq(double sr, float mudDb, float airDb);
        void applyAndMeasure(juce::AudioBuffer<float>& buffer, double sr,
                             bool applyCorrections, float targetGainDb,
                             float targetMudDb, float targetAirDb, float targetWidth,
                             float& rmsDbOut, float& peakDbOut, float& corrOut, float& widthOut,
                             float& subDbOut, float& lowMidDbOut,
                             float& highMidDbOut, float& highDbOut);
    };

    TrackRole inferRole(const LaneSlot& s, const juce::String& laneName) const;
    static uint8_t computeMaskForRole(Genre genre, Mood mood, TrackRole role,
                                      ComposeSectionType sec, int occurrenceIndex);
    static void recomputePlanStartBars(std::vector<ComposeSectionInfo>& plan);

    double currentSampleRate = 48000.0;
    std::atomic<int> selectedGenre { static_cast<int>(Genre::Electronic) };
    std::atomic<int> selectedMood { static_cast<int>(Mood::Neutral) };
    std::atomic<int> targetDurationSec { 0 };
    std::atomic<int> selectedPurpose { static_cast<int>(UsePurpose::Streaming) };
    std::atomic<int> composeMode { static_cast<int>(ComposeMode::Arranger) };
    std::atomic<int> theoryKeyIndex { 0 };
    std::atomic<int> theoryScaleIndex { 0 };
    std::atomic<int> intensityPercent { 50 };
    std::atomic<int> patternVariationPercent { 50 };
    std::atomic<uint64_t> writerSeedCounter { 0 };
    std::atomic<bool> globalAutoCorrect { false };
    std::atomic<bool> liveAnalysis { true };

    std::array<LaneSlot, kMaxLanes> laneSlots;
    std::array<BandSplitState, kMaxLanes> laneDsp;

    // Master bus state + true K-weighted short-term LUFS (ITU-R BS.1770-4 via Loudness.h)
    std::atomic<float> masterRmsDb { -90.0f };
    std::atomic<float> masterPeakDb { -90.0f };
    std::atomic<float> masterShortTermLufs { -70.0f };
    std::atomic<float> masterCorr { 1.0f };
    std::atomic<float> masterWidth { 0.0f };
    std::atomic<float> masterSubDb { -90.0f };
    std::atomic<float> masterLowMidDb { -90.0f };
    std::atomic<float> masterHighMidDb { -90.0f };
    std::atomic<float> masterHighDb { -90.0f };
    std::atomic<float> masterCmdGainDb { 0.0f };
    std::atomic<float> masterCmdMudDb { 0.0f };
    std::atomic<float> masterCmdAirDb { 0.0f };
    std::atomic<float> masterCmdCeilingDb { -1.0f };
    std::atomic<bool> masterCmdLimiterOn { false };
    BandSplitState masterDsp;
    juce::dsp::Limiter<float> masterLimiter;

    loudness::KWeightingFilters kWeights;
    std::array<loudness::BiquadState, 2> kPreState;
    std::array<loudness::BiquadState, 2> kRlbState;
    double lufsPowerEma = 0.0;

    // Analysis results & editable blueprint (guarded by analysisLock)
    mutable juce::CriticalSection analysisLock;
    std::vector<SuggestionItem> suggestions;
    std::array<float, kMaxSections> aggregatedTimeline {};
    int maxSectionSeen = -1;
    std::vector<ComposeSectionInfo> editablePlan;
    std::vector<ComposeSectionInfo> lastComposePlan;
    GenreBrain loadedBrain;
};

} // namespace plasticgen
} // namespace studio
