#pragma once

#include <JuceHeader.h>

#include <functional>
#include <vector>

#include "../Shared.h"
#include "StudioEngine.h"

namespace studio
{
class AutomationCurveCanvas;

class AutomationPanel final : public juce::Component, private juce::Timer
{
public:
    explicit AutomationPanel(StudioEngine& engineToUse);
    ~AutomationPanel() override;

    void refreshParameterList();
    void refreshLaneList();
    void syncRecordOnlyButton();
    void setSelectedTrackLane(int laneIndex);

    void paint(juce::Graphics& g) override;
    void resized() override;

    std::function<void()> onClose;

private:
    class LaneListBoxModel final : public juce::ListBoxModel
    {
    public:
        explicit LaneListBoxModel(AutomationPanel& o) : owner(o) {}
        int getNumRows() override;
        void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override;
        void selectedRowsChanged(int lastRowSelected) override;
    private:
        AutomationPanel& owner;
    };

    void timerCallback() override;
    void selectAutomationId(int id);
    const AutomationLane* getSelectedLane() const;
    void syncToolbarButtons();
    void pushLfoSettings();
    void refreshTrackBox();

    StudioEngine& engine;
    std::vector<AutomationParamDesc> availableParams;
    std::vector<int> laneIds;
    int selectedTrackLaneIndex = 0; // -1 = Master, 0..N-1 = Arranger lane index
    int selectedAutoId = -1;

    juce::ComboBox trackBox;
    juce::ComboBox paramBox;
    juce::TextButton refreshBtn { "REFRESH" };
    juce::TextButton addBtn { "+ ADD" };
    juce::TextButton armBtn { "ARM REC" };
    juce::TextButton recOnlyBtn { "REC AUTO ONLY" };
    juce::TextButton enableBtn { "ON" };
    juce::TextButton clearBtn { "CLEAR" };
    juce::TextButton clearAllBtn { "CLEAR ALL" };
    juce::TextButton deleteBtn { "DEL" };
    juce::TextButton closeBtn { "X" };

    juce::TextButton lfoEnableBtn { "LFO" };
    juce::TextButton lfoSyncBtn { "SYNC" };
    juce::ComboBox lfoShapeBox;
    juce::Label lfoRateLabel { {}, "RATE" };
    juce::Slider lfoRateSlider;
    juce::Label lfoDepthLabel { {}, "DEPTH" };
    juce::Slider lfoDepthSlider;
    juce::Label lfoPhaseLabel { {}, "PHASE" };
    juce::Slider lfoPhaseSlider;

    LaneListBoxModel listModel;
    juce::ListBox laneList;

    juce::Viewport viewport;
    std::unique_ptr<AutomationCurveCanvas> canvas;

    juce::Label statusLabel;
    bool updatingUi = false;
    bool lastRecOnly = false;
};
} // namespace studio
