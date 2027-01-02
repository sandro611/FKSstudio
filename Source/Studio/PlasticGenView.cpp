#include "PlasticGenView.h"
#include "MixerCoreProcessor.h"
#include <cmath>

namespace studio
{

void PlasticGenView::LaneRowComponent::resized()
{
    auto r = getLocalBounds().reduced(6, 3);
    nameLabel.setBounds(r.removeFromLeft(118));
    r.removeFromLeft(6);
    roleBox.setBounds(r.removeFromLeft(112).reduced(0, 2));
    r.removeFromLeft(6);
    autoToggle.setBounds(r.removeFromRight(62));
    r.removeFromRight(6);
    const int half = r.getWidth() / 2;
    statsLabel.setBounds(r.removeFromLeft(half));
    cmdLabel.setBounds(r);
}

PlasticGenView::PlasticGenView(StudioEngine& engineIn)
    : engine(engineIn)
{
    auto& pg = engine.getPlasticGen();

    titleLabel.setText("PLASTICGEN", juce::dontSendNotification);
    titleLabel.setFont(juce::Font(juce::FontOptions(15.0f, juce::Font::bold)));
    addAndMakeVisible(titleLabel);

    genreLabel.setText("GENRE", juce::dontSendNotification);
    genreLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    addAndMakeVisible(genreLabel);

    const auto genres = plasticgen::getGenreNames();
    for (int i = 0; i < genres.size(); ++i)
        genreBox.addItem(genres[i], i + 1);
    genreBox.setSelectedId(static_cast<int>(pg.getGenre()) + 1, juce::dontSendNotification);
    genreBox.setTooltip("Target genre profile");
    genreBox.onChange = [this]
    {
        const int id = genreBox.getSelectedId();
        if (id > 0)
        {
            engine.getPlasticGen().setGenre(static_cast<plasticgen::Genre>(id - 1));
            engine.getPlasticGen().runAnalysis(engine);
        }
    };
    addAndMakeVisible(genreBox);

    purposeLabel.setText("TARGET", juce::dontSendNotification);
    purposeLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    addAndMakeVisible(purposeLabel);

    const auto purposes = plasticgen::getPurposeNames();
    for (int i = 0; i < purposes.size(); ++i)
        purposeBox.addItem(purposes[i], i + 1);
    purposeBox.setSelectedId(static_cast<int>(pg.getPurpose()) + 1, juce::dontSendNotification);
    purposeBox.setTooltip("Loudness and limiter target");
    purposeBox.onChange = [this]
    {
        const int id = purposeBox.getSelectedId();
        if (id > 0)
        {
            engine.getPlasticGen().setPurpose(static_cast<plasticgen::UsePurpose>(id - 1));
            engine.getPlasticGen().runAnalysis(engine);
        }
    };
    addAndMakeVisible(purposeBox);

    liveToggle.setToggleState(pg.isLiveAnalysisEnabled(), juce::dontSendNotification);
    liveToggle.setTooltip("Continuously analyze lanes");
    liveToggle.onClick = [this]
    {
        engine.getPlasticGen().setLiveAnalysis(liveToggle.getToggleState());
    };
    addAndMakeVisible(liveToggle);

    autoCorrectToggle.setToggleState(pg.isGlobalAutoCorrectEnabled(), juce::dontSendNotification);
    autoCorrectToggle.setTooltip("Apply EQ, gain, width & limiter");
    autoCorrectToggle.onClick = [this]
    {
        engine.getPlasticGen().setGlobalAutoCorrect(autoCorrectToggle.getToggleState());
    };
    addAndMakeVisible(autoCorrectToggle);

    analyzeBtn.setTooltip("Run analysis now");
    analyzeBtn.onClick = [this]
    {
        engine.getPlasticGen().runAnalysis(engine);
        repaint();
    };
    addAndMakeVisible(analyzeBtn);

    resetTimelineBtn.setTooltip("Reset energy timeline, automations, levels, pan, mono, and auto-mix trims");
    resetTimelineBtn.onClick = [this]
    {
        engine.getPlasticGen().resetTimeline(&engine);
        autoCorrectToggle.setToggleState(false, juce::dontSendNotification);
        repaint();
    };
    addAndMakeVisible(resetTimelineBtn);

    laneViewport.setViewedComponent(&laneListHolder, false);
    laneViewport.setScrollBarsShown(true, false);
    addAndMakeVisible(laneViewport);

    // Bottom Song Composer bar
    composerLabel.setText("COMPOSER", juce::dontSendNotification);
    composerLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    addAndMakeVisible(composerLabel);

    auto syncModeUi = [this](plasticgen::ComposeMode mode)
    {
        const bool isRandom = (mode == plasticgen::ComposeMode::Writer);
        const bool isTheory = (mode == plasticgen::ComposeMode::TheoryWriter);
        theoryKeyLabel.setEnabled(isTheory);
        theoryKeyBox.setEnabled(isTheory);
        theoryScaleLabel.setEnabled(isTheory);
        theoryScaleBox.setEnabled(isTheory);
        if (isTheory)
        {
            composeBtn.setButtonText("WRITE (THEORY)");
            composeBtn.setTooltip("Write new cells using conventional music theory (scales, progressions, voice leading) & arrange");
        }
        else if (isRandom)
        {
            composeBtn.setButtonText("WRITE (RANDOMGEN)");
            composeBtn.setTooltip("Generate new cells using built-in RandomGen pattern generators & arrange");
        }
        else
        {
            composeBtn.setButtonText("COMPOSE TO ARRANGER");
            composeBtn.setTooltip("Arrange lanes strictly from existing cells");
        }
    };

    composeModeBox.addItem("Arranger", 1);
    composeModeBox.addItem("RandomGen", 2);
    composeModeBox.addItem("Theory Writer", 3);
    const auto initMode = pg.getComposeMode();
    composeModeBox.setSelectedId(initMode == plasticgen::ComposeMode::TheoryWriter ? 3
                               : initMode == plasticgen::ComposeMode::Writer       ? 2 : 1,
                                 juce::dontSendNotification);
    composeModeBox.setTooltip("Arranger: existing cells | RandomGen: built-in random pattern generators | Theory Writer: conventional music theory");
    composeModeBox.onChange = [this, syncModeUi]
    {
        const int sel = composeModeBox.getSelectedId();
        const auto mode = (sel == 3) ? plasticgen::ComposeMode::TheoryWriter
                        : (sel == 2) ? plasticgen::ComposeMode::Writer
                                     : plasticgen::ComposeMode::Arranger;
        engine.getPlasticGen().setComposeMode(mode);
        syncModeUi(mode);
    };
    addAndMakeVisible(composeModeBox);

    theoryKeyLabel.setText("KEY", juce::dontSendNotification);
    theoryKeyLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    addAndMakeVisible(theoryKeyLabel);

    const auto keyNames = plasticgen::getTheoryKeyNames();
    for (int i = 0; i < keyNames.size(); ++i)
        theoryKeyBox.addItem(keyNames[i], i + 1);
    theoryKeyBox.setSelectedId(pg.getTheoryKey() + 1, juce::dontSendNotification);
    theoryKeyBox.setTooltip("Musical root key for Theory Writer (Auto picks from Genre & Mood)");
    theoryKeyBox.onChange = [this]
    {
        const int id = theoryKeyBox.getSelectedId();
        if (id > 0)
            engine.getPlasticGen().setTheoryKey(id - 1);
    };
    addAndMakeVisible(theoryKeyBox);

    theoryScaleLabel.setText("SCALE", juce::dontSendNotification);
    theoryScaleLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    addAndMakeVisible(theoryScaleLabel);

    const auto scaleNames = plasticgen::getTheoryScaleNames();
    for (int i = 0; i < scaleNames.size(); ++i)
        theoryScaleBox.addItem(scaleNames[i], i + 1);
    theoryScaleBox.setSelectedId(pg.getTheoryScale() + 1, juce::dontSendNotification);
    theoryScaleBox.setTooltip("Scale/mode for Theory Writer (Auto picks from Genre & Mood)");
    theoryScaleBox.onChange = [this]
    {
        const int id = theoryScaleBox.getSelectedId();
        if (id > 0)
            engine.getPlasticGen().setTheoryScale(id - 1);
    };
    addAndMakeVisible(theoryScaleBox);
    syncModeUi(initMode);

    moodLabel.setText("MOOD", juce::dontSendNotification);
    moodLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    addAndMakeVisible(moodLabel);

    const auto moods = plasticgen::getMoodNames();
    for (int i = 0; i < moods.size(); ++i)
        moodBox.addItem(moods[i], i + 1);
    moodBox.setSelectedId(static_cast<int>(pg.getMood()) + 1, juce::dontSendNotification);
    moodBox.setTooltip("Song mood for analysis & composition");
    moodBox.onChange = [this]
    {
        const int id = moodBox.getSelectedId();
        if (id > 0)
        {
            engine.getPlasticGen().setMood(static_cast<plasticgen::Mood>(id - 1));
            engine.getPlasticGen().runAnalysis(engine);
        }
    };
    addAndMakeVisible(moodBox);

    durationLabel.setText("LENGTH", juce::dontSendNotification);
    durationLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    addAndMakeVisible(durationLabel);

    durationBox.addItem("Auto (Template)", 1);
    durationBox.addItem("1:30", 2);
    durationBox.addItem("2:30", 3);
    durationBox.addItem("3:30", 4);
    durationBox.addItem("5:00", 5);
    durationBox.addItem("6:30", 6);
    durationBox.addItem("8:00", 7);
    const int curDur = pg.getTargetDurationSec();
    const int durId = (curDur == 90) ? 2 : (curDur == 150) ? 3 : (curDur == 210) ? 4
                    : (curDur == 300) ? 5 : (curDur == 390) ? 6 : (curDur == 480) ? 7 : 1;
    durationBox.setSelectedId(durId, juce::dontSendNotification);
    durationBox.setTooltip("Target song duration at current BPM");
    durationBox.onChange = [this]
    {
        static const int secs[] = { 0, 90, 150, 210, 300, 390, 480 };
        const int idx = juce::jlimit(0, 6, durationBox.getSelectedId() - 1);
        engine.getPlasticGen().setTargetDurationSec(secs[idx]);
        refreshBlueprint();
    };
    addAndMakeVisible(durationBox);

    templateBox.addItem("Quick Sketch (32 Bars)", 1);
    templateBox.addItem("Standard Song (64 Bars)", 2);
    templateBox.addItem("Club Extended (96 Bars)", 3);
    templateBox.setSelectedId(2, juce::dontSendNotification);
    templateBox.setTooltip("Song structure template");
    templateBox.onChange = [this] { refreshBlueprint(); };
    addAndMakeVisible(templateBox);

    composeBtn.onClick = [this]
    {
        const auto genre = engine.getPlasticGen().getGenre();
        const auto tmpl = static_cast<plasticgen::ComposeTemplate>(
            juce::jlimit(0, 2, templateBox.getSelectedId() - 1));
        const auto curMode = engine.getPlasticGen().getComposeMode();
        const bool isTheory = (curMode == plasticgen::ComposeMode::TheoryWriter);
        const bool isRandom = (curMode == plasticgen::ComposeMode::Writer);
        const bool ok = engine.getPlasticGen().composeArrangement(engine, genre, tmpl);
        if (ok)
        {
            rebuildLaneRows();
            composerStatusLabel.setText(isTheory
                ? "Wrote music-theory cells & composed arrangement (Ctrl+Z to undo)."
                : isRandom
                    ? "Generated RandomGen cells & composed arrangement (Ctrl+Z to undo)."
                    : "Arranged from existing cells (Ctrl+Z to undo).",
                juce::dontSendNotification);
            if (onArrangementComposed)
                onArrangementComposed();
        }
        else
        {
            composerStatusLabel.setText((isTheory || isRandom)
                ? "No writable lanes found (add a MIDI/VST/Tracker lane)."
                : "Add at least one cell on any lane or SEQ slot, or switch to RandomGen / Theory Writer.",
                juce::dontSendNotification);
        }
    };
    addAndMakeVisible(composeBtn);

    composerStatusLabel.setText("Click blueprint sections to cycle type; right-click to change bars.",
                                juce::dontSendNotification);
    composerStatusLabel.setFont(juce::Font(juce::FontOptions(10.5f)));
    addAndMakeVisible(composerStatusLabel);

    auto updateIntensityHint = [this](int val)
    {
        if (val <= 50)
            intensityHintLabel.setText("Patterns & arrangement only (no automation)", juce::dontSendNotification);
        else if (val <= 75)
            intensityHintLabel.setText("Adds lane gain transition automation", juce::dontSendNotification);
        else
            intensityHintLabel.setText("Adds gain + instrument/FX plugin automation", juce::dontSendNotification);
    };

    intensityLabel.setText("INTENSITY", juce::dontSendNotification);
    intensityLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    addAndMakeVisible(intensityLabel);

    intensitySlider.setSliderStyle(juce::Slider::LinearHorizontal);
    intensitySlider.setRange(0.0, 100.0, 1.0);
    intensitySlider.setTextValueSuffix("%");
    intensitySlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 20);
    intensitySlider.setValue(static_cast<double>(pg.getIntensity()), juce::dontSendNotification);
    intensitySlider.setTooltip("0-50%: patterns & arrangement only. 51-75%: lane gain automation. 76-100%: adds instrument/FX automation.");
    intensitySlider.onValueChange = [this, updateIntensityHint]
    {
        const int v = static_cast<int>(std::round(intensitySlider.getValue()));
        engine.getPlasticGen().setIntensity(v);
        updateIntensityHint(v);
    };
    addAndMakeVisible(intensitySlider);

    variationLabel.setText("VARIATION", juce::dontSendNotification);
    variationLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    addAndMakeVisible(variationLabel);

    variationSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    variationSlider.setRange(0.0, 100.0, 1.0);
    variationSlider.setTextValueSuffix("%");
    variationSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 20);
    variationSlider.setValue(static_cast<double>(pg.getPatternVariation()), juce::dontSendNotification);
    variationSlider.setTooltip("Low keeps cell patterns similar; high adds more variation across sections.");
    variationSlider.onValueChange = [this]
    {
        engine.getPlasticGen().setPatternVariation(static_cast<int>(std::round(variationSlider.getValue())));
    };
    addAndMakeVisible(variationSlider);

    intensityHintLabel.setFont(juce::Font(juce::FontOptions(10.2f)));
    updateIntensityHint(pg.getIntensity());
    addAndMakeVisible(intensityHintLabel);

    brainLabel.setText("BRAIN", juce::dontSendNotification);
    brainLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    addAndMakeVisible(brainLabel);

    loadBrainBtn.setTooltip("Load a .pgbrain genre model JSON file");
    loadBrainBtn.onClick = [this]
    {
        brainChooser = std::make_unique<juce::FileChooser>(
            "Load PlasticGen Brain (.pgbrain)",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
            "*.pgbrain;*.json");
        brainChooser->launchAsync(juce::FileBrowserComponent::openMode
                                      | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (!f.existsAsFile()) return;
                juce::String err;
                if (engine.getPlasticGen().loadBrainFromFile(f, err))
                {
                    auto& pgLoaded = engine.getPlasticGen();
                    const auto loadedMode = pgLoaded.getComposeMode();
                    composeModeBox.setSelectedId(loadedMode == plasticgen::ComposeMode::TheoryWriter ? 3
                                               : loadedMode == plasticgen::ComposeMode::Writer       ? 2 : 1,
                                                 juce::dontSendNotification);
                    const bool isTh = (loadedMode == plasticgen::ComposeMode::TheoryWriter);
                    const bool isRn = (loadedMode == plasticgen::ComposeMode::Writer);
                    theoryKeyLabel.setEnabled(isTh);
                    theoryKeyBox.setSelectedId(pgLoaded.getTheoryKey() + 1, juce::dontSendNotification);
                    theoryScaleBox.setSelectedId(pgLoaded.getTheoryScale() + 1, juce::dontSendNotification);
                    theoryKeyBox.setEnabled(isTh);
                    theoryScaleLabel.setEnabled(isTh);
                    theoryScaleBox.setEnabled(isTh);
                    composeBtn.setButtonText(isTh ? "WRITE (THEORY)"
                                           : isRn ? "WRITE (RANDOMGEN)"
                                                  : "COMPOSE TO ARRANGER");
                    intensitySlider.setValue(static_cast<double>(pgLoaded.getIntensity()), juce::sendNotificationSync);
                    variationSlider.setValue(static_cast<double>(pgLoaded.getPatternVariation()), juce::dontSendNotification);
                    cachedBlueprint = pgLoaded.getEditablePlan();
                    pgLoaded.runAnalysis(engine);
                    const auto bInfo = pgLoaded.getLoadedBrain();
                    juce::String summary = "Loaded: " + bInfo.name
                        + " (" + juce::String(bInfo.bpmMin) + "-" + juce::String(bInfo.bpmMax) + " BPM, "
                        + juce::String(static_cast<int>(bInfo.arrangement.size())) + " sec, "
                        + juce::String(bInfo.totalBars) + " bars, "
                        + juce::String(bInfo.ruleCount) + " rules)";
                    brainStatusLabel.setText(summary, juce::dontSendNotification);
                    clearBrainBtn.setEnabled(true);
                    repaint();
                }
                else
                {
                    brainStatusLabel.setText("Error: " + err, juce::dontSendNotification);
                }
            });
    };
    addAndMakeVisible(loadBrainBtn);

    saveBrainBtn.setTooltip("Save current project structure as a .pgbrain file");
    saveBrainBtn.onClick = [this]
    {
        brainChooser = std::make_unique<juce::FileChooser>(
            "Save PlasticGen Brain (.pgbrain)",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                .getChildFile("my_genre.pgbrain"),
            "*.pgbrain");
        brainChooser->launchAsync(juce::FileBrowserComponent::saveMode
                                      | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::warnAboutOverwriting,
            [this](const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f == juce::File{}) return;
                if (!f.hasFileExtension(".pgbrain"))
                    f = f.withFileExtension(".pgbrain");
                juce::String err;
                if (engine.getPlasticGen().saveBrainFromProject(engine, f, f.getFileNameWithoutExtension(), err))
                {
                    const auto planNow = engine.getPlasticGen().getEditablePlan();
                    int barsNow = 0;
                    for (const auto& s : planNow) barsNow += s.lengthBars;
                    brainStatusLabel.setText("Saved v2: " + f.getFileName()
                                             + " (" + juce::String(static_cast<int>(planNow.size())) + " sec, "
                                             + juce::String(barsNow) + " bars)",
                                             juce::dontSendNotification);
                }
                else
                    brainStatusLabel.setText("Error: " + err, juce::dontSendNotification);
            });
    };
    addAndMakeVisible(saveBrainBtn);

    clearBrainBtn.setTooltip("Revert to built-in genre rules");
    clearBrainBtn.setEnabled(pg.hasLoadedBrain());
    clearBrainBtn.onClick = [this]
    {
        engine.getPlasticGen().clearLoadedBrain();
        clearBrainBtn.setEnabled(false);
        refreshBlueprint();
        engine.getPlasticGen().runAnalysis(engine);
        brainStatusLabel.setText("Built-in rules active", juce::dontSendNotification);
        repaint();
    };
    addAndMakeVisible(clearBrainBtn);

    mixBusBtn.setTooltip("Create or update a PG MIX BUS audio lane using MixerCore and patch all active lanes into it");
    mixBusBtn.onClick = [this]
    {
        int busIdx = -1;
        const int numLanes = engine.getNumLanes();
        for (int i = 0; i < numLanes; ++i)
        {
            if (auto* l = engine.getLane(i); l != nullptr && l->type == LaneType::audio && l->name.equalsIgnoreCase("PG MIX BUS"))
            {
                busIdx = i;
                break;
            }
        }
        if (busIdx < 0)
        {
            if (auto* added = engine.addLane(LaneType::audio))
            {
                added->name = "PG MIX BUS";
                busIdx = engine.getNumLanes() - 1;
            }
        }
        auto* busLane = engine.getLane(busIdx);
        if (busLane == nullptr)
        {
            brainStatusLabel.setText("Mix Bus error: could not create audio lane", juce::dontSendNotification);
            return;
        }

        mixercore::MixerCoreAudioProcessor* mc = busLane->cachedMixerCore.load(std::memory_order_acquire);
        if (mc == nullptr)
        {
            juce::String err;
            if (!engine.addLaneCoreEffect(busIdx, "core_mixercore", err))
            {
                brainStatusLabel.setText("Mix Bus error: " + err, juce::dontSendNotification);
                return;
            }
            mc = busLane->cachedMixerCore.load(std::memory_order_acquire);
        }
        if (mc == nullptr)
        {
            brainStatusLabel.setText("Mix Bus error: MixerCore not ready", juce::dontSendNotification);
            return;
        }

        // Clear previous slots and patch all other lanes with role-balanced initial gains.
        for (int s = 0; s < mixercore::kMaxPatchInputs; ++s)
        {
            mc->setInputSourceLane(s, -1);
            mc->setInputMuted(s, false);
        }

        int patched = 0;
        const int totalNow = engine.getNumLanes();
        const auto& pgRef = engine.getPlasticGen();
        for (int i = 0; i < totalNow && patched < mixercore::kMaxPatchInputs; ++i)
        {
            if (i == busIdx)
                continue;
            auto* src = engine.getLane(i);
            if (src == nullptr)
                continue;

            float roleGain = 0.90f;
            const auto role = pgRef.getLaneRoleOverride(i);
            switch (role)
            {
                case plasticgen::TrackRole::KickDrums:  roleGain = 1.00f; break;
                case plasticgen::TrackRole::BassSub:    roleGain = 0.95f; break;
                case plasticgen::TrackRole::ChordsKeys: roleGain = 0.80f; break;
                case plasticgen::TrackRole::LeadSynth:  roleGain = 0.85f; break;
                case plasticgen::TrackRole::FXAmbience: roleGain = 0.65f; break;
                default: break;
            }

            mc->setInputSourceLane(patched, i);
            mc->setInputGain(patched, roleGain);
            mc->setInputMuted(patched, false);
            ++patched;
        }

        mc->setOutputGain(1.0f);
        mc->setTargetLaneIndex(-1);
        mc->setLocalOutMuted(false);
        rebuildLaneRows();
        brainStatusLabel.setText("PG MIX BUS ready: patched " + juce::String(patched) + " lane(s) via MixerCore",
                                 juce::dontSendNotification);
        repaint();
    };
    addAndMakeVisible(mixBusBtn);

    brainStatusLabel.setFont(juce::Font(juce::FontOptions(10.5f)));
    brainStatusLabel.setText(pg.hasLoadedBrain() ? ("Loaded: " + pg.getLoadedBrainName()) : "Built-in rules active",
                             juce::dontSendNotification);
    addAndMakeVisible(brainStatusLabel);

    cachedTimeline.fill(0.0f);
    refreshBlueprint();
    rebuildLaneRows();
    startTimer(350);
}

PlasticGenView::~PlasticGenView()
{
    stopTimer();
}

void PlasticGenView::refreshBlueprint()
{
    const auto tmpl = static_cast<plasticgen::ComposeTemplate>(
        juce::jlimit(0, 2, templateBox.getSelectedId() - 1));
    const int bpb = juce::jmax(1, static_cast<int>(std::round(engine.getBeatsPerBar())));
    engine.getPlasticGen().rebuildEditablePlan(tmpl, engine.getTempo(), bpb);
    cachedBlueprint = engine.getPlasticGen().getEditablePlan();
    repaint();
}

void PlasticGenView::refreshLanes()
{
    rebuildLaneRows();
    cachedBlueprint = engine.getPlasticGen().getEditablePlan();
    repaint();
}

void PlasticGenView::rebuildLaneRows()
{
    const int numLanes = engine.getNumLanes();
    lastLaneCount = numLanes;
    laneRows.clear();
    laneListHolder.removeAllChildren();

    const auto roles = plasticgen::getRoleNames();
    auto& pg = engine.getPlasticGen();

    for (int i = 0; i < numLanes; ++i)
    {
        auto row = std::make_unique<LaneRowComponent>();
        row->laneIndex = i;

        const auto* lane = engine.getLane(i);
        row->nameLabel.setText(lane != nullptr ? lane->name : ("Lane " + juce::String(i + 1)),
                               juce::dontSendNotification);
        row->nameLabel.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
        row->nameLabel.setColour(juce::Label::textColourId, textColour);
        row->addAndMakeVisible(row->nameLabel);

        for (int rIdx = 0; rIdx < roles.size(); ++rIdx)
            row->roleBox.addItem(roles[rIdx], rIdx + 1);
        row->roleBox.setSelectedId(static_cast<int>(pg.getLaneRoleOverride(i)) + 1, juce::dontSendNotification);
        row->roleBox.onChange = [this, i, box = &row->roleBox]
        {
            const int id = box->getSelectedId();
            if (id > 0)
                engine.getPlasticGen().setLaneRoleOverride(i, static_cast<plasticgen::TrackRole>(id - 1));
        };
        row->addAndMakeVisible(row->roleBox);

        row->statsLabel.setFont(juce::Font(juce::FontOptions(10.2f)));
        row->statsLabel.setColour(juce::Label::textColourId, dimColour);
        row->addAndMakeVisible(row->statsLabel);

        row->cmdLabel.setFont(juce::Font(juce::FontOptions(10.2f)));
        row->cmdLabel.setColour(juce::Label::textColourId, accentColour);
        row->addAndMakeVisible(row->cmdLabel);

        row->autoToggle.setToggleState(pg.getLaneAllowAutoCorrect(i), juce::dontSendNotification);
        row->autoToggle.setColour(juce::ToggleButton::textColourId, textColour);
        row->autoToggle.setColour(juce::ToggleButton::tickColourId, accentColour);
        row->autoToggle.onClick = [this, i, btn = &row->autoToggle]
        {
            engine.getPlasticGen().setLaneAllowAutoCorrect(i, btn->getToggleState());
        };
        row->addAndMakeVisible(row->autoToggle);

        laneListHolder.addAndMakeVisible(row.get());
        laneRows.push_back(std::move(row));
    }

    const int rowH = 34;
    const int holderW = juce::jmax(460, laneViewport.getWidth() - 12);
    laneListHolder.setSize(holderW, juce::jmax(1, numLanes * rowH));
    for (int i = 0; i < numLanes; ++i)
        laneRows[static_cast<size_t>(i)]->setBounds(0, i * rowH, holderW, rowH);
}

void PlasticGenView::setThemeColours(juce::Colour bg, juce::Colour pnl, juce::Colour raised,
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

    for (auto* lbl : { &titleLabel, &composerLabel })
        lbl->setColour(juce::Label::textColourId, textColour);
    for (auto* lbl : { &genreLabel, &purposeLabel, &moodLabel, &durationLabel, &composerStatusLabel, &intensityLabel, &variationLabel, &theoryKeyLabel, &theoryScaleLabel, &intensityHintLabel, &brainLabel, &brainStatusLabel })
        lbl->setColour(juce::Label::textColourId, dimColour);

    for (auto* box : { &genreBox, &purposeBox, &composeModeBox, &moodBox, &durationBox, &templateBox, &theoryKeyBox, &theoryScaleBox })
    {
        box->setColour(juce::ComboBox::backgroundColourId, raisedColour);
        box->setColour(juce::ComboBox::textColourId, textColour);
        box->setColour(juce::ComboBox::outlineColourId, lineColour);
        box->setColour(juce::ComboBox::arrowColourId, accentColour);
    }

    for (auto* tg : { &liveToggle, &autoCorrectToggle })
    {
        tg->setColour(juce::ToggleButton::textColourId, textColour);
        tg->setColour(juce::ToggleButton::tickColourId, accentColour);
        tg->setColour(juce::ToggleButton::tickDisabledColourId, dimColour);
    }

    for (auto* sl : { &intensitySlider, &variationSlider })
    {
        sl->setColour(juce::Slider::backgroundColourId, raisedColour);
        sl->setColour(juce::Slider::trackColourId, accentColour);
        sl->setColour(juce::Slider::thumbColourId, textColour);
        sl->setColour(juce::Slider::textBoxTextColourId, textColour);
        sl->setColour(juce::Slider::textBoxBackgroundColourId, raisedColour);
        sl->setColour(juce::Slider::textBoxOutlineColourId, lineColour);
    }

    for (auto* btn : { &analyzeBtn, &resetTimelineBtn, &loadBrainBtn, &saveBrainBtn, &clearBrainBtn, &mixBusBtn })
    {
        btn->setColour(juce::TextButton::buttonColourId, raisedColour);
        btn->setColour(juce::TextButton::textColourOffId, textColour);
    }

    composeBtn.setColour(juce::TextButton::buttonColourId, accentColour);
    composeBtn.setColour(juce::TextButton::textColourOffId,
                         accentColour.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white);

    for (auto& row : laneRows)
    {
        row->nameLabel.setColour(juce::Label::textColourId, textColour);
        row->statsLabel.setColour(juce::Label::textColourId, dimColour);
        row->cmdLabel.setColour(juce::Label::textColourId, accentColour);
        row->roleBox.setColour(juce::ComboBox::backgroundColourId, raisedColour);
        row->roleBox.setColour(juce::ComboBox::textColourId, textColour);
        row->roleBox.setColour(juce::ComboBox::outlineColourId, lineColour);
        row->roleBox.setColour(juce::ComboBox::arrowColourId, accentColour);
        row->autoToggle.setColour(juce::ToggleButton::textColourId, textColour);
        row->autoToggle.setColour(juce::ToggleButton::tickColourId, accentColour);
    }

    repaint();
}

void PlasticGenView::timerCallback()
{
    if (!isVisible())
        return;

    auto& pg = engine.getPlasticGen();
    if (pg.isLiveAnalysisEnabled())
        pg.runAnalysis(engine);

    if (engine.getNumLanes() != lastLaneCount)
        rebuildLaneRows();

    const auto snaps = pg.getLaneSnapshots(static_cast<int>(laneRows.size()));
    for (size_t i = 0; i < snaps.size() && i < laneRows.size(); ++i)
    {
        const auto& s = snaps[i];
        auto& row = *laneRows[i];

        const juce::String stats = (s.rmsDb <= -89.0f)
            ? "RMS -- | PK -- | C -- | W --"
            : ("RMS " + juce::String(s.rmsDb, 1)
               + " | PK " + juce::String(s.peakDb, 1)
               + " | C " + juce::String(s.stereoCorrelation, 2)
               + " | W " + juce::String(s.stereoWidth, 2));
        row.statsLabel.setText(stats, juce::dontSendNotification);

        juce::String cmd;
        if (std::abs(s.cmdGainTrimDb) > 0.1f)
            cmd += (s.cmdGainTrimDb >= 0.0f ? "+" : "") + juce::String(s.cmdGainTrimDb, 1) + "dB ";
        if (std::abs(s.cmdLowMidCutDb) > 0.1f)
            cmd += "MUD " + juce::String(s.cmdLowMidCutDb, 1) + " ";
        if (std::abs(s.cmdHighShelfDb) > 0.1f)
            cmd += "AIR +" + juce::String(s.cmdHighShelfDb, 1) + " ";
        if (s.cmdStereoWidthScale < 0.99f)
            cmd += "W " + juce::String(s.cmdStereoWidthScale, 2);
        row.cmdLabel.setText(cmd.isEmpty() ? "Neutral" : cmd.trim(), juce::dontSendNotification);
    }

    cachedSuggestions = pg.getSuggestions();
    cachedTimeline = pg.getAggregatedTimeline();
    cachedMaxSection = pg.getMaxSectionSeen();
    cachedMaster = pg.getMasterSnapshot();
    cachedBlueprint = pg.getEditablePlan();

    repaint();
}

void PlasticGenView::mouseDown(const juce::MouseEvent& event)
{
    const auto pos = event.getPosition();

    // Check interactive section blueprint hits
    for (const auto& h : blueprintHits)
    {
        if (h.rect.contains(pos))
        {
            if (event.mods.isPopupMenu() || event.mods.isShiftDown())
                engine.getPlasticGen().adjustPlanSectionBars(h.index, event.mods.isShiftDown() ? -4 : 4);
            else
                engine.getPlasticGen().cyclePlanSectionType(h.index);
            cachedBlueprint = engine.getPlasticGen().getEditablePlan();
            repaint();
            return;
        }
    }

    // Check one-click suggestion APPLY button hits
    for (const auto& h : applyHits)
    {
        if (h.rect.contains(pos))
        {
            if (engine.getPlasticGen().applySuggestion(engine, static_cast<size_t>(h.index)))
            {
                composerStatusLabel.setText("Applied suggestion.", juce::dontSendNotification);
                engine.getPlasticGen().runAnalysis(engine);
                cachedSuggestions = engine.getPlasticGen().getSuggestions();
                repaint();
            }
            return;
        }
    }
}

void PlasticGenView::drawMeterBar(juce::Graphics& g, juce::Rectangle<int> r, float db,
                                  juce::Colour fill, const juce::String& label)
{
    g.setColour(dimColour);
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    g.drawText(label, r.removeFromLeft(56), juce::Justification::centredLeft);

    const auto bar = r.reduced(2, 4);
    g.setColour(raisedColour);
    g.fillRoundedRectangle(bar.toFloat(), 3.0f);

    const float norm = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
    if (norm > 0.01f)
    {
        auto filled = bar.toFloat();
        filled.setWidth(filled.getWidth() * norm);
        g.setColour(fill);
        g.fillRoundedRectangle(filled, 3.0f);
    }

    g.setColour(textColour);
    g.setFont(juce::Font(juce::FontOptions(10.0f)));
    g.drawText(db <= -89.0f ? "--" : (juce::String(db, 1) + " dB"),
               bar.reduced(4, 0), juce::Justification::centredRight);
}

void PlasticGenView::drawTimelinePanel(juce::Graphics& g, juce::Rectangle<int> area)
{
    blueprintHits.clear();
    g.setColour(panelColour);
    g.fillRoundedRectangle(area.toFloat(), 6.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(area.toFloat(), 6.0f, 1.0f);

    auto inner = area.reduced(12, 8);
    g.setColour(textColour);
    g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    g.drawText("4-BAR ENERGY TIMELINE  &  EDITABLE BLUEPRINT", inner.removeFromTop(16), juce::Justification::centredLeft);

    inner.removeFromTop(4);

    // Interactive section blueprint strip
    if (!cachedBlueprint.empty())
    {
        auto planStrip = inner.removeFromBottom(22);
        inner.removeFromBottom(4);
        int totalBars = 0;
        for (const auto& sec : cachedBlueprint)
            totalBars += juce::jmax(2, sec.lengthBars);

        if (totalBars > 0)
        {
            int x = planStrip.getX();
            for (size_t i = 0; i < cachedBlueprint.size(); ++i)
            {
                const auto& sec = cachedBlueprint[i];
                const int w = (i + 1 == cachedBlueprint.size())
                    ? (planStrip.getRight() - x)
                    : juce::jmax(26, planStrip.getWidth() * sec.lengthBars / totalBars);
                juce::Rectangle<int> seg(x, planStrip.getY(), juce::jmax(20, w - 2), planStrip.getHeight());
                blueprintHits.push_back({ seg, static_cast<int>(i) });

                const juce::Colour segCol = (sec.type == plasticgen::ComposeSectionType::DropChorus)
                    ? accentColour.withAlpha(0.32f)
                    : (sec.type == plasticgen::ComposeSectionType::Build)
                        ? accentColour.withAlpha(0.18f)
                        : raisedColour;
                g.setColour(segCol);
                g.fillRoundedRectangle(seg.toFloat(), 3.0f);
                g.setColour(lineColour);
                g.drawRoundedRectangle(seg.toFloat(), 3.0f, 1.0f);
                g.setColour(textColour);
                g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
                const juce::String label = juce::String(plasticgen::getSectionName(sec.type)).substring(0, 5)
                                         + " " + juce::String(sec.lengthBars) + "b";
                g.drawText(label, seg, juce::Justification::centred, true);
                x += w;
            }
        }
    }

    if (cachedMaxSection < 0)
    {
        g.setColour(dimColour);
        g.setFont(juce::Font(juce::FontOptions(10.5f)));
        g.drawText("Press Play to populate energy chart.", inner, juce::Justification::centred);
        return;
    }

    const int barsToShow = juce::jmax(8, juce::jmin(plasticgen::kMaxSections, cachedMaxSection + 1));
    float maxVal = 0.001f;
    for (int i = 0; i < barsToShow; ++i)
        maxVal = juce::jmax(maxVal, cachedTimeline[static_cast<size_t>(i)]);

    const float barW = static_cast<float>(inner.getWidth()) / static_cast<float>(barsToShow);
    for (int i = 0; i < barsToShow; ++i)
    {
        const float norm = juce::jlimit(0.04f, 1.0f, cachedTimeline[static_cast<size_t>(i)] / maxVal);
        const float h = static_cast<float>(inner.getHeight() - 4) * norm;
        const float x = static_cast<float>(inner.getX()) + static_cast<float>(i) * barW + 1.0f;
        const float y = static_cast<float>(inner.getBottom() - 2) - h;
        g.setColour(accentColour.withAlpha(0.35f + 0.65f * norm));
        g.fillRoundedRectangle(x, y, juce::jmax(2.0f, barW - 2.0f), h, 2.0f);
    }
}

void PlasticGenView::drawMasterPanel(juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour(panelColour);
    g.fillRoundedRectangle(area.toFloat(), 6.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(area.toFloat(), 6.0f, 1.0f);

    auto inner = area.reduced(12, 8);
    g.setColour(textColour);
    g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    const juce::String limStr = cachedMaster.limiterActive
        ? ("LIMITER ON (" + juce::String(cachedMaster.cmdCeilingDb, 1) + " dBTP)")
        : "LIMITER STANDBY";
    g.drawText("MASTER BUS  |  " + limStr, inner.removeFromTop(18), juce::Justification::centredLeft);

    inner.removeFromTop(4);
    const int rowH = 18;
    drawMeterBar(g, inner.removeFromTop(rowH), cachedMaster.bandSubDb, accentColour.withAlpha(0.85f), "SUB <100");
    drawMeterBar(g, inner.removeFromTop(rowH), cachedMaster.bandLowMidDb, accentColour.withAlpha(0.75f), "LM 100-400");
    drawMeterBar(g, inner.removeFromTop(rowH), cachedMaster.bandHighMidDb, accentColour.withAlpha(0.65f), "HM 400-3k");
    drawMeterBar(g, inner.removeFromTop(rowH), cachedMaster.bandHighDb, accentColour.withAlpha(0.95f), "AIR >3k");

    inner.removeFromTop(4);
    g.setColour(dimColour);
    g.setFont(juce::Font(juce::FontOptions(10.2f)));
    const juce::String summary =
        "LUFS " + (cachedMaster.shortTermLufs <= -69.0f ? "--" : juce::String(cachedMaster.shortTermLufs, 1))
        + "  |  RMS " + (cachedMaster.rmsDb <= -89.0f ? "--" : juce::String(cachedMaster.rmsDb, 1))
        + "  |  PK " + (cachedMaster.peakDb <= -89.0f ? "--" : juce::String(cachedMaster.peakDb, 1))
        + "  |  CREST " + juce::String(cachedMaster.crestDb, 1)
        + "  |  C " + juce::String(cachedMaster.stereoCorrelation, 2)
        + "  |  W " + juce::String(cachedMaster.stereoWidth, 2);
    g.drawText(summary, inner.removeFromTop(16), juce::Justification::centredLeft);
}

void PlasticGenView::drawSuggestionsPanel(juce::Graphics& g, juce::Rectangle<int> area)
{
    applyHits.clear();
    g.setColour(panelColour);
    g.fillRoundedRectangle(area.toFloat(), 6.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(area.toFloat(), 6.0f, 1.0f);

    auto inner = area.reduced(12, 8);
    g.setColour(textColour);
    g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    g.drawText("ANALYSIS & SUGGESTIONS", inner.removeFromTop(18), juce::Justification::centredLeft);
    inner.removeFromTop(6);

    if (cachedSuggestions.empty())
    {
        g.setColour(dimColour);
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.drawText("No active warnings.", inner, juce::Justification::centred);
        return;
    }

    for (size_t idx = 0; idx < cachedSuggestions.size(); ++idx)
    {
        if (inner.getHeight() < 34)
            break;

        const auto& item = cachedSuggestions[idx];
        auto card = inner.removeFromTop(44);
        inner.removeFromTop(5);

        g.setColour(raisedColour);
        g.fillRoundedRectangle(card.toFloat(), 4.0f);

        juce::Colour tagCol = accentColour;
        const char* tagText = "MIX";
        if (item.category == plasticgen::SuggestionItem::Category::Arrangement)
        {
            tagCol = juce::Colour(0xff4da3ff);
            tagText = "ARR";
        }
        else if (item.category == plasticgen::SuggestionItem::Category::Mastering)
        {
            tagCol = juce::Colour(0xffb57bff);
            tagText = "MST";
        }

        auto stripe = card.removeFromLeft(4);
        g.setColour(tagCol);
        g.fillRoundedRectangle(stripe.toFloat(), 2.0f);

        if (item.action != plasticgen::SuggestionItem::ActionKind::None)
        {
            auto btnRect = card.removeFromRight(60).reduced(6, 10);
            applyHits.push_back({ btnRect, static_cast<int>(idx) });
            g.setColour(accentColour.withAlpha(0.85f));
            g.fillRoundedRectangle(btnRect.toFloat(), 3.0f);
            g.setColour(accentColour.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white);
            g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
            g.drawText("APPLY", btnRect, juce::Justification::centred, false);
        }

        auto textArea = card.reduced(8, 4);
        auto topLine = textArea.removeFromTop(16);
        g.setColour(tagCol);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText(tagText, topLine.removeFromLeft(30), juce::Justification::centredLeft);

        g.setColour(textColour);
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText(item.title, topLine, juce::Justification::centredLeft);

        g.setColour(dimColour);
        g.setFont(juce::Font(juce::FontOptions(10.2f)));
        g.drawText(item.detail, textArea, juce::Justification::centredLeft, true);
    }
}

void PlasticGenView::paint(juce::Graphics& g)
{
    g.fillAll(bgColour);

    g.setColour(panelColour);
    g.fillRect(0, 0, getWidth(), 44);
    g.setColour(lineColour);
    g.fillRect(0, 43, getWidth(), 1);

    if (!laneHeaderRect.isEmpty())
    {
        auto laneFrame = laneHeaderRect.withBottom(laneViewport.getBottom() + 4);
        g.setColour(panelColour);
        g.fillRoundedRectangle(laneFrame.toFloat(), 6.0f);
        g.setColour(lineColour);
        g.drawRoundedRectangle(laneFrame.toFloat(), 6.0f, 1.0f);

        g.setColour(textColour);
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText("LANES  (ROLE  |  TELEMETRY  |  AUTO-CORRECT)",
                   laneHeaderRect.reduced(12, 0), juce::Justification::centredLeft);
    }

    drawTimelinePanel(g, timelineRect);
    drawMasterPanel(g, masterRect);
    drawSuggestionsPanel(g, suggestionsRect);

    g.setColour(panelColour);
    g.fillRoundedRectangle(composerBarRect.toFloat(), 6.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(composerBarRect.toFloat(), 6.0f, 1.0f);
}

void PlasticGenView::resized()
{
    auto bounds = getLocalBounds();
    auto topBar = bounds.removeFromTop(44).reduced(12, 7);

    titleLabel.setBounds(topBar.removeFromLeft(110));
    genreLabel.setBounds(topBar.removeFromLeft(46));
    genreBox.setBounds(topBar.removeFromLeft(130));
    topBar.removeFromLeft(10);
    purposeLabel.setBounds(topBar.removeFromLeft(50));
    purposeBox.setBounds(topBar.removeFromLeft(164));
    topBar.removeFromLeft(12);
    liveToggle.setBounds(topBar.removeFromLeft(122));
    autoCorrectToggle.setBounds(topBar.removeFromLeft(124));

    resetTimelineBtn.setBounds(topBar.removeFromRight(116));
    topBar.removeFromRight(6);
    analyzeBtn.setBounds(topBar.removeFromRight(108));

    auto body = bounds.reduced(12, 10);
    composerBarRect = body.removeFromBottom(112);
    body.removeFromBottom(10);

    auto cbAll = composerBarRect.reduced(12, 8);
    auto cb = cbAll.removeFromTop(30);
    composerLabel.setBounds(cb.removeFromLeft(78));
    composeModeBox.setBounds(cb.removeFromLeft(122));
    cb.removeFromLeft(8);
    moodLabel.setBounds(cb.removeFromLeft(42));
    moodBox.setBounds(cb.removeFromLeft(110));
    cb.removeFromLeft(8);
    durationLabel.setBounds(cb.removeFromLeft(50));
    durationBox.setBounds(cb.removeFromLeft(122));
    cb.removeFromLeft(8);
    templateBox.setBounds(cb.removeFromLeft(168));
    cb.removeFromLeft(10);
    composeBtn.setBounds(cb.removeFromLeft(168));
    cb.removeFromLeft(12);
    composerStatusLabel.setBounds(cb);

    cbAll.removeFromTop(6);
    auto sb = cbAll.removeFromTop(24);
    intensityLabel.setBounds(sb.removeFromLeft(72));
    intensitySlider.setBounds(sb.removeFromLeft(142));
    sb.removeFromLeft(12);
    variationLabel.setBounds(sb.removeFromLeft(72));
    variationSlider.setBounds(sb.removeFromLeft(142));
    sb.removeFromLeft(14);
    theoryKeyLabel.setBounds(sb.removeFromLeft(28));
    theoryKeyBox.setBounds(sb.removeFromLeft(94));
    sb.removeFromLeft(10);
    theoryScaleLabel.setBounds(sb.removeFromLeft(42));
    theoryScaleBox.setBounds(sb.removeFromLeft(138));
    sb.removeFromLeft(12);
    intensityHintLabel.setBounds(sb);

    cbAll.removeFromTop(6);
    auto bb = cbAll.removeFromTop(28);
    brainLabel.setBounds(bb.removeFromLeft(84));
    loadBrainBtn.setBounds(bb.removeFromLeft(108));
    bb.removeFromLeft(6);
    saveBrainBtn.setBounds(bb.removeFromLeft(108));
    bb.removeFromLeft(6);
    clearBrainBtn.setBounds(bb.removeFromLeft(108));
    bb.removeFromLeft(10);
    mixBusBtn.setBounds(bb.removeFromLeft(122));
    bb.removeFromLeft(12);
    brainStatusLabel.setBounds(bb);

    const int leftW = juce::jlimit(440, 620, body.getWidth() * 48 / 100);
    auto leftCol = body.removeFromLeft(leftW);
    body.removeFromLeft(10);

    laneHeaderRect = leftCol.removeFromTop(28);
    laneViewport.setBounds(leftCol.reduced(4, 2));

    const int holderW = juce::jmax(420, laneViewport.getWidth() - 12);
    const int rowH = 34;
    laneListHolder.setSize(holderW, juce::jmax(1, static_cast<int>(laneRows.size()) * rowH));
    for (size_t i = 0; i < laneRows.size(); ++i)
        laneRows[i]->setBounds(0, static_cast<int>(i) * rowH, holderW, rowH);

    timelineRect = body.removeFromTop(120);
    body.removeFromTop(8);
    masterRect = body.removeFromTop(126);
    body.removeFromTop(8);
    suggestionsRect = body;
}

} // namespace studio
