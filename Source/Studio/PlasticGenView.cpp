#include "PlasticGenView.h"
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

    resetTimelineBtn.setTooltip("Clear energy timeline");
    resetTimelineBtn.onClick = [this]
    {
        engine.getPlasticGen().resetTimeline();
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
    };
    addAndMakeVisible(durationBox);

    templateBox.addItem("Quick Sketch (32 Bars)", 1);
    templateBox.addItem("Standard Song (64 Bars)", 2);
    templateBox.addItem("Club Extended (96 Bars)", 3);
    templateBox.setSelectedId(2, juce::dontSendNotification);
    templateBox.setTooltip("Song structure template");
    addAndMakeVisible(templateBox);

    composeBtn.setTooltip("Arrange lanes into full song");
    composeBtn.onClick = [this]
    {
        const auto genre = engine.getPlasticGen().getGenre();
        const auto tmpl = static_cast<plasticgen::ComposeTemplate>(
            juce::jlimit(0, 2, templateBox.getSelectedId() - 1));
        const bool ok = engine.getPlasticGen().composeArrangement(engine, genre, tmpl);
        if (ok)
        {
            composerStatusLabel.setText("Composed onto Arranger (Ctrl+Z to undo).", juce::dontSendNotification);
            if (onArrangementComposed)
                onArrangementComposed();
        }
        else
        {
            composerStatusLabel.setText("Add at least one cell on any lane or SEQ slot first.", juce::dontSendNotification);
        }
    };
    addAndMakeVisible(composeBtn);

    composerStatusLabel.setText("Uses each lane's first cell (or SEQ slot) to build a full song on the Arranger.",
                                juce::dontSendNotification);
    composerStatusLabel.setFont(juce::Font(juce::FontOptions(11.0f)));
    addAndMakeVisible(composerStatusLabel);

    cachedTimeline.fill(0.0f);
    rebuildLaneRows();
    startTimer(350);
}

PlasticGenView::~PlasticGenView()
{
    stopTimer();
}

void PlasticGenView::refreshLanes()
{
    rebuildLaneRows();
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

        row->statsLabel.setFont(juce::Font(juce::FontOptions(10.5f)));
        row->statsLabel.setColour(juce::Label::textColourId, dimColour);
        row->addAndMakeVisible(row->statsLabel);

        row->cmdLabel.setFont(juce::Font(juce::FontOptions(10.5f)));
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
    for (auto* lbl : { &genreLabel, &purposeLabel, &moodLabel, &durationLabel, &composerStatusLabel })
        lbl->setColour(juce::Label::textColourId, dimColour);

    for (auto* box : { &genreBox, &purposeBox, &moodBox, &durationBox, &templateBox })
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

    for (auto* btn : { &analyzeBtn, &resetTimelineBtn })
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
            ? "RMS -- | PK -- | CORR --"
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
    cachedComposePlan = pg.getLastComposePlan();

    repaint();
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
    g.setColour(panelColour);
    g.fillRoundedRectangle(area.toFloat(), 6.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(area.toFloat(), 6.0f, 1.0f);

    auto inner = area.reduced(12, 8);
    g.setColour(textColour);
    g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    g.drawText("4-BAR SECTION ENERGY TIMELINE", inner.removeFromTop(18), juce::Justification::centredLeft);

    inner.removeFromTop(6);
    if (!cachedComposePlan.empty())
    {
        auto planStrip = inner.removeFromBottom(16);
        inner.removeFromBottom(3);
        int totalBars = 0;
        for (const auto& sec : cachedComposePlan)
            totalBars += sec.lengthBars;
        if (totalBars > 0)
        {
            int x = planStrip.getX();
            for (size_t i = 0; i < cachedComposePlan.size(); ++i)
            {
                const auto& sec = cachedComposePlan[i];
                const int w = (i + 1 == cachedComposePlan.size())
                    ? (planStrip.getRight() - x)
                    : juce::jmax(18, planStrip.getWidth() * sec.lengthBars / totalBars);
                juce::Rectangle<int> seg(x, planStrip.getY(), w - 2, planStrip.getHeight());
                g.setColour(raisedColour);
                g.fillRoundedRectangle(seg.toFloat(), 2.0f);
                g.setColour(dimColour);
                g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
                g.drawText(plasticgen::getSectionName(sec.type), seg, juce::Justification::centred, true);
                x += w;
            }
        }
    }
    if (cachedMaxSection < 0)
    {
        g.setColour(dimColour);
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.drawText("Press Play to populate the 4-bar section energy chart.", inner, juce::Justification::centred);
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
        const float h = static_cast<float>(inner.getHeight() - 14) * norm;
        const float x = static_cast<float>(inner.getX()) + static_cast<float>(i) * barW + 1.0f;
        const float y = static_cast<float>(inner.getBottom() - 14) - h;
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
    g.setFont(juce::Font(juce::FontOptions(10.5f)));
    const juce::String summary = "RMS " + (cachedMaster.rmsDb <= -89.0f ? "--" : juce::String(cachedMaster.rmsDb, 1))
        + " dB   |   PK " + (cachedMaster.peakDb <= -89.0f ? "--" : juce::String(cachedMaster.peakDb, 1))
        + " dB   |   CREST " + juce::String(cachedMaster.crestDb, 1)
        + " dB   |   CORR " + juce::String(cachedMaster.stereoCorrelation, 2)
        + "   |   WIDTH " + juce::String(cachedMaster.stereoWidth, 2);
    g.drawText(summary, inner.removeFromTop(16), juce::Justification::centredLeft);
}

void PlasticGenView::drawSuggestionsPanel(juce::Graphics& g, juce::Rectangle<int> area)
{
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

    for (const auto& item : cachedSuggestions)
    {
        if (inner.getHeight() < 34)
            break;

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

    // Header bar background
    g.setColour(panelColour);
    g.fillRect(0, 0, getWidth(), 44);
    g.setColour(lineColour);
    g.fillRect(0, 43, getWidth(), 1);

    // Left lane panel frame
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

    // Bottom composer bar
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
    composerBarRect = body.removeFromBottom(48);
    body.removeFromBottom(10);

    auto cb = composerBarRect.reduced(12, 8);
    composerLabel.setBounds(cb.removeFromLeft(84));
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

    // Right column: Timeline, Master Bus, Suggestions
    timelineRect = body.removeFromTop(108);
    body.removeFromTop(8);
    masterRect = body.removeFromTop(126);
    body.removeFromTop(8);
    suggestionsRect = body;
}

} // namespace studio
