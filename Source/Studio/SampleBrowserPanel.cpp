#include "SampleBrowserPanel.h"

#include <algorithm>

namespace studio
{
bool SampleBrowserPanel::isAudioFile(const juce::File& f)
{
    if (!f.existsAsFile())
        return false;
    const auto ext = f.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aiff" || ext == ".aif"
        || ext == ".flac" || ext == ".ogg" || ext == ".mp3"
        || ext == ".m4a" || ext == ".caf" || ext == ".wma" || ext == ".mid" || ext == ".midi";
}

juce::String SampleBrowserPanel::formatSize(juce::int64 bytes)
{
    if (bytes >= 1024 * 1024)
        return juce::String(static_cast<double>(bytes) / (1024.0 * 1024.0), 1) + " MB";
    if (bytes >= 1024)
        return juce::String(static_cast<int>(bytes / 1024)) + " KB";
    return juce::String(bytes) + " B";
}

//==============================================================================
int SampleBrowserPanel::EntryListModel::getNumRows()
{
    return static_cast<int>(owner.filteredEntries.size());
}

void SampleBrowserPanel::EntryListModel::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= static_cast<int>(owner.filteredEntries.size()))
        return;
    const auto& e = owner.filteredEntries[static_cast<size_t>(row)];

    g.fillAll(selected ? panelRaised.interpolatedWith(accent, 0.25f) : (row % 2 == 0 ? background : background.brighter(0.03f)));
    g.setColour(lineColour.withAlpha(0.45f));
    g.drawHorizontalLine(height - 1, 0.0f, static_cast<float>(width));

    if (e.isDirectory)
    {
        // Mini folder badge
        g.setColour(accent);
        const float fx = 7.0f;
        const float fy = (static_cast<float>(height) - 9.0f) * 0.5f;
        g.fillRoundedRectangle(fx, fy, 5.0f, 2.5f, 0.8f);
        g.fillRoundedRectangle(fx, fy + 1.8f, 11.0f, 7.2f, 1.2f);
        g.setColour(textColour);
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText(e.displayName, 23, 0, juce::jmax(10, width - 28), height, juce::Justification::centredLeft, true);
    }
    else
    {
        // Mini waveform bar dot
        g.setColour(selected ? accent : dimText);
        const float wx = 9.0f;
        const float cy = static_cast<float>(height) * 0.5f;
        g.drawLine(wx, cy - 2.5f, wx, cy + 2.5f, 1.3f);
        g.drawLine(wx + 3.0f, cy - 5.0f, wx + 3.0f, cy + 5.0f, 1.3f);
        g.drawLine(wx + 6.0f, cy - 3.0f, wx + 6.0f, cy + 3.0f, 1.3f);

        const auto path = e.file.getFullPathName();
        const auto it = owner.bpmCache.find(path);
        const bool hasBpm = (it != owner.bpmCache.end() && it->second > 0.0);
        const int rightReserve = hasBpm ? 104 : 52;

        g.setColour(selected ? textColour : textColour.withAlpha(0.9f));
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::plain)));
        g.drawText(e.displayName, 21, 0, juce::jmax(10, width - 21 - rightReserve), height, juce::Justification::centredLeft, true);

        if (hasBpm)
        {
            g.setColour(accent);
            g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
            g.drawText(juce::String(it->second, 1) + " BPM", width - 102, 0, 50, height, juce::Justification::centredRight, true);
        }

        g.setColour(dimText);
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::plain)));
        g.drawText(e.meta, width - 50, 0, 44, height, juce::Justification::centredRight, true);
    }
}

void SampleBrowserPanel::EntryListModel::listBoxItemDoubleClicked(int row, const juce::MouseEvent&)
{
    if (row < 0 || row >= static_cast<int>(owner.filteredEntries.size()))
        return;
    const auto& e = owner.filteredEntries[static_cast<size_t>(row)];
    if (e.isDirectory)
        owner.navigateTo(e.file);
    else if (owner.onSampleActivated != nullptr)
        owner.onSampleActivated(e.file);
}

void SampleBrowserPanel::EntryListModel::selectedRowsChanged(int lastRowSelected)
{
    if (lastRowSelected >= 0 && lastRowSelected < static_cast<int>(owner.filteredEntries.size()))
    {
        const auto& e = owner.filteredEntries[static_cast<size_t>(lastRowSelected)];
        if (e.isDirectory)
        {
            owner.selectedAudioFile = juce::File();
            owner.bpmLabel.setText("-- BPM", juce::dontSendNotification);
            owner.previewNameLabel.setText("Folder selected", juce::dontSendNotification);
            owner.footerLabel.setText("Folder  |  double-click to open", juce::dontSendNotification);
        }
        else
        {
            owner.selectedAudioFile = e.file;
            owner.updatePreviewBar(e.file);
            owner.requestBpmAnalysis(e.file);
            owner.footerLabel.setText(e.file.getFileExtension().toUpperCase().trimCharactersAtStart(".")
                                      + "  |  " + e.meta + "  |  drag to lane/cell",
                                      juce::dontSendNotification);
        }
    }
}

juce::var SampleBrowserPanel::EntryListModel::getDragSourceDescription(const juce::SparseSet<int>& selectedRows)
{
    if (selectedRows.isEmpty())
        return {};
    const int row = selectedRows[0];
    if (row < 0 || row >= static_cast<int>(owner.filteredEntries.size()))
        return {};
    const auto& e = owner.filteredEntries[static_cast<size_t>(row)];
    if (!e.isDirectory)
        return "fks-sample:" + e.file.getFullPathName();
    return {};
}

void SampleBrowserPanel::EntryListModel::backgroundClicked(const juce::MouseEvent&)
{
    owner.fileList.deselectAllRows();
}

//==============================================================================
void SampleBrowserPanel::DragListBox::mouseDown(const juce::MouseEvent& event)
{
    dragStarted = false;
    juce::ListBox::mouseDown(event);
}

void SampleBrowserPanel::DragListBox::mouseDrag(const juce::MouseEvent& event)
{
    if (!dragStarted && event.getDistanceFromDragStart() > 5)
    {
        const int row = getRowContainingPosition(event.getMouseDownX(), event.getMouseDownY());
        if (row >= 0 && row < static_cast<int>(owner.filteredEntries.size()))
        {
            const auto& e = owner.filteredEntries[static_cast<size_t>(row)];
            if (!e.isDirectory && e.file.existsAsFile())
            {
                dragStarted = true;
                selectRow(row);
                const juce::String desc = "fks-sample:" + e.file.getFullPathName();
                if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
                {
                    constexpr int imgW = 190;
                    constexpr int imgH = 26;
                    juce::Image dragImg(juce::Image::ARGB, imgW, imgH, true);
                    juce::Graphics g(dragImg);
                    const auto box = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(imgW - 1), static_cast<float>(imgH - 1));
                    g.setColour(panelRaised.withAlpha(0.95f));
                    g.fillRoundedRectangle(box, 5.0f);
                    g.setColour(accent);
                    g.drawRoundedRectangle(box, 5.0f, 1.4f);

                    const float wx = 10.0f;
                    const float cy = static_cast<float>(imgH) * 0.5f;
                    g.drawLine(wx, cy - 3.0f, wx, cy + 3.0f, 1.4f);
                    g.drawLine(wx + 3.5f, cy - 6.0f, wx + 3.5f, cy + 6.0f, 1.4f);
                    g.drawLine(wx + 7.0f, cy - 3.5f, wx + 7.0f, cy + 3.5f, 1.4f);

                    g.setColour(textColour);
                    g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
                    g.drawText(e.displayName, 24, 0, imgW - 32, imgH, juce::Justification::centredLeft, true);

                    container->startDragging(desc, this, juce::ScaledImage(dragImg), true);
                }
                else
                {
                    juce::DragAndDropContainer::performExternalDragDropOfFiles({ e.file.getFullPathName() }, false);
                }
                return;
            }
        }
    }
    juce::ListBox::mouseDrag(event);
}

//==============================================================================
SampleBrowserPanel::SampleBrowserPanel(StudioEngine& engineToUse)
    : engine(engineToUse), listModel(*this), fileList(*this)
{
    setLookAndFeel(&localLookAndFeel);

    titleLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    addAndMakeVisible(titleLabel);

    folderBtn.setTooltip("Choose sample browsing directory (synced with Sorter Preferences)");
    folderBtn.onClick = [this] { chooseFolder(); };
    addAndMakeVisible(folderBtn);

    upBtn.setTooltip("Go to parent folder");
    upBtn.onClick = [this]
    {
        if (currentDir.exists())
        {
            const auto parent = currentDir.getParentDirectory();
            if (parent.exists() && parent != currentDir)
                navigateTo(parent);
        }
    };
    addAndMakeVisible(upBtn);

    refreshBtn.setTooltip("Refresh folder contents");
    refreshBtn.onClick = [this] { refreshListing(); };
    addAndMakeVisible(refreshBtn);

    closeBtn.setTooltip("Close Sample Browser");
    closeBtn.onClick = [this]
    {
        if (onClose != nullptr)
            onClose();
    };
    addAndMakeVisible(closeBtn);

    pathLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::plain)));
    pathLabel.setMinimumHorizontalScale(0.75f);
    addAndMakeVisible(pathLabel);

    searchBox.setTextToShowWhenEmpty("Filter samples...", dimText);
    searchBox.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::plain)));
    searchBox.onTextChange = [this] { updateFilteredEntries(); };
    addAndMakeVisible(searchBox);

    fileList.setModel(&listModel);
    fileList.setRowHeight(22);
    fileList.setOutlineThickness(1);
    addAndMakeVisible(fileList);

    previewBtn.setTooltip("Preview selected audio file");
    previewBtn.onClick = [this] { togglePreviewSelected(); };
    addAndMakeVisible(previewBtn);

    bpmLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    bpmLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(bpmLabel);

    previewNameLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::plain)));
    previewNameLabel.setMinimumHorizontalScale(0.75f);
    addAndMakeVisible(previewNameLabel);

    footerLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::plain)));
    footerLabel.setText("Drag audio onto Arranger or SEQ", juce::dontSendNotification);
    addAndMakeVisible(footerLabel);

    applyFksTheme();
    refreshFromSettings();
}

SampleBrowserPanel::~SampleBrowserPanel()
{
    stopTimer();
    engine.getDustyDeck().stopPreview();
    fileList.setModel(nullptr);
    setLookAndFeel(nullptr);
}

void SampleBrowserPanel::applyFksTheme()
{
    const auto onAccentText = accent.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;

    localLookAndFeel.setColour(juce::TextButton::buttonColourId, panelRaised);
    localLookAndFeel.setColour(juce::TextButton::buttonOnColourId, accent);
    localLookAndFeel.setColour(juce::TextButton::textColourOffId, textColour);
    localLookAndFeel.setColour(juce::TextButton::textColourOnId, onAccentText);

    localLookAndFeel.setColour(juce::TextEditor::backgroundColourId, background);
    localLookAndFeel.setColour(juce::TextEditor::textColourId, textColour);
    localLookAndFeel.setColour(juce::TextEditor::outlineColourId, lineColour);
    localLookAndFeel.setColour(juce::TextEditor::focusedOutlineColourId, accent);

    localLookAndFeel.setColour(juce::ListBox::backgroundColourId, background);
    localLookAndFeel.setColour(juce::ListBox::outlineColourId, lineColour);

    titleLabel.setColour(juce::Label::textColourId, textColour);
    pathLabel.setColour(juce::Label::textColourId, dimText);
    footerLabel.setColour(juce::Label::textColourId, dimText);

    for (auto* b : { &folderBtn, &upBtn, &refreshBtn, &closeBtn, &previewBtn })
    {
        b->setColour(juce::TextButton::buttonColourId, panelRaised);
        b->setColour(juce::TextButton::textColourOffId, textColour);
    }
    bpmLabel.setColour(juce::Label::textColourId, accent);
    previewNameLabel.setColour(juce::Label::textColourId, textColour);
    searchBox.setTextToShowWhenEmpty("Filter samples...", dimText);
    searchBox.setColour(juce::TextEditor::backgroundColourId, background);
    searchBox.setColour(juce::TextEditor::textColourId, textColour);
    searchBox.setColour(juce::TextEditor::outlineColourId, lineColour);
    fileList.setColour(juce::ListBox::backgroundColourId, background);
    fileList.setColour(juce::ListBox::outlineColourId, lineColour);
    repaint();
    fileList.repaint();
}

void SampleBrowserPanel::refreshFromSettings()
{
    const auto saved = engine.getSampleBrowseDirectory();
    if (saved.isNotEmpty() && juce::File(saved).isDirectory())
    {
        currentDir = juce::File(saved);
    }
    else if (!currentDir.isDirectory())
    {
        const auto music = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
        currentDir = music.isDirectory() ? music : juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    }
    refreshListing();
}

void SampleBrowserPanel::navigateTo(const juce::File& dir)
{
    if (!dir.isDirectory())
        return;
    currentDir = dir;
    engine.setSampleBrowseDirectory(dir.getFullPathName());
    refreshListing();
}

void SampleBrowserPanel::refreshListing()
{
    allEntries.clear();
    if (currentDir.isDirectory())
    {
        pathLabel.setText(currentDir.getFullPathName(), juce::dontSendNotification);
        pathLabel.setTooltip(currentDir.getFullPathName());

        const auto folders = currentDir.findChildFiles(juce::File::findDirectories | juce::File::ignoreHiddenFiles, false);
        const auto files = currentDir.findChildFiles(juce::File::findFiles | juce::File::ignoreHiddenFiles, false);

        std::vector<Entry> dirList;
        for (const auto& d : folders)
            dirList.push_back(Entry { d, true, d.getFileName(), {} });
        std::sort(dirList.begin(), dirList.end(),
                  [](const Entry& a, const Entry& b) { return a.displayName.compareIgnoreCase(b.displayName) < 0; });

        std::vector<Entry> audioList;
        for (const auto& f : files)
        {
            if (isAudioFile(f))
                audioList.push_back(Entry { f, false, f.getFileName(), formatSize(f.getSize()) });
        }
        std::sort(audioList.begin(), audioList.end(),
                  [](const Entry& a, const Entry& b) { return a.displayName.compareIgnoreCase(b.displayName) < 0; });

        allEntries.reserve(dirList.size() + audioList.size());
        for (auto& e : dirList)
            allEntries.push_back(std::move(e));
        for (auto& e : audioList)
            allEntries.push_back(std::move(e));
    }
    else
    {
        pathLabel.setText("No folder selected (click DIR)", juce::dontSendNotification);
    }
    updateFilteredEntries();
}

void SampleBrowserPanel::updateFilteredEntries()
{
    filteredEntries.clear();
    const auto q = searchBox.getText().trim().toLowerCase();
    for (const auto& e : allEntries)
    {
        if (q.isEmpty() || e.displayName.toLowerCase().contains(q))
            filteredEntries.push_back(e);
    }
    fileList.updateContent();
    fileList.repaint();
    footerLabel.setText(juce::String(static_cast<int>(filteredEntries.size())) + " item(s)  |  drag to lane/cell",
                        juce::dontSendNotification);
}

void SampleBrowserPanel::updatePreviewBar(const juce::File& file)
{
    if (!file.existsAsFile())
    {
        bpmLabel.setText("-- BPM", juce::dontSendNotification);
        previewNameLabel.setText("Select a track", juce::dontSendNotification);
        return;
    }
    const auto path = file.getFullPathName();
    previewNameLabel.setText(file.getFileNameWithoutExtension(), juce::dontSendNotification);
    const auto it = bpmCache.find(path);
    if (it != bpmCache.end() && it->second > 0.0)
        bpmLabel.setText(juce::String(it->second, 1) + " BPM", juce::dontSendNotification);
    else
        bpmLabel.setText("... BPM", juce::dontSendNotification);
}

void SampleBrowserPanel::requestBpmAnalysis(const juce::File& file)
{
    if (!file.existsAsFile())
        return;
    const auto path = file.getFullPathName();
    if (bpmCache.find(path) != bpmCache.end() || bpmInFlight[path])
        return;

    bpmInFlight[path] = true;
    juce::Component::SafePointer<SampleBrowserPanel> safe(this);
    juce::Thread::launch([safe, file, path]()
    {
        const double bpm = DustyDeckEngine::analyzeFileBpm(file);
        juce::MessageManager::callAsync([safe, path, bpm]()
        {
            if (safe == nullptr)
                return;
            safe->bpmInFlight.erase(path);
            if (bpm > 0.0)
                safe->bpmCache[path] = bpm;
            if (safe->selectedAudioFile.getFullPathName() == path)
            {
                safe->bpmLabel.setText(bpm > 0.0 ? (juce::String(bpm, 1) + " BPM") : "-- BPM",
                                       juce::dontSendNotification);
            }
            safe->fileList.repaint();
        });
    });
}

void SampleBrowserPanel::togglePreviewSelected()
{
    auto& dj = engine.getDustyDeck();
    const bool playing = dj.isPreviewPlaying();
    const auto selPath = selectedAudioFile.getFullPathName();
    if (playing && (selPath.isEmpty() || dj.getPreviewFilePath() == selPath))
    {
        dj.stopPreview();
        stopTimer();
        previewBtn.setButtonText("PLAY");
        previewBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        previewBtn.setColour(juce::TextButton::textColourOffId, textColour);
        return;
    }

    if (!selectedAudioFile.existsAsFile())
        return;

    double detectedBpm = 0.0;
    juce::String err;
    if (dj.startPreview(selectedAudioFile, detectedBpm, err))
    {
        if (detectedBpm > 0.0)
        {
            bpmCache[selPath] = detectedBpm;
            bpmLabel.setText(juce::String(detectedBpm, 1) + " BPM", juce::dontSendNotification);
            fileList.repaint();
        }
        const auto onAcc = accent.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;
        previewBtn.setButtonText("STOP");
        previewBtn.setColour(juce::TextButton::buttonColourId, accent);
        previewBtn.setColour(juce::TextButton::textColourOffId, onAcc);
        previewNameLabel.setText(selectedAudioFile.getFileNameWithoutExtension(), juce::dontSendNotification);
        startTimerHz(10);
    }
    else
    {
        previewNameLabel.setText("Preview failed: " + err, juce::dontSendNotification);
    }
}

void SampleBrowserPanel::timerCallback()
{
    if (!engine.getDustyDeck().isPreviewPlaying())
    {
        stopTimer();
        previewBtn.setButtonText("PLAY");
        previewBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        previewBtn.setColour(juce::TextButton::textColourOffId, textColour);
    }
}

void SampleBrowserPanel::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser>("Choose Sample Directory", currentDir);
    juce::Component::SafePointer<SampleBrowserPanel> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                         [safe](const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;
        const auto dir = fc.getResult();
        if (dir.isDirectory())
            safe->navigateTo(dir);
    });
}

void SampleBrowserPanel::paint(juce::Graphics& g)
{
    g.fillAll(panel);
    g.setColour(lineColour);
    g.drawVerticalLine(0, 0.0f, static_cast<float>(getHeight()));
    g.drawHorizontalLine(33, 0.0f, static_cast<float>(getWidth()));
    g.drawHorizontalLine(getHeight() - 55, 0.0f, static_cast<float>(getWidth()));
    g.drawHorizontalLine(getHeight() - 23, 0.0f, static_cast<float>(getWidth()));
}

void SampleBrowserPanel::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop(34).reduced(6, 5);
    closeBtn.setBounds(top.removeFromRight(24));
    top.removeFromRight(3);
    refreshBtn.setBounds(top.removeFromRight(24));
    top.removeFromRight(3);
    upBtn.setBounds(top.removeFromRight(28));
    top.removeFromRight(3);
    folderBtn.setBounds(top.removeFromRight(34));
    top.removeFromRight(4);
    titleLabel.setBounds(top);

    auto footer = area.removeFromBottom(23).reduced(6, 2);
    footerLabel.setBounds(footer);

    auto previewBar = area.removeFromBottom(32).reduced(6, 4);
    previewBtn.setBounds(previewBar.removeFromLeft(46));
    previewBar.removeFromLeft(6);
    bpmLabel.setBounds(previewBar.removeFromRight(68));
    previewBar.removeFromRight(4);
    previewNameLabel.setBounds(previewBar);

    area = area.reduced(6, 4);
    pathLabel.setBounds(area.removeFromTop(16));
    area.removeFromTop(4);
    searchBox.setBounds(area.removeFromTop(22));
    area.removeFromTop(6);
    fileList.setBounds(area);
}
} // namespace studio
