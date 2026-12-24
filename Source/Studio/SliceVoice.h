#pragma once
#include "SliceTypes.h"
#include <cmath>

namespace studio::slicescr
{
class SliceVoice
{
public:
    void prepare(double hostSampleRate)
    {
        sampleRate = hostSampleRate;
        adsr.setSampleRate(hostSampleRate);

        juce::dsp::ProcessSpec spec{};
        spec.sampleRate = hostSampleRate;
        spec.maximumBlockSize = 512;
        spec.numChannels = 2;
        filter.prepare(spec);
        reset();
    }

    void reset()
    {
        active = false;
        midiNote = -1;
        isArpVoice = false;
        sliceIndex = 0;
        playPos = 0.0;
        sliceStart = 0;
        sliceEnd = 0;
        age = 0;
        crushHoldL = 0.0f;
        crushHoldR = 0.0f;
        crushCounter = 0;
        adsr.reset();
        filter.reset();
    }

    void trigger(int sliceIdx,
                 int startSample,
                 int endSample,
                 int note,
                 bool fromArp,
                 double sourceSampleRate,
                 const SliceParamPtrs& params,
                 uint64_t triggerAge)
    {
        active = true;
        sliceIndex = sliceIdx;
        midiNote = note;
        isArpVoice = fromArp;
        sliceStart = startSample;
        sliceEnd = juce::jmax(startSample + 1, endSample);
        playPos = static_cast<double>(sliceStart);
        srcSampleRate = sourceSampleRate > 0.0 ? sourceSampleRate : 44100.0;
        age = triggerAge;
        crushHoldL = 0.0f;
        crushHoldR = 0.0f;
        crushCounter = 0;

        filter.reset();
        updateParams(params);

        adsr.reset();
        adsr.noteOn();
    }

    void releaseNote()
    {
        if (active)
            adsr.noteOff();
    }

    void updateParams(const SliceParamPtrs& p)
    {
        juce::ADSR::Parameters ap;
        ap.attack = p.attack->load();
        ap.decay = p.decay->load();
        ap.sustain = p.sustain->load();
        ap.release = p.release->load();
        adsr.setParameters(ap);

        filterType = static_cast<int>(std::lround(p.filterType->load()));
        cutoff = p.cutoff->load();
        resonance = p.resonance->load();
        drive = p.drive->load();
        crush = p.crush->load();
        pitchSemis = p.pitch->load();
        pan = p.pan->load();
        gain = p.gain->load();

        if (filterType == 1)
            filter.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
        else if (filterType == 2)
            filter.setType(juce::dsp::StateVariableTPTFilterType::highpass);
        else if (filterType == 3)
            filter.setType(juce::dsp::StateVariableTPTFilterType::bandpass);

        filter.setCutoffFrequency(juce::jlimit(20.0f, static_cast<float>(sampleRate * 0.45), cutoff));
        filter.setResonance(juce::jlimit(0.5f, 12.0f, resonance));
    }

    void renderSample(const SampleData& sample, float& outL, float& outR)
    {
        if (!active || !sample.isValid())
        {
            outL = 0.0f;
            outR = 0.0f;
            return;
        }

        const float env = adsr.getNextSample();
        if (!adsr.isActive())
        {
            active = false;
            outL = 0.0f;
            outR = 0.0f;
            return;
        }

        float l = 0.0f;
        float r = 0.0f;
        const int safeEnd = juce::jmin(sliceEnd - 1, sample.getNumSamples() - 1);

        if (playPos < static_cast<double>(safeEnd) && playPos >= static_cast<double>(sliceStart))
        {
            const int idx0 = static_cast<int>(playPos);
            const int idx1 = juce::jmin(idx0 + 1, sample.getNumSamples() - 1);
            const float frac = static_cast<float>(playPos - static_cast<double>(idx0));

            const float* chL = sample.buffer.getReadPointer(0);
            const float* chR = sample.buffer.getNumChannels() > 1 ? sample.buffer.getReadPointer(1) : chL;

            l = chL[idx0] + (chL[idx1] - chL[idx0]) * frac;
            r = chR[idx0] + (chR[idx1] - chR[idx0]) * frac;

            constexpr double kFadeLen = 64.0;
            const double distFromStart = playPos - static_cast<double>(sliceStart);
            const double distFromEnd = static_cast<double>(safeEnd) - playPos;
            double edgeFade = 1.0;
            if (distFromStart < kFadeLen)
                edgeFade = juce::jmin(edgeFade, distFromStart / kFadeLen);
            if (distFromEnd < kFadeLen)
                edgeFade = juce::jmin(edgeFade, distFromEnd / kFadeLen);

            l *= static_cast<float>(edgeFade);
            r *= static_cast<float>(edgeFade);

            const double rate = (srcSampleRate / sampleRate) * std::pow(2.0, static_cast<double>(pitchSemis) / 12.0);
            playPos += rate;
        }

        if (crush > 0.001f)
        {
            const int holdSamples = 1 + static_cast<int>(crush * 24.0f);
            if (crushCounter <= 0)
            {
                const float bits = 16.0f - crush * 12.5f;
                const float levels = std::pow(2.0f, bits);
                crushHoldL = std::round(l * levels) / levels;
                crushHoldR = std::round(r * levels) / levels;
                crushCounter = holdSamples;
            }
            --crushCounter;
            l = crushHoldL;
            r = crushHoldR;
        }

        if (drive > 0.001f)
        {
            const float d = 1.0f + drive * 14.0f;
            const float norm = 1.0f / std::tanh(d);
            l = std::tanh(l * d) * norm;
            r = std::tanh(r * d) * norm;
        }

        if (filterType != 0)
        {
            l = filter.processSample(0, l);
            r = filter.processSample(1, r);
        }

        const float angle = (pan + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
        const float panL = std::cos(angle) * 1.41421356f;
        const float panR = std::sin(angle) * 1.41421356f;

        outL = l * env * gain * panL;
        outR = r * env * gain * panR;
    }

    bool active = false;
    bool isArpVoice = false;
    int midiNote = -1;
    int sliceIndex = 0;
    uint64_t age = 0;

private:
    double sampleRate = 44100.0;
    double srcSampleRate = 44100.0;
    double playPos = 0.0;
    int sliceStart = 0;
    int sliceEnd = 0;

    int filterType = 0;
    float cutoff = 18000.0f;
    float resonance = 0.707f;
    float drive = 0.0f;
    float crush = 0.0f;
    float pitchSemis = 0.0f;
    float pan = 0.0f;
    float gain = 1.0f;

    float crushHoldL = 0.0f;
    float crushHoldR = 0.0f;
    int crushCounter = 0;

    juce::ADSR adsr;
    juce::dsp::StateVariableTPTFilter<float> filter;
};
} // namespace studio::slicescr
