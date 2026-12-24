#pragma once
#include <JuceHeader.h>
#include "../../Shared.h"
#include "SliceScramblerProcessor.h"
#include "WaveformComponent.h"

namespace studio::slicescr
{
class SlicePadButton : public juce::TextButton
{
public:
    void setPadState(bool selected, bool playing)
    {
        isSelected = selected;
        isPlaying = playing;
        if (isPlaying)
        {
            setColour(juce::TextButton::buttonColourId, warnColour);
            setColour(juce::TextButton::textColourOffId,
                      warnColour.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white);
        }
        else if (isSelected)
        {
            setColour(juce::TextButton::buttonColourId, accent);
            setColour(juce::TextButton::textColourOffId,
                      accent.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white);
        }
        else
        {
            setColour(juce::TextButton::buttonColourId, panelRaised);
            setColour(juce::TextButton::textColourOffId, textColour);
        }
        repaint();
    }

    std::function<void()> onPressDown;
    std::function<void()> onPressUp;

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (onPressDown) onPressDown();
        juce::TextButton::mouseDown(e);
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (onPressUp) onPressUp();
        juce::TextButton::mouseUp(e);
    }

private:
    bool isSelected = false;
    bool isPlaying = false;
};

class SliceScramblerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                           private juce::Timer,
                                           private juce::AudioProcessorValueTreeState::Listener
{
public:
    explicit SliceScramblerAudioProcessorEditor(SliceScramblerAudioProcessor&);
    ~SliceScramblerAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void selectSlice(int index);
    void makeRotary(juce::Slider& s, juce::Label& l, const juce::String& text);
    void applyFksTheme();

    SliceScramblerAudioProcessor& audioProcessor;
    juce::LookAndFeel_V4 localLookAndFeel;
    juce::Colour lastBg;
    juce::Colour lastAccent;
    std::unique_ptr<juce::FileChooser> fileChooser;
    int selectedSlice = 0;

    juce::TextButton loadBtn{ "Load Sample" };
    juce::ComboBox sliceModeBox;
    juce::Slider sliceCountSlider, transientSensSlider, scrambleProbSlider;
    juce::Label sliceCountLbl, transientSensLbl, scrambleProbLbl;
    juce::TextButton scrambleBtn{ "Scramble!" };
    juce::TextButton resetScrambleBtn{ "Reset" };

    WaveformComponent waveform;

    std::array<SlicePadButton, SliceConfig::kMaxSlices> pads;

    juce::ToggleButton arpOnBtn{ "ARP ON" };
    juce::ComboBox arpModeBox, arpRateBox;
    juce::Slider arpGateSlider, arpBpmSlider;
    juce::Label arpGateLbl, arpBpmLbl;

    juce::Label sliceEditorTitle;
    juce::TextButton copyAllBtn{ "Copy Slice -> All" };
    juce::Slider sAttack, sDecay, sSustain, sRelease;
    juce::Label sAttackLbl, sDecayLbl, sSustainLbl, sReleaseLbl;
    juce::ComboBox sFilterType;
    juce::Slider sCutoff, sResonance;
    juce::Label sCutoffLbl, sResLbl;
    juce::Slider sPitch, sDrive, sCrush, sPan, sGain;
    juce::Label sPitchLbl, sDriveLbl, sCrushLbl, sPanLbl, sGainLbl;

    juce::Slider gDelayTime, gDelayFb, gDelayMix;
    juce::Label gDelayTimeLbl, gDelayFbLbl, gDelayMixLbl;
    juce::Slider gRevSize, gRevDamp, gRevMix;
    juce::Label gRevSizeLbl, gRevDampLbl, gRevMixLbl;
    juce::Slider gMasterCutoff, gMasterGain;
    juce::Label gMasterCutoffLbl, gMasterGainLbl;

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    std::unique_ptr<ComboAtt> sliceModeAtt, arpModeAtt, arpRateAtt;
    std::unique_ptr<SliderAtt> sliceCountAtt, transientSensAtt, scrambleProbAtt, arpGateAtt, arpBpmAtt;
    std::unique_ptr<ButtonAtt> arpOnAtt;

    std::unique_ptr<SliderAtt> gDelayTimeAtt, gDelayFbAtt, gDelayMixAtt;
    std::unique_ptr<SliderAtt> gRevSizeAtt, gRevDampAtt, gRevMixAtt;
    std::unique_ptr<SliderAtt> gMasterCutoffAtt, gMasterGainAtt;

    std::unique_ptr<SliderAtt> sAttackAtt, sDecayAtt, sSustainAtt, sReleaseAtt;
    std::unique_ptr<ComboAtt>  sFilterTypeAtt;
    std::unique_ptr<SliderAtt> sCutoffAtt, sResAtt;
    std::unique_ptr<SliderAtt> sPitchAtt, sDriveAtt, sCrushAtt, sPanAtt, sGainAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SliceScramblerAudioProcessorEditor)
};
} // namespace studio::slicescr
