#include "BakeView.h"
#include <cmath>
#include <map>

namespace studio
{
namespace
{
juce::String laneTypeBadge(LaneType type)
{
    switch (type)
    {
        case LaneType::tracker: return "TRK";
        case LaneType::audio:   return "AUD";
        case LaneType::midi:    return "MID";
        case LaneType::vst:     return "VST";
    }
    return "LAN";
}
} // namespace

BakeView::BakeView(StudioEngine& engineIn)
    : engine(engineIn)
{
    titleLabel.setText("BAKE - EXPORT ARRANGEMENT", juce::dontSendNotification);
    titleLabel.setFont(juce::Font(juce::FontOptions(16.0f, juce::Font::bold)));
    addAndMakeVisible(titleLabel);

    subtitleLabel.setText("Renders the full arrangement to one file, or exports individual/selected lanes as stems. MP3 is not offered.",
                          juce::dontSendNotification);
    subtitleLabel.setFont(juce::Font(juce::FontOptions(11.5f)));
    addAndMakeVisible(subtitleLabel);

    // Export mode
    scopeLabel.setText("EXPORT MODE", juce::dontSendNotification);
    scopeLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    addAndMakeVisible(scopeLabel);

    scopeBox.addItem("Full Arrangement (single file)", 1);
    scopeBox.addItem("All Individual Lanes (stems)",   2);
    scopeBox.addItem("Selected Lanes (stems)",         3);
    scopeBox.setSelectedId(1, juce::dontSendNotification);
    scopeBox.onChange = [this] { updateExportModeState(); updateSummary(); };
    addAndMakeVisible(scopeBox);

    // Format picker (no MP3)
    formatLabel.setText("FORMAT", juce::dontSendNotification);
    formatLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    addAndMakeVisible(formatLabel);

    formatBox.addItem("WAV 16-bit (dithered)",    1);
    formatBox.addItem("WAV 24-bit",               2);
    formatBox.addItem("WAV 32-bit float",         3);
    formatBox.addItem("AIFF 16-bit (dithered)",   4);
    formatBox.addItem("AIFF 24-bit",              5);
    formatBox.addItem("FLAC 16-bit (dithered)",   6);
    formatBox.addItem("FLAC 24-bit",              7);
    formatBox.addItem("Ogg Vorbis (64-500 kbps)", 8);
    formatBox.setSelectedId(2, juce::dontSendNotification);
    formatBox.onChange = [this] { updateFormatState(); updateSummary(); };
    addAndMakeVisible(formatBox);

    oggBitrateLabel.setText("OGG BITRATE", juce::dontSendNotification);
    oggBitrateLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    addAndMakeVisible(oggBitrateLabel);

    oggBitrateSlider.setRange(64.0, 500.0, 8.0);
    oggBitrateSlider.setValue(192.0, juce::dontSendNotification);
    oggBitrateSlider.setTextValueSuffix(" kbps");
    oggBitrateSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 78, 24);
    oggBitrateSlider.onValueChange = [this] { updateSummary(); };
    addAndMakeVisible(oggBitrateSlider);

    // Sample rate
    rateLabel.setText("SAMPLE RATE", juce::dontSendNotification);
    rateLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    addAndMakeVisible(rateLabel);

    rateBox.addItem("44100 Hz", 1);
    rateBox.addItem("48000 Hz", 2);
    rateBox.addItem("88200 Hz", 3);
    rateBox.addItem("96000 Hz", 4);
    rateBox.setSelectedId(2, juce::dontSendNotification);
    addAndMakeVisible(rateBox);

    // Tail after last clip
    tailLabel.setText("TAIL AFTER LAST CELL", juce::dontSendNotification);
    tailLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    addAndMakeVisible(tailLabel);

    tailSlider.setRange(0.0, 16.0, 0.25);
    tailSlider.setValue(2.0, juce::dontSendNotification);
    tailSlider.setTextValueSuffix(" s");
    tailSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 68, 24);
    tailSlider.onValueChange = [this] { updateSummary(); };
    addAndMakeVisible(tailSlider);

    // Loudness preset (ITU-R BS.1770-4 / EBU R128)
    loudnessLabel.setText("LOUDNESS TARGET", juce::dontSendNotification);
    loudnessLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    addAndMakeVisible(loudnessLabel);

    loudnessBox.addItem("Streaming  (-14 LUFS)",      1);
    loudnessBox.addItem("Podcast  (-16 LUFS)",        2);
    loudnessBox.addItem("Club  (-9 LUFS)",            3);
    loudnessBox.addItem("Live broadcast  (-23 LUFS)", 4);
    loudnessBox.addItem("Raw  (no loudness change)",  5);
    loudnessBox.setSelectedId(1, juce::dontSendNotification);
    loudnessBox.onChange = [this] { updateFormatState(); updateSummary(); };
    addAndMakeVisible(loudnessBox);

    loudnessHintLabel.setText("Integrated loudness (ITU-R BS.1770-4 / EBU R128) with gain + look-ahead peak limiter (< -1 dBFS).",
                              juce::dontSendNotification);
    loudnessHintLabel.setFont(juce::Font(juce::FontOptions(10.5f)));
    addAndMakeVisible(loudnessHintLabel);

    masterFxBtn.setToggleState(true, juce::dontSendNotification);
    addAndMakeVisible(masterFxBtn);

    // Lanes list
    lanesHeaderLabel.setText("LANES", juce::dontSendNotification);
    lanesHeaderLabel.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    addAndMakeVisible(lanesHeaderLabel);

    selectAllLanesBtn.onClick = [this]
    {
        for (auto& entry : laneEntries)
            if (entry.toggle != nullptr)
                entry.toggle->setToggleState(true, juce::dontSendNotification);
        updateSummary();
    };
    addAndMakeVisible(selectAllLanesBtn);

    selectNoneLanesBtn.onClick = [this]
    {
        for (auto& entry : laneEntries)
            if (entry.toggle != nullptr)
                entry.toggle->setToggleState(false, juce::dontSendNotification);
        updateSummary();
    };
    addAndMakeVisible(selectNoneLanesBtn);

    laneListViewport.setViewedComponent(&laneListContent, false);
    laneListViewport.setScrollBarsShown(true, false);
    addAndMakeVisible(laneListViewport);

    lanesEmptyLabel.setText("No lanes available.", juce::dontSendNotification);
    lanesEmptyLabel.setFont(juce::Font(juce::FontOptions(11.0f)));
    lanesEmptyLabel.setJustificationType(juce::Justification::centred);
    laneListContent.addAndMakeVisible(lanesEmptyLabel);

    // Tags
    tagsHeaderLabel.setText("METADATA TAGS", juce::dontSendNotification);
    tagsHeaderLabel.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    addAndMakeVisible(tagsHeaderLabel);

    tagsNoteLabel.setText("Written to WAV, FLAC, and Ogg Vorbis. AIFF holds no tags here.",
                          juce::dontSendNotification);
    tagsNoteLabel.setFont(juce::Font(juce::FontOptions(10.5f)));
    addAndMakeVisible(tagsNoteLabel);

    auto setupTag = [this](juce::Label& lbl, const juce::String& name, juce::TextEditor& edit)
    {
        lbl.setText(name, juce::dontSendNotification);
        lbl.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        addAndMakeVisible(lbl);

        edit.setMultiLine(false);
        edit.setReturnKeyStartsNewLine(false);
        edit.setTextToShowWhenEmpty(name.toLowerCase(), juce::Colours::grey);
        addAndMakeVisible(edit);
    };

    setupTag(titleTagLabel,   "TITLE",   titleTagEdit);
    setupTag(artistTagLabel,  "ARTIST",  artistTagEdit);
    setupTag(albumTagLabel,   "ALBUM",   albumTagEdit);
    setupTag(genreTagLabel,   "GENRE",   genreTagEdit);
    setupTag(yearTagLabel,    "YEAR",    yearTagEdit);
    setupTag(commentTagLabel, "COMMENT", commentTagEdit);

    summaryLabel.setFont(juce::Font(juce::FontOptions(11.5f)));
    addAndMakeVisible(summaryLabel);

    exportBtn.onClick = [this] { startExport(); };
    addAndMakeVisible(exportBtn);

    statusLabel.setText("Ready.", juce::dontSendNotification);
    statusLabel.setFont(juce::Font(juce::FontOptions(11.5f)));
    addAndMakeVisible(statusLabel);

    rebuildLaneList();
    updateFormatState();
    updateExportModeState();
    refreshInfo();
}

BakeView::ExportMode BakeView::selectedExportMode() const
{
    switch (scopeBox.getSelectedId())
    {
        case 2:  return ExportMode::allLanes;
        case 3:  return ExportMode::selectedLanes;
        default: return ExportMode::fullArrangement;
    }
}

BakeFormat BakeView::selectedFormat() const
{
    switch (formatBox.getSelectedId())
    {
        case 1:  return BakeFormat::wav16;
        case 2:  return BakeFormat::wav24;
        case 3:  return BakeFormat::wav32f;
        case 4:  return BakeFormat::aiff16;
        case 5:  return BakeFormat::aiff24;
        case 6:  return BakeFormat::flac16;
        case 7:  return BakeFormat::flac24;
        case 8:  return BakeFormat::ogg;
        default: return BakeFormat::wav24;
    }
}

loudness::Preset BakeView::selectedLoudness() const
{
    switch (loudnessBox.getSelectedId())
    {
        case 1:  return loudness::Preset::streaming;
        case 2:  return loudness::Preset::podcast;
        case 3:  return loudness::Preset::club;
        case 4:  return loudness::Preset::liveBroadcast;
        case 5:  return loudness::Preset::raw;
        default: return loudness::Preset::streaming;
    }
}

juce::String BakeView::selectedExtension() const
{
    switch (selectedFormat())
    {
        case BakeFormat::wav16:
        case BakeFormat::wav24:
        case BakeFormat::wav32f: return ".wav";
        case BakeFormat::aiff16:
        case BakeFormat::aiff24: return ".aiff";
        case BakeFormat::flac16:
        case BakeFormat::flac24: return ".flac";
        case BakeFormat::ogg:    return ".ogg";
    }
    return ".wav";
}

std::vector<int> BakeView::selectedLaneIndices() const
{
    std::vector<int> out;
    const auto mode = selectedExportMode();
    if (mode == ExportMode::allLanes)
    {
        const int numLanes = engine.getNumLanes();
        out.reserve(static_cast<size_t>(numLanes));
        for (int i = 0; i < numLanes; ++i)
            if (engine.getLane(i) != nullptr)
                out.push_back(i);
        return out;
    }

    for (const auto& entry : laneEntries)
    {
        if (entry.laneIndex >= 0 && entry.toggle != nullptr && entry.toggle->getToggleState())
            out.push_back(entry.laneIndex);
    }
    return out;
}

void BakeView::rebuildLaneList()
{
    std::map<int, bool> prevStates;
    for (const auto& entry : laneEntries)
        if (entry.toggle != nullptr)
            prevStates[entry.laneIndex] = entry.toggle->getToggleState();

    laneEntries.clear();
    laneListContent.removeAllChildren();
    laneListContent.addAndMakeVisible(lanesEmptyLabel);

    const int numLanes = engine.getNumLanes();
    for (int i = 0; i < numLanes; ++i)
    {
        auto* lane = engine.getLane(i);
        if (lane == nullptr)
            continue;

        LaneEntry entry;
        entry.laneIndex = i;
        entry.toggle = std::make_unique<juce::ToggleButton>();

        const juce::String name = lane->name.trim().isNotEmpty()
            ? lane->name.trim()
            : ("Lane " + juce::String(i + 1));
        const juce::String label = juce::String(i + 1).paddedLeft('0', 2)
            + " [" + laneTypeBadge(lane->type) + "] " + name;
        entry.toggle->setButtonText(label);

        auto it = prevStates.find(i);
        const bool checked = (it != prevStates.end()) ? it->second : true;
        entry.toggle->setToggleState(checked, juce::dontSendNotification);
        entry.toggle->setColour(juce::ToggleButton::textColourId, textColour);
        entry.toggle->setColour(juce::ToggleButton::tickColourId, accentColour);
        entry.toggle->onClick = [this] { updateSummary(); };

        laneListContent.addAndMakeVisible(*entry.toggle);
        laneEntries.push_back(std::move(entry));
    }

    lanesEmptyLabel.setVisible(laneEntries.empty());
    updateExportModeState();
    layoutLaneList();
}

void BakeView::layoutLaneList()
{
    const int rowH = 26;
    const int pad = 6;
    const int viewW = juce::jmax(120, laneListViewport.getWidth() - (laneListViewport.isVerticalScrollBarShown() ? 14 : 2));
    const int contentH = laneEntries.empty()
        ? juce::jmax(80, laneListViewport.getHeight())
        : (pad * 2 + static_cast<int>(laneEntries.size()) * rowH);

    laneListContent.setSize(viewW, contentH);
    if (laneEntries.empty())
    {
        lanesEmptyLabel.setBounds(laneListContent.getLocalBounds().reduced(8));
        return;
    }

    int y = pad;
    for (auto& entry : laneEntries)
    {
        if (entry.toggle != nullptr)
            entry.toggle->setBounds(pad, y, juce::jmax(60, viewW - pad * 2), rowH - 2);
        y += rowH;
    }
}

void BakeView::updateFormatState()
{
    const auto fmt = selectedFormat();
    const bool isOgg = (fmt == BakeFormat::ogg);
    const bool isAiff = (fmt == BakeFormat::aiff16 || fmt == BakeFormat::aiff24);

    oggBitrateLabel.setEnabled(isOgg);
    oggBitrateSlider.setEnabled(isOgg);
    oggBitrateLabel.setAlpha(isOgg ? 1.0f : 0.4f);
    oggBitrateSlider.setAlpha(isOgg ? 1.0f : 0.4f);

    for (auto* e : { &titleTagEdit, &artistTagEdit, &albumTagEdit, &genreTagEdit, &yearTagEdit, &commentTagEdit })
    {
        e->setEnabled(!isAiff);
        e->setAlpha(isAiff ? 0.4f : 1.0f);
    }
    for (auto* l : { &titleTagLabel, &artistTagLabel, &albumTagLabel, &genreTagLabel, &yearTagLabel, &commentTagLabel })
        l->setAlpha(isAiff ? 0.45f : 1.0f);

    tagsNoteLabel.setText(isAiff
        ? "AIFF holds no metadata tags in this exporter."
        : "Written to WAV, FLAC, and Ogg Vorbis. AIFF holds no tags here.",
        juce::dontSendNotification);

    const bool raw = (selectedLoudness() == loudness::Preset::raw);
    loudnessHintLabel.setText(raw
        ? "No loudness scaling or limiting will be applied."
        : "Integrated loudness (ITU-R BS.1770-4 / EBU R128) with gain + look-ahead peak limiter (< -1 dBFS).",
        juce::dontSendNotification);
}

void BakeView::updateExportModeState()
{
    const auto mode = selectedExportMode();
    const bool isSelected = (mode == ExportMode::selectedLanes);
    const bool isAll = (mode == ExportMode::allLanes);
    const bool isFull = (mode == ExportMode::fullArrangement);

    lanesHeaderLabel.setAlpha(isFull ? 0.45f : 1.0f);
    laneListViewport.setAlpha(isFull ? 0.4f : (isAll ? 0.8f : 1.0f));
    selectAllLanesBtn.setEnabled(isSelected);
    selectNoneLanesBtn.setEnabled(isSelected);
    selectAllLanesBtn.setAlpha(isSelected ? 1.0f : 0.4f);
    selectNoneLanesBtn.setAlpha(isSelected ? 1.0f : 0.4f);

    for (auto& entry : laneEntries)
    {
        if (entry.toggle != nullptr)
        {
            if (isAll)
                entry.toggle->setToggleState(true, juce::dontSendNotification);
            entry.toggle->setEnabled(isSelected);
        }
    }

    if (isAll)
        exportBtn.setButtonText("EXPORT ALL LANES");
    else if (isSelected)
        exportBtn.setButtonText("EXPORT SELECTED");
    else
        exportBtn.setButtonText("EXPORT");
}

void BakeView::refreshInfo()
{
    rebuildLaneList();
    updateSummary();
}

void BakeView::updateSummary()
{
    const double endBeat = engine.getArrangementEndBeat();
    const double bpm = juce::jlimit(20.0, 300.0, engine.getTempo());
    const double tail = tailSlider.getValue();
    const double clipSec = endBeat * (60.0 / bpm);
    const double totalSec = endBeat > 0.0 ? (clipSec + tail) : 0.0;

    const auto fmt = selectedFormat();
    const bool is16Bit = (fmt == BakeFormat::wav16 || fmt == BakeFormat::aiff16 || fmt == BakeFormat::flac16);
    const auto mode = selectedExportMode();

    if (endBeat <= 0.0)
    {
        summaryLabel.setText("Arrangement is empty - add cells on the Arranger page before exporting.",
                             juce::dontSendNotification);
        return;
    }

    const int bars = static_cast<int>(std::ceil(endBeat / engine.getBeatsPerBar()));
    juce::String text;
    if (mode != ExportMode::fullArrangement)
    {
        const int count = static_cast<int>(selectedLaneIndices().size());
        text = juce::String(count) + " lane(s)  |  ";
    }

    text += "Arrangement: " + juce::String(bars) + " bar(s) ("
          + juce::String(clipSec, 1) + " s) + "
          + juce::String(tail, 1) + " s tail = "
          + juce::String(totalSec, 1) + " s  |  ";
    text += is16Bit ? "16-bit TPDF dither ON" : "Dither OFF";
    summaryLabel.setText(text, juce::dontSendNotification);
}

void BakeView::startExport()
{
    if (engine.getArrangementEndBeat() <= 0.0)
    {
        statusLabel.setText("Nothing to export - arrangement has no cells.", juce::dontSendNotification);
        return;
    }

    const auto mode = selectedExportMode();
    const juce::String ext = selectedExtension();

    auto populateOptions = [](BakeView* view) -> BakeOptions
    {
        BakeOptions opts;
        opts.format = view->selectedFormat();
        opts.oggBitrateKbps = static_cast<int>(std::llround(view->oggBitrateSlider.getValue()));
        switch (view->rateBox.getSelectedId())
        {
            case 1:  opts.sampleRate = 44100.0; break;
            case 2:  opts.sampleRate = 48000.0; break;
            case 3:  opts.sampleRate = 88200.0; break;
            case 4:  opts.sampleRate = 96000.0; break;
            default: opts.sampleRate = 48000.0; break;
        }
        opts.tailSeconds = view->tailSlider.getValue();
        opts.loudnessPreset = view->selectedLoudness();
        opts.includeMasterFx = view->masterFxBtn.getToggleState();
        opts.title   = view->titleTagEdit.getText().trim();
        opts.artist  = view->artistTagEdit.getText().trim();
        opts.album   = view->albumTagEdit.getText().trim();
        opts.genre   = view->genreTagEdit.getText().trim();
        opts.year    = view->yearTagEdit.getText().trim();
        opts.comment = view->commentTagEdit.getText().trim();
        return opts;
    };

    if (mode != ExportMode::fullArrangement)
    {
        const auto indices = selectedLaneIndices();
        if (indices.empty())
        {
            statusLabel.setText("Select at least one lane to export.", juce::dontSendNotification);
            return;
        }

        const juce::String dialogTitle = (mode == ExportMode::allLanes)
            ? ("Export All Lanes to Folder (" + ext.toUpperCase() + ")")
            : ("Export Selected Lanes to Folder (" + ext.toUpperCase() + ")");

        fileChooser = std::make_unique<juce::FileChooser>(
            dialogTitle,
            juce::File::getSpecialLocation(juce::File::userDesktopDirectory));

        juce::Component::SafePointer<BakeView> safe(this);
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode
                                     | juce::FileBrowserComponent::canSelectDirectories,
                                 [safe, indices, populateOptions](const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;

            const auto folder = fc.getResult();
            if (folder == juce::File())
                return;

            const auto opts = populateOptions(safe.getComponent());
            const juce::String prefix = opts.title;

            safe->statusLabel.setText("Rendering " + juce::String(static_cast<int>(indices.size())) + " lane(s)...",
                                      juce::dontSendNotification);
            safe->exportBtn.setEnabled(false);

            const auto res = safe->engine.bakeLanes(indices, opts, folder, prefix);
            safe->exportBtn.setEnabled(true);

            if (!res.ok)
            {
                safe->statusLabel.setText("Export failed: " + res.error, juce::dontSendNotification);
                return;
            }

            safe->statusLabel.setText(
                "Exported " + juce::String(res.exportedCount) + " lane(s) to "
                + folder.getFileName()
                + "  |  " + juce::String(res.durationSeconds, 2) + " s each",
                juce::dontSendNotification);
        });
        return;
    }

    const juce::String pattern = "*" + ext;

    fileChooser = std::make_unique<juce::FileChooser>(
        "Export Arrangement (" + ext.toUpperCase() + ")",
        juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile("mix" + ext),
        pattern);

    juce::Component::SafePointer<BakeView> safe(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                             [safe, ext, populateOptions](const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;

        auto target = fc.getResult();
        if (target == juce::File())
            return;
        if (!target.hasFileExtension(ext))
            target = target.withFileExtension(ext);

        const auto opts = populateOptions(safe.getComponent());

        safe->statusLabel.setText("Rendering...", juce::dontSendNotification);
        safe->exportBtn.setEnabled(false);

        const auto res = safe->engine.bakeArrangement(opts, target);
        safe->exportBtn.setEnabled(true);

        if (!res.ok)
        {
            safe->statusLabel.setText("Export failed: " + res.error, juce::dontSendNotification);
            return;
        }

        const juce::String lufsText = std::isfinite(res.measuredLufs)
            ? juce::String(res.measuredLufs, 2) + " LUFS"
            : "-inf LUFS";
        const juce::String peakText = std::isfinite(res.peakDbfs)
            ? juce::String(res.peakDbfs, 2) + " dBFS"
            : "-inf dBFS";

        safe->statusLabel.setText(
            "Exported " + target.getFileName()
            + "  |  " + juce::String(res.durationSeconds, 2) + " s"
            + "  |  " + lufsText
            + "  |  Peak " + peakText,
            juce::dontSendNotification);
    });
}

void BakeView::setThemeColours(juce::Colour bg, juce::Colour pnl, juce::Colour raised,
                               juce::Colour acc, juce::Colour txt, juce::Colour dim,
                               juce::Colour line)
{
    bgColour = bg;
    panelColour = pnl;
    raisedColour = raised;
    accentColour = acc;
    textColour = txt;
    dimColour = dim;
    lineColour = line;

    titleLabel.setColour(juce::Label::textColourId, accentColour);
    subtitleLabel.setColour(juce::Label::textColourId, dimColour);
    lanesHeaderLabel.setColour(juce::Label::textColourId, accentColour);
    lanesEmptyLabel.setColour(juce::Label::textColourId, dimColour);
    tagsHeaderLabel.setColour(juce::Label::textColourId, accentColour);
    tagsNoteLabel.setColour(juce::Label::textColourId, dimColour);
    loudnessHintLabel.setColour(juce::Label::textColourId, dimColour);
    summaryLabel.setColour(juce::Label::textColourId, textColour);
    statusLabel.setColour(juce::Label::textColourId, accentColour);

    for (auto* l : { &scopeLabel, &formatLabel, &oggBitrateLabel, &rateLabel, &tailLabel, &loudnessLabel,
                     &titleTagLabel, &artistTagLabel, &albumTagLabel, &genreTagLabel, &yearTagLabel, &commentTagLabel })
        l->setColour(juce::Label::textColourId, textColour);

    for (auto* b : { &scopeBox, &formatBox, &rateBox, &loudnessBox })
    {
        b->setColour(juce::ComboBox::backgroundColourId, raisedColour);
        b->setColour(juce::ComboBox::textColourId, textColour);
        b->setColour(juce::ComboBox::outlineColourId, lineColour);
        b->setColour(juce::ComboBox::arrowColourId, accentColour);
    }

    for (auto* s : { &oggBitrateSlider, &tailSlider })
    {
        s->setColour(juce::Slider::trackColourId, accentColour);
        s->setColour(juce::Slider::thumbColourId, textColour);
        s->setColour(juce::Slider::backgroundColourId, raisedColour);
        s->setColour(juce::Slider::textBoxTextColourId, textColour);
        s->setColour(juce::Slider::textBoxBackgroundColourId, raisedColour);
        s->setColour(juce::Slider::textBoxOutlineColourId, lineColour);
    }

    masterFxBtn.setColour(juce::ToggleButton::textColourId, textColour);
    masterFxBtn.setColour(juce::ToggleButton::tickColourId, accentColour);

    for (auto* btn : { &selectAllLanesBtn, &selectNoneLanesBtn })
    {
        btn->setColour(juce::TextButton::buttonColourId, raisedColour);
        btn->setColour(juce::TextButton::textColourOffId, textColour);
    }

    for (auto& entry : laneEntries)
    {
        if (entry.toggle != nullptr)
        {
            entry.toggle->setColour(juce::ToggleButton::textColourId, textColour);
            entry.toggle->setColour(juce::ToggleButton::tickColourId, accentColour);
        }
    }

    for (auto* e : { &titleTagEdit, &artistTagEdit, &albumTagEdit, &genreTagEdit, &yearTagEdit, &commentTagEdit })
    {
        e->setColour(juce::TextEditor::backgroundColourId, raisedColour);
        e->setColour(juce::TextEditor::textColourId, textColour);
        e->setColour(juce::TextEditor::outlineColourId, lineColour);
        e->setColour(juce::TextEditor::focusedOutlineColourId, accentColour);
    }

    exportBtn.setColour(juce::TextButton::buttonColourId, accentColour.darker(0.35f));
    exportBtn.setColour(juce::TextButton::textColourOffId, textColour);

    repaint();
}

void BakeView::paint(juce::Graphics& g)
{
    g.fillAll(bgColour);

    auto area = getLocalBounds().reduced(24);
    const int cardWidth = juce::jmin(1120, area.getWidth());
    auto card = area.withSizeKeepingCentre(cardWidth, juce::jmin(660, area.getHeight()));

    g.setColour(panelColour);
    g.fillRoundedRectangle(card.toFloat(), 6.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(card.toFloat(), 6.0f, 1.0f);

    // Subtle framed box behind the scrollable lanes checklist
    const auto vpBounds = laneListViewport.getBounds().toFloat();
    if (!vpBounds.isEmpty())
    {
        g.setColour(raisedColour);
        g.fillRoundedRectangle(vpBounds, 4.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(vpBounds, 4.0f, 1.0f);
    }
}

void BakeView::resized()
{
    auto area = getLocalBounds().reduced(24);
    const int cardWidth = juce::jmin(1120, area.getWidth());
    auto card = area.withSizeKeepingCentre(cardWidth, juce::jmin(660, area.getHeight())).reduced(26, 22);

    titleLabel.setBounds(card.removeFromTop(24));
    subtitleLabel.setBounds(card.removeFromTop(18));
    card.removeFromTop(16);

    // Three-column layout: left = export mode & render settings, middle = lane list, right = metadata tags
    auto body = card;
    auto bottom = body.removeFromBottom(82);
    body.removeFromBottom(16);

    const int gap = 24;
    const int colW = (body.getWidth() - gap * 2) / 3;
    auto left = body.removeFromLeft(colW);
    body.removeFromLeft(gap);
    auto middle = body.removeFromLeft(colW);
    body.removeFromLeft(gap);
    auto right = body;

    // Left column: Export mode, Format, Ogg bitrate, Sample rate, Tail, Loudness, Master FX
    scopeLabel.setBounds(left.removeFromTop(16));
    scopeBox.setBounds(left.removeFromTop(28));
    left.removeFromTop(12);

    formatLabel.setBounds(left.removeFromTop(16));
    formatBox.setBounds(left.removeFromTop(28));
    left.removeFromTop(12);

    oggBitrateLabel.setBounds(left.removeFromTop(16));
    oggBitrateSlider.setBounds(left.removeFromTop(26));
    left.removeFromTop(12);

    rateLabel.setBounds(left.removeFromTop(16));
    rateBox.setBounds(left.removeFromTop(28));
    left.removeFromTop(12);

    tailLabel.setBounds(left.removeFromTop(16));
    tailSlider.setBounds(left.removeFromTop(26));
    left.removeFromTop(12);

    loudnessLabel.setBounds(left.removeFromTop(16));
    loudnessBox.setBounds(left.removeFromTop(28));
    loudnessHintLabel.setBounds(left.removeFromTop(32));
    left.removeFromTop(8);

    masterFxBtn.setBounds(left.removeFromTop(24));

    // Middle column: Lanes list with ALL / NONE quick buttons
    auto lanesTopRow = middle.removeFromTop(22);
    selectNoneLanesBtn.setBounds(lanesTopRow.removeFromRight(52));
    lanesTopRow.removeFromRight(6);
    selectAllLanesBtn.setBounds(lanesTopRow.removeFromRight(46));
    lanesHeaderLabel.setBounds(lanesTopRow);
    middle.removeFromTop(8);
    laneListViewport.setBounds(middle);
    layoutLaneList();

    // Right column: Metadata tags
    tagsHeaderLabel.setBounds(right.removeFromTop(18));
    tagsNoteLabel.setBounds(right.removeFromTop(18));
    right.removeFromTop(10);

    auto layoutTag = [&right](juce::Label& lbl, juce::TextEditor& edit)
    {
        lbl.setBounds(right.removeFromTop(15));
        edit.setBounds(right.removeFromTop(26));
        right.removeFromTop(9);
    };

    layoutTag(titleTagLabel,   titleTagEdit);
    layoutTag(artistTagLabel,  artistTagEdit);
    layoutTag(albumTagLabel,   albumTagEdit);
    layoutTag(genreTagLabel,   genreTagEdit);
    layoutTag(yearTagLabel,    yearTagEdit);
    layoutTag(commentTagLabel, commentTagEdit);

    // Bottom export row
    summaryLabel.setBounds(bottom.removeFromTop(22));
    bottom.removeFromTop(8);
    auto actionRow = bottom.removeFromTop(36);
    exportBtn.setBounds(actionRow.removeFromLeft(180));
    actionRow.removeFromLeft(16);
    statusLabel.setBounds(actionRow);
}
} // namespace studio
