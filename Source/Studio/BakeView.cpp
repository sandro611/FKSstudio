#include "BakeView.h"
#include <cmath>

namespace studio
{
BakeView::BakeView(StudioEngine& engineIn)
    : engine(engineIn)
{
    titleLabel.setText("BAKE - EXPORT ARRANGEMENT", juce::dontSendNotification);
    titleLabel.setFont(juce::Font(juce::FontOptions(16.0f, juce::Font::bold)));
    addAndMakeVisible(titleLabel);

    subtitleLabel.setText("Renders the whole arrangement to one file. MP3 is not offered (no encoder in this build).",
                          juce::dontSendNotification);
    subtitleLabel.setFont(juce::Font(juce::FontOptions(11.5f)));
    addAndMakeVisible(subtitleLabel);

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
    formatBox.onChange = [this] { updateFormatState(); refreshInfo(); };
    addAndMakeVisible(formatBox);

    oggBitrateLabel.setText("OGG BITRATE", juce::dontSendNotification);
    oggBitrateLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    addAndMakeVisible(oggBitrateLabel);

    oggBitrateSlider.setRange(64.0, 500.0, 8.0);
    oggBitrateSlider.setValue(192.0, juce::dontSendNotification);
    oggBitrateSlider.setTextValueSuffix(" kbps");
    oggBitrateSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 78, 24);
    oggBitrateSlider.onValueChange = [this] { refreshInfo(); };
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
    tailLabel.setText("TAIL AFTER LAST CLIP", juce::dontSendNotification);
    tailLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    addAndMakeVisible(tailLabel);

    tailSlider.setRange(0.0, 16.0, 0.25);
    tailSlider.setValue(2.0, juce::dontSendNotification);
    tailSlider.setTextValueSuffix(" s");
    tailSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 68, 24);
    tailSlider.onValueChange = [this] { refreshInfo(); };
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
    loudnessBox.onChange = [this] { updateFormatState(); refreshInfo(); };
    addAndMakeVisible(loudnessBox);

    loudnessHintLabel.setText("Integrated loudness (ITU-R BS.1770-4 / EBU R128) with gain + look-ahead peak limiter (< -1 dBFS).",
                              juce::dontSendNotification);
    loudnessHintLabel.setFont(juce::Font(juce::FontOptions(10.5f)));
    addAndMakeVisible(loudnessHintLabel);

    masterFxBtn.setToggleState(true, juce::dontSendNotification);
    addAndMakeVisible(masterFxBtn);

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

    updateFormatState();
    refreshInfo();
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

void BakeView::refreshInfo()
{
    const double endBeat = engine.getArrangementEndBeat();
    const double bpm = juce::jlimit(20.0, 300.0, engine.getTempo());
    const double tail = tailSlider.getValue();
    const double clipSec = endBeat * (60.0 / bpm);
    const double totalSec = endBeat > 0.0 ? (clipSec + tail) : 0.0;

    const auto fmt = selectedFormat();
    const bool is16Bit = (fmt == BakeFormat::wav16 || fmt == BakeFormat::aiff16 || fmt == BakeFormat::flac16);

    if (endBeat <= 0.0)
    {
        summaryLabel.setText("Arrangement is empty - add clips on the Arranger page before exporting.",
                             juce::dontSendNotification);
    }
    else
    {
        const int bars = static_cast<int>(std::ceil(endBeat / static_cast<double>(beatsPerBar)));
        juce::String text = "Arrangement: " + juce::String(bars) + " bar(s) ("
                          + juce::String(clipSec, 1) + " s) + "
                          + juce::String(tail, 1) + " s tail = "
                          + juce::String(totalSec, 1) + " s total  |  ";
        text += is16Bit ? "16-bit TPDF dither ON" : "Dither OFF";
        summaryLabel.setText(text, juce::dontSendNotification);
    }
}

void BakeView::startExport()
{
    if (engine.getArrangementEndBeat() <= 0.0)
    {
        statusLabel.setText("Nothing to export - arrangement has no clips.", juce::dontSendNotification);
        return;
    }

    const juce::String ext = selectedExtension();
    const juce::String pattern = "*" + ext;

    fileChooser = std::make_unique<juce::FileChooser>(
        "Export Arrangement (" + ext.toUpperCase() + ")",
        juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile("mix" + ext),
        pattern);

    juce::Component::SafePointer<BakeView> safe(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                             [safe, ext](const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;

        auto target = fc.getResult();
        if (target == juce::File())
            return;
        if (!target.hasFileExtension(ext))
            target = target.withFileExtension(ext);

        BakeOptions opts;
        opts.format = safe->selectedFormat();
        opts.oggBitrateKbps = static_cast<int>(std::llround(safe->oggBitrateSlider.getValue()));
        switch (safe->rateBox.getSelectedId())
        {
            case 1:  opts.sampleRate = 44100.0; break;
            case 2:  opts.sampleRate = 48000.0; break;
            case 3:  opts.sampleRate = 88200.0; break;
            case 4:  opts.sampleRate = 96000.0; break;
            default: opts.sampleRate = 48000.0; break;
        }
        opts.tailSeconds = safe->tailSlider.getValue();
        opts.loudnessPreset = safe->selectedLoudness();
        opts.includeMasterFx = safe->masterFxBtn.getToggleState();
        opts.title   = safe->titleTagEdit.getText().trim();
        opts.artist  = safe->artistTagEdit.getText().trim();
        opts.album   = safe->albumTagEdit.getText().trim();
        opts.genre   = safe->genreTagEdit.getText().trim();
        opts.year    = safe->yearTagEdit.getText().trim();
        opts.comment = safe->commentTagEdit.getText().trim();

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
    tagsHeaderLabel.setColour(juce::Label::textColourId, accentColour);
    tagsNoteLabel.setColour(juce::Label::textColourId, dimColour);
    loudnessHintLabel.setColour(juce::Label::textColourId, dimColour);
    summaryLabel.setColour(juce::Label::textColourId, textColour);
    statusLabel.setColour(juce::Label::textColourId, accentColour);

    for (auto* l : { &formatLabel, &oggBitrateLabel, &rateLabel, &tailLabel, &loudnessLabel,
                     &titleTagLabel, &artistTagLabel, &albumTagLabel, &genreTagLabel, &yearTagLabel, &commentTagLabel })
        l->setColour(juce::Label::textColourId, textColour);

    for (auto* b : { &formatBox, &rateBox, &loudnessBox })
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
    const int cardWidth = juce::jmin(920, area.getWidth());
    auto card = area.withSizeKeepingCentre(cardWidth, juce::jmin(620, area.getHeight()));

    g.setColour(panelColour);
    g.fillRoundedRectangle(card.toFloat(), 6.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(card.toFloat(), 6.0f, 1.0f);
}

void BakeView::resized()
{
    auto area = getLocalBounds().reduced(24);
    const int cardWidth = juce::jmin(920, area.getWidth());
    auto card = area.withSizeKeepingCentre(cardWidth, juce::jmin(620, area.getHeight())).reduced(26, 22);

    titleLabel.setBounds(card.removeFromTop(24));
    subtitleLabel.setBounds(card.removeFromTop(18));
    card.removeFromTop(18);

    // Two-column layout: left = render settings, right = metadata tags
    auto body = card;
    auto bottom = body.removeFromBottom(82);
    body.removeFromBottom(16);

    const int gap = 28;
    const int colW = (body.getWidth() - gap) / 2;
    auto left = body.removeFromLeft(colW);
    body.removeFromLeft(gap);
    auto right = body;

    // Left column: Format, Ogg bitrate, Sample rate, Tail, Loudness, Master FX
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
    loudnessHintLabel.setBounds(left.removeFromTop(30));
    left.removeFromTop(10);

    masterFxBtn.setBounds(left.removeFromTop(24));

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
    exportBtn.setBounds(actionRow.removeFromLeft(160));
    actionRow.removeFromLeft(16);
    statusLabel.setBounds(actionRow);
}
} // namespace studio
