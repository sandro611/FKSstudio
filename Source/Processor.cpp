
#include "Processor.h"
#include "Editor.h"

static_assert(FrankensteinAudioProcessor::maxSlices + 1 == ft::kMaxSlicePoints && FrankensteinAudioProcessor::ticksPerLine == ft::kTicksPerLine,
              "Slice and tick constants must match TrackerEngine.h");
#define FT_SAME(a, b) (static_cast<int>(FrankensteinAudioProcessor::a) == static_cast<int>(ft::b))
static_assert(FT_SAME(CmdExtend, kExtend) && FT_SAME(CmdVibrato, kVibrato) && FT_SAME(CmdArpeggio, kArpeggio)
              && FT_SAME(CmdRoll, kRoll) && FT_SAME(CmdDelay, kDelay) && FT_SAME(CmdCut, kCut)
              && FT_SAME(CmdSlideUp, kSlideUp) && FT_SAME(CmdSlideDown, kSlideDown) && FT_SAME(CmdTremolo, kTremolo)
              && FT_SAME(CmdVolumeSlide, kVolumeSlide) && FT_SAME(CmdPan, kPan) && FT_SAME(CmdSampleOffset, kSampleOffset)
              && FT_SAME(CmdRetrigger, kRetrigger) && FT_SAME(CmdReverse, kReverse) && FT_SAME(CmdStretch, kStretch)
              && FT_SAME(CmdStretchWindow, kStretchWindow) && FT_SAME(CmdLevel, kLevel) && FT_SAME(numCommands, kNumCommands),
              "Command numbers in Processor.h and TrackerEngine.h must agree");
#undef FT_SAME

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

struct FrankensteinAudioProcessor::Sample
{
    juce::AudioBuffer<float> audio;
    juce::String name;
    double sampleRate = 44100.0;
};

namespace
{
constexpr double linesPerQuarter = 4.0;
constexpr int kSliceChoices[6] { 1, 2, 4, 8, 16, 32 };

thread_local bool gPushingParameters = false;

juce::StringArray makePatternNames()
{
    juce::StringArray names;
    for (int pattern = 0; pattern < FrankensteinAudioProcessor::patternCount; ++pattern)
        names.add(juce::String(pattern + 1).paddedLeft('0', 2));
    return names;
}

juce::StringArray makeLengthNames()
{
    return { "16 lines", "32 lines", "64 lines", "128 lines" };
}

juce::StringArray makeTimeModeNames()
{
    return { "Original speed", "Keep tempo", "Fit to lines" };
}

juce::StringArray makeStretchAlgorithmNames()
{
    return { "Paulstretch", "WSOLA", "Signalsmith",
             "Paulstretch+", "Granular", "ESOLA", "Warper" };
}

juce::StringArray makeSliceChoiceNames()
{
    return { "1", "2", "4", "8", "16", "32" };
}

juce::String parameterId(const juce::String& prefix, int index)
{
    return prefix + juce::String(index + 1);
}

juce::String trkParamId(int channel, const juce::String& suffix)
{
    return "trk" + juce::String(channel + 1) + "_" + suffix;
}

int sliceCountToChoiceIndex(int sliceCount)
{
    int bestIndex = 0;
    int bestDiff = std::abs(kSliceChoices[0] - sliceCount);
    for (int i = 1; i < 6; ++i)
    {
        const int diff = std::abs(kSliceChoices[i] - sliceCount);
        if (diff < bestDiff)
        {
            bestDiff = diff;
            bestIndex = i;
        }
    }
    return bestIndex;
}

void setParamPlain(juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId, float plainValue)
{
    if (auto* p = apvts.getParameter(paramId))
    {
        const float norm = p->convertTo0to1(plainValue);
        if (std::fabs(p->getValue() - norm) > 1.0e-5f)
            p->setValueNotifyingHost(norm);
    }
}

juce::NormalisableRange<float> skewedRange(float minV, float maxV, float interval, float midPoint)
{
    juce::NormalisableRange<float> range(minV, maxV, interval);
    range.setSkewForCentre(midPoint);
    return range;
}
}

juce::AudioProcessor::BusesProperties FrankensteinAudioProcessor::makeBusesProperties()
{
    auto buses = BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true);
    for (int channel = 0; channel < channelCount; ++channel)
        buses = buses.withOutput("Track " + juce::String(channel + 1), juce::AudioChannelSet::stereo(), false);
    return buses;
}

FrankensteinAudioProcessor::FrankensteinAudioProcessor()
    : AudioProcessor(makeBusesProperties()),
      parameters(*this, nullptr, "FRANKENSTEIN", createParameterLayout())
{
    cacheParameterPointers();
    registerParameterListeners();
    activeMidiNotes.fill(-1);
    for (int channel = 0; channel < channelCount; ++channel)
    {
        currentSamples[static_cast<size_t>(channel)].store(nullptr, std::memory_order_relaxed);
        sliceCounts[static_cast<size_t>(channel)].store(16, std::memory_order_relaxed);
        sampleMissing[static_cast<size_t>(channel)].store(false, std::memory_order_relaxed);
        expectedSampleNames[static_cast<size_t>(channel)].clear();
        fxParamDirty[static_cast<size_t>(channel)].store(true, std::memory_order_relaxed);
    }
    for (auto& settings : sampleSettings)
        buildEqualSlicePoints(settings, 16);
    initialiseEmptyPatterns();

    restoreLibraryFolder();
    restorePatternFolder();
}

FrankensteinAudioProcessor::~FrankensteinAudioProcessor()
{
    for (const auto& id : registeredTrackParamIds)
        parameters.removeParameterListener(id, this);
}

void FrankensteinAudioProcessor::ensureFormatsRegistered()
{
    std::call_once(formatsOnce, [this] { formatManager.registerBasicFormats(); });
}

juce::AudioProcessorEditor* FrankensteinAudioProcessor::createEditor()
{
    return new FrankensteinAudioProcessorEditor(*this);
}

juce::AudioProcessorValueTreeState::ParameterLayout FrankensteinAudioProcessor::createParameterLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> layout;

    layout.push_back(std::make_unique<AudioParameterChoice>(ParameterID { "pattern", 1 }, "Pattern", makePatternNames(), 0));
    layout.push_back(std::make_unique<AudioParameterInt>(ParameterID { "length", 1 }, "Pattern length", 1, lineCount, 64));
    layout.push_back(std::make_unique<AudioParameterChoice>(ParameterID { "clipMode", 1 }, "Cell change",
                                                            StringArray { "Free: any time", "Quantized: at cell end" }, 0));
    layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "tempo", 1 }, "Tempo", NormalisableRange<float>(40.0f, 240.0f, 0.1f), 120.0f));
    layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { "master", 1 }, "Master", NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.8f));
    layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { "run", 1 }, "Run", false));
    layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { "hostSync", 1 }, "Host sync", true));
    layout.push_back(std::make_unique<AudioParameterChoice>(
        ParameterID { "stretchAlgo", 1 }, "Stretch algorithm", makeStretchAlgorithmNames(), ft::kAlgoWarper));

    const std::array<float, fx::kEqBands> eqDefaults { 60.0f, 150.0f, 350.0f, 800.0f, 1800.0f, 4000.0f, 8000.0f, 12000.0f };
    const std::array<float, fx::kCrossovers> xoverDefaults { 120.0f, 1000.0f, 6000.0f };

    for (int channel = 0; channel < channelCount; ++channel)
    {
        const String tName = "Track " + String(channel + 1);

        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { parameterId("volume", channel), 1 },
                                                               tName + " level",
                                                               NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.85f));
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { parameterId("mute", channel), 1 },
                                                              tName + " mute", false));
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { parameterId("direct", channel), 1 },
                                                              tName + " own output only", false));
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { parameterId("solo", channel), 1 },
                                                              tName + " solo", false));

        // Sample parameters
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "trimStart"), 1 },
                                                               tName + " Trim Start", NormalisableRange<float>(0.0f, 1.0f, 0.0001f), 0.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "trimEnd"), 1 },
                                                               tName + " Trim End", NormalisableRange<float>(0.0f, 1.0f, 0.0001f), 1.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "fadeIn"), 1 },
                                                               tName + " Fade In", NormalisableRange<float>(0.0f, 1.0f, 0.0001f), 0.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "fadeOut"), 1 },
                                                               tName + " Fade Out", NormalisableRange<float>(0.0f, 1.0f, 0.0001f), 0.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "gain"), 1 },
                                                               tName + " Sample Gain", NormalisableRange<float>(0.0f, 4.0f, 0.01f), 1.0f));
        layout.push_back(std::make_unique<AudioParameterInt>(ParameterID { trkParamId(channel, "tuneSemi"), 1 },
                                                             tName + " Tune Semitones", -24, 24, 0));
        layout.push_back(std::make_unique<AudioParameterInt>(ParameterID { trkParamId(channel, "tuneCents"), 1 },
                                                             tName + " Tune Cents", -100, 100, 0));
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "loop"), 1 },
                                                              tName + " Loop Slice", true));
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "reverse"), 1 },
                                                              tName + " Reverse Sample", false));
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "normalize"), 1 },
                                                              tName + " Normalize Sample", false));
        layout.push_back(std::make_unique<AudioParameterChoice>(ParameterID { trkParamId(channel, "timeMode"), 1 },
                                                                tName + " Time Mode", makeTimeModeNames(), 0));
        layout.push_back(std::make_unique<AudioParameterChoice>(ParameterID { trkParamId(channel, "stretchAlgo"), 1 },
                                                                tName + " Stretch Algorithm", makeStretchAlgorithmNames(), ft::kAlgoWarper));
        layout.push_back(std::make_unique<AudioParameterInt>(ParameterID { trkParamId(channel, "fitLines"), 1 },
                                                             tName + " Fit Lines", 0, 256, 0));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "sampleBpm"), 1 },
                                                               tName + " Sample BPM", NormalisableRange<float>(0.0f, 300.0f, 0.1f), 0.0f));
        layout.push_back(std::make_unique<AudioParameterChoice>(ParameterID { trkParamId(channel, "slices"), 1 },
                                                                tName + " Slice Count", makeSliceChoiceNames(), 4));

        // Mono / stereo output of the track
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "mono"), 1 },
                                                              tName + " Mono", false));

        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "pan"), 1 },
                                                               tName + " Pan", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f));

        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "width"), 1 },
                                                               tName + " Width", juce::NormalisableRange<float>(0.0f, 2.0f, 0.01f), 1.0f));

        // HPF / LPF filters
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "hpfOn"), 1 },
                                                              tName + " HPF On", false));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "hpfFreq"), 1 },
                                                               tName + " HPF Freq", skewedRange(fx::kMinFreq, fx::kMaxFreq, 1.0f, 1000.0f), 80.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "hpfQ"), 1 },
                                                               tName + " HPF Q", skewedRange(0.3f, 10.0f, 0.01f, 1.0f), 0.707f));
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "lpfOn"), 1 },
                                                              tName + " LPF On", false));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "lpfFreq"), 1 },
                                                               tName + " LPF Freq", skewedRange(fx::kMinFreq, fx::kMaxFreq, 1.0f, 1000.0f), 12000.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "lpfQ"), 1 },
                                                               tName + " LPF Q", skewedRange(0.3f, 10.0f, 0.01f, 1.0f), 0.707f));

        // 8-band EQ
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "eqOn"), 1 },
                                                              tName + " EQ On", true));
        for (int b = 0; b < fx::kEqBands; ++b)
        {
            const String bPrefix = "eq" + String(b + 1);
            const String bName = tName + " EQ" + String(b + 1);
            const float defaultQ = (b == 0 || b == fx::kEqBands - 1) ? 0.707f : 1.0f;
            layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, bPrefix + "_freq"), 1 },
                                                                   bName + " Freq", skewedRange(fx::kMinFreq, fx::kMaxFreq, 1.0f, 1000.0f), eqDefaults[static_cast<size_t>(b)]));
            layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, bPrefix + "_gain"), 1 },
                                                                   bName + " Gain", NormalisableRange<float>(-fx::kMaxEqGain, fx::kMaxEqGain, 0.1f), 0.0f));
            layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, bPrefix + "_q"), 1 },
                                                                   bName + " Q", skewedRange(0.2f, 10.0f, 0.01f, 1.0f), defaultQ));
        }

        // Multiband Compressor
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "compOn"), 1 },
                                                              tName + " Comp On", false));
        for (int c = 0; c < fx::kCrossovers; ++c)
        {
            layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "xover" + String(c + 1)), 1 },
                                                                   tName + " Crossover " + String(c + 1),
                                                                   skewedRange(40.0f, 18000.0f, 1.0f, 1000.0f),
                                                                   xoverDefaults[static_cast<size_t>(c)]));
        }
        for (int b = 0; b < fx::kCompBands; ++b)
        {
            const String bPrefix = "comp" + String(b + 1);
            const String bName = tName + " Comp B" + String(b + 1);
            layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, bPrefix + "_thresh"), 1 },
                                                                   bName + " Thresh", NormalisableRange<float>(-60.0f, 0.0f, 0.1f), -20.0f));
            layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, bPrefix + "_ratio"), 1 },
                                                                   bName + " Ratio", skewedRange(1.0f, 20.0f, 0.1f, 4.0f), 2.0f));
            layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, bPrefix + "_attack"), 1 },
                                                                   bName + " Attack", skewedRange(0.5f, 300.0f, 0.1f, 20.0f), 10.0f));
            layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, bPrefix + "_release"), 1 },
                                                                   bName + " Release", skewedRange(5.0f, 2000.0f, 1.0f, 200.0f), 120.0f));
            layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, bPrefix + "_makeup"), 1 },
                                                                   bName + " Makeup", NormalisableRange<float>(-12.0f, 24.0f, 0.1f), 0.0f));
            layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, bPrefix + "_bypass"), 1 },
                                                                  bName + " Bypass", false));
        }

        // Saturation
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "satOn"), 1 }, tName + " Sat On", false));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "satDrive"), 1 }, tName + " Sat Drive", NormalisableRange<float>(0.0f, 36.0f, 0.1f), 6.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "satWarmth"), 1 }, tName + " Sat Warmth", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 0.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "satTone"), 1 }, tName + " Sat Tone", skewedRange(500.0f, 20000.0f, 1.0f, 4000.0f), 12000.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "satMix"), 1 }, tName + " Sat Mix", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 100.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "satOutput"), 1 }, tName + " Sat Output", NormalisableRange<float>(-24.0f, 12.0f, 0.1f), 0.0f));

        // Echo
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "echoOn"), 1 }, tName + " Echo On", false));
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "echoSync"), 1 }, tName + " Echo Sync", true));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "echoTime"), 1 }, tName + " Echo Time", skewedRange(5.0f, 2000.0f, 1.0f, 300.0f), 350.0f));
        layout.push_back(std::make_unique<AudioParameterInt>(ParameterID { trkParamId(channel, "echoLines"), 1 }, tName + " Echo Lines", 1, 16, 3));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "echoFeedback"), 1 }, tName + " Echo Feedback", NormalisableRange<float>(0.0f, 95.0f, 1.0f), 40.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "echoTone"), 1 }, tName + " Echo Tone", skewedRange(500.0f, 20000.0f, 1.0f, 4000.0f), 6000.0f));
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "echoPingPong"), 1 }, tName + " Echo Ping-Pong", true));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "echoMix"), 1 }, tName + " Echo Mix", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 30.0f));

        // Reverb
        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "reverbOn"), 1 }, tName + " Reverb On", false));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "reverbSize"), 1 }, tName + " Reverb Size", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 50.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "reverbDamping"), 1 }, tName + " Reverb Damping", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 50.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "reverbPreDelay"), 1 }, tName + " Reverb Pre-Delay", NormalisableRange<float>(0.0f, 150.0f, 1.0f), 10.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "reverbWidth"), 1 }, tName + " Reverb Width", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 100.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "reverbMix"), 1 }, tName + " Reverb Mix", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 25.0f));

        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "delayOn"), 1 }, tName + " Delay On", false));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "delayTime"), 1 }, tName + " Delay Time", NormalisableRange<float>(10.0f, 2000.0f, 1.0f), 250.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "delayFeedback"), 1 }, tName + " Delay Feedback", NormalisableRange<float>(0.0f, 92.0f, 1.0f), 35.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "delaySpread"), 1 }, tName + " Delay Spread", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 20.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "delayMix"), 1 }, tName + " Delay Mix", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 30.0f));

        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "chorusOn"), 1 }, tName + " Chorus On", false));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "chorusRate"), 1 }, tName + " Chorus Rate", NormalisableRange<float>(0.05f, 5.0f, 0.01f), 0.6f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "chorusDepth"), 1 }, tName + " Chorus Depth", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 50.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "chorusDelay"), 1 }, tName + " Chorus Delay", NormalisableRange<float>(2.0f, 30.0f, 0.1f), 12.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "chorusMix"), 1 }, tName + " Chorus Mix", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 35.0f));

        layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { trkParamId(channel, "phaserOn"), 1 }, tName + " Phaser On", false));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "phaserRate"), 1 }, tName + " Phaser Rate", NormalisableRange<float>(0.05f, 5.0f, 0.01f), 0.5f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "phaserDepth"), 1 }, tName + " Phaser Depth", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 70.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "phaserFeedback"), 1 }, tName + " Phaser Feedback", NormalisableRange<float>(-90.0f, 90.0f, 1.0f), 40.0f));
        layout.push_back(std::make_unique<AudioParameterFloat>(ParameterID { trkParamId(channel, "phaserMix"), 1 }, tName + " Phaser Mix", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 40.0f));
    }

    return { layout.begin(), layout.end() };
}

void FrankensteinAudioProcessor::cacheParameterPointers()
{
    auto& cache = parameterPointers;
    cache.run = parameters.getRawParameterValue("run");
    cache.hostSync = parameters.getRawParameterValue("hostSync");
    cache.master = parameters.getRawParameterValue("master");
    cache.tempo = parameters.getRawParameterValue("tempo");
    cache.pattern = parameters.getRawParameterValue("pattern");
    cache.clipMode = parameters.getRawParameterValue("clipMode");
    cache.length = parameters.getRawParameterValue("length");
    cache.stretchAlgo = parameters.getRawParameterValue("stretchAlgo");

    for (int channel = 0; channel < channelCount; ++channel)
    {
        const auto index = static_cast<size_t>(channel);
        cache.volume[index] = parameters.getRawParameterValue(parameterId("volume", channel));
        cache.mute[index] = parameters.getRawParameterValue(parameterId("mute", channel));
        cache.solo[index] = parameters.getRawParameterValue(parameterId("solo", channel));
        cache.direct[index] = parameters.getRawParameterValue(parameterId("direct", channel));

        auto& sp = cache.sample[index];
        sp.trimStart = parameters.getRawParameterValue(trkParamId(channel, "trimStart"));
        sp.trimEnd = parameters.getRawParameterValue(trkParamId(channel, "trimEnd"));
        sp.fadeIn = parameters.getRawParameterValue(trkParamId(channel, "fadeIn"));
        sp.fadeOut = parameters.getRawParameterValue(trkParamId(channel, "fadeOut"));
        sp.gain = parameters.getRawParameterValue(trkParamId(channel, "gain"));
        sp.tuneSemi = parameters.getRawParameterValue(trkParamId(channel, "tuneSemi"));
        sp.tuneCents = parameters.getRawParameterValue(trkParamId(channel, "tuneCents"));
        sp.loop = parameters.getRawParameterValue(trkParamId(channel, "loop"));
        sp.reverse = parameters.getRawParameterValue(trkParamId(channel, "reverse"));
        sp.normalize = parameters.getRawParameterValue(trkParamId(channel, "normalize"));
        sp.timeMode = parameters.getRawParameterValue(trkParamId(channel, "timeMode"));
        sp.stretchAlgo = parameters.getRawParameterValue(trkParamId(channel, "stretchAlgo"));
        sp.fitLines = parameters.getRawParameterValue(trkParamId(channel, "fitLines"));
        sp.sampleBpm = parameters.getRawParameterValue(trkParamId(channel, "sampleBpm"));
        sp.slices = parameters.getRawParameterValue(trkParamId(channel, "slices"));

        auto& fp = cache.fx[index];
        fp.mono = parameters.getRawParameterValue(trkParamId(channel, "mono"));
        fp.pan = parameters.getRawParameterValue(trkParamId(channel, "pan"));
        fp.width = parameters.getRawParameterValue(trkParamId(channel, "width"));
        fp.hpfOn = parameters.getRawParameterValue(trkParamId(channel, "hpfOn"));
        fp.hpfFreq = parameters.getRawParameterValue(trkParamId(channel, "hpfFreq"));
        fp.hpfQ = parameters.getRawParameterValue(trkParamId(channel, "hpfQ"));
        fp.lpfOn = parameters.getRawParameterValue(trkParamId(channel, "lpfOn"));
        fp.lpfFreq = parameters.getRawParameterValue(trkParamId(channel, "lpfFreq"));
        fp.lpfQ = parameters.getRawParameterValue(trkParamId(channel, "lpfQ"));

        fp.eqOn = parameters.getRawParameterValue(trkParamId(channel, "eqOn"));
        for (int b = 0; b < fx::kEqBands; ++b)
        {
            const auto bi = static_cast<size_t>(b);
            const juce::String p = "eq" + juce::String(b + 1);
            fp.eqFreq[bi] = parameters.getRawParameterValue(trkParamId(channel, p + "_freq"));
            fp.eqGain[bi] = parameters.getRawParameterValue(trkParamId(channel, p + "_gain"));
            fp.eqQ[bi] = parameters.getRawParameterValue(trkParamId(channel, p + "_q"));
        }

        fp.compOn = parameters.getRawParameterValue(trkParamId(channel, "compOn"));
        for (int c = 0; c < fx::kCrossovers; ++c)
            fp.xover[static_cast<size_t>(c)] = parameters.getRawParameterValue(trkParamId(channel, "xover" + juce::String(c + 1)));

        for (int b = 0; b < fx::kCompBands; ++b)
        {
            const auto bi = static_cast<size_t>(b);
            const juce::String p = "comp" + juce::String(b + 1);
            fp.compThresh[bi] = parameters.getRawParameterValue(trkParamId(channel, p + "_thresh"));
            fp.compRatio[bi] = parameters.getRawParameterValue(trkParamId(channel, p + "_ratio"));
            fp.compAttack[bi] = parameters.getRawParameterValue(trkParamId(channel, p + "_attack"));
            fp.compRelease[bi] = parameters.getRawParameterValue(trkParamId(channel, p + "_release"));
            fp.compMakeup[bi] = parameters.getRawParameterValue(trkParamId(channel, p + "_makeup"));
            fp.compBypass[bi] = parameters.getRawParameterValue(trkParamId(channel, p + "_bypass"));
        }

        fp.satOn = parameters.getRawParameterValue(trkParamId(channel, "satOn"));
        fp.satDrive = parameters.getRawParameterValue(trkParamId(channel, "satDrive"));
        fp.satWarmth = parameters.getRawParameterValue(trkParamId(channel, "satWarmth"));
        fp.satTone = parameters.getRawParameterValue(trkParamId(channel, "satTone"));
        fp.satMix = parameters.getRawParameterValue(trkParamId(channel, "satMix"));
        fp.satOutput = parameters.getRawParameterValue(trkParamId(channel, "satOutput"));

        fp.echoOn = parameters.getRawParameterValue(trkParamId(channel, "echoOn"));
        fp.echoSync = parameters.getRawParameterValue(trkParamId(channel, "echoSync"));
        fp.echoTime = parameters.getRawParameterValue(trkParamId(channel, "echoTime"));
        fp.echoLines = parameters.getRawParameterValue(trkParamId(channel, "echoLines"));
        fp.echoFeedback = parameters.getRawParameterValue(trkParamId(channel, "echoFeedback"));
        fp.echoTone = parameters.getRawParameterValue(trkParamId(channel, "echoTone"));
        fp.echoPingPong = parameters.getRawParameterValue(trkParamId(channel, "echoPingPong"));
        fp.echoMix = parameters.getRawParameterValue(trkParamId(channel, "echoMix"));

        fp.reverbOn = parameters.getRawParameterValue(trkParamId(channel, "reverbOn"));
        fp.reverbSize = parameters.getRawParameterValue(trkParamId(channel, "reverbSize"));
        fp.reverbDamping = parameters.getRawParameterValue(trkParamId(channel, "reverbDamping"));
        fp.reverbPreDelay = parameters.getRawParameterValue(trkParamId(channel, "reverbPreDelay"));
        fp.reverbWidth = parameters.getRawParameterValue(trkParamId(channel, "reverbWidth"));
        fp.reverbMix = parameters.getRawParameterValue(trkParamId(channel, "reverbMix"));

        fp.delayOn = parameters.getRawParameterValue(trkParamId(channel, "delayOn"));
        fp.delayTime = parameters.getRawParameterValue(trkParamId(channel, "delayTime"));
        fp.delayFeedback = parameters.getRawParameterValue(trkParamId(channel, "delayFeedback"));
        fp.delaySpread = parameters.getRawParameterValue(trkParamId(channel, "delaySpread"));
        fp.delayMix = parameters.getRawParameterValue(trkParamId(channel, "delayMix"));

        fp.chorusOn = parameters.getRawParameterValue(trkParamId(channel, "chorusOn"));
        fp.chorusRate = parameters.getRawParameterValue(trkParamId(channel, "chorusRate"));
        fp.chorusDepth = parameters.getRawParameterValue(trkParamId(channel, "chorusDepth"));
        fp.chorusDelay = parameters.getRawParameterValue(trkParamId(channel, "chorusDelay"));
        fp.chorusMix = parameters.getRawParameterValue(trkParamId(channel, "chorusMix"));

        fp.phaserOn = parameters.getRawParameterValue(trkParamId(channel, "phaserOn"));
        fp.phaserRate = parameters.getRawParameterValue(trkParamId(channel, "phaserRate"));
        fp.phaserDepth = parameters.getRawParameterValue(trkParamId(channel, "phaserDepth"));
        fp.phaserFeedback = parameters.getRawParameterValue(trkParamId(channel, "phaserFeedback"));
        fp.phaserMix = parameters.getRawParameterValue(trkParamId(channel, "phaserMix"));
    }
}

void FrankensteinAudioProcessor::registerParameterListeners()
{
    const auto add = [this](const juce::String& id)
    {
        registeredTrackParamIds.add(id);
        parameters.addParameterListener(id, this);
    };

    for (int channel = 0; channel < channelCount; ++channel)
    {
        for (const auto* s : { "trimStart", "trimEnd", "fadeIn", "fadeOut", "gain", "tuneSemi", "tuneCents",
                               "loop", "reverse", "normalize", "timeMode", "stretchAlgo", "fitLines", "sampleBpm", "slices" })
            add(trkParamId(channel, s));

        for (const auto* s : { "mono", "pan", "hpfOn", "hpfFreq", "hpfQ", "lpfOn", "lpfFreq", "lpfQ", "eqOn", "compOn",
                               "xover1", "xover2", "xover3",
                               "satOn", "satDrive", "satWarmth", "satTone", "satMix", "satOutput",
                               "echoOn", "echoSync", "echoTime", "echoLines", "echoFeedback", "echoTone", "echoPingPong", "echoMix",
                               "reverbOn", "reverbSize", "reverbDamping", "reverbPreDelay", "reverbWidth", "reverbMix",
                               "delayOn", "delayTime", "delayFeedback", "delaySpread", "delayMix",
                               "chorusOn", "chorusRate", "chorusDepth", "chorusDelay", "chorusMix",
                               "phaserOn", "phaserRate", "phaserDepth", "phaserFeedback", "phaserMix" })
            add(trkParamId(channel, s));

        for (int b = 0; b < fx::kEqBands; ++b)
        {
            const juce::String p = "eq" + juce::String(b + 1);
            add(trkParamId(channel, p + "_freq"));
            add(trkParamId(channel, p + "_gain"));
            add(trkParamId(channel, p + "_q"));
        }

        for (int b = 0; b < fx::kCompBands; ++b)
        {
            const juce::String p = "comp" + juce::String(b + 1);
            add(trkParamId(channel, p + "_thresh"));
            add(trkParamId(channel, p + "_ratio"));
            add(trkParamId(channel, p + "_attack"));
            add(trkParamId(channel, p + "_release"));
            add(trkParamId(channel, p + "_makeup"));
            add(trkParamId(channel, p + "_bypass"));
        }
    }
}

void FrankensteinAudioProcessor::parameterChanged(const juce::String& parameterID, float)
{
    if (gPushingParameters || !parameterID.startsWith("trk"))
        return;

    const int underscore = parameterID.indexOfChar('_');
    if (underscore <= 3)
        return;

    const int channel = parameterID.substring(3, underscore).getIntValue() - 1;
    if (channel < 0 || channel >= channelCount)
        return;

    const auto index = static_cast<size_t>(channel);
    const auto suffix = parameterID.substring(underscore + 1);

    const bool isSampleParam = (suffix == "trimStart" || suffix == "trimEnd" || suffix == "fadeIn" || suffix == "fadeOut"
                             || suffix == "gain" || suffix == "tuneSemi" || suffix == "tuneCents" || suffix == "loop"
                             || suffix == "reverse" || suffix == "normalize" || suffix == "timeMode" || suffix == "stretchAlgo"
                             || suffix == "fitLines" || suffix == "sampleBpm" || suffix == "slices");

    if (isSampleParam)
    {
        if (suffix == "slices")
            sliceAutomationPending[index].store(true, std::memory_order_release);
        else if (suffix == "reverse")
            reverseAutomationPending[index].store(true, std::memory_order_release);
        else if (suffix == "normalize")
            normalizeAutomationPending[index].store(true, std::memory_order_release);
        sampleUiDirty[index].store(true, std::memory_order_release);
    }
    else
    {
        fxParamDirty[index].store(true, std::memory_order_release);
        fxUiDirty[index].store(true, std::memory_order_release);
    }
}

void FrankensteinAudioProcessor::applyPendingAutomationUpdates()
{
    for (int channel = 0; channel < channelCount; ++channel)
    {
        const auto index = static_cast<size_t>(channel);
        const auto& sp = parameterPointers.sample[index];

        if (sliceAutomationPending[index].exchange(false, std::memory_order_acquire))
        {
            const int choice = juce::jlimit(0, 5, juce::roundToInt(sp.slices->load()));
            const int wanted = kSliceChoices[choice];
            const juce::SpinLock::ScopedLockType lock(settingsLock);
            buildEqualSlicePoints(sampleSettings[index], wanted);
            sliceCounts[index].store(wanted, std::memory_order_relaxed);
        }

        if (reverseAutomationPending[index].exchange(false, std::memory_order_acquire))
        {
            const bool rev = sp.reverse->load() > 0.5f;
            const juce::SpinLock::ScopedLockType lock(settingsLock);
            if (sampleSettings[index].reverse != rev)
            {
                sampleSettings[index].reverse = rev;
                const auto first = sampleSettings[index].slicePoints[0];
                const auto last = sampleSettings[index].slicePoints[static_cast<size_t>(sampleSettings[index].slicePointCount - 1)];
                for (int i = 0; i < sampleSettings[index].slicePointCount; ++i)
                    sampleSettings[index].slicePoints[static_cast<size_t>(i)] = (first + last) - sampleSettings[index].slicePoints[static_cast<size_t>(i)];
                for (int i = 0; i < sampleSettings[index].slicePointCount / 2; ++i)
                    std::swap(sampleSettings[index].slicePoints[static_cast<size_t>(i)],
                              sampleSettings[index].slicePoints[static_cast<size_t>(sampleSettings[index].slicePointCount - 1 - i)]);
            }
        }

        if (normalizeAutomationPending[index].exchange(false, std::memory_order_acquire))
        {
            const bool norm = sp.normalize->load() > 0.5f;
            {
                const juce::SpinLock::ScopedLockType lock(settingsLock);
                sampleSettings[index].normalize = norm;
            }
            if (norm)
            {
                const juce::SpinLock::ScopedLockType lock(sampleLock);
                if (auto* sample = currentSamples[index].load(std::memory_order_acquire))
                {
                    const auto frames = sample->audio.getNumSamples();
                    const auto peak = frames > 0 ? sample->audio.getMagnitude(0, frames) : 0.0f;
                    if (peak > 0.0f)
                        sample->audio.applyGain(0, frames, 1.0f / peak);
                }
            }
        }
    }
}

void FrankensteinAudioProcessor::beginTrackGesture(int channel, const juce::String& suffix)
{
    if (channel < 0 || channel >= channelCount)
        return;
    if (auto* p = parameters.getParameter(trkParamId(channel, suffix)))
        p->beginChangeGesture();
}

void FrankensteinAudioProcessor::endTrackGesture(int channel, const juce::String& suffix)
{
    if (channel < 0 || channel >= channelCount)
        return;
    if (auto* p = parameters.getParameter(trkParamId(channel, suffix)))
        p->endChangeGesture();
}

bool FrankensteinAudioProcessor::consumeFxUiDirty(int channel)
{
    if (channel < 0 || channel >= channelCount)
        return false;
    return fxUiDirty[static_cast<size_t>(channel)].exchange(false, std::memory_order_acquire);
}

bool FrankensteinAudioProcessor::consumeSampleUiDirty(int channel)
{
    if (channel < 0 || channel >= channelCount)
        return false;
    applyPendingAutomationUpdates();
    return sampleUiDirty[static_cast<size_t>(channel)].exchange(false, std::memory_order_acquire);
}

fx::TrackFxSettings FrankensteinAudioProcessor::readTrackFxFromParameters(int channel) const
{
    const auto index = static_cast<size_t>(juce::jlimit(0, channelCount - 1, channel));
    const auto& fp = parameterPointers.fx[index];
    fx::TrackFxSettings s;

    s.mono = fp.mono->load() > 0.5f;
    s.pan = fp.pan->load();
    s.width = fp.width != nullptr ? fp.width->load() : 1.0f;
    s.hpf.on = fp.hpfOn->load() > 0.5f;
    s.hpf.freq = fp.hpfFreq->load();
    s.hpf.q = fp.hpfQ->load();
    s.lpf.on = fp.lpfOn->load() > 0.5f;
    s.lpf.freq = fp.lpfFreq->load();
    s.lpf.q = fp.lpfQ->load();

    s.eqOn = fp.eqOn->load() > 0.5f;
    for (int b = 0; b < fx::kEqBands; ++b)
    {
        const auto bi = static_cast<size_t>(b);
        s.eq[bi].freq = fp.eqFreq[bi]->load();
        s.eq[bi].gain = fp.eqGain[bi]->load();
        s.eq[bi].q = fp.eqQ[bi]->load();
    }

    s.compOn = fp.compOn->load() > 0.5f;
    for (int c = 0; c < fx::kCrossovers; ++c)
        s.crossover[static_cast<size_t>(c)] = fp.xover[static_cast<size_t>(c)]->load();

    for (int b = 0; b < fx::kCompBands; ++b)
    {
        const auto bi = static_cast<size_t>(b);
        s.comp[bi].threshold = fp.compThresh[bi]->load();
        s.comp[bi].ratio = fp.compRatio[bi]->load();
        s.comp[bi].attack = fp.compAttack[bi]->load();
        s.comp[bi].release = fp.compRelease[bi]->load();
        s.comp[bi].makeup = fp.compMakeup[bi]->load();
        s.comp[bi].bypass = fp.compBypass[bi]->load() > 0.5f;
    }

    s.sat.on = fp.satOn->load() > 0.5f;
    s.sat.drive = fp.satDrive->load();
    s.sat.warmth = fp.satWarmth->load();
    s.sat.tone = fp.satTone->load();
    s.sat.mix = fp.satMix->load();
    s.sat.output = fp.satOutput->load();

    s.echo.on = fp.echoOn->load() > 0.5f;
    s.echo.sync = fp.echoSync->load() > 0.5f;
    s.echo.timeMs = fp.echoTime->load();
    s.echo.lines = juce::roundToInt(fp.echoLines->load());
    s.echo.feedback = fp.echoFeedback->load();
    s.echo.tone = fp.echoTone->load();
    s.echo.pingPong = fp.echoPingPong->load() > 0.5f;
    s.echo.mix = fp.echoMix->load();

    s.reverb.on = fp.reverbOn->load() > 0.5f;
    s.reverb.size = fp.reverbSize->load();
    s.reverb.damping = fp.reverbDamping->load();
    s.reverb.preDelay = fp.reverbPreDelay->load();
    s.reverb.width = fp.reverbWidth->load();
    s.reverb.mix = fp.reverbMix->load();

    if (fp.delayOn != nullptr)
    {
        s.delay.on = fp.delayOn->load() > 0.5f;
        s.delay.timeMs = fp.delayTime->load();
        s.delay.feedback = fp.delayFeedback->load();
        s.delay.spread = fp.delaySpread->load();
        s.delay.mix = fp.delayMix->load();
    }
    if (fp.chorusOn != nullptr)
    {
        s.chorus.on = fp.chorusOn->load() > 0.5f;
        s.chorus.rate = fp.chorusRate->load();
        s.chorus.depth = fp.chorusDepth->load();
        s.chorus.delayMs = fp.chorusDelay->load();
        s.chorus.mix = fp.chorusMix->load();
    }
    if (fp.phaserOn != nullptr)
    {
        s.phaser.on = fp.phaserOn->load() > 0.5f;
        s.phaser.rate = fp.phaserRate->load();
        s.phaser.depth = fp.phaserDepth->load();
        s.phaser.feedback = fp.phaserFeedback->load();
        s.phaser.mix = fp.phaserMix->load();
    }

    s.sanitize();
    return s;
}

void FrankensteinAudioProcessor::pushTrackFxToParameters(int channel, const fx::TrackFxSettings& s)
{
    gPushingParameters = true;

    setParamPlain(parameters, trkParamId(channel, "mono"), s.mono ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "pan"), s.pan);
    setParamPlain(parameters, trkParamId(channel, "width"), s.width);
    setParamPlain(parameters, trkParamId(channel, "hpfOn"), s.hpf.on ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "hpfFreq"), s.hpf.freq);
    setParamPlain(parameters, trkParamId(channel, "hpfQ"), s.hpf.q);
    setParamPlain(parameters, trkParamId(channel, "lpfOn"), s.lpf.on ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "lpfFreq"), s.lpf.freq);
    setParamPlain(parameters, trkParamId(channel, "lpfQ"), s.lpf.q);

    setParamPlain(parameters, trkParamId(channel, "eqOn"), s.eqOn ? 1.0f : 0.0f);
    for (int b = 0; b < fx::kEqBands; ++b)
    {
        const auto bi = static_cast<size_t>(b);
        const juce::String p = "eq" + juce::String(b + 1);
        setParamPlain(parameters, trkParamId(channel, p + "_freq"), s.eq[bi].freq);
        setParamPlain(parameters, trkParamId(channel, p + "_gain"), s.eq[bi].gain);
        setParamPlain(parameters, trkParamId(channel, p + "_q"), s.eq[bi].q);
    }

    setParamPlain(parameters, trkParamId(channel, "compOn"), s.compOn ? 1.0f : 0.0f);
    for (int c = 0; c < fx::kCrossovers; ++c)
        setParamPlain(parameters, trkParamId(channel, "xover" + juce::String(c + 1)), s.crossover[static_cast<size_t>(c)]);

    for (int b = 0; b < fx::kCompBands; ++b)
    {
        const auto bi = static_cast<size_t>(b);
        const juce::String p = "comp" + juce::String(b + 1);
        setParamPlain(parameters, trkParamId(channel, p + "_thresh"), s.comp[bi].threshold);
        setParamPlain(parameters, trkParamId(channel, p + "_ratio"), s.comp[bi].ratio);
        setParamPlain(parameters, trkParamId(channel, p + "_attack"), s.comp[bi].attack);
        setParamPlain(parameters, trkParamId(channel, p + "_release"), s.comp[bi].release);
        setParamPlain(parameters, trkParamId(channel, p + "_makeup"), s.comp[bi].makeup);
        setParamPlain(parameters, trkParamId(channel, p + "_bypass"), s.comp[bi].bypass ? 1.0f : 0.0f);
    }

    setParamPlain(parameters, trkParamId(channel, "satOn"), s.sat.on ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "satDrive"), s.sat.drive);
    setParamPlain(parameters, trkParamId(channel, "satWarmth"), s.sat.warmth);
    setParamPlain(parameters, trkParamId(channel, "satTone"), s.sat.tone);
    setParamPlain(parameters, trkParamId(channel, "satMix"), s.sat.mix);
    setParamPlain(parameters, trkParamId(channel, "satOutput"), s.sat.output);

    setParamPlain(parameters, trkParamId(channel, "echoOn"), s.echo.on ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "echoSync"), s.echo.sync ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "echoTime"), s.echo.timeMs);
    setParamPlain(parameters, trkParamId(channel, "echoLines"), static_cast<float>(s.echo.lines));
    setParamPlain(parameters, trkParamId(channel, "echoFeedback"), s.echo.feedback);
    setParamPlain(parameters, trkParamId(channel, "echoTone"), s.echo.tone);
    setParamPlain(parameters, trkParamId(channel, "echoPingPong"), s.echo.pingPong ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "echoMix"), s.echo.mix);

    setParamPlain(parameters, trkParamId(channel, "reverbOn"), s.reverb.on ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "reverbSize"), s.reverb.size);
    setParamPlain(parameters, trkParamId(channel, "reverbDamping"), s.reverb.damping);
    setParamPlain(parameters, trkParamId(channel, "reverbPreDelay"), s.reverb.preDelay);
    setParamPlain(parameters, trkParamId(channel, "reverbWidth"), s.reverb.width);
    setParamPlain(parameters, trkParamId(channel, "reverbMix"), s.reverb.mix);

    setParamPlain(parameters, trkParamId(channel, "delayOn"), s.delay.on ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "delayTime"), s.delay.timeMs);
    setParamPlain(parameters, trkParamId(channel, "delayFeedback"), s.delay.feedback);
    setParamPlain(parameters, trkParamId(channel, "delaySpread"), s.delay.spread);
    setParamPlain(parameters, trkParamId(channel, "delayMix"), s.delay.mix);

    setParamPlain(parameters, trkParamId(channel, "chorusOn"), s.chorus.on ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "chorusRate"), s.chorus.rate);
    setParamPlain(parameters, trkParamId(channel, "chorusDepth"), s.chorus.depth);
    setParamPlain(parameters, trkParamId(channel, "chorusDelay"), s.chorus.delayMs);
    setParamPlain(parameters, trkParamId(channel, "chorusMix"), s.chorus.mix);

    setParamPlain(parameters, trkParamId(channel, "phaserOn"), s.phaser.on ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "phaserRate"), s.phaser.rate);
    setParamPlain(parameters, trkParamId(channel, "phaserDepth"), s.phaser.depth);
    setParamPlain(parameters, trkParamId(channel, "phaserFeedback"), s.phaser.feedback);
    setParamPlain(parameters, trkParamId(channel, "phaserMix"), s.phaser.mix);

    gPushingParameters = false;
}

void FrankensteinAudioProcessor::pushSampleSettingsToParameters(int channel, const SampleSettings& settings, int totalFrames)
{
    gPushingParameters = true;

    if (totalFrames > 0)
    {
        const int endFrame = settings.endFrame > 0 ? settings.endFrame : totalFrames;
        const float region = static_cast<float>(juce::jmax(1, endFrame - settings.startFrame));
        setParamPlain(parameters, trkParamId(channel, "trimStart"), static_cast<float>(settings.startFrame) / static_cast<float>(totalFrames));
        setParamPlain(parameters, trkParamId(channel, "trimEnd"), static_cast<float>(endFrame) / static_cast<float>(totalFrames));
        setParamPlain(parameters, trkParamId(channel, "fadeIn"), settings.fadeInFrames / region);
        setParamPlain(parameters, trkParamId(channel, "fadeOut"), settings.fadeOutFrames / region);
    }
    else
    {
        setParamPlain(parameters, trkParamId(channel, "trimStart"), 0.0f);
        setParamPlain(parameters, trkParamId(channel, "trimEnd"), 1.0f);
        setParamPlain(parameters, trkParamId(channel, "fadeIn"), 0.0f);
        setParamPlain(parameters, trkParamId(channel, "fadeOut"), 0.0f);
    }

    setParamPlain(parameters, trkParamId(channel, "gain"), settings.gain);
    setParamPlain(parameters, trkParamId(channel, "tuneSemi"), static_cast<float>(settings.tuneSemitones));
    setParamPlain(parameters, trkParamId(channel, "tuneCents"), static_cast<float>(settings.tuneCents));
    setParamPlain(parameters, trkParamId(channel, "loop"), settings.loopSlices ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "reverse"), settings.reverse ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "normalize"), settings.normalize ? 1.0f : 0.0f);
    setParamPlain(parameters, trkParamId(channel, "timeMode"), static_cast<float>(settings.timeMode));
    setParamPlain(parameters, trkParamId(channel, "stretchAlgo"), static_cast<float>(settings.stretchAlgo));
    setParamPlain(parameters, trkParamId(channel, "fitLines"), static_cast<float>(settings.fitLines));
    setParamPlain(parameters, trkParamId(channel, "sampleBpm"), settings.sampleBpm);
    setParamPlain(parameters, trkParamId(channel, "slices"), static_cast<float>(sliceCountToChoiceIndex(sliceCountFromPoints(settings))));

    gPushingParameters = false;
}

fx::TrackFxSettings FrankensteinAudioProcessor::getTrackFx(int channel) const
{
    return readTrackFxFromParameters(channel);
}

void FrankensteinAudioProcessor::setTrackFx(int channel, const fx::TrackFxSettings& settings)
{
    auto clean = settings;
    clean.sanitize();
    const int c = juce::jlimit(0, channelCount - 1, channel);
    pushTrackFxToParameters(c, clean);
    fxParamDirty[static_cast<size_t>(c)].store(true, std::memory_order_release);
}

bool FrankensteinAudioProcessor::isTrackOutputActive(int channel) const
{
    const auto* bus = getBus(false, 1 + juce::jlimit(0, channelCount - 1, channel));
    return bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0;
}

void FrankensteinAudioProcessor::syncTrackFx(int channel)
{
    const auto index = static_cast<size_t>(channel);
    if (fxParamDirty[index].exchange(false, std::memory_order_acquire))
        fxUnits[index].configure(readTrackFxFromParameters(channel));
}

int FrankensteinAudioProcessor::extendSliceCountFromValue(int v)
{
    if (v <= 0)
        return 0;

    int best = kSliceChoices[0];
    int bestDiff = std::abs(best - v);
    for (int choice : kSliceChoices)
    {
        const int diff = std::abs(choice - v);
        if (diff < bestDiff)
        {
            bestDiff = diff;
            best = choice;
        }
    }
    return best;
}

juce::String FrankensteinAudioProcessor::commandName(int command)
{
    switch (command)
    {
        case CmdExtend:        return "Extend (Slice Count)";
        case CmdVibrato:       return "Vibrato";
        case CmdArpeggio:      return "Arpeggio";
        case CmdRoll:          return "Note Roll";
        case CmdDelay:         return "Note Delay";
        case CmdCut:           return "Note Cut";
        case CmdSlideUp:       return "Slide Up";
        case CmdSlideDown:     return "Slide Down";
        case CmdTremolo:       return "Tremolo";
        case CmdVolumeSlide:   return "Volume Slide";
        case CmdPan:           return "Pan";
        case CmdSampleOffset:  return "Sample Offset";
        case CmdRetrigger:     return "Retrigger";
        case CmdReverse:       return "Reverse";
        case CmdStretch:       return "Time Stretch";
        case CmdStretchWindow: return "Stretch Window";
        case CmdLevel:         return "Note Level";
        default:               return "---";
    }
}

char FrankensteinAudioProcessor::commandLetter(int command)
{
    switch (command)
    {
        case CmdExtend:        return 'X';
        case CmdVibrato:       return '4';
        case CmdArpeggio:      return '0';
        case CmdRoll:          return 'E';
        case CmdDelay:         return 'D';
        case CmdCut:           return 'C';
        case CmdSlideUp:       return '1';
        case CmdSlideDown:     return '2';
        case CmdTremolo:       return '7';
        case CmdVolumeSlide:   return 'A';
        case CmdPan:           return '8';
        case CmdSampleOffset:  return '9';
        case CmdRetrigger:     return 'R';
        case CmdReverse:       return 'F';
        case CmdStretch:       return 'S';
        case CmdStretchWindow: return 'W';
        case CmdLevel:         return 'L';
        default:               return '-';
    }
}

void FrankensteinAudioProcessor::initialiseEmptyPatterns()
{
    const juce::SpinLock::ScopedLockType lock(patternLock);
    for (auto& row : clipIterationPatterns)
        for (auto& p : row)
            p.reset();
    activeEditIteration.store(-1, std::memory_order_relaxed);
    arrangerIteration.store(-1, std::memory_order_relaxed);
    for (int p = 0; p < patternCount; ++p)
    {
        patternClipType[static_cast<size_t>(p)].store(static_cast<int>(ClipType::sample), std::memory_order_relaxed);
        for (int ch = 0; ch < channelCount; ++ch)
            patternTrackType[static_cast<size_t>(p)][static_cast<size_t>(ch)].store(static_cast<int>(TrackType::sample), std::memory_order_relaxed);
    }
    for (int ch = 0; ch < channelCount; ++ch)
    {
        trackPlaybackEnabled[static_cast<size_t>(ch)].store(true);
        trackPlaybackQueued[static_cast<size_t>(ch)].store(false);
        trackMidiChannel[static_cast<size_t>(ch)].store(ch + 1, std::memory_order_relaxed);
        trackMidiOctave[static_cast<size_t>(ch)].store(0, std::memory_order_relaxed);
        trackMidiVelocity[static_cast<size_t>(ch)].store(100, std::memory_order_relaxed);
        trackMidiAttack[static_cast<size_t>(ch)].store(0, std::memory_order_relaxed);
        trackMidiDecay[static_cast<size_t>(ch)].store(64, std::memory_order_relaxed);
        trackMidiSustain[static_cast<size_t>(ch)].store(100, std::memory_order_relaxed);
        trackMidiRelease[static_cast<size_t>(ch)].store(32, std::memory_order_relaxed);
        trackMidiAdsrDirty[static_cast<size_t>(ch)].store(false, std::memory_order_relaxed);
        trackMidiSend[static_cast<size_t>(ch)].store(true, std::memory_order_relaxed);
        trackMidiRecv[static_cast<size_t>(ch)].store(false, std::memory_order_relaxed);
        trackMidiTargetLane[static_cast<size_t>(ch)].store(-1, std::memory_order_relaxed);
        trackAudioInputChannel[static_cast<size_t>(ch)].store(0, std::memory_order_relaxed);
    }
    for (auto& pattern : patternBank)
        for (auto& track : pattern)
            for (auto& cell : track)
                cell = {};
}

void FrankensteinAudioProcessor::prepareToPlay(double sampleRate, int)
{
    preparedSampleRate = juce::jmax(1.0, sampleRate);
    internalPpq = 0.0;
    inputSnapshot.setSize(8, juce::jmax(1024, preparedSampleRate > 0 ? 4096 : 1024), false, true, false);
    lastAbsoluteLine = -1;
    lastPattern = -1;
    lastPatternLength = 0;
    playingLine.store(-1, std::memory_order_relaxed);

    ensureFormatsRegistered();
    stretchTables.prepare();
    for (auto& engine : engines)
    {
        engine.prepare(&stretchTables);
        engine.reset();
    }

    for (int channel = 0; channel < channelCount; ++channel)
    {
        const auto index = static_cast<size_t>(channel);
        fxUnits[index].prepare(preparedSampleRate);
        trackBuffers[index * 2].assign(static_cast<size_t>(maxBlockFrames), 0.0f);
        trackBuffers[index * 2 + 1].assign(static_cast<size_t>(maxBlockFrames), 0.0f);
        fxParamDirty[index].store(true, std::memory_order_release);
    }

    lineClock = 0.0;
    tickIndex = 0;
    lineActive = false;
    activeMidiNotes.fill(-1);
}

void FrankensteinAudioProcessor::releaseResources()
{
    for (auto& engine : engines)
        engine.reset();

    lineActive = false;
    activeMidiNotes.fill(-1);
}

bool FrankensteinAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto output = layouts.getMainOutputChannelSet();
    if (output != juce::AudioChannelSet::mono() && output != juce::AudioChannelSet::stereo())
        return false;

    for (int bus = 1; bus < layouts.outputBuses.size(); ++bus)
    {
        const auto set = layouts.outputBuses[bus];
        if (!set.isDisabled() && set != juce::AudioChannelSet::mono() && set != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

int FrankensteinAudioProcessor::getCurrentPattern() const
{
    return juce::jlimit(0, patternCount - 1, juce::roundToInt(parameterPointers.pattern->load()));
}

int FrankensteinAudioProcessor::getPatternLength() const
{
    if (parameterPointers.length == nullptr)
        return 64;
    return juce::jlimit(1, lineCount, juce::roundToInt(parameterPointers.length->load()));
}

void FrankensteinAudioProcessor::setPatternLength(int lines)
{
    const int clamped = juce::jlimit(1, lineCount, lines);
    if (auto* p = parameters.getParameter("length"))
    {
        const float norm = static_cast<float>(clamped - 1) / static_cast<float>(juce::jmax(1, lineCount - 1));
        p->setValueNotifyingHost(norm);
    }
}

FrankensteinAudioProcessor::Cell FrankensteinAudioProcessor::getCell(int pattern, int channel, int line) const
{
    const auto p = static_cast<size_t>(juce::jlimit(0, patternCount - 1, pattern));
    const auto ch = static_cast<size_t>(juce::jlimit(0, channelCount - 1, channel));
    const auto l = static_cast<size_t>(juce::jlimit(0, lineCount - 1, line));
    const int iter = activeEditIteration.load(std::memory_order_relaxed);

    const juce::SpinLock::ScopedLockType lock(patternLock);
    if (iter >= 0 && iter < iterationCount)
        if (const auto& customPat = clipIterationPatterns[p][static_cast<size_t>(iter)])
            return (*customPat)[ch][l];
    return patternBank[p][ch][l];
}

void FrankensteinAudioProcessor::setCell(int pattern, int channel, int line, Cell cell)
{
    if (pattern < 0 || pattern >= patternCount || channel < 0 || channel >= channelCount || line < 0 || line >= lineCount)
        return;

    cell.note = cell.note < 0 ? -1 : juce::jlimit(0, 127, cell.note);
    cell.velocity = juce::jlimit(1, 127, cell.velocity);
    cell.slice = juce::jlimit(0, 31, cell.slice);
    cell.command.command = juce::jlimit(0, numCommands - 1, cell.command.command);
    cell.command.valueX = juce::jlimit(0, 255, cell.command.valueX);
    cell.command.valueY = juce::jlimit(0, 255, cell.command.valueY);
    cell.command.extra1 = juce::jlimit(-127, 127, cell.command.extra1);
    cell.command.extra2 = juce::jlimit(-127, 127, cell.command.extra2);
    cell.command.extra3 = juce::jlimit(-127, 127, cell.command.extra3);
    cell.command.extra4 = juce::jlimit(-127, 127, cell.command.extra4);

    const int iter = activeEditIteration.load(std::memory_order_relaxed);
    if (iter >= 0 && iter < iterationCount)
    {
        // Fork the main clip pattern on first edit to this iteration so it stops following main.
        forkClipIteration(pattern, iter);
        const juce::SpinLock::ScopedLockType lock(patternLock);
        if (auto& customPat = clipIterationPatterns[static_cast<size_t>(pattern)][static_cast<size_t>(iter)])
            (*customPat)[static_cast<size_t>(channel)][static_cast<size_t>(line)] = cell;
        refreshTrackDataMaskLocked(pattern, channel);
        return;
    }

    noteEditForUndo(pattern, channel, line);

    const juce::SpinLock::ScopedLockType lock(patternLock);
    patternBank[static_cast<size_t>(pattern)][static_cast<size_t>(channel)][static_cast<size_t>(line)] = cell;
    refreshTrackDataMaskLocked(pattern, channel);
}

std::shared_ptr<FrankensteinAudioProcessor::Pattern> FrankensteinAudioProcessor::snapshotPattern(int pattern) const
{
    auto copy = std::make_shared<Pattern>();
    const juce::SpinLock::ScopedLockType lock(patternLock);
    *copy = patternBank[static_cast<size_t>(juce::jlimit(0, patternCount - 1, pattern))];
    return copy;
}

void FrankensteinAudioProcessor::recordUndo(int pattern)
{
    undoSteps.push_back({ pattern, snapshotPattern(pattern) });
    while (static_cast<int>(undoSteps.size()) > undoLimit)
        undoSteps.pop_front();
    redoSteps.clear();
}

void FrankensteinAudioProcessor::noteEditForUndo(int pattern, int channel, int line)
{
    if (undoGroupDepth > 0)
    {
        if (std::find(undoGroupPatterns.begin(), undoGroupPatterns.end(), pattern) == undoGroupPatterns.end())
        {
            undoGroupPatterns.push_back(pattern);
            recordUndo(pattern);
        }
        return;
    }

    const auto now = juce::Time::getMillisecondCounter();
    const auto sameCell = pattern == lastEditPattern && channel == lastEditChannel && line == lastEditLine
                          && now - lastEditTime < 800;
    lastEditPattern = pattern;
    lastEditChannel = channel;
    lastEditLine = line;
    lastEditTime = now;
    if (!sameCell)
        recordUndo(pattern);
}

void FrankensteinAudioProcessor::beginUndoGroup()
{
    if (undoGroupDepth++ == 0)
        undoGroupPatterns.clear();
}

void FrankensteinAudioProcessor::endUndoGroup()
{
    if (undoGroupDepth > 0 && --undoGroupDepth == 0)
    {
        undoGroupPatterns.clear();
        lastEditPattern = -1;
    }
}

void FrankensteinAudioProcessor::clearUndoHistory()
{
    undoSteps.clear();
    redoSteps.clear();
    undoGroupDepth = 0;
    undoGroupPatterns.clear();
    lastEditPattern = -1;
}

bool FrankensteinAudioProcessor::undo(int& patternChanged)
{
    if (undoSteps.empty())
        return false;
    auto step = undoSteps.back();
    undoSteps.pop_back();

    redoSteps.push_back({ step.pattern, snapshotPattern(step.pattern) });
    while (static_cast<int>(redoSteps.size()) > undoLimit)
        redoSteps.pop_front();

    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        patternBank[static_cast<size_t>(step.pattern)] = *step.data;
    }
    lastEditPattern = -1;
    patternChanged = step.pattern;
    return true;
}

bool FrankensteinAudioProcessor::redo(int& patternChanged)
{
    if (redoSteps.empty())
        return false;
    auto step = redoSteps.back();
    redoSteps.pop_back();

    undoSteps.push_back({ step.pattern, snapshotPattern(step.pattern) });
    while (static_cast<int>(undoSteps.size()) > undoLimit)
        undoSteps.pop_front();

    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        patternBank[static_cast<size_t>(step.pattern)] = *step.data;
    }
    lastEditPattern = -1;
    patternChanged = step.pattern;
    return true;
}

void FrankensteinAudioProcessor::clearCurrentPattern()
{
    const auto pattern = getCurrentPattern();
    const int iter = activeEditIteration.load(std::memory_order_relaxed);
    if (iter >= 0 && iter < iterationCount)
    {
        forkClipIteration(pattern, iter);
        const juce::SpinLock::ScopedLockType lock(patternLock);
        if (auto& customPat = clipIterationPatterns[static_cast<size_t>(pattern)][static_cast<size_t>(iter)])
            for (auto& track : *customPat)
                for (auto& cell : track)
                    cell = {};
        return;
    }

    if (undoGroupDepth == 0)
        recordUndo(pattern);
    const juce::SpinLock::ScopedLockType lock(patternLock);
    for (auto& track : patternBank[static_cast<size_t>(pattern)])
        for (auto& cell : track)
            cell = {};
}

bool FrankensteinAudioProcessor::loadSample(int channel, const juce::File& file, juce::String& errorMessage)
{
    return loadSample(channel, file, errorMessage, true);
}

bool FrankensteinAudioProcessor::loadSample(int channel, const juce::File& file, juce::String& errorMessage,
                                            bool resetSettings)
{
    if (channel < 0 || channel >= channelCount || !file.existsAsFile())
    {
        errorMessage = "Choose an existing audio file.";
        return false;
    }

    ensureFormatsRegistered();
    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr)
    {
        errorMessage = "This audio format could not be opened.";
        return false;
    }

    constexpr juce::int64 maximumFrames = 16000000;
    if (reader->lengthInSamples <= 0 || reader->lengthInSamples > maximumFrames)
    {
        errorMessage = "Sample is empty or longer than the 16-million-frame limit.";
        return false;
    }

    const auto numSamples = static_cast<int>(reader->lengthInSamples);
    auto sample = std::make_unique<Sample>();
    sample->audio.setSize(2, numSamples, false, false, true);
    sample->sampleRate = reader->sampleRate;
    sample->name = file.getFileName();
    reader->read(&sample->audio, 0, numSamples, 0, true, true);
    if (reader->numChannels < 2)
        sample->audio.copyFrom(1, 0, sample->audio, 0, 0, numSamples);

    if (const auto settings = getSampleSettings(channel); settings.normalize)
    {
        const auto peak = sample->audio.getMagnitude(0, numSamples);
        if (peak > 0.0f)
            sample->audio.applyGain(0, numSamples, 1.0f / peak);
    }

    auto* samplePointer = sample.get();
    {
        const juce::SpinLock::ScopedLockType lock(sampleLock);
        sampleStorage.push_back(std::move(sample));
        samplePaths[static_cast<size_t>(channel)] = file.getFullPathName();
        currentSamples[static_cast<size_t>(channel)].store(samplePointer, std::memory_order_release);
    }

    sampleMissing[static_cast<size_t>(channel)].store(false, std::memory_order_relaxed);
    expectedSampleNames[static_cast<size_t>(channel)].clear();

    if (resetSettings)
    {
        SampleSettings copy;
        {
            const juce::SpinLock::ScopedLockType lock(settingsLock);
            auto& settings = sampleSettings[static_cast<size_t>(channel)];
            const auto sliceCount = juce::jmax(1, sliceCountFromPoints(settings));
            settings.startFrame = 0;
            settings.endFrame = numSamples;
            settings.gain = 1.0f;
            settings.fadeInFrames = 0.0f;
            settings.fadeOutFrames = 0.0f;
            settings.reverse = false;
            settings.stretchAlgo = juce::jlimit(0, ft::kNumStretchAlgorithms - 1, settings.stretchAlgo);
            buildEqualSlicePoints(settings, sliceCount);
            sliceCounts[static_cast<size_t>(channel)].store(sliceCount, std::memory_order_relaxed);
            copy = settings;
        }
        pushSampleSettingsToParameters(channel, copy, numSamples);
    }

    engineResetRequested[static_cast<size_t>(channel)].store(true);
    errorMessage.clear();
    return true;
}

void FrankensteinAudioProcessor::clearSample(int channel)
{
    if (channel < 0 || channel >= channelCount)
        return;

    const auto index = static_cast<size_t>(channel);
    {
        const juce::SpinLock::ScopedLockType lock(sampleLock);
        currentSamples[index].store(nullptr, std::memory_order_release);
        samplePaths[index].clear();
    }

    sampleMissing[index].store(false, std::memory_order_relaxed);
    expectedSampleNames[index].clear();

    SampleSettings fresh;
    buildEqualSlicePoints(fresh, 1);
    {
        const juce::SpinLock::ScopedLockType lock(settingsLock);
        sampleSettings[index] = fresh;
        sliceCounts[index].store(1, std::memory_order_relaxed);
    }
    pushSampleSettingsToParameters(channel, fresh, 0);

    engineResetRequested[index].store(true);
}

void FrankensteinAudioProcessor::copyScope(int channel, float* destination, int count) const
{
    count = juce::jlimit(1, scopeSize, count);
    if (channel < 0 || channel >= channelCount)
    {
        std::fill(destination, destination + count, 0.0f);
        return;
    }

    const auto index = static_cast<size_t>(channel);
    const auto end = scopePublished[index].load(std::memory_order_acquire);
    for (int i = 0; i < count; ++i)
        destination[i] = scopeRing[index][static_cast<size_t>((end - count + i) & (scopeSize - 1))];
}

float FrankensteinAudioProcessor::consumeTrackPeak(int channel)
{
    if (channel < 0 || channel >= channelCount)
        return 0.0f;
    return trackPeaks[static_cast<size_t>(channel)].exchange(0.0f, std::memory_order_relaxed);
}

float FrankensteinAudioProcessor::getTrackPeakLevel(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return 0.0f;
    return trackPeaks[static_cast<size_t>(channel)].load(std::memory_order_relaxed);
}

void FrankensteinAudioProcessor::refreshTrackDataMaskLocked(int pattern, int channel)
{
    if (pattern < 0 || pattern >= patternCount || channel < 0 || channel >= channelCount)
        return;
    const auto p = static_cast<size_t>(pattern);
    const auto ch = static_cast<size_t>(channel);
    bool hasAny = false;
    for (int line = 0; line < lineCount; ++line)
    {
        const auto& cell = patternBank[p][ch][static_cast<size_t>(line)];
        if (cell.note >= 0 || cell.command.command != CmdNone)
        {
            hasAny = true;
            break;
        }
    }
    if (!hasAny)
    {
        for (int iter = 0; iter < iterationCount && !hasAny; ++iter)
        {
            if (const auto& customPat = clipIterationPatterns[p][static_cast<size_t>(iter)])
            {
                for (int line = 0; line < lineCount; ++line)
                {
                    const auto& cell = (*customPat)[ch][static_cast<size_t>(line)];
                    if (cell.note >= 0 || cell.command.command != CmdNone)
                    {
                        hasAny = true;
                        break;
                    }
                }
            }
        }
    }
    const uint16_t bit = static_cast<uint16_t>(1u << pattern);
    uint16_t cur = trackPatternDataMask[ch].load(std::memory_order_relaxed);
    const uint16_t next = hasAny ? static_cast<uint16_t>(cur | bit) : static_cast<uint16_t>(cur & ~bit);
    trackPatternDataMask[ch].store(next, std::memory_order_relaxed);
}

void FrankensteinAudioProcessor::refreshAllTrackDataMasks()
{
    const juce::SpinLock::ScopedLockType lock(patternLock);
    for (int p = 0; p < patternCount; ++p)
        for (int ch = 0; ch < channelCount; ++ch)
            refreshTrackDataMaskLocked(p, ch);
}

bool FrankensteinAudioProcessor::trackHasDataInPattern(int pattern, int channel) const
{
    if (pattern < 0 || pattern >= patternCount || channel < 0 || channel >= channelCount)
        return false;
    const uint16_t bit = static_cast<uint16_t>(1u << pattern);
    return (trackPatternDataMask[static_cast<size_t>(channel)].load(std::memory_order_relaxed) & bit) != 0;
}

bool FrankensteinAudioProcessor::trackHasData(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return false;
    if (currentSamples[static_cast<size_t>(channel)].load(std::memory_order_acquire) != nullptr)
        return true;
    return trackPatternDataMask[static_cast<size_t>(channel)].load(std::memory_order_relaxed) != 0;
}

bool FrankensteinAudioProcessor::isTrackMuted(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return false;
    if (auto* p = parameters.getRawParameterValue(parameterId("mute", channel)))
        return p->load() >= 0.5f;
    return false;
}

void FrankensteinAudioProcessor::setTrackMuted(int channel, bool muted)
{
    if (channel < 0 || channel >= channelCount)
        return;
    if (auto* p = parameters.getParameter(parameterId("mute", channel)))
        p->setValueNotifyingHost(muted ? 1.0f : 0.0f);
}

bool FrankensteinAudioProcessor::isTrackSoloed(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return false;
    if (auto* p = parameters.getRawParameterValue(parameterId("solo", channel)))
        return p->load() >= 0.5f;
    return false;
}

void FrankensteinAudioProcessor::setTrackSoloed(int channel, bool soloed)
{
    if (channel < 0 || channel >= channelCount)
        return;
    if (auto* p = parameters.getParameter(parameterId("solo", channel)))
        p->setValueNotifyingHost(soloed ? 1.0f : 0.0f);
}

FrankensteinAudioProcessor::SampleView FrankensteinAudioProcessor::getSampleView(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return {};

    auto* sample = currentSamples[static_cast<size_t>(channel)].load(std::memory_order_acquire);
    if (sample == nullptr)
        return {};

    SampleView view;
    view.buffer = &sample->audio;
    view.name = sample->name;
    view.sampleRate = sample->sampleRate;
    view.sliceCount = getSliceCount(channel);
    view.settings = getSampleSettings(channel);
    view.playingSlice = getPlayingSlice(channel);
    view.playingPosition = playingPositions[static_cast<size_t>(channel)].load(std::memory_order_relaxed);
    return view;
}

int FrankensteinAudioProcessor::getPlayingSlice(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return -1;
    return playingSlices[static_cast<size_t>(channel)].load(std::memory_order_relaxed);
}

bool FrankensteinAudioProcessor::isSampleMissing(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return false;
    return sampleMissing[static_cast<size_t>(channel)].load(std::memory_order_relaxed);
}

juce::String FrankensteinAudioProcessor::getExpectedSampleName(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return {};
    const auto& full = expectedSampleNames[static_cast<size_t>(channel)];
    return full.isNotEmpty() ? juce::File(full).getFileName() : juce::String();
}

juce::String FrankensteinAudioProcessor::getSamplePath(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return {};
    const juce::SpinLock::ScopedLockType lock(sampleLock);
    return samplePaths[static_cast<size_t>(channel)];
}

juce::File FrankensteinAudioProcessor::librarySettingsFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
             .getChildFile("FrankensteinTracker")
             .getChildFile("library.txt");
}

juce::File FrankensteinAudioProcessor::getLibraryFolder() const
{
    const juce::SpinLock::ScopedLockType lock(libraryLock);
    return libraryFolder;
}

void FrankensteinAudioProcessor::setLibraryFolder(const juce::File& folder, bool saveToDisk)
{
    {
        const juce::SpinLock::ScopedLockType lock(libraryLock);
        libraryFolder = folder;
    }

    if (saveToDisk && folder.isDirectory())
    {
        const auto settings = librarySettingsFile();
        settings.getParentDirectory().createDirectory();
        settings.replaceWithText(folder.getFullPathName());
    }
}

void FrankensteinAudioProcessor::restoreLibraryFolder()
{
    const auto settings = librarySettingsFile();
    if (!settings.existsAsFile())
        return;

    const juce::File saved(settings.loadFileAsString().trim());
    if (saved.isDirectory())
        setLibraryFolder(saved, false);
}

juce::StringArray FrankensteinAudioProcessor::getLibraryEntries() const
{
    const auto folder = getLibraryFolder();
    if (!folder.isDirectory())
        return {};

    juce::StringArray entries;
    for (const auto& item : juce::RangedDirectoryIterator(folder, false, "*.wav;*.aif;*.aiff;*.flac;*.ogg",
                                                          juce::File::findFiles))
        entries.add(item.getFile().getFileName());

    entries.sort(true);
    return entries;
}

juce::File FrankensteinAudioProcessor::libraryEntryFile(const juce::String& name) const
{
    const auto folder = getLibraryFolder();
    if (!folder.isDirectory() || name.isEmpty())
        return {};
    return folder.getChildFile(name);
}

bool FrankensteinAudioProcessor::loadLibraryEntry(int channel, const juce::String& name, juce::String& errorMessage)
{
    const auto file = libraryEntryFile(name);
    if (!file.existsAsFile())
    {
        errorMessage = "That file is no longer in the library folder.";
        return false;
    }

    return loadSample(channel, file, errorMessage);
}

juce::String FrankensteinAudioProcessor::exportCurrentSample(int channel, juce::String& errorMessage)
{
    if (channel < 0 || channel >= channelCount)
    {
        errorMessage = "No track selected.";
        return {};
    }

    const auto baseName = libraryEntryBaseName(channel);
    if (baseName.isEmpty())
    {
        errorMessage = "Load a sample into this track first.";
        return {};
    }

    const auto folder = getLibraryFolder();
    if (!folder.isDirectory())
    {
        errorMessage = "Choose a library folder first.";
        return {};
    }

    const auto target = folder.getChildFile(baseName);
    if (!target.createDirectory())
    {
        errorMessage = "The chops folder could not be created.";
        return {};
    }

    const juce::SpinLock::ScopedLockType lock(sampleLock);
    auto* sample = currentSamples[static_cast<size_t>(channel)].load(std::memory_order_acquire);
    if (sample == nullptr || sample->audio.getNumSamples() <= 0)
    {
        errorMessage = "Load a sample into this track first.";
        return {};
    }

    const auto settings = getSampleSettings(channel);
    const auto totalFrames = sample->audio.getNumSamples();
    const auto regionStart = juce::jlimit(0, totalFrames - 1, settings.startFrame);
    const auto regionEnd = juce::jlimit(regionStart + 1, totalFrames,
                                        settings.endFrame > 0 ? settings.endFrame : totalFrames);
    const auto regionLength = static_cast<float>(regionEnd - regionStart);
    const auto sliceCount = juce::jmax(1, settings.slicePointCount - 1);

    {
        const auto fullFile = target.getChildFile(baseName + ".wav");
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wav.createWriterFor(new juce::FileOutputStream(fullFile), sample->sampleRate, 2, 24, {}, 0));
        if (writer == nullptr)
        {
            errorMessage = "The sample could not be written.";
            return {};
        }

        juce::AudioBuffer<float> region(2, regionEnd - regionStart);
        region.copyFrom(0, 0, sample->audio, 0, regionStart, regionEnd - regionStart);
        region.copyFrom(1, 0, sample->audio, 1, regionStart, regionEnd - regionStart);
        writer->writeFromAudioSampleBuffer(region, 0, region.getNumSamples());
        writer.reset();
    }

    int written = 0;
    for (int slice = 0; slice < sliceCount; ++slice)
    {
        const auto startFraction = settings.slicePoints[static_cast<size_t>(slice)];
        const auto endFraction = settings.slicePoints[static_cast<size_t>(slice + 1)];
        auto start = regionStart + juce::roundToInt(startFraction * regionLength);
        auto end = regionStart + juce::roundToInt(endFraction * regionLength);
        start = juce::jlimit(regionStart, regionEnd - 1, start);
        end = juce::jlimit(start + 1, regionEnd, end);
        if (end <= start)
            continue;

        const auto chopName = baseName + "_chop" + juce::String(slice + 1).paddedLeft('0', 2) + ".wav";
        const auto chopFile = target.getChildFile(chopName);

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wav.createWriterFor(new juce::FileOutputStream(chopFile), sample->sampleRate, 2, 24, {}, 0));
        if (writer == nullptr)
            continue;

        juce::AudioBuffer<float> chop(2, end - start);
        chop.copyFrom(0, 0, sample->audio, 0, start, end - start);
        chop.copyFrom(1, 0, sample->audio, 1, start, end - start);
        writer->writeFromAudioSampleBuffer(chop, 0, chop.getNumSamples());
        writer.reset();
        ++written;
    }

    errorMessage.clear();
    return target.getFullPathName() + "|" + juce::String(written);
}

juce::String FrankensteinAudioProcessor::libraryEntryBaseName(int channel) const
{
    auto name = getSamplePath(channel);
    if (name.isEmpty())
    {
        const auto view = getSampleView(channel);
        name = view.name;
    }
    if (name.isEmpty())
        return {};

    auto base = juce::File(name).getFileNameWithoutExtension();
    if (base.isEmpty())
        base = "sample";

    return juce::File::createLegalFileName(base);
}

juce::File FrankensteinAudioProcessor::patternFolderSettingsFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
             .getChildFile("FrankensteinTracker")
             .getChildFile("patterns.txt");
}

juce::File FrankensteinAudioProcessor::getPatternFolder() const
{
    const juce::SpinLock::ScopedLockType lock(patternLockFolder);
    return patternFolder;
}

void FrankensteinAudioProcessor::setPatternFolder(const juce::File& folder, bool saveToDisk)
{
    {
        const juce::SpinLock::ScopedLockType lock(patternLockFolder);
        patternFolder = folder;
    }

    if (saveToDisk && folder.isDirectory())
    {
        const auto settings = patternFolderSettingsFile();
        settings.getParentDirectory().createDirectory();
        settings.replaceWithText(folder.getFullPathName());
    }
}

void FrankensteinAudioProcessor::restorePatternFolder()
{
    const auto settings = patternFolderSettingsFile();
    if (!settings.existsAsFile())
        return;

    const juce::File saved(settings.loadFileAsString().trim());
    if (saved.isDirectory())
        setPatternFolder(saved, false);
}

juce::String FrankensteinAudioProcessor::savePatternToFile(const juce::String& name, juce::String& errorMessage)
{
    const auto folder = getPatternFolder();
    if (!folder.isDirectory())
    {
        errorMessage = "Choose a folder for pattern files first.";
        return {};
    }

    auto base = name.trim();
    if (base.isEmpty())
        base = "pattern";
    base = juce::File::createLegalFileName(base);

    const auto file = folder.getChildFile(base + ".fpat");
    juce::StringArray lines;

    lines.add("FT2PATTERN 1");
    lines.add("pattern=" + juce::String(getCurrentPattern()));
    lines.add("length=" + juce::String(getPatternLength()));

    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        for (int p = 0; p < patternCount; ++p)
            for (int t = 0; t < channelCount; ++t)
                for (int l = 0; l < lineCount; ++l)
                {
                    const auto& cell = patternBank[static_cast<size_t>(p)]
                                                  [static_cast<size_t>(t)]
                                                  [static_cast<size_t>(l)];
                    if (cell.note < 0 && cell.command.command == CmdNone)
                        continue;

                    lines.add("cell=" + juce::String(p) + "," + juce::String(t) + "," + juce::String(l)
                              + "," + juce::String(cell.note) + "," + juce::String(cell.velocity)
                              + "," + juce::String(cell.slice) + "," + juce::String(cell.command.command)
                              + "," + juce::String(cell.command.valueX) + "," + juce::String(cell.command.valueY)
                              + "," + juce::String(cell.command.extra1) + "," + juce::String(cell.command.extra2)
                              + "," + juce::String(cell.command.extra3) + "," + juce::String(cell.command.extra4));
                }
    }

    for (int channel = 0; channel < channelCount; ++channel)
    {
        const auto settings = getSampleSettings(channel);
        juce::String points;
        for (int i = 0; i < settings.slicePointCount; ++i)
            points << juce::String(settings.slicePoints[static_cast<size_t>(i)], 6) << ",";

        lines.add("track=" + juce::String(channel)
                  + "," + getSamplePath(channel)
                  + "," + juce::String(settings.startFrame)
                  + "," + juce::String(settings.endFrame)
                  + "," + juce::String(settings.gain)
                  + "," + juce::String(settings.fadeInFrames)
                  + "," + juce::String(settings.fadeOutFrames)
                  + "," + juce::String(settings.reverse ? 1 : 0)
                  + "," + juce::String(settings.loopSlices ? 1 : 0)
                  + "," + points);
    }

    if (!file.replaceWithText(lines.joinIntoString("\n")))
    {
        errorMessage = "The pattern file could not be written.";
        return {};
    }

    errorMessage.clear();
    return file.getFullPathName();
}

bool FrankensteinAudioProcessor::loadPatternFromFile(const juce::File& file, juce::String& errorMessage)
{
    if (!file.existsAsFile())
    {
        errorMessage = "That pattern file is not there.";
        return false;
    }

    const auto lines = juce::StringArray::fromLines(file.loadFileAsString());
    if (lines.isEmpty() || !lines[0].startsWith("FT2PATTERN"))
    {
        errorMessage = "That is not a pattern file for this plugin.";
        return false;
    }

    juce::StringArray cellLines, trackLines;
    int savedPattern = -1, savedLength = 0;

    for (const auto& line : lines)
    {
        if (line.startsWith("pattern="))
            savedPattern = line.fromFirstOccurrenceOf("pattern=", false, false).getIntValue();
        else if (line.startsWith("length="))
            savedLength = line.fromFirstOccurrenceOf("length=", false, false).getIntValue();
        else if (line.startsWith("cell="))
            cellLines.add(line.fromFirstOccurrenceOf("cell=", false, false));
        else if (line.startsWith("track="))
            trackLines.add(line.fromFirstOccurrenceOf("track=", false, false));
    }

    clearUndoHistory();

    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        for (auto& pattern : patternBank)
            for (auto& track : pattern)
                for (auto& cell : track)
                    cell = {};

        for (const auto& entry : cellLines)
        {
            auto f = juce::StringArray::fromTokens(entry, ",", "");
            if (f.size() < 9)
                continue;

            const auto p = f[0].getIntValue(), t = f[1].getIntValue(), l = f[2].getIntValue();
            if (p < 0 || p >= patternCount || t < 0 || t >= channelCount || l < 0 || l >= lineCount)
                continue;

            Cell cell;
            cell.note = f[3].getIntValue();
            cell.velocity = f[4].getIntValue();
            cell.slice = f[5].getIntValue();
            cell.command.command = juce::jlimit(0, numCommands - 1, f[6].getIntValue());
            cell.command.valueX = f[7].getIntValue();
            cell.command.valueY = f[8].getIntValue();
            if (f.size() >= 13)
            {
                cell.command.extra1 = juce::jlimit(-127, 127, f[9].getIntValue());
                cell.command.extra2 = juce::jlimit(-127, 127, f[10].getIntValue());
                cell.command.extra3 = juce::jlimit(-127, 127, f[11].getIntValue());
                cell.command.extra4 = juce::jlimit(-127, 127, f[12].getIntValue());
            }
            patternBank[static_cast<size_t>(p)][static_cast<size_t>(t)][static_cast<size_t>(l)] = cell;
        }
    }

    for (const auto& entry : trackLines)
    {
        auto f = juce::StringArray::fromTokens(entry, ",", "");
        if (f.size() < 10)
            continue;

        const auto channel = f[0].getIntValue();
        if (channel < 0 || channel >= channelCount)
            continue;

        SampleSettings settings;
        const juce::File sampleFile(f[1]);
        if (f[1].isNotEmpty() && sampleFile.existsAsFile())
        {
            juce::String error;
            loadSample(channel, sampleFile, error, false);
        }

        settings.startFrame = f[2].getIntValue();
        settings.endFrame = f[3].getIntValue();
        settings.gain = f[4].getFloatValue();
        settings.fadeInFrames = f[5].getFloatValue();
        settings.fadeOutFrames = f[6].getFloatValue();
        settings.reverse = f[7].getIntValue() != 0;
        settings.loopSlices = f[8].getIntValue() != 0;

        auto points = juce::StringArray::fromTokens(f[9], ",", "");
        settings.slicePointCount = juce::jlimit(2, maxSlices + 1, points.size());
        for (int i = 0; i < settings.slicePointCount && i < points.size(); ++i)
            settings.slicePoints[static_cast<size_t>(i)] = points[i].getFloatValue();
        settings.slicePoints[0] = 0.0f;
        settings.slicePoints[static_cast<size_t>(settings.slicePointCount - 1)] = 1.0f;

        setSampleSettings(channel, settings);
    }

    if (savedPattern >= 0 && savedPattern < patternCount)
        if (auto* p = parameters.getParameter("pattern"))
            p->setValueNotifyingHost(static_cast<float>(savedPattern)
                                     / static_cast<float>(patternCount - 1));

    if (savedLength > 0)
        setPatternLength(savedLength);

    errorMessage.clear();
    return true;
}

juce::StringArray FrankensteinAudioProcessor::getPatternFileNames() const
{
    const auto folder = getPatternFolder();
    if (!folder.isDirectory())
        return {};

    juce::StringArray names;
    for (const auto& item : juce::RangedDirectoryIterator(folder, false, "*.fpat", juce::File::findFiles))
        names.add(item.getFile().getFileNameWithoutExtension());

    names.sort(true);
    return names;
}

void FrankensteinAudioProcessor::buildEqualSlicePoints(SampleSettings& settings, int sliceCount)
{
    sliceCount = juce::jlimit(1, maxSlices, sliceCount);
    settings.slicePointCount = sliceCount + 1;
    for (int i = 0; i <= sliceCount; ++i)
        settings.slicePoints[static_cast<size_t>(i)] = static_cast<float>(i) / static_cast<float>(sliceCount);
    settings.slicePoints[0] = 0.0f;
    settings.slicePoints[static_cast<size_t>(sliceCount)] = 1.0f;
}

int FrankensteinAudioProcessor::sliceCountFromPoints(const SampleSettings& settings)
{
    return juce::jlimit(1, maxSlices, settings.slicePointCount - 1);
}

void FrankensteinAudioProcessor::setSliceCount(int channel, int count)
{
    if (channel < 0 || channel >= channelCount)
        return;

    auto closest = kSliceChoices[0];
    for (const auto choice : kSliceChoices)
        if (std::abs(choice - count) < std::abs(closest - count))
            closest = choice;

    {
        const juce::SpinLock::ScopedLockType lock(settingsLock);
        buildEqualSlicePoints(sampleSettings[static_cast<size_t>(channel)], closest);
    }
    sliceCounts[static_cast<size_t>(channel)].store(closest, std::memory_order_relaxed);

    gPushingParameters = true;
    setParamPlain(parameters, trkParamId(channel, "slices"), static_cast<float>(sliceCountToChoiceIndex(closest)));
    gPushingParameters = false;
}

int FrankensteinAudioProcessor::getSliceCount(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return 1;
    return sliceCounts[static_cast<size_t>(channel)].load(std::memory_order_relaxed);
}

bool FrankensteinAudioProcessor::setSlicePoint(int channel, int index, float fraction)
{
    if (channel < 0 || channel >= channelCount)
        return false;

    const juce::SpinLock::ScopedLockType lock(settingsLock);
    auto& settings = sampleSettings[static_cast<size_t>(channel)];
    if (index <= 0 || index >= settings.slicePointCount - 1)
        return false;

    const auto lower = settings.slicePoints[static_cast<size_t>(index - 1)] + 0.001f;
    const auto upper = settings.slicePoints[static_cast<size_t>(index + 1)] - 0.001f;
    if (upper <= lower)
        return false;

    settings.slicePoints[static_cast<size_t>(index)] = juce::jlimit(lower, upper, fraction);
    return true;
}

float FrankensteinAudioProcessor::getSlicePoint(int channel, int index) const
{
    if (channel < 0 || channel >= channelCount)
        return 0.0f;

    const juce::SpinLock::ScopedLockType lock(settingsLock);
    const auto& settings = sampleSettings[static_cast<size_t>(channel)];
    if (index < 0 || index >= settings.slicePointCount)
        return 0.0f;
    return settings.slicePoints[static_cast<size_t>(index)];
}

FrankensteinAudioProcessor::SampleSettings FrankensteinAudioProcessor::getSampleSettings(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return {};

    const juce::SpinLock::ScopedLockType lock(settingsLock);
    return sampleSettings[static_cast<size_t>(channel)];
}

void FrankensteinAudioProcessor::setSampleSettings(int channel, SampleSettings settings)
{
    if (channel < 0 || channel >= channelCount)
        return;

    auto* sample = currentSamples[static_cast<size_t>(channel)].load(std::memory_order_acquire);
    const auto totalFrames = sample != nullptr ? sample->audio.getNumSamples() : 0;

    if (totalFrames > 0)
    {
        settings.endFrame = settings.endFrame > 0 ? settings.endFrame : totalFrames;
        settings.endFrame = juce::jlimit(1, totalFrames, settings.endFrame);
        settings.startFrame = juce::jlimit(0, settings.endFrame - 1, settings.startFrame);
        const auto region = static_cast<float>(settings.endFrame - settings.startFrame);
        settings.fadeInFrames = juce::jlimit(0.0f, region, settings.fadeInFrames);
        settings.fadeOutFrames = juce::jlimit(0.0f, region, settings.fadeOutFrames);
    }
    settings.gain = juce::jlimit(0.0f, 4.0f, settings.gain);
    settings.tuneSemitones = juce::jlimit(-24, 24, settings.tuneSemitones);
    settings.tuneCents = juce::jlimit(-100, 100, settings.tuneCents);
    settings.timeMode = juce::jlimit(0, 2, settings.timeMode);
    settings.stretchAlgo = juce::jlimit(0, ft::kNumStretchAlgorithms - 1, settings.stretchAlgo);
    settings.fitLines = juce::jlimit(0, 256, settings.fitLines);
    settings.sampleBpm = juce::jlimit(0.0f, 300.0f, settings.sampleBpm);
    settings.slicePointCount = juce::jlimit(2, maxSlices + 1, settings.slicePointCount);
    for (int i = 0; i < settings.slicePointCount; ++i)
        settings.slicePoints[static_cast<size_t>(i)] = juce::jlimit(0.0f, 1.0f, settings.slicePoints[static_cast<size_t>(i)]);
    settings.slicePoints[0] = 0.0f;
    settings.slicePoints[static_cast<size_t>(settings.slicePointCount - 1)] = 1.0f;

    {
        const juce::SpinLock::ScopedLockType lock(settingsLock);
        sampleSettings[static_cast<size_t>(channel)] = settings;
    }
    sliceCounts[static_cast<size_t>(channel)].store(sliceCountFromPoints(settings), std::memory_order_relaxed);
    pushSampleSettingsToParameters(channel, settings, totalFrames);
}

void FrankensteinAudioProcessor::normaliseSample(int channel)
{
    if (channel < 0 || channel >= channelCount)
        return;

    auto settings = getSampleSettings(channel);
    settings.normalize = !settings.normalize;

    if (settings.normalize)
    {
        const juce::SpinLock::ScopedLockType lock(sampleLock);
        if (auto* sample = currentSamples[static_cast<size_t>(channel)].load(std::memory_order_acquire))
        {
            const auto frames = sample->audio.getNumSamples();
            const auto peak = frames > 0 ? sample->audio.getMagnitude(0, frames) : 0.0f;
            if (peak > 0.0f)
                sample->audio.applyGain(0, frames, 1.0f / peak);
        }
    }

    setSampleSettings(channel, settings);
}

void FrankensteinAudioProcessor::reverseSample(int channel)
{
    if (channel < 0 || channel >= channelCount)
        return;

    SampleSettings copy;
    {
        const juce::SpinLock::ScopedLockType lock(settingsLock);
        auto& settings = sampleSettings[static_cast<size_t>(channel)];
        settings.reverse = !settings.reverse;

        const auto first = settings.slicePoints[0];
        const auto last = settings.slicePoints[static_cast<size_t>(settings.slicePointCount - 1)];
        for (int i = 0; i < settings.slicePointCount; ++i)
            settings.slicePoints[static_cast<size_t>(i)] = (first + last) - settings.slicePoints[static_cast<size_t>(i)];

        for (int i = 0; i < settings.slicePointCount / 2; ++i)
            std::swap(settings.slicePoints[static_cast<size_t>(i)],
                      settings.slicePoints[static_cast<size_t>(settings.slicePointCount - 1 - i)]);
        copy = settings;
    }

    auto* sample = currentSamples[static_cast<size_t>(channel)].load(std::memory_order_acquire);
    pushSampleSettingsToParameters(channel, copy, sample != nullptr ? sample->audio.getNumSamples() : 0);
}

void FrankensteinAudioProcessor::clearTrim(int channel)
{
    if (channel < 0 || channel >= channelCount)
        return;

    auto* sample = currentSamples[static_cast<size_t>(channel)].load(std::memory_order_acquire);
    auto settings = getSampleSettings(channel);
    settings.startFrame = 0;
    settings.endFrame = sample != nullptr ? sample->audio.getNumSamples() : 0;
    settings.fadeInFrames = 0.0f;
    settings.fadeOutFrames = 0.0f;
    setSampleSettings(channel, settings);
}

int FrankensteinAudioProcessor::lineForPpq(double ppq)
{
    return static_cast<int>(std::floor(ppq * linesPerQuarter + 1.0e-9));
}

double FrankensteinAudioProcessor::ppqForLine(int line)
{
    return static_cast<double>(line) / linesPerQuarter;
}

bool FrankensteinAudioProcessor::isTrackAudible(int channel) const
{
    const auto index = static_cast<size_t>(channel);
    if (parameterPointers.mute[index]->load() > 0.5f)
        return false;

    auto anySolo = false;
    for (const auto* solo : parameterPointers.solo)
        if (solo->load() > 0.5f)
            anySolo = true;

    return !anySolo || parameterPointers.solo[index]->load() > 0.5f;
}

void FrankensteinAudioProcessor::beginLine(int absoluteLine, int sampleOffset, int blockFrames,
                                           juce::MidiBuffer& outputMidi, double framesPerLine)
{
    auto patternIndex = playingPattern.load(std::memory_order_relaxed);
    const auto length = getPatternLength();
    const auto line = ((absoluteLine % length) + length) % length;

    if (line == 0 && parameterPointers.clipMode->load() > 0.5f && arrangerPattern.load(std::memory_order_relaxed) < 0)
    {
        const auto selected = getCurrentPattern();
        if (selected != patternIndex)
        {
            patternIndex = selected;
            playingPattern.store(selected, std::memory_order_relaxed);
            lastPattern = selected;
        }
    }
    const auto framesPerTick = framesPerLine / static_cast<double>(ft::kTicksPerLine);

    auto nextCycleIteration = [this](int loopIndex) -> int
    {
        const int mode = iterationCycleMode.load(std::memory_order_relaxed);
        if (mode == 1)
        {
            static constexpr int seqAlt[8] = { -1, 0, -1, 1, -1, 2, -1, 3 };
            return seqAlt[((loopIndex % 8) + 8) % 8];
        }
        if (mode == 2)
        {
            if (loopIndex != lastCycleLoopIndex)
            {
                lastCycleLoopIndex = loopIndex;
                std::uint32_t x = cycleRngState;
                x ^= x << 13;
                x ^= x >> 17;
                x ^= x << 5;
                cycleRngState = x != 0u ? x : 0x9e3779b9u;
                lastRandomIter = static_cast<int>(cycleRngState % 5u) - 1;
            }
            return lastRandomIter;
        }
        static constexpr int seqLinear[5] = { -1, 0, 1, 2, 3 };
        return seqLinear[((loopIndex % 5) + 5) % 5];
    };

    int activeIter = -1;
    const bool cycleOn = iterationAutoCycle.load(std::memory_order_relaxed);
    if (cycleOn && length > 0)
    {
        if (line == 0 && absoluteLine != lastCycleWrapAbsLine)
        {
            if (lastCycleWrapAbsLine != -1)
                ++cycleStepCount;
            lastCycleWrapAbsLine = absoluteLine;
        }
        activeIter = nextCycleIteration(cycleStepCount);
    }
    else if (arrangerPattern.load(std::memory_order_relaxed) >= 0)
    {
        activeIter = arrangerIteration.load(std::memory_order_relaxed);
    }
    else
    {
        const int editIter = activeEditIteration.load(std::memory_order_relaxed);
        if (editIter >= 0)
            activeIter = editIter;
    }
    playingIteration.store(activeIter, std::memory_order_relaxed);
    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        const Pattern* srcPattern = &patternBank[static_cast<size_t>(patternIndex)];
        if (activeIter >= 0 && activeIter < iterationCount)
            if (const auto& customPat = clipIterationPatterns[static_cast<size_t>(patternIndex)][static_cast<size_t>(activeIter)])
                srcPattern = customPat.get();

        for (int channel = 0; channel < channelCount; ++channel)
            lineSnapshot[static_cast<size_t>(channel)] = (*srcPattern)[static_cast<size_t>(channel)]
                                                                      [static_cast<size_t>(line)];
    }

    for (int channel = 0; channel < channelCount; ++channel)
    {
        const auto trackIndex = static_cast<size_t>(channel);
        const auto cell = lineSnapshot[trackIndex];
        const auto muted = !isTrackAudible(channel);
        const auto command = cell.command.command;
        const auto x = juce::jlimit(0, 15, cell.command.valueX);
        const auto y = juce::jlimit(0, 15, cell.command.valueY);

        if (activeMidiNotes[trackIndex] >= 0)
        {
            const auto offMsg = juce::MidiMessage::noteOff(getTrackMidiChannel(channel), activeMidiNotes[trackIndex]);
            outputMidi.addEvent(offMsg, sampleOffset);
            trackMidiOut[trackIndex].addEvent(offMsg, sampleOffset);
            activeMidiNotes[trackIndex] = -1;
        }

        bool trackEnabled = trackPlaybackEnabled[trackIndex].load(std::memory_order_relaxed);
        if (!trackEnabled && trackPlaybackQueued[trackIndex].load(std::memory_order_relaxed))
        {
            const bool quantizedMode = parameterPointers.clipMode != nullptr
                                    && parameterPointers.clipMode->load() >= 0.5f;
            const bool onBoundary = quantizedMode ? (line == 0) : (line % 4 == 0);
            if (onBoundary)
            {
                trackPlaybackQueued[trackIndex].store(false, std::memory_order_relaxed);
                trackPlaybackEnabled[trackIndex].store(true, std::memory_order_relaxed);
                trackEnabled = true;
            }
        }
        const auto playsNote = cell.note >= 0 && !muted && trackEnabled;

        const int activePat = getCurrentPattern();
        const bool isMidiTrk = isTrackMidi(activePat, channel);
        const bool sendEnabled = getTrackMidiSend(channel);
        if (isMidiTrk && sendEnabled && trackMidiAdsrDirty[trackIndex].exchange(false, std::memory_order_relaxed))
        {
            const int midiCh = getTrackMidiChannel(channel);
            const auto ccOffset = juce::jlimit(0, juce::jmax(0, blockFrames - 1), sampleOffset);
            const auto atkMsg = juce::MidiMessage::controllerEvent(midiCh, 73, getTrackMidiAttack(channel));
            const auto decMsg = juce::MidiMessage::controllerEvent(midiCh, 75, getTrackMidiDecay(channel));
            const auto susMsg = juce::MidiMessage::controllerEvent(midiCh, 79, getTrackMidiSustain(channel));
            const auto relMsg = juce::MidiMessage::controllerEvent(midiCh, 72, getTrackMidiRelease(channel));
            outputMidi.addEvent(atkMsg, ccOffset);
            outputMidi.addEvent(decMsg, ccOffset);
            outputMidi.addEvent(susMsg, ccOffset);
            outputMidi.addEvent(relMsg, ccOffset);
            trackMidiOut[trackIndex].addEvent(atkMsg, ccOffset);
            trackMidiOut[trackIndex].addEvent(decMsg, ccOffset);
            trackMidiOut[trackIndex].addEvent(susMsg, ccOffset);
            trackMidiOut[trackIndex].addEvent(relMsg, ccOffset);
        }
        if (playsNote && isMidiTrk && sendEnabled)
        {
            const auto delayTicks = command == CmdDelay ? juce::jlimit(0, ft::kTicksPerLine - 1, x) : 0;
            const auto midiOffset = juce::jlimit(0, juce::jmax(0, blockFrames - 1),
                                                 sampleOffset + juce::roundToInt(delayTicks * framesPerTick));
            const int midiCh = getTrackMidiChannel(channel);
            const int shiftedNote = juce::jlimit(0, 127, cell.note + getTrackMidiOctave(channel) * 12);
            const int scaledVel = juce::jlimit(1, 127, juce::roundToInt(cell.velocity * (getTrackMidiVelocity(channel) * 0.01f)));
            const auto onMsg = juce::MidiMessage::noteOn(midiCh, shiftedNote,
                                                         static_cast<juce::uint8>(scaledVel));
            outputMidi.addEvent(onMsg, midiOffset);
            trackMidiOut[trackIndex].addEvent(onMsg, midiOffset);
            activeMidiNotes[trackIndex] = shiftedNote;
        }

        auto& engine = engines[trackIndex];
        ft::NoteParams params;
        auto hasNote = false;

        auto* sample = currentSamples[trackIndex].load(std::memory_order_acquire);
        auto settings = getSampleSettings(channel);

        const auto& sp = parameterPointers.sample[trackIndex];
        settings.gain = sp.gain->load();
        settings.tuneSemitones = juce::roundToInt(sp.tuneSemi->load());
        settings.tuneCents = juce::roundToInt(sp.tuneCents->load());
        settings.loopSlices = sp.loop->load() > 0.5f;
        settings.reverse = sp.reverse->load() > 0.5f;
        settings.timeMode = juce::jlimit(0, 2, juce::roundToInt(sp.timeMode->load()));
        if (sp.stretchAlgo != nullptr)
            settings.stretchAlgo = juce::jlimit(0, ft::kNumStretchAlgorithms - 1, juce::roundToInt(sp.stretchAlgo->load()));
        settings.fitLines = juce::roundToInt(sp.fitLines->load());
        settings.sampleBpm = sp.sampleBpm->load();

        const int paramSlices = kSliceChoices[juce::jlimit(0, 5, juce::roundToInt(sp.slices->load()))];
        if (paramSlices != sliceCountFromPoints(settings))
            buildEqualSlicePoints(settings, paramSlices);

        if (playsNote && !isMidiTrk && sample != nullptr && sample->audio.getNumSamples() > 0)
        {
            const auto totalFrames = sample->audio.getNumSamples();
            settings.startFrame = juce::jlimit(0, totalFrames - 1, juce::roundToInt(sp.trimStart->load() * static_cast<float>(totalFrames)));
            settings.endFrame = juce::jlimit(settings.startFrame + 1, totalFrames, juce::roundToInt(sp.trimEnd->load() * static_cast<float>(totalFrames)));
            const auto reg = static_cast<float>(settings.endFrame - settings.startFrame);
            settings.fadeInFrames = juce::jlimit(0.0f, reg, sp.fadeIn->load() * reg);
            settings.fadeOutFrames = juce::jlimit(0.0f, reg, sp.fadeOut->load() * reg);

            // Extend (X): override slice count ONLY for this note
            if (command == CmdExtend)
            {
                const int extSlices = extendSliceCountFromValue((x << 4) | y);
                if (extSlices > 0)
                    buildEqualSlicePoints(settings, extSlices);
            }

            const auto sliceCount = juce::jmax(1, settings.slicePointCount - 1);
            const auto slice = juce::jlimit(0, sliceCount - 1, cell.slice);

            const auto regionStart = settings.startFrame;
            const auto regionEnd = settings.endFrame;
            const auto regionLength = static_cast<float>(regionEnd - regionStart);

            auto start = regionStart + juce::roundToInt(settings.slicePoints[static_cast<size_t>(slice)] * regionLength);
            auto end = regionStart + juce::roundToInt(settings.slicePoints[static_cast<size_t>(slice + 1)] * regionLength);
            start = juce::jlimit(regionStart, regionEnd - 1, start);
            end = juce::jlimit(start + 1, regionEnd, end);

            if (end > start)
            {
                params.src.left = sample->audio.getReadPointer(0);
                params.src.right = sample->audio.getReadPointer(1);
                params.src.frames = totalFrames;
                params.src.sampleRate = sample->sampleRate;
                params.regionStart = regionStart;
                params.regionEnd = regionEnd;
                params.sliceStart = start;
                params.sliceEnd = end;
                params.gain = settings.gain;
                params.fadeIn = settings.fadeInFrames;
                params.fadeOut = settings.fadeOutFrames;
                params.velocity = static_cast<float>(cell.velocity) / 127.0f;
                params.loop = settings.loopSlices;
                params.reverse = settings.reverse;
                params.hostSampleRate = preparedSampleRate;
                params.pitchSemis = static_cast<double>(cell.note - 60 + settings.tuneSemitones)
                                  + static_cast<double>(settings.tuneCents) / 100.0;
                params.timeMode = settings.timeMode;
                params.fitLines = settings.fitLines > 0 ? settings.fitLines : length;
                params.sampleBpm = static_cast<double>(settings.sampleBpm);
                params.slicePoints = settings.slicePoints;
                params.slicePointCount = settings.slicePointCount;
                params.stretchAlgo = juce::jlimit(0, ft::kNumStretchAlgorithms - 1, settings.stretchAlgo);
                hasNote = true;
            }
        }

        if (cell.note >= 0 && !hasNote)
            engine.cutCurrent();

        ft::CommandExtras extras;
        extras.e1 = cell.command.extra1;
        extras.e2 = cell.command.extra2;
        extras.e3 = cell.command.extra3;
        extras.e4 = cell.command.extra4;

        engine.setTiming(framesPerLine);
        engine.processRow(hasNote, params, command, x, y, extras, framesPerLine);
        engine.tick(0);
    }

    lineClock = 0.0;
    tickIndex = 0;
    lineActive = true;
    playingLine.store(line, std::memory_order_relaxed);
}

void FrankensteinAudioProcessor::stopVoices(juce::MidiBuffer& outputMidi)
{
    for (int channel = 0; channel < channelCount; ++channel)
    {
        const auto index = static_cast<size_t>(channel);
        if (activeMidiNotes[index] >= 0)
            outputMidi.addEvent(juce::MidiMessage::noteOff(channel + 1, activeMidiNotes[index]), 0);
        activeMidiNotes[index] = -1;
        engines[index].reset();
    }
    lastAbsoluteLine = -1;
    lineActive = false;
    playingLine.store(-1, std::memory_order_relaxed);
    for (int channel = 0; channel < channelCount; ++channel)
        playingSlices[static_cast<size_t>(channel)].store(-1, std::memory_order_relaxed);
}

void FrankensteinAudioProcessor::finishBlock(juce::AudioBuffer<float>& buffer, int sampleCount, float master)
{
    std::array<bool, channelCount> ownOutput {};

    for (int channel = 0; channel < channelCount; ++channel)
    {
        const auto index = static_cast<size_t>(channel);
        syncTrackFx(channel);
        fxUnits[index].setLineLength(fxFramesPerLine);

        float* left = trackBuffers[index * 2].data();
        float* right = trackBuffers[index * 2 + 1].data();

        if (fxUnits[index].isActive())
        {
            fxUnits[index].process(left, right, sampleCount);
            for (int band = 0; band < fx::kCompBands; ++band)
                gainReduction[index][static_cast<size_t>(band)].store(fxUnits[index].gainReductionDb(band), std::memory_order_relaxed);
        }
        else
        {
            for (auto& meter : gainReduction[index])
                meter.store(0.0f, std::memory_order_relaxed);
        }

        if (auto* postCb = trackPostFxCallback.load(std::memory_order_acquire))
            postCb(trackPostFxUserData.load(std::memory_order_acquire), channel, left, right, sampleCount);

        auto head = scopeHead[index];
        float blkPeak = 0.0f;
        for (int i = 0; i < sampleCount; ++i)
        {
            const float l = left[i];
            const float r = right[i];
            scopeRing[index][static_cast<size_t>(head)] = 0.5f * (l + r);
            head = (head + 1) & (scopeSize - 1);
            blkPeak = juce::jmax(blkPeak, std::abs(l), std::abs(r));
        }
        scopeHead[index] = head;
        scopePublished[index].store(head, std::memory_order_release);
        const float prevPeak = trackPeaks[index].load(std::memory_order_relaxed);
        if (blkPeak > prevPeak)
            trackPeaks[index].store(blkPeak, std::memory_order_relaxed);

        if (auto* bus = getBus(false, 1 + channel); bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0)
        {
            auto trackOutput = getBusBuffer(buffer, false, 1 + channel);
            trackOutput.copyFrom(0, 0, left, sampleCount);
            if (trackOutput.getNumChannels() > 1)
                trackOutput.copyFrom(1, 0, right, sampleCount);

            if (outputTestRequested[index].exchange(false))
                testToneLeft[index] = juce::roundToInt(preparedSampleRate * 1.0);

            if (testToneLeft[index] > 0)
            {
                const auto length = juce::jmin(sampleCount, testToneLeft[index]);
                const auto step = 6.283185307179586 * 440.0 / preparedSampleRate;
                for (int i = 0; i < length; ++i)
                {
                    const auto tone = static_cast<float>(0.25 * std::sin(testTonePhase[index]));
                    testTonePhase[index] += step;
                    for (int c = 0; c < trackOutput.getNumChannels(); ++c)
                        trackOutput.addSample(c, i, tone);
                }
                testToneLeft[index] -= length;
                if (testToneLeft[index] <= 0)
                    testTonePhase[index] = 0.0;
            }

            ownOutput[index] = parameterPointers.direct[index]->load() > 0.5f;
        }
    }

    auto mainOutput = getBusBuffer(buffer, false, 0);
    if (mainOutput.getNumChannels() > 0)
    {
        float* outLeft = mainOutput.getWritePointer(0);
        float* outRight = mainOutput.getNumChannels() > 1 ? mainOutput.getWritePointer(1) : nullptr;
        for (int i = 0; i < sampleCount; ++i)
        {
            float mixedLeft = 0.0f;
            float mixedRight = 0.0f;
            for (size_t channel = 0; channel < channelCount; ++channel)
            {
                if (ownOutput[channel])
                    continue;
                mixedLeft += trackBuffers[channel * 2][static_cast<size_t>(i)];
                mixedRight += trackBuffers[channel * 2 + 1][static_cast<size_t>(i)];
            }
            outLeft[i] = ft::fastTanh(mixedLeft * master);
            if (outRight != nullptr)
                outRight[i] = ft::fastTanh(mixedRight * master);
        }
    }
}

void FrankensteinAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    juce::MidiBuffer generatedMidi;
    for (auto& tb : trackMidiOut)
        tb.clear();
    const int inChCount = juce::jmin(8, buffer.getNumChannels());
    const int snapFrames = juce::jmin(buffer.getNumSamples(), inputSnapshot.getNumSamples());
    for (int ch = 0; ch < inChCount; ++ch)
        if (snapFrames > 0)
            inputSnapshot.copyFrom(ch, 0, buffer, ch, 0, snapFrames);
    for (int ch = inChCount; ch < 8; ++ch)
        if (snapFrames > 0)
            inputSnapshot.clear(ch, 0, snapFrames);

    const auto hostSync = parameterPointers.hostSync->load() > 0.5f && wrapperType != wrapperType_Standalone;
    const auto isRunning = parameterPointers.run->load() > 0.5f;
    const auto master = parameterPointers.master->load();
    const auto tempoParameter = parameterPointers.tempo->load();
    const auto selectedPattern = getCurrentPattern();
    const auto quantizedClips = parameterPointers.clipMode->load() > 0.5f;
    const auto lengthNow = getPatternLength();

    std::array<float, channelCount> trackGains {};
    for (int channel = 0; channel < channelCount; ++channel)
    {
        trackGains[static_cast<size_t>(channel)] = isTrackAudible(channel)
            ? parameterPointers.volume[static_cast<size_t>(channel)]->load()
            : 0.0f;
    }

    for (int channel = 0; channel < channelCount; ++channel)
    {
        const auto index = static_cast<size_t>(channel);
        if (engineResetRequested[index].exchange(false))
            engines[index].reset();
    }

    auto bpm = static_cast<double>(tempoParameter);
    auto ppqStart = internalPpq;
    auto running = isRunning;
    bool hostPlaying = false;
    if (hostSync)
    {
        if (auto* transport = getPlayHead())
        {
            if (const auto position = transport->getPosition())
            {
                hostPlaying = position->getIsPlaying();
                bpm = position->getBpm().orFallback(bpm);
                if (hostPlaying)
                    ppqStart = position->getPpqPosition().orFallback(0.0);
            }
        }
        running = hostPlaying || isRunning;
    }

    const auto arranged = arrangerPattern.load(std::memory_order_relaxed);
    if (arranged >= 0)
        playingPattern.store(juce::jlimit(0, patternCount - 1, arranged), std::memory_order_relaxed);
    else if (!running || bpm <= 0.0 || !quantizedClips)
        playingPattern.store(selectedPattern, std::memory_order_relaxed);

    const auto patternNow = playingPattern.load(std::memory_order_relaxed);
    if (patternNow != lastPattern || lengthNow != lastPatternLength)
    {
        lastAbsoluteLine = -1;
        lastPattern = patternNow;
        lastPatternLength = lengthNow;
    }

    lastBpm.store(bpm, std::memory_order_relaxed);

    if (!running || bpm <= 0.0)
    {
        lastAbsoluteLine = -1;
        lastPpqEnd = 0.0;
        playingIteration.store(-1, std::memory_order_relaxed);
        stopVoices(generatedMidi);

        const auto stoppedFrames = buffer.getNumSamples();
        if (stoppedFrames <= maxBlockFrames)
        {
            for (auto& block : trackBuffers)
                std::fill(block.begin(), block.begin() + stoppedFrames, 0.0f);
            finishBlock(buffer, stoppedFrames, master);
        }

        midiMessages.swapWith(generatedMidi);
        return;
    }

    const auto sampleCount = buffer.getNumSamples();
    if (sampleCount > maxBlockFrames)
    {
        midiMessages.swapWith(generatedMidi);
        return;
    }
    const auto secondsPerQuarter = 60.0 / bpm;

    const auto samplesPerQuarter = juce::jmax(1.0, preparedSampleRate * secondsPerQuarter);
    const auto ppqAtEnd = ppqStart + static_cast<double>(sampleCount) / samplesPerQuarter;
    const auto lastLineInBlock = lineForPpq(ppqAtEnd);

    if (ppqStart < lastPpqEnd - 1.0e-6)
        lastAbsoluteLine = -1;
    lastPpqEnd = ppqAtEnd;

    auto nextLine = lineForPpq(ppqStart);
    if (nextLine <= lastAbsoluteLine)
        nextLine = lastAbsoluteLine + 1;

    const auto framesPerLine = samplesPerQuarter / linesPerQuarter;
    const auto framesPerTick = framesPerLine / static_cast<double>(ft::kTicksPerLine);

    for (auto& engine : engines)
        engine.setTiming(framesPerLine);
    fxFramesPerLine = framesPerLine;

    int sampleIndex = 0;
    while (sampleIndex < sampleCount)
    {
        auto nextBoundary = sampleCount;
        if (nextLine <= lastLineInBlock)
        {
            const auto linePpq = ppqForLine(nextLine);
            const auto offset = static_cast<int>(std::llround((linePpq - ppqStart) * samplesPerQuarter));
            nextBoundary = juce::jlimit(sampleIndex, sampleCount, offset);
        }

        for (; sampleIndex < nextBoundary; ++sampleIndex)
        {
            if (lineActive && tickIndex + 1 < ft::kTicksPerLine
                && lineClock >= static_cast<double>(tickIndex + 1) * framesPerTick)
            {
                ++tickIndex;
                for (auto& engine : engines)
                    engine.tick(tickIndex);
            }

            const int curPatForAudio = getCurrentPattern();
            for (int channel = 0; channel < channelCount; ++channel)
            {
                const auto index = static_cast<size_t>(channel);
                float trackLeft = 0.0f;
                float trackRight = 0.0f;
                if (isTrackMidi(curPatForAudio, channel))
                {
                    const int inChoice = getTrackAudioInputChannel(channel);
                    if (inChoice > 0 && sampleIndex < snapFrames)
                    {
                        if (inChoice <= 4)
                        {
                            const int chL = (inChoice - 1) * 2;
                            const int chR = chL + 1;
                            trackLeft  = inputSnapshot.getSample(chL, sampleIndex) * trackGains[index];
                            trackRight = inputSnapshot.getSample(chR, sampleIndex) * trackGains[index];
                        }
                        else
                        {
                            const int monoCh = inChoice - 5; // 0 or 1
                            const float s = inputSnapshot.getSample(monoCh, sampleIndex) * trackGains[index];
                            trackLeft = s;
                            trackRight = s;
                        }
                    }
                }
                else
                {
                    engines[index].render(trackGains[index], trackLeft, trackRight);
                }
                trackBuffers[index * 2][static_cast<size_t>(sampleIndex)] = trackLeft;
                trackBuffers[index * 2 + 1][static_cast<size_t>(sampleIndex)] = trackRight;
            }

            lineClock += 1.0;
        }

        if (nextBoundary < sampleCount)
        {
            beginLine(nextLine, sampleIndex, sampleCount, generatedMidi, framesPerLine);
            lastAbsoluteLine = nextLine;
            ++nextLine;
        }
    }

    finishBlock(buffer, sampleCount, master);

    for (int channel = 0; channel < channelCount; ++channel)
    {
        const auto& voice = engines[static_cast<size_t>(channel)].current();
        if (voice.active && voice.started)
        {
            int slice = 0;
            float within = 0.0f;
            voice.readout(slice, within);
            playingSlices[static_cast<size_t>(channel)].store(slice, std::memory_order_relaxed);
            playingPositions[static_cast<size_t>(channel)].store(within, std::memory_order_relaxed);
        }
    }

    if (!hostSync || !hostPlaying)
        internalPpq = ppqAtEnd;

    midiMessages.swapWith(generatedMidi);
}

bool FrankensteinAudioProcessor::isClipIterationCustom(int clip, int iter) const
{
    if (clip < 0 || clip >= patternCount || iter < 0 || iter >= iterationCount)
        return false;
    const juce::SpinLock::ScopedLockType lock(patternLock);
    return clipIterationPatterns[static_cast<size_t>(clip)][static_cast<size_t>(iter)] != nullptr;
}

void FrankensteinAudioProcessor::forkClipIteration(int clip, int iter)
{
    if (clip < 0 || clip >= patternCount || iter < 0 || iter >= iterationCount)
        return;

    auto newPat = std::make_unique<Pattern>();
    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        if (clipIterationPatterns[static_cast<size_t>(clip)][static_cast<size_t>(iter)] != nullptr)
            return;
        *newPat = patternBank[static_cast<size_t>(clip)];
        clipIterationPatterns[static_cast<size_t>(clip)][static_cast<size_t>(iter)] = std::move(newPat);
    }
}

void FrankensteinAudioProcessor::resetClipIterationToMain(int clip, int iter)
{
    if (clip < 0 || clip >= patternCount || iter < 0 || iter >= iterationCount)
        return;

    std::unique_ptr<Pattern> oldPat;
    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        oldPat = std::move(clipIterationPatterns[static_cast<size_t>(clip)][static_cast<size_t>(iter)]);
    }
    // Destroy oldPat outside patternLock.
}

bool FrankensteinAudioProcessor::applyPgInfusionToPattern(int clip, int keyOpt, int scaleOpt)
{
    if (clip < 0 || clip >= patternCount)
        return false;

    const int patLen = juce::jlimit(1, lineCount, getPatternLength());
    Pattern mainCopy;
    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        mainCopy = patternBank[static_cast<size_t>(clip)];
    }

    // Gather pitch-class histogram and verify the main cell has active notes.
    std::array<double, 12> pcHist {};
    int noteCount = 0;
    int lowestNote = 127;
    for (int ch = 0; ch < channelCount; ++ch)
    {
        for (int l = 0; l < patLen; ++l)
        {
            const auto& cell = mainCopy[static_cast<size_t>(ch)][static_cast<size_t>(l)];
            if (cell.note >= 0 && cell.note <= 127)
            {
                const int pc = cell.note % 12;
                pcHist[static_cast<size_t>(pc)] += 1.0 + (cell.velocity > 0 ? cell.velocity / 127.0 : 0.7);
                if (cell.note < lowestNote) lowestNote = cell.note;
                ++noteCount;
            }
        }
    }
    if (noteCount == 0)
        return false;

    // 7-degree diatonic scales matching PlasticGen Theory Writer.
    static const std::array<std::array<int, 7>, 8> kScales {{
        { 0, 2, 4, 5, 7, 9, 11 }, // 0: Major
        { 0, 2, 3, 5, 7, 8, 10 }, // 1: Natural Minor
        { 0, 2, 3, 5, 7, 8, 11 }, // 2: Harmonic Minor
        { 0, 2, 3, 5, 7, 9, 10 }, // 3: Dorian
        { 0, 1, 3, 5, 7, 8, 10 }, // 4: Phrygian
        { 0, 2, 4, 6, 7, 9, 11 }, // 5: Lydian
        { 0, 2, 4, 5, 7, 9, 10 }, // 6: Mixolydian
        { 0, 2, 3, 5, 7, 8, 10 }, // 7: Minor Pentatonic (snap uses 5-note subset)
    }};

    // Auto-detect best-fitting root key and scale from pitch histogram.
    int rootPc = (keyOpt >= 1 && keyOpt <= 12) ? (keyOpt - 1) : 0;
    int scaleIdx = (scaleOpt >= 1 && scaleOpt <= 8) ? (scaleOpt - 1) : 1;
    if (keyOpt <= 0 || scaleOpt <= 0)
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
                for (int pc = 0; pc < 12; ++pc)
                {
                    const int rel = (pc - r + 12) % 12;
                    bool inScale = false;
                    for (int deg : kScales[static_cast<size_t>(s)])
                        if (deg == rel) { inScale = true; break; }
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

    auto snapToScale = [&](int midiNote) -> int
    {
        int best = midiNote;
        int bestDist = 99;
        for (int cand = midiNote - 3; cand <= midiNote + 3; ++cand)
        {
            const int rel = ((cand - rootPc) % 12 + 12) % 12;
            bool ok = false;
            if (scaleIdx == 7)
            {
                static const int pent[5] = { 0, 3, 5, 7, 10 };
                for (int p : pent) if (p == rel) { ok = true; break; }
            }
            else
            {
                for (int deg : kScales[static_cast<size_t>(scaleIdx)])
                    if (deg == rel) { ok = true; break; }
            }
            if (ok && std::abs(cand - midiNote) < bestDist)
            {
                bestDist = std::abs(cand - midiNote);
                best = cand;
            }
        }
        return juce::jlimit(0, 127, best);
    };

    auto shiftDiatonic = [&](int midiNote, int stepDelta) -> int
    {
        const auto& sc = kScales[static_cast<size_t>(juce::jlimit(0, 7, scaleIdx))];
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
        const int semitoneDelta = (sc[static_cast<size_t>(targetDeg)] - sc[static_cast<size_t>(bestDeg)]) + octDelta * 12;
        return juce::jlimit(0, 127, snapToScale(midiNote + semitoneDelta));
    };

    std::array<std::unique_ptr<Pattern>, iterationCount> generated;
    const int fillStart = juce::jmax(0, (patLen * 3) / 4);

    for (int iter = 0; iter < iterationCount; ++iter)
    {
        auto pat = std::make_unique<Pattern>(mainCopy);
        for (int ch = 0; ch < channelCount; ++ch)
        {
            for (int l = 0; l < patLen; ++l)
            {
                const auto& src = mainCopy[static_cast<size_t>(ch)][static_cast<size_t>(l)];
                auto& dst = (*pat)[static_cast<size_t>(ch)][static_cast<size_t>(l)];
                if (src.note < 0)
                    continue;

                const bool isStrong = (l % 4 == 0);
                const int baseVel = src.velocity > 0 ? src.velocity : 100;

                if (iter == 0)
                {
                    // Iteration 1: Groove velocity shaping + subtle scale-locked ghost/echo hits.
                    dst.velocity = juce::jlimit(1, 127, baseVel + (isStrong ? 8 : -10));
                    const int echoLine = l + 2;
                    if (echoLine < patLen && mainCopy[static_cast<size_t>(ch)][static_cast<size_t>(echoLine)].note < 0
                        && ((l + ch) % 8 == 0))
                    {
                        auto& g = (*pat)[static_cast<size_t>(ch)][static_cast<size_t>(echoLine)];
                        g = src;
                        g.note = (src.note >= 48) ? shiftDiatonic(src.note, 1) : src.note;
                        g.velocity = juce::jlimit(24, 96, static_cast<int>(baseVel * 0.62));
                    }
                }
                else if (iter == 1)
                {
                    // Iteration 2: Rhythmic time-division subdivision (double hits / offbeat syncopation).
                    dst.velocity = juce::jlimit(1, 127, baseVel + (isStrong ? 6 : -4));
                    const int subLine = l + 1;
                    if (subLine < patLen && mainCopy[static_cast<size_t>(ch)][static_cast<size_t>(subLine)].note < 0
                        && (l % 4 == 0 || l % 4 == 2))
                    {
                        auto& g = (*pat)[static_cast<size_t>(ch)][static_cast<size_t>(subLine)];
                        g = src;
                        g.note = (src.note >= 48) ? shiftDiatonic(src.note, (l % 8 == 0) ? 2 : -1) : src.note;
                        g.velocity = juce::jlimit(28, 102, static_cast<int>(baseVel * 0.68));
                    }
                }
                else if (iter == 2)
                {
                    // Iteration 3: Harmonic / octave lift guided by detected scale.
                    if (!isStrong && src.note >= 45 && (l % 4 == 2))
                        dst.note = shiftDiatonic(src.note, ((l / 4) % 2 == 0) ? 2 : 4);
                    else if (isStrong && src.note >= 50 && src.note <= 84 && (l % 8 == 4))
                        dst.note = juce::jlimit(0, 127, src.note + 12);
                    dst.velocity = juce::jlimit(1, 127, baseVel + (isStrong ? 10 : -6));
                }
                else
                {
                    // Iteration 4: Turnaround phrase & cadence resolving toward root/tonic.
                    if (l >= fillStart)
                    {
                        const int targetOct = juce::jlimit(1, 7, src.note / 12);
                        const int tonic = targetOct * 12 + rootPc;
                        dst.note = (l >= patLen - 2 && src.note >= 36) ? juce::jlimit(0, 127, tonic)
                                                                       : shiftDiatonic(src.note, ((l % 2 == 0) ? 1 : -1));
                        dst.velocity = juce::jlimit(36, 127, baseVel + 12);
                        const int fillLine = l + 1;
                        if (fillLine < patLen && mainCopy[static_cast<size_t>(ch)][static_cast<size_t>(fillLine)].note < 0)
                        {
                            auto& g = (*pat)[static_cast<size_t>(ch)][static_cast<size_t>(fillLine)];
                            g = src;
                            g.note = (src.note >= 36) ? juce::jlimit(0, 127, tonic) : src.note;
                            g.velocity = juce::jlimit(40, 120, static_cast<int>(baseVel * 0.80));
                        }
                    }
                    else if (l % 4 == 2 && src.note >= 48)
                    {
                        dst.note = shiftDiatonic(src.note, 2);
                    }
                }
            }
        }
        generated[static_cast<size_t>(iter)] = std::move(pat);
    }

    std::array<std::unique_ptr<Pattern>, iterationCount> oldPats;
    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        for (int iter = 0; iter < iterationCount; ++iter)
            oldPats[static_cast<size_t>(iter)] = std::move(clipIterationPatterns[static_cast<size_t>(clip)][static_cast<size_t>(iter)]);
        for (int iter = 0; iter < iterationCount; ++iter)
            clipIterationPatterns[static_cast<size_t>(clip)][static_cast<size_t>(iter)] = std::move(generated[static_cast<size_t>(iter)]);
    }
    return true;
}

void FrankensteinAudioProcessor::setMuteMemoEnabled(bool enabled)
{
    muteMemoEnabled.store(enabled);
    if (enabled)
    {
        const int cur = getCurrentPattern();
        saveMuteMemoForClip(cur);
        lastMemoClip = cur;
    }
}

void FrankensteinAudioProcessor::setSampleMemoEnabled(bool enabled)
{
    sampleMemoEnabled.store(enabled);
    if (enabled)
    {
        const int cur = getCurrentPattern();
        saveSampleMemoForClip(cur);
        lastMemoClip = cur;
    }
}

void FrankensteinAudioProcessor::saveMuteMemoForClip(int clip)
{
    if (clip < 0 || clip >= patternCount)
        return;
    for (int ch = 0; ch < channelCount; ++ch)
    {
        bool muted = false;
        if (auto* p = parameters.getRawParameterValue(parameterId("mute", ch)))
            muted = p->load() >= 0.5f;
        clipMuteMemo[static_cast<size_t>(clip)][static_cast<size_t>(ch)] = muted;
    }
    clipMuteMemoValid[static_cast<size_t>(clip)] = true;
}

void FrankensteinAudioProcessor::applyMuteMemoForClip(int clip)
{
    if (!muteMemoEnabled.load() || clip < 0 || clip >= patternCount)
        return;
    if (!clipMuteMemoValid[static_cast<size_t>(clip)])
    {
        saveMuteMemoForClip(clip);
        return;
    }
    for (int ch = 0; ch < channelCount; ++ch)
    {
        if (auto* p = parameters.getParameter(parameterId("mute", ch)))
        {
            const float target = clipMuteMemo[static_cast<size_t>(clip)][static_cast<size_t>(ch)] ? 1.0f : 0.0f;
            p->setValueNotifyingHost(target);
        }
    }
}

void FrankensteinAudioProcessor::saveSampleMemoForClip(int clip)
{
    if (clip < 0 || clip >= patternCount)
        return;
    for (int ch = 0; ch < channelCount; ++ch)
        clipSampleMemo[static_cast<size_t>(clip)][static_cast<size_t>(ch)] = getSampleSettings(ch);
    clipSampleMemoValid[static_cast<size_t>(clip)] = true;
}

void FrankensteinAudioProcessor::applySampleMemoForClip(int clip)
{
    if (!sampleMemoEnabled.load() || clip < 0 || clip >= patternCount)
        return;
    if (!clipSampleMemoValid[static_cast<size_t>(clip)])
    {
        saveSampleMemoForClip(clip);
        return;
    }
    for (int ch = 0; ch < channelCount; ++ch)
        setSampleSettings(ch, clipSampleMemo[static_cast<size_t>(clip)][static_cast<size_t>(ch)]);
}

void FrankensteinAudioProcessor::switchClipMemo(int previousClip, int nextClip)
{
    if (previousClip == nextClip)
        return;
    if (muteMemoEnabled.load())
    {
        if (previousClip >= 0 && previousClip < patternCount)
            saveMuteMemoForClip(previousClip);
        applyMuteMemoForClip(nextClip);
    }
    if (sampleMemoEnabled.load())
    {
        if (previousClip >= 0 && previousClip < patternCount)
            saveSampleMemoForClip(previousClip);
        applySampleMemoForClip(nextClip);
    }
    lastMemoClip = nextClip;
}

bool FrankensteinAudioProcessor::isTrackPlaybackEnabled(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return true;
    return trackPlaybackEnabled[static_cast<size_t>(channel)].load();
}

bool FrankensteinAudioProcessor::isTrackPlaybackQueued(int channel) const
{
    if (channel < 0 || channel >= channelCount)
        return false;
    return trackPlaybackQueued[static_cast<size_t>(channel)].load();
}

void FrankensteinAudioProcessor::requestTrackPlay(int channel)
{
    if (channel < 0 || channel >= channelCount)
        return;
    const auto idx = static_cast<size_t>(channel);
    if (trackPlaybackEnabled[idx].load())
    {
        trackPlaybackQueued[idx].store(false);
        return;
    }
    if (!isRunEnabled())
    {
        trackPlaybackQueued[idx].store(false);
        trackPlaybackEnabled[idx].store(true);
    }
    else
    {
        // Queue to re-enable on the next quantized beat/clip boundary synced to main playback.
        trackPlaybackQueued[idx].store(true);
    }
}

void FrankensteinAudioProcessor::stopTrackPlayback(int channel)
{
    if (channel < 0 || channel >= channelCount)
        return;
    const auto idx = static_cast<size_t>(channel);
    trackPlaybackQueued[idx].store(false);
    trackPlaybackEnabled[idx].store(false);
}

void FrankensteinAudioProcessor::getStateInformation(juce::MemoryBlock& destinationData)
{
    auto state = parameters.copyState();

    for (auto old = state.getChildWithName("TrackerData"); old.isValid();
         old = state.getChildWithName("TrackerData"))
        state.removeChild(old, nullptr);

    for (auto old = state.getChildWithName("TrackFx"); old.isValid(); old = state.getChildWithName("TrackFx"))
        state.removeChild(old, nullptr);

    juce::ValueTree effects("TrackFx");
    for (int channel = 0; channel < channelCount; ++channel)
        effects.setProperty("t" + juce::String(channel), juce::String(fx::toString(getTrackFx(channel))), nullptr);
    state.addChild(effects, -1, nullptr);

    juce::ValueTree routing("ClipTrackTypes");
    juce::String clipTypeStr, trackTypeStr, midiChStr, audioInStr;
    juce::String midiOctStr, midiVelStr, midiAtkStr, midiDecStr, midiSusStr, midiRelStr, midiSendStr, midiRecvStr, midiTgtStr;
    for (int p = 0; p < patternCount; ++p)
    {
        clipTypeStr << (p > 0 ? "," : "") << static_cast<int>(getPatternClipType(p));
        for (int ch = 0; ch < channelCount; ++ch)
            trackTypeStr << ((p > 0 || ch > 0) ? "," : "") << static_cast<int>(getTrackType(p, ch));
    }
    for (int ch = 0; ch < channelCount; ++ch)
    {
        midiChStr  << (ch > 0 ? "," : "") << getTrackMidiChannel(ch);
        audioInStr << (ch > 0 ? "," : "") << getTrackAudioInputChannel(ch);
        midiOctStr << (ch > 0 ? "," : "") << getTrackMidiOctave(ch);
        midiVelStr << (ch > 0 ? "," : "") << getTrackMidiVelocity(ch);
        midiAtkStr << (ch > 0 ? "," : "") << getTrackMidiAttack(ch);
        midiDecStr << (ch > 0 ? "," : "") << getTrackMidiDecay(ch);
        midiSusStr << (ch > 0 ? "," : "") << getTrackMidiSustain(ch);
        midiRelStr << (ch > 0 ? "," : "") << getTrackMidiRelease(ch);
        midiSendStr << (ch > 0 ? "," : "") << (getTrackMidiSend(ch) ? 1 : 0);
        midiRecvStr << (ch > 0 ? "," : "") << (getTrackMidiRecv(ch) ? 1 : 0);
        midiTgtStr << (ch > 0 ? "," : "") << getTrackMidiTargetLane(ch);
    }
    routing.setProperty("clipTypes", clipTypeStr, nullptr);
    routing.setProperty("trackTypes", trackTypeStr, nullptr);
    routing.setProperty("midiCh", midiChStr, nullptr);
    routing.setProperty("audioIn", audioInStr, nullptr);
    routing.setProperty("midiOct", midiOctStr, nullptr);
    routing.setProperty("midiVel", midiVelStr, nullptr);
    routing.setProperty("midiAtk", midiAtkStr, nullptr);
    routing.setProperty("midiDec", midiDecStr, nullptr);
    routing.setProperty("midiSus", midiSusStr, nullptr);
    routing.setProperty("midiRel", midiRelStr, nullptr);
    routing.setProperty("midiSend", midiSendStr, nullptr);
    routing.setProperty("midiRecv", midiRecvStr, nullptr);
    routing.setProperty("midiTarget", midiTgtStr, nullptr);
    for (auto old = state.getChildWithName("ClipTrackTypes"); old.isValid(); old = state.getChildWithName("ClipTrackTypes"))
        state.removeChild(old, nullptr);
    state.addChild(routing, -1, nullptr);

    juce::ValueTree tracker("TrackerData");

    juce::String encoded;
    int written = 0;
    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        for (int pattern = 0; pattern < patternCount; ++pattern)
        {
            for (int track = 0; track < channelCount; ++track)
            {
                for (int line = 0; line < lineCount; ++line)
                {
                    const auto& cell = patternBank[static_cast<size_t>(pattern)]
                                                  [static_cast<size_t>(track)]
                                                  [static_cast<size_t>(line)];

                    if (cell.note < 0 && cell.command.command == CmdNone)
                        continue;

                    encoded << pattern << ':' << track << ':' << line
                            << ':' << cell.note << ':' << cell.velocity << ':' << cell.slice
                            << ':' << cell.command.command
                            << ':' << cell.command.valueX
                            << ':' << cell.command.valueY
                            << ':' << cell.command.extra1
                            << ':' << cell.command.extra2
                            << ':' << cell.command.extra3
                            << ':' << cell.command.extra4;
                    encoded << ',';
                    ++written;
                }
            }
        }
    }
    tracker.setProperty("cells", encoded, nullptr);
    tracker.setProperty("cellCount", written, nullptr);

    for (int channel = 0; channel < channelCount; ++channel)
    {
        const auto settings = getSampleSettings(channel);
        juce::ValueTree track("Track");
        track.setProperty("index", channel, nullptr);
        const auto savedPath = getSamplePath(channel);
        track.setProperty("path", savedPath, nullptr);
        track.setProperty("startFrame", settings.startFrame, nullptr);
        track.setProperty("endFrame", settings.endFrame, nullptr);
        track.setProperty("gain", settings.gain, nullptr);
        track.setProperty("fadeIn", settings.fadeInFrames, nullptr);
        track.setProperty("fadeOut", settings.fadeOutFrames, nullptr);
        track.setProperty("reverse", settings.reverse, nullptr);
        track.setProperty("normalize", settings.normalize, nullptr);
        track.setProperty("loopSlices", settings.loopSlices, nullptr);
        track.setProperty("tuneSemitones", settings.tuneSemitones, nullptr);
        track.setProperty("tuneCents", settings.tuneCents, nullptr);
        track.setProperty("timeMode", settings.timeMode, nullptr);
        track.setProperty("stretchAlgo", settings.stretchAlgo, nullptr);
        track.setProperty("fitLines", settings.fitLines, nullptr);
        track.setProperty("sampleBpm", settings.sampleBpm, nullptr);
        track.setProperty("sliceCount", settings.slicePointCount, nullptr);

        juce::String slicePoints;
        for (int i = 0; i < settings.slicePointCount; ++i)
            slicePoints << juce::String(settings.slicePoints[static_cast<size_t>(i)], 6) << ',';
        track.setProperty("slicePoints", slicePoints, nullptr);

        tracker.addChild(track, -1, nullptr);
    }

    juce::ValueTree itersTree("ClipIterations");
    itersTree.setProperty("autoCycle", iterationAutoCycle.load(std::memory_order_relaxed), nullptr);
    itersTree.setProperty("cycleMode", iterationCycleMode.load(std::memory_order_relaxed), nullptr);
    tracker.setProperty("timeSigIndex", timeSigIndex.load(std::memory_order_relaxed), nullptr);
    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        for (int p = 0; p < patternCount; ++p)
        {
            for (int it = 0; it < iterationCount; ++it)
            {
                const auto& customPat = clipIterationPatterns[static_cast<size_t>(p)][static_cast<size_t>(it)];
                if (customPat == nullptr)
                    continue;

                juce::ValueTree item("Iter");
                item.setProperty("clip", p, nullptr);
                item.setProperty("iter", it, nullptr);
                juce::String iterCells;
                for (int track = 0; track < channelCount; ++track)
                {
                    for (int line = 0; line < lineCount; ++line)
                    {
                        const auto& cell = (*customPat)[static_cast<size_t>(track)][static_cast<size_t>(line)];
                        if (cell.note < 0 && cell.command.command == CmdNone)
                            continue;
                        iterCells << track << ':' << line
                                  << ':' << cell.note << ':' << cell.velocity << ':' << cell.slice
                                  << ':' << cell.command.command
                                  << ':' << cell.command.valueX
                                  << ':' << cell.command.valueY
                                  << ':' << cell.command.extra1
                                  << ':' << cell.command.extra2
                                  << ':' << cell.command.extra3
                                  << ':' << cell.command.extra4
                                  << ',';
                    }
                }
                item.setProperty("cells", iterCells, nullptr);
                itersTree.addChild(item, -1, nullptr);
            }
        }
    }
    tracker.addChild(itersTree, -1, nullptr);

    juce::ValueTree muteMemoTree("MuteMemo");
    muteMemoTree.setProperty("enabled", muteMemoEnabled.load(), nullptr);
    for (int p = 0; p < patternCount; ++p)
    {
        if (!clipMuteMemoValid[static_cast<size_t>(p)])
            continue;
        juce::String bits;
        for (int ch = 0; ch < channelCount; ++ch)
            bits << (clipMuteMemo[static_cast<size_t>(p)][static_cast<size_t>(ch)] ? '1' : '0');
        muteMemoTree.setProperty("p" + juce::String(p), bits, nullptr);
    }
    tracker.addChild(muteMemoTree, -1, nullptr);

    juce::ValueTree sampleMemoTree("SampleMemo");
    sampleMemoTree.setProperty("enabled", sampleMemoEnabled.load(), nullptr);
    for (int p = 0; p < patternCount; ++p)
    {
        if (!clipSampleMemoValid[static_cast<size_t>(p)])
            continue;
        juce::ValueTree clipNode("Clip");
        clipNode.setProperty("index", p, nullptr);
        for (int ch = 0; ch < channelCount; ++ch)
        {
            const auto& s = clipSampleMemo[static_cast<size_t>(p)][static_cast<size_t>(ch)];
            juce::ValueTree tn("T");
            tn.setProperty("ch", ch, nullptr);
            tn.setProperty("start", s.startFrame, nullptr);
            tn.setProperty("end", s.endFrame, nullptr);
            tn.setProperty("gain", s.gain, nullptr);
            tn.setProperty("fadeIn", s.fadeInFrames, nullptr);
            tn.setProperty("fadeOut", s.fadeOutFrames, nullptr);
            tn.setProperty("rev", s.reverse, nullptr);
            tn.setProperty("norm", s.normalize, nullptr);
            tn.setProperty("loop", s.loopSlices, nullptr);
            tn.setProperty("semi", s.tuneSemitones, nullptr);
            tn.setProperty("cents", s.tuneCents, nullptr);
            tn.setProperty("tmode", s.timeMode, nullptr);
            tn.setProperty("salgo", s.stretchAlgo, nullptr);
            tn.setProperty("fit", s.fitLines, nullptr);
            tn.setProperty("bpm", s.sampleBpm, nullptr);
            tn.setProperty("sc", s.slicePointCount, nullptr);
            juce::String sp;
            for (int i = 0; i < s.slicePointCount; ++i)
                sp << juce::String(s.slicePoints[static_cast<size_t>(i)], 6) << ',';
            tn.setProperty("sp", sp, nullptr);
            clipNode.addChild(tn, -1, nullptr);
        }
        sampleMemoTree.addChild(clipNode, -1, nullptr);
    }
    tracker.addChild(sampleMemoTree, -1, nullptr);

    state.addChild(tracker, -1, nullptr);

    juce::MemoryOutputStream stream(destinationData, false);
    state.writeToStream(stream);
}

void FrankensteinAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    clearUndoHistory();
    auto state = juce::ValueTree::readFromData(data, static_cast<size_t>(sizeInBytes));
    if (!state.isValid())
        return;

    auto parameterState = state.hasType("FRANKENSTEIN") ? state
                                                        : state.getChildWithName("FRANKENSTEIN");
    auto routing = state.getChildWithName("ClipTrackTypes");
    if (!routing.isValid() && parameterState.isValid())
        routing = parameterState.getChildWithName("ClipTrackTypes");
    if (routing.isValid())
    {
        const auto ct = juce::StringArray::fromTokens(routing.getProperty("clipTypes").toString(), ",", "");
        for (int p = 0; p < juce::jmin(patternCount, ct.size()); ++p)
            patternClipType[static_cast<size_t>(p)].store(juce::jlimit(0, 1, ct[p].getIntValue()), std::memory_order_relaxed);
        const auto tt = juce::StringArray::fromTokens(routing.getProperty("trackTypes").toString(), ",", "");
        for (int p = 0; p < patternCount; ++p)
            for (int ch = 0; ch < channelCount; ++ch)
            {
                const int idx = p * channelCount + ch;
                if (idx < tt.size())
                    patternTrackType[static_cast<size_t>(p)][static_cast<size_t>(ch)].store(
                        juce::jlimit(0, 1, tt[idx].getIntValue()), std::memory_order_relaxed);
            }
        const auto mc = juce::StringArray::fromTokens(routing.getProperty("midiCh").toString(), ",", "");
        for (int ch = 0; ch < juce::jmin(channelCount, mc.size()); ++ch)
            setTrackMidiChannel(ch, mc[ch].getIntValue());
        const auto ai = juce::StringArray::fromTokens(routing.getProperty("audioIn").toString(), ",", "");
        for (int ch = 0; ch < juce::jmin(channelCount, ai.size()); ++ch)
            setTrackAudioInputChannel(ch, ai[ch].getIntValue());
        const auto mo = juce::StringArray::fromTokens(routing.getProperty("midiOct").toString(), ",", "");
        for (int ch = 0; ch < juce::jmin(channelCount, mo.size()); ++ch)
            setTrackMidiOctave(ch, mo[ch].getIntValue());
        const auto mv = juce::StringArray::fromTokens(routing.getProperty("midiVel").toString(), ",", "");
        for (int ch = 0; ch < juce::jmin(channelCount, mv.size()); ++ch)
            setTrackMidiVelocity(ch, mv[ch].getIntValue());
        const auto ma = juce::StringArray::fromTokens(routing.getProperty("midiAtk").toString(), ",", "");
        for (int ch = 0; ch < juce::jmin(channelCount, ma.size()); ++ch)
            setTrackMidiAttack(ch, ma[ch].getIntValue());
        const auto md = juce::StringArray::fromTokens(routing.getProperty("midiDec").toString(), ",", "");
        for (int ch = 0; ch < juce::jmin(channelCount, md.size()); ++ch)
            setTrackMidiDecay(ch, md[ch].getIntValue());
        const auto ms = juce::StringArray::fromTokens(routing.getProperty("midiSus").toString(), ",", "");
        for (int ch = 0; ch < juce::jmin(channelCount, ms.size()); ++ch)
            setTrackMidiSustain(ch, ms[ch].getIntValue());
        const auto mr = juce::StringArray::fromTokens(routing.getProperty("midiRel").toString(), ",", "");
        for (int ch = 0; ch < juce::jmin(channelCount, mr.size()); ++ch)
            setTrackMidiRelease(ch, mr[ch].getIntValue());
        const auto msd = juce::StringArray::fromTokens(routing.getProperty("midiSend").toString(), ",", "");
        for (int ch = 0; ch < juce::jmin(channelCount, msd.size()); ++ch)
            setTrackMidiSend(ch, msd[ch].getIntValue() != 0);
        const auto mrc = juce::StringArray::fromTokens(routing.getProperty("midiRecv").toString(), ",", "");
        for (int ch = 0; ch < juce::jmin(channelCount, mrc.size()); ++ch)
            setTrackMidiRecv(ch, mrc[ch].getIntValue() != 0);
        const auto mtg = juce::StringArray::fromTokens(routing.getProperty("midiTarget").toString(), ",", "");
        for (int ch = 0; ch < juce::jmin(channelCount, mtg.size()); ++ch)
            setTrackMidiTargetLane(ch, mtg[ch].getIntValue());
    }

    auto tracker = state.getChildWithName("TrackerData");
    if (!tracker.isValid() && parameterState.isValid())
        tracker = parameterState.getChildWithName("TrackerData");
    if (tracker.isValid())
    {
        {
            const juce::SpinLock::ScopedLockType lock(patternLock);
            for (auto& row : clipIterationPatterns)
                for (auto& p : row)
                    p.reset();
        }
        timeSigIndex.store(juce::jlimit(0, static_cast<int>(commonTimeSignatures.size()) - 1,
                                        static_cast<int>(tracker.getProperty("timeSigIndex", defaultTimeSignatureIndex))),
                           std::memory_order_relaxed);
        const auto itersTree = tracker.getChildWithName("ClipIterations");
        if (itersTree.isValid())
        {
            iterationAutoCycle.store(static_cast<bool>(itersTree.getProperty("autoCycle", true)), std::memory_order_relaxed);
            iterationCycleMode.store(juce::jlimit(0, 2, static_cast<int>(itersTree.getProperty("cycleMode", 0))), std::memory_order_relaxed);
        }
        if (itersTree.isValid())
        {
            for (int i = 0; i < itersTree.getNumChildren(); ++i)
            {
                const auto item = itersTree.getChild(i);
                if (!item.hasType("Iter"))
                    continue;
                const int p = item.getProperty("clip", -1);
                const int it = item.getProperty("iter", -1);
                if (p < 0 || p >= patternCount || it < 0 || it >= iterationCount)
                    continue;

                auto pat = std::make_unique<Pattern>();
                for (auto& track : *pat)
                    for (auto& cell : track)
                        cell = {};

                const auto tokens = juce::StringArray::fromTokens(item.getProperty("cells").toString(), ",", "");
                for (const auto& token : tokens)
                {
                    if (token.isEmpty())
                        continue;
                    const auto fields = juce::StringArray::fromTokens(token, ":", "");
                    if (fields.size() < 8)
                        continue;
                    const int track = fields[0].getIntValue();
                    const int line = fields[1].getIntValue();
                    if (track < 0 || track >= channelCount || line < 0 || line >= lineCount)
                        continue;

                    Cell cell;
                    cell.note = fields[2].getIntValue();
                    cell.velocity = fields[3].getIntValue();
                    cell.slice = fields[4].getIntValue();
                    cell.command.command = juce::jlimit(0, numCommands - 1, fields[5].getIntValue());
                    cell.command.valueX = fields[6].getIntValue();
                    cell.command.valueY = fields[7].getIntValue();
                    if (fields.size() >= 12)
                    {
                        cell.command.extra1 = juce::jlimit(-127, 127, fields[8].getIntValue());
                        cell.command.extra2 = juce::jlimit(-127, 127, fields[9].getIntValue());
                        cell.command.extra3 = juce::jlimit(-127, 127, fields[10].getIntValue());
                        cell.command.extra4 = juce::jlimit(-127, 127, fields[11].getIntValue());
                    }
                    (*pat)[static_cast<size_t>(track)][static_cast<size_t>(line)] = cell;
                }
                const juce::SpinLock::ScopedLockType lock(patternLock);
                clipIterationPatterns[static_cast<size_t>(p)][static_cast<size_t>(it)] = std::move(pat);
            }
        }

        clipMuteMemoValid.fill(false);
        const auto muteMemoTree = tracker.getChildWithName("MuteMemo");
        if (muteMemoTree.isValid())
        {
            muteMemoEnabled.store(static_cast<bool>(muteMemoTree.getProperty("enabled", false)));
            for (int p = 0; p < patternCount; ++p)
            {
                const auto key = "p" + juce::String(p);
                if (!muteMemoTree.hasProperty(key))
                    continue;
                const auto bits = muteMemoTree.getProperty(key).toString();
                for (int ch = 0; ch < juce::jmin(channelCount, bits.length()); ++ch)
                    clipMuteMemo[static_cast<size_t>(p)][static_cast<size_t>(ch)] = (bits[ch] == '1');
                clipMuteMemoValid[static_cast<size_t>(p)] = true;
            }
        }
        else
        {
            muteMemoEnabled.store(false);
        }

        clipSampleMemoValid.fill(false);
        const auto sampleMemoTree = tracker.getChildWithName("SampleMemo");
        if (sampleMemoTree.isValid())
        {
            sampleMemoEnabled.store(static_cast<bool>(sampleMemoTree.getProperty("enabled", false)));
            for (int i = 0; i < sampleMemoTree.getNumChildren(); ++i)
            {
                const auto clipNode = sampleMemoTree.getChild(i);
                const int p = clipNode.getProperty("index", -1);
                if (p < 0 || p >= patternCount)
                    continue;
                for (int j = 0; j < clipNode.getNumChildren(); ++j)
                {
                    const auto tn = clipNode.getChild(j);
                    const int ch = tn.getProperty("ch", -1);
                    if (ch < 0 || ch >= channelCount)
                        continue;
                    SampleSettings s;
                    s.startFrame = tn.getProperty("start", 0);
                    s.endFrame = tn.getProperty("end", 0);
                    s.gain = tn.getProperty("gain", 1.0f);
                    s.fadeInFrames = tn.getProperty("fadeIn", 0.0f);
                    s.fadeOutFrames = tn.getProperty("fadeOut", 0.0f);
                    s.reverse = tn.getProperty("rev", false);
                    s.normalize = tn.getProperty("norm", false);
                    s.loopSlices = tn.getProperty("loop", true);
                    s.tuneSemitones = tn.getProperty("semi", 0);
                    s.tuneCents = tn.getProperty("cents", 0);
                    s.timeMode = tn.getProperty("tmode", 0);
                    s.stretchAlgo = juce::jlimit(0, ft::kNumStretchAlgorithms - 1, static_cast<int>(tn.getProperty("salgo", ft::kAlgoWarper)));
                    s.fitLines = tn.getProperty("fit", 0);
                    s.sampleBpm = tn.getProperty("bpm", 0.0f);
                    s.slicePointCount = juce::jlimit(2, maxSlices + 1, static_cast<int>(tn.getProperty("sc", 2)));
                    const auto tokens = juce::StringArray::fromTokens(tn.getProperty("sp").toString(), ",", "");
                    for (int k = 0; k < juce::jmin(s.slicePointCount, tokens.size()); ++k)
                        s.slicePoints[static_cast<size_t>(k)] = tokens[k].getFloatValue();
                    clipSampleMemo[static_cast<size_t>(p)][static_cast<size_t>(ch)] = s;
                }
                clipSampleMemoValid[static_cast<size_t>(p)] = true;
            }
        }
        else
        {
            sampleMemoEnabled.store(false);
        }
    }
    auto effects = state.getChildWithName("TrackFx");
    if (!effects.isValid() && parameterState.isValid())
        effects = parameterState.getChildWithName("TrackFx");

    if (parameterState.isValid())
    {
        auto parametersOnly = parameterState.createCopy();
        for (auto old = parametersOnly.getChildWithName("TrackerData"); old.isValid();
             old = parametersOnly.getChildWithName("TrackerData"))
            parametersOnly.removeChild(old, nullptr);
        for (auto old = parametersOnly.getChildWithName("TrackFx"); old.isValid();
             old = parametersOnly.getChildWithName("TrackFx"))
            parametersOnly.removeChild(old, nullptr);
        gPushingParameters = true;
        parameters.replaceState(parametersOnly);
        gPushingParameters = false;
    }

    for (int channel = 0; channel < channelCount; ++channel)
    {
        fx::TrackFxSettings loaded;
        if (effects.isValid())
        {
            if (fx::fromString(effects.getProperty("t" + juce::String(channel)).toString().toStdString(), loaded))
                setTrackFx(channel, loaded);
        }
        fxParamDirty[static_cast<size_t>(channel)].store(true, std::memory_order_release);
    }

    if (!tracker.isValid())
    {
        if (onStateRestored)
            onStateRestored();
        return;
    }

    const auto encoded = tracker.getProperty("cells").toString();
    if (encoded.isNotEmpty())
    {
        const juce::SpinLock::ScopedLockType lock(patternLock);
        for (auto& pattern : patternBank)
            for (auto& track : pattern)
                for (auto& cell : track)
                    cell = {};

        auto tokens = juce::StringArray::fromTokens(encoded, ",", "");
        for (const auto& token : tokens)
        {
            if (token.isEmpty())
                continue;

            auto fields = juce::StringArray::fromTokens(token, ":", "");
            if (fields.size() < 9)
                continue;

            const auto pattern = fields[0].getIntValue();
            const auto track = fields[1].getIntValue();
            const auto line = fields[2].getIntValue();
            if (pattern < 0 || pattern >= patternCount || track < 0 || track >= channelCount || line < 0 || line >= lineCount)
                continue;

            Cell cell;
            cell.note = fields[3].getIntValue();
            cell.velocity = fields[4].getIntValue();
            cell.slice = fields[5].getIntValue();
            cell.command.command = juce::jlimit(0, numCommands - 1, fields[6].getIntValue());
            cell.command.valueX = fields[7].getIntValue();
            cell.command.valueY = fields[8].getIntValue();
            if (fields.size() >= 13)
            {
                cell.command.extra1 = juce::jlimit(-127, 127, fields[9].getIntValue());
                cell.command.extra2 = juce::jlimit(-127, 127, fields[10].getIntValue());
                cell.command.extra3 = juce::jlimit(-127, 127, fields[11].getIntValue());
                cell.command.extra4 = juce::jlimit(-127, 127, fields[12].getIntValue());
            }
            patternBank[static_cast<size_t>(pattern)][static_cast<size_t>(track)][static_cast<size_t>(line)] = cell;
        }
    }

    for (int index = 0; index < tracker.getNumChildren(); ++index)
    {
        const auto track = tracker.getChild(index);
        if (!track.hasType("Track"))
            continue;

        auto channel = index;
        if (const auto storedIndex = track.getProperty("index");
            storedIndex.isInt() || storedIndex.isDouble())
        {
            const auto asInt = static_cast<int>(storedIndex);
            if (asInt >= 0 && asInt < channelCount)
                channel = asInt;
        }
        if (channel < 0 || channel >= channelCount)
            continue;

        SampleSettings settings;
        settings.startFrame = static_cast<int>(track.getProperty("startFrame"));
        settings.endFrame = static_cast<int>(track.getProperty("endFrame"));
        settings.gain = static_cast<float>(track.getProperty("gain"));
        settings.fadeInFrames = static_cast<float>(track.getProperty("fadeIn"));
        settings.fadeOutFrames = static_cast<float>(track.getProperty("fadeOut"));
        settings.reverse = static_cast<bool>(track.getProperty("reverse"));
        settings.normalize = static_cast<bool>(track.getProperty("normalize"));
        settings.loopSlices = static_cast<bool>(track.getProperty("loopSlices"));
        settings.tuneSemitones = static_cast<int>(track.getProperty("tuneSemitones"));
        settings.tuneCents = static_cast<int>(track.getProperty("tuneCents"));
        settings.timeMode = static_cast<int>(track.getProperty("timeMode"));
        settings.stretchAlgo = juce::jlimit(0, ft::kNumStretchAlgorithms - 1, static_cast<int>(track.getProperty("stretchAlgo", ft::kAlgoWarper)));
        settings.fitLines = static_cast<int>(track.getProperty("fitLines"));
        settings.sampleBpm = static_cast<float>(static_cast<double>(track.getProperty("sampleBpm")));

        settings.slicePointCount = juce::jlimit(2, maxSlices + 1, static_cast<int>(track.getProperty("sliceCount")));

        const auto encodedPoints = track.getProperty("slicePoints").toString();
        auto points = juce::StringArray::fromTokens(encodedPoints, ",", "");
        for (int i = 0; i < settings.slicePointCount && i < points.size(); ++i)
            settings.slicePoints[static_cast<size_t>(i)] = points[i].getFloatValue();
        settings.slicePoints[0] = 0.0f;
        settings.slicePoints[static_cast<size_t>(settings.slicePointCount - 1)] = 1.0f;

        const auto path = track.getProperty("path").toString();
        if (path.isNotEmpty())
        {
            expectedSampleNames[static_cast<size_t>(channel)] = path;
            samplePaths[static_cast<size_t>(channel)] = path;
        }

        setSampleSettings(channel, settings);

        if (path.isNotEmpty())
        {
            const juce::File file(path);
            if (file.existsAsFile())
            {
                juce::String error;
                loadSample(channel, file, error, false);
                setSampleSettings(channel, settings);
            }
            else
            {
                sampleMissing[static_cast<size_t>(channel)].store(true, std::memory_order_relaxed);
            }
        }
    }

    refreshAllTrackDataMasks();
    if (onStateRestored)
        onStateRestored();
}

juce::StringArray FrankensteinAudioProcessor::stretchAlgorithmNames()
{
    return makeStretchAlgorithmNames();
}

FrankensteinAudioProcessor::ClipType FrankensteinAudioProcessor::getPatternClipType(int pattern) const
{
    if (pattern < 0 || pattern >= patternCount)
        return ClipType::sample;
    return static_cast<ClipType>(patternClipType[static_cast<size_t>(pattern)].load(std::memory_order_relaxed));
}

void FrankensteinAudioProcessor::setPatternClipType(int pattern, ClipType type)
{
    if (pattern < 0 || pattern >= patternCount)
        return;
    const int val = static_cast<int>(type);
    patternClipType[static_cast<size_t>(pattern)].store(val, std::memory_order_relaxed);
    for (int ch = 0; ch < channelCount; ++ch)
        patternTrackType[static_cast<size_t>(pattern)][static_cast<size_t>(ch)].store(val, std::memory_order_relaxed);
}

FrankensteinAudioProcessor::TrackType FrankensteinAudioProcessor::getTrackType(int pattern, int track) const
{
    if (pattern < 0 || pattern >= patternCount || track < 0 || track >= channelCount)
        return TrackType::sample;
    return static_cast<TrackType>(patternTrackType[static_cast<size_t>(pattern)][static_cast<size_t>(track)].load(std::memory_order_relaxed));
}

void FrankensteinAudioProcessor::setTrackType(int pattern, int track, TrackType type)
{
    if (pattern < 0 || pattern >= patternCount || track < 0 || track >= channelCount)
        return;
    patternTrackType[static_cast<size_t>(pattern)][static_cast<size_t>(track)].store(static_cast<int>(type), std::memory_order_relaxed);
}

bool FrankensteinAudioProcessor::isTrackMidi(int pattern, int track) const
{
    if (pattern < 0 || pattern >= patternCount || track < 0 || track >= channelCount)
        return false;
    return patternTrackType[static_cast<size_t>(pattern)][static_cast<size_t>(track)].load(std::memory_order_relaxed)
           == static_cast<int>(TrackType::midi);
}

int FrankensteinAudioProcessor::getTrackMidiChannel(int track) const
{
    if (track < 0 || track >= channelCount)
        return 1;
    return juce::jlimit(1, 16, trackMidiChannel[static_cast<size_t>(track)].load(std::memory_order_relaxed));
}

void FrankensteinAudioProcessor::setTrackMidiChannel(int track, int midiChannel)
{
    if (track < 0 || track >= channelCount)
        return;
    trackMidiChannel[static_cast<size_t>(track)].store(juce::jlimit(1, 16, midiChannel), std::memory_order_relaxed);
}

int FrankensteinAudioProcessor::getTrackAudioInputChannel(int track) const
{
    if (track < 0 || track >= channelCount)
        return 0;
    return juce::jlimit(0, 6, trackAudioInputChannel[static_cast<size_t>(track)].load(std::memory_order_relaxed));
}

void FrankensteinAudioProcessor::setTrackAudioInputChannel(int track, int inputChoice)
{
    if (track < 0 || track >= channelCount)
        return;
    trackAudioInputChannel[static_cast<size_t>(track)].store(juce::jlimit(0, 6, inputChoice), std::memory_order_relaxed);
}

int FrankensteinAudioProcessor::getTrackMidiOctave(int track) const
{
    if (track < 0 || track >= channelCount) return 0;
    return juce::jlimit(-4, 4, trackMidiOctave[static_cast<size_t>(track)].load(std::memory_order_relaxed));
}

void FrankensteinAudioProcessor::setTrackMidiOctave(int track, int octave)
{
    if (track < 0 || track >= channelCount) return;
    trackMidiOctave[static_cast<size_t>(track)].store(juce::jlimit(-4, 4, octave), std::memory_order_relaxed);
}

int FrankensteinAudioProcessor::getTrackMidiVelocity(int track) const
{
    if (track < 0 || track >= channelCount) return 100;
    return juce::jlimit(0, 200, trackMidiVelocity[static_cast<size_t>(track)].load(std::memory_order_relaxed));
}

void FrankensteinAudioProcessor::setTrackMidiVelocity(int track, int velocityPct)
{
    if (track < 0 || track >= channelCount) return;
    trackMidiVelocity[static_cast<size_t>(track)].store(juce::jlimit(0, 200, velocityPct), std::memory_order_relaxed);
}

int FrankensteinAudioProcessor::getTrackMidiAttack(int track) const
{
    if (track < 0 || track >= channelCount) return 0;
    return juce::jlimit(0, 127, trackMidiAttack[static_cast<size_t>(track)].load(std::memory_order_relaxed));
}

void FrankensteinAudioProcessor::setTrackMidiAttack(int track, int val)
{
    if (track < 0 || track >= channelCount) return;
    trackMidiAttack[static_cast<size_t>(track)].store(juce::jlimit(0, 127, val), std::memory_order_relaxed);
    trackMidiAdsrDirty[static_cast<size_t>(track)].store(true, std::memory_order_relaxed);
}

int FrankensteinAudioProcessor::getTrackMidiDecay(int track) const
{
    if (track < 0 || track >= channelCount) return 64;
    return juce::jlimit(0, 127, trackMidiDecay[static_cast<size_t>(track)].load(std::memory_order_relaxed));
}

void FrankensteinAudioProcessor::setTrackMidiDecay(int track, int val)
{
    if (track < 0 || track >= channelCount) return;
    trackMidiDecay[static_cast<size_t>(track)].store(juce::jlimit(0, 127, val), std::memory_order_relaxed);
    trackMidiAdsrDirty[static_cast<size_t>(track)].store(true, std::memory_order_relaxed);
}

int FrankensteinAudioProcessor::getTrackMidiSustain(int track) const
{
    if (track < 0 || track >= channelCount) return 100;
    return juce::jlimit(0, 127, trackMidiSustain[static_cast<size_t>(track)].load(std::memory_order_relaxed));
}

void FrankensteinAudioProcessor::setTrackMidiSustain(int track, int val)
{
    if (track < 0 || track >= channelCount) return;
    trackMidiSustain[static_cast<size_t>(track)].store(juce::jlimit(0, 127, val), std::memory_order_relaxed);
    trackMidiAdsrDirty[static_cast<size_t>(track)].store(true, std::memory_order_relaxed);
}

int FrankensteinAudioProcessor::getTrackMidiRelease(int track) const
{
    if (track < 0 || track >= channelCount) return 32;
    return juce::jlimit(0, 127, trackMidiRelease[static_cast<size_t>(track)].load(std::memory_order_relaxed));
}

void FrankensteinAudioProcessor::setTrackMidiRelease(int track, int val)
{
    if (track < 0 || track >= channelCount) return;
    trackMidiRelease[static_cast<size_t>(track)].store(juce::jlimit(0, 127, val), std::memory_order_relaxed);
    trackMidiAdsrDirty[static_cast<size_t>(track)].store(true, std::memory_order_relaxed);
}

bool FrankensteinAudioProcessor::getTrackMidiSend(int track) const
{
    if (track < 0 || track >= channelCount) return true;
    return trackMidiSend[static_cast<size_t>(track)].load(std::memory_order_relaxed);
}

void FrankensteinAudioProcessor::setTrackMidiSend(int track, bool enabled)
{
    if (track < 0 || track >= channelCount) return;
    trackMidiSend[static_cast<size_t>(track)].store(enabled, std::memory_order_relaxed);
}

bool FrankensteinAudioProcessor::getTrackMidiRecv(int track) const
{
    if (track < 0 || track >= channelCount) return false;
    return trackMidiRecv[static_cast<size_t>(track)].load(std::memory_order_relaxed);
}

void FrankensteinAudioProcessor::setTrackMidiRecv(int track, bool enabled)
{
    if (track < 0 || track >= channelCount) return;
    trackMidiRecv[static_cast<size_t>(track)].store(enabled, std::memory_order_relaxed);
}

int FrankensteinAudioProcessor::getTrackMidiTargetLane(int track) const
{
    if (track < 0 || track >= channelCount) return -1;
    return trackMidiTargetLane[static_cast<size_t>(track)].load(std::memory_order_relaxed);
}

void FrankensteinAudioProcessor::setTrackMidiTargetLane(int track, int laneIndex)
{
    if (track < 0 || track >= channelCount) return;
    trackMidiTargetLane[static_cast<size_t>(track)].store(laneIndex < 0 ? -1 : laneIndex, std::memory_order_relaxed);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new FrankensteinAudioProcessor();
}
