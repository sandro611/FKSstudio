#pragma once

#include <JuceHeader.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace studio
{
struct DustyDeckBandPeak
{
    float low = 0.0f;
    float mid = 0.0f;
    float high = 0.0f;
};

struct DustyDeckAudioData
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
    juce::int64 numSamples = 0;
    double durationSeconds = 0.0;
    double detectedBpm = 120.0;
    double beatOffsetSample = 0.0;
    juce::String keyName;
    juce::String camelotCode;
    std::vector<double> phraseNorms;
    juce::String trackName;
    juce::String fullPath;
    std::vector<float> overviewPeaks;
    std::vector<DustyDeckBandPeak> overviewBands;
};

struct DustyDeckBiquad
{
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
    float a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;

    void reset() noexcept { z1 = z2 = 0.0f; }

    void setLowShelf(double sr, double freq, double gainDb) noexcept;
    void setHighShelf(double sr, double freq, double gainDb) noexcept;
    void setPeaking(double sr, double freq, double q, double gainDb) noexcept;
    void setLowPass(double sr, double freq, double q) noexcept;
    void setHighPass(double sr, double freq, double q) noexcept;

    inline float process(float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

struct DustyDeckStatus
{
    bool lockContended = false;
    bool loaded = false;
    bool playing = false;
    juce::String trackName;
    double durationSeconds = 0.0;
    double positionNorm = 0.0;
    double positionSeconds = 0.0;
    double detectedBpm = 120.0;
    double effectiveBpm = 120.0;
    float tempoRatio = 1.0f;
    bool loopActive = false;
    double loopInNorm = 0.0;
    double loopOutNorm = 0.0;
    double loopBeats = 4.0;
    std::array<double, 4> cueNorms { -1.0, -1.0, -1.0, -1.0 };
    std::vector<float> overviewPeaks;
    std::vector<DustyDeckBandPeak> overviewBands;
    juce::String keyName;
    juce::String camelotCode;
    std::vector<double> phraseNorms;
    float peakL = 0.0f;
    float peakR = 0.0f;
};

struct DustyDeckStretchPool;

class DustyDeckEngine
{
public:
    static constexpr int kNumDecks = 4;
    static constexpr int kNumHotCues = 4;

    DustyDeckEngine();
    ~DustyDeckEngine();

    void prepare(double sampleRate, int maxBlockSize);
    void release();
    void process(juce::AudioBuffer<float>& outputBuffer);
    void process(juce::AudioBuffer<float>& masterOut, juce::AudioBuffer<float>* headphoneOut);

    bool loadTrack(int deck, const juce::File& file, juce::String& errorOut);
    void ejectTrack(int deck);

    void setPlaying(int deck, bool shouldPlay);
    bool isPlaying(int deck) const;
    void togglePlay(int deck);

    void seekNormalized(int deck, double normPos);
    void setMainCue(int deck);
    void triggerMainCue(int deck);

    void triggerHotCue(int deck, int cueIdx);
    void clearHotCue(int deck, int cueIdx);
    void clearAllHotCues(int deck);

    void setLoopIn(int deck);
    void setLoopOut(int deck);
    void toggleLoop(int deck);
    void setAutoLoopBeats(int deck, double beats);
    void exitLoop(int deck);

    void setTempoRatio(int deck, float ratio);
    float getTempoRatio(int deck) const;
    void setNudge(int deck, float bend); // -1, 0, +1
    void setManualBpm(int deck, double bpm);
    void scaleBpm(int deck, double factor);       // e.g. 0.5 or 2.0 for half/double-time fix
    void setBeatGridToPlayhead(int deck);         // anchors beat grid downbeat to current playhead

    // Lightweight sample-browser audition & BPM analyzer (shares Studio audio device)
    bool startPreview(const juce::File& file, double& outBpm, juce::String& errorOut);
    void stopPreview();
    bool isPreviewPlaying() const { return previewPlaying.load(std::memory_order_relaxed); }
    juce::String getPreviewFilePath() const;
    static double analyzeFileBpm(const juce::File& file);

    // 0 = Off (vinyl pitch), 1 = Paulstretch, 2 = WSOLA, 3 = Paul Original, 4 = Granular, 5 = ESOLA
    void setStretchMode(int deck, int mode);
    int getStretchMode(int deck) const;

    void setMasterDeck(int deck); // -1 = OFF, 0..3 = active master deck (auto-syncs all other decks)
    void toggleMasterDeck(int deck);
    int getMasterDeck() const { return masterDeck.load(std::memory_order_relaxed); }
    void syncDeckToMaster(int deck, double fallbackHostBpm);
    void syncAllDecks(double fallbackHostBpm);

    // Per-channel mixer
    void setGain(int deck, float gain);
    float getGain(int deck) const;
    void setFader(int deck, float fader);
    float getFader(int deck) const;
    void setMuted(int deck, bool muted);
    bool isMuted(int deck) const;
    void setPfl(int deck, bool enabled);
    bool isPfl(int deck) const;
    void setEqLow(int deck, float norm);   // 0..1 (0.5 neutral, 0 kill)
    float getEqLow(int deck) const;
    void setEqMid(int deck, float norm);   // 0..1 (0.5 neutral, 0 kill)
    float getEqMid(int deck) const;
    void setEqHigh(int deck, float norm);  // 0..1 (0.5 neutral, 0 kill)
    float getEqHigh(int deck) const;
    void setCrossfaderAssign(int deck, int assign); // 0 = A, 1 = THRU, 2 = B
    int getCrossfaderAssign(int deck) const;

    // Per-deck FX
    void setFilter(int deck, float bipolar); // -1 LPF, 0 off, +1 HPF
    float getFilter(int deck) const;
    void setDelayMix(int deck, float mix);
    float getDelayMix(int deck) const;
    void setReverbMix(int deck, float mix);
    float getReverbMix(int deck) const;
    void setGritMix(int deck, float mix);
    float getGritMix(int deck) const;
    void setFlangerMix(int deck, float mix);
    float getFlangerMix(int deck) const;
    void setStutterMix(int deck, float mix);
    float getStutterMix(int deck) const;

    // Per-deck FX parameter selectors
    void setDelayDiv(int deck, int idx);   // 0=1/4, 1=3/8, 2=1/2, 3=3/4, 4=1
    int getDelayDiv(int deck) const;
    void setReverbSize(int deck, int idx); // 0=S, 1=M, 2=L
    int getReverbSize(int deck) const;
    void setGritMode(int deck, int idx);   // 0=LO, 1=MID, 2=HI
    int getGritMode(int deck) const;
    void setFlangerRate(int deck, int idx); // 0=S, 1=M, 2=F
    int getFlangerRate(int deck) const;
    void setStutterRate(int deck, int idx); // 0=1/4, 1=1/8, 2=1/16, 3=1/32
    int getStutterRate(int deck) const;

    // Master mixer
    void setCrossfader(float pos); // -1 A .. +1 B
    float getCrossfader() const { return crossfader.load(std::memory_order_relaxed); }
    void setMasterGain(float gain);
    float getMasterGain() const { return masterGain.load(std::memory_order_relaxed); }

    DustyDeckStatus getDeckStatus(int deck);
    // Returns false if dataLock is contended or deck is empty; preserves caller buffer otherwise.
    bool copyLiveWindow(int deck, std::array<float, 128>& outPeaks, bool& outLoaded,
                        double& outBeatOffsetSec, double& outBeatPeriodSec, float& outPhaseError,
                        double windowSeconds = 3.0,
                        std::array<DustyDeckBandPeak, 128>* outBands = nullptr) const;
    bool isSyncLocked(int deck) const;

    // External DJ controller hooks for per-deck mini track browsers
    void postBrowseDelta(int deck, int delta)
    {
        if (deck >= 0 && deck < kNumDecks)
            decks[static_cast<size_t>(deck)].browseDelta.fetch_add(delta, std::memory_order_relaxed);
    }
    void postBrowseScrollNorm(int deck, float norm)
    {
        if (deck >= 0 && deck < kNumDecks)
            decks[static_cast<size_t>(deck)].browseScrollNorm.store(juce::jlimit(0.0f, 1.0f, norm), std::memory_order_relaxed);
    }
    void postBrowseLoad(int deck)
    {
        if (deck >= 0 && deck < kNumDecks)
            decks[static_cast<size_t>(deck)].browseLoadReq.store(true, std::memory_order_relaxed);
    }
    int consumeBrowseDelta(int deck)
    {
        return (deck >= 0 && deck < kNumDecks)
            ? decks[static_cast<size_t>(deck)].browseDelta.exchange(0, std::memory_order_relaxed)
            : 0;
    }
    float consumeBrowseScrollNorm(int deck)
    {
        return (deck >= 0 && deck < kNumDecks)
            ? decks[static_cast<size_t>(deck)].browseScrollNorm.exchange(-1.0f, std::memory_order_relaxed)
            : -1.0f;
    }
    bool consumeBrowseLoad(int deck)
    {
        return (deck >= 0 && deck < kNumDecks)
            && decks[static_cast<size_t>(deck)].browseLoadReq.exchange(false, std::memory_order_relaxed);
    }

    // Master headphone cue output level (0..1.5)
    void setHeadphoneGain(float gain);
    float getHeadphoneGain() const { return headphoneGain.load(std::memory_order_relaxed); }

    // Live stereo image / correlation meter (copies latest 64 L/R pairs)
    static constexpr size_t kScopePoints = 64;
    void copyStereoScope(std::array<float, kScopePoints>& outL, std::array<float, kScopePoints>& outR, float& outCorrelation) const;

    // Direct-to-WAV stereo recorder (writes into outputDir)
    bool startRecording(const juce::File& outputDir, juce::String& outPath, juce::String& errorOut);
    void stopRecording(juce::String& outPath);
    bool isRecording() const { return recording.load(std::memory_order_relaxed); }
    double getRecordingSeconds() const;
    juce::String getLastRecordingPath() const;
    void consumeMasterPeaks(float& outL, float& outR);
    void consumeHeadphonePeaks(float& outL, float& outR);
    void consumeHeadphonePeaks(float& outL, float& outR);
    double getMasterBpm(double fallbackHostBpm) const;

private:
    struct DeckState
    {
        juce::SpinLock dataLock;
        std::shared_ptr<const DustyDeckAudioData> audio;

        std::atomic<bool> playing { false };
        std::atomic<double> playhead { 0.0 };
        std::atomic<double> detectedBpm { 120.0 };
        std::atomic<float> tempoRatio { 1.0f };
        std::atomic<float> nudge { 0.0f };
        std::atomic<int> stretchMode { 0 };
        std::atomic<bool> stretchDirty { true };
        int activeStretchMode = 0;
        std::unique_ptr<DustyDeckStretchPool> stretchPool;

        std::atomic<double> mainCueSample { 0.0 };
        std::array<std::atomic<double>, kNumHotCues> cueSamples;

        std::atomic<bool> loopActive { false };
        std::atomic<double> loopInSample { 0.0 };
        std::atomic<double> loopOutSample { 0.0 };
        std::atomic<double> loopBeats { 4.0 };

        std::atomic<float> gain { 1.0f };
        std::atomic<float> fader { 0.85f };
        std::atomic<bool> muted { false };
        std::atomic<bool> pfl { false };
        std::atomic<bool> syncLocked { false };
        std::atomic<double> beatOffsetSample { 0.0 };
        std::atomic<float> eqLow { 0.5f };
        std::atomic<float> eqMid { 0.5f };
        std::atomic<float> eqHigh { 0.5f };
        std::atomic<int> xfaderAssign { 1 }; // 0=A, 1=THRU, 2=B

        std::atomic<float> filter { 0.0f };
        std::atomic<float> delayMix { 0.0f };
        std::atomic<float> reverbMix { 0.0f };
        std::atomic<float> gritMix { 0.0f };
        std::atomic<float> flangerMix { 0.0f };
        std::atomic<float> stutterMix { 0.0f };
        std::atomic<int> delayDiv { 3 };     // default 3/4 beat
        std::atomic<int> reverbSize { 1 };   // default M
        std::atomic<int> gritMode { 1 };     // default MID
        std::atomic<int> flangerRate { 1 };  // default M
        std::atomic<int> stutterRate { 1 };  // default 1/8 beat
        std::atomic<int> browseDelta { 0 };
        std::atomic<float> browseScrollNorm { -1.0f };
        std::atomic<bool> browseLoadReq { false };

        std::atomic<float> peakL { 0.0f };
        std::atomic<float> peakR { 0.0f };

        // Audio-thread DSP state
        std::array<DustyDeckBiquad, 2> lowShelf, midPeak, highShelf, biFilter;
        float lastEqLow = -1.0f, lastEqMid = -1.0f, lastEqHigh = -1.0f, lastFilter = -99.0f;
        float smoothGain = 0.85f;
        float smoothHpGain = 0.0f;
        int gritCounter = 0;
        float gritHoldL = 0.0f, gritHoldR = 0.0f;

        // Pre-allocated delay buffer (stereo, up to 2 seconds)
        std::vector<float> delayL;
        std::vector<float> delayR;
        size_t delayWrite = 0;

        // Lightweight Schroeder reverb comb buffers
        std::vector<float> combL1, combR1, combL2, combR2;
        size_t combPos1 = 0, combPos2 = 0;
        float revLpL = 0.0f, revLpR = 0.0f;

        // Stereo flanger delay buffer (~20 ms max)
        std::vector<float> flangeL, flangeR;
        size_t flangeWrite = 0;
        double flangePhase = 0.0;

        // Tempo-synced stutter capture/repeat buffer (up to 1 second)
        std::vector<float> stutterL, stutterR;
        size_t stutterWrite = 0;
        size_t stutterRead = 0;
        size_t stutterLen = 0;
        bool stutterActive = false;

        DeckState();
        ~DeckState();
    };

    static double estimateBpm(const juce::AudioBuffer<float>& buf, double sr);
    static double estimateBeatOffset(const juce::AudioBuffer<float>& buf, double sr, double bpm);
    static std::vector<float> buildOverview(const juce::AudioBuffer<float>& buf, int numBins);
    static void updatePeakAtomic(std::atomic<float>& target, float value) noexcept;

    double hostSampleRate = 44100.0;
    std::array<DeckState, kNumDecks> decks;
    std::atomic<int> masterDeck { -1 }; // -1 = OFF
    std::atomic<float> crossfader { 0.0f };
    std::atomic<float> masterGain { 1.0f };
    std::atomic<float> masterPeakL { 0.0f };
    std::atomic<float> masterPeakR { 0.0f };
    std::atomic<float> hpPeakL { 0.0f };
    std::atomic<float> hpPeakR { 0.0f };
    std::atomic<float> hpPeakL { 0.0f };
    std::atomic<float> hpPeakR { 0.0f };
    std::atomic<float> headphoneGain { 1.0f };

    // Live stereo image scope ring buffer
    std::array<float, kScopePoints> scopeL {};
    std::array<float, kScopePoints> scopeR {};
    std::atomic<size_t> scopeWrite { 0 };
    std::atomic<float> stereoCorr { 0.0f };

    // Background WAV recorder
    juce::TimeSliceThread recordThread { "DustyDeckRecorder" };
    juce::SpinLock recordLock;
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> recordWriter;
    std::atomic<bool> recording { false };
    std::atomic<juce::int64> recordSamples { 0 };
    juce::String lastRecordPath;

    juce::SpinLock previewLock;
    std::shared_ptr<DustyDeckAudioData> previewAudio;
    std::atomic<bool> previewPlaying { false };
    std::atomic<double> previewPos { 0.0 };
    juce::String previewPath;
};
} // namespace studio
