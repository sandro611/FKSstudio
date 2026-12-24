#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <vector>

namespace studio
{
class StudioEngine;

namespace plasticgen
{

constexpr int kMaxLanes = 99;
constexpr int kMaxSections = 64; // 64 x 4-bar blocks = 256 bars
constexpr int kMaxComposeSections = 12;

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
    Category category = Category::Mixing;
    juce::String title;
    juce::String detail;
};

struct ComposeSectionInfo
{
    ComposeSectionType type = ComposeSectionType::Intro;
    int startBar = 0;
    int lengthBars = 4;
};

struct LaneTelemetrySnapshot
{
    int laneIndex = 0;
    TrackRole resolvedRole = TrackRole::Auto;
    TrackRole roleOverride = TrackRole::Auto;
    bool allowAutoCorrect = true;
    float rmsDb = -90.0f;
    float peakDb = -90.0f;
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
const char* getSectionName(ComposeSectionType t);

//  Native in-process replacement for PlasticGen's Master/Slave shared-memory engine.
//  Hooks directly into StudioEngine's per-lane and master audio callbacks with zero IPC.
class PlasticGenEngine
{
public:
    PlasticGenEngine();
    ~PlasticGenEngine() = default;

    void prepare(double sampleRate, int maxBlockSize);

    //  Audio thread hooks (lock-free, zero allocations).
    void processLane(int laneIndex, juce::AudioBuffer<float>& buffer,
                     const juce::MidiBuffer& midi, double startBeat,
                     double beatsPerBar, bool isPlaying);
    void processMaster(juce::AudioBuffer<float>& buffer);

    //  Controls (message thread safe via atomics).
    void setGenre(Genre g) { selectedGenre.store(static_cast<int>(g)); }
    Genre getGenre() const { return static_cast<Genre>(selectedGenre.load()); }

    void setMood(Mood m) { selectedMood.store(static_cast<int>(m)); }
    Mood getMood() const { return static_cast<Mood>(selectedMood.load()); }

    //  0 = use template bar count; > 0 = scale blueprint to fit target seconds at project BPM.
    void setTargetDurationSec(int seconds) { targetDurationSec.store(juce::jlimit(0, 1200, seconds)); }
    int getTargetDurationSec() const { return targetDurationSec.load(); }

    void setPurpose(UsePurpose p) { selectedPurpose.store(static_cast<int>(p)); }
    UsePurpose getPurpose() const { return static_cast<UsePurpose>(selectedPurpose.load()); }

    void setGlobalAutoCorrect(bool enabled) { globalAutoCorrect.store(enabled); }
    bool isGlobalAutoCorrectEnabled() const { return globalAutoCorrect.load(); }

    void setLiveAnalysis(bool enabled) { liveAnalysis.store(enabled); }
    bool isLiveAnalysisEnabled() const { return liveAnalysis.load(); }

    void setLaneRoleOverride(int laneIndex, TrackRole role);
    TrackRole getLaneRoleOverride(int laneIndex) const;

    void setLaneAllowAutoCorrect(int laneIndex, bool allow);
    bool getLaneAllowAutoCorrect(int laneIndex) const;

    //  Analysis (message thread; called from timer when liveAnalysis is on, or manually).
    void runAnalysis(const StudioEngine& engine);
    void resetTimeline();

    //  Snapshots for PlasticGenView.
    std::vector<SuggestionItem> getSuggestions() const;
    std::array<float, kMaxSections> getAggregatedTimeline() const;
    int getMaxSectionSeen() const;
    std::vector<LaneTelemetrySnapshot> getLaneSnapshots(int numLanes) const;
    MasterTelemetrySnapshot getMasterSnapshot() const;
    std::vector<ComposeSectionInfo> getLastComposePlan() const;

    //  Native Whole-Song Composer: arranges existing lanes/cells directly onto the Arranger timeline.
    bool composeArrangement(StudioEngine& engine, Genre genre, ComposeTemplate tmpl);

private:
    struct LaneSlot
    {
        std::atomic<int> roleOverride { 0 };
        std::atomic<bool> allowAutoCorrect { true };

        // Telemetry (written by audio thread, read by analysis)
        std::atomic<float> rmsDb { -90.0f };
        std::atomic<float> peakDb { -90.0f };
        std::atomic<float> stereoCorrelation { 1.0f };
        std::atomic<float> stereoWidth { 0.0f };
        std::atomic<float> midiAvgVelocity { 0.0f };
        std::atomic<float> bandSubDb { -90.0f };
        std::atomic<float> bandLowMidDb { -90.0f };
        std::atomic<float> bandHighMidDb { -90.0f };
        std::atomic<float> bandHighDb { -90.0f };
        std::atomic<bool> hasSeenMidi { false };
        std::atomic<float> midiAvgPitch { 60.0f };
        std::atomic<float> midiPolyphony { 0.0f };
        std::atomic<float> midiNotesPerSec { 0.0f };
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

    TrackRole inferRole(const LaneSlot& s) const;
    static uint8_t computeMaskForRole(Genre genre, Mood mood, TrackRole role,
                                      ComposeSectionType sec, int occurrenceIndex);

    double currentSampleRate = 48000.0;
    std::atomic<int> selectedGenre { static_cast<int>(Genre::Electronic) };
    std::atomic<int> selectedMood { static_cast<int>(Mood::Neutral) };
    std::atomic<int> targetDurationSec { 0 };
    std::atomic<int> selectedPurpose { static_cast<int>(UsePurpose::Streaming) };
    std::atomic<bool> globalAutoCorrect { false };
    std::atomic<bool> liveAnalysis { true };

    std::array<LaneSlot, kMaxLanes> laneSlots;
    std::array<BandSplitState, kMaxLanes> laneDsp;

    // Master bus state
    std::atomic<float> masterRmsDb { -90.0f };
    std::atomic<float> masterPeakDb { -90.0f };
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

    // Analysis results (guarded by analysisLock)
    mutable juce::CriticalSection analysisLock;
    std::vector<SuggestionItem> suggestions;
    std::array<float, kMaxSections> aggregatedTimeline {};
    int maxSectionSeen = -1;
    std::vector<ComposeSectionInfo> lastComposePlan;
};

} // namespace plasticgen
} // namespace studio
