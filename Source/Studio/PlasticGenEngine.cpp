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

inline bool containsAny(const juce::String& lower, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (lower.contains(w))
            return true;
    return false;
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
    dynamicMudEnv = 0.0f;
    updateEq(spec.sampleRate, 0.0f, 0.0f);

    smoothedGainLin.reset(spec.sampleRate, 0.05);
    smoothedGainLin.setCurrentAndTargetValue(1.0f);
    smoothedWidth.reset(spec.sampleRate, 0.05);
    smoothedWidth.setCurrentAndTargetValue(1.0f);

    activeMidiNotes = 0;
    smoothedNotesPerSec = 0.0f;
    lastMidiPitchAvg = 60.0f;
    lastMidiVelAvg = 0.0f;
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
        const float side = 0.5f * (l - r);

        peak = juce::jmax(peak, std::abs(l), std::abs(r));
        sumSq += static_cast<double>(mono) * static_cast<double>(mono);
        sumLL += static_cast<double>(l) * static_cast<double>(l);
        sumRR += static_cast<double>(r) * static_cast<double>(r);
        sumLR += static_cast<double>(l) * static_cast<double>(r);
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

    // 2. Dynamic 250 Hz mud cut envelope (proportional to instantaneous low-mid energy above -28 dBFS).
    float dynamicMudDb = 0.0f;
    if (applyCorrections && targetMudDb < -0.1f)
    {
        const float excess = juce::jlimit(0.0f, 1.0f, (lowMidDbOut + 28.0f) / 14.0f);
        const float coeff = (excess > dynamicMudEnv) ? 0.35f : 0.08f;
        dynamicMudEnv += coeff * (excess - dynamicMudEnv);
        dynamicMudDb = targetMudDb * dynamicMudEnv;
    }
    else
    {
        dynamicMudEnv *= 0.85f;
    }

    // 3. Apply smoothed Auto-Correct DSP when active.
    if (applyCorrections)
    {
        updateEq(sr, dynamicMudDb, targetAirDb);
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
    rebuildEditablePlan(ComposeTemplate::StandardSong, 120.0, 4);
}

void PlasticGenEngine::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate > 1000.0 ? sampleRate : 48000.0;
    const int bs = juce::jmax(64, maxBlockSize);

    for (auto& d : laneDsp)
        d.prepare(currentSampleRate, bs);

    masterDsp.prepare(currentSampleRate, bs);

    kWeights = loudness::makeKWeightingFilters(currentSampleRate);
    for (size_t ch = 0; ch < 2; ++ch)
    {
        kPreState[ch].reset();
        kRlbState[ch].reset();
    }
    lufsPowerEma = 0.0;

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
    slot.crestDb.store(juce::jmax(0.0f, peakDb - rmsDb));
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
    const int numCh = juce::jmin(2, buffer.getNumChannels());
    const int numSamples = buffer.getNumSamples();

    // True ITU-R BS.1770-4 K-weighted short-term LUFS (via Loudness.h)
    if (numCh > 0 && numSamples > 0)
    {
        double blockPower = 0.0;
        for (int ch = 0; ch < numCh; ++ch)
        {
            const float* src = buffer.getReadPointer(ch);
            double chSq = 0.0;
            for (int i = 0; i < numSamples; ++i)
            {
                const double w1 = kPreState[static_cast<size_t>(ch)].process(static_cast<double>(src[i]), kWeights.preFilter);
                const double w2 = kRlbState[static_cast<size_t>(ch)].process(w1, kWeights.rlbFilter);
                chSq += w2 * w2;
            }
            blockPower += chSq / static_cast<double>(numSamples);
        }
        const double blockSec = static_cast<double>(numSamples) / juce::jmax(1000.0, currentSampleRate);
        const double alpha = 1.0 - std::exp(-blockSec / 1.5); // ~1.5s short-term time constant
        lufsPowerEma += alpha * (blockPower - lufsPowerEma);
        const float lufs = (lufsPowerEma > 1.0e-10)
            ? juce::jmax(-70.0f, static_cast<float>(-0.691 + 10.0 * std::log10(lufsPowerEma)))
            : -70.0f;
        masterShortTermLufs.store(lufs);
    }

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

TrackRole PlasticGenEngine::inferRole(const LaneSlot& s, const juce::String& laneName) const
{
    const auto explicitRole = static_cast<TrackRole>(s.roleOverride.load());
    if (explicitRole != TrackRole::Auto)
        return explicitRole;

    // 1. Name-based hints (works even before playback)
    const juce::String lower = laneName.toLowerCase();
    if (containsAny(lower, { "kick", "drum", "snare", "hat", "perc", "clap", "rim", "tom" }))
        return TrackRole::KickDrums;
    if (containsAny(lower, { "bass", "sub", "808", "reese" }))
        return TrackRole::BassSub;
    if (containsAny(lower, { "vox", "vocal", "voice", "sing", "rap" }))
        return TrackRole::Vocals;
    if (containsAny(lower, { "fx", "riser", "amb", "atm", "sweep", "noise", "sfx" }))
        return TrackRole::FXAmbience;
    if (containsAny(lower, { "lead", "arp", "pluck", "acid", "stab" }))
        return TrackRole::LeadSynth;
    if (containsAny(lower, { "chord", "pad", "key", "piano", "organ", "rhodes", "ep" }))
        return TrackRole::ChordsKeys;

    // 2. Transient crest factor check (sharp peaks separate kicks/drums from sustained bass)
    const float rms = s.rmsDb.load();
    const float crest = s.crestDb.load();
    if (rms > -60.0f && crest > 14.5f && s.bandSubDb.load() > s.bandHighMidDb.load() - 4.0f)
        return TrackRole::KickDrums;

    // 3. MIDI + spectral balance heuristics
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

void PlasticGenEngine::recomputePlanStartBars(std::vector<ComposeSectionInfo>& plan)
{
    int bar = 0;
    for (auto& s : plan)
    {
        s.startBar = bar;
        bar += juce::jmax(2, s.lengthBars);
    }
}

void PlasticGenEngine::rebuildEditablePlan(ComposeTemplate tmpl, double bpm, int beatsPerBar)
{
    std::vector<ComposeSectionInfo> plan;
    if (tmpl == ComposeTemplate::QuickSketch)
    {
        plan = {
            { ComposeSectionType::Intro, 0, 4 },
            { ComposeSectionType::Verse, 0, 8 },
            { ComposeSectionType::Build, 0, 4 },
            { ComposeSectionType::DropChorus, 0, 8 },
            { ComposeSectionType::Breakdown, 0, 4 },
            { ComposeSectionType::Outro, 0, 4 }
        };
    }
    else if (tmpl == ComposeTemplate::ClubExtended)
    {
        plan = {
            { ComposeSectionType::Intro, 0, 16 },
            { ComposeSectionType::Verse, 0, 16 },
            { ComposeSectionType::Build, 0, 8 },
            { ComposeSectionType::DropChorus, 0, 16 },
            { ComposeSectionType::Breakdown, 0, 8 },
            { ComposeSectionType::Build, 0, 8 },
            { ComposeSectionType::DropChorus, 0, 16 },
            { ComposeSectionType::Outro, 0, 8 }
        };
    }
    else
    {
        plan = {
            { ComposeSectionType::Intro, 0, 8 },
            { ComposeSectionType::Verse, 0, 8 },
            { ComposeSectionType::Build, 0, 4 },
            { ComposeSectionType::DropChorus, 0, 12 },
            { ComposeSectionType::Breakdown, 0, 8 },
            { ComposeSectionType::Build, 0, 4 },
            { ComposeSectionType::DropChorus, 0, 12 },
            { ComposeSectionType::Outro, 0, 8 }
        };
    }

    const int durSec = targetDurationSec.load();
    const int bpb = juce::jmax(1, beatsPerBar);
    if (durSec > 0 && !plan.empty())
    {
        const double safeBpm = juce::jmax(40.0, bpm);
        const double barsPerSec = (safeBpm / 60.0) / static_cast<double>(bpb);
        const int desiredTotalBars = juce::jmax(static_cast<int>(plan.size()) * 2,
                                                static_cast<int>(std::round(durSec * barsPerSec)));
        int origTotal = 0;
        for (const auto& s : plan) origTotal += s.lengthBars;
        if (origTotal > 0)
        {
            const double scale = static_cast<double>(desiredTotalBars) / static_cast<double>(origTotal);
            int assigned = 0;
            for (size_t k = 0; k < plan.size(); ++k)
            {
                if (k + 1 == plan.size())
                {
                    plan[k].lengthBars = juce::jmax(2, desiredTotalBars - assigned);
                }
                else
                {
                    int raw = static_cast<int>(std::round(plan[k].lengthBars * scale));
                    raw = juce::jmax(2, ((raw + 1) / 2) * 2);
                    plan[k].lengthBars = raw;
                    assigned += raw;
                }
            }
        }
    }

    recomputePlanStartBars(plan);
    const juce::ScopedLock sl(analysisLock);
    editablePlan = std::move(plan);
}

void PlasticGenEngine::cyclePlanSectionType(int index)
{
    const juce::ScopedLock sl(analysisLock);
    if (index < 0 || index >= static_cast<int>(editablePlan.size()))
        return;
    const int next = (static_cast<int>(editablePlan[static_cast<size_t>(index)].type) + 1) % 6;
    editablePlan[static_cast<size_t>(index)].type = static_cast<ComposeSectionType>(next);
}

void PlasticGenEngine::adjustPlanSectionBars(int index, int deltaBars)
{
    const juce::ScopedLock sl(analysisLock);
    if (index < 0 || index >= static_cast<int>(editablePlan.size()))
        return;
    auto& sec = editablePlan[static_cast<size_t>(index)];
    sec.lengthBars = juce::jlimit(2, 32, sec.lengthBars + deltaBars);
    recomputePlanStartBars(editablePlan);
}

std::vector<ComposeSectionInfo> PlasticGenEngine::getEditablePlan() const
{
    const juce::ScopedLock sl(analysisLock);
    return editablePlan;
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

    const float moodMudOffset = (mood == Mood::Dark) ? 0.8f
                              : (mood == Mood::Aggressive) ? -0.8f
                              : (mood == Mood::Minimal) ? -0.4f : 0.0f;
    const float moodAirOffset = (mood == Mood::Uplifting) ? 1.2f
                              : (mood == Mood::Dark) ? -0.8f
                              : (mood == Mood::Chill) ? -0.6f : 0.0f;

    for (int i = 0; i < numLanes; ++i)
    {
        auto& s = laneSlots[static_cast<size_t>(i)];
        const auto* lane = engine.getLane(i);
        const juce::String name = (lane != nullptr) ? lane->name : ("Lane " + juce::String(i + 1));
        const auto role = inferRole(s, name);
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
                name + ": Clipping (" + juce::String(peak, 1) + " dBFS)",
                "Trim lane by " + juce::String(gainTrim, 1) + " dB to protect headroom.",
                SuggestionItem::ActionKind::ApplyLaneGain, i, gainTrim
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

        // Dynamic 250 Hz mud de-masking
        const float effectiveMudDb = profile.maxLowMidMudDb + moodMudOffset;
        float mudCut = 0.0f;
        if (lowMid > effectiveMudDb && role != TrackRole::BassSub)
        {
            ++lowMidMaskCount;
            mudCut = juce::jlimit(-4.5f, -1.0f, (effectiveMudDb - lowMid) * 0.6f);
            nextSuggestions.push_back({
                SuggestionItem::Category::Mixing,
                name + ": 250 Hz Buildup",
                "Low-mid energy is elevated. Apply dynamic " + juce::String(mudCut, 1) + " dB cut.",
                SuggestionItem::ActionKind::ApplyLaneMudCut, i, mudCut
            });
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
                name + ": Stereo Low-End Phase",
                "Corr " + juce::String(corr, 2) + ". Narrow width for tight " + juce::String(profile.name) + " bass.",
                SuggestionItem::ActionKind::ApplyLaneWidth, i, widthScale
            });
        }
        else if (corr < 0.1f && rms > -60.0f)
        {
            widthScale = 0.70f;
            nextSuggestions.push_back({
                SuggestionItem::Category::Mixing,
                name + ": Out-of-Phase Risk",
                "Corr < 0.10. Reduce width to prevent mono cancellation.",
                SuggestionItem::ActionKind::ApplyLaneWidth, i, widthScale
            });
        }

        // Air / presence tilt
        float airTilt = 0.0f;
        if ((role == TrackRole::Vocals || role == TrackRole::LeadSynth)
            && high < highMid - 7.5f && rms > -65.0f)
        {
            const float baseAir = (genre == Genre::Trance || genre == Genre::Pop || genre == Genre::House) ? 2.5f : 1.5f;
            airTilt = juce::jlimit(-1.5f, 4.0f, baseAir + moodAirOffset);
            if (airTilt > 0.4f)
            {
                nextSuggestions.push_back({
                    SuggestionItem::Category::Mixing,
                    name + ": Dark Top-End",
                    "Boost 4 kHz air shelf by +" + juce::String(airTilt, 1) + " dB.",
                    SuggestionItem::ActionKind::ApplyLaneAir, i, airTilt
                });
            }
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
            "Press Play so PlasticGen can measure live LUFS, RMS, spectral balance, and contrast."
        });
    }

    if (lowMidMaskCount >= 2)
    {
        nextSuggestions.push_back({
            SuggestionItem::Category::Mixing,
            "Multi-Lane 250 Hz Masking (" + juce::String(lowMidMaskCount) + " Lanes)",
            "Multiple instruments collide in 100-400 Hz. Dynamic 250 Hz cuts clear room for kick & bass."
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
            int clashLane = -1;
            int denseMidiCount = 0;
            for (int i = 0; i < numLanes; ++i)
            {
                const auto& s = laneSlots[static_cast<size_t>(i)];
                if (!s.hasSeenMidi.load()) continue;
                const float dens = s.sectionMidiDensity[static_cast<size_t>(sec)].load();
                const float pitch = s.sectionAvgPitch[static_cast<size_t>(sec)].load();
                if (dens > 0.2f && pitch > 1.0f && pitch < 50.0f)
                {
                    ++lowPitchMidiCount;
                    if (clashLane < 0 && static_cast<TrackRole>(s.resolvedRole.load()) != TrackRole::BassSub)
                        clashLane = i;
                }
                if (dens > 6.5f) ++denseMidiCount;
            }

            if (lowPitchMidiCount >= 2 && clashLane >= 0)
            {
                const int bar = sec * 4 + 1;
                nextSuggestions.push_back({
                    SuggestionItem::Category::Arrangement,
                    "Low-Register MIDI Clash (Bars " + juce::String(bar) + "-" + juce::String(bar + 3) + ")",
                    "2+ MIDI lanes play below D3. Transpose non-bass lane +12 st.",
                    SuggestionItem::ActionKind::TransposeMidiUp, clashLane, 12.0f
                });
            }
            if (denseMidiCount >= 3)
            {
                const int bar = sec * 4 + 1;
                nextSuggestions.push_back({
                    SuggestionItem::Category::Arrangement,
                    "Rhythmic Overcrowding (Bars " + juce::String(bar) + "-" + juce::String(bar + 3) + ")",
                    "3+ MIDI lanes trigger rapid notes at once. Simplify secondary arps or percussion."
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
                    "Flat Energy Contrast (" + juce::String(contrastDb, 1) + " dB)",
                    "Verses and drops have similar energy. Drop layers before transitions for more impact."
                });
            }
        }
    }

    // Master bus analysis using TRUE K-weighted short-term LUFS
    const float mLufs = masterShortTermLufs.load();
    const float mRms = masterRmsDb.load();
    const float mPeak = masterPeakDb.load();
    const float crest = mPeak - mRms;

    float mGain = 0.0f;
    if (mLufs > -68.0f)
    {
        const float moodLoudnessOffset = (mood == Mood::Chill) ? -2.0f
                                       : (mood == Mood::Aggressive) ? 1.0f : 0.0f;
        const float targetLufs = pTarget.targetLufsApprox + moodLoudnessOffset;
        mGain = juce::jlimit(-8.0f, 10.0f, targetLufs - mLufs);
        nextSuggestions.push_back({
            SuggestionItem::Category::Mastering,
            "Master LUFS Target: " + juce::String(targetLufs, 1) + " LUFS",
            "Live short-term is " + juce::String(mLufs, 1) + " LUFS. Apply "
                + (mGain >= 0.0f ? "+" : "") + juce::String(mGain, 1) + " dB gain.",
            SuggestionItem::ActionKind::ApplyMasterLoudness, -1, mGain
        });
    }

    if (mRms > -50.0f && crest < profile.idealCrestDb - 3.5f)
    {
        nextSuggestions.push_back({
            SuggestionItem::Category::Mastering,
            "Over-Compressed Mix (" + juce::String(profile.name) + ")",
            "Crest is " + juce::String(crest, 1) + " dB (target ~" + juce::String(profile.idealCrestDb, 1) + " dB)."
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
    masterCmdLimiterOn.store(mLufs > -68.0f);

    const juce::ScopedLock sl(analysisLock);
    suggestions = std::move(nextSuggestions);
    aggregatedTimeline = timelineEnergy;
    maxSectionSeen = highestSec;
}

bool PlasticGenEngine::applySuggestion(StudioEngine& engine, size_t suggestionIndex)
{
    SuggestionItem item;
    {
        const juce::ScopedLock sl(analysisLock);
        if (suggestionIndex >= suggestions.size())
            return false;
        item = suggestions[suggestionIndex];
    }

    if (item.action == SuggestionItem::ActionKind::None)
        return false;

    if (item.action == SuggestionItem::ActionKind::ApplyMasterLoudness)
    {
        const float next = juce::jlimit(0.0f, 2.0f, engine.getMasterGain() * dbToLin(item.actionValue));
        engine.setMasterGain(next);
        engine.markDirty();
        return true;
    }

    if (item.targetLane < 0 || item.targetLane >= engine.getNumLanes())
        return false;

    auto* lane = engine.getLane(item.targetLane);
    if (lane == nullptr)
        return false;

    switch (item.action)
    {
        case SuggestionItem::ActionKind::ApplyLaneGain:
        {
            const float next = juce::jlimit(0.0f, 2.0f, lane->gain.load() * dbToLin(item.actionValue));
            lane->gain.store(next);
            engine.markDirty();
            return true;
        }
        case SuggestionItem::ActionKind::ApplyLaneWidth:
        {
            if (item.actionValue <= 0.45f)
                lane->mono.store(true);
            laneSlots[static_cast<size_t>(item.targetLane)].cmdStereoWidthScale.store(item.actionValue);
            laneSlots[static_cast<size_t>(item.targetLane)].allowAutoCorrect.store(true);
            engine.markDirty();
            return true;
        }
        case SuggestionItem::ActionKind::ApplyLaneMudCut:
        {
            laneSlots[static_cast<size_t>(item.targetLane)].cmdLowMidCutDb.store(item.actionValue);
            laneSlots[static_cast<size_t>(item.targetLane)].allowAutoCorrect.store(true);
            globalAutoCorrect.store(true);
            engine.markDirty();
            return true;
        }
        case SuggestionItem::ActionKind::ApplyLaneAir:
        {
            laneSlots[static_cast<size_t>(item.targetLane)].cmdHighShelfDb.store(item.actionValue);
            laneSlots[static_cast<size_t>(item.targetLane)].allowAutoCorrect.store(true);
            globalAutoCorrect.store(true);
            engine.markDirty();
            return true;
        }
        case SuggestionItem::ActionKind::TransposeMidiUp:
        {
            if (auto clips = lane->getClips(); clips != nullptr && !clips->empty())
            {
                engine.pushUndoSnapshot();
                ClipList next = *clips;
                const int st = static_cast<int>(std::round(item.actionValue));
                for (auto& c : next)
                    for (auto& n : c.midiNotes)
                        n.note = juce::jlimit(0, 127, n.note + st);
                lane->setClips(std::move(next));
                engine.markDirty();
                return true;
            }
            return false;
        }
        default:
            return false;
    }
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
        snap.crestDb = s.crestDb.load();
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
    m.shortTermLufs = masterShortTermLufs.load();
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

    const int bpb = juce::jmax(1, static_cast<int>(std::round(engine.getBeatsPerBar())));
    std::vector<ComposeSectionInfo> blueprint;
    {
        const juce::ScopedLock sl(analysisLock);
        blueprint = editablePlan;
    }
    if (blueprint.empty())
    {
        rebuildEditablePlan(tmpl, engine.getTempo(), bpb);
        const juce::ScopedLock sl(analysisLock);
        blueprint = editablePlan;
    }
    recomputePlanStartBars(blueprint);

    engine.pushUndoSnapshot();
    bool composedAny = false;
    const Mood mood = getMood();

    for (int i = 0; i < numLanes; ++i)
    {
        auto* lane = engine.getLane(i);
        if (lane == nullptr) continue;

        // Gather ALL available source variations (Arranger clips first, then populated SEQ slots)
        std::vector<Clip> sources;
        if (auto existing = lane->getClips(); existing != nullptr && !existing->empty())
        {
            for (const auto& c : *existing)
                sources.push_back(c);
        }
        for (int slotIdx = 0; slotIdx < maxSequenceSlots && sources.size() < 8; ++slotIdx)
        {
            if (auto slot = lane->getSequenceSlot(slotIdx); slot != nullptr && slot->hasContent)
            {
                Clip c;
                c.lengthBeats = juce::jmax(bpb, static_cast<int>(std::round(slot->lengthBeats)));
                c.pattern = slot->pattern;
                c.midiNotes = slot->midiNotes;
                c.nextNoteId = slot->nextNoteId;
                c.audioFile = slot->audioFile;
                c.audioSampleRate = slot->audioSampleRate;
                c.gain = slot->gain;
                c.syncToTempo = slot->syncToTempo;
                c.reverse = slot->reverse;
                c.audioData = slot->audioData;
                sources.push_back(std::move(c));
            }
        }

        if (sources.empty())
            continue;

        const TrackRole role = inferRole(laneSlots[static_cast<size_t>(i)], lane->name);
        ClipList newClips;
        std::vector<AutomationPoint> transitionPoints;
        int nextId = 1;
        int dropCount = 0;
        bool hasTransitionCurve = false;

        for (const auto& spec : blueprint)
        {
            const int occ = (spec.type == ComposeSectionType::DropChorus) ? dropCount++ : 0;
            const uint8_t flags = computeMaskForRole(genre, mood, role, spec.type, occ);
            const int secStartBeat = spec.startBar * bpb;
            const int secFullEndBeat = (spec.startBar + spec.lengthBars) * bpb;

            if ((flags & SectionFlags::Active) != 0)
            {
                const int effBars = ((flags & SectionFlags::PreDropMute) != 0 && spec.lengthBars > 1)
                                        ? (spec.lengthBars - 1)
                                        : spec.lengthBars;
                const int secEndBeat = (spec.startBar + effBars) * bpb;
                const int pitchOffset = ((flags & SectionFlags::OctaveLift) != 0) ? 12 : 0;

                // Pick source variation based on section type when multiple cells/SEQ slots exist.
                size_t srcIdx = 0;
                if (sources.size() >= 2 && spec.type == ComposeSectionType::DropChorus)
                    srcIdx = 1;
                else if (sources.size() >= 3 && spec.type == ComposeSectionType::Breakdown)
                    srcIdx = 2;
                else if (sources.size() >= 2 && (spec.type == ComposeSectionType::Intro || spec.type == ComposeSectionType::Outro))
                    srcIdx = sources.size() - 1;

                const Clip& chosen = sources[srcIdx];
                const int srcLen = juce::jmax(bpb, chosen.lengthBeats);
                const float laneGainNorm = juce::jlimit(0.0f, 1.0f, lane->gain.load() * 0.5f);

                // Transition automation curves for Intro fade-in, Build swell, Outro fade-out
                if ((flags & SectionFlags::BuildHPF) != 0)
                {
                    hasTransitionCurve = true;
                    if (spec.type == ComposeSectionType::Intro)
                    {
                        transitionPoints.push_back({ static_cast<double>(secStartBeat), laneGainNorm * 0.35f });
                        transitionPoints.push_back({ static_cast<double>(secFullEndBeat), laneGainNorm });
                    }
                    else if (spec.type == ComposeSectionType::Build)
                    {
                        transitionPoints.push_back({ static_cast<double>(secStartBeat), laneGainNorm * 0.55f });
                        transitionPoints.push_back({ static_cast<double>(secEndBeat), laneGainNorm * 1.05f });
                    }
                    else if (spec.type == ComposeSectionType::Outro)
                    {
                        transitionPoints.push_back({ static_cast<double>(secStartBeat), laneGainNorm });
                        transitionPoints.push_back({ static_cast<double>(secFullEndBeat), 0.0f });
                    }
                }
                else
                {
                    transitionPoints.push_back({ static_cast<double>(secStartBeat), laneGainNorm });
                }

                for (int beat = secStartBeat; beat < secEndBeat; beat += srcLen)
                {
                    Clip c = chosen;
                    c.id = nextId++;
                    c.startBeat = beat;
                    c.lengthBeats = juce::jmin(srcLen, secEndBeat - beat);

                    // Velocity ramp during Build sections for rising tension
                    const bool isBuildRamp = (spec.type == ComposeSectionType::Build && !c.midiNotes.empty());
                    if (pitchOffset != 0 || isBuildRamp)
                    {
                        const double totalSpan = juce::jmax(1.0, static_cast<double>(secEndBeat - secStartBeat));
                        for (auto& n : c.midiNotes)
                        {
                            if (pitchOffset != 0)
                                n.note = juce::jlimit(0, 127, n.note + pitchOffset);
                            if (isBuildRamp)
                            {
                                const double frac = juce::jlimit(0.0, 1.0,
                                    (static_cast<double>(beat) + n.startBeat - secStartBeat) / totalSpan);
                                n.velocity = juce::jlimit(1, 127,
                                    static_cast<int>(std::round(n.velocity * (0.60 + 0.40 * frac))));
                            }
                        }
                    }

                    // Gentle gain ramp on repeated audio cells during Intro/Outro/Build
                    if ((flags & SectionFlags::BuildHPF) != 0 && lane->type == LaneType::audio)
                    {
                        const float span = juce::jmax(1.0f, static_cast<float>(secEndBeat - secStartBeat));
                        const float frac = juce::jlimit(0.0f, 1.0f, static_cast<float>(beat - secStartBeat) / span);
                        if (spec.type == ComposeSectionType::Outro)
                            c.gain *= (1.0f - 0.65f * frac);
                        else
                            c.gain *= (0.45f + 0.55f * frac);
                    }

                    newClips.push_back(std::move(c));
                }
            }
        }

        if (!newClips.empty())
        {
            lane->nextClipId = nextId;
            lane->setClips(std::move(newClips));
            composedAny = true;

            // Write real fade/swell automation lane for BuildHPF transitions
            if (hasTransitionCurve && transitionPoints.size() >= 2)
            {
                AutomationParamDesc target;
                target.kind = AutomationParamKind::laneGain;
                target.laneIndex = i;
                target.label = lane->name + " Gain";
                const int autoId = engine.addAutomationLane(target);
                if (autoId >= 0)
                    engine.setAutomationLanePoints(autoId, std::move(transitionPoints));
            }
        }
    }

    {
        const juce::ScopedLock sl(analysisLock);
        lastComposePlan = blueprint;
    }

    if (composedAny)
        engine.markDirty();

    return composedAny;
}

} // namespace plasticgen
} // namespace studio
