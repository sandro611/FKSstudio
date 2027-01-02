#include "PlasticGenEngine.h"
#include "StudioEngine.h"
#include "PianoRollView.h"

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

const char* roleKeyFromEnum(TrackRole r)
{
    switch (r)
    {
        case TrackRole::KickDrums:  return "KickDrums";
        case TrackRole::BassSub:    return "BassSub";
        case TrackRole::ChordsKeys: return "ChordsKeys";
        case TrackRole::LeadSynth:  return "LeadSynth";
        case TrackRole::Vocals:     return "Vocals";
        case TrackRole::FXAmbience: return "FXAmbience";
        case TrackRole::MasterBus:  return "MasterBus";
        case TrackRole::Auto:
        default:                    return "Auto";
    }
}

TrackRole parseRoleKey(const juce::String& s)
{
    const auto k = s.trim().toLowerCase();
    if (k.contains("kick") || k.contains("drum")) return TrackRole::KickDrums;
    if (k.contains("bass") || k.contains("sub"))  return TrackRole::BassSub;
    if (k.contains("chord") || k.contains("key") || k.contains("pad")) return TrackRole::ChordsKeys;
    if (k.contains("lead") || k.contains("synth") || k.contains("arp")) return TrackRole::LeadSynth;
    if (k.contains("vocal") || k.contains("vox")) return TrackRole::Vocals;
    if (k.contains("fx") || k.contains("amb"))    return TrackRole::FXAmbience;
    if (k.contains("master"))                     return TrackRole::MasterBus;
    return TrackRole::Auto;
}

const char* sectionKeyFromEnum(ComposeSectionType t)
{
    switch (t)
    {
        case ComposeSectionType::Intro:      return "Intro";
        case ComposeSectionType::Verse:      return "Verse";
        case ComposeSectionType::Build:      return "Build";
        case ComposeSectionType::DropChorus: return "DropChorus";
        case ComposeSectionType::Breakdown:  return "Breakdown";
        case ComposeSectionType::Outro:      return "Outro";
        default:                             return "Intro";
    }
}

ComposeSectionType parseSectionKey(const juce::String& s)
{
    const auto k = s.trim().toLowerCase();
    if (k.contains("intro"))     return ComposeSectionType::Intro;
    if (k.contains("verse"))     return ComposeSectionType::Verse;
    if (k.contains("build"))     return ComposeSectionType::Build;
    if (k.contains("drop") || k.contains("chorus")) return ComposeSectionType::DropChorus;
    if (k.contains("break"))     return ComposeSectionType::Breakdown;
    if (k.contains("outro"))     return ComposeSectionType::Outro;
    return ComposeSectionType::Verse;
}

int beatStyleForGenre(Genre genre)
{
    switch (genre)
    {
        case Genre::Techno:
        case Genre::Electro:     return 1; // Techno
        case Genre::DrumAndBass:
        case Genre::Dubstep:     return 2; // Breakbeat
        case Genre::HipHop:
        case Genre::RnB:         return 3; // Hip Hop
        case Genre::Hardcore:    return 4; // Hardcore
        case Genre::Rock:
        case Genre::Pop:         return 5; // Rock
        case Genre::House:
        case Genre::Trance:
        case Genre::Electronic:
        default:                 return 0; // House
    }
}

Clip buildStarterCell(TrackRole role, Genre genre, Mood mood, LaneType laneType,
                      int bpb, int variationIdx, float variation01, uint64_t seedNonce)
{
    const int safeBpb = juce::jmax(1, bpb);
    const int totalBeats = safeBpb * 4;

    Clip c;
    c.id = 0;
    c.startBeat = 0;
    c.lengthBeats = totalBeats;
    c.pattern = 0;
    c.nextNoteId = 1;

    if (laneType == LaneType::tracker || laneType == LaneType::audio)
        return c;

    // Shared key & scale derived from Mood/Genre so Bass, Chords, and Lead stay in key.
    int rootPc = 0;      // C
    int scaleIdx = 2;    // Minor
    if (mood == Mood::Dark)            { rootPc = 9; scaleIdx = 6; } // A Phrygian
    else if (mood == Mood::Uplifting)  { rootPc = 0; scaleIdx = 1; } // C Major
    else if (mood == Mood::Aggressive) { rootPc = 4; scaleIdx = 4; } // E Harmonic Minor
    else if (mood == Mood::Minimal)    { rootPc = 0; scaleIdx = 2; } // C Minor
    else if (mood == Mood::Chill)      { rootPc = 5; scaleIdx = 5; } // F Dorian
    else if (genre == Genre::Pop || genre == Genre::Rock)
                                       { rootPc = 0; scaleIdx = 1; } // C Major

    const float clampedVar = juce::jlimit(0.0f, 1.0f, variation01);
    const double varStep = static_cast<double>(variationIdx);
    const double varBoost = varStep * (0.04 + 0.14 * static_cast<double>(clampedVar));
    // Low variation reuses the base seed so cell patterns remain very similar;
    // higher variation diverges seeds so each cell variation feels distinct.
    const uint64_t varSeedPart = (clampedVar >= 0.35f)
        ? (static_cast<uint64_t>(variationIdx + 1) * 0xD1B54A32D192ED03ULL)
        : 0ULL;
    const uint64_t seed = 0x504C415354494347ULL
                        ^ (static_cast<uint64_t>(static_cast<int>(genre)) * 0x9E3779B97F4A7C15ULL)
                        ^ (static_cast<uint64_t>(static_cast<int>(mood)) * 0xBF58476D1CE4E5B9ULL)
                        ^ (static_cast<uint64_t>(static_cast<int>(role)) * 0x94D049BB133111EBULL)
                        ^ varSeedPart
                        ^ (seedNonce * 0xA24BAED4963EE407ULL);

    if (role == TrackRole::KickDrums)
    {
        // Built-in Beat RandomGen (6-lane GM drum map: 36, 38, 39, 42, 46, 37)
        const double beatVar = juce::jlimit(0.15, 0.98, (mood == Mood::Minimal ? 0.30 : 0.45) + 0.25 * clampedVar + varBoost * 0.5);
        const double fill = juce::jlimit(0.0, 0.95, 0.10 + 0.55 * clampedVar + (variationIdx % 2 == 1 ? 0.20 * clampedVar : 0.0));
        generatePatternNotes(c.midiNotes, c.nextNoteId, static_cast<double>(totalBeats),
                             rootPc, scaleIdx, 1, 2,
                             beatVar, /*modeIndex=*/2, beatStyleForGenre(genre),
                             fill, 0.25, 24, 95, seed);
    }
    else if (role == TrackRole::BassSub)
    {
        // Built-in Acid RandomGen (303 bassline with accents & slides)
        const double density = juce::jlimit(0.20, 0.92,
            (mood == Mood::Minimal ? 0.38 : mood == Mood::Aggressive ? 0.64 : 0.50) + varBoost * 0.8);
        const double baseSlide = (genre == Genre::Techno || genre == Genre::Trance || genre == Genre::House) ? 0.30 : 0.16;
        const double slide = juce::jlimit(0.0, 0.85, baseSlide + 0.20 * clampedVar * (variationIdx % 2));
        generatePatternNotes(c.midiNotes, c.nextNoteId, static_cast<double>(totalBeats),
                             rootPc, scaleIdx, 2, 3,
                             density, /*modeIndex=*/1, 0,
                             slide, 0.25, 24, 95, seed);
    }
    else if (role == TrackRole::ChordsKeys)
    {
        // Built-in Classic RandomGen (spacious in-key harmonic hits)
        const double density = juce::jlimit(0.22, 0.88, 0.40 + varBoost * 0.8);
        const double snap = (clampedVar > 0.65f && variationIdx >= 2) ? 1.0 : 2.0;
        generatePatternNotes(c.midiNotes, c.nextNoteId, static_cast<double>(totalBeats),
                             rootPc, scaleIdx, 3, 4,
                             density, /*modeIndex=*/0, 0,
                             0.0, snap, 24, 95, seed);
    }
    else if (role == TrackRole::LeadSynth)
    {
        // Built-in Classic RandomGen (in-key melodic line)
        const double density = juce::jlimit(0.20, 0.88,
            (mood == Mood::Minimal ? 0.30 : 0.46) + varBoost * 0.85);
        const bool isFast = (genre == Genre::Techno || genre == Genre::DrumAndBass
                             || genre == Genre::Trance || genre == Genre::Hardcore);
        const int octMax = (clampedVar > 0.70f && variationIdx >= 1) ? 6 : 5;
        generatePatternNotes(c.midiNotes, c.nextNoteId, static_cast<double>(totalBeats),
                             rootPc, scaleIdx, 4, octMax,
                             density, /*modeIndex=*/0, 0,
                             0.0, isFast ? 0.25 : 0.5, 24, 95, seed);
    }
    else
    {
        // Vocals / FXAmbience / Auto: sparse in-key guide notes via Classic RandomGen
        generatePatternNotes(c.midiNotes, c.nextNoteId, static_cast<double>(totalBeats),
                             rootPc, scaleIdx, 4, 5,
                             juce::jlimit(0.18, 0.60, 0.28 + varBoost * 0.5), /*modeIndex=*/0, 0,
                             0.0, 2.0, 24, 95, seed);
    }
    return c;
}

//  ---------------------------------------------------------------------------
//  Conventional Music Theory Writer (scales, diatonic progressions, voice
//  leading, bass/chord/melody counterpoint, and genre-authentic drum grooves).
//  ---------------------------------------------------------------------------
namespace theory
{
struct ScaleDef
{
    std::array<int, 7> degrees; // 7-degree semitone offsets (pentatonic maps to minor compat)
    bool isMinorFamily;
};

static const std::array<ScaleDef, 8>& getScaleDefs()
{
    static const std::array<ScaleDef, 8> defs {{
        { { 0, 2, 4, 5, 7, 9, 11 }, false }, // 0: Major (Ionian)
        { { 0, 2, 3, 5, 7, 8, 10 }, true  }, // 1: Natural Minor (Aeolian)
        { { 0, 2, 3, 5, 7, 8, 11 }, true  }, // 2: Harmonic Minor
        { { 0, 2, 3, 5, 7, 9, 10 }, true  }, // 3: Dorian
        { { 0, 1, 3, 5, 7, 8, 10 }, true  }, // 4: Phrygian
        { { 0, 2, 4, 6, 7, 9, 11 }, false }, // 5: Lydian
        { { 0, 2, 4, 5, 7, 9, 10 }, false }, // 6: Mixolydian
        { { 0, 2, 3, 5, 7, 8, 10 }, true  }, // 7: Minor Pentatonic (chords use Nat Minor)
    }};
    return defs;
}

static inline uint64_t splitMix64(uint64_t& x) noexcept
{
    x += 0x9E3779B97F4A7C15ULL;
    uint64_t z = x;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static inline double rand01(uint64_t& state) noexcept
{
    return static_cast<double>(splitMix64(state) >> 11) * (1.0 / 9007199254740992.0);
}

static inline void resolveKeyAndScale(Genre genre, Mood mood, int keyOpt, int scaleOpt,
                                      uint64_t progSeed, int& outRootPc, int& outScaleIdx)
{
    // Defaults driven by Mood/Genre when set to Auto (0)
    int autoRoot = 9;  // A
    int autoScale = 1; // Natural Minor
    if (mood == Mood::Dark)            { autoRoot = 4; autoScale = 4; } // E Phrygian
    else if (mood == Mood::Uplifting)  { autoRoot = 0; autoScale = 0; } // C Major
    else if (mood == Mood::Aggressive) { autoRoot = 2; autoScale = 2; } // D Harmonic Minor
    else if (mood == Mood::Minimal)    { autoRoot = 5; autoScale = 1; } // F Minor
    else if (mood == Mood::Chill)      { autoRoot = 7; autoScale = 3; } // G Dorian
    else if (genre == Genre::Pop || genre == Genre::Rock)
                                       { autoRoot = 0; autoScale = 0; } // C Major
    else if (genre == Genre::House || genre == Genre::RnB)
                                       { autoRoot = 5; autoScale = 3; } // F Dorian
    else if (genre == Genre::Techno || genre == Genre::Hardcore)
                                       { autoRoot = 9; autoScale = 4; } // A Phrygian
    else if (genre == Genre::Trance)   { autoRoot = 7; autoScale = 1; } // G Minor
    else
    {
        static const int roots[] = { 0, 2, 4, 5, 7, 9, 11, 3, 8, 10 };
        uint64_t s = progSeed ^ 0xCAFEBABE12345678ULL;
        autoRoot = roots[static_cast<size_t>(splitMix64(s) % 10)];
        autoScale = (genre == Genre::HipHop) ? 7 : 1;
    }

    outRootPc = (keyOpt >= 1 && keyOpt <= 12) ? (keyOpt - 1) : autoRoot;
    outScaleIdx = (scaleOpt >= 1 && scaleOpt <= 8) ? (scaleOpt - 1) : autoScale;
}

static inline int scaleDegreeMidi(int rootPc, int scaleIdx, int degree, int octave)
{
    const auto& defs = getScaleDefs();
    const auto& def = defs[static_cast<size_t>(juce::jlimit(0, 7, scaleIdx))];
    int octShift = 0;
    int d = degree;
    while (d < 0)  { d += 7; --octShift; }
    while (d >= 7) { d -= 7; ++octShift; }
    return (octave + 1 + octShift) * 12 + rootPc + def.degrees[static_cast<size_t>(d)];
}

static inline int snapToScale(int midiNote, int rootPc, int scaleIdx)
{
    const auto& def = getScaleDefs()[static_cast<size_t>(juce::jlimit(0, 7, scaleIdx))];
    const bool pentatonic = (scaleIdx == 7);
    int bestNote = midiNote;
    int bestDist = 99;
    for (int cand = midiNote - 3; cand <= midiNote + 3; ++cand)
    {
        const int pc = ((cand - rootPc) % 12 + 12) % 12;
        bool ok = false;
        if (pentatonic)
        {
            static const int pent[5] = { 0, 3, 5, 7, 10 };
            for (int p : pent) if (p == pc) { ok = true; break; }
        }
        else
        {
            for (int deg : def.degrees) if (deg == pc) { ok = true; break; }
        }
        if (ok && std::abs(cand - midiNote) < bestDist)
        {
            bestDist = std::abs(cand - midiNote);
            bestNote = cand;
        }
    }
    return juce::jlimit(12, 115, bestNote);
}

static std::array<int, 4> pickProgression(Genre genre, Mood mood, int scaleIdx, uint64_t progSeed)
{
    const bool minor = getScaleDefs()[static_cast<size_t>(juce::jlimit(0, 7, scaleIdx))].isMinorFamily;
    static const std::array<std::array<int, 4>, 8> minorProgs {{
        { 0, 5, 2, 6 }, // i - VI - III - VII
        { 0, 3, 6, 2 }, // i - iv - VII - III
        { 0, 5, 3, 4 }, // i - VI - iv - v/V
        { 0, 6, 5, 6 }, // i - VII - VI - VII
        { 0, 3, 0, 4 }, // i - iv - i - v/V
        { 0, 2, 6, 3 }, // i - III - VII - iv
        { 0, 1, 0, 6 }, // i - II - i - VII (Phrygian / Dark)
        { 0, 3, 5, 4 }, // i - iv - VI - v/V
    }};
    static const std::array<std::array<int, 4>, 6> majorProgs {{
        { 0, 4, 5, 3 }, // I - V - vi - IV
        { 5, 3, 0, 4 }, // vi - IV - I - V
        { 0, 3, 4, 0 }, // I - IV - V - I
        { 1, 4, 0, 5 }, // ii - V - I - vi
        { 0, 2, 3, 4 }, // I - iii - IV - V
        { 0, 5, 3, 4 }, // I - vi - IV - V
    }};

    uint64_t s = progSeed ^ 0x517CC1B727220A95ULL;
    if (minor)
    {
        if (scaleIdx == 4 || mood == Mood::Dark) // Phrygian / Dark
            return (splitMix64(s) % 2 == 0) ? minorProgs[6] : minorProgs[3];
        if (genre == Genre::Techno || genre == Genre::Hardcore)
            return (splitMix64(s) % 2 == 0) ? minorProgs[3] : minorProgs[4];
        return minorProgs[static_cast<size_t>(splitMix64(s) % minorProgs.size())];
    }
    if (genre == Genre::RnB)
        return majorProgs[3]; // ii - V - I - vi
    return majorProgs[static_cast<size_t>(splitMix64(s) % majorProgs.size())];
}

static std::vector<int> buildVoicedChord(int rootPc, int scaleIdx, int degree,
                                         bool useSevenths, const std::vector<int>& prevVoicing,
                                         int targetCenterMidi)
{
    std::vector<int> chord;
    const int baseOct = 3;
    chord.push_back(scaleDegreeMidi(rootPc, scaleIdx, degree, baseOct));
    chord.push_back(scaleDegreeMidi(rootPc, scaleIdx, degree + 2, baseOct));
    chord.push_back(scaleDegreeMidi(rootPc, scaleIdx, degree + 4, baseOct));
    if (useSevenths)
        chord.push_back(scaleDegreeMidi(rootPc, scaleIdx, degree + 6, baseOct));

    // Smooth voice leading: shift each tone by octaves to minimize distance to previous voicing
    for (size_t i = 0; i < chord.size(); ++i)
    {
        const int ref = (!prevVoicing.empty())
            ? prevVoicing[i % prevVoicing.size()]
            : targetCenterMidi;
        while (chord[i] - ref > 6)  chord[i] -= 12;
        while (ref - chord[i] > 6)  chord[i] += 12;
        while (chord[i] < 48)       chord[i] += 12;
        while (chord[i] > 76)       chord[i] -= 12;
    }
    std::sort(chord.begin(), chord.end());
    return chord;
}

static inline void addNote(Clip& c, int note, int vel, double startBeat, double lenBeats)
{
    if (lenBeats <= 0.01)
        return;
    MidiNote n;
    n.id = c.nextNoteId++;
    n.note = juce::jlimit(0, 127, note);
    n.velocity = juce::jlimit(1, 127, vel);
    n.startBeat = startBeat;
    n.lengthBeats = lenBeats;
    c.midiNotes.push_back(n);
}
} // namespace theory

Clip buildTheoryCell(TrackRole role, Genre genre, Mood mood, LaneType laneType,
                     int bpb, int variationIdx, float variation01, uint64_t seedNonce,
                     int theoryKeyOpt, int theoryScaleOpt)
{
    const int safeBpb = juce::jmax(1, bpb);
    const int totalBeats = safeBpb * 4;

    Clip c;
    c.id = 0;
    c.startBeat = 0;
    c.lengthBeats = totalBeats;
    c.pattern = 0;
    c.nextNoteId = 1;

    if (laneType == LaneType::tracker || laneType == LaneType::audio)
        return c;

    // Shared progression seed so Bass, Chords, Lead, and Vocals/FX lock harmonically.
    const uint64_t progSeed = 0x7468656F72795F31ULL
                            ^ (static_cast<uint64_t>(static_cast<int>(genre)) * 0x9E3779B97F4A7C15ULL)
                            ^ (static_cast<uint64_t>(static_cast<int>(mood)) * 0xBF58476D1CE4E5B9ULL)
                            ^ (seedNonce * 0xA24BAED4963EE407ULL)
                            ^ ((variation01 >= 0.55f ? static_cast<uint64_t>(variationIdx / 2) : 0ULL) * 0xD1B54A32D192ED03ULL);

    uint64_t roleSeed = progSeed ^ (static_cast<uint64_t>(static_cast<int>(role)) * 0x94D049BB133111EBULL)
                                 ^ (static_cast<uint64_t>(variationIdx + 1) * 0x5851F42D4C957F2DULL);

    int rootPc = 9;
    int scaleIdx = 1;
    theory::resolveKeyAndScale(genre, mood, theoryKeyOpt, theoryScaleOpt, progSeed, rootPc, scaleIdx);
    const auto prog = theory::pickProgression(genre, mood, scaleIdx, progSeed);

    const bool useSevenths = (genre == Genre::House || genre == Genre::RnB
                              || mood == Mood::Chill || (variation01 > 0.5f && genre == Genre::Pop));
    const bool isFourOnFloor = (genre == Genre::House || genre == Genre::Techno
                                || genre == Genre::Trance || genre == Genre::Hardcore);
    const bool isBreakbeat = (genre == Genre::DrumAndBass || genre == Genre::Dubstep
                              || genre == Genre::Electro);
    const bool isHipHop = (genre == Genre::HipHop || genre == Genre::RnB);

    if (role == TrackRole::KickDrums)
    {
        for (int bar = 0; bar < 4; ++bar)
        {
            const double b0 = static_cast<double>(bar * safeBpb);
            const bool isFillBar = (bar == 3) && (variationIdx > 0 || variation01 > 0.45f);
            // Kick (36)
            if (isFourOnFloor)
            {
                for (int beat = 0; beat < safeBpb; ++beat)
                    theory::addNote(c, 36, 114 - (beat % 2) * 6, b0 + beat, 0.25);
            }
            else if (isBreakbeat)
            {
                theory::addNote(c, 36, 118, b0, 0.25);
                if (safeBpb >= 4)
                {
                    theory::addNote(c, 36, 108, b0 + 2.5, 0.25);
                    if (genre == Genre::DrumAndBass)
                        theory::addNote(c, 36, 98, b0 + 1.5, 0.25);
                }
            }
            else if (isHipHop)
            {
                theory::addNote(c, 36, 116, b0, 0.25);
                if (safeBpb >= 4)
                {
                    theory::addNote(c, 36, 104, b0 + 1.75, 0.25);
                    if (bar % 2 == 1)
                        theory::addNote(c, 36, 100, b0 + 2.5, 0.25);
                }
            }
            else // Rock / Pop
            {
                theory::addNote(c, 36, 114, b0, 0.25);
                if (safeBpb >= 4)
                    theory::addNote(c, 36, 106, b0 + 2.0, 0.25);
                if (variationIdx % 2 == 1 && safeBpb >= 4)
                    theory::addNote(c, 36, 92, b0 + 2.5, 0.25);
            }

            // Snare (38) / Clap (39) backbeat
            if (safeBpb >= 2)
            {
                const int backbeatNote = (genre == Genre::House || genre == Genre::Techno) ? 39 : 38;
                theory::addNote(c, backbeatNote, 106, b0 + 1.0, 0.25);
                if (safeBpb >= 4)
                    theory::addNote(c, backbeatNote, 110, b0 + 3.0, 0.25);
                if (isFillBar && safeBpb >= 4)
                {
                    theory::addNote(c, 38, 86, b0 + 3.5, 0.20);
                    theory::addNote(c, 38, 96, b0 + 3.75, 0.20);
                }
            }

            // Hi-hat (42 closed / 46 open)
            if (isFourOnFloor)
            {
                for (int beat = 0; beat < safeBpb; ++beat)
                {
                    theory::addNote(c, 46, 86, b0 + beat + 0.5, 0.25);
                    if (variation01 > 0.3f)
                        theory::addNote(c, 42, 62, b0 + beat + 0.25, 0.15);
                }
            }
            else
            {
                const double step = (isHipHop && genre == Genre::HipHop && variation01 > 0.55f) ? 0.25 : 0.5;
                for (double off = 0.0; off < static_cast<double>(safeBpb); off += step)
                {
                    const int vel = (std::fmod(off, 1.0) < 0.01) ? 80 : 58;
                    theory::addNote(c, 42, vel, b0 + off, 0.18);
                }
            }
        }
        return c;
    }

    if (role == TrackRole::BassSub)
    {
        for (int bar = 0; bar < 4; ++bar)
        {
            const int deg = prog[static_cast<size_t>(bar)];
            const int nextDeg = prog[static_cast<size_t>((bar + 1) % 4)];
            const int root = theory::scaleDegreeMidi(rootPc, scaleIdx, deg, 2);
            const int fifth = theory::scaleDegreeMidi(rootPc, scaleIdx, deg + 4, 2);
            const int nextRoot = theory::scaleDegreeMidi(rootPc, scaleIdx, nextDeg, 2);
            const int passing = theory::snapToScale(root + ((nextRoot > root) ? 2 : -2), rootPc, scaleIdx);
            const double b0 = static_cast<double>(bar * safeBpb);

            if (isFourOnFloor)
            {
                for (int beat = 0; beat < safeBpb; ++beat)
                {
                    theory::addNote(c, root, 108, b0 + beat + 0.5, 0.38);
                    if (beat == safeBpb - 1 && variationIdx % 2 == 1)
                        theory::addNote(c, passing, 90, b0 + beat + 0.75, 0.22);
                }
            }
            else if (isHipHop)
            {
                theory::addNote(c, root, 114, b0, 1.25);
                if (safeBpb >= 4)
                {
                    theory::addNote(c, root, 102, b0 + 1.75, 0.6);
                    theory::addNote(c, (variationIdx % 2 == 0) ? fifth : root + 12, 94, b0 + 2.5, 0.65);
                    theory::addNote(c, passing, 86, b0 + 3.5, 0.45);
                }
            }
            else
            {
                for (int beat = 0; beat < safeBpb; ++beat)
                {
                    int note = root;
                    if (beat == 2 && safeBpb >= 4) note = fifth;
                    else if (beat == 3 && safeBpb >= 4) note = (variationIdx % 2 == 0) ? root + 12 : passing;
                    theory::addNote(c, note, beat == 0 ? 112 : 94, b0 + beat, 0.45);
                    theory::addNote(c, root, 80, b0 + beat + 0.5, 0.40);
                }
            }
        }
        return c;
    }

    if (role == TrackRole::ChordsKeys)
    {
        std::vector<int> prevVoicing;
        for (int bar = 0; bar < 4; ++bar)
        {
            const auto voicing = theory::buildVoicedChord(rootPc, scaleIdx, prog[static_cast<size_t>(bar)],
                                                          useSevenths, prevVoicing, 60);
            prevVoicing = voicing;
            const double b0 = static_cast<double>(bar * safeBpb);

            if (variation01 > 0.6f && (variationIdx % 2 == 1))
            {
                // Broken chord / arpeggiated texture keeping exact voice-led tones
                const int nTones = static_cast<int>(voicing.size());
                for (int step = 0; step < safeBpb * 2; ++step)
                {
                    const int tone = voicing[static_cast<size_t>(step % nTones)];
                    theory::addNote(c, tone, (step % 2 == 0) ? 92 : 76, b0 + step * 0.5, 0.45);
                }
            }
            else if (isFourOnFloor && genre == Genre::House)
            {
                // Classic rhythmic house stabs
                for (double off : { 0.0, 1.5, 3.0 })
                {
                    if (off >= static_cast<double>(safeBpb)) continue;
                    for (int n : voicing)
                        theory::addNote(c, n, 88, b0 + off, 0.45);
                }
            }
            else
            {
                // Sustained voice-led chord pad/keys
                for (int n : voicing)
                    theory::addNote(c, n, 86, b0, static_cast<double>(safeBpb) - 0.1);
            }
        }
        return c;
    }

    if (role == TrackRole::LeadSynth)
    {
        // Build a 2-bar motif (call), then repeat & resolve in bars 3-4 (response)
        struct MotifEvent { double beatOffset; double len; int degreeDelta; int vel; };
        std::vector<MotifEvent> motif;
        const int motifBeats = safeBpb * 2;
        double cur = 0.0;
        int curDelta = 0;
        while (cur < static_cast<double>(motifBeats))
        {
            const bool strongBeat = (std::fmod(cur, 1.0) < 0.01);
            const double durPick = (theory::rand01(roleSeed) < 0.35) ? 0.5 : (theory::rand01(roleSeed) < 0.65 ? 1.0 : 0.25);
            const double len = std::min(durPick, static_cast<double>(motifBeats) - cur);
            if (strongBeat || theory::rand01(roleSeed) < 0.68)
            {
                static const int stepChoices[] = { -2, -1, 0, 1, 2 };
                curDelta = juce::jlimit(-3, 7, curDelta + stepChoices[static_cast<size_t>(theory::splitMix64(roleSeed) % 5)]);
                motif.push_back({ cur, len * 0.9, curDelta, strongBeat ? 104 : 88 });
            }
            cur += durPick;
        }

        const int leadOct = (mood == Mood::Dark) ? 4 : 5;
        for (int phrase = 0; phrase < 2; ++phrase)
        {
            const double pStart = static_cast<double>(phrase * motifBeats);
            for (const auto& ev : motif)
            {
                const double absBeat = pStart + ev.beatOffset;
                const int barIdx = juce::jlimit(0, 3, static_cast<int>(absBeat) / safeBpb);
                const int chordDeg = prog[static_cast<size_t>(barIdx)];
                const bool strong = (std::fmod(ev.beatOffset, 1.0) < 0.01);
                int deg = chordDeg + ev.degreeDelta;
                if (strong)
                {
                    // Anchor strong beats onto chord tones (root, 3rd, 5th)
                    const int rel = ((deg - chordDeg) % 7 + 7) % 7;
                    if (rel == 1 || rel == 3 || rel == 5)
                        deg += 1;
                }
                if (phrase == 1 && barIdx == 3 && ev.beatOffset > static_cast<double>(motifBeats) - 1.5)
                    deg = 0; // Resolve cadence to tonic
                int note = theory::scaleDegreeMidi(rootPc, scaleIdx, deg, leadOct);
                note = juce::jlimit(55, 88, theory::snapToScale(note, rootPc, scaleIdx));
                theory::addNote(c, note, ev.vel, absBeat, ev.len);
            }
        }
        return c;
    }

    // Vocals / FXAmbience / Auto: sparse chord guide tones (root / 5th)
    for (int bar = 0; bar < 4; ++bar)
    {
        const int deg = prog[static_cast<size_t>(bar)];
        const double b0 = static_cast<double>(bar * safeBpb);
        const int n1 = theory::scaleDegreeMidi(rootPc, scaleIdx, deg, 4);
        const int n2 = theory::scaleDegreeMidi(rootPc, scaleIdx, deg + 4, 4);
        theory::addNote(c, n1, 78, b0, static_cast<double>(safeBpb) * 0.85);
        if (variationIdx % 2 == 1)
            theory::addNote(c, n2, 68, b0 + safeBpb * 0.5, static_cast<double>(safeBpb) * 0.45);
    }
    return c;
}

bool pickExpressivePluginParam(const PluginRack& rack, int& outSlot, int& outParam, juce::String& outLabel)
{
    const int numSlots = rack.getNumSlots();
    for (int s = 0; s < numSlots; ++s)
    {
        if (rack.isBypassed(s))
            continue;
        const int numParams = rack.getNumPluginParams(s);
        if (numParams <= 0)
            continue;

        int chosen = -1;
        int fallback = -1;
        for (int p = 0; p < juce::jmin(numParams, 64); ++p)
        {
            const juce::String pname = rack.getPluginParamName(s, p).toLowerCase();
            if (pname.contains("bypass") || pname.contains("mute") || pname.contains("enable"))
                continue;
            if (fallback < 0)
                fallback = p;
            if (pname.contains("cutoff") || pname.contains("filter") || pname.contains("freq")
                || pname.contains("tone") || pname.contains("drive") || pname.contains("decay")
                || pname.contains("res") || pname.contains("morph") || pname.contains("mix")
                || pname.contains("depth"))
            {
                chosen = p;
                break;
            }
        }
        if (chosen < 0)
            chosen = fallback;
        if (chosen >= 0)
        {
            outSlot = s;
            outParam = chosen;
            outLabel = rack.getPluginName(s) + " " + rack.getPluginParamName(s, chosen);
            return true;
        }
    }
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

juce::StringArray getTheoryKeyNames()
{
    return {
        "Auto Key", "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
    };
}

juce::StringArray getTheoryScaleNames()
{
    return {
        "Auto Scale", "Major", "Natural Minor", "Harmonic Minor",
        "Dorian", "Phrygian", "Lydian", "Mixolydian", "Minor Pentatonic"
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
                                   double barBeats, bool isPlaying)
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

    if (isPlaying && barBeats > 0.1 && startBeat >= 0.0)
    {
        const double bar = startBeat / barBeats;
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

void PlasticGenEngine::rebuildEditablePlan(ComposeTemplate tmpl, double bpm, int barBeats)
{
    std::vector<ComposeSectionInfo> plan;
    {
        const juce::ScopedLock sl(analysisLock);
        if (loadedBrain.valid && !loadedBrain.arrangement.empty())
            plan = loadedBrain.arrangement;
    }
    if (!plan.empty())
    {
        // Use loaded brain arrangement as the starting blueprint.
    }
    else if (tmpl == ComposeTemplate::QuickSketch)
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
    const int bpb = juce::jmax(1, barBeats);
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

void PlasticGenEngine::resetTimeline(StudioEngine* engine)
{
    globalAutoCorrect.store(false);

    for (auto& s : laneSlots)
    {
        s.highestSectionSeen.store(-1);
        for (auto& e : s.sectionEnergy) e.store(0.0f);
        for (auto& d : s.sectionMidiDensity) d.store(0.0f);
        for (auto& p : s.sectionAvgPitch) p.store(0.0f);
        s.cmdGainTrimDb.store(0.0f);
        s.cmdLowMidCutDb.store(0.0f);
        s.cmdHighShelfDb.store(0.0f);
        s.cmdStereoWidthScale.store(1.0f);
    }

    masterCmdGainDb.store(0.0f);
    masterCmdMudDb.store(0.0f);
    masterCmdAirDb.store(0.0f);
    masterCmdCeilingDb.store(-1.0f);
    masterCmdLimiterOn.store(false);

    {
        const juce::ScopedLock sl(analysisLock);
        aggregatedTimeline.fill(0.0f);
        maxSectionSeen = -1;
        suggestions.clear();
        editablePlan.clear();
        lastComposePlan.clear();
    }

    if (engine != nullptr)
    {
        engine->pushUndoSnapshot();
        engine->clearAllAutomationLanes();
        const int numLanes = engine->getNumLanes();
        for (int i = 0; i < numLanes; ++i)
        {
            if (auto* lane = engine->getLane(i))
            {
                lane->gain.store(1.0f);
                lane->pan.store(0.0f);
                lane->mono.store(false);
            }
        }
        engine->setMasterGain(defaultMasterGain);
        engine->markDirty();
    }
}

void PlasticGenEngine::runAnalysis(const StudioEngine& engine)
{
    const auto genre = getGenre();
    const auto mood = getMood();
    const auto purpose = getPurpose();
    auto profile = getGenreProfile(genre);
    juce::String brainProfileName;
    {
        const juce::ScopedLock sl(analysisLock);
        if (loadedBrain.valid && loadedBrain.hasTarget)
        {
            brainProfileName = loadedBrain.name;
            profile.name = brainProfileName.toRawUTF8();
            profile.targetSubRatio = loadedBrain.targetSubRatio;
            profile.targetLowMidRatio = loadedBrain.targetLowMidRatio;
            profile.targetHighMidRatio = loadedBrain.targetHighMidRatio;
            profile.targetAirRatio = loadedBrain.targetAirRatio;
            profile.idealCrestDb = loadedBrain.idealCrestDb;
            profile.maxLowMidMudDb = loadedBrain.maxLowMidMudDb;
            profile.requiresTightMonoSub = loadedBrain.requiresTightMonoSub;
        }
    }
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
                {
                    for (auto& n : c.midiNotes)
                        n.note = juce::jlimit(0, 127, n.note + st);
                    for (int it = 0; it < Clip::iterationCount; ++it)
                    {
                        if (!c.iterationCustom[static_cast<size_t>(it)])
                            continue;
                        for (auto& n : c.iterationNotes[static_cast<size_t>(it)])
                            n.note = juce::jlimit(0, 127, n.note + st);
                    }
                }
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

bool PlasticGenEngine::loadBrainFromFile(const juce::File& file, juce::String& errorOut)
{
    errorOut.clear();
    if (!file.existsAsFile())
    {
        errorOut = "Brain file not found.";
        return false;
    }

    juce::var parsed;
    const auto parseResult = juce::JSON::parse(file.loadFileAsString(), parsed);
    if (parseResult.failed() || !parsed.isObject())
    {
        errorOut = "Invalid JSON: " + parseResult.getErrorMessage();
        return false;
    }

    auto* obj = parsed.getDynamicObject();
    if (obj == nullptr)
    {
        errorOut = "Root JSON element must be an object.";
        return false;
    }

    const juce::String fmt = obj->getProperty("format").toString();
    if (fmt.isNotEmpty() && fmt != "pgbrain")
    {
        errorOut = "Unsupported format '" + fmt + "' (expected 'pgbrain').";
        return false;
    }

    GenreBrain b;
    b.valid = true;
    b.version = juce::jmax(1, static_cast<int>(obj->getProperty("version")));
    b.name = obj->getProperty("name").toString().trim();
    if (b.name.isEmpty())
        b.name = file.getFileNameWithoutExtension();
    b.genreName = obj->getProperty("genre").toString().trim();
    b.moodName = obj->getProperty("mood").toString().trim();
    b.author = obj->getProperty("author").toString().trim();

    if (const auto bpmVar = obj->getProperty("bpmRange"); bpmVar.isArray() && bpmVar.size() >= 2)
    {
        b.bpmMin = juce::jlimit(40, 240, static_cast<int>(bpmVar[0]));
        b.bpmMax = juce::jlimit(b.bpmMin, 240, static_cast<int>(bpmVar[1]));
    }

    if (const auto cdVar = obj->getProperty("composerDefaults"); cdVar.isObject())
    {
        if (auto* cd = cdVar.getDynamicObject())
        {
            b.hasComposerDefaults = true;
            const juce::String modeStr = cd->getProperty("mode").toString().trim().toLowerCase();
            b.defaultComposeMode = (modeStr == "theory_writer") ? ComposeMode::TheoryWriter
                                : (modeStr == "writer") ? ComposeMode::Writer
                                                        : ComposeMode::Arranger;
            if (cd->hasProperty("intensity"))
                b.defaultIntensity = juce::jlimit(0, 100, static_cast<int>(cd->getProperty("intensity")));
            if (cd->hasProperty("patternVariation"))
                b.defaultPatternVariation = juce::jlimit(0, 100, static_cast<int>(cd->getProperty("patternVariation")));
            if (cd->hasProperty("theoryKey"))
                b.defaultTheoryKey = juce::jlimit(0, 12, static_cast<int>(cd->getProperty("theoryKey")));
            if (cd->hasProperty("theoryScale"))
                b.defaultTheoryScale = juce::jlimit(0, 8, static_cast<int>(cd->getProperty("theoryScale")));
            if (cd->hasProperty("moodIndex"))
                b.defaultMood = juce::jlimit(0, 5, static_cast<int>(cd->getProperty("moodIndex")));
        }
    }

    if (const auto tgtVar = obj->getProperty("target"); tgtVar.isObject())
    {
        if (auto* t = tgtVar.getDynamicObject())
        {
            b.hasTarget = true;
            b.targetSubRatio = juce::jlimit(0.05f, 0.80f, static_cast<float>(static_cast<double>(t->getProperty("subRatio"))));
            b.targetLowMidRatio = juce::jlimit(0.05f, 0.80f, static_cast<float>(static_cast<double>(t->getProperty("lowMidRatio"))));
            b.targetHighMidRatio = juce::jlimit(0.05f, 0.80f, static_cast<float>(static_cast<double>(t->getProperty("highMidRatio"))));
            b.targetAirRatio = juce::jlimit(0.05f, 0.80f, static_cast<float>(static_cast<double>(t->getProperty("airRatio"))));
            b.idealCrestDb = juce::jlimit(2.0f, 24.0f, static_cast<float>(static_cast<double>(t->getProperty("idealCrestDb"))));
            b.maxLowMidMudDb = juce::jlimit(-40.0f, -6.0f, static_cast<float>(static_cast<double>(t->getProperty("maxLowMidMudDb"))));
            b.requiresTightMonoSub = static_cast<bool>(t->getProperty("requiresTightMonoSub"));
        }
    }

    if (const auto arrVar = obj->getProperty("arrangement"); arrVar.isArray())
    {
        for (int i = 0; i < arrVar.size() && static_cast<int>(b.arrangement.size()) < kMaxComposeSections; ++i)
        {
            if (auto* sObj = arrVar[i].getDynamicObject())
            {
                ComposeSectionInfo info;
                info.type = parseSectionKey(sObj->getProperty("section").toString());
                info.lengthBars = juce::jlimit(2, 64, static_cast<int>(sObj->getProperty("bars")));
                b.arrangement.push_back(info);
            }
        }
        recomputePlanStartBars(b.arrangement);
        int sumBars = 0;
        for (const auto& s : b.arrangement)
            sumBars += s.lengthBars;
        b.totalBars = sumBars;
    }

    if (const auto rrVar = obj->getProperty("roleRules"); rrVar.isObject())
    {
        if (auto* rr = rrVar.getDynamicObject())
        {
            for (const auto& prop : rr->getProperties())
            {
                const int rIdx = juce::jlimit(0, 6, static_cast<int>(parseRoleKey(prop.name.toString())));
                if (auto* secMap = prop.value.getDynamicObject())
                {
                    for (const auto& sProp : secMap->getProperties())
                    {
                        const int sIdx = juce::jlimit(0, 5, static_cast<int>(parseSectionKey(sProp.name.toString())));
                        if (auto* ruleObj = sProp.value.getDynamicObject())
                        {
                            BrainRoleRule rule;
                            rule.active = ruleObj->hasProperty("active") ? static_cast<bool>(ruleObj->getProperty("active")) : true;
                            rule.buildHpf = ruleObj->hasProperty("buildHpf") ? static_cast<bool>(ruleObj->getProperty("buildHpf")) : false;
                            rule.octaveLift = ruleObj->hasProperty("octaveLift") ? static_cast<bool>(ruleObj->getProperty("octaveLift")) : false;
                            rule.preDropMute = ruleObj->hasProperty("preDropMute") ? static_cast<bool>(ruleObj->getProperty("preDropMute")) : false;
                            rule.gainScale = ruleObj->hasProperty("gainScale")
                                                 ? juce::jlimit(0.0f, 2.0f, static_cast<float>(static_cast<double>(ruleObj->getProperty("gainScale"))))
                                                 : 1.0f;
                            rule.sourceSlot = ruleObj->hasProperty("sourceSlot")
                                                  ? juce::jlimit(-1, 7, static_cast<int>(ruleObj->getProperty("sourceSlot")))
                                                  : -1;
                            rule.cycleMode = ruleObj->hasProperty("cycleMode")
                                                 ? juce::jlimit(-1, 1, static_cast<int>(ruleObj->getProperty("cycleMode")))
                                                 : -1;
                            rule.useIterations = ruleObj->hasProperty("useIterations")
                                                     ? static_cast<bool>(ruleObj->getProperty("useIterations"))
                                                     : false;
                            b.roleRules[static_cast<size_t>(rIdx)][static_cast<size_t>(sIdx)] = rule;
                            b.hasRoleRule[static_cast<size_t>(rIdx)][static_cast<size_t>(sIdx)] = true;
                            ++b.ruleCount;
                        }
                    }
                }
            }
        }
    }

    if (b.arrangement.empty() && !b.hasTarget)
    {
        errorOut = "Brain file contains neither arrangement nor target data.";
        return false;
    }

    {
        const juce::ScopedLock sl(analysisLock);
        loadedBrain = std::move(b);
        if (!loadedBrain.arrangement.empty())
            editablePlan = loadedBrain.arrangement;
        int rolesSeen = 0;
        for (int r = 0; r < 7; ++r)
        {
            bool anyRule = false;
            for (int s = 0; s < 6; ++s)
                if (loadedBrain.hasRoleRule[static_cast<size_t>(r)][static_cast<size_t>(s)])
                    anyRule = true;
            if (anyRule)
                ++rolesSeen;
        }
        loadedBrain.activeRoleCount = rolesSeen;

        if (loadedBrain.hasComposerDefaults)
        {
            composeMode.store(static_cast<int>(loadedBrain.defaultComposeMode));
            intensityPercent.store(loadedBrain.defaultIntensity);
            patternVariationPercent.store(loadedBrain.defaultPatternVariation);
            if (loadedBrain.defaultMood >= 0)
                setMood(static_cast<Mood>(loadedBrain.defaultMood));
            theoryKeyIndex.store(juce::jlimit(0, 12, loadedBrain.defaultTheoryKey));
            theoryScaleIndex.store(juce::jlimit(0, 8, loadedBrain.defaultTheoryScale));
        }
    }
    return true;
}

bool PlasticGenEngine::saveBrainFromProject(const StudioEngine& engine, const juce::File& file,
                                            const juce::String& brainName, juce::String& errorOut) const
{
    errorOut.clear();
    const auto genre = getGenre();
    const auto prof = getGenreProfile(genre);
    const int bpb = juce::jmax(1, static_cast<int>(std::round(engine.getBeatsPerBar())));
    const double bpm = juce::jmax(40.0, engine.getTempo());

    std::vector<ComposeSectionInfo> plan;
    {
        const juce::ScopedLock sl(analysisLock);
        plan = editablePlan;
    }
    if (plan.empty())
    {
        errorOut = "No arrangement sections in blueprint yet.";
        return false;
    }
    recomputePlanStartBars(plan);

    int totalBars = 0;
    for (const auto& sec : plan)
        totalBars += sec.lengthBars;

    const auto mood = getMood();
    const auto moodNames = getMoodNames();
    const int moodIdx = juce::jlimit(0, juce::jmax(0, moodNames.size() - 1), static_cast<int>(mood));

    auto root = new juce::DynamicObject();
    root->setProperty("format", "pgbrain");
    root->setProperty("version", 2);
    root->setProperty("name", brainName.isNotEmpty() ? brainName : file.getFileNameWithoutExtension());
    root->setProperty("genre", prof.name);
    root->setProperty("mood", moodNames.isEmpty() ? juce::String("Neutral") : moodNames[moodIdx]);
    root->setProperty("author", "FKSstudio User");
    root->setProperty("savedAt", juce::Time::getCurrentTime().toISO8601(true));

    juce::Array<juce::var> bpmArr;
    bpmArr.add(juce::jlimit(40, 240, static_cast<int>(std::round(bpm - 4.0))));
    bpmArr.add(juce::jlimit(40, 240, static_cast<int>(std::round(bpm + 4.0))));
    root->setProperty("bpmRange", bpmArr);

    auto cdObj = new juce::DynamicObject();
    const auto curMode = getComposeMode();
    cdObj->setProperty("mode", curMode == ComposeMode::TheoryWriter ? "theory_writer"
                             : curMode == ComposeMode::Writer       ? "writer"
                                                                    : "arranger");
    cdObj->setProperty("intensity", getIntensity());
    cdObj->setProperty("patternVariation", getPatternVariation());
    cdObj->setProperty("moodIndex", moodIdx);
    cdObj->setProperty("theoryKey", getTheoryKey());
    cdObj->setProperty("theoryScale", getTheoryScale());
    root->setProperty("composerDefaults", juce::var(cdObj));

    auto tgt = new juce::DynamicObject();
    const float subDb = masterSubDb.load();
    const float lmDb = masterLowMidDb.load();
    const float hmDb = masterHighMidDb.load();
    const float hiDb = masterHighDb.load();
    const float subLin = dbToLin(subDb), lmLin = dbToLin(lmDb), hmLin = dbToLin(hmDb), hiLin = dbToLin(hiDb);
    const float sumLin = subLin + lmLin + hmLin + hiLin;
    if (sumLin > 0.001f)
    {
        tgt->setProperty("subRatio", static_cast<double>(subLin / sumLin));
        tgt->setProperty("lowMidRatio", static_cast<double>(lmLin / sumLin));
        tgt->setProperty("highMidRatio", static_cast<double>(hmLin / sumLin));
        tgt->setProperty("airRatio", static_cast<double>(hiLin / sumLin));
    }
    else
    {
        tgt->setProperty("subRatio", static_cast<double>(prof.targetSubRatio));
        tgt->setProperty("lowMidRatio", static_cast<double>(prof.targetLowMidRatio));
        tgt->setProperty("highMidRatio", static_cast<double>(prof.targetHighMidRatio));
        tgt->setProperty("airRatio", static_cast<double>(prof.targetAirRatio));
    }
    const float measCrest = (sumLin > 0.001f) ? (masterPeakDb.load() - masterRmsDb.load()) : 0.0f;
    tgt->setProperty("idealCrestDb", static_cast<double>(measCrest > 2.0f ? juce::jlimit(2.0f, 24.0f, measCrest) : prof.idealCrestDb));
    tgt->setProperty("maxLowMidMudDb", static_cast<double>(sumLin > 0.001f ? juce::jlimit(-40.0f, -6.0f, lmDb) : prof.maxLowMidMudDb));
    tgt->setProperty("requiresTightMonoSub", prof.requiresTightMonoSub);
    root->setProperty("target", juce::var(tgt));

    juce::Array<juce::var> arr;
    for (const auto& sec : plan)
    {
        auto sObj = new juce::DynamicObject();
        sObj->setProperty("section", sectionKeyFromEnum(sec.type));
        sObj->setProperty("bars", sec.lengthBars);
        arr.add(juce::var(sObj));
    }
    root->setProperty("arrangement", arr);

    // Infer detailed roleRules from clip placement, pitch lift, velocity/gain, pre-drop mute, pattern slots, and iterations
    auto rr = new juce::DynamicObject();
    const int numLanes = juce::jmin(engine.getNumLanes(), kMaxLanes);
    const int roles[] = {
        static_cast<int>(TrackRole::KickDrums),
        static_cast<int>(TrackRole::BassSub),
        static_cast<int>(TrackRole::ChordsKeys),
        static_cast<int>(TrackRole::LeadSynth),
        static_cast<int>(TrackRole::Vocals),
        static_cast<int>(TrackRole::FXAmbience)
    };
    int totalActiveRoles = 0;
    int totalRules = 0;

    auto clipSignature = [](const Clip& c) -> juce::uint64
    {
        juce::uint64 h = 1469598103934665603ULL;
        auto mix = [&](juce::uint64 v) { h ^= v; h *= 1099511628211ULL; };
        mix(static_cast<juce::uint64>(c.pattern + 17));
        mix(static_cast<juce::uint64>(c.midiNotes.size()));
        for (size_t k = 0; k < std::min<size_t>(c.midiNotes.size(), 16); ++k)
        {
            mix(static_cast<juce::uint64>(c.midiNotes[k].note + 1));
            mix(static_cast<juce::uint64>(std::round(c.midiNotes[k].startBeat * 8.0)));
        }
        return h;
    };

    for (int rInt : roles)
    {
        const auto role = static_cast<TrackRole>(rInt);

        // First pass: role-wide baseline pitch, velocity, gain, and unique pattern slots
        double basePitchSum = 0.0;
        int basePitchCount = 0;
        double baseVelSum = 0.0;
        int baseVelCount = 0;
        double baseGainSum = 0.0;
        int baseGainCount = 0;
        std::vector<juce::uint64> roleSignatures;

        for (int i = 0; i < numLanes; ++i)
        {
            const auto* lane = engine.getLane(i);
            if (lane == nullptr) continue;
            if (inferRole(laneSlots[static_cast<size_t>(i)], lane->name) != role) continue;
            if (auto clips = lane->getClips(); clips != nullptr)
            {
                for (const auto& c : *clips)
                {
                    baseGainSum += static_cast<double>(c.gain);
                    ++baseGainCount;
                    for (const auto& n : c.midiNotes)
                    {
                        basePitchSum += static_cast<double>(n.note);
                        ++basePitchCount;
                        baseVelSum += static_cast<double>(n.velocity);
                        ++baseVelCount;
                    }
                    const auto sig = clipSignature(c);
                    if (std::find(roleSignatures.begin(), roleSignatures.end(), sig) == roleSignatures.end()
                        && roleSignatures.size() < 8)
                        roleSignatures.push_back(sig);
                }
            }
        }
        const double basePitchAvg = basePitchCount > 0 ? (basePitchSum / basePitchCount) : 60.0;
        const double baseVelAvg = baseVelCount > 0 ? (baseVelSum / baseVelCount) : 100.0;
        const double baseGainAvg = baseGainCount > 0 ? (baseGainSum / baseGainCount) : 1.0;

        auto secMap = new juce::DynamicObject();
        for (int sInt = 0; sInt < 6; ++sInt)
        {
            const auto secType = static_cast<ComposeSectionType>(sInt);
            int seen = 0;
            int activeCount = 0;
            int preDropMuteVotes = 0;
            int preDropEligible = 0;
            double secPitchSum = 0.0;
            int secPitchCount = 0;
            double secVelSum = 0.0;
            int secVelCount = 0;
            double secGainSum = 0.0;
            int secGainCount = 0;
            int iterCountSeen = 0;
            int cycleModeVotes[2] = { 0, 0 };
            int slotVotes[8] = {};

            for (const auto& spec : plan)
            {
                if (spec.type != secType) continue;
                const int secStart = spec.startBar * bpb;
                const int secEnd = (spec.startBar + spec.lengthBars) * bpb;
                const int lastBarStart = secEnd - bpb;

                for (int i = 0; i < numLanes; ++i)
                {
                    const auto* lane = engine.getLane(i);
                    if (lane == nullptr) continue;
                    if (inferRole(laneSlots[static_cast<size_t>(i)], lane->name) != role) continue;
                    ++seen;
                    bool laneActiveInSec = false;
                    bool laneActiveLastBar = false;
                    if (auto clips = lane->getClips(); clips != nullptr)
                    {
                        for (const auto& c : *clips)
                        {
                            if (c.startBeat < secEnd && (c.startBeat + c.lengthBeats) > secStart)
                            {
                                laneActiveInSec = true;
                                if ((c.startBeat + c.lengthBeats) > lastBarStart)
                                    laneActiveLastBar = true;

                                secGainSum += static_cast<double>(c.gain);
                                ++secGainCount;
                                for (const auto& n : c.midiNotes)
                                {
                                    secPitchSum += static_cast<double>(n.note);
                                    ++secPitchCount;
                                    secVelSum += static_cast<double>(n.velocity);
                                    ++secVelCount;
                                }
                                for (int it = 0; it < Clip::iterationCount; ++it)
                                    if (c.iterationCustom[static_cast<size_t>(it)])
                                        ++iterCountSeen;
                                const int cm = juce::jlimit(0, 1, c.iterationCycleMode);
                                ++cycleModeVotes[cm];

                                const auto sig = clipSignature(c);
                                auto itSig = std::find(roleSignatures.begin(), roleSignatures.end(), sig);
                                if (itSig != roleSignatures.end())
                                {
                                    const size_t sIdx = static_cast<size_t>(std::distance(roleSignatures.begin(), itSig));
                                    if (sIdx < 8)
                                        ++slotVotes[sIdx];
                                }
                            }
                        }
                    }
                    if (laneActiveInSec)
                    {
                        ++activeCount;
                        if (secType == ComposeSectionType::Build && spec.lengthBars > 1)
                        {
                            ++preDropEligible;
                            if (!laneActiveLastBar)
                                ++preDropMuteVotes;
                        }
                    }
                }
            }
            if (seen > 0)
            {
                const bool isActive = (activeCount * 2 >= seen);
                const bool octaveLift = isActive && (secPitchCount >= 4) && ((secPitchSum / secPitchCount) - basePitchAvg >= 9.0);
                const bool preDropMute = isActive && (preDropEligible > 0) && (preDropMuteVotes * 2 >= preDropEligible);

                double gainScale = isActive ? 1.0 : 0.0;
                if (isActive)
                {
                    if (secVelCount >= 4 && baseVelAvg > 1.0)
                        gainScale = juce::jlimit(0.5, 1.5, (secVelSum / secVelCount) / baseVelAvg);
                    else if (secGainCount > 0 && baseGainAvg > 0.05)
                        gainScale = juce::jlimit(0.5, 1.5, (secGainSum / secGainCount) / baseGainAvg);
                }

                int bestSlot = -1;
                int bestVotes = 0;
                if (isActive && roleSignatures.size() > 1)
                {
                    for (int k = 0; k < static_cast<int>(roleSignatures.size()); ++k)
                    {
                        if (slotVotes[k] > bestVotes)
                        {
                            bestVotes = slotVotes[k];
                            bestSlot = k;
                        }
                    }
                }

                const int preferredCycleMode = (cycleModeVotes[1] > cycleModeVotes[0]) ? 1 : (cycleModeVotes[0] > 0 ? 0 : -1);

                auto ruleObj = new juce::DynamicObject();
                ruleObj->setProperty("active", isActive);
                ruleObj->setProperty("buildHpf", isActive && (secType == ComposeSectionType::Build));
                ruleObj->setProperty("octaveLift", octaveLift);
                ruleObj->setProperty("preDropMute", preDropMute);
                ruleObj->setProperty("gainScale", gainScale);
                ruleObj->setProperty("sourceSlot", bestSlot);
                ruleObj->setProperty("cycleMode", preferredCycleMode);
                ruleObj->setProperty("useIterations", iterCountSeen > 0);
                secMap->setProperty(sectionKeyFromEnum(secType), juce::var(ruleObj));
                ++totalRules;
            }
        }
        if (secMap->getProperties().size() > 0)
        {
            rr->setProperty(roleKeyFromEnum(role), juce::var(secMap));
            ++totalActiveRoles;
        }
        else
            delete secMap;
    }
    root->setProperty("roleRules", juce::var(rr));

    auto statsObj = new juce::DynamicObject();
    statsObj->setProperty("sections", static_cast<int>(plan.size()));
    statsObj->setProperty("totalBars", totalBars);
    statsObj->setProperty("activeRoles", totalActiveRoles);
    statsObj->setProperty("rules", totalRules);
    statsObj->setProperty("lanes", numLanes);
    root->setProperty("stats", juce::var(statsObj));

    const juce::String jsonText = juce::JSON::toString(juce::var(root), false);
    if (!file.replaceWithText(jsonText))
    {
        errorOut = "Could not write file: " + file.getFullPathName();
        return false;
    }
    return true;
}

void PlasticGenEngine::clearLoadedBrain()
{
    const juce::ScopedLock sl(analysisLock);
    loadedBrain = GenreBrain {};
}

bool PlasticGenEngine::hasLoadedBrain() const
{
    const juce::ScopedLock sl(analysisLock);
    return loadedBrain.valid;
}

juce::String PlasticGenEngine::getLoadedBrainName() const
{
    const juce::ScopedLock sl(analysisLock);
    return loadedBrain.valid ? loadedBrain.name : juce::String();
}

GenreBrain PlasticGenEngine::getLoadedBrain() const
{
    const juce::ScopedLock sl(analysisLock);
    return loadedBrain;
}

bool PlasticGenEngine::composeArrangement(StudioEngine& engine, Genre genre, ComposeTemplate tmpl)
{
    const ComposeMode curComposeMode = getComposeMode();
    const bool isTheory = (curComposeMode == ComposeMode::TheoryWriter);
    const bool isWriter = (curComposeMode == ComposeMode::Writer || isTheory);
    const uint64_t seedNonce = isWriter ? (writerSeedCounter.fetch_add(1) + 1) : 0;
    const int theoryKeyOpt = getTheoryKey();
    const int theoryScaleOpt = getTheoryScale();
    const int intensity = getIntensity();
    const bool allowAutomation = (intensity > 50);
    const float autoScale = allowAutomation
        ? juce::jlimit(0.0f, 1.0f, static_cast<float>(intensity - 50) / 50.0f)
        : 0.0f;
    const bool allowInstrumentAuto = (intensity > 75);
    const float instAutoScale = allowInstrumentAuto
        ? juce::jlimit(0.0f, 1.0f, static_cast<float>(intensity - 75) / 25.0f)
        : 0.0f;
    const float variation01 = juce::jlimit(0.0f, 1.0f, static_cast<float>(getPatternVariation()) / 100.0f);

    if (isWriter && engine.getNumLanes() <= 0)
    {
        static const char* starterNames[] = { "Drums", "Bass", "Chords", "Lead" };
        for (const char* nm : starterNames)
        {
            if (auto* created = engine.addLane(LaneType::midi); created != nullptr)
                created->name = nm;
        }
    }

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
    GenreBrain activeBrain;
    {
        const juce::ScopedLock sl(analysisLock);
        activeBrain = loadedBrain;
    }

    for (int i = 0; i < numLanes; ++i)
    {
        auto* lane = engine.getLane(i);
        if (lane == nullptr) continue;

        const TrackRole role = inferRole(laneSlots[static_cast<size_t>(i)], lane->name);
        std::vector<Clip> sources;

        if (isWriter)
        {
            // Writer mode: generate fresh cells using FKSstudio's built-in pattern generators.
            if (lane->type == LaneType::audio)
                continue;
            const int numVars = (lane->type == LaneType::tracker) ? 1
                : (variation01 < 0.20f ? 1 : (variation01 < 0.65f ? 2 : 4));
            for (int v = 0; v < numVars; ++v)
            {
                Clip starter = isTheory
                    ? buildTheoryCell(role, genre, mood, lane->type, bpb, v, variation01, seedNonce, theoryKeyOpt, theoryScaleOpt)
                    : buildStarterCell(role, genre, mood, lane->type, bpb, v, variation01, seedNonce);
                if (lane->type != LaneType::tracker && !starter.midiNotes.empty())
                {
                    starter.selectedIteration = -1; // Main cell
                    starter.iterationAutoCycle = false;
                    starter.iterationCycleMode = (role == TrackRole::KickDrums || role == TrackRole::BassSub) ? 1 : 0;
                    if (variation01 >= 0.20f)
                    {
                        for (int it = 0; it < Clip::iterationCount; ++it)
                        {
                            Clip iterCell = isTheory
                                ? buildTheoryCell(role, genre, mood, lane->type, bpb,
                                                  v * 4 + it + 1, variation01, seedNonce + (it + 1) * 97, theoryKeyOpt, theoryScaleOpt)
                                : buildStarterCell(role, genre, mood, lane->type, bpb,
                                                   v * 4 + it + 1, variation01, seedNonce + (it + 1) * 97);
                            if (!iterCell.midiNotes.empty())
                            {
                                starter.iterationNotes[static_cast<size_t>(it)] = std::move(iterCell.midiNotes);
                                starter.iterationCustom[static_cast<size_t>(it)] = true;
                            }
                        }
                    }
                }
                if (lane->type == LaneType::tracker || !starter.midiNotes.empty())
                    sources.push_back(std::move(starter));
            }
        }
        else
        {
            // Arranger mode: strictly arrange from existing Arranger cells and populated SEQ slots.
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
                    c.iterationNotes = slot->iterationNotes;
                    c.iterationCustom = slot->iterationCustom;
                    c.selectedIteration = slot->selectedIteration;
                    c.iterationAutoCycle = slot->iterationAutoCycle;
                    c.iterationCycleMode = slot->iterationCycleMode;
                    c.audioFile = slot->audioFile;
                    c.audioSampleRate = slot->audioSampleRate;
                    c.gain = slot->gain;
                    c.syncToTempo = slot->syncToTempo;
                    c.reverse = slot->reverse;
                    c.audioData = slot->audioData;
                    sources.push_back(std::move(c));
                }
            }
        }

        if (sources.empty())
            continue;
        ClipList newClips;
        std::vector<AutomationPoint> transitionPoints;
        std::vector<AutomationPoint> panAutoPoints;
        std::vector<AutomationPoint> instAutoPoints;
        const bool allowPanAuto = (intensity > 65) && (role == TrackRole::ChordsKeys || role == TrackRole::LeadSynth || role == TrackRole::FXAmbience);
        const float panAutoScale = allowPanAuto ? juce::jlimit(0.0f, 1.0f, static_cast<float>(intensity - 65) / 35.0f) : 0.0f;
        const float basePanNorm = juce::jlimit(0.0f, 1.0f, (lane->pan.load() + 1.0f) * 0.5f);
        int instSlot = -1;
        int instParam = -1;
        juce::String instParamLabel;
        float instBaseVal = 0.5f;
        const bool hasInstTarget = allowInstrumentAuto
            && pickExpressivePluginParam(lane->fxRack, instSlot, instParam, instParamLabel);
        if (hasInstTarget)
            instBaseVal = juce::jlimit(0.0f, 1.0f, lane->fxRack.getPluginParamValue(instSlot, instParam));
        int nextId = 1;
        int dropCount = 0;
        bool hasTransitionCurve = false;

        for (const auto& spec : blueprint)
        {
            const int occ = (spec.type == ComposeSectionType::DropChorus) ? dropCount++ : 0;
            uint8_t flags = computeMaskForRole(genre, mood, role, spec.type, occ);
            float brainGainScale = 1.0f;
            int brainSourceSlot = -1;
            int brainCycleMode = -1;
            if (activeBrain.valid)
            {
                const int rIdx = juce::jlimit(0, 6, static_cast<int>(role));
                const int sIdx = juce::jlimit(0, 5, static_cast<int>(spec.type));
                if (activeBrain.hasRoleRule[static_cast<size_t>(rIdx)][static_cast<size_t>(sIdx)])
                {
                    const auto& rule = activeBrain.roleRules[static_cast<size_t>(rIdx)][static_cast<size_t>(sIdx)];
                    flags = 0;
                    if (rule.active)      flags |= SectionFlags::Active;
                    if (rule.buildHpf)    flags |= SectionFlags::BuildHPF;
                    if (rule.octaveLift)  flags |= SectionFlags::OctaveLift;
                    if (rule.preDropMute) flags |= SectionFlags::PreDropMute;
                    brainGainScale = juce::jlimit(0.0f, 2.0f, rule.gainScale);
                    brainSourceSlot = rule.sourceSlot;
                    brainCycleMode = rule.cycleMode;
                }
            }
            const int secStartBeat = spec.startBar * bpb;
            const int secFullEndBeat = (spec.startBar + spec.lengthBars) * bpb;

            if ((flags & SectionFlags::Active) != 0)
            {
                const int effBars = ((flags & SectionFlags::PreDropMute) != 0 && spec.lengthBars > 1)
                                        ? (spec.lengthBars - 1)
                                        : spec.lengthBars;
                const int secEndBeat = (spec.startBar + effBars) * bpb;
                const int pitchOffset = ((flags & SectionFlags::OctaveLift) != 0) ? 12 : 0;

                // Pick source variation based on section type and pattern variation level.
                size_t srcIdx = 0;
                if (brainSourceSlot >= 0 && !sources.empty())
                    srcIdx = static_cast<size_t>(brainSourceSlot) % sources.size();
                else if (variation01 >= 0.20f)
                {
                    if (sources.size() >= 2 && spec.type == ComposeSectionType::DropChorus)
                        srcIdx = (occ >= 1 && sources.size() >= 4) ? 3 : 1;
                    else if (sources.size() >= 3 && spec.type == ComposeSectionType::Breakdown)
                        srcIdx = 2;
                    else if (sources.size() >= 2 && spec.type == ComposeSectionType::Build)
                        srcIdx = (sources.size() >= 4) ? 2 : 1;
                    else if (sources.size() >= 2 && (spec.type == ComposeSectionType::Intro || spec.type == ComposeSectionType::Outro))
                        srcIdx = sources.size() - 1;
                }

                const Clip& chosen = sources[srcIdx];
                const int srcLen = juce::jmax(bpb, chosen.lengthBeats);
                const float laneGainNorm = juce::jlimit(0.0f, 1.0f, lane->gain.load() * 0.5f * brainGainScale);

                // Transition automation curves only when PlasticGen Intensity > 50%.
                if (allowAutomation)
                {
                    if ((flags & SectionFlags::BuildHPF) != 0)
                    {
                        hasTransitionCurve = true;
                        if (spec.type == ComposeSectionType::Intro)
                        {
                            const float startG = laneGainNorm * (1.0f - 0.65f * autoScale);
                            transitionPoints.push_back({ static_cast<double>(secStartBeat), startG });
                            transitionPoints.push_back({ static_cast<double>(secFullEndBeat), laneGainNorm });
                        }
                        else if (spec.type == ComposeSectionType::Build)
                        {
                            const float startG = laneGainNorm * (1.0f - 0.45f * autoScale);
                            const float endG = juce::jlimit(0.0f, 1.0f, laneGainNorm * (1.0f + 0.05f * autoScale));
                            transitionPoints.push_back({ static_cast<double>(secStartBeat), startG });
                            transitionPoints.push_back({ static_cast<double>(secEndBeat), endG });
                        }
                        else if (spec.type == ComposeSectionType::Outro)
                        {
                            const float endG = laneGainNorm * (1.0f - autoScale);
                            transitionPoints.push_back({ static_cast<double>(secStartBeat), laneGainNorm });
                            transitionPoints.push_back({ static_cast<double>(secFullEndBeat), endG });
                        }
                    }
                    else
                    {
                        // Give every active lane dynamic section contrast scaled by Intensity (> 50%).
                        hasTransitionCurve = true;
                        float secGain = laneGainNorm;
                        if (spec.type == ComposeSectionType::Verse)
                            secGain = laneGainNorm * (1.0f - 0.14f * autoScale);
                        else if (spec.type == ComposeSectionType::DropChorus)
                            secGain = juce::jlimit(0.0f, 1.0f, laneGainNorm * (1.0f + 0.10f * autoScale));
                        else if (spec.type == ComposeSectionType::Breakdown)
                            secGain = laneGainNorm * (1.0f - 0.25f * autoScale);
                        transitionPoints.push_back({ static_cast<double>(secStartBeat), secGain });
                        if (spec.type == ComposeSectionType::DropChorus || spec.type == ComposeSectionType::Breakdown)
                            transitionPoints.push_back({ static_cast<double>(secFullEndBeat), laneGainNorm });
                    }

                    if (allowPanAuto)
                    {
                        const auto clamp01 = [](float v) { return juce::jlimit(0.0f, 1.0f, v); };
                        const float dir = (i % 2 == 0) ? 1.0f : -1.0f;
                        const double s0 = static_cast<double>(secStartBeat);
                        const double s1 = static_cast<double>(secFullEndBeat);
                        if (spec.type == ComposeSectionType::Build)
                        {
                            panAutoPoints.push_back({ s0, clamp01(basePanNorm - 0.22f * panAutoScale * dir) });
                            panAutoPoints.push_back({ s1, clamp01(basePanNorm + 0.22f * panAutoScale * dir) });
                        }
                        else if (spec.type == ComposeSectionType::Breakdown)
                        {
                            panAutoPoints.push_back({ s0, clamp01(basePanNorm + 0.18f * panAutoScale * dir) });
                            panAutoPoints.push_back({ s1, clamp01(basePanNorm - 0.18f * panAutoScale * dir) });
                        }
                        else
                        {
                            panAutoPoints.push_back({ s0, basePanNorm });
                        }
                    }
                }

                // Instrument/FX parameter automation when PlasticGen Intensity > 75%.
                if (hasInstTarget)
                {
                    const auto clamp01 = [](float v) { return juce::jlimit(0.0f, 1.0f, v); };
                    const double s0 = static_cast<double>(secStartBeat);
                    const double s1 = static_cast<double>(secFullEndBeat);
                    if (spec.type == ComposeSectionType::Intro)
                    {
                        instAutoPoints.push_back({ s0, clamp01(instBaseVal - 0.25f * instAutoScale) });
                        instAutoPoints.push_back({ s1, instBaseVal });
                    }
                    else if (spec.type == ComposeSectionType::Build)
                    {
                        instAutoPoints.push_back({ s0, clamp01(instBaseVal - 0.20f * instAutoScale) });
                        instAutoPoints.push_back({ static_cast<double>(secEndBeat), clamp01(instBaseVal + 0.35f * instAutoScale) });
                    }
                    else if (spec.type == ComposeSectionType::DropChorus)
                    {
                        instAutoPoints.push_back({ s0, clamp01(instBaseVal + 0.10f * instAutoScale) });
                        instAutoPoints.push_back({ 0.5 * (s0 + s1), clamp01(instBaseVal + 0.22f * instAutoScale) });
                        instAutoPoints.push_back({ s1, clamp01(instBaseVal + 0.05f * instAutoScale) });
                    }
                    else if (spec.type == ComposeSectionType::Breakdown)
                    {
                        instAutoPoints.push_back({ s0, clamp01(instBaseVal - 0.22f * instAutoScale) });
                    }
                    else if (spec.type == ComposeSectionType::Outro)
                    {
                        instAutoPoints.push_back({ s0, instBaseVal });
                        instAutoPoints.push_back({ s1, clamp01(instBaseVal - 0.30f * instAutoScale) });
                    }
                    else
                    {
                        instAutoPoints.push_back({ s0, instBaseVal });
                    }
                }

                for (int beat = secStartBeat; beat < secEndBeat; beat += srcLen)
                {
                    Clip c = chosen;
                    c.id = nextId++;
                    c.startBeat = beat;
                    c.lengthBeats = juce::jmin(srcLen, secEndBeat - beat);
                    if (brainCycleMode >= 0)
                        c.iterationCycleMode = juce::jlimit(0, 1, brainCycleMode);

                    // Trim, transpose, and velocity-ramp both main and custom iteration MIDI notes.
                    const double maxLen = static_cast<double>(c.lengthBeats);
                    const bool isBuildRamp = (allowAutomation && spec.type == ComposeSectionType::Build);
                    const double totalSpan = juce::jmax(1.0, static_cast<double>(secEndBeat - secStartBeat));
                    auto transformNotes = [&](std::vector<MidiNote>& notes)
                    {
                        if (notes.empty())
                            return;
                        notes.erase(
                            std::remove_if(notes.begin(), notes.end(),
                                           [maxLen](const MidiNote& mn) { return mn.startBeat >= maxLen; }),
                            notes.end());
                        for (auto& mn : notes)
                        {
                            if (mn.startBeat + mn.lengthBeats > maxLen)
                                mn.lengthBeats = juce::jmax(0.05, maxLen - mn.startBeat);
                            if (pitchOffset != 0)
                                mn.note = juce::jlimit(0, 127, mn.note + pitchOffset);
                            if (isBuildRamp)
                            {
                                const double frac = juce::jlimit(0.0, 1.0,
                                    (static_cast<double>(beat) + mn.startBeat - secStartBeat) / totalSpan);
                                mn.velocity = juce::jlimit(1, 127,
                                    static_cast<int>(std::round(mn.velocity * (1.0 - 0.40 * autoScale * (1.0 - frac)))));
                            }
                        }
                    };
                    transformNotes(c.midiNotes);
                    for (int it = 0; it < Clip::iterationCount; ++it)
                        if (c.iterationCustom[static_cast<size_t>(it)])
                            transformNotes(c.iterationNotes[static_cast<size_t>(it)]);

                    // Gentle gain ramp on repeated audio cells during Intro/Outro/Build
                    if (allowAutomation && (flags & SectionFlags::BuildHPF) != 0 && lane->type == LaneType::audio)
                    {
                        const float span = juce::jmax(1.0f, static_cast<float>(secEndBeat - secStartBeat));
                        const float frac = juce::jlimit(0.0f, 1.0f, static_cast<float>(beat - secStartBeat) / span);
                        if (spec.type == ComposeSectionType::Outro)
                            c.gain *= (1.0f - 0.65f * autoScale * frac);
                        else
                            c.gain *= (1.0f - 0.55f * autoScale * (1.0f - frac));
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

            // Write real fade/swell automation lane when Intensity > 50%
            if (allowAutomation && hasTransitionCurve && transitionPoints.size() >= 2)
            {
                AutomationParamDesc target;
                target.kind = AutomationParamKind::laneGain;
                target.laneIndex = i;
                target.label = lane->name + " Gain";
                const int autoId = engine.addAutomationLane(target);
                if (autoId >= 0)
                    engine.setAutomationLanePoints(autoId, std::move(transitionPoints));
            }

            // Write subtle section pan automation when Intensity > 65%
            if (allowPanAuto && panAutoPoints.size() >= 2)
            {
                AutomationParamDesc panTarget;
                panTarget.kind = AutomationParamKind::lanePan;
                panTarget.laneIndex = i;
                panTarget.label = lane->name + " Pan";
                const int autoId = engine.addAutomationLane(panTarget);
                if (autoId >= 0)
                    engine.setAutomationLanePoints(autoId, std::move(panAutoPoints));
            }

            // Write instrument/FX plugin parameter automation when Intensity > 75%
            if (hasInstTarget && instAutoPoints.size() >= 2)
            {
                AutomationParamDesc pTarget;
                pTarget.kind = AutomationParamKind::pluginParam;
                pTarget.laneIndex = i;
                pTarget.pluginSlot = instSlot;
                pTarget.pluginParamIndex = instParam;
                pTarget.label = lane->name + " " + instParamLabel;
                const int autoId = engine.addAutomationLane(pTarget);
                if (autoId >= 0)
                    engine.setAutomationLanePoints(autoId, std::move(instAutoPoints));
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


//  ---------------------------------------------------------------------------
//  PG-Infusion: music-theory-guided 4-iteration generator for any cell.
//  ---------------------------------------------------------------------------
static bool generateInfusedIterations(const std::vector<MidiNote>& mainNotes,
                                      double clipLenBeats,
                                      int bpb,
                                      TrackRole role,
                                      int keyOpt,
                                      int scaleOpt,
                                      std::array<std::vector<MidiNote>, 4>& outIters,
                                      int& ioNextNoteId)
{
    if (mainNotes.empty())
        return false;

    const int safeBpb = juce::jmax(1, bpb);
    const double safeLen = std::max(static_cast<double>(safeBpb), clipLenBeats);

    // Pitch-class histogram & drum heuristic
    std::array<double, 12> pcHist {};
    std::array<bool, 128> usedPitches {};
    int drumRangeCount = 0;
    int lowestNote = 127;
    for (const auto& n : mainNotes)
    {
        if (n.muted) continue;
        const int note = juce::jlimit(0, 127, n.note);
        pcHist[static_cast<size_t>(note % 12)] += 1.0 + static_cast<double>(n.velocity) / 127.0;
        usedPitches[static_cast<size_t>(note)] = true;
        if (note >= 35 && note <= 51) ++drumRangeCount;
        if (note < lowestNote) lowestNote = note;
    }
    int uniquePitches = 0;
    for (bool b : usedPitches) if (b) ++uniquePitches;
    const bool isDrumCell = (role == TrackRole::KickDrums)
        || (drumRangeCount * 5 >= static_cast<int>(mainNotes.size()) * 3 && uniquePitches <= 6);

    const auto& defs = theory::getScaleDefs();
    int rootPc = (keyOpt >= 1 && keyOpt <= 12) ? (keyOpt - 1) : 0;
    int scaleIdx = (scaleOpt >= 1 && scaleOpt <= 8) ? (scaleOpt - 1) : 1;

    if (!isDrumCell && (keyOpt <= 0 || scaleOpt <= 0))
    {
        double bestScore = -1.0e9;
        const int rStart = (keyOpt >= 1 && keyOpt <= 12) ? (keyOpt - 1) : 0;
        const int rEnd   = (keyOpt >= 1 && keyOpt <= 12) ? (keyOpt - 1) : 11;
        const int sStart = (scaleOpt >= 1 && scaleOpt <= 8) ? (scaleOpt - 1) : 0;
        const int sEnd   = (scaleOpt >= 1 && scaleOpt <= 8) ? (scaleOpt - 1) : 6;
        for (int r = rStart; r <= rEnd; ++r)
        {
            for (int s = sStart; s <= sEnd; ++s)
            {
                double score = 0.0;
                const auto& sc = defs[static_cast<size_t>(s)].degrees;
                for (int pc = 0; pc < 12; ++pc)
                {
                    const int rel = (pc - r + 12) % 12;
                    bool inScale = false;
                    for (int deg : sc) if (deg == rel) { inScale = true; break; }
                    score += inScale ? pcHist[static_cast<size_t>(pc)] * 1.2 : -pcHist[static_cast<size_t>(pc)] * 1.6;
                }
                score += pcHist[static_cast<size_t>(r)] * 0.35;
                if (lowestNote % 12 == r) score += 0.4;
                if (score > bestScore)
                {
                    bestScore = score;
                    rootPc = r;
                    scaleIdx = s;
                }
            }
        }
    }

    auto shiftDiatonic = [&](int midiNote, int stepDelta) -> int
    {
        const auto& sc = defs[static_cast<size_t>(juce::jlimit(0, 7, scaleIdx))].degrees;
        const int rel = ((midiNote - rootPc) % 12 + 12) % 12;
        int bestDeg = 0;
        int bestD = 99;
        for (int d = 0; d < 7; ++d)
        {
            const int dist = std::abs(sc[static_cast<size_t>(d)] - rel);
            if (dist < bestD) { bestD = dist; bestDeg = d; }
        }
        int targetDeg = bestDeg + stepDelta;
        int octDelta = 0;
        while (targetDeg < 0)  { targetDeg += 7; --octDelta; }
        while (targetDeg >= 7) { targetDeg -= 7; ++octDelta; }
        const int semiDelta = (sc[static_cast<size_t>(targetDeg)] - sc[static_cast<size_t>(bestDeg)]) + octDelta * 12;
        return juce::jlimit(12, 115, theory::snapToScale(midiNote + semiDelta, rootPc, scaleIdx));
    };

    const double fillStart = std::max(0.0, safeLen - static_cast<double>(safeBpb));
    for (int iter = 0; iter < 4; ++iter)
    {
        auto& out = outIters[static_cast<size_t>(iter)];
        out.clear();
        out.reserve(mainNotes.size() * 2);

        for (size_t i = 0; i < mainNotes.size(); ++i)
        {
            const auto& src = mainNotes[i];
            MidiNote n = src;
            n.id = ioNextNoteId++;

            const double inBar = std::fmod(src.startBeat, static_cast<double>(safeBpb));
            const bool isStrong = (std::fmod(inBar, 1.0) < 0.05);
            const bool inFill = (src.startBeat >= fillStart);

            if (iter == 0)
            {
                // Iteration 1: Groove dynamics + subtle scale-locked passing / ghost echoes.
                n.velocity = juce::jlimit(1, 127, src.velocity + (isStrong ? 8 : -10));
                out.push_back(n);

                if (src.lengthBeats >= 0.5 && (i % 3 == 0))
                {
                    MidiNote ghost = src;
                    ghost.id = ioNextNoteId++;
                    ghost.startBeat = src.startBeat + 0.5;
                    ghost.lengthBeats = std::min(0.42, src.lengthBeats * 0.5);
                    if (ghost.startBeat + ghost.lengthBeats <= safeLen + 0.01)
                    {
                        ghost.note = isDrumCell ? src.note : shiftDiatonic(src.note, 1);
                        ghost.velocity = juce::jlimit(24, 98, static_cast<int>(src.velocity * 0.65));
                        out.push_back(ghost);
                    }
                }
            }
            else if (iter == 1)
            {
                // Iteration 2: Rhythmic time-division subdivision (split long notes into 8th/16th motion).
                if (src.lengthBeats >= 0.9 && !isDrumCell && (i % 2 == 0))
                {
                    const double divLen = (src.lengthBeats >= 2.0) ? 0.5 : (src.lengthBeats * 0.5);
                    const int parts = juce::jlimit(2, 4, static_cast<int>(std::round(src.lengthBeats / divLen)));
                    for (int k = 0; k < parts; ++k)
                    {
                        MidiNote sub = src;
                        sub.id = ioNextNoteId++;
                        sub.startBeat = src.startBeat + static_cast<double>(k) * divLen;
                        sub.lengthBeats = divLen * 0.9;
                        sub.note = (k % 2 == 1 && src.note >= 48) ? shiftDiatonic(src.note, (k == 1 ? 2 : 4)) : src.note;
                        sub.velocity = juce::jlimit(28, 120, src.velocity + (k == 0 ? 8 : -12));
                        if (sub.startBeat < safeLen)
                            out.push_back(sub);
                    }
                }
                else
                {
                    n.velocity = juce::jlimit(1, 127, src.velocity + (isStrong ? 6 : -6));
                    out.push_back(n);
                    if (isDrumCell && (i % 2 == 1) && src.startBeat + 0.25 < safeLen)
                    {
                        MidiNote sub = src;
                        sub.id = ioNextNoteId++;
                        sub.startBeat = src.startBeat + 0.25;
                        sub.lengthBeats = 0.20;
                        sub.velocity = juce::jlimit(30, 96, static_cast<int>(src.velocity * 0.66));
                        out.push_back(sub);
                    }
                }
            }
            else if (iter == 2)
            {
                // Iteration 3: Harmonic / octave lift strictly snapped to detected scale.
                if (!isDrumCell)
                {
                    if (!isStrong && src.note >= 48)
                        n.note = shiftDiatonic(src.note, ((i % 2 == 0) ? 2 : 4));
                    else if (isStrong && src.note >= 50 && src.note <= 82 && (i % 3 == 1))
                        n.note = juce::jlimit(12, 115, src.note + 12);
                }
                else if (src.note == 42 && (i % 2 == 1))
                {
                    n.note = 46; // Closed hat -> open hat accent
                }
                n.velocity = juce::jlimit(1, 127, src.velocity + (isStrong ? 10 : -4));
                out.push_back(n);
            }
            else
            {
                // Iteration 4: Phrase turnaround & cadence resolving toward root/tonic (or drum fill).
                if (inFill)
                {
                    if (isDrumCell)
                    {
                        const double step = (safeLen - src.startBeat <= 1.0) ? 0.25 : 0.5;
                        n.velocity = juce::jlimit(48, 127, src.velocity + 10);
                        out.push_back(n);
                        if (src.startBeat + step < safeLen)
                        {
                            MidiNote hit = src;
                            hit.id = ioNextNoteId++;
                            hit.startBeat = src.startBeat + step;
                            hit.lengthBeats = 0.20;
                            hit.note = (src.note == 36) ? 38 : src.note; // End-of-bar snare pickup
                            hit.velocity = juce::jlimit(44, 122, static_cast<int>(src.velocity * 0.88));
                            out.push_back(hit);
                        }
                    }
                    else
                    {
                        const int targetOct = juce::jlimit(2, 6, src.note / 12);
                        const int tonic = targetOct * 12 + rootPc;
                        n.note = (src.startBeat >= safeLen - 1.0) ? juce::jlimit(12, 115, tonic)
                                                                  : shiftDiatonic(src.note, (i % 2 == 0) ? 1 : -1);
                        n.velocity = juce::jlimit(40, 127, src.velocity + 10);
                        out.push_back(n);
                    }
                }
                else
                {
                    if (!isDrumCell && !isStrong && (i % 2 == 1) && src.note >= 48)
                        n.note = shiftDiatonic(src.note, 2);
                    out.push_back(n);
                }
            }
        }
    }
    return true;
}

bool PlasticGenEngine::infuseMidiClip(Clip& clip, const juce::String& laneName, int laneIndex, int bpb) const
{
    const TrackRole role = (laneIndex >= 0 && laneIndex < kMaxLanes)
        ? inferRole(laneSlots[static_cast<size_t>(laneIndex)], laneName)
        : TrackRole::Auto;
    const bool ok = generateInfusedIterations(clip.midiNotes, static_cast<double>(clip.lengthBeats),
                                              bpb, role, getTheoryKey(), getTheoryScale(),
                                              clip.iterationNotes, clip.nextNoteId);
    if (ok)
    {
        for (int i = 0; i < Clip::iterationCount; ++i)
            clip.iterationCustom[static_cast<size_t>(i)] = true;
    }
    return ok;
}

bool PlasticGenEngine::infuseSequenceSlot(SequenceSlot& slot, const juce::String& laneName, int laneIndex, int bpb) const
{
    const TrackRole role = (laneIndex >= 0 && laneIndex < kMaxLanes)
        ? inferRole(laneSlots[static_cast<size_t>(laneIndex)], laneName)
        : TrackRole::Auto;
    const bool ok = generateInfusedIterations(slot.midiNotes, slot.lengthBeats,
                                              bpb, role, getTheoryKey(), getTheoryScale(),
                                              slot.iterationNotes, slot.nextNoteId);
    if (ok)
    {
        for (int i = 0; i < Clip::iterationCount; ++i)
            slot.iterationCustom[static_cast<size_t>(i)] = true;
    }
    return ok;
}

bool PlasticGenEngine::infuseTrackerCell(FrankensteinAudioProcessor& tracker, int patternIndex) const
{
    return tracker.applyPgInfusionToPattern(patternIndex, getTheoryKey(), getTheoryScale());
}

} // namespace plasticgen
} // namespace studio
