#include "PlasticGenEngine.h"
#include "StudioEngine.h"

#include <algorithm>
#include <cmath>

namespace studio
{
namespace plasticgen
{

namespace
{
inline float linToDb(float lin)
{
    return (lin <= 1.0e-5f) ? -90.0f : juce::jmax(-90.0f, 20.0f * std::log10(lin));
}

inline float dbToLin(float db)
{
    return (db <= -90.0f) ? 0.0f : std::pow(10.0f, db / 20.0f);
}
} // namespace

GenreTargetProfile getGenreProfile(Genre g)
{
    switch (g)
    {
        case Genre::Rock:        return { "Rock",        0.21f, 0.24f, 0.35f, 0.20f, 10.0f, -19.0f, false };
        case Genre::Pop:         return { "Pop",         0.27f, 0.20f, 0.28f, 0.25f,  9.0f, -20.5f, true  };
        case Genre::Electronic:  return { "Electronic",  0.32f, 0.18f, 0.25f, 0.25f,  7.5f, -21.0f, true  };
        case Genre::Techno:      return { "Techno",      0.37f, 0.19f, 0.22f, 0.22f,  7.0f, -21.5f, true  };
        case Genre::House:       return { "House",       0.34f, 0.18f, 0.24f, 0.24f,  7.5f, -21.0f, true  };
        case Genre::Trance:      return { "Trance",      0.31f, 0.17f, 0.26f, 0.26f,  7.0f, -21.5f, true  };
        case Genre::RnB:         return { "R&B",         0.33f, 0.21f, 0.24f, 0.22f,  9.0f, -20.0f, true  };
        case Genre::Dubstep:     return { "Dubstep",     0.38f, 0.17f, 0.24f, 0.21f,  5.5f, -22.0f, true  };
        case Genre::DrumAndBass: return { "Drum & Bass", 0.36f, 0.17f, 0.24f, 0.23f,  6.0f, -21.5f, true  };
        case Genre::Electro:     return { "Electro",     0.33f, 0.18f, 0.25f, 0.24f,  6.5f, -21.0f, true  };
        case Genre::HipHop:      return { "Hip-Hop",     0.37f, 0.20f, 0.22f, 0.21f,  8.0f, -20.5f, true  };
        case Genre::Hardcore:    return { "Hardcore",    0.34f, 0.21f, 0.26f, 0.19f,  5.0f, -21.0f, true  };
        default:                 return { "Electronic",  0.32f, 0.18f, 0.25f, 0.25f,  7.5f, -21.0f, true  };
    }
}

juce::StringArray getGenreNames()
{
    return {
        "Rock", "Pop", "Electronic", "Techno", "House", "Trance",
        "R&B", "Dubstep", "Drum & Bass", "Electro", "Hip-Hop", "Hardcore"
    };
}


juce::StringArray getMoodNames()
{
    return { "Neutral", "Dark", "Uplifting", "Aggressive", "Minimal", "Chill" };
}

PurposeTarget getPurposeTarget(UsePurpose p)
{
    switch (p)
    {
        case UsePurpose::Club:      return { "Club / DJ (-7 LUFS)",    -7.0f,  -0.3f };
        case UsePurpose::Broadcast: return { "Broadcast (-23 LUFS)",  -23.0f,  -1.0f };
        case UsePurpose::Demo:      return { "Rough Demo (-12 LUFS)", -12.0f,  -0.5f };
        case UsePurpose::Streaming:
        default:                    return { "Streaming (-14 LUFS)",  -14.0f,  -1.0f };
    }
}

juce::StringArray getPurposeNames()
{
    return {
        "Streaming (-14 LUFS)",
        "Club / DJ (-7 LUFS)",
        "Broadcast (-23 LUFS)",
        "Rough Demo (-12 LUFS)"
    };
}

juce::StringArray getRoleNames()
{
    return {
        "Auto", "Kick / Drums", "Bass / Sub", "Chords / Keys",
        "Lead / Synth", "Vocals", "FX / Ambience"
    };
}

const char* getSectionName(ComposeSectionType t)
{
    switch (t)
    {
        case ComposeSectionType::Intro:      return "Intro";
        case ComposeSectionType::Verse:      return "Verse";
        case ComposeSectionType::Build:      return "Build";
        case ComposeSectionType::DropChorus: return "Drop/Chorus";
        case ComposeSectionType::Breakdown:  return "Breakdown";
        case ComposeSectionType::Outro:      return "Outro";
        default:                             return "Section";
    }
}

//==============================================================================
void PlasticGenEngine::BandSplitState::prepare(double sr, int blockSize)
{
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sr > 1000.0 ? sr : 48000.0;
    spec.maximumBlockSize = static_cast<juce::uint32>(juce::jmax(1, blockSize));
    spec.numChannels = 1;

    lp100.prepare(spec);
    lp100.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
    lp100.setCutoffFrequency(100.0f);
    lp100.reset();

    lp400.prepare(spec);
    lp400.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
    lp400.setCutoffFrequency(400.0f);
    lp400.reset();

    lp3000.prepare(spec);
    lp3000.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
    lp3000.setCutoffFrequency(3000.0f);
    lp3000.reset();

    for (auto& f : mudCutEq)
    {
        f.prepare(spec);
        f.reset();
    }
    for (auto& f : airShelfEq)
    {
        f.prepare(spec);
        f.reset();
    }

    lastAppliedMudDb = 0.0f;
    lastAppliedAirDb = 0.0f;
    updateEq(spec.sampleRate, 0.0f, 0.0f);

    smoothedGainLin.reset(spec.sampleRate, 0.05);
    smoothedGainLin.setCurrentAndTargetValue(1.0f);
    smoothedWidth.reset(spec.sampleRate, 0.05);
    smoothedWidth.setCurrentAndTargetValue(1.0f);

    activeMidiNotes = 0;
    smoothedNotesPerSec = 0.0f;
    lastMidiPitchAvg = 60.0f;
    prepared = true;
}

void PlasticGenEngine::BandSplitState::updateEq(double sr, float mudDb, float airDb)
{
    if (std::abs(mudDb - lastAppliedMudDb) > 0.05f || !prepared)
    {
        auto c = juce::dsp::IIR::Coefficients<float>::makePeakFilter(
            sr, 250.0f, 1.4f, dbToLin(mudDb));
        for (auto& f : mudCutEq)
            f.coefficients = c;
        lastAppliedMudDb = mudDb;
    }

    if (std::abs(airDb - lastAppliedAirDb) > 0.05f || !prepared)
    {
        auto c = juce::dsp::IIR::Coefficients<float>::makeHighShelf(
            sr, 4000.0f, 0.707f, dbToLin(airDb));
        for (auto& f : airShelfEq)
            f.coefficients = c;
        lastAppliedAirDb = airDb;
    }
}

void PlasticGenEngine::BandSplitState::applyAndMeasure(
    juce::AudioBuffer<float>& buffer, double sr,
    bool applyCorrections, float targetGainDb,
    float targetMudDb, float targetAirDb, float targetWidth,
    float& rmsDbOut, float& peakDbOut, float& corrOut, float& widthOut,
    float& subDbOut, float& lowMidDbOut,
    float& highMidDbOut, float& highDbOut)
{
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0)
        return;

    if (!prepared)
        prepare(sr, juce::jmax(512, numSamples));

    // 1. Measure pre-correction telemetry on input buffer.
    double sumSq = 0.0;
    double sumLL = 0.0, sumRR = 0.0, sumLR = 0.0, sumMidSq = 0.0, sumSideSq = 0.0;
    double subSq = 0.0, lowMidSq = 0.0, highMidSq = 0.0, highSq = 0.0;
    float peak = 0.0f;

    const float* chL = buffer.getReadPointer(0);
    const float* chR = (numCh > 1) ? buffer.getReadPointer(1) : chL;

    for (int i = 0; i < numSamples; ++i)
    {
        const float l = chL[i];
        const float r = chR[i];
        const float mono = 0.5f * (l + r);

        peak = juce::jmax(peak, std::abs(l), std::abs(r));
        sumSq += static_cast<double>(mono) * static_cast<double>(mono);
        sumLL += static_cast<double>(l) * static_cast<double>(l);
        sumRR += static_cast<double>(r) * static_cast<double>(r);
        sumLR += static_cast<double>(l) * static_cast<double>(r);
        const float side = 0.5f * (l - r);
        sumMidSq += static_cast<double>(mono) * static_cast<double>(mono);
        sumSideSq += static_cast<double>(side) * static_cast<double>(side);

        const float b100 = lp100.processSample(0, mono);
        const float b400 = lp400.processSample(0, mono);
        const float b3k = lp3000.processSample(0, mono);
        const float lowMid = b400 - b100;
        const float highMid = b3k - b400;
        const float high = mono - b3k;

        subSq += static_cast<double>(b100) * static_cast<double>(b100);
        lowMidSq += static_cast<double>(lowMid) * static_cast<double>(lowMid);
        highMidSq += static_cast<double>(highMid) * static_cast<double>(highMid);
        highSq += static_cast<double>(high) * static_cast<double>(high);
    }

    const double invN = 1.0 / static_cast<double>(numSamples);
    rmsDbOut = linToDb(static_cast<float>(std::sqrt(sumSq * invN)));
    peakDbOut = linToDb(peak);

    const double denom = std::sqrt(sumLL * sumRR);
    corrOut = (denom > 1.0e-9)
                  ? juce::jlimit(-1.0f, 1.0f, static_cast<float>(sumLR / denom))
                  : 1.0f;
    widthOut = juce::jlimit(0.0f, 1.0f,
                            static_cast<float>(std::sqrt(sumSideSq / (sumMidSq + sumSideSq + 1.0e-9))));

    subDbOut = linToDb(static_cast<float>(std::sqrt(subSq * invN)));
    lowMidDbOut = linToDb(static_cast<float>(std::sqrt(lowMidSq * invN)));
    highMidDbOut = linToDb(static_cast<float>(std::sqrt(highMidSq * invN)));
    highDbOut = linToDb(static_cast<float>(std::sqrt(highSq * invN)));

    // 2. Apply smoothed Auto-Correct DSP when active.
    if (applyCorrections)
    {
        updateEq(sr, targetMudDb, targetAirDb);
        smoothedGainLin.setTargetValue(dbToLin(targetGainDb));
        smoothedWidth.setTargetValue(juce::jlimit(0.0f, 1.5f, targetWidth));
    }
    else
    {
        updateEq(sr, 0.0f, 0.0f);
        smoothedGainLin.setTargetValue(1.0f);
        smoothedWidth.setTargetValue(1.0f);
    }

    const bool needEq = (std::abs(lastAppliedMudDb) > 0.05f || std::abs(lastAppliedAirDb) > 0.05f);
    const bool needGain = smoothedGainLin.isSmoothing() || std::abs(smoothedGainLin.getTargetValue() - 1.0f) > 1.0e-3f;
    const bool needWidth = (numCh > 1) && (smoothedWidth.isSmoothing() || std::abs(smoothedWidth.getTargetValue() - 1.0f) > 1.0e-3f);

    if (!needEq && !needGain && !needWidth)
        return;

    float* wL = buffer.getWritePointer(0);
    float* wR = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        float l = wL[i];
        float r = (wR != nullptr) ? wR[i] : l;

        if (needEq)
        {
            if (std::abs(lastAppliedMudDb) > 0.05f)
            {
                l = mudCutEq[0].processSample(l);
                r = (wR != nullptr) ? mudCutEq[1].processSample(r) : l;
            }
            if (std::abs(lastAppliedAirDb) > 0.05f)
            {
                l = airShelfEq[0].processSample(l);
                r = (wR != nullptr) ? airShelfEq[1].processSample(r) : l;
            }
        }

        if (needWidth && wR != nullptr)
        {
            const float w = smoothedWidth.getNextValue();
            const float mid = 0.5f * (l + r);
            const float side = 0.5f * (l - r) * w;
            l = mid + side;
            r = mid - side;
        }
        else
        {
            (void) smoothedWidth.getNextValue();
        }

        const float g = smoothedGainLin.getNextValue();
        wL[i] = l * g;
        if (wR != nullptr)
            wR[i] = r * g;
    }
}

//==============================================================================
PlasticGenEngine::PlasticGenEngine()
{
    for (auto& s : laneSlots)
    {
        for (auto& e : s.sectionEnergy) e.store(0.0f);
        for (auto& d : s.sectionMidiDensity) d.store(0.0f);
        for (auto& p : s.sectionAvgPitch) p.store(0.0f);
    }
    aggregatedTimeline.fill(0.0f);
    prepare(48000.0, 512);
}

void PlasticGenEngine::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate > 1000.0 ? sampleRate : 48000.0;
    const int bs = juce::jmax(64, maxBlockSize);

    for (auto& d : laneDsp)
        d.prepare(currentSampleRate, bs);

    masterDsp.prepare(currentSampleRate, bs);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = currentSampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32>(bs);
    spec.numChannels = 2;
    masterLimiter.prepare(spec);
    masterLimiter.setRelease(80.0f);
    masterLimiter.setThreshold(-1.0f);
    masterLimiter.reset();
}

void PlasticGenEngine::processLane(int laneIndex, juce::AudioBuffer<float>& buffer,
                                   const juce::MidiBuffer& midi, double startBeat,
                                   double beatsPerBar, bool isPlaying)
{
    if (laneIndex < 0 || laneIndex >= kMaxLanes)
        return;

    auto& slot = laneSlots[static_cast<size_t>(laneIndex)];
    auto& dsp = laneDsp[static_cast<size_t>(laneIndex)];

    // Track MIDI telemetry from this block.
    int noteOns = 0;
    float pitchSum = 0.0f, velSum = 0.0f;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn() && m.getVelocity() > 0)
        {
            ++dsp.activeMidiNotes;
            ++noteOns;
            pitchSum += static_cast<float>(m.getNoteNumber());
            velSum += m.getFloatVelocity();
            slot.hasSeenMidi.store(true);
        }
        else if (m.isNoteOff() || (m.isNoteOn() && m.getVelocity() == 0))
        {
            dsp.activeMidiNotes = juce::jmax(0, dsp.activeMidiNotes - 1);
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff())
        {
            dsp.activeMidiNotes = 0;
        }
    }

    const float blockSec = juce::jmax(1.0e-4f, static_cast<float>(buffer.getNumSamples()) / static_cast<float>(currentSampleRate));
    const float instNps = static_cast<float>(noteOns) / blockSec;
    dsp.smoothedNotesPerSec = dsp.smoothedNotesPerSec * 0.90f + instNps * 0.10f;
    if (noteOns > 0)
    {
        dsp.lastMidiPitchAvg = pitchSum / static_cast<float>(noteOns);
        dsp.lastMidiVelAvg = velSum / static_cast<float>(noteOns);
    }

    slot.midiNotesPerSec.store(dsp.smoothedNotesPerSec);
    slot.midiPolyphony.store(static_cast<float>(dsp.activeMidiNotes));
    slot.midiAvgPitch.store(dsp.lastMidiPitchAvg);
    slot.midiAvgVelocity.store(dsp.lastMidiVelAvg);

    const bool apply = globalAutoCorrect.load() && slot.allowAutoCorrect.load();
    float rmsDb = -90.0f, peakDb = -90.0f, corr = 1.0f, width = 0.0f;
    float subDb = -90.0f, lowMidDb = -90.0f, highMidDb = -90.0f, highDb = -90.0f;

    dsp.applyAndMeasure(buffer, currentSampleRate, apply,
                        slot.cmdGainTrimDb.load(),
                        slot.cmdLowMidCutDb.load(),
                        slot.cmdHighShelfDb.load(),
                        slot.cmdStereoWidthScale.load(),
                        rmsDb, peakDb, corr, width,
                        subDb, lowMidDb, highMidDb, highDb);

    slot.rmsDb.store(rmsDb);
    slot.peakDb.store(peakDb);
    slot.stereoCorrelation.store(corr);
    slot.stereoWidth.store(width);
    slot.bandSubDb.store(subDb);
    slot.bandLowMidDb.store(lowMidDb);
    slot.bandHighMidDb.store(highMidDb);
    slot.bandHighDb.store(highDb);

    if (isPlaying && beatsPerBar > 0.1 && startBeat >= 0.0)
    {
        const double bar = startBeat / beatsPerBar;
        const int secIdx = juce::jlimit(0, kMaxSections - 1, static_cast<int>(bar / 4.0));
        const float energyLin = dbToLin(rmsDb);
        const auto sIdx = static_cast<size_t>(secIdx);

        const float prevE = slot.sectionEnergy[sIdx].load();
        slot.sectionEnergy[sIdx].store(prevE * 0.85f + energyLin * 0.15f);

        const float prevD = slot.sectionMidiDensity[sIdx].load();
        slot.sectionMidiDensity[sIdx].store(prevD * 0.85f + dsp.smoothedNotesPerSec * 0.15f);

        if (slot.hasSeenMidi.load())
            slot.sectionAvgPitch[sIdx].store(dsp.lastMidiPitchAvg);

        int prevMax = slot.highestSectionSeen.load();
        if (secIdx > prevMax)
            slot.highestSectionSeen.store(secIdx);
    }
}

void PlasticGenEngine::processMaster(juce::AudioBuffer<float>& buffer)
{
    const bool apply = globalAutoCorrect.load();
    float rmsDb = -90.0f, peakDb = -90.0f, corr = 1.0f, width = 0.0f;
    float subDb = -90.0f, lowMidDb = -90.0f, highMidDb = -90.0f, highDb = -90.0f;

    masterDsp.applyAndMeasure(buffer, currentSampleRate, apply,
                              masterCmdGainDb.load(),
                              masterCmdMudDb.load(),
                              masterCmdAirDb.load(),
                              1.0f,
                              rmsDb, peakDb, corr, width,
                              subDb, lowMidDb, highMidDb, highDb);

    if (apply && masterCmdLimiterOn.load() && buffer.getNumChannels() > 0 && buffer.getNumSamples() > 0)
    {
        masterLimiter.setThreshold(masterCmdCeilingDb.load());
        juce::dsp::AudioBlock<float> block(buffer);
        juce::dsp::ProcessContextReplacing<float> ctx(block);
        masterLimiter.process(ctx);
    }

    masterRmsDb.store(rmsDb);
    masterPeakDb.store(peakDb);
    masterCorr.store(corr);
    masterWidth.store(width);
    masterSubDb.store(subDb);
    masterLowMidDb.store(lowMidDb);
    masterHighMidDb.store(highMidDb);
    masterHighDb.store(highDb);
}

void PlasticGenEngine::setLaneRoleOverride(int laneIndex, TrackRole role)
{
    if (laneIndex >= 0 && laneIndex < kMaxLanes)
        laneSlots[static_cast<size_t>(laneIndex)].roleOverride.store(static_cast<int>(role));
}

TrackRole PlasticGenEngine::getLaneRoleOverride(int laneIndex) const
{
    if (laneIndex >= 0 && laneIndex < kMaxLanes)
        return static_cast<TrackRole>(laneSlots[static_cast<size_t>(laneIndex)].roleOverride.load());
    return TrackRole::Auto;
}

void PlasticGenEngine::setLaneAllowAutoCorrect(int laneIndex, bool allow)
{
    if (laneIndex >= 0 && laneIndex < kMaxLanes)
        laneSlots[static_cast<size_t>(laneIndex)].allowAutoCorrect.store(allow);
}

bool PlasticGenEngine::getLaneAllowAutoCorrect(int laneIndex) const
{
    if (laneIndex >= 0 && laneIndex < kMaxLanes)
        return laneSlots[static_cast<size_t>(laneIndex)].allowAutoCorrect.load();
    return true;
}

TrackRole PlasticGenEngine::inferRole(const LaneSlot& s) const
{
    const auto explicitRole = static_cast<TrackRole>(s.roleOverride.load());
    if (explicitRole != TrackRole::Auto)
        return explicitRole;

    if (s.hasSeenMidi.load() && s.midiAvgPitch.load() < 48.0f && s.midiPolyphony.load() <= 1.5f)
        return TrackRole::BassSub;
    if (s.bandSubDb.load() > s.bandHighMidDb.load() + 4.0f)
        return TrackRole::BassSub;
    if (s.midiPolyphony.load() >= 2.5f)
        return TrackRole::ChordsKeys;
    if (s.bandHighMidDb.load() > s.bandSubDb.load() + 6.0f)
        return TrackRole::LeadSynth;

    return TrackRole::ChordsKeys;
}

void PlasticGenEngine::resetTimeline()
{
    for (auto& s : laneSlots)
    {
        s.highestSectionSeen.store(-1);
        for (auto& e : s.sectionEnergy) e.store(0.0f);
        for (auto& d : s.sectionMidiDensity) d.store(0.0f);
        for (auto& p : s.sectionAvgPitch) p.store(0.0f);
    }
    const juce::ScopedLock sl(analysisLock);
    aggregatedTimeline.fill(0.0f);
    maxSectionSeen = -1;
}

void PlasticGenEngine::runAnalysis(const StudioEngine& engine)
{
    const auto genre = getGenre();
    const auto mood = getMood();
    const auto purpose = getPurpose();
    const auto profile = getGenreProfile(genre);
    const auto pTarget = getPurposeTarget(purpose);

    const int numLanes = juce::jmin(engine.getNumLanes(), kMaxLanes);
    std::vector<SuggestionItem> nextSuggestions;
    std::array<float, kMaxSections> timelineEnergy {};
    int highestSec = -1;

    int activeAudioLanes = 0;
    int lowMidMaskCount = 0;
    float sumSub = 0.0f, sumLowMid = 0.0f, sumHighMid = 0.0f, sumHigh = 0.0f;

    for (int i = 0; i < numLanes; ++i)
    {
        auto& s = laneSlots[static_cast<size_t>(i)];
        const auto* lane = engine.getLane(i);
        const juce::String name = (lane != nullptr) ? lane->name : ("Lane " + juce::String(i + 1));
        const auto role = inferRole(s);
        s.resolvedRole.store(static_cast<int>(role));

        highestSec = juce::jmax(highestSec, s.highestSectionSeen.load());
        for (int sec = 0; sec < kMaxSections; ++sec)
            timelineEnergy[static_cast<size_t>(sec)] += s.sectionEnergy[static_cast<size_t>(sec)].load();

        const float rms = s.rmsDb.load();
        const float peak = s.peakDb.load();
        if (rms > -75.0f || peak > -75.0f)
            ++activeAudioLanes;

        const float sub = s.bandSubDb.load();
        const float lowMid = s.bandLowMidDb.load();
        const float highMid = s.bandHighMidDb.load();
        const float high = s.bandHighDb.load();

        sumSub += dbToLin(sub);
        sumLowMid += dbToLin(lowMid);
        sumHighMid += dbToLin(highMid);
        sumHigh += dbToLin(high);

        // Gain staging / headroom
        float gainTrim = 0.0f;
        if (peak > -0.5f)
        {
            gainTrim = juce::jlimit(-9.0f, -1.5f, -3.0f - peak);
            nextSuggestions.push_back({
                SuggestionItem::Category::Mixing,
                name + ": Clipping Detected (" + juce::String(peak, 1) + " dBFS)",
                "Trimming lane by " + juce::String(gainTrim, 1) + " dB to protect headroom."
            });
        }
        else if (rms > -70.0f)
        {
            float targetRms = -18.0f;
            if (role == TrackRole::KickDrums || role == TrackRole::Vocals)
                targetRms = -15.0f;
            else if (role == TrackRole::FXAmbience)
                targetRms = -24.0f;
            gainTrim = juce::jlimit(-6.0f, 6.0f, (targetRms - rms) * 0.5f);
        }

        // 250 Hz mud de-masking (mood-adjusted threshold)
        const float moodMudOffset = (mood == Mood::Dark) ? 0.8f
                                  : (mood == Mood::Aggressive) ? -0.8f
                                  : (mood == Mood::Minimal) ? -0.4f : 0.0f;
        const float effectiveMudDb = profile.maxLowMidMudDb + moodMudOffset;
        float mudCut = 0.0f;
        if (lowMid > effectiveMudDb && role != TrackRole::BassSub)
        {
            ++lowMidMaskCount;
            mudCut = juce::jlimit(-4.5f, -1.0f, (effectiveMudDb - lowMid) * 0.6f);
        }

        // Stereo bass & phase check
        float widthScale = 1.0f;
        const float corr = s.stereoCorrelation.load();
        if (profile.requiresTightMonoSub
            && (role == TrackRole::BassSub || role == TrackRole::KickDrums)
            && corr < 0.75f && rms > -65.0f)
        {
            widthScale = 0.30f;
            nextSuggestions.push_back({
                SuggestionItem::Category::Mixing,
                name + ": Stereo Low-End Phase Issue",
                "Correlation is " + juce::String(corr, 2)
                    + ". Narrowing width for tight " + juce::String(profile.name) + " bass punch."
            });
        }
        else if (corr < 0.1f && rms > -60.0f)
        {
            widthScale = 0.70f;
            nextSuggestions.push_back({
                SuggestionItem::Category::Mixing,
                name + ": Out-of-Phase Risk",
                "Stereo correlation < 0.10. Reduce stereo widening to avoid mono cancellation."
            });
        }

        // Air / presence tilt (genre + mood)
        const float moodAirOffset = (mood == Mood::Uplifting) ? 1.2f
                                  : (mood == Mood::Dark) ? -0.8f
                                  : (mood == Mood::Chill) ? -0.6f : 0.0f;
        float airTilt = 0.0f;
        if ((role == TrackRole::Vocals || role == TrackRole::LeadSynth)
            && high < highMid - 7.5f && rms > -65.0f)
        {
            const float baseAir = (genre == Genre::Trance || genre == Genre::Pop || genre == Genre::House) ? 2.5f : 1.5f;
            airTilt = juce::jlimit(-1.5f, 4.0f, baseAir + moodAirOffset);
        }

        s.cmdGainTrimDb.store(gainTrim);
        s.cmdLowMidCutDb.store(mudCut);
        s.cmdHighShelfDb.store(airTilt);
        s.cmdStereoWidthScale.store(widthScale);
    }

    if (numLanes == 0)
    {
        nextSuggestions.push_back({
            SuggestionItem::Category::Arrangement,
            "No Lanes Found",
            "Add lanes in the Arranger or SEQ page to analyze telemetry and compose songs."
        });
    }
    else if (activeAudioLanes == 0)
    {
        nextSuggestions.push_back({
            SuggestionItem::Category::Arrangement,
            "Waiting for Audio Playback",
            "Press Play so PlasticGen can measure live RMS, spectral balance, and arrangement contrast."
        });
    }

    if (lowMidMaskCount >= 2)
    {
        nextSuggestions.push_back({
            SuggestionItem::Category::Mixing,
            "Multi-Lane 250 Hz Masking (" + juce::String(lowMidMaskCount) + " Lanes)",
            "Multiple instruments collide in 100-400 Hz. Auto-Correct carves surgical 250 Hz cuts to clear room for bass & kick."
        });
    }

    // Whole-song arrangement & MIDI inspection
    if (highestSec >= 1)
    {
        float minSec = 9999.0f, maxSec = 0.0f;
        int activeSecs = 0;

        for (int sec = 0; sec <= highestSec; ++sec)
        {
            const float e = timelineEnergy[static_cast<size_t>(sec)];
            if (e > 0.0001f)
            {
                minSec = juce::jmin(minSec, e);
                maxSec = juce::jmax(maxSec, e);
                ++activeSecs;
            }

            int lowPitchMidiCount = 0;
            int denseMidiCount = 0;
            for (int i = 0; i < numLanes; ++i)
            {
                const auto& s = laneSlots[static_cast<size_t>(i)];
                if (!s.hasSeenMidi.load()) continue;
                const float dens = s.sectionMidiDensity[static_cast<size_t>(sec)].load();
                const float pitch = s.sectionAvgPitch[static_cast<size_t>(sec)].load();
                if (dens > 0.2f && pitch > 1.0f && pitch < 50.0f) ++lowPitchMidiCount;
                if (dens > 6.5f) ++denseMidiCount;
            }

            if (lowPitchMidiCount >= 2)
            {
                const int bar = sec * 4 + 1;
                nextSuggestions.push_back({
                    SuggestionItem::Category::Arrangement,
                    "Low-Register MIDI Clash (Bars " + juce::String(bar) + "-" + juce::String(bar + 3) + ")",
                    "2+ MIDI lanes play below D3 together. Transpose chords/leads up +12 st or remove lowest root notes."
                });
            }
            if (denseMidiCount >= 3)
            {
                const int bar = sec * 4 + 1;
                nextSuggestions.push_back({
                    SuggestionItem::Category::Arrangement,
                    "Rhythmic Overcrowding (Bars " + juce::String(bar) + "-" + juce::String(bar + 3) + ")",
                    "3+ MIDI lanes trigger rapid notes at once. Simplify secondary arps or percussion to keep the groove clean."
                });
            }
        }

        if (activeSecs >= 2 && minSec > 0.0f)
        {
            const float contrastDb = 20.0f * std::log10(maxSec / minSec);
            if (contrastDb < 3.5f)
            {
                nextSuggestions.push_back({
                    SuggestionItem::Category::Arrangement,
                    "Flat Arrangement Energy Contrast (" + juce::String(contrastDb, 1) + " dB)",
                    "Breakdowns/verses and drops/choruses have nearly identical energy. Drop layers before transitions for stronger impact."
                });
            }
        }
    }

    // Genre spectral balance check
    if (activeAudioLanes > 0)
    {
        const float total = sumSub + sumLowMid + sumHighMid + sumHigh + 1.0e-6f;
        const float subRatio = sumSub / total;
        const float airRatio = sumHigh / total;

        if (subRatio < profile.targetSubRatio * 0.55f)
        {
            nextSuggestions.push_back({
                SuggestionItem::Category::Arrangement,
                "Low Sub Energy for " + juce::String(profile.name),
                "Sub (<100 Hz) is only " + juce::String(subRatio * 100.0f, 0) + "% (target ~"
                    + juce::String(profile.targetSubRatio * 100.0f, 0) + "%). Strengthen sub bass or kick fundamental."
            });
        }
        if (airRatio < profile.targetAirRatio * 0.55f)
        {
            nextSuggestions.push_back({
                SuggestionItem::Category::Mixing,
                "Dark Top-End for " + juce::String(profile.name),
                "Air (>3 kHz) is underrepresented. Auto-Correct boosts 4 kHz presence on leads/vocals & master."
            });
        }
    }

    // Master bus analysis
    const float mRms = masterRmsDb.load();
    const float mPeak = masterPeakDb.load();
    const float crest = mPeak - mRms;

    float mGain = 0.0f;
    if (mRms > -70.0f)
    {
        const float moodLoudnessOffset = (mood == Mood::Chill) ? -2.0f
                                       : (mood == Mood::Aggressive) ? 1.0f : 0.0f;
        mGain = juce::jlimit(-8.0f, 10.0f, (pTarget.targetLufsApprox + moodLoudnessOffset) - mRms);
        nextSuggestions.push_back({
            SuggestionItem::Category::Mastering,
            "Master Loudness Target: " + juce::String(pTarget.name),
            "Master RMS is " + juce::String(mRms, 1) + " dBFS. Applying "
                + juce::String(mGain, 1) + " dB gain + "
                + juce::String(pTarget.limiterCeilingDb, 1) + " dBTP limiter."
        });
    }

    if (mRms > -50.0f && crest < profile.idealCrestDb - 3.5f)
    {
        nextSuggestions.push_back({
            SuggestionItem::Category::Mastering,
            "Over-Compressed Mix for " + juce::String(profile.name),
            "Crest factor is " + juce::String(crest, 1) + " dB (genre target ~"
                + juce::String(profile.idealCrestDb, 1) + " dB). Relax bus compression for punchier transients."
        });
    }

    const float mSub = dbToLin(masterSubDb.load());
    const float mLowMid = dbToLin(masterLowMidDb.load());
    const float mHighMid = dbToLin(masterHighMidDb.load());
    const float mHigh = dbToLin(masterHighDb.load());
    const float mSum = mSub + mLowMid + mHighMid + mHigh + 1.0e-6f;

    masterCmdGainDb.store(mGain);
    masterCmdMudDb.store((mLowMid / mSum > profile.targetLowMidRatio + 0.05f) ? -1.5f : 0.0f);
    masterCmdAirDb.store((mHigh / mSum < profile.targetAirRatio - 0.05f) ? 1.8f : 0.0f);
    masterCmdCeilingDb.store(pTarget.limiterCeilingDb);
    masterCmdLimiterOn.store(mRms > -70.0f);

    const juce::ScopedLock sl(analysisLock);
    suggestions = std::move(nextSuggestions);
    aggregatedTimeline = timelineEnergy;
    maxSectionSeen = highestSec;
}

std::vector<SuggestionItem> PlasticGenEngine::getSuggestions() const
{
    const juce::ScopedLock sl(analysisLock);
    return suggestions;
}

std::array<float, kMaxSections> PlasticGenEngine::getAggregatedTimeline() const
{
    const juce::ScopedLock sl(analysisLock);
    return aggregatedTimeline;
}

int PlasticGenEngine::getMaxSectionSeen() const
{
    const juce::ScopedLock sl(analysisLock);
    return maxSectionSeen;
}

std::vector<LaneTelemetrySnapshot> PlasticGenEngine::getLaneSnapshots(int numLanes) const
{
    const int n = juce::jlimit(0, kMaxLanes, numLanes);
    std::vector<LaneTelemetrySnapshot> out;
    out.reserve(static_cast<size_t>(n));

    for (int i = 0; i < n; ++i)
    {
        const auto& s = laneSlots[static_cast<size_t>(i)];
        LaneTelemetrySnapshot snap;
        snap.laneIndex = i;
        snap.resolvedRole = static_cast<TrackRole>(s.resolvedRole.load());
        snap.roleOverride = static_cast<TrackRole>(s.roleOverride.load());
        snap.allowAutoCorrect = s.allowAutoCorrect.load();
        snap.rmsDb = s.rmsDb.load();
        snap.peakDb = s.peakDb.load();
        snap.stereoCorrelation = s.stereoCorrelation.load();
        snap.stereoWidth = s.stereoWidth.load();
        snap.bandSubDb = s.bandSubDb.load();
        snap.bandLowMidDb = s.bandLowMidDb.load();
        snap.bandHighMidDb = s.bandHighMidDb.load();
        snap.bandHighDb = s.bandHighDb.load();
        snap.cmdGainTrimDb = s.cmdGainTrimDb.load();
        snap.cmdLowMidCutDb = s.cmdLowMidCutDb.load();
        snap.cmdHighShelfDb = s.cmdHighShelfDb.load();
        snap.cmdStereoWidthScale = s.cmdStereoWidthScale.load();
        out.push_back(snap);
    }
    return out;
}

MasterTelemetrySnapshot PlasticGenEngine::getMasterSnapshot() const
{
    MasterTelemetrySnapshot m;
    m.rmsDb = masterRmsDb.load();
    m.peakDb = masterPeakDb.load();
    m.crestDb = juce::jmax(0.0f, m.peakDb - m.rmsDb);
    m.stereoCorrelation = masterCorr.load();
    m.stereoWidth = masterWidth.load();
    m.bandSubDb = masterSubDb.load();
    m.bandLowMidDb = masterLowMidDb.load();
    m.bandHighMidDb = masterHighMidDb.load();
    m.bandHighDb = masterHighDb.load();
    m.cmdGainTrimDb = masterCmdGainDb.load();
    m.cmdLowMidCutDb = masterCmdMudDb.load();
    m.cmdHighShelfDb = masterCmdAirDb.load();
    m.cmdCeilingDb = masterCmdCeilingDb.load();
    m.limiterActive = globalAutoCorrect.load() && masterCmdLimiterOn.load();
    return m;
}

std::vector<ComposeSectionInfo> PlasticGenEngine::getLastComposePlan() const
{
    const juce::ScopedLock sl(analysisLock);
    return lastComposePlan;
}

uint8_t PlasticGenEngine::computeMaskForRole(Genre genre, Mood mood, TrackRole role,
                                             ComposeSectionType sec, int occurrenceIndex)
{
    if (role == TrackRole::MasterBus)
        return SectionFlags::Active;

    const bool isDanceOrBass =
        (genre == Genre::Electronic || genre == Genre::Techno || genre == Genre::House
         || genre == Genre::Trance || genre == Genre::Dubstep || genre == Genre::DrumAndBass
         || genre == Genre::Electro || genre == Genre::Hardcore);

    const bool isUrban = (genre == Genre::HipHop || genre == Genre::RnB);

    auto computeBase = [&]() -> uint8_t
    {
    switch (sec)
    {
        case ComposeSectionType::Intro:
            if (isDanceOrBass)
            {
                if (role == TrackRole::KickDrums || role == TrackRole::FXAmbience)
                    return SectionFlags::Active | SectionFlags::BuildHPF;
                if (role == TrackRole::ChordsKeys && genre == Genre::Trance)
                    return SectionFlags::Active;
                return 0;
            }
            if (role == TrackRole::ChordsKeys || role == TrackRole::FXAmbience || role == TrackRole::LeadSynth)
                return SectionFlags::Active;
            return 0;

        case ComposeSectionType::Verse:
            if (isUrban && role == TrackRole::LeadSynth)
                return 0;
            if (role == TrackRole::KickDrums || role == TrackRole::BassSub
                || role == TrackRole::ChordsKeys || role == TrackRole::Vocals)
                return SectionFlags::Active;
            if (!isDanceOrBass && role == TrackRole::LeadSynth)
                return SectionFlags::Active;
            return 0;

        case ComposeSectionType::Build:
            if (role == TrackRole::BassSub)
                return 0;
            if (role == TrackRole::KickDrums)
                return SectionFlags::Active | SectionFlags::BuildHPF | SectionFlags::PreDropMute;
            if (role == TrackRole::FXAmbience || role == TrackRole::ChordsKeys || role == TrackRole::LeadSynth)
                return SectionFlags::Active | SectionFlags::BuildHPF;
            return 0;

        case ComposeSectionType::DropChorus:
        {
            uint8_t flags = SectionFlags::Active;
            if (occurrenceIndex >= 1 && role == TrackRole::LeadSynth)
                flags |= SectionFlags::OctaveLift;
            return flags;
        }

        case ComposeSectionType::Breakdown:
            if (role == TrackRole::KickDrums || role == TrackRole::BassSub)
                return 0;
            if (role == TrackRole::ChordsKeys || role == TrackRole::Vocals || role == TrackRole::FXAmbience)
                return SectionFlags::Active;
            return 0;

        case ComposeSectionType::Outro:
            if (isDanceOrBass)
            {
                if (role == TrackRole::KickDrums || role == TrackRole::FXAmbience)
                    return SectionFlags::Active | SectionFlags::BuildHPF;
                return 0;
            }
            if (role == TrackRole::ChordsKeys || role == TrackRole::FXAmbience)
                return SectionFlags::Active;
            return 0;
    }
    return SectionFlags::Active;
    };

    uint8_t flags = computeBase();

    // Apply Mood arrangement shaping
    if (mood == Mood::Dark)
    {
        if (sec == ComposeSectionType::Verse && role == TrackRole::LeadSynth)
            flags &= static_cast<uint8_t>(~SectionFlags::Active);
        if (sec == ComposeSectionType::Build && (role == TrackRole::KickDrums || role == TrackRole::BassSub))
            flags |= SectionFlags::PreDropMute;
    }
    else if (mood == Mood::Uplifting)
    {
        if (sec == ComposeSectionType::Intro && (role == TrackRole::ChordsKeys || role == TrackRole::FXAmbience))
            flags |= SectionFlags::Active;
        if (sec == ComposeSectionType::DropChorus && (role == TrackRole::LeadSynth || role == TrackRole::ChordsKeys))
            flags |= SectionFlags::OctaveLift;
    }
    else if (mood == Mood::Aggressive)
    {
        if (sec == ComposeSectionType::Verse && (role == TrackRole::KickDrums || role == TrackRole::BassSub))
            flags |= SectionFlags::Active;
        if (sec == ComposeSectionType::Build && role == TrackRole::KickDrums)
            flags |= SectionFlags::Active | SectionFlags::PreDropMute;
    }
    else if (mood == Mood::Minimal)
    {
        if ((sec == ComposeSectionType::Intro || sec == ComposeSectionType::Outro)
            && (role == TrackRole::LeadSynth || role == TrackRole::Vocals))
            flags &= static_cast<uint8_t>(~SectionFlags::Active);
        if (sec == ComposeSectionType::Breakdown && role == TrackRole::LeadSynth)
            flags &= static_cast<uint8_t>(~SectionFlags::Active);
    }
    else if (mood == Mood::Chill)
    {
        flags &= static_cast<uint8_t>(~SectionFlags::PreDropMute);
        if ((sec == ComposeSectionType::Intro || sec == ComposeSectionType::Breakdown || sec == ComposeSectionType::Outro)
            && (role == TrackRole::ChordsKeys || role == TrackRole::FXAmbience))
            flags |= SectionFlags::Active;
    }
    return flags;
}

bool PlasticGenEngine::composeArrangement(StudioEngine& engine, Genre genre, ComposeTemplate tmpl)
{
    const int numLanes = juce::jmin(engine.getNumLanes(), kMaxLanes);
    if (numLanes <= 0)
        return false;

    struct SecSpec { ComposeSectionType type; int bars; };
    std::vector<SecSpec> blueprint;

    if (tmpl == ComposeTemplate::QuickSketch)
    {
        blueprint = {
            { ComposeSectionType::Intro, 4 },
            { ComposeSectionType::Verse, 8 },
            { ComposeSectionType::Build, 4 },
            { ComposeSectionType::DropChorus, 8 },
            { ComposeSectionType::Breakdown, 4 },
            { ComposeSectionType::Outro, 4 }
        };
    }
    else if (tmpl == ComposeTemplate::ClubExtended)
    {
        blueprint = {
            { ComposeSectionType::Intro, 16 },
            { ComposeSectionType::Verse, 16 },
            { ComposeSectionType::Build, 8 },
            { ComposeSectionType::DropChorus, 16 },
            { ComposeSectionType::Breakdown, 8 },
            { ComposeSectionType::Build, 8 },
            { ComposeSectionType::DropChorus, 16 },
            { ComposeSectionType::Outro, 8 }
        };
    }
    else
    {
        blueprint = {
            { ComposeSectionType::Intro, 8 },
            { ComposeSectionType::Verse, 8 },
            { ComposeSectionType::Build, 4 },
            { ComposeSectionType::DropChorus, 12 },
            { ComposeSectionType::Breakdown, 8 },
            { ComposeSectionType::Build, 4 },
            { ComposeSectionType::DropChorus, 12 },
            { ComposeSectionType::Outro, 8 }
        };
    }

    const int bpb = juce::jmax(1, static_cast<int>(std::round(engine.getBeatsPerBar())));
    const int durSec = targetDurationSec.load();
    if (durSec > 0 && !blueprint.empty())
    {
        const double bpm = juce::jmax(40.0, engine.getTempo());
        const double barsPerSec = (bpm / 60.0) / static_cast<double>(bpb);
        const int desiredTotalBars = juce::jmax(static_cast<int>(blueprint.size()) * 2,
                                                static_cast<int>(std::round(durSec * barsPerSec)));
        int origTotal = 0;
        for (const auto& s : blueprint) origTotal += s.bars;
        if (origTotal > 0)
        {
            const double scale = static_cast<double>(desiredTotalBars) / static_cast<double>(origTotal);
            int assigned = 0;
            for (size_t k = 0; k < blueprint.size(); ++k)
            {
                if (k + 1 == blueprint.size())
                {
                    blueprint[k].bars = juce::jmax(2, desiredTotalBars - assigned);
                }
                else
                {
                    int raw = static_cast<int>(std::round(blueprint[k].bars * scale));
                    raw = juce::jmax(2, ((raw + 1) / 2) * 2);
                    blueprint[k].bars = raw;
                    assigned += raw;
                }
            }
        }
    }
    engine.pushUndoSnapshot();

    std::vector<ComposeSectionInfo> planInfo;
    planInfo.reserve(blueprint.size());

    bool composedAny = false;

    for (int i = 0; i < numLanes; ++i)
    {
        auto* lane = engine.getLane(i);
        if (lane == nullptr) continue;

        // Pick source clip from existing Arranger clip first, then fallback to first populated SEQ slot.
        Clip sourceClip;
        bool hasSource = false;

        if (auto existing = lane->getClips(); existing != nullptr && !existing->empty())
        {
            sourceClip = existing->front();
            hasSource = true;
        }
        else
        {
            for (int slotIdx = 0; slotIdx < maxSequenceSlots; ++slotIdx)
            {
                if (auto slot = lane->getSequenceSlot(slotIdx); slot != nullptr && slot->hasContent)
                {
                    sourceClip.lengthBeats = juce::jmax(bpb, static_cast<int>(std::round(slot->lengthBeats)));
                    sourceClip.pattern = slot->pattern;
                    sourceClip.midiNotes = slot->midiNotes;
                    sourceClip.nextNoteId = slot->nextNoteId;
                    sourceClip.audioFile = slot->audioFile;
                    sourceClip.audioSampleRate = slot->audioSampleRate;
                    sourceClip.gain = slot->gain;
                    sourceClip.syncToTempo = slot->syncToTempo;
                    sourceClip.reverse = slot->reverse;
                    sourceClip.audioData = slot->audioData;
                    hasSource = true;
                    break;
                }
            }
        }

        if (!hasSource)
            continue;

        const TrackRole role = inferRole(laneSlots[static_cast<size_t>(i)]);
        const int srcLen = juce::jmax(bpb, sourceClip.lengthBeats);

        ClipList newClips;
        int nextId = 1;
        int barCursor = 0;
        int dropCount = 0;

        for (const auto& spec : blueprint)
        {
            const int occ = (spec.type == ComposeSectionType::DropChorus) ? dropCount++ : 0;
            const uint8_t flags = computeMaskForRole(genre, getMood(), role, spec.type, occ);

            if ((flags & SectionFlags::Active) != 0)
            {
                const int effBars = ((flags & SectionFlags::PreDropMute) != 0 && spec.bars > 1)
                                        ? (spec.bars - 1)
                                        : spec.bars;
                const int secStartBeat = barCursor * bpb;
                const int secEndBeat = (barCursor + effBars) * bpb;
                const int pitchOffset = ((flags & SectionFlags::OctaveLift) != 0) ? 12 : 0;

                for (int beat = secStartBeat; beat < secEndBeat; beat += srcLen)
                {
                    Clip c = sourceClip;
                    c.id = nextId++;
                    c.startBeat = beat;
                    c.lengthBeats = juce::jmin(srcLen, secEndBeat - beat);
                    if (pitchOffset != 0 && !c.midiNotes.empty())
                    {
                        for (auto& n : c.midiNotes)
                            n.note = juce::jlimit(0, 127, n.note + pitchOffset);
                    }
                    newClips.push_back(std::move(c));
                }
            }
            barCursor += spec.bars;
        }

        if (!newClips.empty())
        {
            lane->nextClipId = nextId;
            lane->setClips(std::move(newClips));
            composedAny = true;
        }
    }

    int barCursor = 0;
    for (const auto& spec : blueprint)
    {
        planInfo.push_back({ spec.type, barCursor, spec.bars });
        barCursor += spec.bars;
    }

    {
        const juce::ScopedLock sl(analysisLock);
        lastComposePlan = std::move(planInfo);
    }

    if (composedAny)
        engine.markDirty();

    return composedAny;
}

} // namespace plasticgen
} // namespace studio
