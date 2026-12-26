#pragma once

#include <JuceHeader.h>

#include <functional>
#include <vector>

#include "../Shared.h"
#include "StudioEngine.h"

namespace studio
{
class SampleBrowserPanel final : public juce::Component
{
public:
    explicit SampleBrowserPanel(StudioEngine& engineToUse);
    ~SampleBrowserPanel() override;

    void refreshFromSettings();
    void refreshListing();
    void applyFksTheme();

    void paint(juce::Graphics& g) override;
    void resized() override;

    std::function<void()> onClose;
    std::function<void(const juce::File&)> onSampleActivated;

private:
    struct Entry
    {
        juce::File file;
        bool isDirectory = false;
        juce::String displayName;
        juce::String meta;
    };

    class EntryListModel final : public juce::ListBoxModel
    {
    public:
        explicit EntryListModel(SampleBrowserPanel& o) : owner(o) {}
        int getNumRows() override;
        void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override;
        void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
        void selectedRowsChanged(int lastRowSelected) override;
        juce::var getDragSourceDescription(const juce::SparseSet<int>& selectedRows) override;
        void backgroundClicked(const juce::MouseEvent&) override;

    private:
        SampleBrowserPanel& owner;
    };

    class DragListBox final : public juce::ListBox
    {
    public:
        explicit DragListBox(SampleBrowserPanel& o) : owner(o) {}
        void mouseDrag(const juce::MouseEvent& event) override;
        void mouseDown(const juce::MouseEvent& event) override;

    private:
        SampleBrowserPanel& owner;
        bool dragStarted = false;
    };

    static bool isAudioFile(const juce::File& f);
    static juce::String formatSize(juce::int64 bytes);
    void chooseFolder();
    void navigateTo(const juce::File& dir);
    void updateFilteredEntries();

    StudioEngine& engine;
    juce::File currentDir;
    std::vector<Entry> allEntries;
    std::vector<Entry> filteredEntries;
    EntryListModel listModel;

    juce::Label titleLabel { {}, "SAMPLES" };
    juce::TextButton folderBtn { "DIR" };
    juce::TextButton upBtn { "UP" };
    juce::TextButton refreshBtn { "R" };
    juce::TextButton closeBtn { "X" };

    juce::Label pathLabel;
    juce::TextEditor searchBox;
    DragListBox fileList;
    juce::Label footerLabel;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::LookAndFeel_V4 localLookAndFeel;
};
} // namespace studio
