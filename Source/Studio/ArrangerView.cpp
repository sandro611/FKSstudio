#include "ArrangerView.h"

namespace studio
{
namespace
{
juce::Colour laneTypeColour(LaneType type)
{
    switch (type)
    {
        case LaneType::tracker: return juce::Colour(0xff4caf50); // Green
        case LaneType::audio:   return juce::Colour(0xffe6c229); // Yellow
        case LaneType::midi:    return juce::Colour(0xff64b5f6); // Blue
        case LaneType::vst:     return juce::Colour(0xffba68c8); // Purple
        case LaneType::dusty:   return juce::Colour(0xffe07a5f); // Warm Dusty coral
    }
    return accent;
}

void eraseOverlappingClips(ClipList& list, const Clip& incoming, int ignoreId = -1)
{
    list.erase(std::remove_if(list.begin(), list.end(), [&](const Clip& other)
    {
        if (other.id == ignoreId)
            return false;
        return other.startBeat < incoming.endBeat() && incoming.startBeat < other.endBeat();
    }), list.end());
}

std::vector<MidiNote> mergeMidiNoteLists(const std::vector<MidiNote>& dst,
                                         const std::vector<MidiNote>& src)
{
    std::vector<MidiNote> merged = dst;
    int nextId = 1;
    for (const auto& n : merged)
        nextId = juce::jmax(nextId, n.id + 1);

    for (const auto& n : src)
    {
        bool duplicate = false;
        for (const auto& existing : merged)
        {
            if (existing.note == n.note && std::abs(existing.startBeat - n.startBeat) < 0.02)
            {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
        {
            MidiNote copy = n;
            copy.id = nextId++;
            merged.push_back(copy);
        }
    }

    std::sort(merged.begin(), merged.end(), [](const MidiNote& a, const MidiNote& b)
    {
        if (std::abs(a.startBeat - b.startBeat) > 1.0e-6)
            return a.startBeat < b.startBeat;
        return a.note < b.note;
    });
    return merged;
}

int mergeTrackerPatterns(FrankensteinAudioProcessor& proc, int dstPattern, int srcPattern)
{
    if (dstPattern == srcPattern)
        return dstPattern;

    // Pick a free pattern when available so other clips referencing dstPattern stay untouched.
    int outPattern = dstPattern;
    for (int p = 0; p < FrankensteinAudioProcessor::patternCount; ++p)
    {
        if (p == dstPattern || p == srcPattern)
            continue;
        bool any = false;
        for (int ch = 0; ch < FrankensteinAudioProcessor::channelCount && !any; ++ch)
            if (proc.trackHasDataInPattern(p, ch))
                any = true;
        if (!any)
        {
            outPattern = p;
            break;
        }
    }

    const int len = proc.getPatternLength();
    for (int line = 0; line < len; ++line)
    {
        if (outPattern != dstPattern)
        {
            for (int ch = 0; ch < FrankensteinAudioProcessor::channelCount; ++ch)
                proc.setCell(outPattern, ch, line, proc.getCell(dstPattern, ch, line));
        }

        for (int ch = 0; ch < FrankensteinAudioProcessor::channelCount; ++ch)
        {
            const auto srcCell = proc.getCell(srcPattern, ch, line);
            if (srcCell.note < 0)
                continue;

            const auto dstCell = proc.getCell(outPattern, ch, line);
            if (dstCell.note == srcCell.note)
                continue; // Same note already present: keep once.

            if (dstCell.note < 0)
            {
                proc.setCell(outPattern, ch, line, srcCell);
            }
            else
            {
                // Different note at same track & line: place on first free track on this line.
                for (int alt = 0; alt < FrankensteinAudioProcessor::channelCount; ++alt)
                {
                    if (proc.getCell(outPattern, alt, line).note < 0)
                    {
                        proc.setCell(outPattern, alt, line, srcCell);
                        break;
                    }
                }
            }
        }
    }
    return outPattern;
}

struct ArrangerRow
{
    int laneIndex = -1;
    int subTrack = -1; // -1 = main lane row, 0..7 = Tracker sub-lane
    int y = 0;
    int height = 0;
};

std::vector<ArrangerRow> buildArrangerRows(const StudioEngine& engine)
{
    std::vector<ArrangerRow> rows;
    int y = TimelineCanvas::rulerHeight;
    const int nLanes = engine.getNumLanes();
    for (int i = 0; i < nLanes; ++i)
    {
        rows.push_back({ i, -1, y, TimelineCanvas::laneHeight });
        y += TimelineCanvas::laneHeight;
        if (const auto* lane = engine.getLane(i); lane != nullptr && lane->type == LaneType::tracker && lane->processor != nullptr)
        {
            for (int ch = 0; ch < FrankensteinAudioProcessor::channelCount; ++ch)
            {
                if (lane->processor->trackHasData(ch))
                {
                    rows.push_back({ i, ch, y, TimelineCanvas::subLaneHeight });
                    y += TimelineCanvas::subLaneHeight;
                }
            }
        }
    }
    return rows;
}

int totalRowsHeight(const std::vector<ArrangerRow>& rows)
{
    if (rows.empty())
        return TimelineCanvas::rulerHeight;
    return rows.back().y + rows.back().height;
}

int mainLaneY(const std::vector<ArrangerRow>& rows, int laneIndex)
{
    for (const auto& r : rows)
        if (r.laneIndex == laneIndex && r.subTrack < 0)
            return r.y;
    return TimelineCanvas::rulerHeight + laneIndex * TimelineCanvas::laneHeight;
}

int rowIndexAtY(const std::vector<ArrangerRow>& rows, int y)
{
    for (size_t i = 0; i < rows.size(); ++i)
        if (y >= rows[i].y && y < rows[i].y + rows[i].height)
            return static_cast<int>(i);
    return -1;
}

uint64_t computeSubTrackSignature(const StudioEngine& engine)
{
    uint64_t sig = 14695981039346656037ULL;
    const int nLanes = engine.getNumLanes();
    for (int i = 0; i < nLanes; ++i)
    {
        const auto* lane = engine.getLane(i);
        uint8_t mask = 0;
        if (lane != nullptr && lane->type == LaneType::tracker && lane->processor != nullptr)
            for (int ch = 0; ch < FrankensteinAudioProcessor::channelCount; ++ch)
                if (lane->processor->trackHasData(ch))
                    mask |= static_cast<uint8_t>(1u << ch);
        sig ^= static_cast<uint64_t>(mask);
        sig *= 1099511628211ULL;
    }
    return sig;
}
} // namespace

namespace
{
juce::String patternText(int pattern)
{
    return juce::String(pattern + 1).paddedLeft('0', 2);
}

bool patternHasContent(FrankensteinAudioProcessor& processor, int pattern)
{
    const int length = processor.getPatternLength();
    for (int track = 0; track < FrankensteinAudioProcessor::channelCount; ++track)
    {
        for (int line = 0; line < length; ++line)
        {
            const auto cell = processor.getCell(pattern, track, line);
            if (cell.note >= 0 || cell.command.command != FrankensteinAudioProcessor::CmdNone)
                return true;
        }
    }
    return false;
}
}

//  ---- Timeline ---------------------------------------------------------------------------------

int TimelineCanvas::currentTimelineBeats() const
{
    double maxBeat = engine.getEffectiveTimelineBeats();
    if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
    {
        const double viewRightBeat = beatAtX(viewport->getViewArea().getRight());
        if (viewRightBeat + 64.0 > maxBeat)
            maxBeat = std::ceil((viewRightBeat + 128.0) / 64.0) * 64.0;
    }
    return juce::jlimit(timelineBeats, maxTimelineBeats, static_cast<int>(std::ceil(maxBeat)));
}

TimelineCanvas::TimelineCanvas(StudioEngine& engineToUse) : engine(engineToUse)
{
    setWantsKeyboardFocus(true);
    setSize(juce::roundToInt(timelineBeats * pixelsPerBeat), rulerHeight + laneHeight);
    startTimerHz(30);
}

void TimelineCanvas::refreshSize()
{
    const auto rows = buildArrangerRows(engine);
    const int totalBeats = currentTimelineBeats();
    const int targetW = juce::roundToInt(totalBeats * pixelsPerBeat);
    const int targetH = juce::jmax(rulerHeight + laneHeight, totalRowsHeight(rows)) + 48;
    shownSubTrackSig = computeSubTrackSignature(engine);
    if (getWidth() != targetW || getHeight() != targetH)
        setSize(targetW, targetH);
    repaint();
}

void TimelineCanvas::timerCallback()
{
    if (!isShowing())
        return;

    const uint64_t curSubSig = computeSubTrackSignature(engine);
    if (curSubSig != shownSubTrackSig)
    {
        shownSubTrackSig = curSubSig;
        if (onSubLanesChanged)
            onSubLanesChanged();
        else
            refreshSize();
        return;
    }

    if (shownTheme != currentColourTheme || shownAccent != accent || shownLaneCount != engine.getNumLanes())
    {
        shownTheme = currentColourTheme;
        shownAccent = accent;
        shownLaneCount = engine.getNumLanes();
        repaint();
        return;
    }

    // Auto-expand infinite timeline as user scrolls or playhead advances right.
    const int desiredW = juce::roundToInt(currentTimelineBeats() * pixelsPerBeat);
    if (desiredW > getWidth())
        setSize(desiredW, getHeight());

    const auto x = xForBeat(engine.getPositionBeats());
    if (x != shownPlayheadX)
    {
        // Repaint vertical playhead line plus ruler area wide enough for the hh:mm:ss.mmm badge.
        repaint(juce::jmax(0, shownPlayheadX - 2), 0, 5, getHeight());
        repaint(juce::jmax(0, shownPlayheadX - 96), 0, 196, rulerHeight);
        repaint(juce::jmax(0, x - 2), 0, 5, getHeight());
        repaint(juce::jmax(0, x - 96), 0, 196, rulerHeight);
        shownPlayheadX = x;

        if (engine.isPlaying())
        {
            if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
            {
                const auto visible = viewport->getViewArea();
                if (x > visible.getRight() - 30 || x < visible.getX())
                    viewport->setViewPosition(juce::jmax(0, x - 60), viewport->getViewPositionY());
            }
        }
    }
}

void TimelineCanvas::paint(juce::Graphics& g)
{
    const auto clip = g.getClipBounds();
    g.fillAll(background);

    const auto laneCount = engine.getNumLanes();
    const auto firstBeat = juce::jmax(0, static_cast<int>(std::floor(beatAtX(clip.getX()))));
    const auto lastBeat = juce::jmin(currentTimelineBeats(), static_cast<int>(std::ceil(beatAtX(clip.getRight()))) + 1);

    // Ruler.
    g.setColour(panel);
    g.fillRect(clip.getX(), 0, clip.getWidth(), rulerHeight);

    // Loop selection band across ruler and subtle vertical tint over lanes.
    {
        const double lStart = engine.getLoopStartBeat();
        const double lEnd = engine.getLoopEndBeat();
        const bool lOn = engine.isLoopEnabled();
        const int lx0 = xForBeat(lStart);
        const int lx1 = xForBeat(lEnd);
        if (lx1 > lx0)
        {
            const juce::Colour bandCol = lOn ? accent : dimText;
            g.setColour(bandCol.withAlpha(lOn ? 0.30f : 0.16f));
            g.fillRect(lx0, 0, lx1 - lx0, rulerHeight - 1);
            g.setColour(bandCol.withAlpha(lOn ? 0.07f : 0.02f));
            const int loopRowsBottom = totalRowsHeight(buildArrangerRows(engine));
            g.fillRect(lx0, rulerHeight, lx1 - lx0, juce::jmax(0, loopRowsBottom - rulerHeight));

            g.setColour(bandCol.withAlpha(lOn ? 0.95f : 0.55f));
            g.fillRect(lx0, 0, 2, rulerHeight);
            g.fillRect(lx1 - 2, 0, 2, rulerHeight);
            g.fillRect(lx0, 0, lx1 - lx0, 2);

            // Start / End triangular marker flags.
            juce::Path startFlag;
            startFlag.addTriangle(static_cast<float>(lx0), 2.0f,
                                  static_cast<float>(lx0 + 9), 2.0f,
                                  static_cast<float>(lx0), 12.0f);
            g.fillPath(startFlag);

            juce::Path endFlag;
            endFlag.addTriangle(static_cast<float>(lx1), 2.0f,
                                  static_cast<float>(lx1 - 9), 2.0f,
                                  static_cast<float>(lx1), 12.0f);
            g.fillPath(endFlag);
        }
    }

    g.setColour(lineColour);
    g.drawHorizontalLine(rulerHeight - 1, static_cast<float>(clip.getX()), static_cast<float>(clip.getRight()));

    // Lane rows and Tracker sub-lane rows.
    const auto rows = buildArrangerRows(engine);
    const int rowsBottom = totalRowsHeight(rows);
    for (const auto& r : rows)
    {
        if (r.subTrack >= 0)
        {
            g.setColour(background.darker(0.18f));
            g.fillRect(clip.getX(), r.y, clip.getWidth(), r.height);
            g.setColour(lineColour.withAlpha(0.45f));
            g.drawHorizontalLine(r.y + r.height - 1, static_cast<float>(clip.getX()), static_cast<float>(clip.getRight()));
        }
        else
        {
            if (r.laneIndex % 2 == 1)
            {
                g.setColour(panel.withAlpha(0.5f));
                g.fillRect(clip.getX(), r.y, clip.getWidth(), r.height);
            }
            g.setColour(lineColour);
            g.drawHorizontalLine(r.y + r.height - 1, static_cast<float>(clip.getX()), static_cast<float>(clip.getRight()));
        }
    }

    // Grid: a line per bar (respecting selected time signature), and per beat unit when zoomed in.
    const double barLen = engine.getBeatsPerBar();
    const double beatUnit = 4.0 / static_cast<double>(engine.getTimeSigDenominator());
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    if (pixelsPerBeat * beatUnit >= 14.0)
    {
        g.setColour(lineColour.withAlpha(0.6f));
        const double startSub = std::floor(static_cast<double>(firstBeat) / beatUnit) * beatUnit;
        for (double b = startSub; b <= static_cast<double>(lastBeat); b += beatUnit)
        {
            if (b < 0.0) continue;
            const auto x = xForBeat(b);
            g.drawVerticalLine(x, static_cast<float>(rulerHeight - 8),
                               static_cast<float>(rowsBottom));
        }
    }
    const int firstBar = juce::jmax(0, static_cast<int>(std::floor(static_cast<double>(firstBeat) / barLen)));
    const int lastBar = static_cast<int>(std::ceil(static_cast<double>(lastBeat) / barLen));
    for (int barIdx = firstBar; barIdx <= lastBar; ++barIdx)
    {
        const double b = static_cast<double>(barIdx) * barLen;
        const auto x = xForBeat(b);
        g.setColour(lineColour.brighter(0.25f));
        g.drawVerticalLine(x, 0.0f, static_cast<float>(rowsBottom));
        const int bar = barIdx + 1;
        if (pixelsPerBeat * barLen >= 26.0 || bar % 4 == 1)
        {
            g.setColour(dimText);
            g.drawText(juce::String(bar), x + 4, 0, 60, rulerHeight - 6, juce::Justification::centredLeft, false);
        }
    }

    // Clips.
    for (int lane = 0; lane < laneCount; ++lane)
    {
        auto* laneObject = engine.getLane(lane);
        if (laneObject == nullptr)
            continue;

        const auto colour = laneTypeColour(laneObject->type);
        for (const auto& c : *laneObject->getClips())
        {
            const auto x = xForBeat(c.startBeat);
            const auto w = juce::jmax(3, xForBeat(c.endBeat()) - x);
            if (x > clip.getRight() || x + w < clip.getX())
                continue;

            const auto area = clipRectFor(lane, c);
            const auto selected = isCellSelected(lane, c.id);

            g.setColour(colour.withAlpha(selected ? 0.42f : 0.24f));
            g.fillRoundedRectangle(area, 3.0f);
            g.setColour(selected ? colour : colour.withAlpha(0.7f));
            g.drawRoundedRectangle(area.reduced(0.5f), 3.0f, selected ? 1.8f : 1.1f);

            g.setColour(colour);
            g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
            juce::String title;
            if (laneObject->type == LaneType::audio || laneObject->type == LaneType::dusty)
            {
                title = c.audioFile.existsAsFile() ? c.audioFile.getFileNameWithoutExtension() : "AUDIO CELL";
                if (c.reverse) title += " [REV]";
                if (c.syncToTempo) title += " [SYNC]";
                else if (std::abs(c.stretchRatio - 1.0f) > 0.01f) title += " [" + juce::String(c.stretchRatio, 2) + "x]";
                if (std::abs(c.gain - 1.0f) > 0.01f) title += " G:" + juce::String(c.gain, 2);
            }
            else if (laneObject->type == LaneType::midi || laneObject->type == LaneType::vst)
            {
                title = c.name.isNotEmpty()
                    ? c.name
                    : (laneObject->type == LaneType::vst ? "VST CELL" : "MIDI CELL");
                if (!c.midiNotes.empty())
                    title += " (" + juce::String(static_cast<int>(c.midiNotes.size())) + ")";
            }
            else
            {
                title = "CELL " + patternText(c.pattern);
            }
            g.drawText(title, area.toNearestInt().reduced(7, 2), juce::Justification::topLeft, true);

            if ((laneObject->type == LaneType::midi || laneObject->type == LaneType::vst) && !c.midiNotes.empty())
            {
                const auto noteArea = area.reduced(4.0f, 0.0f).withTrimmedTop(15.0f).withTrimmedBottom(6.0f);
                if (noteArea.getHeight() > 4.0f && noteArea.getWidth() > 4.0f)
                {
                    int minN = 127, maxN = 0;
                    const double clipLenD = static_cast<double>(juce::jmax(1, c.lengthBeats));
                    bool anyVisible = false;
                    for (const auto& mn : c.midiNotes)
                    {
                        if (mn.startBeat >= clipLenD || mn.startBeat + mn.lengthBeats <= 0.0)
                            continue;
                        anyVisible = true;
                        minN = juce::jmin(minN, mn.note);
                        maxN = juce::jmax(maxN, mn.note);
                    }
                    if (anyVisible)
                    {
                        juce::Graphics::ScopedSaveState ss(g);
                        g.reduceClipRegion(noteArea.toNearestInt());
                        const float span = static_cast<float>(juce::jmax(12, maxN - minN + 2));
                        const float clipLenF = static_cast<float>(clipLenD);
                        g.setColour(colour.withAlpha(0.90f));
                        for (const auto& mn : c.midiNotes)
                        {
                            const double nStart = juce::jmax(0.0, mn.startBeat);
                            const double nEnd = juce::jmin(clipLenD, mn.startBeat + mn.lengthBeats);
                            if (nEnd <= nStart)
                                continue;
                            const float nx = noteArea.getX() + (static_cast<float>(nStart) / clipLenF) * noteArea.getWidth();
                            const float rightX = noteArea.getX() + (static_cast<float>(nEnd) / clipLenF) * noteArea.getWidth();
                            const float maxAvail = noteArea.getRight() - nx;
                            if (maxAvail <= 0.0f)
                                continue;
                            const float nw = juce::jlimit(1.5f, maxAvail, rightX - nx);
                            const float nyNorm = 1.0f - (static_cast<float>(mn.note - minN + 1) / span);
                            const float ny = noteArea.getY() + nyNorm * (noteArea.getHeight() - 3.0f);
                            g.fillRoundedRectangle(nx, ny, nw, 3.0f, 1.0f);
                        }
                    }
                }
            }
            else if ((laneObject->type == LaneType::audio || laneObject->type == LaneType::dusty) && c.audioData != nullptr && c.audioData->getNumSamples() > 0)
            {
                const auto waveArea = area.reduced(4.0f, 0.0f).withTrimmedTop(15.0f).withTrimmedBottom(11.0f);
                const int total = c.audioData->getNumSamples();
                const int numCh = c.audioData->getNumChannels();
                if (total > 0 && numCh > 0 && waveArea.getWidth() >= 1.0f && waveArea.getHeight() >= 2.0f)
                {
                    const float* dL = c.audioData->getReadPointer(0);
                    const float* dR = numCh > 1 ? c.audioData->getReadPointer(1) : dL;
                    const bool hasActiveWarp = std::any_of(c.warpMarkers.begin(), c.warpMarkers.end(),
                                                           [](const Clip::WarpMarker& m) { return m.active; });
                    int64_t offsetStart = 0;
                    if (!hasActiveWarp && c.audioSampleRate > 0.0 && c.audioOffsetSeconds > 0.0)
                        offsetStart = juce::jlimit<int64_t>(0, total - 1,
                                                            static_cast<int64_t>(std::llround(c.audioOffsetSeconds * c.audioSampleRate)));
                    const int64_t playable = std::max<int64_t>(1, static_cast<int64_t>(total) - offsetStart);

                    const float midY = waveArea.getCentreY();
                    const float halfH = waveArea.getHeight() * 0.45f;
                    const int cols = juce::jmax(1, static_cast<int>(waveArea.getWidth()));
                    const int baseX = static_cast<int>(waveArea.getX());
                    g.setColour(colour.withAlpha(0.85f));
                    for (int col = 0; col < cols; ++col)
                    {
                        int64_t rel0 = (static_cast<int64_t>(col) * playable) / cols;
                        int64_t rel1 = (static_cast<int64_t>(col + 1) * playable) / cols;
                        if (rel1 <= rel0)
                            rel1 = std::min<int64_t>(playable, rel0 + 1);

                        int64_t s0 = offsetStart + rel0;
                        int64_t s1 = offsetStart + rel1;
                        if (c.reverse)
                        {
                            const int64_t r0 = static_cast<int64_t>(total) - s1;
                            const int64_t r1 = static_cast<int64_t>(total) - s0;
                            s0 = std::max<int64_t>(0, r0);
                            s1 = std::min<int64_t>(total, std::max<int64_t>(s0 + 1, r1));
                        }

                        const int64_t span = std::max<int64_t>(1, s1 - s0);
                        const int64_t stride = std::max<int64_t>(1, span / 32);
                        float peak = 0.0f;
                        for (int64_t i = s0; i < s1; i += stride)
                            peak = std::max(peak, 0.5f * (std::abs(dL[i]) + std::abs(dR[i])));
                        peak = juce::jmin(1.0f, peak * c.gain);
                        const float h = std::max(0.5f, peak * halfH);
                        g.drawVerticalLine(baseX + col, midY - h, midY + h);
                    }
                }
            }

            // Visual preview of the pattern as 8 rows of dots across the clip.
            const auto preview = area.reduced(6.0f, 0.0f).withTrimmedTop(15.0f).withTrimmedBottom(12.0f);
            if (laneObject->processor != nullptr && preview.getWidth() >= 8.0f && preview.getHeight() >= 10.0f)
            {
                const int patLen = juce::jlimit(1, FrankensteinAudioProcessor::lineCount,
                                                laneObject->processor->getPatternLength());
                const int clipLines = juce::jmax(1, c.lengthBeats * 4);
                const float rowH = preview.getHeight() / static_cast<float>(FrankensteinAudioProcessor::channelCount);
                const float dotR = juce::jlimit(1.1f, 2.2f, rowH * 0.36f);

                std::array<std::array<juce::uint8, FrankensteinAudioProcessor::lineCount>,
                           FrankensteinAudioProcessor::channelCount> dots {};
                for (int t = 0; t < FrankensteinAudioProcessor::channelCount; ++t)
                {
                    for (int l = 0; l < patLen; ++l)
                    {
                        const auto cell = laneObject->processor->getCell(c.pattern, t, l);
                        if (cell.note >= 0)
                            dots[static_cast<size_t>(t)][static_cast<size_t>(l)] = 2;
                        else if (cell.command.command != FrankensteinAudioProcessor::CmdNone)
                            dots[static_cast<size_t>(t)][static_cast<size_t>(l)] = 1;
                    }
                }

                const float pxPerLine = preview.getWidth() / static_cast<float>(clipLines);
                if (pxPerLine >= 3.2f)
                {
                    for (int t = 0; t < FrankensteinAudioProcessor::channelCount; ++t)
                    {
                        const float cy = preview.getY() + (static_cast<float>(t) + 0.5f) * rowH;
                        const auto tCol = trackColour(t);
                        for (int step = 0; step < clipLines; ++step)
                        {
                            const auto kind = dots[static_cast<size_t>(t)][static_cast<size_t>(step % patLen)];
                            if (kind == 0)
                                continue;
                            const float cx = preview.getX() + (static_cast<float>(step) + 0.5f) * pxPerLine;
                            g.setColour(kind == 2 ? tCol.withAlpha(0.92f) : commandColour.withAlpha(0.55f));
                            g.fillEllipse(cx - dotR, cy - dotR, dotR * 2.0f, dotR * 2.0f);
                        }
                    }
                }
                else
                {
                    const int cols = juce::jmax(1, static_cast<int>(preview.getWidth() / 3.2f));
                    const float colW = preview.getWidth() / static_cast<float>(cols);
                    for (int t = 0; t < FrankensteinAudioProcessor::channelCount; ++t)
                    {
                        const float cy = preview.getY() + (static_cast<float>(t) + 0.5f) * rowH;
                        const auto tCol = trackColour(t);
                        for (int col = 0; col < cols; ++col)
                        {
                            const int startLine = col * clipLines / cols;
                            const int endLine = juce::jmax(startLine + 1, (col + 1) * clipLines / cols);
                            juce::uint8 best = 0;
                            for (int step = startLine; step < endLine; ++step)
                            {
                                best = juce::jmax(best, dots[static_cast<size_t>(t)][static_cast<size_t>(step % patLen)]);
                                if (best == 2)
                                    break;
                            }
                            if (best == 0)
                                continue;
                            const float cx = preview.getX() + (static_cast<float>(col) + 0.5f) * colW;
                            g.setColour(best == 2 ? tCol.withAlpha(0.92f) : commandColour.withAlpha(0.55f));
                            g.fillEllipse(cx - dotR, cy - dotR, dotR * 2.0f, dotR * 2.0f);
                        }
                    }
                }
            }

            g.setColour(colour.withAlpha(0.7f));
            g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
            const auto bars = static_cast<double>(c.lengthBeats) / engine.getBeatsPerBar();
            g.drawText(juce::String(bars, bars == std::floor(bars) ? 0 : 2) + (bars == 1.0 ? " bar" : " bars"),
                       area.toNearestInt().reduced(7, 4), juce::Justification::bottomLeft, true);

            if (w > 12)
            {
                g.setColour(colour.withAlpha(0.8f));
                g.fillRect(juce::Rectangle<float>(area.getRight() - 4.0f, area.getY() + 8.0f, 2.0f, area.getHeight() - 16.0f));
            }

            // 4 Clip Iteration squares underneath tracker, midi, and vst clip rectangles.
            if (laneObject->type == LaneType::audio || laneObject->type == LaneType::dusty)
                continue;
            const double playBeat = engine.getPositionBeats();
            const bool isPlayingClip = engine.isPlaying()
                && playBeat >= static_cast<double>(c.startBeat) - 1.0e-9
                && playBeat < static_cast<double>(c.endBeat()) - 1.0e-9;
            int activeIter = -1;
            if (laneObject->type == LaneType::midi || laneObject->type == LaneType::vst)
            {
                activeIter = c.selectedIteration;
            }
            else if (isPlayingClip)
            {
                const double iterLen = static_cast<double>(c.lengthBeats) / static_cast<double>(Clip::iterationCount);
                activeIter = juce::jlimit(0, Clip::iterationCount - 1,
                                          static_cast<int>(std::floor((playBeat - static_cast<double>(c.startBeat)) / iterLen)));
            }

            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            for (int iter = 0; iter < Clip::iterationCount; ++iter)
            {
                const auto sq = iterationRectFor(lane, c, iter);
                if (sq.getWidth() < 4.0f)
                    continue;
                const bool customized = (laneObject->type == LaneType::tracker)
                    ? (laneObject->processor != nullptr && laneObject->processor->isClipIterationCustom(c.pattern, iter))
                    : c.iterationCustom[static_cast<size_t>(iter)];
                const bool active = (iter == activeIter);

                g.setColour(customized ? colour.withAlpha(0.60f) : panelRaised);
                g.fillRoundedRectangle(sq, 2.0f);
                g.setColour(active ? accent : (customized ? colour : colour.withAlpha(0.45f)));
                g.drawRoundedRectangle(sq.reduced(0.5f), 2.0f, active ? 1.5f : 1.0f);

                if (sq.getWidth() >= 12.0f)
                {
                    g.setColour(customized ? textColour : dimText);
                    g.drawText(juce::String(iter + 1), sq.toNearestInt(), juce::Justification::centred, false);
                }
            }
        }
    }

    // Tracker sub-lane clip previews (per-track routing activity).
    for (const auto& r : rows)
    {
        if (r.subTrack < 0)
            continue;
        auto* laneObject = engine.getLane(r.laneIndex);
        if (laneObject == nullptr || laneObject->processor == nullptr)
            continue;
        const bool muted = laneObject->processor->isTrackMuted(r.subTrack);
        const auto subCol = trackColour(r.subTrack).withAlpha(muted ? 0.35f : 1.0f);
        const int patLen = juce::jmax(1, laneObject->processor->getPatternLength());
        const auto subClips = laneObject->getClips();
        if (subClips == nullptr)
            continue;
        for (const auto& c : *subClips)
        {
            const bool isSubSel = (r.laneIndex == selectedSubLane
                                   && r.subTrack == selectedSubTrack
                                   && c.id == selectedSubClipId);
            const bool hasData = laneObject->processor->trackHasDataInPattern(c.pattern, r.subTrack);
            if (!hasData && !isSubSel)
                continue;
            const auto x = xForBeat(c.startBeat);
            const auto w = juce::jmax(3, xForBeat(c.endBeat()) - x);
            if (x > clip.getRight() || x + w < clip.getX())
                continue;
            const juce::Rectangle<float> subRect(static_cast<float>(x),
                                                 static_cast<float>(r.y + 3),
                                                 static_cast<float>(w - 1),
                                                 static_cast<float>(r.height - 6));
            if (!hasData)
            {
                g.setColour(accent.withAlpha(0.14f));
                g.fillRoundedRectangle(subRect, 2.5f);
                g.setColour(juce::Colours::white.withAlpha(0.90f));
                g.drawRoundedRectangle(subRect.reduced(0.5f), 2.5f, 1.8f);
                continue;
            }
            g.setColour(subCol.withAlpha(isSubSel ? 0.38f : (muted ? 0.10f : 0.22f)));
            g.fillRoundedRectangle(subRect, 2.5f);
            g.setColour(isSubSel ? juce::Colours::white : subCol.withAlpha(muted ? 0.35f : 0.72f));
            g.drawRoundedRectangle(subRect.reduced(0.5f), 2.5f, isSubSel ? 2.0f : 1.0f);

            // Mini step activity bars inside sub-lane clip.
            for (int line = 0; line < patLen; ++line)
            {
                const auto cell = laneObject->processor->getCell(c.pattern, r.subTrack, line);
                if (cell.note >= 0 || cell.command.command != FrankensteinAudioProcessor::CmdNone)
                {
                    const float t = static_cast<float>(line) / static_cast<float>(patLen);
                    const float sx = subRect.getX() + 2.0f + t * juce::jmax(1.0f, subRect.getWidth() - 4.0f);
                    const float sw = juce::jmax(1.5f, (subRect.getWidth() - 4.0f) / static_cast<float>(patLen) - 0.5f);
                    g.setColour(subCol.withAlpha(cell.note >= 0 ? 0.90f : 0.55f));
                    const float hFrac = cell.note >= 0 ? juce::jlimit(0.28f, 0.9f, cell.velocity / 127.0f) : 0.35f;
                    const float bh = (subRect.getHeight() - 4.0f) * hFrac;
                    g.fillRect(sx, subRect.getBottom() - 2.0f - bh, sw, bh);
                }
            }
        }
    }

    // File drag-and-drop highlight on target audio lane.
    if (fileDragActive && fileDropLane != -1)
    {
        const int yTop = (fileDropLane == -2)
            ? rowsBottom
            : mainLaneY(rows, fileDropLane);
        const int dropX = xForBeat(fileDropBeat);
        const juce::Rectangle<float> band(static_cast<float>(dropX), static_cast<float>(yTop + 2),
                                          static_cast<float>(juce::jmax(80, xForBeat(fileDropBeat + engine.getBeatsPerBar()) - dropX)),
                                          static_cast<float>(laneHeight - 4));
        g.setColour(accent.withAlpha(0.16f));
        g.fillRoundedRectangle(band, 4.0f);
        g.setColour(accent.withAlpha(0.90f));
        g.drawRoundedRectangle(band, 4.0f, 1.5f);
        g.drawVerticalLine(dropX, static_cast<float>(yTop), static_cast<float>(yTop + laneHeight));
        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        g.drawText(fileDropLane == -2 ? "DROP TO ADD AUDIO LANE" : "DROP AUDIO HERE",
                   band.toNearestInt().reduced(8, 0), juce::Justification::centredLeft, true);
    }

    // Playhead + real-time hh:mm:ss.mmm badge in ruler.
    const double playBeat = engine.getPositionBeats();
    const auto playhead = xForBeat(playBeat);
    g.setColour(accent);
    g.drawVerticalLine(playhead, 0.0f, static_cast<float>(getHeight()));
    juce::Path marker;
    marker.addTriangle(static_cast<float>(playhead - 6), 0.0f, static_cast<float>(playhead + 6), 0.0f,
                       static_cast<float>(playhead), 9.0f);
    g.fillPath(marker);

    const auto timeText = StudioEngine::formatTimeHMSM(playBeat, engine.getTempo());
    const int badgeW = 84;
    const int badgeH = 15;
    int badgeX = playhead + 6;
    if (badgeX + badgeW > getWidth() - 2)
        badgeX = juce::jmax(0, playhead - badgeW - 6);
    const juce::Rectangle<float> badge(static_cast<float>(badgeX), static_cast<float>(rulerHeight - badgeH - 2),
                                       static_cast<float>(badgeW), static_cast<float>(badgeH));
    g.setColour(accent);
    g.fillRoundedRectangle(badge, 3.0f);
    g.setColour(background);
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.drawText(timeText, badge.toNearestInt(), juce::Justification::centred, false);

    if (drag == Drag::marquee && !marqueeRect.isEmpty())
    {
        g.setColour(accent.withAlpha(0.16f));
        g.fillRect(marqueeRect);
        g.setColour(accent.withAlpha(0.85f));
        g.drawRect(marqueeRect, 1);
    }
}


namespace
{
bool isSupportedAudioExtension(const juce::String& path)
{
    const auto ext = juce::File(path).getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aiff" || ext == ".aif"
        || ext == ".flac" || ext == ".ogg" || ext == ".mp3"
        || ext == ".m4a" || ext == ".wma";
}

bool isSupportedMidiExtension(const juce::String& path)
{
    const auto ext = juce::File(path).getFileExtension().toLowerCase();
    return ext == ".mid" || ext == ".midi";
}
} // namespace

static juce::String extractSampleDragPath(const juce::var& desc)
{
    if (!desc.isString())
        return {};
    const auto s = desc.toString();
    if (!s.startsWith("fks-sample:"))
        return {};
    return s.fromFirstOccurrenceOf("fks-sample:", false, false);
}

bool TimelineCanvas::isInterestedInDragSource(const SourceDetails& details)
{
    const auto path = extractSampleDragPath(details.description);
    return path.isNotEmpty() && (isSupportedAudioExtension(path) || isSupportedMidiExtension(path));
}

void TimelineCanvas::itemDragEnter(const SourceDetails& details)
{
    itemDragMove(details);
}

void TimelineCanvas::itemDragMove(const SourceDetails& details)
{
    const auto path = extractSampleDragPath(details.description);
    if (path.isEmpty())
    {
        fileDragExit({});
        return;
    }
    fileDragMove({ path }, details.localPosition.x, details.localPosition.y);
}

void TimelineCanvas::itemDragExit(const SourceDetails&)
{
    fileDragExit({});
}

void TimelineCanvas::itemDropped(const SourceDetails& details)
{
    const auto path = extractSampleDragPath(details.description);
    if (path.isEmpty())
    {
        fileDragExit({});
        return;
    }
    filesDropped({ path }, details.localPosition.x, details.localPosition.y);
}

bool TimelineCanvas::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
        if (isSupportedAudioExtension(f) || isSupportedMidiExtension(f))
            return true;
    return false;
}

void TimelineCanvas::fileDragEnter(const juce::StringArray& files, int x, int y)
{
    fileDragMove(files, x, y);
}

void TimelineCanvas::fileDragMove(const juce::StringArray& files, int x, int y)
{
    if (!isInterestedInFileDrag(files))
    {
        fileDragActive = false;
        fileDropLane = -1;
        repaint();
        return;
    }

    bool hasMidi = false;
    bool hasAudio = false;
    for (const auto& f : files)
    {
        if (isSupportedMidiExtension(f)) hasMidi = true;
        else if (isSupportedAudioExtension(f)) hasAudio = true;
    }

    const int rawLane = laneAtY(y);
    int target = -1;
    if (rawLane >= 0 && rawLane < engine.getNumLanes())
    {
        if (auto* lane = engine.getLane(rawLane); lane != nullptr)
        {
            if (hasMidi && (lane->type == LaneType::midi || lane->type == LaneType::vst))
                target = rawLane;
            else if (hasAudio && lane->type == LaneType::audio)
                target = rawLane;
        }
    }
    else if (y >= totalRowsHeight(buildArrangerRows(engine)) && engine.getNumLanes() < maxLanes)
    {
        target = -2; // drop in empty space below lanes -> create a new lane
    }

    const int snap = juce::ModifierKeys::currentModifiers.isAltDown() ? 1 : juce::jmax(1, static_cast<int>(std::round(engine.getBeatsPerBar())));
    const int snappedBeat = juce::jmax(0, (static_cast<int>(std::floor(beatAtX(x))) / snap) * snap);

    if (!fileDragActive || fileDropLane != target || fileDropBeat != snappedBeat)
    {
        fileDragActive = true;
        fileDropLane = target;
        fileDropBeat = snappedBeat;
        repaint();
    }
}

void TimelineCanvas::fileDragExit(const juce::StringArray&)
{
    if (fileDragActive || fileDropLane != -1)
    {
        fileDragActive = false;
        fileDropLane = -1;
        repaint();
    }
}

void TimelineCanvas::filesDropped(const juce::StringArray& files, int x, int y)
{
    fileDragMove(files, x, y);
    const int target = fileDropLane;
    const int dropBeat = fileDropBeat;
    fileDragActive = false;
    fileDropLane = -1;

    if (target == -1)
    {
        repaint();
        return;
    }

    juce::StringArray midiFiles;
    juce::StringArray audioFiles;
    for (const auto& f : files)
    {
        if (!juce::File(f).existsAsFile())
            continue;
        if (isSupportedMidiExtension(f))
            midiFiles.add(f);
        else if (isSupportedAudioExtension(f))
            audioFiles.add(f);
    }

    if (midiFiles.isEmpty() && audioFiles.isEmpty())
    {
        repaint();
        return;
    }

    const bool dropMidi = !midiFiles.isEmpty() && (
        target == -2 ||
        (engine.getLane(target) != nullptr &&
         (engine.getLane(target)->type == LaneType::midi || engine.getLane(target)->type == LaneType::vst)));

    engine.pushUndoSnapshot();

    int laneIndex = target;
    if (laneIndex == -2)
    {
        const LaneType newType = dropMidi ? LaneType::midi : LaneType::audio;
        if (auto* newLane = engine.addLane(newType))
        {
            laneIndex = engine.getNumLanes() - 1;
            juce::ignoreUnused(newLane);
        }
        else
        {
            repaint();
            return;
        }
    }

    int insertBeat = dropBeat;
    if (dropMidi)
    {
        const double exactDropBeat = beatAtX(x);
        int hitClipId = -1;
        if (auto* lane = engine.getLane(laneIndex))
        {
            if (auto clips = lane->getClips())
            {
                for (const auto& c : *clips)
                {
                    if (exactDropBeat >= static_cast<double>(c.startBeat)
                        && exactDropBeat < static_cast<double>(c.endBeat()))
                    {
                        hitClipId = c.id;
                        break;
                    }
                }
            }
        }

        for (int idx = 0; idx < midiFiles.size(); ++idx)
        {
            const juce::File mf(midiFiles[idx]);
            const int clipTarget = (idx == 0) ? hitClipId : -1;
            if (engine.loadMidiClip(laneIndex, insertBeat, mf, clipTarget))
            {
                if (clipTarget >= 0)
                    continue;
                if (auto* lane = engine.getLane(laneIndex))
                    if (auto clips = lane->getClips())
                        if (!clips->empty())
                            insertBeat = juce::jmax(insertBeat + juce::jmax(1, static_cast<int>(std::round(engine.getBeatsPerBar()))), clips->back().endBeat());
            }
        }
    }
    else
    {
        for (const auto& path : audioFiles)
        {
            const juce::File af(path);
            if (engine.loadAudioClip(laneIndex, insertBeat, af))
            {
                // Advance past the clip we just placed when dropping multiple files at once.
                if (auto* lane = engine.getLane(laneIndex))
                    if (auto clips = lane->getClips())
                        if (!clips->empty())
                            insertBeat = juce::jmax(insertBeat + juce::jmax(1, static_cast<int>(std::round(engine.getBeatsPerBar()))), clips->back().endBeat());
            }
        }
    }

    refreshSize();
    repaint();
}

int TimelineCanvas::laneAtY(int y) const
{
    if (y < rulerHeight)
        return -1;
    const auto rows = buildArrangerRows(engine);
    const int rIdx = rowIndexAtY(rows, y);
    if (rIdx >= 0)
        return rows[static_cast<size_t>(rIdx)].laneIndex;
    return -1;
}

juce::Rectangle<float> TimelineCanvas::clipRectFor(int laneIndex, const Clip& c) const
{
    const auto rows = buildArrangerRows(engine);
    const auto x = xForBeat(c.startBeat);
    const auto w = juce::jmax(3, xForBeat(c.endBeat()) - x);
    return juce::Rectangle<float>(static_cast<float>(x),
                                 static_cast<float>(mainLaneY(rows, laneIndex) + 4),
                                 static_cast<float>(w - 1),
                                 static_cast<float>(laneHeight - 27));
}

juce::Rectangle<float> TimelineCanvas::iterationRectFor(int laneIndex, const Clip& c, int iterIndex) const
{
    const auto clipArea = clipRectFor(laneIndex, c);
    constexpr float gap = 3.0f;
    const float sqW = (clipArea.getWidth() - gap * static_cast<float>(Clip::iterationCount - 1))
                    / static_cast<float>(Clip::iterationCount);
    const float sqX = clipArea.getX() + static_cast<float>(iterIndex) * (sqW + gap);
    const float sqY = clipArea.getBottom() + 3.0f;
    return juce::Rectangle<float>(sqX, sqY, juce::jmax(1.0f, sqW), 14.0f);
}

TimelineCanvas::Hit TimelineCanvas::hitTest(juce::Point<int> position) const
{
    Hit hit;
    hit.lane = laneAtY(position.y);
    if (hit.lane < 0)
        return hit;

    const auto pt = position.toFloat();
    if (auto* lane = engine.getLane(hit.lane))
    {
        for (const auto& c : *lane->getClips())
        {
            if (lane->type != LaneType::audio)
            for (int iter = 0; iter < Clip::iterationCount; ++iter)
            {
                if (iterationRectFor(hit.lane, c, iter).contains(pt))
                {
                    hit.clipId = c.id;
                    hit.iteration = iter;
                    return hit;
                }
            }

            const auto rect = clipRectFor(hit.lane, c);
            if (rect.contains(pt))
            {
                hit.clipId = c.id;
                hit.onRightEdge = pt.x >= rect.getRight() - 7.0f && rect.getWidth() > 16.0f;
                break;
            }
        }
    }
    return hit;
}

bool TimelineCanvas::overlaps(const ClipList& clips, const Clip& candidate, int ignoreId)
{
    for (const auto& c : clips)
        if (c.id != ignoreId && candidate.startBeat < c.endBeat() && c.startBeat < candidate.endBeat())
            return true;
    return false;
}

void TimelineCanvas::modifyClips(int laneIndex, const std::function<void(ClipList&)>& change)
{
    if (auto* lane = engine.getLane(laneIndex))
    {
        if (drag == Drag::none)
            engine.pushUndoSnapshot();
        auto list = *lane->getClips();
        change(list);
        lane->setClips(std::move(list));
        repaint();
    }
}

void TimelineCanvas::addClipAt(int laneIndex, int startBeat, int pattern)
{
    auto* lane = engine.getLane(laneIndex);
    if (lane == nullptr || lane->type == LaneType::audio)
        return;
    if (lane->type == LaneType::tracker && lane->processor == nullptr)
        return;

    startBeat = juce::jlimit(0, maxTimelineBeats - 1, startBeat);
    auto list = *lane->getClips();

    int maxLength = maxTimelineBeats - startBeat;
    for (const auto& c : list)
    {
        if (startBeat >= c.startBeat && startBeat < c.endBeat())
            return;
        if (c.startBeat > startBeat)
            maxLength = juce::jmin(maxLength, c.startBeat - startBeat);
    }

    if (maxLength <= 0)
        return;

    Clip clip;
    clip.id = lane->nextClipId++;
    clip.startBeat = startBeat;
    clip.lengthBeats = juce::jlimit(1, maxLength, juce::jmin(16, maxLength));
    if (lane->type == LaneType::tracker && lane->processor != nullptr)
        clip.pattern = (pattern >= 0 && pattern < FrankensteinAudioProcessor::patternCount)
                           ? pattern
                           : lane->processor->getCurrentPattern();
    else
        clip.pattern = 0;

    if (overlaps(list, clip, -1))
        return;
    engine.pushUndoSnapshot();
    list.push_back(clip);
    lane->setClips(std::move(list));

    selectSingleCell(laneIndex, clip.id);
    repaint();
}

bool TimelineCanvas::isCellSelected(int lane, int clipId) const
{
    for (const auto& s : multiSelection)
        if (s.lane == lane && s.clipId == clipId)
            return true;
    return lane == selectedLane && clipId == selectedClipId;
}

void TimelineCanvas::clearSubSelection()
{
    selectedSubLane = -1;
    selectedSubTrack = -1;
    selectedSubClipId = -1;
    selectedSubPattern = -1;
}

bool TimelineCanvas::hitTestSubLane(juce::Point<int> pt, int& outLane, int& outSubTrack,
                                    int& outClipId, int& outPattern) const
{
    outLane = -1;
    outSubTrack = -1;
    outClipId = -1;
    outPattern = -1;
    const auto rows = buildArrangerRows(engine);
    for (const auto& r : rows)
    {
        if (r.subTrack < 0)
            continue;
        if (pt.y < r.y || pt.y >= r.y + r.height)
            continue;
        auto* lane = engine.getLane(r.laneIndex);
        if (lane == nullptr || lane->processor == nullptr)
            return false;
        const auto clips = lane->getClips();
        if (clips == nullptr)
            return false;
        for (const auto& c : *clips)
        {
            const int x0 = xForBeat(c.startBeat);
            const int x1 = juce::jmax(x0 + 3, xForBeat(c.endBeat()));
            if (pt.x >= x0 && pt.x < x1)
            {
                outLane = r.laneIndex;
                outSubTrack = r.subTrack;
                outClipId = c.id;
                outPattern = c.pattern;
                return true;
            }
        }
        return false;
    }
    return false;
}

void TimelineCanvas::clearSelection()
{
    selectedLane = -1;
    selectedClipId = -1;
    multiSelection.clear();
}

void TimelineCanvas::selectSingleCell(int lane, int clipId)
{
    selectedLane = lane;
    selectedClipId = clipId;
    multiSelection.clear();
    if (lane >= 0 && clipId >= 0)
        multiSelection.push_back({ lane, clipId });
}

void TimelineCanvas::toggleCellSelection(int lane, int clipId)
{
    for (auto it = multiSelection.begin(); it != multiSelection.end(); ++it)
    {
        if (it->lane == lane && it->clipId == clipId)
        {
            multiSelection.erase(it);
            if (!multiSelection.empty())
            {
                selectedLane = multiSelection.back().lane;
                selectedClipId = multiSelection.back().clipId;
            }
            else
            {
                selectedLane = -1;
                selectedClipId = -1;
            }
            return;
        }
    }
    multiSelection.push_back({ lane, clipId });
    selectedLane = lane;
    selectedClipId = clipId;
}

double TimelineCanvas::getSelectedCellStartBeat() const
{
    double earliest = -1.0;
    auto consider = [&](int laneIdx, int clipId)
    {
        if (laneIdx < 0 || clipId < 0)
            return;
        if (auto* lane = engine.getLane(laneIdx))
        {
            if (auto clips = lane->getClips())
            {
                for (const auto& c : *clips)
                {
                    if (c.id == clipId)
                    {
                        if (earliest < 0.0 || static_cast<double>(c.startBeat) < earliest)
                            earliest = static_cast<double>(c.startBeat);
                        break;
                    }
                }
            }
        }
    };

    if (!multiSelection.empty())
    {
        for (const auto& s : multiSelection)
            consider(s.lane, s.clipId);
    }
    else
    {
        consider(selectedLane, selectedClipId);
    }
    return earliest;
}

void TimelineCanvas::deleteSelected()
{
    if (multiSelection.empty() && (selectedLane < 0 || selectedClipId < 0))
        return;

    std::vector<SelectedCell> toDelete = multiSelection;
    if (toDelete.empty())
        toDelete.push_back({ selectedLane, selectedClipId });

    engine.pushUndoSnapshot();
    const int numLanes = engine.getNumLanes();
    for (int l = 0; l < numLanes; ++l)
    {
        std::vector<int> ids;
        for (const auto& s : toDelete)
            if (s.lane == l && s.clipId >= 0)
                ids.push_back(s.clipId);
        if (ids.empty())
            continue;
        if (auto* lane = engine.getLane(l))
        {
            if (auto existing = lane->getClips())
            {
                ClipList next = *existing;
                next.erase(std::remove_if(next.begin(), next.end(),
                                          [&ids](const Clip& c)
                                          {
                                              return std::find(ids.begin(), ids.end(), c.id) != ids.end();
                                          }),
                           next.end());
                const bool nowEmpty = next.empty();
                lane->setClips(std::move(next));
                if (nowEmpty && lane->type == LaneType::tracker && lane->processor != nullptr
                    && lane->activeSeqSlot.load() < 0)
                {
                    lane->processor->setArrangerPattern(-1);
                    lane->processor->setArrangerIteration(-1);
                }
            }
        }
    }
    engine.markDirty();
    clearSelection();
    repaint();
}

void TimelineCanvas::chooseAudioFileForLane(int laneIndex, int startBeat)
{
    audioChooser = std::make_unique<juce::FileChooser>("Load Audio Cell", juce::File(), "*.wav;*.aiff;*.aif;*.flac;*.mp3;*.ogg");
    juce::Component::SafePointer<TimelineCanvas> safe(this);
    audioChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe, laneIndex, startBeat](const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;
        const auto f = fc.getResult();
        if (f.existsAsFile())
        {
            safe->engine.loadAudioClip(laneIndex, startBeat, f);
            safe->repaint();
        }
    });
}

void TimelineCanvas::showPlaceClipMenu(int laneIndex, int startBeat)
{
    auto* lane = engine.getLane(laneIndex);
    if (lane == nullptr)
        return;

    if (lane->type == LaneType::audio)
    {
        chooseAudioFileForLane(laneIndex, startBeat);
        return;
    }

    if (lane->type == LaneType::midi || lane->type == LaneType::vst)
    {
        Clip clip;
        clip.id = lane->nextClipId++;
        clip.startBeat = startBeat;
        clip.lengthBeats = 16;
        auto list = *lane->getClips();
        if (!overlaps(list, clip, -1))
        {
            list.push_back(clip);
            lane->setClips(std::move(list));
            repaint();
        }
        return;
    }

    juce::PopupMenu menu;
    if (engine.hasClipClipboard() && StudioEngine::areLaneTypesClipboardCompatible(lane->type, engine.getClipClipboardType()))
    {
        menu.addItem(51, "Paste Cell (Ctrl+V)");
        if (lane->processor != nullptr)
            menu.addSeparator();
    }

    int addedCount = 0;
    if (lane->processor != nullptr)
    {
        for (int pattern = 0; pattern < FrankensteinAudioProcessor::patternCount; ++pattern)
        {
            if (!patternHasContent(*lane->processor, pattern))
                continue;
            menu.addItem(100 + pattern, "Place Cell " + patternText(pattern));
            ++addedCount;
        }
        if (addedCount == 0 && !engine.hasClipClipboard())
            menu.addItem(1, "No cells with pattern info", false);
    }
    else if (!engine.hasClipClipboard())
    {
        return;
    }

    juce::Component::SafePointer<TimelineCanvas> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options(), [safe, laneIndex, startBeat](int result)
    {
        if (safe == nullptr || result == 0)
            return;
        if (result == 51)
        {
            safe->engine.pasteClipboardToArranger(laneIndex, startBeat);
            safe->repaint();
            return;
        }
        if (result >= 100)
            safe->addClipAt(laneIndex, startBeat, result - 100);
    });
}

void TimelineCanvas::showAudioClipMenu(int laneIndex, int clipId)
{
    auto* lane = engine.getLane(laneIndex);
    if (lane == nullptr)
        return;

    Clip currentClip;
    bool found = false;
    for (const auto& c : *lane->getClips())
        if (c.id == clipId) { currentClip = c; found = true; break; }
    if (!found)
        return;

    juce::PopupMenu gainMenu;
    const float gains[] = { 0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
    for (int i = 0; i < 7; ++i)
        gainMenu.addItem(200 + i, juce::String(gains[i], 2) + "x", true, std::abs(currentClip.gain - gains[i]) < 0.02f);

    juce::PopupMenu stretchMenu;
    const float stretches[] = { 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
    for (int i = 0; i < 6; ++i)
        stretchMenu.addItem(300 + i, juce::String(stretches[i], 2) + "x", true, std::abs(currentClip.stretchRatio - stretches[i]) < 0.02f);

    juce::PopupMenu menu;
    menu.addItem(1, "Sync to Tempo", true, currentClip.syncToTempo);
    menu.addItem(2, "Split (at playhead / center)");
    menu.addItem(3, "Copy (to the right)");
    menu.addItem(50, "Copy Cell (Ctrl+C)");
    menu.addItem(4, "Reverse", true, currentClip.reverse);
    menu.addSubMenu("Gain", gainMenu);
    menu.addSubMenu("Stretch", stretchMenu);
    menu.addItem(5, "Join / Consolidate Lane");
    menu.addItem(60, "Bounce to new Lane");
    menu.addSeparator();
    menu.addItem(6, "Delete");

    juce::Component::SafePointer<TimelineCanvas> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options(), [safe, laneIndex, clipId](int result)
    {
        if (safe == nullptr || result == 0)
            return;
        if (result == 70)
        {
            juce::String currentName;
            if (auto* l = safe->engine.getLane(laneIndex))
                for (const auto& c : *l->getClips())
                    if (c.id == clipId)
                        currentName = c.name;
            auto* aw = new juce::AlertWindow("Rename Cell", "Enter a new name for this cell:", juce::MessageBoxIconType::NoIcon);
            aw->addTextEditor("name", currentName, "Cell name:");
            aw->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
            aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
            aw->enterModalState(true, juce::ModalCallbackFunction::create([safe, laneIndex, clipId, aw](int ok)
            {
                if (ok == 1 && safe != nullptr)
                {
                    const auto newName = aw->getTextEditorContents("name").trim();
                    safe->engine.pushUndoSnapshot();
                    if (auto* l = safe->engine.getLane(laneIndex))
                    {
                        auto list = *l->getClips();
                        for (auto& c : list)
                            if (c.id == clipId)
                                c.name = newName;
                        l->setClips(std::move(list));
                    }
                    safe->repaint();
                }
            }), true);
            return;
        }
        if (result == 50)
        {
            safe->engine.copyArrangerClipToClipboard(laneIndex, clipId);
            return;
        }
        if (result == 5)
        {
            safe->engine.consolidateAudioLane(laneIndex);
            safe->repaint();
            return;
        }
        if (result == 60)
        {
            std::vector<int> ids;
            for (const auto& sel : safe->multiSelection)
                if (sel.lane == laneIndex)
                    ids.push_back(sel.clipId);
            if (std::find(ids.begin(), ids.end(), clipId) == ids.end())
                ids = { clipId };
            juce::MessageManager::callAsync([safe, laneIndex, ids]
            {
                if (safe == nullptr) return;
                safe->engine.bounceLaneCellsToNewLane(laneIndex, ids);
                safe->repaint();
            });
            return;
        }
        const float gainsArr[] = { 0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
        const float stretchesArr[] = { 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
        safe->modifyClips(laneIndex, [safe, laneIndex, clipId, result, &gainsArr, &stretchesArr](ClipList& list)
        {
            auto it = std::find_if(list.begin(), list.end(), [clipId](const Clip& c) { return c.id == clipId; });
            if (it == list.end())
                return;
            if (result == 1)
                it->syncToTempo = !it->syncToTempo;
            else if (result == 2)
            {
                if (it->lengthBeats < 2)
                    return;
                const double pb = safe->engine.getPositionBeats();
                int splitBeat = (pb > it->startBeat + 0.5 && pb < it->endBeat() - 0.5)
                                    ? juce::roundToInt(pb)
                                    : (it->startBeat + it->lengthBeats / 2);
                splitBeat = juce::jlimit(it->startBeat + 1, it->endBeat() - 1, splitBeat);
                const int leftLen = splitBeat - it->startBeat;
                const int rightLen = it->endBeat() - splitBeat;
                const double secPerBeat = 60.0 / juce::jmax(1.0, safe->engine.getTempo());

                Clip right = *it;
                if (auto* laneObj = safe->engine.getLane(laneIndex))
                    right.id = laneObj->nextClipId++;
                right.startBeat = splitBeat;
                right.lengthBeats = rightLen;
                right.audioOffsetSeconds += leftLen * secPerBeat / juce::jmax(0.1f, it->stretchRatio);
                it->lengthBeats = leftLen;
                list.push_back(std::move(right));
            }
            else if (result == 3)
            {
                auto copy = *it;
                copy.startBeat = it->endBeat();
                if (copy.endBeat() <= maxTimelineBeats)
                {
                    if (auto* laneObj = safe->engine.getLane(laneIndex))
                        copy.id = laneObj->nextClipId++;
                    eraseOverlappingClips(list, copy, copy.id);
                    list.push_back(std::move(copy));
                }
            }
            else if (result == 4)
                it->reverse = !it->reverse;
            else if (result >= 200 && result < 207)
                it->gain = gainsArr[result - 200];
            else if (result >= 300 && result < 306)
            {
                it->syncToTempo = false;
                it->stretchRatio = stretchesArr[result - 300];
            }
            else if (result == 6)
                list.erase(it);
        });
    });
}

void TimelineCanvas::showClipMenu(int laneIndex, int clipId)
{
    auto* lane = engine.getLane(laneIndex);
    if (lane == nullptr)
        return;
    if (lane->type == LaneType::audio)
    {
        showAudioClipMenu(laneIndex, clipId);
        return;
    }

    int current = 0;
    for (const auto& c : *lane->getClips())
        if (c.id == clipId)
            current = c.pattern;

    juce::PopupMenu patterns;
    for (int pattern = 0; pattern < FrankensteinAudioProcessor::patternCount; ++pattern)
        patterns.addItem(100 + pattern, "Cell " + patternText(pattern), true, pattern == current);

    juce::PopupMenu menu;
    menu.addSubMenu("Play cell", patterns);
    if (auto* pgLane = engine.getLane(laneIndex); pgLane != nullptr
        && (pgLane->type == LaneType::midi || pgLane->type == LaneType::vst || pgLane->type == LaneType::tracker))
    {
        menu.addItem(75, "PG-Infusion (4 Iterations)");
    }
    menu.addItem(70, "Rename Cell...");
    menu.addItem(1, "Duplicate (to the right)");
    menu.addItem(50, "Copy Cell (Ctrl+C)");
    menu.addItem(60, "Bounce to new Lane");
    menu.addSeparator();
    menu.addItem(2, "Delete");

    juce::Component::SafePointer<TimelineCanvas> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options(), [safe, laneIndex, clipId](int result)
    {
        if (safe == nullptr || result == 0)
            return;
        if (result == 75)
        {
            auto* l = safe->engine.getLane(laneIndex);
            if (l != nullptr)
            {
                const int bpb = juce::jmax(1, static_cast<int>(std::round(safe->engine.getBeatsPerBar())));
                if (l->type == LaneType::tracker && l->processor != nullptr)
                {
                    int targetPat = 0;
                    if (auto clips = l->getClips())
                        for (const auto& c : *clips)
                            if (c.id == clipId) { targetPat = c.pattern; break; }
                    safe->engine.pushUndoSnapshot();
                    safe->engine.getPlasticGen().infuseTrackerCell(*l->processor, targetPat);
                    safe->engine.markDirty();
                    safe->repaint();
                }
                else
                {
                    safe->engine.pushUndoSnapshot();
                    safe->modifyClips(laneIndex, [safe, laneIndex, clipId, l, bpb](ClipList& list)
                    {
                        for (auto& c : list)
                        {
                            if (c.id == clipId)
                            {
                                safe->engine.getPlasticGen().infuseMidiClip(c, l->name, laneIndex, bpb);
                                break;
                            }
                        }
                    });
                    safe->engine.markDirty();
                    safe->repaint();
                }
            }
            return;
        }
        if (result == 50)
        {
            safe->engine.copyArrangerClipToClipboard(laneIndex, clipId);
            return;
        }
        if (result == 60)
        {
            std::vector<int> ids;
            for (const auto& sel : safe->multiSelection)
                if (sel.lane == laneIndex)
                    ids.push_back(sel.clipId);
            if (std::find(ids.begin(), ids.end(), clipId) == ids.end())
                ids = { clipId };
            juce::MessageManager::callAsync([safe, laneIndex, ids]
            {
                if (safe == nullptr) return;
                safe->engine.bounceLaneCellsToNewLane(laneIndex, ids);
                safe->repaint();
            });
            return;
        }

        safe->modifyClips(laneIndex, [safe, laneIndex, clipId, result](ClipList& list)
        {
            auto it = std::find_if(list.begin(), list.end(), [clipId](const Clip& c) { return c.id == clipId; });
            if (it == list.end())
                return;

            if (result >= 100)
            {
                it->pattern = result - 100;
            }
            else if (result == 1)
            {
                auto copy = *it;
                copy.startBeat = it->endBeat();
                if (copy.endBeat() <= maxTimelineBeats)
                {
                    if (auto* laneObject = safe->engine.getLane(laneIndex))
                        copy.id = laneObject->nextClipId++;
                    eraseOverlappingClips(list, copy, copy.id);
                    list.push_back(copy);
                }
            }
            else if (result == 2)
            {
                list.erase(it);
            }
        });
    });
}

void TimelineCanvas::showIterationMenu(int laneIndex, int clipId, int iterIndex)
{
    auto* lane = engine.getLane(laneIndex);
    if (lane == nullptr || lane->processor == nullptr)
        return;

    int mainPattern = 0;
    for (const auto& c : *lane->getClips())
    {
        if (c.id == clipId)
        {
            mainPattern = c.pattern;
            break;
        }
    }

    const bool custom = lane->processor->isClipIterationCustom(mainPattern, iterIndex);

    juce::PopupMenu menu;
    menu.addItem(1, "Edit iteration " + juce::String(iterIndex + 1) + " in Tracker");
    menu.addItem(2, "Edit main cell (" + patternText(mainPattern) + ") in Tracker");
    menu.addSeparator();
    menu.addItem(4, "PG-Infusion (4 Iterations)");
    menu.addItem(3, "Reset to follow main cell", custom);

    juce::Component::SafePointer<TimelineCanvas> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options(), [safe, laneIndex, iterIndex, mainPattern](int result)
    {
        if (safe == nullptr || result == 0)
            return;

        if (result == 1)
        {
            if (safe->onOpenClip)
                safe->onOpenClip(laneIndex, mainPattern, iterIndex);
        }
        else if (result == 2)
        {
            if (safe->onOpenClip)
                safe->onOpenClip(laneIndex, mainPattern, -1);
        }
        else if (result == 3)
        {
            if (auto* l = safe->engine.getLane(laneIndex))
                if (l->processor != nullptr)
                    l->processor->resetClipIterationToMain(mainPattern, iterIndex);
            safe->repaint();
        }
        else if (result == 4)
        {
            if (auto* l = safe->engine.getLane(laneIndex))
            {
                if (l->processor != nullptr)
                {
                    safe->engine.pushUndoSnapshot();
                    safe->engine.getPlasticGen().infuseTrackerCell(*l->processor, mainPattern);
                    safe->engine.markDirty();
                }
            }
            safe->repaint();
        }
    });
}

void TimelineCanvas::mouseDown(const juce::MouseEvent& event)
{
    grabKeyboardFocus();
    drag = Drag::none;

    if (event.y < rulerHeight)
    {
        const int lx0 = xForBeat(engine.getLoopStartBeat());
        const int lx1 = xForBeat(engine.getLoopEndBeat());
        if (event.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem(1, engine.isLoopEnabled() ? "Disable Loop" : "Enable Loop");
            menu.addItem(2, "Reset Loop (Bars 1-5)");
            juce::Component::SafePointer<TimelineCanvas> safe(this);
            menu.showMenuAsync(juce::PopupMenu::Options(), [safe](int res)
            {
                if (safe == nullptr) return;
                if (res == 1) safe->engine.setLoopEnabled(!safe->engine.isLoopEnabled());
                else if (res == 2) safe->engine.setLoopRange(0.0, 16.0);
                safe->repaint();
            });
            return;
        }
        if (std::abs(event.x - lx0) <= 9)
        {
            drag = Drag::loopStart;
            return;
        }
        if (std::abs(event.x - lx1) <= 9)
        {
            drag = Drag::loopEnd;
            return;
        }
        engine.setPositionBeats(std::round(beatAtX(event.x)));
        return;
    }

    {
        int sLane = -1, sTrack = -1, sClipId = -1, sPat = -1;
        if (hitTestSubLane(event.getPosition(), sLane, sTrack, sClipId, sPat))
        {
            clearSelection();
            selectedSubLane = sLane;
            selectedSubTrack = sTrack;
            selectedSubClipId = sClipId;
            selectedSubPattern = sPat;
            grabKeyboardFocus();
            repaint();
            return;
        }
        clearSubSelection();
    }

    const auto hit = hitTest(event.getPosition());
    grabKeyboardFocus();
    const bool additive = event.mods.isShiftDown() || event.mods.isCommandDown();

    if (hit.lane < 0)
    {
        if (!additive)
            clearSelection();
        if (!event.mods.isPopupMenu())
        {
            drag = Drag::marquee;
            marqueeStart = event.getPosition();
            marqueeRect = juce::Rectangle<int>();
            marqueeAdditive = additive;
            marqueeBaseSelection = multiSelection;
        }
        repaint();
        return;
    }

    if (hit.clipId < 0)
    {
        if (!additive)
            clearSelection();
        repaint();
        if (event.mods.isPopupMenu())
        {
            const int snap = event.mods.isAltDown() ? 1 : juce::jmax(1, static_cast<int>(std::round(engine.getBeatsPerBar())));
            int startBeat = juce::jlimit(0, maxTimelineBeats - 1,
                                         static_cast<int>(std::floor(beatAtX(event.x) / snap)) * snap);
            if (auto* lane = engine.getLane(hit.lane))
            {
                const auto clips = lane->getClips();
                const auto insideAny = [&](int b)
                {
                    for (const auto& c : *clips)
                        if (b >= c.startBeat && b < c.endBeat())
                            return true;
                    return false;
                };
                if (insideAny(startBeat))
                    startBeat = juce::jlimit(0, maxTimelineBeats - 1, static_cast<int>(std::floor(beatAtX(event.x))));
            }
            showPlaceClipMenu(hit.lane, startBeat);
        }
        else
        {
            drag = Drag::marquee;
            marqueeStart = event.getPosition();
            marqueeRect = juce::Rectangle<int>();
            marqueeAdditive = additive;
            marqueeBaseSelection = multiSelection;
        }
        return;
    }

    if (additive)
        toggleCellSelection(hit.lane, hit.clipId);
    else
        selectSingleCell(hit.lane, hit.clipId);

    if (hit.iteration >= 0)
    {
        if (auto* lane = engine.getLane(hit.lane))
        {
            if (lane->type == LaneType::midi || lane->type == LaneType::vst)
            {
                modifyClips(hit.lane, [&](ClipList& list)
                {
                    for (auto& c : list)
                    {
                        if (c.id == hit.clipId)
                        {
                            c.selectedIteration = (c.selectedIteration == hit.iteration && !c.iterationAutoCycle) ? -1 : hit.iteration;
                            c.iterationAutoCycle = false;
                        }
                    }
                });
                if (onOpenMidiClip)
                    onOpenMidiClip(hit.lane, hit.clipId);
                repaint();
                return;
            }
            if (event.mods.isPopupMenu())
            {
                showIterationMenu(hit.lane, hit.clipId, hit.iteration);
            }
            else
            {
                for (const auto& c : *lane->getClips())
                    if (c.id == hit.clipId && onOpenClip)
                        onOpenClip(hit.lane, c.pattern, hit.iteration);
            }
        }
        repaint();
        return;
    }

    if (event.mods.isPopupMenu())
    {
        showClipMenu(hit.lane, hit.clipId);
        repaint();
        return;
    }

    if (auto* lane = engine.getLane(hit.lane))
    {
        for (const auto& c : *lane->getClips())
        {
            if (c.id != hit.clipId)
                continue;
            dragOriginal = c;
            grabOffsetBeats = beatAtX(event.x) - c.startBeat;
        }
    }

    engine.pushUndoSnapshot();
    drag = hit.onRightEdge ? Drag::resize : Drag::move;
    dragLane = hit.lane;
    dragClipId = hit.clipId;
    dragDropTargetLane = -1;
    dragDropTargetClipId = -1;
    repaint();
}

void TimelineCanvas::mouseDrag(const juce::MouseEvent& event)
{
    if (drag == Drag::none || event.mods.isPopupMenu())
        return;

    const auto snap = event.mods.isAltDown() ? 1 : juce::jmax(1, static_cast<int>(std::round(engine.getBeatsPerBar())));
    const auto beat = beatAtX(event.x);

    if (drag == Drag::marquee)
    {
        const auto p = event.getPosition();
        marqueeRect = juce::Rectangle<int>::leftTopRightBottom(
            juce::jmin(marqueeStart.x, p.x),
            juce::jmin(marqueeStart.y, p.y),
            juce::jmax(marqueeStart.x, p.x),
            juce::jmax(marqueeStart.y, p.y));

        multiSelection = marqueeAdditive ? marqueeBaseSelection : std::vector<SelectedCell>{};
        selectedLane = -1;
        selectedClipId = -1;

        const auto mr = marqueeRect.toFloat();
        const int numLanes = engine.getNumLanes();
        for (int l = 0; l < numLanes; ++l)
        {
            if (auto* lane = engine.getLane(l))
            {
                if (auto clips = lane->getClips())
                {
                    for (const auto& c : *clips)
                    {
                        if (clipRectFor(l, c).intersects(mr))
                        {
                            bool exists = false;
                            for (const auto& s : multiSelection)
                                if (s.lane == l && s.clipId == c.id) { exists = true; break; }
                            if (!exists)
                                multiSelection.push_back({ l, c.id });
                        }
                    }
                }
            }
        }
        if (!multiSelection.empty())
        {
            selectedLane = multiSelection.front().lane;
            selectedClipId = multiSelection.front().clipId;
        }
        repaint();
        return;
    }

    if (drag == Drag::loopStart)
    {
        const double snapped = juce::jmax(0.0, std::round(beat / snap) * snap);
        const double endB = engine.getLoopEndBeat();
        engine.setLoopRange(juce::jmin(snapped, endB - 1.0), endB);
        repaint();
        return;
    }
    if (drag == Drag::loopEnd)
    {
        const double snapped = juce::jlimit(1.0, static_cast<double>(maxTimelineBeats), std::round(beat / snap) * snap);
        const double startB = engine.getLoopStartBeat();
        engine.setLoopRange(startB, juce::jmax(snapped, startB + 1.0));
        repaint();
        return;
    }

    modifyClips(dragLane, [&](ClipList& list)
    {
        auto it = std::find_if(list.begin(), list.end(), [this](const Clip& c) { return c.id == dragClipId; });
        if (it == list.end())
            return;

        auto candidate = *it;
        if (drag == Drag::move)
        {
            const auto start = static_cast<int>(std::round((beat - grabOffsetBeats) / snap)) * snap;
            candidate.startBeat = juce::jlimit(0, maxTimelineBeats - candidate.lengthBeats, start);
        }
        else
        {
            const auto end = static_cast<int>(std::round(beat / snap)) * snap;
            candidate.lengthBeats = juce::jlimit(snap, maxTimelineBeats - candidate.startBeat, end - candidate.startBeat);
        }

        if (!overlaps(list, candidate, candidate.id))
        {
            *it = candidate;
            dragDropTargetLane = -1;
            dragDropTargetClipId = -1;
        }
        else if (drag == Drag::move)
        {
            dragDropTargetLane = -1;
            dragDropTargetClipId = -1;
            for (const auto& other : list)
            {
                if (other.id != candidate.id
                    && other.startBeat < candidate.endBeat()
                    && candidate.startBeat < other.endBeat())
                {
                    dragDropTargetLane = dragLane;
                    dragDropTargetClipId = other.id;
                    break;
                }
            }
        }
    });
}

void TimelineCanvas::mouseUp(const juce::MouseEvent&)
{
    const bool wasMarquee = (drag == Drag::marquee);
    const bool wasMove = (drag == Drag::move);
    const int srcLaneIdx = dragLane;
    const int srcClipId = dragClipId;
    const int dstLaneIdx = dragDropTargetLane;
    const int dstClipId = dragDropTargetClipId;

    drag = Drag::none;
    dragDropTargetLane = -1;
    dragDropTargetClipId = -1;
    marqueeRect = juce::Rectangle<int>();

    if (wasMove && dstLaneIdx >= 0 && dstClipId >= 0 && srcLaneIdx == dstLaneIdx && srcClipId != dstClipId)
    {
        auto* lane = engine.getLane(dstLaneIdx);
        if (lane != nullptr)
        {
            const bool canMerge = (lane->type == LaneType::midi || lane->type == LaneType::vst || lane->type == LaneType::tracker);
            juce::PopupMenu menu;
            menu.addItem(1, "Merge", canMerge);
            menu.addItem(2, "Replace");
            menu.addSeparator();
            menu.addItem(3, "Cancel");

            juce::Component::SafePointer<TimelineCanvas> safe(this);
            menu.showMenuAsync(juce::PopupMenu::Options(), [safe, dstLaneIdx, srcClipId, dstClipId](int choice)
            {
                if (safe == nullptr || choice == 0 || choice == 3)
                    return;
                auto* l = safe->engine.getLane(dstLaneIdx);
                if (l == nullptr)
                    return;
                auto clips = l->getClips();
                if (clips == nullptr)
                    return;

                const Clip* srcPtr = nullptr;
                const Clip* dstPtr = nullptr;
                for (const auto& c : *clips)
                {
                    if (c.id == srcClipId) srcPtr = &c;
                    if (c.id == dstClipId) dstPtr = &c;
                }
                if (srcPtr == nullptr || dstPtr == nullptr)
                    return;

                safe->engine.pushUndoSnapshot();
                ClipList nextList = *clips;
                Clip srcCopy = *srcPtr;
                Clip dstCopy = *dstPtr;

                if (choice == 1) // Merge
                {
                    if (l->type == LaneType::midi || l->type == LaneType::vst)
                    {
                        dstCopy.midiNotes = mergeMidiNoteLists(dstCopy.midiNotes, srcCopy.midiNotes);
                        dstCopy.lengthBeats = juce::jmax(dstCopy.lengthBeats, srcCopy.lengthBeats);
                    }
                    else if (l->type == LaneType::tracker && l->processor != nullptr)
                    {
                        dstCopy.pattern = mergeTrackerPatterns(*l->processor, dstCopy.pattern, srcCopy.pattern);
                        dstCopy.lengthBeats = juce::jmax(dstCopy.lengthBeats, srcCopy.lengthBeats);
                    }

                    // Remove source clip and update destination clip.
                    nextList.erase(std::remove_if(nextList.begin(), nextList.end(),
                                                  [srcClipId](const Clip& c) { return c.id == srcClipId; }),
                                   nextList.end());
                    for (auto& c : nextList)
                    {
                        if (c.id == dstClipId)
                        {
                            c = dstCopy;
                            break;
                        }
                    }
                    safe->selectedLane = dstLaneIdx;
                    safe->selectedClipId = dstClipId;
                }
                else if (choice == 2) // Replace
                {
                    srcCopy.startBeat = dstCopy.startBeat;
                    nextList.erase(std::remove_if(nextList.begin(), nextList.end(),
                                                  [dstClipId](const Clip& c) { return c.id == dstClipId; }),
                                   nextList.end());
                    eraseOverlappingClips(nextList, srcCopy, srcCopy.id);
                    for (auto& c : nextList)
                    {
                        if (c.id == srcClipId)
                        {
                            c = srcCopy;
                            break;
                        }
                    }
                    safe->selectedLane = dstLaneIdx;
                    safe->selectedClipId = srcClipId;
                }

                l->setClips(std::move(nextList));
                safe->engine.markDirty();
                safe->refreshSize();
                safe->repaint();
            });
        }
        return;
    }

    if (wasMarquee)
        repaint();
}

void TimelineCanvas::mouseMove(const juce::MouseEvent& event)
{
    if (event.y < rulerHeight)
    {
        const int lx0 = xForBeat(engine.getLoopStartBeat());
        const int lx1 = xForBeat(engine.getLoopEndBeat());
        const bool onMarker = std::abs(event.x - lx0) <= 9 || std::abs(event.x - lx1) <= 9;
        setMouseCursor(onMarker ? juce::MouseCursor::LeftRightResizeCursor
                                : juce::MouseCursor::NormalCursor);
        return;
    }
    const auto hit = hitTest(event.getPosition());
    setMouseCursor(hit.clipId >= 0 && hit.onRightEdge ? juce::MouseCursor::LeftRightResizeCursor
                                                      : juce::MouseCursor::NormalCursor);
}

void TimelineCanvas::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (!event.mods.isLeftButtonDown())
        return;
    if (event.y < rulerHeight)
    {
        const int lx0 = xForBeat(engine.getLoopStartBeat());
        const int lx1 = xForBeat(engine.getLoopEndBeat());
        if (event.x >= lx0 && event.x <= lx1)
        {
            engine.setLoopEnabled(!engine.isLoopEnabled());
            repaint();
        }
        return;
    }

    const auto hit = hitTest(event.getPosition());
    if (hit.lane < 0)
        return;

    if (hit.clipId >= 0)
    {
        if (auto* lane = engine.getLane(hit.lane))
        {
            if (lane->type == LaneType::midi || lane->type == LaneType::vst)
            {
                if (onOpenMidiClip)
                    onOpenMidiClip(hit.lane, hit.clipId);
                return;
            }
            if (lane->type == LaneType::audio)
            {
                if (onOpenAudioClip)
                    onOpenAudioClip(hit.lane, hit.clipId);
                return;
            }
            for (const auto& c : *lane->getClips())
                if (c.id == hit.clipId && onOpenClip)
                    onOpenClip(hit.lane, c.pattern, hit.iteration);
        }
        return;
    }

    const auto barLenSnap = engine.getBeatsPerBar();
    const int bar = static_cast<int>(std::round(std::floor(beatAtX(event.x) / barLenSnap) * barLenSnap));
    addClipAt(hit.lane, bar);
}

void TimelineCanvas::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    auto* viewport = findParentComponentOfClass<juce::Viewport>();
    if (viewport == nullptr)
        return;

    const auto delta = std::abs(wheel.deltaY) >= std::abs(wheel.deltaX) ? wheel.deltaY : wheel.deltaX;

    if (event.mods.isCtrlDown() || event.mods.isCommandDown())
    {
        const auto beatUnderMouse = beatAtX(event.x);
        const auto screenOffset = event.x - viewport->getViewPositionX();
        pixelsPerBeat = juce::jlimit(2.0, 80.0, pixelsPerBeat * (delta > 0.0f ? 1.15 : 1.0 / 1.15));
        refreshSize();
        viewport->setViewPosition(juce::jmax(0, xForBeat(beatUnderMouse) - screenOffset), viewport->getViewPositionY());
        return;
    }

    if (event.mods.isAltDown())
    {
        viewport->setViewPosition(juce::jmax(0, viewport->getViewPositionX() - juce::roundToInt(delta * 240.0f)),
                                  viewport->getViewPositionY());
        return;
    }

    const int maxY = juce::jmax(0, getHeight() - viewport->getViewHeight());
    const int newY = juce::jlimit(0, maxY, viewport->getViewPositionY() - juce::roundToInt(delta * 180.0f));
    viewport->setViewPosition(viewport->getViewPositionX(), newY);
}

bool TimelineCanvas::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0))
    {
        if (selectedSubLane >= 0 && selectedSubTrack >= 0 && selectedSubPattern >= 0)
        {
            if (auto* lane = engine.getLane(selectedSubLane); lane != nullptr && lane->processor != nullptr)
            {
                const int patLen = juce::jmax(1, lane->processor->getPatternLength());
                subClipboardCells.clear();
                subClipboardCells.reserve(static_cast<size_t>(patLen));
                for (int line = 0; line < patLen; ++line)
                    subClipboardCells.push_back(lane->processor->getCell(selectedSubPattern, selectedSubTrack, line));
                hasSubTrackClipboard = true;
                return true;
            }
        }
        if (selectedLane >= 0 && selectedClipId >= 0)
            return engine.copyArrangerClipToClipboard(selectedLane, selectedClipId);
    }
    if (key == juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0))
    {
        if (!subUndoStack.empty())
        {
            auto entry = std::move(subUndoStack.back());
            subUndoStack.pop_back();
            if (auto* lane = engine.getLane(entry.lane); lane != nullptr && lane->processor != nullptr)
            {
                const int patLen = juce::jmax(1, lane->processor->getPatternLength());
                const int count = juce::jmin(patLen, static_cast<int>(entry.before.size()));
                for (int line = 0; line < count; ++line)
                    lane->processor->setCell(entry.pattern, entry.subTrack, line,
                                             entry.before[static_cast<size_t>(line)]);
                subRedoStack.push_back(std::move(entry));
                engine.markDirty();
                repaint();
                return true;
            }
        }
    }
    if (key == juce::KeyPress('y', juce::ModifierKeys::commandModifier, 0)
        || key == juce::KeyPress('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0))
    {
        if (!subRedoStack.empty())
        {
            auto entry = std::move(subRedoStack.back());
            subRedoStack.pop_back();
            if (auto* lane = engine.getLane(entry.lane); lane != nullptr && lane->processor != nullptr)
            {
                const int patLen = juce::jmax(1, lane->processor->getPatternLength());
                const int count = juce::jmin(patLen, static_cast<int>(entry.after.size()));
                for (int line = 0; line < count; ++line)
                    lane->processor->setCell(entry.pattern, entry.subTrack, line,
                                             entry.after[static_cast<size_t>(line)]);
                subUndoStack.push_back(std::move(entry));
                engine.markDirty();
                repaint();
                return true;
            }
        }
    }
    if (key == juce::KeyPress('v', juce::ModifierKeys::commandModifier, 0))
    {
        if (hasSubTrackClipboard && selectedSubLane >= 0 && selectedSubTrack >= 0 && selectedSubPattern >= 0)
        {
            if (auto* lane = engine.getLane(selectedSubLane); lane != nullptr && lane->processor != nullptr)
            {
                const int patLen = juce::jmax(1, lane->processor->getPatternLength());
                SubTrackUndoEntry undo;
                undo.lane = selectedSubLane;
                undo.pattern = selectedSubPattern;
                undo.subTrack = selectedSubTrack;
                undo.before.reserve(static_cast<size_t>(patLen));
                undo.after.reserve(static_cast<size_t>(patLen));
                for (int line = 0; line < patLen; ++line)
                    undo.before.push_back(lane->processor->getCell(selectedSubPattern, selectedSubTrack, line));

                const int copyCount = juce::jmin(patLen, static_cast<int>(subClipboardCells.size()));
                for (int line = 0; line < copyCount; ++line)
                {
                    const auto cell = subClipboardCells[static_cast<size_t>(line)];
                    lane->processor->setCell(selectedSubPattern, selectedSubTrack, line, cell);
                    undo.after.push_back(cell);
                }
                for (int line = copyCount; line < patLen; ++line)
                {
                    const FrankensteinAudioProcessor::Cell empty {};
                    lane->processor->setCell(selectedSubPattern, selectedSubTrack, line, empty);
                    undo.after.push_back(empty);
                }
                if (subUndoStack.size() >= 32)
                    subUndoStack.erase(subUndoStack.begin());
                subUndoStack.push_back(std::move(undo));
                subRedoStack.clear();
                engine.markDirty();
                repaint();
                return true;
            }
        }
        if (engine.hasClipClipboard())
        {
            const auto clipType = engine.getClipClipboardType();
            int targetLane = -1;
            if (auto* selLanePtr = engine.getLane(selectedLane))
            {
                if (StudioEngine::areLaneTypesClipboardCompatible(selLanePtr->type, clipType))
                    targetLane = selectedLane;
            }
            if (targetLane < 0)
            {
                const int srcLane = engine.getClipClipboardSourceLane();
                if (auto* srcLanePtr = engine.getLane(srcLane))
                {
                    if (StudioEngine::areLaneTypesClipboardCompatible(srcLanePtr->type, clipType))
                        targetLane = srcLane;
                }
            }
            if (targetLane >= 0)
            {
                const double pasteBeat = juce::jmax(0.0, engine.getPositionBeats());
                if (engine.pasteClipboardToArranger(targetLane, pasteBeat))
                {
                    selectedLane = targetLane;
                    repaint();
                    return true;
                }
            }
        }
    }
    if (key.getModifiers().isShiftDown() && !key.getModifiers().isCommandDown()
        && (key.getKeyCode() == 'V' || key.getKeyCode() == 'v' || key.getTextCharacter() == 'V' || key.getTextCharacter() == 'v'))
    {
        std::vector<SelectedCell> toDup = multiSelection;
        if (toDup.empty() && selectedLane >= 0 && selectedClipId >= 0)
            toDup.push_back({ selectedLane, selectedClipId });

        if (!toDup.empty())
        {
            engine.pushUndoSnapshot();
            multiSelection.clear();
            for (const auto& ref : toDup)
            {
                if (auto* lane = engine.getLane(ref.lane))
                {
                    if (auto existing = lane->getClips())
                    {
                        for (const auto& c : *existing)
                        {
                            if (c.id == ref.clipId)
                            {
                                Clip dup = c;
                                dup.id = lane->nextClipId++;
                                dup.startBeat = c.startBeat + c.lengthBeats;
                                ClipList nextList = *existing;
                                eraseOverlappingClips(nextList, dup, dup.id);
                                nextList.push_back(dup);
                                lane->setClips(std::move(nextList));
                                multiSelection.push_back({ ref.lane, dup.id });
                                selectedLane = ref.lane;
                                selectedClipId = dup.id;
                                break;
                            }
                        }
                    }
                }
            }
            refreshSize();
            repaint();
            return true;
        }
        if (selectedLane >= 0 && selectedLane < engine.getNumLanes())
        {
            const int created = engine.duplicateLane(selectedLane);
            if (created >= 0)
            {
                selectedLane = created;
                selectedClipId = -1;
                repaint();
                return true;
            }
        }
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        if (selectedSubLane >= 0 && selectedSubTrack >= 0 && selectedSubPattern >= 0)
        {
            if (auto* lane = engine.getLane(selectedSubLane); lane != nullptr && lane->processor != nullptr)
            {
                const int patLen = juce::jmax(1, lane->processor->getPatternLength());
                SubTrackUndoEntry undo;
                undo.lane = selectedSubLane;
                undo.pattern = selectedSubPattern;
                undo.subTrack = selectedSubTrack;
                undo.before.reserve(static_cast<size_t>(patLen));
                undo.after.resize(static_cast<size_t>(patLen));
                for (int line = 0; line < patLen; ++line)
                {
                    undo.before.push_back(lane->processor->getCell(selectedSubPattern, selectedSubTrack, line));
                    lane->processor->setCell(selectedSubPattern, selectedSubTrack, line,
                                             FrankensteinAudioProcessor::Cell {});
                }
                if (subUndoStack.size() >= 32)
                    subUndoStack.erase(subUndoStack.begin());
                subUndoStack.push_back(std::move(undo));
                subRedoStack.clear();
                engine.markDirty();
                repaint();
                return true;
            }
        }
        deleteSelected();
        return true;
    }
    if (key == juce::KeyPress('a', juce::ModifierKeys::commandModifier, 0))
    {
        multiSelection.clear();
        const int numLanes = engine.getNumLanes();
        for (int l = 0; l < numLanes; ++l)
            if (auto* lane = engine.getLane(l))
                if (auto clips = lane->getClips())
                    for (const auto& c : *clips)
                        multiSelection.push_back({ l, c.id });
        if (!multiSelection.empty())
        {
            selectedLane = multiSelection.front().lane;
            selectedClipId = multiSelection.front().clipId;
        }
        repaint();
        return true;
    }
    if (key == juce::KeyPress::spaceKey)
    {
        if (engine.isPlaying())
        {
            engine.stop();
        }
        else
        {
            const double cellBeat = getSelectedCellStartBeat();
            if (cellBeat >= 0.0)
                engine.setPositionBeats(cellBeat);
            engine.play();
        }
        return true;
    }
    return false;
}

//  ---- Lane headers -----------------------------------------------------------------------------

LaneHeaders::LaneHeaders(StudioEngine& engineToUse) : engine(engineToUse)
{
}

void LaneHeaders::rebuild()
{
    headers.clear();
    subHeaders.clear();
    removeAllChildren();

    for (int i = 0; i < engine.getNumLanes(); ++i)
    {
        auto* lane = engine.getLane(i);
        if (lane == nullptr)
            continue;

        auto header = std::make_unique<Header>();
        header->name.setText(lane->name, juce::dontSendNotification);
        header->name.setEditable(false, true, false);
        header->name.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        header->name.setColour(juce::Label::textColourId, laneTypeColour(lane->type));
        header->name.setColour(juce::Label::backgroundWhenEditingColourId, panelRaised);
        header->name.setColour(juce::Label::textWhenEditingColourId, textColour);
        header->name.onTextChange = [this, i, h = header.get()]
        {
            if (auto* laneObject = engine.getLane(i))
                laneObject->name = h->name.getText();
        };
        header->name.addMouseListener(this, false);
        addAndMakeVisible(header->name);

        header->mute.setButtonText("M");
        header->mute.setTooltip("Mute");
        header->mute.setColour(juce::ToggleButton::textColourId, dimText);
        header->mute.setColour(juce::ToggleButton::tickColourId, accent);
        header->mute.setToggleState(lane->mute.load(), juce::dontSendNotification);
        header->mute.onClick = [this, i, h = header.get()]
        {
            if (auto* laneObject = engine.getLane(i))
                laneObject->mute.store(h->mute.getToggleState());
        };
        addAndMakeVisible(header->mute);

        header->solo.setButtonText("S");
        header->solo.setTooltip("Solo");
        header->solo.setColour(juce::ToggleButton::textColourId, dimText);
        header->solo.setColour(juce::ToggleButton::tickColourId, juce::Colour(0xffe8c547));
        header->solo.setToggleState(lane->solo.load(), juce::dontSendNotification);
        header->solo.onClick = [this, i, h = header.get()]
        {
            if (auto* laneObject = engine.getLane(i))
                laneObject->solo.store(h->solo.getToggleState());
        };
        addAndMakeVisible(header->solo);

        header->recArmBtn.setTooltip("Arm lane for recording");
        header->recArmBtn.setToggleState(lane->recArm.load(), juce::dontSendNotification);
        header->recArmBtn.setColours(panelRaised, juce::Colour(0xffe03b3b).withAlpha(0.28f),
                                     juce::Colour(0xffe03b3b).withAlpha(0.75f), juce::Colour(0xffe03b3b));
        header->recArmBtn.onClick = [this, i, h = header.get()]
        {
            if (auto* laneObject = engine.getLane(i))
                laneObject->recArm.store(h->recArmBtn.getToggleState());
            repaint();
        };
        if (lane->type != LaneType::tracker)
            addAndMakeVisible(header->recArmBtn);

        if (lane->type == LaneType::audio)
        {
            header->edit.setSymbol(SymbolButton::Symbol::folder);
            header->edit.setTooltip("Load audio");
            header->edit.onClick = [this, i]
            {
                audioChooser = std::make_unique<juce::FileChooser>("Load Audio Cell", juce::File(), "*.wav;*.aiff;*.aif;*.flac;*.mp3;*.ogg");
                juce::Component::SafePointer<LaneHeaders> safe(this);
                audioChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                          [safe, i](const juce::FileChooser& fc)
                {
                    if (safe == nullptr) return;
                    const auto f = fc.getResult();
                    if (f.existsAsFile())
                        safe->engine.loadAudioClip(i, static_cast<int>(safe->engine.getPositionBeats()), f);
                });
            };
        }
        else if (lane->type == LaneType::midi || lane->type == LaneType::vst)
        {
            header->edit.setSymbol(SymbolButton::Symbol::pianoRoll);
            header->edit.setTooltip("Piano Roll");
            header->edit.onClick = [this, i]
            {
                auto* l = engine.getLane(i);
                if (l == nullptr)
                    return;
                auto list = *l->getClips();
                int targetClipId = -1;
                if (list.empty())
                {
                    Clip clip;
                    clip.id = l->nextClipId++;
                    clip.startBeat = 0;
                    clip.lengthBeats = 16;
                    targetClipId = clip.id;
                    list.push_back(clip);
                    l->setClips(std::move(list));
                }
                else
                {
                    targetClipId = list.front().id;
                }
                if (onOpenMidiClip && targetClipId >= 0)
                    onOpenMidiClip(i, targetClipId);
            };
        }
        else if (lane->type == LaneType::dusty)
        {
            header->edit.setSymbol(SymbolButton::Symbol::dustyDeck);
            header->edit.setTooltip("Open Dusty Deck");
            header->edit.onClick = [this] { if (onOpenDustyDeck) onOpenDustyDeck(); };
        }
        else
        {
            header->edit.setSymbol(SymbolButton::Symbol::trackerEdit);
            header->edit.setTooltip("Open Tracker");
            header->edit.onClick = [this, i] { if (onEditLane) onEditLane(i); };
        }
        header->edit.setColours(panelRaised, accent.withAlpha(0.30f), textColour, accent);
        addAndMakeVisible(header->edit);

        if (lane->type == LaneType::vst)
        {
            header->vstUiBtn.setClickingTogglesState(true);
            header->vstUiBtn.setToggleState(lane->fxRack.isEditorOpen(0), juce::dontSendNotification);
            header->vstUiBtn.setTooltip("Show / hide VST UI");
            header->vstUiBtn.setColours(panelRaised, accent.withAlpha(0.30f), textColour, accent);
            header->vstUiBtn.onClick = [this, i]
            {
                if (auto* l = engine.getLane(i))
                {
                    if (l->fxRack.getNumSlots() > 0)
                        l->fxRack.toggleEditor(0);
                    else if (onOpenMidiClip)
                    {
                        auto list = *l->getClips();
                        int targetClipId = -1;
                        if (list.empty())
                        {
                            Clip clip;
                            clip.id = l->nextClipId++;
                            clip.startBeat = 0;
                            clip.lengthBeats = 16;
                            targetClipId = clip.id;
                            list.push_back(clip);
                            l->setClips(std::move(list));
                        }
                        else
                        {
                            targetClipId = list.front().id;
                        }
                        if (targetClipId >= 0)
                            onOpenMidiClip(i, targetClipId);
                    }
                    if (i >= 0 && i < static_cast<int>(headers.size()))
                        headers[static_cast<size_t>(i)]->vstUiBtn.setToggleState(
                            l->fxRack.isEditorOpen(0), juce::dontSendNotification);
                }
            };
            addAndMakeVisible(header->vstUiBtn);
        }

        header->remove.setTooltip("Remove lane");
        header->remove.setColours(panelRaised, juce::Colour(0xffe06c75).withAlpha(0.30f), dimText, juce::Colour(0xffe06c75));
        header->remove.onClick = [this, i]
        {
            juce::Component::SafePointer<LaneHeaders> safe(this);
            juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                             .withIconType(juce::MessageBoxIconType::WarningIcon)
                                             .withTitle("Remove lane")
                                             .withMessage("Remove this lane with all its cells and its tracker? This cannot be undone.")
                                             .withButton("Remove")
                                             .withButton("Cancel"),
                                         [safe, i](int result)
                                         {
                                             if (safe != nullptr && result == 1)
                                                 safe->engine.removeLane(i);
                                         });
        };
        addAndMakeVisible(header->remove);

        header->type = lane->type;

        auto styleIoBox = [](juce::ComboBox& box)
        {
            box.setColour(juce::ComboBox::backgroundColourId, panelRaised);
            box.setColour(juce::ComboBox::textColourId, textColour);
            box.setColour(juce::ComboBox::outlineColourId, lineColour);
            box.setColour(juce::ComboBox::arrowColourId, accent);
            box.setColour(juce::PopupMenu::backgroundColourId, panel);
            box.setColour(juce::PopupMenu::textColourId, textColour);
            box.setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.darker(0.65f));
        };

        if (lane->type == LaneType::midi || lane->type == LaneType::vst)
        {
            styleIoBox(header->midiInBox);
            header->midiInBox.setTooltip("MIDI In device");
            header->midiInBox.addItem("IN: Off", 1);
            header->midiInIds.clear();
            int selIn = 1;
            const auto inDevices = juce::MidiInput::getAvailableDevices();
            for (int d = 0; d < inDevices.size(); ++d)
            {
                header->midiInIds.add(inDevices[d].identifier);
                header->midiInBox.addItem("IN: " + inDevices[d].name, d + 2);
                if (lane->midiInId == inDevices[d].identifier)
                    selIn = d + 2;
            }
            header->midiInBox.setSelectedId(selIn, juce::dontSendNotification);
            header->midiInBox.onChange = [this, i, h = header.get()]
            {
                const int sel = h->midiInBox.getSelectedId();
                const juce::String devId = (sel >= 2 && sel - 2 < h->midiInIds.size()) ? h->midiInIds[sel - 2] : juce::String();
                engine.setLaneMidiInput(i, devId);
            };
            addAndMakeVisible(header->midiInBox);

            styleIoBox(header->midiOutBox);
            header->midiOutBox.setTooltip("MIDI Out device");
            header->midiOutBox.addItem("OUT: Off", 1);
            header->midiOutIds.clear();
            int selOut = 1;
            const auto outDevices = juce::MidiOutput::getAvailableDevices();
            for (int d = 0; d < outDevices.size(); ++d)
            {
                header->midiOutIds.add(outDevices[d].identifier);
                header->midiOutBox.addItem("OUT: " + outDevices[d].name, d + 2);
                if (lane->midiOutId == outDevices[d].identifier)
                    selOut = d + 2;
            }
            header->midiOutBox.setSelectedId(selOut, juce::dontSendNotification);
            header->midiOutBox.onChange = [this, i, h = header.get()]
            {
                const int sel = h->midiOutBox.getSelectedId();
                const juce::String devId = (sel >= 2 && sel - 2 < h->midiOutIds.size()) ? h->midiOutIds[sel - 2] : juce::String();
                engine.setLaneMidiOutput(i, devId);
            };
            addAndMakeVisible(header->midiOutBox);

            styleIoBox(header->midiInChBox);
            header->midiInChBox.setTooltip("MIDI In channel");
            header->midiInChBox.addItem("ALL", 1);
            for (int ch = 1; ch <= 16; ++ch)
                header->midiInChBox.addItem("I:" + juce::String(ch), ch + 1);
            header->midiInChBox.setSelectedId(juce::jlimit(0, 16, lane->midiInChannel.load()) + 1, juce::dontSendNotification);
            header->midiInChBox.onChange = [this, i, h = header.get()]
            {
                engine.setLaneMidiInputChannel(i, h->midiInChBox.getSelectedId() - 1);
            };
            addAndMakeVisible(header->midiInChBox);

            styleIoBox(header->midiOutChBox);
            header->midiOutChBox.setTooltip("MIDI Out channel");
            for (int ch = 1; ch <= 16; ++ch)
                header->midiOutChBox.addItem("O:" + juce::String(ch), ch);
            header->midiOutChBox.setSelectedId(juce::jlimit(1, 16, lane->midiOutChannel.load()), juce::dontSendNotification);
            header->midiOutChBox.onChange = [this, i, h = header.get()]
            {
                engine.setLaneMidiOutputChannel(i, h->midiOutChBox.getSelectedId());
            };
            addAndMakeVisible(header->midiOutChBox);

            header->monitorBtn.setClickingTogglesState(true);
            header->monitorBtn.setToggleState(lane->inputMonitor.load(), juce::dontSendNotification);
            header->monitorBtn.setTooltip("Monitor MIDI");
            header->monitorBtn.setColours(panelRaised, accent.darker(0.45f), dimText, juce::Colours::white);
            header->monitorBtn.onClick = [this, i, h = header.get()]
            {
                engine.setLaneInputMonitor(i, h->monitorBtn.getToggleState());
            };
            addAndMakeVisible(header->monitorBtn);
        }
        else if (lane->type == LaneType::audio)
        {
            styleIoBox(header->audioInBox);
            header->audioInBox.setTooltip("Audio input");
            header->audioInBox.addItem("IN: Off", 1);
            const int numIn = juce::jlimit(2, 32, engine.getAvailableAudioInputChannels());
            for (int ch = 0; ch < numIn; ++ch)
                header->audioInBox.addItem("In " + juce::String(ch + 1), 100 + ch);
            for (int ch = 0; ch + 1 < numIn; ch += 2)
                header->audioInBox.addItem("In " + juce::String(ch + 1) + "+" + juce::String(ch + 2), 200 + ch);

            const int curCh = lane->audioInputChannel.load();
            const bool curSt = lane->audioInputStereo.load();
            int selAudio = 1;
            if (curCh >= 0 && curCh < numIn)
                selAudio = (curSt && curCh + 1 < numIn) ? (200 + curCh) : (100 + curCh);
            header->audioInBox.setSelectedId(selAudio, juce::dontSendNotification);
            header->audioInBox.onChange = [this, i, h = header.get()]
            {
                const int id = h->audioInBox.getSelectedId();
                if (id >= 200)
                    engine.setLaneAudioInput(i, id - 200, true);
                else if (id >= 100)
                    engine.setLaneAudioInput(i, id - 100, false);
                else
                    engine.setLaneAudioInput(i, -1, false);
            };
            addAndMakeVisible(header->audioInBox);

            header->monitorBtn.setClickingTogglesState(true);
            header->monitorBtn.setToggleState(lane->inputMonitor.load(), juce::dontSendNotification);
            header->monitorBtn.setTooltip("Monitor audio");
            header->monitorBtn.setColours(panelRaised, accent.darker(0.45f), dimText, juce::Colours::white);
            header->monitorBtn.onClick = [this, i, h = header.get()]
            {
                engine.setLaneInputMonitor(i, h->monitorBtn.getToggleState());
            };
            addAndMakeVisible(header->monitorBtn);
        }
        else if (lane->type == LaneType::tracker)
        {
            const auto outs = juce::MidiOutput::getAvailableDevices();
            header->midiOutIds.clear();
            header->midiOutBox.clear(juce::dontSendNotification);
            header->midiOutBox.addItem("MIDI: Off", 1);

            int selOut = 1;
            int nextId = 2;
            const int curTarget = lane->midiTargetLane.load();

            for (int t = 0; t < engine.getNumLanes(); ++t)
            {
                if (t == i) continue;
                auto* tl = engine.getLane(t);
                if (tl == nullptr || (tl->type != LaneType::midi && tl->type != LaneType::vst))
                    continue;
                const juce::String prefix = (tl->type == LaneType::vst) ? "VST: " : "MIDI: ";
                header->midiOutIds.add("LANE:" + juce::String(t));
                header->midiOutBox.addItem(prefix + tl->name, nextId);
                if (curTarget == t)
                    selOut = nextId;
                ++nextId;
            }
            for (int k = 0; k < outs.size(); ++k)
            {
                header->midiOutIds.add("DEV:" + outs[k].identifier);
                header->midiOutBox.addItem("OUT: " + outs[k].name, nextId);
                if (curTarget < 0 && outs[k].identifier == lane->midiOutId)
                    selOut = nextId;
                ++nextId;
            }

            header->midiOutBox.setSelectedId(selOut, juce::dontSendNotification);
            header->midiOutBox.setTooltip("MIDI target (VST/MIDI lane or device)");
            header->midiOutBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
            header->midiOutBox.setColour(juce::ComboBox::textColourId, textColour);
            header->midiOutBox.setColour(juce::ComboBox::outlineColourId, lineColour);
            header->midiOutBox.onChange = [this, i, h = header.get()]
            {
                const int idx = h->midiOutBox.getSelectedId() - 2;
                if (idx < 0 || idx >= h->midiOutIds.size())
                {
                    engine.setLaneMidiTarget(i, -1);
                    engine.setLaneMidiOutput(i, {});
                    return;
                }
                const auto entry = h->midiOutIds[idx];
                if (entry.startsWith("LANE:"))
                {
                    engine.setLaneMidiOutput(i, {});
                    engine.setLaneMidiTarget(i, entry.substring(5).getIntValue());
                }
                else if (entry.startsWith("DEV:"))
                {
                    engine.setLaneMidiTarget(i, -1);
                    engine.setLaneMidiOutput(i, entry.substring(4));
                }
            };
            addAndMakeVisible(header->midiOutBox);

            header->midiOutChBox.clear(juce::dontSendNotification);
            header->midiOutChBox.addItem("ALL", 1);
            for (int ch = 1; ch <= 16; ++ch)
                header->midiOutChBox.addItem(juce::String(ch), ch + 1);
            header->midiOutChBox.setSelectedId(juce::jlimit(0, 16, lane->midiRouteChannel.load()) + 1,
                                               juce::dontSendNotification);
            header->midiOutChBox.setTooltip("MIDI channel filter");
            header->midiOutChBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
            header->midiOutChBox.setColour(juce::ComboBox::textColourId, textColour);
            header->midiOutChBox.setColour(juce::ComboBox::outlineColourId, lineColour);
            header->midiOutChBox.onChange = [this, i, h = header.get()]
            {
                engine.setLaneMidiRouteChannel(i, juce::jlimit(0, 16, h->midiOutChBox.getSelectedId() - 1));
            };
            addAndMakeVisible(header->midiOutChBox);
        }

        headers.push_back(std::move(header));

        if (lane->type == LaneType::tracker && lane->processor != nullptr)
        {
            for (int ch = 0; ch < FrankensteinAudioProcessor::channelCount; ++ch)
            {
                if (!lane->processor->trackHasData(ch))
                    continue;
                auto sub = std::make_unique<SubHeader>();
                sub->laneIndex = i;
                sub->subTrack = ch;
                const auto samplePath = lane->processor->getSamplePath(ch);
                const auto sampleBase = samplePath.isNotEmpty()
                    ? juce::File(samplePath).getFileNameWithoutExtension()
                    : juce::String();
                const juce::String title = sampleBase.isNotEmpty()
                    ? ("T" + juce::String(ch + 1) + "  " + sampleBase)
                    : ("T" + juce::String(ch + 1));
                sub->name.setText(title, juce::dontSendNotification);
                sub->name.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
                sub->name.setColour(juce::Label::textColourId, trackColour(ch));
                sub->name.setTooltip("Tracker track " + juce::String(ch + 1));
                sub->name.addMouseListener(this, false);
                addAndMakeVisible(sub->name);

                sub->mute.setButtonText("M");
                sub->mute.setTooltip("Mute Tracker track " + juce::String(ch + 1));
                sub->mute.setToggleState(lane->processor->isTrackMuted(ch), juce::dontSendNotification);
                sub->mute.onClick = [this, i, ch, s = sub.get()]
                {
                    if (auto* l = engine.getLane(i); l != nullptr && l->processor != nullptr)
                        l->processor->setTrackMuted(ch, s->mute.getToggleState());
                    repaint();
                };
                sub->mute.setColour(juce::ToggleButton::textColourId, dimText);
                sub->mute.setColour(juce::ToggleButton::tickColourId, juce::Colour(0xffe09f3e));
                addAndMakeVisible(sub->mute);

                sub->solo.setButtonText("S");
                sub->solo.setTooltip("Solo Tracker track " + juce::String(ch + 1));
                sub->solo.setToggleState(lane->processor->isTrackSoloed(ch), juce::dontSendNotification);
                sub->solo.onClick = [this, i, ch, s = sub.get()]
                {
                    if (auto* l = engine.getLane(i); l != nullptr && l->processor != nullptr)
                        l->processor->setTrackSoloed(ch, s->solo.getToggleState());
                    repaint();
                };
                sub->solo.setColour(juce::ToggleButton::textColourId, dimText);
                sub->solo.setColour(juce::ToggleButton::tickColourId, juce::Colour(0xffe8c547));
                addAndMakeVisible(sub->solo);

                subHeaders.push_back(std::move(sub));
            }
        }
    }

    resized();
    repaint();
}

void LaneHeaders::paint(juce::Graphics& g)
{
    g.fillAll(panel);
    g.setColour(lineColour);
    g.drawVerticalLine(getWidth() - 1, 0.0f, static_cast<float>(getHeight()));
    g.drawHorizontalLine(TimelineCanvas::rulerHeight - 1, 0.0f, static_cast<float>(getWidth()));

    g.setColour(dimText);
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    // Pinned + ADD LANE button sits in the top-left ruler corner.

    const auto rows = buildArrangerRows(engine);
    for (const auto& r : rows)
    {
        if (r.subTrack >= 0)
        {
            g.setColour(background.darker(0.15f));
            g.fillRect(0, r.y, getWidth(), r.height);
            g.setColour(lineColour.withAlpha(0.45f));
            g.drawHorizontalLine(r.y + r.height - 1, 0.0f, static_cast<float>(getWidth()));
            const auto col = trackColour(r.subTrack);
            g.setColour(col.withAlpha(0.85f));
            g.fillRect(10, r.y + 4, 3, r.height - 9);

            // Live mini peak meter for this Tracker track.
            if (const auto* laneObj = engine.getLane(r.laneIndex); laneObj != nullptr && laneObj->processor != nullptr)
            {
                const float peak = juce::jlimit(0.0f, 1.0f, laneObj->processor->getTrackPeakLevel(r.subTrack));
                const int mW = 28;
                const int mX = getWidth() - mW - 8;
                const int mY = r.y + r.height / 2 - 2;
                g.setColour(background.darker(0.45f));
                g.fillRoundedRectangle(static_cast<float>(mX), static_cast<float>(mY), static_cast<float>(mW), 4.0f, 1.5f);
                if (peak > 0.01f)
                {
                    g.setColour(col);
                    g.fillRoundedRectangle(static_cast<float>(mX), static_cast<float>(mY), static_cast<float>(mW) * peak, 4.0f, 1.5f);
                }
            }
            continue;
        }
        const auto i = static_cast<size_t>(r.laneIndex);
        const auto y = r.y;
        const bool isSel = (r.laneIndex == selectedLane);
        if (isSel)
        {
            g.setColour(accent.withAlpha(0.14f));
            g.fillRect(0, y, getWidth(), TimelineCanvas::laneHeight);
            g.setColour(accent.withAlpha(0.85f));
            g.drawRect(0, y, getWidth() - 1, TimelineCanvas::laneHeight - 1, 1);
        }
        g.setColour(lineColour);
        g.drawHorizontalLine(y + TimelineCanvas::laneHeight - 1, 0.0f, static_cast<float>(getWidth()));
        const auto* laneObj = engine.getLane(r.laneIndex);
        g.setColour(laneObj != nullptr ? laneTypeColour(laneObj->type) : trackColour(static_cast<int>(i)));
        g.fillRect(0, y + 4, 3, TimelineCanvas::laneHeight - 9);
    }
}

void LaneHeaders::mouseDown(const juce::MouseEvent& event)
{
    const auto pos = event.getEventRelativeTo(this).getPosition();
    if (pos.y >= TimelineCanvas::rulerHeight)
    {
        const auto rows = buildArrangerRows(engine);
        const int rIdx = rowIndexAtY(rows, pos.y);
        if (rIdx >= 0)
        {
            const auto& r = rows[static_cast<size_t>(rIdx)];
            selectedLane = r.laneIndex;
            if (r.subTrack >= 0)
            {
                if (onSubLaneSelected)
                    onSubLaneSelected(r.laneIndex, r.subTrack);
            }
            else if (onLaneSelected)
            {
                onLaneSelected(r.laneIndex);
            }
            repaint();
        }
    }
}

void LaneHeaders::resized()
{
    const auto rows = buildArrangerRows(engine);
    size_t subIdx = 0;
    for (const auto& r : rows)
    {
        if (r.subTrack >= 0)
        {
            if (subIdx < subHeaders.size())
            {
                auto& s = *subHeaders[subIdx++];
                s.name.setBounds(16, r.y + 4, getWidth() - 108, r.height - 8);
                s.mute.setBounds(getWidth() - 88, r.y + 5, 22, r.height - 10);
                s.solo.setBounds(getWidth() - 64, r.y + 5, 22, r.height - 10);
            }
            continue;
        }
        const auto i = static_cast<size_t>(r.laneIndex);
        if (i >= headers.size())
            continue;
        auto& h = *headers[i];
        const auto y = r.y;
        h.name.setBounds(10, y + 4, h.type == LaneType::vst ? (getWidth() - 46) : (getWidth() - 20), 18);
        if (h.type == LaneType::vst)
            h.vstUiBtn.setBounds(getWidth() - 34, y + 3, 26, 18);
        h.mute.setBounds(8, y + 25, 24, 23);
        h.solo.setBounds(34, y + 25, 24, 23);
        if (h.type != LaneType::tracker)
        {
            h.recArmBtn.setBounds(60, y + 25, 24, 23);
            h.edit.setBounds(86, y + 25, 26, 23);
        }
        else
        {
            h.edit.setBounds(60, y + 25, 26, 23);
        }
        h.remove.setBounds(getWidth() - 34, y + 25, 26, 23);
        if (h.type == LaneType::midi || h.type == LaneType::vst)
        {
            h.edit.setBounds(86, y + 25, 26, 23);
            h.monitorBtn.setBounds(114, y + 25, 26, 23);
            const int avail = getWidth() - 16;
            const int chW = 42;
            const int devW = juce::jmax(36, (avail - chW * 2 - 6) / 2);
            int rx = 8;
            h.midiInBox.setBounds(rx, y + 53, devW, 20);
            rx += devW + 2;
            h.midiInChBox.setBounds(rx, y + 53, chW, 20);
            rx += chW + 2;
            h.midiOutBox.setBounds(rx, y + 53, devW, 20);
            rx += devW + 2;
            h.midiOutChBox.setBounds(rx, y + 53, chW, 20);
        }
        else if (h.type == LaneType::audio)
        {
            h.audioInBox.setBounds(8, y + 53, getWidth() - 62, 20);
            h.monitorBtn.setBounds(getWidth() - 50, y + 53, 40, 20);
        }
        else if (h.type == LaneType::tracker)
        {
            h.midiOutBox.setBounds(8, y + 53, getWidth() - 62, 20);
            h.midiOutChBox.setBounds(getWidth() - 52, y + 53, 42, 20);
        }
    }


}

//  ---- Both -------------------------------------------------------------------------------------

ArrangerView::ArrangerView(StudioEngine& engineToUse)
    : engine(engineToUse), headers(engineToUse), canvas(engineToUse), subMixer(engineToUse)
{
    addAndMakeVisible(headers);

    pinnedAddButton.setTooltip("Add lane (max 99)");
    pinnedAddButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Tracker Lane (8 tracks, 16 cells)");
        menu.addItem(2, "Audio Lane (waveforms, stretch, reverse)");
        menu.addItem(3, "MIDI Lane (Piano Roll + MIDI routing)");
        menu.addItem(4, "VST Lane (VST3 instrument + Piano Roll)");
        menu.addItem(5, "Dusty Lanes (Decks A-D -> Mixer)");
        juce::Component::SafePointer<ArrangerView> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(pinnedAddButton),
                           [safe](int result)
        {
            if (safe == nullptr || result == 0)
                return;
            if (result == 1) safe->engine.addLane(LaneType::tracker);
            else if (result == 2) safe->engine.addLane(LaneType::audio);
            else if (result == 3) safe->engine.addLane(LaneType::midi);
            else if (result == 4) safe->engine.addLane(LaneType::vst);
            else if (result == 5) safe->engine.addDustyLanes();
        });
    };
    addAndMakeVisible(pinnedAddButton);

    viewport.setViewedComponent(&canvas, false);
    viewport.setScrollBarsShown(true, true);
    viewport.setSingleStepSizes(48, 48);
    viewport.onScrolled = [this]
    {
        constexpr int headerWidth = 214;
        const int subMixerH = subMixer.isVisible() ? juce::jlimit(210, juce::jmax(210, getHeight() / 2), 255) : 0;
        const int mainH = juce::jmax(80, getHeight() - subMixerH);
        const int viewY = viewport.getViewPositionY();
        headers.setBounds(0, -viewY, headerWidth, juce::jmax(mainH, canvas.getHeight()) + viewY);
    };
    addAndMakeVisible(viewport);

    subMixer.onCloseRequested = [this]
    {
        subMixer.setVisible(false);
        resized();
    };
    subMixer.onOpenTrackerRequested = [this](int lane)
    {
        if (onEditLane)
            onEditLane(lane);
    };
    addChildComponent(subMixer);

    canvas.onOpenClip = [this](int lane, int pattern, int iter) { if (onOpenClip) onOpenClip(lane, pattern, iter); };
    canvas.onOpenMidiClip = [this](int lane, int clipId) { if (onOpenMidiClip) onOpenMidiClip(lane, clipId); };
    canvas.onOpenAudioClip = [this](int lane, int clipId) { if (onOpenAudioClip) onOpenAudioClip(lane, clipId); };
    canvas.onSubLanesChanged = [this] { lanesChanged(); };
    headers.onLaneSelected = [this](int lane)
    {
        canvas.setSelectedLaneOnly(lane);
        canvas.grabKeyboardFocus();
        if (auto* l = engine.getLane(lane))
        {
            const auto clips = l->getClips();
            const int targetClipId = (clips != nullptr && !clips->empty()) ? clips->front().id : -1;
            if (l->type == LaneType::audio)
            {
                if (onOpenAudioClip)
                    onOpenAudioClip(lane, targetClipId);
            }
            else if (l->type == LaneType::midi || l->type == LaneType::vst)
            {
                if (onOpenMidiClip)
                    onOpenMidiClip(lane, targetClipId);
            }
        }
    };
    headers.onSubLaneSelected = [this](int lane, int subTrack)
    {
        canvas.setSelectedLaneOnly(lane);
        subMixer.setLane(lane, subTrack);
        subMixer.setVisible(true);
        resized();
    };
    headers.onEditLane = [this](int lane) { if (onEditLane) onEditLane(lane); };
    headers.onOpenDustyDeck = [this] { if (onOpenDustyDeck) onOpenDustyDeck(); };
    headers.onOpenMidiClip = [this](int lane, int clipId) { if (onOpenMidiClip) onOpenMidiClip(lane, clipId); };
    headers.onOpenAudioClip = [this](int lane, int clipId) { if (onOpenAudioClip) onOpenAudioClip(lane, clipId); };

    lanesChanged();
}

void ArrangerView::lanesChanged()
{
    pinnedAddButton.setColour(juce::TextButton::buttonColourId, panelRaised);
    pinnedAddButton.setColour(juce::TextButton::textColourOffId, textColour);
    headers.rebuild();
    canvas.refreshSize();
    pinnedAddButton.setEnabled(engine.getNumLanes() < maxLanes);
    subMixer.refreshTheme();
    if (subMixer.isVisible())
    {
        auto* subLane = engine.getLane(subMixer.getLaneIndex());
        if (subLane == nullptr || subLane->type != LaneType::tracker)
            subMixer.setVisible(false);
        else
            subMixer.setLane(subMixer.getLaneIndex());
    }
    resized();
}

void ArrangerView::paint(juce::Graphics& g)
{
    g.fillAll(background);
}

void ArrangerView::resized()
{
    constexpr int headerWidth = 214;
    const int subMixerH = subMixer.isVisible() ? juce::jlimit(210, juce::jmax(210, getHeight() / 2), 255) : 0;
    const int mainH = juce::jmax(80, getHeight() - subMixerH);
    const int viewY = viewport.getViewPositionY();
    headers.setBounds(0, -viewY, headerWidth, juce::jmax(mainH, canvas.getHeight()) + viewY);
    pinnedAddButton.setColour(juce::TextButton::buttonColourId, panelRaised);
    pinnedAddButton.setColour(juce::TextButton::textColourOffId, textColour);
    pinnedAddButton.setBounds(8, 3, headerWidth - 16, TimelineCanvas::rulerHeight - 6);
    pinnedAddButton.toFront(false);
    viewport.setBounds(headerWidth, 0, getWidth() - headerWidth, mainH);
    headers.resized();

    if (subMixer.isVisible())
    {
        subMixer.setBounds(0, mainH, getWidth(), subMixerH);
        subMixer.toFront(false);
    }
}
}
