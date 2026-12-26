#include "StemAnalyzerEditor.h"
#include "../Shared.h"

namespace stems
{
StemAnalyzerAudioProcessorEditor::StemAnalyzerAudioProcessorEditor(StemAnalyzerAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), processor(p)
{
    setLookAndFeel(&localLookAndFeel);

    titleLabel.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
    addAndMakeVisible(titleLabel);

    focusLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    focusLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(focusLabel);

    focusSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    focusSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 20);
    focusSlider.setRange(0.0, 100.0, 1.0);
    focusSlider.setTextValueSuffix("%");
    focusSlider.setValue(static_cast<double>(processor.getFocus() * 100.0f), juce::dontSendNotification);
    focusSlider.setTooltip("Stem separation sharpness");
    focusSlider.onValueChange = [this] { processor.setFocus(static_cast<float>(focusSlider.getValue() * 0.01)); };
    addAndMakeVisible(focusSlider);

    allBtn.setClickingTogglesState(true);
    allBtn.setToggleState(processor.getAuditionSolo() < 0, juce::dontSendNotification);
    allBtn.setTooltip("Pass through full mix (clear stem solo)");
    allBtn.onClick = [this]
    {
        processor.setAuditionSolo(-1);
        for (int i = 0; i < kNumStems; ++i)
            rows[static_cast<size_t>(i)].soloBtn.setToggleState(false, juce::dontSendNotification);
        allBtn.setToggleState(true, juce::dontSendNotification);
    };
    addAndMakeVisible(allBtn);

    loadBtn.setTooltip("Load and analyze an audio file into 5 stems");
    loadBtn.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser>("Select Audio File to Analyze", juce::File(), "*.wav;*.aiff;*.aif;*.flac;*.ogg;*.mp3");
        juce::Component::SafePointer<StemAnalyzerAudioProcessorEditor> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safe](const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;
            const auto f = fc.getResult();
            if (f.existsAsFile())
                safe->loadAndAnalyze(f);
        });
    };
    addAndMakeVisible(loadBtn);

    exportBtn.setTooltip("Export 5 separated 24-bit WAV stems (Drums, Bass, Vocal, Melody, Other)");
    exportBtn.onClick = [this]
    {
        if (!currentFile.existsAsFile())
        {
            statusLabel.setText("Load or drop an audio file first.", juce::dontSendNotification);
            return;
        }
        chooser = std::make_unique<juce::FileChooser>("Choose Folder for Exported Stems", currentFile.getParentDirectory());
        juce::Component::SafePointer<StemAnalyzerAudioProcessorEditor> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                             [safe](const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;
            const auto dir = fc.getResult();
            if (!dir.isDirectory())
                return;
            juce::String err;
            if (safe->processor.exportSeparatedStems(safe->currentFile, dir, err))
                safe->statusLabel.setText("Exported 5 stems to: " + dir.getFileName(), juce::dontSendNotification);
            else
                safe->statusLabel.setText("Export failed: " + err, juce::dontSendNotification);
        });
    };
    addAndMakeVisible(exportBtn);

    for (int i = 0; i < kNumStems; ++i)
    {
        auto& row = rows[static_cast<size_t>(i)];
        row.nameLabel.setText(getStemName(i), juce::dontSendNotification);
        row.nameLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        addAndMakeVisible(row.nameLabel);

        row.pctLabel.setText("0%", juce::dontSendNotification);
        row.pctLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::plain)));
        row.pctLabel.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(row.pctLabel);

        row.soloBtn.setClickingTogglesState(true);
        row.soloBtn.setToggleState(processor.getAuditionSolo() == i, juce::dontSendNotification);
        row.soloBtn.setTooltip(juce::String("Solo ") + getStemName(i) + " stem on this lane");
        row.soloBtn.onClick = [this, i]
        {
            const bool active = rows[static_cast<size_t>(i)].soloBtn.getToggleState();
            processor.setAuditionSolo(active ? i : -1);
            for (int j = 0; j < kNumStems; ++j)
                if (j != i)
                    rows[static_cast<size_t>(j)].soloBtn.setToggleState(false, juce::dontSendNotification);
            allBtn.setToggleState(!active, juce::dontSendNotification);
        };
        addAndMakeVisible(row.soloBtn);
    }

    statusLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::plain)));
    statusLabel.setText("Live lane analysis active  |  Drop an audio file to inspect & export 5 stems", juce::dontSendNotification);
    addAndMakeVisible(statusLabel);

    applyFksTheme();
    setSize(540, 310);
    startTimerHz(20);
}

StemAnalyzerAudioProcessorEditor::~StemAnalyzerAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

bool StemAnalyzerAudioProcessorEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        const auto ext = juce::File(f).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".aiff" || ext == ".aif" || ext == ".flac" || ext == ".ogg" || ext == ".mp3")
            return true;
    }
    return false;
}

void StemAnalyzerAudioProcessorEditor::filesDropped(const juce::StringArray& files, int, int)
{
    if (!files.isEmpty())
        loadAndAnalyze(juce::File(files[0]));
}

void StemAnalyzerAudioProcessorEditor::loadAndAnalyze(const juce::File& file)
{
    currentFile = file;
    StemAnalysisStats stats;
    juce::String err;
    if (processor.analyzeAudioFile(file, stats, err))
    {
        hasFileStats = true;
        for (int i = 0; i < kNumStems; ++i)
        {
            rows[static_cast<size_t>(i)].filePct = stats.energyPct[static_cast<size_t>(i)];
            rows[static_cast<size_t>(i)].filePeakDb = stats.peakDb[static_cast<size_t>(i)];
        }
        statusLabel.setText(stats.sourceName + "  (" + juce::String(stats.durationSeconds, 1) + " s) analyzed",
                            juce::dontSendNotification);
    }
    else
    {
        statusLabel.setText("Analysis failed: " + err, juce::dontSendNotification);
    }
    repaint();
}

void StemAnalyzerAudioProcessorEditor::applyFksTheme()
{
    lastBg = background;
    lastAccent = accent;
    const auto onAccentText = accent.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;

    localLookAndFeel.setColour(juce::TextButton::buttonColourId, panelRaised);
    localLookAndFeel.setColour(juce::TextButton::buttonOnColourId, accent);
    localLookAndFeel.setColour(juce::TextButton::textColourOffId, textColour);
    localLookAndFeel.setColour(juce::TextButton::textColourOnId, onAccentText);

    localLookAndFeel.setColour(juce::Slider::trackColourId, accent);
    localLookAndFeel.setColour(juce::Slider::backgroundColourId, lineColour);
    localLookAndFeel.setColour(juce::Slider::thumbColourId, accent);
    localLookAndFeel.setColour(juce::Slider::textBoxTextColourId, textColour);
    localLookAndFeel.setColour(juce::Slider::textBoxBackgroundColourId, background.darker(0.10f));
    localLookAndFeel.setColour(juce::Slider::textBoxOutlineColourId, lineColour);

    titleLabel.setColour(juce::Label::textColourId, textColour);
    focusLabel.setColour(juce::Label::textColourId, dimText);
    statusLabel.setColour(juce::Label::textColourId, dimText);

    for (auto& row : rows)
    {
        row.nameLabel.setColour(juce::Label::textColourId, textColour);
        row.pctLabel.setColour(juce::Label::textColourId, dimText);
    }
    repaint();
}

void StemAnalyzerAudioProcessorEditor::timerCallback()
{
    if (lastBg != background || lastAccent != accent)
        applyFksTheme();

    for (int i = 0; i < kNumStems; ++i)
    {
        auto& row = rows[static_cast<size_t>(i)];
        const float p = processor.consumeStemPeak(i);
        row.meterLevel = juce::jmax(p, row.meterLevel * 0.80f);
        row.energyPct = processor.getStemEnergyPct(i);
        if (hasFileStats && row.meterLevel < 0.005f)
            row.pctLabel.setText(juce::String(row.filePct, 1) + "%  (" + juce::String(row.filePeakDb, 1) + " dB)", juce::dontSendNotification);
        else
            row.pctLabel.setText(juce::String(row.energyPct, 1) + "%", juce::dontSendNotification);
    }
    repaint();
}

void StemAnalyzerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);

    // Header
    g.setColour(panel);
    g.fillRect(0, 0, getWidth(), 44);
    g.setColour(accent);
    g.fillRoundedRectangle(8.0f, 10.0f, 4.0f, 24.0f, 2.0f);
    g.setColour(lineColour);
    g.drawHorizontalLine(43, 0.0f, static_cast<float>(getWidth()));

    // Stem meters card
    auto body = getLocalBounds().withTrimmedTop(44).withTrimmedBottom(34).reduced(10, 8);
    g.setColour(panel);
    g.fillRoundedRectangle(body.toFloat(), 8.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(body.toFloat(), 8.0f, 1.0f);

    for (int i = 0; i < kNumStems; ++i)
    {
        const auto& row = rows[static_cast<size_t>(i)];
        const auto mb = row.meterBounds.toFloat();
        g.setColour(panelRaised);
        g.fillRoundedRectangle(mb, 3.0f);

        const float disp = (hasFileStats && row.meterLevel < 0.005f)
                             ? juce::jlimit(0.0f, 1.0f, row.filePct * 0.01f)
                             : juce::jlimit(0.0f, 1.0f, row.meterLevel);
        if (disp > 0.001f)
        {
            g.setColour(disp > 0.92f ? juce::Colour(0xffe04f4f) : accent);
            g.fillRoundedRectangle(mb.withWidth(mb.getWidth() * disp), 3.0f);
        }
        g.setColour(lineColour);
        g.drawRoundedRectangle(mb, 3.0f, 1.0f);
    }

    // Footer
    g.setColour(panel);
    g.fillRect(0, getHeight() - 34, getWidth(), 34);
    g.setColour(lineColour);
    g.drawHorizontalLine(getHeight() - 34, 0.0f, static_cast<float>(getWidth()));
    g.drawRect(getLocalBounds(), 1);
}

void StemAnalyzerAudioProcessorEditor::resized()
{
    auto header = getLocalBounds().removeFromTop(44).reduced(10, 8);
    header.removeFromLeft(8);
    titleLabel.setBounds(header.removeFromLeft(130));
    allBtn.setBounds(header.removeFromRight(42));
    header.removeFromRight(8);
    focusSlider.setBounds(header.removeFromRight(150));
    header.removeFromRight(4);
    focusLabel.setBounds(header.removeFromRight(44));

    auto footer = getLocalBounds().removeFromBottom(34).reduced(10, 6);
    exportBtn.setBounds(footer.removeFromRight(114));
    footer.removeFromRight(6);
    loadBtn.setBounds(footer.removeFromRight(98));
    footer.removeFromRight(8);
    statusLabel.setBounds(footer);

    auto body = getLocalBounds().withTrimmedTop(44).withTrimmedBottom(34).reduced(20, 18);
    const int rowH = body.getHeight() / kNumStems;
    for (int i = 0; i < kNumStems; ++i)
    {
        auto area = body.removeFromTop(rowH).reduced(0, 5);
        auto& row = rows[static_cast<size_t>(i)];
        row.nameLabel.setBounds(area.removeFromLeft(68));
        area.removeFromLeft(6);
        row.soloBtn.setBounds(area.removeFromRight(28));
        area.removeFromRight(8);
        row.pctLabel.setBounds(area.removeFromRight(96));
        area.removeFromRight(8);
        row.meterBounds = area.reduced(0, 4);
    }
}
} // namespace stems
