#include "PianoRollView.h"
#include "CoreInstruments.h"
#include <random>
#include <algorithm>
#include <cmath>

namespace studio
{
namespace
{
const char* const kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}

// ---- PianoRollView::Grid -------------------------------------------------------------------------

PianoRollView::Grid::Grid(PianoRollView& ownerIn) : owner(ownerIn)
{
    setWantsKeyboardFocus(true);
}

bool PianoRollView::Grid::isBlackKey(int note)
{
    const int n = ((note % 12) + 12) % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

int PianoRollView::Grid::noteAtY(int y) const
{
    const int row = juce::jlimit(0, numNotes - 1, y / rowHeight);
    return highestNote - row;
}

int PianoRollView::Grid::yForNote(int note) const
{
    return (highestNote - juce::jlimit(lowestNote, highestNote, note)) * rowHeight;
}

double PianoRollView::Grid::beatAtX(int x) const
{
    return juce::jmax(0.0, static_cast<double>(x - keyWidth) / static_cast<double>(pixelsPerBeat));
}

int PianoRollView::Grid::xForBeat(double beat) const
{
    return keyWidth + static_cast<int>(std::round(beat * static_cast<double>(pixelsPerBeat)));
}

double PianoRollView::Grid::snapBeat(double beat) const
{
    if (snapBeats <= 0.0)
        return juce::jmax(0.0, beat);
    return juce::jmax(0.0, std::floor(beat / snapBeats + 1.0e-9) * snapBeats);
}

juce::Rectangle<float> PianoRollView::Grid::rectForNote(const MidiNote& mn) const
{
    const float x = static_cast<float>(xForBeat(mn.startBeat));
    const float w = juce::jmax(6.0f, static_cast<float>(mn.lengthBeats * static_cast<double>(pixelsPerBeat)));
    const float y = static_cast<float>(yForNote(mn.note)) + 1.0f;
    const float h = static_cast<float>(rowHeight) - 2.0f;
    return { x, y, w, h };
}

int PianoRollView::Grid::findNoteAt(juce::Point<int> pt, bool& onRightEdge) const
{
    onRightEdge = false;
    Clip clip;
    if (owner.findClipCopy(clip) == nullptr)
        return -1;

    const auto ptf = pt.toFloat();
    for (auto it = clip.midiNotes.rbegin(); it != clip.midiNotes.rend(); ++it)
    {
        const auto r = rectForNote(*it);
        if (r.contains(ptf))
        {
            onRightEdge = (ptf.x >= r.getRight() - 7.0f);
            return it->id;
        }
    }
    return -1;
}

void PianoRollView::Grid::refreshSize()
{
    Clip clip;
    const int lengthBeats = (owner.findClipCopy(clip) != nullptr) ? juce::jmax(4, clip.lengthBeats) : 16;
    const int w = keyWidth + static_cast<int>(std::ceil(lengthBeats * pixelsPerBeat)) + 40;
    const int h = numNotes * rowHeight;
    setSize(w, h);
    repaint();
}

void PianoRollView::Grid::selectAllNotes()
{
    Clip clip;
    if (owner.findClipCopy(clip) == nullptr)
        return;
    selectedNoteIds.clear();
    selectedNoteId = -1;
    for (const auto& mn : clip.midiNotes)
    {
        selectedNoteIds.insert(mn.id);
        selectedNoteId = mn.id;
    }
    repaint();
}

void PianoRollView::Grid::deleteSelectedNote()
{
    std::set<int> toDelete = selectedNoteIds;
    if (selectedNoteId >= 0)
        toDelete.insert(selectedNoteId);
    if (toDelete.empty())
        return;
    selectedNoteIds.clear();
    selectedNoteId = -1;
    owner.engine.pushUndoSnapshot();
    owner.modifyTargetClip([toDelete](Clip& c)
    {
        c.midiNotes.erase(
            std::remove_if(c.midiNotes.begin(), c.midiNotes.end(),
                           [&toDelete](const MidiNote& mn) { return toDelete.count(mn.id) > 0; }),
            c.midiNotes.end());
    });
    repaint();
}

void PianoRollView::Grid::paint(juce::Graphics& g)
{
    g.fillAll(owner.bgColour);

    Clip clip;
    const bool hasClip = (owner.findClipCopy(clip) != nullptr);
    const int lengthBeats = hasClip ? juce::jmax(1, clip.lengthBeats) : 16;
    const int gridRight = xForBeat(static_cast<double>(lengthBeats));

    int selectedNotePitch = -1;
    if (hasClip && selectedNoteId >= 0)
        for (const auto& mn : clip.midiNotes)
            if (mn.id == selectedNoteId) { selectedNotePitch = mn.note; break; }

    // Alternating bar/beat vertical tinting matching TrackerGrid row cadence.
    const double step = snapBeats > 0.0 ? snapBeats : 1.0;
    for (double b = 0.0; b < static_cast<double>(lengthBeats) - 1.0e-6; b += 1.0)
    {
        const int x = xForBeat(b);
        const int w = xForBeat(b + 1.0) - x;
        const bool isBar = std::abs(std::fmod(b, owner.engine.getBeatsPerBar())) < 1.0e-5;
        if (isBar)
        {
            g.setColour(owner.panelColour.withAlpha(0.28f));
            g.fillRect(x, 0, w, getHeight());
        }
    }

    const auto clipBounds = g.getClipBounds();

    // Horizontal pitch rows matching TrackerGrid styling (clip-culled).
    for (int note = lowestNote; note <= highestNote; ++note)
    {
        const int y = yForNote(note);
        if (y + rowHeight < clipBounds.getY() || y > clipBounds.getBottom())
            continue;
        const bool isC = ((note % 12) + 12) % 12 == 0;
        const bool isSelectedRow = (note == selectedNotePitch);

        if (isSelectedRow)
        {
            g.setColour(owner.accentColour.withAlpha(0.10f));
            g.fillRect(keyWidth, y, getWidth() - keyWidth, rowHeight);
            g.setColour(owner.accentColour.withAlpha(0.55f));
            g.drawHorizontalLine(y, static_cast<float>(keyWidth), static_cast<float>(getWidth()));
            g.drawHorizontalLine(y + rowHeight - 1, static_cast<float>(keyWidth), static_cast<float>(getWidth()));
        }
        else
        {
            g.setColour(owner.lineColour.withAlpha(isC ? 0.85f : 0.38f));
            g.drawHorizontalLine(y + rowHeight - 1, static_cast<float>(keyWidth), static_cast<float>(getWidth()));
        }
    }

    // Vertical snap/beat/bar dividers.
    for (double b = 0.0; b <= static_cast<double>(lengthBeats) + 1.0e-6; b += step)
    {
        const int x = xForBeat(b);
        const bool isBar = std::abs(std::fmod(b, owner.engine.getBeatsPerBar())) < 1.0e-5;
        const bool isBeat = std::abs(std::fmod(b, 1.0)) < 1.0e-5;

        if (isBar)
            g.setColour(owner.lineColour.brighter(0.45f));
        else if (isBeat)
            g.setColour(owner.lineColour.withAlpha(0.85f));
        else
            g.setColour(owner.lineColour.withAlpha(0.32f));

        g.drawVerticalLine(x, 0.0f, static_cast<float>(getHeight()));
    }

    // Shade beyond clip end.
    if (gridRight < getWidth())
    {
        g.setColour(owner.bgColour.withAlpha(0.60f));
        g.fillRect(gridRight, 0, getWidth() - gridRight, getHeight());
    }

    // Playhead column band (works in both Arranger and SEQ Piano Roll, playing or paused).
    if (hasClip)
    {
        const double pos = owner.engine.getPositionBeats();
        const bool isPlay = owner.engine.isPlaying();
        bool showHead = false;
        double rel = 0.0;
        if (owner.targetSeqSlot >= 0)
        {
            const double loopLen = juce::jmax(1.0, static_cast<double>(clip.lengthBeats));
            auto* lane = owner.engine.getLane(owner.targetLane);
            const bool slotActive = (lane != nullptr && (lane->activeSeqSlot.load() == owner.targetSeqSlot
                                                         || lane->recSeqSlot.load() == owner.targetSeqSlot));
            if (slotActive || !isPlay)
            {
                rel = std::fmod(juce::jmax(0.0, pos), loopLen);
                showHead = true;
            }
        }
        else if (pos >= static_cast<double>(clip.startBeat) && pos < static_cast<double>(clip.endBeat()))
        {
            rel = pos - static_cast<double>(clip.startBeat);
            showHead = true;
        }
        if (showHead)
        {
            const int px = xForBeat(rel);
            const int bandW = juce::jmax(10, static_cast<int>(step * pixelsPerBeat));
            g.setColour(owner.accentColour.withAlpha(isPlay ? 0.16f : 0.08f));
            g.fillRect(px, 0, bandW, getHeight());
            g.setColour(isPlay ? owner.accentColour : owner.accentColour.withAlpha(0.65f));
            g.fillRect(px - 1, 0, 2, getHeight());
            // Top triangle flag for clear visibility
            juce::Path tri;
            tri.addTriangle(static_cast<float>(px - 5), 0.0f,
                            static_cast<float>(px + 5), 0.0f,
                            static_cast<float>(px), 7.0f);
            g.fillPath(tri);
        }
    }

    // Notes drawn as TrackerGrid-style rounded pill cells: "C-4 64" (note + hex velocity).
    if (hasClip)
    {
        for (const auto& mn : clip.midiNotes)
        {
            const auto r = rectForNote(mn);
            const bool selected = (mn.id == selectedNoteId || selectedNoteIds.count(mn.id) > 0);
            const float baseAlpha = selected ? 0.34f : (0.14f + 0.16f * (static_cast<float>(mn.velocity) / 127.0f));
            const float fillAlpha = mn.muted ? 0.07f : baseAlpha;
            const juce::Colour noteCol = mn.muted ? owner.dimColour : owner.accentColour;

            g.setColour(noteCol.withAlpha(fillAlpha));
            g.fillRoundedRectangle(r, 3.0f);

            g.setColour(selected ? owner.textColour : noteCol.withAlpha(mn.muted ? 0.45f : 0.90f));
            g.drawRoundedRectangle(r.reduced(0.5f), 3.0f, selected ? 1.5f : 1.0f);

            if (r.getWidth() >= 22.0f)
            {
                const int oct = (mn.note / 12) - 1;
                juce::String nStr = juce::String(kNoteNames[mn.note % 12]);
                if (nStr.length() == 1) nStr += "-";
                nStr += juce::String(oct);
                if (mn.muted)
                    nStr += " M";
                else if (r.getWidth() >= 48.0f)
                    nStr += " " + juce::String::toHexString(mn.velocity).toUpperCase().paddedLeft('0', 2);

                g.setColour(selected ? owner.textColour : noteCol);
                g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
                g.drawText(nStr, r.reduced(4.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, false);
            }
        }
    }

    // Rectangle marquee selection overlay.
    if (dragMode == DragMode::marquee && !marqueeRect.isEmpty())
    {
        g.setColour(owner.accentColour.withAlpha(0.16f));
        g.fillRect(marqueeRect);
        g.setColour(owner.accentColour.withAlpha(0.85f));
        g.drawRect(marqueeRect, 1.0f);
    }

    // Dark Tracker-styled note column strip on the left.
    auto* liveLane = owner.engine.getLane(owner.targetLane);
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    for (int note = lowestNote; note <= highestNote; ++note)
    {
        const int y = yForNote(note);
        const bool black = isBlackKey(note);
        const bool isC = ((note % 12) + 12) % 12 == 0;
        const bool isSelectedRow = (note == selectedNotePitch);
        const bool isLiveHeld = (liveLane != nullptr && note >= 0 && note < 128
                                 && liveLane->liveKeysHeld[static_cast<size_t>(note)].load(std::memory_order_relaxed));

        g.setColour(isLiveHeld ? owner.accentColour.brighter(0.25f)
                               : (isSelectedRow ? owner.accentColour.withAlpha(0.22f)
                                                : (black ? owner.bgColour.darker(0.15f) : owner.panelColour)));
        g.fillRect(0, y, keyWidth - 1, rowHeight);

        g.setColour(owner.lineColour.withAlpha(isC ? 0.85f : 0.38f));
        g.drawHorizontalLine(y + rowHeight - 1, 0.0f, static_cast<float>(keyWidth));

        if (isC || isSelectedRow || isLiveHeld)
        {
            const int oct = (note / 12) - 1;
            juce::String lbl = juce::String(kNoteNames[note % 12]);
            if (lbl.length() == 1) lbl += "-";
            lbl += juce::String(oct);
            g.setColour(isLiveHeld ? owner.bgColour : (isC ? owner.accentColour : owner.textColour));
            g.drawText(lbl, 4, y, keyWidth - 10, rowHeight, juce::Justification::centredRight, false);
        }
    }
    g.setColour(owner.lineColour.brighter(0.25f));
    g.drawVerticalLine(keyWidth - 1, 0.0f, static_cast<float>(getHeight()));
}

void PianoRollView::Grid::cutSelectedNote()
{
    copySelectedNote();
    deleteSelectedNote();
}

void PianoRollView::Grid::copySelectedNote()
{
    if (selectedNoteId < 0)
        return;
    Clip clip;
    if (owner.findClipCopy(clip) == nullptr)
        return;
    for (const auto& mn : clip.midiNotes)
    {
        if (mn.id == selectedNoteId)
        {
            clipboardNote = mn;
            hasClipboardNote = true;
            return;
        }
    }
}

void PianoRollView::Grid::pasteNoteAt(double beat)
{
    if (!hasClipboardNote)
        return;
    Clip clip;
    if (owner.findClipCopy(clip) == nullptr)
        return;

    const double start = juce::jlimit(0.0, juce::jmax(0.0, static_cast<double>(clip.lengthBeats) - 0.0625),
                                      snapBeat(beat));
    const double len = juce::jmin(clipboardNote.lengthBeats, static_cast<double>(clip.lengthBeats) - start);
    if (len <= 0.0)
        return;

    owner.engine.pushUndoSnapshot();
    int newId = -1;
    owner.modifyTargetClip([&](Clip& c)
    {
        MidiNote mn = clipboardNote;
        mn.id = c.nextNoteId++;
        mn.startBeat = start;
        mn.lengthBeats = juce::jmax(0.0625, len);
        newId = mn.id;
        c.midiNotes.push_back(mn);
    });
    selectedNoteId = newId;
    repaint();
}

void PianoRollView::Grid::splitNote(int noteId, double splitBeat)
{
    if (noteId < 0)
        return;
    Clip clip;
    if (owner.findClipCopy(clip) == nullptr)
        return;

    const double minLen = 0.0625;
    double targetSplit = snapBeats > 0.0 ? std::round(splitBeat / snapBeats) * snapBeats : splitBeat;
    bool canSplit = false;
    for (const auto& mn : clip.midiNotes)
    {
        if (mn.id == noteId)
        {
            if (targetSplit <= mn.startBeat + minLen || targetSplit >= mn.startBeat + mn.lengthBeats - minLen)
                targetSplit = mn.startBeat + mn.lengthBeats * 0.5;
            canSplit = (targetSplit > mn.startBeat + minLen && targetSplit < mn.startBeat + mn.lengthBeats - minLen);
            break;
        }
    }
    if (!canSplit)
        return;

    owner.engine.pushUndoSnapshot();
    int secondId = -1;
    owner.modifyTargetClip([&](Clip& c)
    {
        for (size_t i = 0; i < c.midiNotes.size(); ++i)
        {
            auto& mn = c.midiNotes[i];
            if (mn.id != noteId)
                continue;
            const double origEnd = mn.startBeat + mn.lengthBeats;
            mn.lengthBeats = targetSplit - mn.startBeat;

            MidiNote second;
            second.id = c.nextNoteId++;
            second.note = mn.note;
            second.velocity = mn.velocity;
            second.startBeat = targetSplit;
            second.lengthBeats = origEnd - targetSplit;
            secondId = second.id;
            c.midiNotes.push_back(second);
            break;
        }
    });
    if (secondId >= 0)
        selectedNoteId = secondId;
    repaint();
}

void PianoRollView::Grid::divideNotesInPlace(int noteId, int parts)
{
    if (noteId < 0 && selectedNoteId < 0 && selectedNoteIds.empty())
        return;

    std::set<int> targets;
    if (noteId >= 0 && selectedNoteIds.count(noteId) > 0)
        targets = selectedNoteIds;
    else if (noteId >= 0)
        targets.insert(noteId);
    else if (!selectedNoteIds.empty())
        targets = selectedNoteIds;
    else if (selectedNoteId >= 0)
        targets.insert(selectedNoteId);

    if (targets.empty())
        return;

    const double minLen = 0.03125;
    const double gridStep = (snapBeats > 0.0) ? snapBeats : 0.25;

    // Verify at least one note can actually be divided before pushing undo
    Clip clip;
    if (owner.findClipCopy(clip) == nullptr)
        return;

    bool anyDivisible = false;
    for (const auto& mn : clip.midiNotes)
    {
        if (targets.count(mn.id) == 0)
            continue;
        if (parts >= 2)
        {
            if (mn.lengthBeats / static_cast<double>(parts) >= minLen)
                anyDivisible = true;
        }
        else
        {
            const double origEnd = mn.startBeat + mn.lengthBeats;
            const double firstCut = std::floor((mn.startBeat + 1e-6) / gridStep + 1.0) * gridStep;
            if (firstCut > mn.startBeat + minLen && firstCut < origEnd - minLen)
                anyDivisible = true;
        }
    }
    if (!anyDivisible)
        return;

    owner.engine.pushUndoSnapshot();
    std::set<int> newSelection;
    int lastId = -1;

    owner.modifyTargetClip([&](Clip& c)
    {
        std::vector<MidiNote> added;
        for (auto& mn : c.midiNotes)
        {
            if (targets.count(mn.id) == 0)
                continue;

            const MidiNote base = mn;
            const double origStart = base.startBeat;
            const double origEnd = base.startBeat + base.lengthBeats;

            std::vector<double> cuts;
            if (parts >= 2)
            {
                const double segLen = base.lengthBeats / static_cast<double>(parts);
                if (segLen < minLen)
                {
                    newSelection.insert(mn.id);
                    lastId = mn.id;
                    continue;
                }
                for (int k = 1; k < parts; ++k)
                    cuts.push_back(origStart + segLen * static_cast<double>(k));
            }
            else
            {
                double b = std::floor((origStart + 1e-6) / gridStep + 1.0) * gridStep;
                while (b < origEnd - minLen)
                {
                    if (b > origStart + minLen)
                        cuts.push_back(b);
                    b += gridStep;
                }
                if (cuts.empty())
                {
                    newSelection.insert(mn.id);
                    lastId = mn.id;
                    continue;
                }
            }

            // First slice reuses the original note
            mn.lengthBeats = cuts.front() - origStart;
            newSelection.insert(mn.id);
            lastId = mn.id;

            // Remaining slices copy all note properties (pitch, vel, mute, expression)
            for (size_t k = 0; k < cuts.size(); ++k)
            {
                const double segStart = cuts[k];
                const double segEnd = (k + 1 < cuts.size()) ? cuts[k + 1] : origEnd;
                MidiNote seg = base;
                seg.id = c.nextNoteId++;
                seg.startBeat = segStart;
                seg.lengthBeats = juce::jmax(minLen, segEnd - segStart);
                newSelection.insert(seg.id);
                lastId = seg.id;
                added.push_back(seg);
            }
        }
        for (const auto& s : added)
            c.midiNotes.push_back(s);
    });

    if (!newSelection.empty())
    {
        selectedNoteIds = std::move(newSelection);
        selectedNoteId = lastId;
    }
    owner.syncExpressionFromSelected();
    repaint();
}

void PianoRollView::Grid::joinSelectedNote()
{
    owner.engine.pushUndoSnapshot();
    int joinedId = selectedNoteId;
    owner.modifyTargetClip([&](Clip& c)
    {
        auto& notes = c.midiNotes;
        if (notes.size() < 2)
            return;

        if (selectedNoteId >= 0)
        {
            const MidiNote* sel = nullptr;
            for (const auto& mn : notes)
                if (mn.id == selectedNoteId) { sel = &mn; break; }
            if (sel != nullptr)
            {
                int nextIdx = -1;
                double bestStart = 1.0e9;
                for (size_t i = 0; i < notes.size(); ++i)
                {
                    const auto& cand = notes[i];
                    if (cand.id != sel->id && cand.note == sel->note
                        && cand.startBeat >= sel->startBeat + sel->lengthBeats - 0.01
                        && cand.startBeat < bestStart)
                    {
                        bestStart = cand.startBeat;
                        nextIdx = static_cast<int>(i);
                    }
                }
                if (nextIdx >= 0)
                {
                    const double newEnd = notes[static_cast<size_t>(nextIdx)].startBeat
                                        + notes[static_cast<size_t>(nextIdx)].lengthBeats;
                    const int removeId = notes[static_cast<size_t>(nextIdx)].id;
                    for (auto& mn : notes)
                        if (mn.id == selectedNoteId)
                            mn.lengthBeats = juce::jmax(mn.lengthBeats, newEnd - mn.startBeat);
                    notes.erase(std::remove_if(notes.begin(), notes.end(),
                                [removeId](const MidiNote& m) { return m.id == removeId; }), notes.end());
                    return;
                }
            }
        }

        std::sort(notes.begin(), notes.end(), [](const MidiNote& a, const MidiNote& b)
        {
            if (a.note != b.note) return a.note < b.note;
            return a.startBeat < b.startBeat;
        });
        std::vector<MidiNote> merged;
        merged.reserve(notes.size());
        for (const auto& mn : notes)
        {
            if (!merged.empty() && merged.back().note == mn.note
                && mn.startBeat <= merged.back().startBeat + merged.back().lengthBeats + 0.02)
            {
                const double endA = merged.back().startBeat + merged.back().lengthBeats;
                const double endB = mn.startBeat + mn.lengthBeats;
                merged.back().lengthBeats = juce::jmax(endA, endB) - merged.back().startBeat;
                joinedId = merged.back().id;
            }
            else
            {
                merged.push_back(mn);
            }
        }
        notes = std::move(merged);
    });
    selectedNoteId = joinedId;
    owner.syncExpressionFromSelected();
    repaint();
}

void PianoRollView::Grid::toggleMuteSelectedNote()
{
    if (selectedNoteId < 0)
        return;
    owner.engine.pushUndoSnapshot();
    const int id = selectedNoteId;
    owner.modifyTargetClip([id](Clip& c)
    {
        for (auto& mn : c.midiNotes)
            if (mn.id == id) { mn.muted = !mn.muted; break; }
    });
    repaint();
}

void PianoRollView::Grid::quantizeNotes()
{
    const double step = snapBeats > 0.0 ? snapBeats : 0.25;
    owner.engine.pushUndoSnapshot();
    const int selId = selectedNoteId;
    owner.modifyTargetClip([step, selId](Clip& c)
    {
        const double maxStart = juce::jmax(0.0, static_cast<double>(c.lengthBeats) - 0.0625);
        for (auto& mn : c.midiNotes)
        {
            if (selId >= 0 && mn.id != selId)
                continue;
            mn.startBeat = juce::jlimit(0.0, maxStart, std::round(mn.startBeat / step) * step);
            const double qLen = juce::jmax(step, std::round(mn.lengthBeats / step) * step);
            mn.lengthBeats = juce::jmin(qLen, static_cast<double>(c.lengthBeats) - mn.startBeat);
        }
    });
    repaint();
}

void generatePatternNotes(std::vector<MidiNote>& notesOut, int& nextNoteId, double clipLengthBeats,
                          int rootPitchClass, int scaleIndex, int octMin, int octMax,
                          double density01, int modeIndex, int beatStyle,
                          double aux01, double snapBeats,
                          int lowestNote, int highestNote,
                          uint64_t seedOverride)
{
    auto mixHash = [] (uint64_t x) -> uint64_t
    {
        x += 0x9E3779B97F4A7C15ULL;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
        return x ^ (x >> 31);
    };

    uint64_t seed = seedOverride;
    if (seed == 0)
    {
        std::random_device rd;
        seed = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
    }
    const double clipLen = juce::jmax(0.25, clipLengthBeats);

    // -------------------------------------------------------------------------
    // Mode 2: Beat RandomGen (6-lane GM drum pattern generator)
    // -------------------------------------------------------------------------
    if (modeIndex == 2)
    {
        static constexpr int numLanes = 6;
        static constexpr int defaultNotes[numLanes] = { 36, 38, 39, 42, 46, 37 }; // Kick, Snare, Clap, CH, OH, Perc
        static constexpr int laneBaseVel[numLanes]  = { 112, 105, 100, 78, 90, 82 };
        static constexpr float templates[6][numLanes][16] =
        {
            // 0: HOUSE
            {
                { 1,0,0,0, 1,0,0,0, 1,0,0,0, 1,0,0,0 },
                { 0,0,0,0, 0,0,0,.08f, 0,0,0,.05f, 0,0,.1f,0 },
                { 0,0,0,0, 1,0,0,0, 0,0,0,0, 1,0,0,0 },
                { .3f,.5f,0,.5f, .3f,.5f,0,.5f, .3f,.5f,0,.5f, .3f,.5f,0,.5f },
                { 0,0,1,0, 0,0,1,0, 0,0,1,0, 0,0,1,0 },
                { 0,0,0,.12f, 0,.1f,0,.18f, 0,.12f,0,.1f, .15f,0,.15f,.1f }
            },
            // 1: TECHNO
            {
                { 1,0,0,.04f, 1,0,0,0, 1,0,0,.05f, 1,0,0,0 },
                { 0,0,0,0, .35f,0,0,0, 0,0,0,.1f, .35f,0,.15f,0 },
                { 0,0,0,0, 1,0,0,0, 0,0,.1f,0, 1,0,0,.12f },
                { .9f,.55f,.15f,.55f, .9f,.55f,.15f,.55f, .9f,.55f,.15f,.55f, .9f,.55f,.15f,.55f },
                { 0,0,1,0, 0,0,.6f,0, 0,0,1,0, 0,0,.6f,0 },
                { 0,.2f,.3f,.45f, 0,.25f,.4f,.2f, 0,.2f,.3f,.4f, 0,.3f,.45f,.25f }
            },
            // 2: BREAKBEAT
            {
                { 1,0,0,.2f, 0,0,.35f,0, 0,.5f,1,0, 0,0,.2f,0 },
                { 0,0,0,.12f, 1,0,.15f,.1f, 0,.25f,0,.1f, 1,0,.15f,.3f },
                { 0,0,0,0, .25f,0,0,0, 0,0,0,0, .25f,0,0,0 },
                { .85f,.25f,.85f,.25f, .85f,.25f,.85f,.25f, .85f,.25f,.85f,.25f, .85f,.25f,.85f,.25f },
                { 0,0,0,0, 0,0,.2f,0, 0,0,0,0, 0,0,.2f,0 },
                { 0,.1f,0,.2f, 0,.15f,.25f,0, 0,.2f,0,.15f, 0,.1f,.3f,.4f }
            },
            // 3: HIP HOP (boom-bap groove, strong 2 & 4 snare, swung 8th/16th hats)
            {
                { 1,0,0,.28f, 0,0,.15f,.35f, .75f,0,.45f,0, 0,0,.22f,.12f },
                { 0,0,0,0, 1,0,0,.15f, 0,.12f,0,.1f, 1,0,0,.2f },
                { 0,0,0,0, .35f,0,0,0, 0,0,0,0, .35f,0,0,0 },
                { .92f,.22f,.85f,.3f, .92f,.18f,.85f,.35f, .92f,.22f,.85f,.3f, .92f,.18f,.85f,.42f },
                { 0,0,0,0, 0,0,.18f,0, 0,0,0,0, 0,0,.28f,0 },
                { .1f,0,.15f,0, 0,.12f,0,.15f, 0,.1f,.18f,0, 0,.15f,0,.22f }
            },
            // 4: HARDCORE (driving 4-on-the-floor kick + aggressive off-beats & rapid hats)
            {
                { 1,0,.22f,.15f, 1,0,.18f,0, 1,0,.25f,.18f, 1,.2f,0,.28f },
                { 0,0,0,.12f, .85f,0,.2f,0, 0,.15f,0,.18f, .85f,0,.35f,.25f },
                { 0,0,0,0, 1,0,.18f,0, 0,0,.15f,0, 1,0,.22f,.25f },
                { .8f,.65f,.4f,.75f, .8f,.65f,.4f,.75f, .8f,.65f,.4f,.75f, .8f,.65f,.5f,.85f },
                { 0,0,1,0, 0,0,1,0, 0,0,1,0, 0,0,.85f,0 },
                { .25f,.3f,.2f,.35f, .15f,.28f,.22f,.3f, .25f,.32f,.2f,.35f, .2f,.35f,.4f,.45f }
            },
            // 5: ROCK (punchy kick on 1/3 + pickups, solid backbeat snare, driving 8th hats)
            {
                { 1,0,0,.1f, 0,0,.25f,.18f, 1,0,.4f,0, 0,0,.22f,0 },
                { 0,0,0,0, 1,0,0,.12f, 0,.08f,0,0, 1,0,.12f,.28f },
                { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 },
                { 1,0,.95f,.15f, 1,0,.95f,.12f, 1,0,.95f,.15f, 1,0,.85f,.18f },
                { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,.4f,0 },
                { 0,0,0,0, 0,0,0,0, 0,0,.15f,0, 0,.18f,.35f,.45f }
            }
        };

        const int style = juce::jlimit(0, 5, beatStyle);
        const float variation = static_cast<float>(juce::jlimit(0.0, 1.0, density01));
        const float fill = static_cast<float>(juce::jlimit(0.0, 1.0, aux01));
        const float humRange = 14.0f * 0.4f;
        const double step = 0.25; // 16th note

        notesOut.clear();
        const int totalSteps = juce::jmax(1, static_cast<int>(std::round(clipLen / step)));
        for (int k = 0; k < totalSteps; ++k)
        {
            const double pos = k * step;
            if (pos >= clipLen - 1.0e-6)
                break;
            const int stepInBar = k % 16;
            const bool inFill = (k >= totalSteps - 4);

            for (int l = 0; l < numLanes; ++l)
            {
                const float t = templates[style][l][stepInBar];
                float prob = (t >= 0.99f) ? 1.0f : juce::jmin(1.0f, t * variation * 2.0f);
                if (fill > 0.0f && inFill && (l == 1 || l == 5))
                    prob = juce::jmax(prob, fill * 0.9f);

                juce::Random r(static_cast<juce::int64>(mixHash(mixHash(mixHash(seed) + static_cast<uint64_t>(k)) + static_cast<uint64_t>(l))));
                const float hitRoll = r.nextFloat();
                const float humRoll = r.nextFloat() * 2.0f - 1.0f;
                if (hitRoll >= prob)
                    continue;

                int vel = laneBaseVel[l];
                if (stepInBar % 4 == 0)      vel += 8;
                else if (stepInBar % 2 == 1) vel -= 8;
                vel = juce::jlimit(1, 127, vel + static_cast<int>(humRoll * humRange));

                // Closed hat (lane 3) chokes any ringing open hat (lane 4)
                if (l == 3)
                {
                    for (auto& existing : notesOut)
                    {
                        if (existing.note == defaultNotes[4]
                            && existing.startBeat < pos
                            && existing.startBeat + existing.lengthBeats > pos)
                        {
                            existing.lengthBeats = juce::jmax(0.05, pos - existing.startBeat);
                        }
                    }
                }

                const double dur = (l == 4) ? (0.95 * step) : (0.45 * step);
                MidiNote mn;
                mn.id = nextNoteId++;
                mn.note = defaultNotes[l];
                mn.velocity = vel;
                mn.startBeat = pos;
                mn.lengthBeats = juce::jmin(dur, clipLen - pos);
                notesOut.push_back(mn);
            }
        }
        return;
    }

    // -------------------------------------------------------------------------
    // Shared scale table (Classic + Acid RandomGen)
    // -------------------------------------------------------------------------
    static const std::vector<std::vector<int>> scales = {
        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }, // 0 Chromatic
        { 0, 2, 4, 5, 7, 9, 11 },                 // 1 Major
        { 0, 2, 3, 5, 7, 8, 10 },                 // 2 Minor
        { 0, 3, 5, 7, 10 },                       // 3 Minor Pentatonic
        { 0, 2, 3, 5, 7, 8, 11 },                 // 4 Harmonic Minor
        { 0, 2, 3, 5, 7, 9, 10 },                 // 5 Dorian
        { 0, 1, 3, 5, 7, 8, 10 },                 // 6 Phrygian
        { 0, 1, 4, 5, 7, 8, 10 },                 // 7 Phrygian Dominant
        { 0, 3, 5, 6, 7, 10 }                     // 8 Blues
    };
    const auto& intervals = scales[static_cast<size_t>(juce::jlimit(0, static_cast<int>(scales.size()) - 1, scaleIndex))];

    // -------------------------------------------------------------------------
    // Mode 1: Acid RandomGen (303 bassline generator with accents & slides)
    // -------------------------------------------------------------------------
    if (modeIndex == 1)
    {
        const double step = 0.25; // 16th note
        const float density = static_cast<float>(juce::jlimit(0.0, 1.0, density01));
        const float rootBias = 0.45f;
        const float octUpProb = 0.20f;
        const float octDownProb = 0.12f;
        const float accentProb = 0.30f;
        const float slideProb = static_cast<float>(juce::jlimit(0.0, 1.0, aux01));
        const float gate = 0.50f;
        const int baseVel = 85;
        const int accVel = 120;
        const bool anchorRoot = true;
        const int baseRoot = juce::jlimit(lowestNote, highestNote, (octMin + 1) * 12 + rootPitchClass);

        notesOut.clear();
        const int totalSteps = juce::jmax(1, static_cast<int>(std::round(clipLen / step)));

        struct AcidStep { bool active = false; int note = 36; int vel = 85; bool slide = false; };
        std::vector<AcidStep> seq(static_cast<size_t>(totalSteps));

        for (int k = 0; k < totalSteps; ++k)
        {
            juce::Random r(static_cast<juce::int64>(mixHash(mixHash(seed) + static_cast<uint64_t>(k))));
            const bool isAnchor = anchorRoot && (k % 16 == 0);
            if (!isAnchor && r.nextFloat() >= density)
                continue;

            int semi = 0;
            if (isAnchor || r.nextFloat() < rootBias)
                semi = 0;
            else
                semi = intervals[static_cast<size_t>(r.nextInt(static_cast<int>(intervals.size())))];

            int octShift = 0;
            const float octRoll = r.nextFloat();
            if (octRoll < octUpProb)
                octShift = 12;
            else if (octRoll < octUpProb + octDownProb)
                octShift = -12;

            int note = baseRoot + semi + octShift;
            while (note < lowestNote) note += 12;
            while (note > highestNote) note -= 12;

            const bool isAccent = (r.nextFloat() < accentProb);
            const bool isSlide = (r.nextFloat() < slideProb);

            auto& st = seq[static_cast<size_t>(k)];
            st.active = true;
            st.note = note;
            st.vel = isAccent ? accVel : baseVel;
            st.slide = isSlide;
        }

        for (int k = 0; k < totalSteps; ++k)
        {
            const auto& st = seq[static_cast<size_t>(k)];
            if (!st.active)
                continue;
            const double pos = k * step;
            if (pos >= clipLen - 1.0e-6)
                break;

            const bool nextActive = (k + 1 < totalSteps) && seq[static_cast<size_t>(k + 1)].active;
            // 303 slide: extend slightly past the next step for legato overlap
            const double len = (st.slide && nextActive) ? (step * 1.08) : (step * gate);

            MidiNote mn;
            mn.id = nextNoteId++;
            mn.note = st.note;
            mn.velocity = st.vel;
            mn.startBeat = pos;
            mn.lengthBeats = juce::jmin(len, clipLen - pos);
            notesOut.push_back(mn);
        }
        return;
    }

    // -------------------------------------------------------------------------
    // Mode 0: Classic random scale notes
    // -------------------------------------------------------------------------
    std::vector<int> pool;
    const int lowNote = juce::jmax(lowestNote, (octMin + 1) * 12);
    const int highNote = juce::jmin(highestNote, (octMax + 1) * 12 + 11);
    for (int n = lowNote; n <= highNote; ++n)
    {
        const int pc = ((n - rootPitchClass) % 12 + 12) % 12;
        if (std::find(intervals.begin(), intervals.end(), pc) != intervals.end())
            pool.push_back(n);
    }
    if (pool.empty())
        return;

    const double step = snapBeats > 0.0 ? snapBeats : 0.25;
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> prob(0.0, 1.0);
    std::uniform_int_distribution<size_t> pickNote(0, pool.size() - 1);
    std::uniform_int_distribution<int> pickVel(70, 120);
    std::uniform_int_distribution<int> pickLenSteps(1, 3);

    notesOut.clear();
    for (double b = 0.0; b < clipLen - 1.0e-6; b += step)
    {
        if (prob(rng) > density01)
            continue;
        MidiNote mn;
        mn.id = nextNoteId++;
        mn.note = pool[pickNote(rng)];
        mn.velocity = pickVel(rng);
        mn.startBeat = b;
        mn.lengthBeats = juce::jmin(step * pickLenSteps(rng), clipLen - b);
        notesOut.push_back(mn);
    }
}

void PianoRollView::Grid::generateRandomNotes(int rootPitchClass, int scaleIndex, int octMin, int octMax, double density01,
                                              int modeIndex, int beatStyle, double aux01)
{
    owner.engine.pushUndoSnapshot();
    int lastId = -1;
    owner.modifyTargetClip([&](Clip& c)
    {
        generatePatternNotes(c.midiNotes, c.nextNoteId, static_cast<double>(c.lengthBeats),
                             rootPitchClass, scaleIndex, octMin, octMax,
                             density01, modeIndex, beatStyle, aux01,
                             snapBeats > 0.0 ? snapBeats : 0.25,
                             lowestNote, highestNote, 0);
        if (!c.midiNotes.empty())
            lastId = c.midiNotes.back().id;
    });
    selectedNoteId = lastId;
    owner.syncExpressionFromSelected();
    repaint();
}

void PianoRollView::Grid::resizeSelectedNoteBy(double deltaBeats, double factor)
{
    if (selectedNoteId < 0)
        return;
    owner.engine.pushUndoSnapshot();
    const int id = selectedNoteId;
    owner.modifyTargetClip([id, deltaBeats, factor](Clip& c)
    {
        for (auto& mn : c.midiNotes)
        {
            if (mn.id != id)
                continue;
            const double nextLen = (factor != 1.0) ? (mn.lengthBeats * factor) : (mn.lengthBeats + deltaBeats);
            const double maxLen = juce::jmax(0.0625, static_cast<double>(c.lengthBeats) - mn.startBeat);
            mn.lengthBeats = juce::jlimit(0.0625, maxLen, nextLen);
            break;
        }
    });
    repaint();
}

void PianoRollView::Grid::showNoteMenu(int noteId, double clickBeat)
{
    const double step = snapBeats > 0.0 ? snapBeats : 0.25;
    juce::PopupMenu menu;
    if (noteId >= 0)
    {
        menu.addItem(1, "Split here (Shift+Click)");
        menu.addItem(2, "Split in half (S)");
        juce::PopupMenu divMenu;
        divMenu.addItem(20, "Into 2 equal");
        divMenu.addItem(21, "Into 3 equal (triplets)");
        divMenu.addItem(22, "Into 4 equal");
        divMenu.addItem(23, "Into 6 equal");
        divMenu.addItem(24, "Into 8 equal");
        divMenu.addSeparator();
        divMenu.addItem(25, "By snap grid");
        menu.addSubMenu("Divide in place", divMenu);
        menu.addItem(12, "Join with next (J)");
        menu.addItem(13, "Mute / Unmute (M)");
        menu.addItem(14, "Quantize to snap (Q)");
        menu.addSeparator();
        menu.addItem(3, "Extend +snap (+)");
        menu.addItem(4, "Extend x2");
        menu.addItem(5, "Shorten -snap (-)");
        menu.addItem(6, "Shorten /2");
        menu.addSeparator();
        menu.addItem(7, "Duplicate");
        menu.addItem(8, "Cut (Ctrl+X)");
        menu.addItem(9, "Copy (Ctrl+C)");
        menu.addItem(10, "Delete (Del)");
    }
    else
    {
        menu.addItem(11, "Paste note here (Ctrl+V)", hasClipboardNote);
    }

    juce::Component::SafePointer<Grid> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options(), [safe, noteId, clickBeat, step](int choice)
    {
        if (safe == nullptr || choice == 0)
            return;
        if (noteId >= 0)
            safe->selectedNoteId = noteId;

        switch (choice)
        {
            case 1:  safe->splitNote(noteId, clickBeat); break;
            case 2:  safe->splitNote(noteId, -1.0); break;
            case 3:  safe->resizeSelectedNoteBy(step); break;
            case 4:  safe->resizeSelectedNoteBy(0.0, 2.0); break;
            case 5:  safe->resizeSelectedNoteBy(-step); break;
            case 6:  safe->resizeSelectedNoteBy(0.0, 0.5); break;
            case 7:
            {
                safe->copySelectedNote();
                if (safe->hasClipboardNote)
                    safe->pasteNoteAt(safe->clipboardNote.startBeat + safe->clipboardNote.lengthBeats);
                break;
            }
            case 8:  safe->cutSelectedNote(); break;
            case 9:  safe->copySelectedNote(); break;
            case 10: safe->deleteSelectedNote(); break;
            case 11: safe->pasteNoteAt(clickBeat); break;
            case 12: safe->joinSelectedNote(); break;
            case 13: safe->toggleMuteSelectedNote(); break;
            case 14: safe->quantizeNotes(); break;
            case 20: safe->divideNotesInPlace(noteId, 2); break;
            case 21: safe->divideNotesInPlace(noteId, 3); break;
            case 22: safe->divideNotesInPlace(noteId, 4); break;
            case 23: safe->divideNotesInPlace(noteId, 6); break;
            case 24: safe->divideNotesInPlace(noteId, 8); break;
            case 25: safe->divideNotesInPlace(noteId, 0); break;
            default: break;
        }
    });
}

void PianoRollView::Grid::mouseDown(const juce::MouseEvent& event)
{
    grabKeyboardFocus();
    dragMode = DragMode::none;

    if (event.x < keyWidth)
    {
        const int note = juce::jlimit(lowestNote, highestNote, noteAtY(event.y));
        dragMode = DragMode::keyAudition;
        lastDragAuditionNote = note;
        owner.startAuditionNote(note, juce::jlimit(1, 127, defaultVelocity), 0);
        return;
    }

    Clip clip;
    if (owner.findClipCopy(clip) == nullptr)
        return;

    bool onEdge = false;
    const int hitId = findNoteAt(event.getPosition(), onEdge);

    if (event.mods.isPopupMenu())
    {
        if (hitId >= 0)
        {
            selectedNoteId = hitId;
            if (selectedNoteIds.count(hitId) == 0)
            {
                selectedNoteIds.clear();
                selectedNoteIds.insert(hitId);
            }
        }
        showNoteMenu(hitId, beatAtX(event.x));
        return;
    }

    pendingEmptyClick = false;
    marqueeRect = {};
    dragMultiOriginals.clear();

    if (hitId >= 0)
    {
        if (event.mods.isCtrlDown() || event.mods.isCommandDown())
        {
            if (selectedNoteIds.count(hitId) > 0)
            {
                selectedNoteIds.erase(hitId);
                selectedNoteId = selectedNoteIds.empty() ? -1 : *selectedNoteIds.rbegin();
            }
            else
            {
                selectedNoteIds.insert(hitId);
                selectedNoteId = hitId;
            }
            repaint();
            return;
        }
        if (selectedNoteIds.count(hitId) == 0)
        {
            selectedNoteIds.clear();
            selectedNoteIds.insert(hitId);
        }
        selectedNoteId = hitId;
        if (event.mods.isShiftDown())
        {
            splitNote(hitId, beatAtX(event.x));
            return;
        }
        for (const auto& mn : clip.midiNotes)
        {
            if (selectedNoteIds.count(mn.id) > 0)
                dragMultiOriginals.push_back(mn);
            if (mn.id == hitId)
            {
                dragOriginal = mn;
                dragGrabBeatOffset = beatAtX(event.x) - mn.startBeat;
                dragGrabNoteOffset = noteAtY(event.y) - mn.note;
                owner.velSlider.setValue(mn.velocity, juce::dontSendNotification);
                owner.bendSlider.setValue(mn.pitchBend, juce::dontSendNotification);
                owner.modSlider.setValue(mn.modulation, juce::dontSendNotification);
            }
        }
        if (!onEdge)
        {
            lastDragAuditionNote = dragOriginal.note;
            owner.startAuditionNote(dragOriginal.note, juce::jlimit(1, 127, dragOriginal.velocity), 180);
        }
        owner.engine.pushUndoSnapshot();
        dragMode = onEdge ? DragMode::resize : DragMode::move;
        repaint();
        return;
    }

    // Empty grid: drag starts a rectangle marquee selection; plain click adds a note on mouseUp.
    marqueeStart = event.getPosition();
    marqueeAdditive = event.mods.isShiftDown() || event.mods.isCtrlDown() || event.mods.isCommandDown();
    pendingEmptyClick = true;
    if (!marqueeAdditive)
    {
        selectedNoteIds.clear();
        selectedNoteId = -1;
    }
    repaint();
}

void PianoRollView::Grid::mouseDrag(const juce::MouseEvent& event)
{
    if (dragMode == DragMode::keyAudition)
    {
        const int note = juce::jlimit(lowestNote, highestNote, noteAtY(event.y));
        if (note != lastDragAuditionNote)
        {
            lastDragAuditionNote = note;
            owner.startAuditionNote(note, juce::jlimit(1, 127, defaultVelocity), 0);
        }
        return;
    }

    if (brushMode && event.x >= keyWidth)
    {
        Clip clip;
        if (owner.findClipCopy(clip) == nullptr)
            return;
        const double start = snapBeat(beatAtX(event.x));
        if (start >= static_cast<double>(clip.lengthBeats))
            return;
        const int note = juce::jlimit(lowestNote, highestNote, noteAtY(event.y));
        const int stepIdx = static_cast<int>(std::llround(start / (snapBeats > 0.0 ? snapBeats : 0.25)));
        const int key = (note << 16) ^ (stepIdx & 0xffff);
        if (key == lastBrushCellKey)
            return;
        lastBrushCellKey = key;

        bool exists = false;
        for (const auto& mn : clip.midiNotes)
            if (mn.note == note && std::abs(mn.startBeat - start) < 0.01)
                { exists = true; break; }
        if (!exists)
        {
            const double len = juce::jmin(snapBeats > 0.0 ? snapBeats : defaultLength,
                                          static_cast<double>(clip.lengthBeats) - start);
            owner.modifyTargetClip([&](Clip& c)
            {
                MidiNote mn;
                mn.id = c.nextNoteId++;
                mn.note = note;
                mn.velocity = juce::jlimit(1, 127, defaultVelocity);
                mn.startBeat = start;
                mn.lengthBeats = juce::jmax(0.0625, len);
                selectedNoteId = mn.id;
                c.midiNotes.push_back(mn);
            });
            owner.startAuditionNote(note, juce::jlimit(1, 127, defaultVelocity), 180);
            repaint();
        }
        return;
    }

    if (pendingEmptyClick && !brushMode)
    {
        const auto dist = event.getPosition().getDistanceFrom(marqueeStart);
        if (dist >= 5)
        {
            pendingEmptyClick = false;
            dragMode = DragMode::marquee;
        }
    }

    if (dragMode == DragMode::marquee)
    {
        const float x0 = static_cast<float>(juce::jmin(marqueeStart.x, event.x));
        const float y0 = static_cast<float>(juce::jmin(marqueeStart.y, event.y));
        const float x1 = static_cast<float>(juce::jmax(marqueeStart.x, event.x));
        const float y1 = static_cast<float>(juce::jmax(marqueeStart.y, event.y));
        marqueeRect = juce::Rectangle<float>(x0, y0, x1 - x0, y1 - y0);

        Clip clip;
        if (owner.findClipCopy(clip) != nullptr)
        {
            if (!marqueeAdditive)
                selectedNoteIds.clear();
            for (const auto& mn : clip.midiNotes)
            {
                if (rectForNote(mn).intersects(marqueeRect))
                    selectedNoteIds.insert(mn.id);
            }
            selectedNoteId = selectedNoteIds.empty() ? -1 : *selectedNoteIds.rbegin();
        }
        repaint();
        return;
    }

    if (dragMode == DragMode::none || selectedNoteId < 0)
        return;

    const int id = selectedNoteId;
    if (dragMode == DragMode::move)
    {
        const double rawStart = beatAtX(event.x) - dragGrabBeatOffset;
        const double newStart = snapBeat(rawStart);
        const int newNote = juce::jlimit(lowestNote, highestNote, noteAtY(event.y) - dragGrabNoteOffset);
        if (newNote != lastDragAuditionNote)
        {
            lastDragAuditionNote = newNote;
            owner.startAuditionNote(newNote, juce::jlimit(1, 127, dragOriginal.velocity), 180);
        }
        const double dBeat = newStart - dragOriginal.startBeat;
        const int dNote = newNote - dragOriginal.note;
        const auto origList = dragMultiOriginals;
        owner.modifyTargetClip([id, newStart, newNote, dBeat, dNote, origList](Clip& c)
        {
            if (origList.size() > 1)
            {
                for (const auto& orig : origList)
                {
                    for (auto& mn : c.midiNotes)
                    {
                        if (mn.id == orig.id)
                        {
                            mn.startBeat = juce::jlimit(0.0, juce::jmax(0.0, static_cast<double>(c.lengthBeats) - 0.0625), orig.startBeat + dBeat);
                            mn.note = juce::jlimit(lowestNote, highestNote, orig.note + dNote);
                            break;
                        }
                    }
                }
            }
            else
            {
                for (auto& mn : c.midiNotes)
                {
                    if (mn.id == id)
                    {
                        mn.startBeat = juce::jlimit(0.0, juce::jmax(0.0, static_cast<double>(c.lengthBeats) - 0.0625), newStart);
                        mn.note = newNote;
                        break;
                    }
                }
            }
        });
    }
    else if (dragMode == DragMode::resize)
    {
        const double rawEnd = beatAtX(event.x);
        const double minStep = snapBeats > 0.0 ? snapBeats : 0.0625;
        const double snappedEnd = snapBeats > 0.0 ? std::round(rawEnd / snapBeats) * snapBeats : rawEnd;
        const double newLen = juce::jmax(minStep, snappedEnd - dragOriginal.startBeat);
        owner.modifyTargetClip([id, newLen](Clip& c)
        {
            for (auto& mn : c.midiNotes)
            {
                if (mn.id == id)
                {
                    mn.lengthBeats = juce::jmin(newLen, static_cast<double>(c.lengthBeats) - mn.startBeat);
                    break;
                }
            }
        });
    }
    repaint();
}

void PianoRollView::Grid::mouseUp(const juce::MouseEvent& event)
{
    if (dragMode == DragMode::keyAudition)
        owner.stopAuditionNote();
    pendingEmptyClick = false;
    marqueeRect = {};
    dragMultiOriginals.clear();
    dragMode = DragMode::none;
    lastBrushCellKey = -1;
    lastDragAuditionNote = -1;
    repaint();
}

void PianoRollView::Grid::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (event.x < keyWidth || event.mods.isPopupMenu())
        return;

    bool onEdge = false;
    const int hitId = findNoteAt(event.getPosition(), onEdge);
    if (hitId >= 0)
    {
        // Double left-click on an existing note deletes it
        owner.engine.pushUndoSnapshot();
        owner.modifyTargetClip([hitId](Clip& c)
        {
            c.midiNotes.erase(std::remove_if(c.midiNotes.begin(), c.midiNotes.end(),
                                             [hitId](const MidiNote& mn) { return mn.id == hitId; }),
                              c.midiNotes.end());
        });
        selectedNoteIds.erase(hitId);
        selectedNoteId = selectedNoteIds.empty() ? -1 : *selectedNoteIds.rbegin();
        repaint();
        return;
    }

    // Double left-click on empty grid creates a new note
    Clip clip;
    if (owner.findClipCopy(clip) != nullptr)
    {
        const double start = snapBeat(beatAtX(event.x));
        if (start < static_cast<double>(clip.lengthBeats))
        {
            const int note = noteAtY(event.y);
            const double len = juce::jmin(defaultLength, static_cast<double>(clip.lengthBeats) - start);
            if (len > 0.0)
            {
                owner.engine.pushUndoSnapshot();
                int createdId = -1;
                owner.modifyTargetClip([&](Clip& c)
                {
                    MidiNote mn;
                    mn.id = c.nextNoteId++;
                    mn.note = juce::jlimit(0, 127, note);
                    mn.velocity = juce::jlimit(1, 127, defaultVelocity);
                    mn.startBeat = start;
                    mn.lengthBeats = juce::jmax(0.0625, len);
                    createdId = mn.id;
                    c.midiNotes.push_back(mn);
                });
                selectedNoteIds.clear();
                if (createdId >= 0)
                    selectedNoteIds.insert(createdId);
                selectedNoteId = createdId;
                owner.startAuditionNote(juce::jlimit(0, 127, note), juce::jlimit(1, 127, defaultVelocity), 220);
                repaint();
            }
        }
    }
}

void PianoRollView::Grid::moveSelectedNotes(double deltaBeats, int deltaSemitones)
{
    if (selectedNoteIds.empty() && selectedNoteId < 0)
        return;
    if (selectedNoteIds.empty())
        selectedNoteIds.insert(selectedNoteId);

    owner.engine.pushUndoSnapshot();
    const auto ids = selectedNoteIds;
    owner.modifyTargetClip([&ids, deltaBeats, deltaSemitones](Clip& c)
    {
        const double maxBeat = static_cast<double>(c.lengthBeats);
        for (auto& mn : c.midiNotes)
        {
            if (ids.count(mn.id) == 0)
                continue;
            const double newStart = juce::jlimit(0.0, juce::jmax(0.0, maxBeat - mn.lengthBeats), mn.startBeat + deltaBeats);
            mn.startBeat = newStart;
            mn.note = juce::jlimit(lowestNote, highestNote, mn.note + deltaSemitones);
        }
    });
    repaint();
}

void PianoRollView::Grid::duplicateSelectedNotes()
{
    if (selectedNoteIds.empty() && selectedNoteId < 0)
        return;
    if (selectedNoteIds.empty())
        selectedNoteIds.insert(selectedNoteId);

    Clip clip;
    if (owner.findClipCopy(clip) == nullptr)
        return;

    double minStart = 1.0e9;
    double maxEnd = 0.0;
    for (const auto& mn : clip.midiNotes)
    {
        if (selectedNoteIds.count(mn.id) > 0)
        {
            minStart = juce::jmin(minStart, mn.startBeat);
            maxEnd = juce::jmax(maxEnd, mn.startBeat + mn.lengthBeats);
        }
    }
    const double shift = juce::jmax(snapBeats > 0.0 ? snapBeats : 0.25, maxEnd - minStart);
    const auto origIds = selectedNoteIds;
    std::set<int> newIds;
    int lastId = -1;

    owner.engine.pushUndoSnapshot();
    owner.modifyTargetClip([&](Clip& c)
    {
        std::vector<MidiNote> toAdd;
        const double maxBeat = static_cast<double>(c.lengthBeats);
        for (const auto& mn : c.midiNotes)
        {
            if (origIds.count(mn.id) == 0)
                continue;
            if (mn.startBeat + shift >= maxBeat)
                continue;
            MidiNote dup = mn;
            dup.id = c.nextNoteId++;
            dup.startBeat = mn.startBeat + shift;
            dup.lengthBeats = juce::jmin(dup.lengthBeats, maxBeat - dup.startBeat);
            newIds.insert(dup.id);
            lastId = dup.id;
            toAdd.push_back(dup);
        }
        for (auto& d : toAdd)
            c.midiNotes.push_back(std::move(d));
    });

    if (!newIds.empty())
    {
        selectedNoteIds = std::move(newIds);
        selectedNoteId = lastId;
        repaint();
    }
}

void PianoRollView::Grid::mouseMove(const juce::MouseEvent& event)
{
    if (event.x < keyWidth)
    {
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }

    bool onRightEdge = false;
    const int hitId = findNoteAt(event.getPosition(), onRightEdge);
    setMouseCursor(hitId >= 0 && onRightEdge ? juce::MouseCursor::LeftRightResizeCursor
                                             : juce::MouseCursor::NormalCursor);
}

void PianoRollView::Grid::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (event.mods.isCtrlDown() || event.mods.isCommandDown())
    {
        if (std::abs(wheel.deltaY) > 1.0e-5f)
        {
            const double anchorBeat = beatAtX(event.x);
            const int viewOffsetX = event.x - owner.viewport.getViewPositionX();
            const float factor = wheel.deltaY > 0.0f ? 1.18f : (1.0f / 1.18f);
            pixelsPerBeat = juce::jlimit(20.0f, 320.0f, pixelsPerBeat * factor);
            refreshSize();
            const int newViewX = juce::jmax(0, xForBeat(anchorBeat) - viewOffsetX);
            owner.viewport.setViewPosition(newViewX, owner.viewport.getViewPositionY());
            owner.velocityLane.repaint();
            owner.repaint();
        }
        return;
    }

    if (!event.mods.isAltDown())
    {
        juce::Component::mouseWheelMove(event, wheel);
        return;
    }

    bool onRightEdge = false;
    const int hitId = findNoteAt(event.getPosition(), onRightEdge);
    if (hitId < 0)
        return;

    const int delta = (wheel.deltaY > 0.0f ? 5 : -5);
    int updatedVel = -1;
    selectedNoteId = hitId;

    owner.modifyTargetClip([&](Clip& clip)
    {
        for (auto& mn : clip.midiNotes)
        {
            if (mn.id == hitId)
            {
                mn.velocity = juce::jlimit(1, 127, mn.velocity + delta);
                updatedVel = mn.velocity;
                break;
            }
        }
    });

    if (updatedVel >= 1)
    {
        defaultVelocity = updatedVel;
        owner.velSlider.setValue(static_cast<double>(updatedVel), juce::dontSendNotification);
    }
    repaint();
}

bool PianoRollView::Grid::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    const auto ch = key.getTextCharacter();
    const double step = snapBeats > 0.0 ? snapBeats : 0.25;

    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
    {
        deleteSelectedNote();
        return true;
    }
    if (key == juce::KeyPress('a', juce::ModifierKeys::commandModifier, 0))
    {
        selectAllNotes();
        return true;
    }
    if (key == juce::KeyPress('x', juce::ModifierKeys::commandModifier, 0))
    {
        cutSelectedNote();
        return true;
    }
    if (key == juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0))
    {
        if (selectedNoteId >= 0 || !selectedNoteIds.empty())
        {
            copySelectedNote();
            return true;
        }
        if (owner.targetSeqSlot >= 0)
            return owner.engine.copySequenceToClipboard(owner.targetLane, owner.targetSeqSlot);
        if (owner.targetClipId >= 0)
            return owner.engine.copyArrangerClipToClipboard(owner.targetLane, owner.targetClipId);
        return false;
    }
    if (key == juce::KeyPress('v', juce::ModifierKeys::commandModifier, 0))
    {
        if (hasClipboardNote)
        {
            double pasteBeat = 0.0;
            Clip clip;
            if (owner.findClipCopy(clip) != nullptr && selectedNoteId >= 0)
                for (const auto& mn : clip.midiNotes)
                    if (mn.id == selectedNoteId)
                        pasteBeat = mn.startBeat + mn.lengthBeats;
            pasteNoteAt(pasteBeat);
            return true;
        }
        if (owner.engine.hasClipClipboard())
        {
            if (owner.targetSeqSlot >= 0)
            {
                const bool ok = owner.engine.pasteClipboardToSequence(owner.targetLane, owner.targetSeqSlot);
                if (ok && owner.onNotesChanged) owner.onNotesChanged();
                owner.refreshHeader();
                refreshSize();
                repaint();
                return ok;
            }
            if (owner.targetClipId >= 0)
            {
                const bool ok = owner.engine.pasteClipboardToArranger(owner.targetLane, owner.engine.getPositionBeats());
                if (ok && owner.onNotesChanged) owner.onNotesChanged();
                return ok;
            }
        }
        return false;
    }
    if (!key.getModifiers().isAnyModifierKeyDown() && (ch == 's' || ch == 'S'))
    {
        splitNote(selectedNoteId, -1.0);
        return true;
    }
    if (key.getModifiers().isShiftDown() && !key.getModifiers().isCommandDown()
        && (code == 'V' || code == 'v' || ch == 'V' || ch == 'v'))
    {
        duplicateSelectedNotes();
        return true;
    }
    if (code == juce::KeyPress::rightKey)
    {
        moveSelectedNotes(step, 0);
        return true;
    }
    if (code == juce::KeyPress::leftKey)
    {
        moveSelectedNotes(-step, 0);
        return true;
    }
    if (code == juce::KeyPress::upKey)
    {
        moveSelectedNotes(0.0, key.getModifiers().isShiftDown() ? 12 : 1);
        return true;
    }
    if (code == juce::KeyPress::downKey)
    {
        moveSelectedNotes(0.0, key.getModifiers().isShiftDown() ? -12 : -1);
        return true;
    }
    if (ch == '+' || ch == '=')
    {
        resizeSelectedNoteBy(step);
        return true;
    }
    if (ch == '-')
    {
        resizeSelectedNoteBy(-step);
        return true;
    }
    if (!key.getModifiers().isAnyModifierKeyDown() && (ch == 'j' || ch == 'J'))
    {
        joinSelectedNote();
        return true;
    }
    if (!key.getModifiers().isAnyModifierKeyDown() && (ch == 'm' || ch == 'M'))
    {
        toggleMuteSelectedNote();
        return true;
    }
    if (!key.getModifiers().isAnyModifierKeyDown() && (ch == 'q' || ch == 'Q'))
    {
        quantizeNotes();
        return true;
    }
    return false;
}

// ---- PianoRollView -------------------------------------------------------------------------------

PianoRollView::PianoRollView(StudioEngine& engineIn)
    : engine(engineIn), grid(*this), velocityLane(*this)
{
    setWantsKeyboardFocus(true);
    titleLabel.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    titleLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(titleLabel);

    instBtn.setTooltip("VST3 instrument");
    instBtn.onClick = [this] { showInstrumentMenu(); };
    addAndMakeVisible(instBtn);

    vstUiBtn.setClickingTogglesState(true);
    vstUiBtn.setTooltip("Show / hide VST UI");
    vstUiBtn.onClick = [this]
    {
        if (auto* lane = engine.getLane(targetLane))
        {
            if (lane->fxRack.getNumSlots() > 0)
            {
                lane->fxRack.toggleEditor(0);
                vstUiBtn.setToggleState(lane->fxRack.isEditorOpen(0), juce::dontSendNotification);
            }
            else
            {
                vstUiBtn.setToggleState(false, juce::dontSendNotification);
                showInstrumentMenu();
            }
        }
    };
    addAndMakeVisible(vstUiBtn);

    snapLabel.setText("SNAP", juce::dontSendNotification);
    snapLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    addAndMakeVisible(snapLabel);

    snapBox.addItem("Bar", 1);
    snapBox.addItem("1/2", 2);
    snapBox.addItem("1/4", 3);
    snapBox.addItem("1/8", 4);
    snapBox.addItem("1/8T", 5);
    snapBox.addItem("1/16", 6);
    snapBox.addItem("1/16T", 7);
    snapBox.addItem("1/32", 8);
    snapBox.addItem("Off", 9);
    snapBox.setSelectedId(6, juce::dontSendNotification);
    snapBox.onChange = [this]
    {
        switch (snapBox.getSelectedId())
        {
            case 1: grid.snapBeats = 4.0;         grid.defaultLength = 4.0;         break;
            case 2: grid.snapBeats = 2.0;         grid.defaultLength = 2.0;         break;
            case 3: grid.snapBeats = 1.0;         grid.defaultLength = 1.0;         break;
            case 4: grid.snapBeats = 0.5;         grid.defaultLength = 0.5;         break;
            case 5: grid.snapBeats = 1.0 / 3.0;   grid.defaultLength = 1.0 / 3.0;   break;
            case 6: grid.snapBeats = 0.25;        grid.defaultLength = 0.5;         break;
            case 7: grid.snapBeats = 1.0 / 6.0;   grid.defaultLength = 1.0 / 6.0;   break;
            case 8: grid.snapBeats = 0.125;       grid.defaultLength = 0.25;        break;
            default: grid.snapBeats = 0.0;        grid.defaultLength = 0.25;        break;
        }
        if (auto* lane = engine.getLane(targetLane))
        {
            const int snapId = snapBox.getSelectedId();
            const int curVel = juce::jlimit(1, 127, grid.defaultVelocity);
            if (targetSeqSlot >= 0)
            {
                if (auto ex = lane->getSequenceSlot(targetSeqSlot))
                {
                    SequenceSlot updated = *ex;
                    updated.hasMidiSettings = true;
                    updated.midiInChannel = lane->midiInChannel.load();
                    updated.midiOutChannel = lane->midiOutChannel.load();
                    updated.midiRouteChannel = lane->midiRouteChannel.load();
                    updated.midiTargetLane = lane->midiTargetLane.load();
                    updated.midiSnapIndex = snapId;
                    updated.midiDefaultVelocity = curVel;
                    engine.setSequenceSlot(targetLane, targetSeqSlot, std::move(updated));
                }
            }
            else if (targetClipId >= 0)
            {
                auto list = *lane->getClips();
                for (auto& c : list)
                {
                    if (c.id == targetClipId)
                    {
                        c.hasMidiSettings = true;
                        c.midiInChannel = lane->midiInChannel.load();
                        c.midiOutChannel = lane->midiOutChannel.load();
                        c.midiRouteChannel = lane->midiRouteChannel.load();
                        c.midiTargetLane = lane->midiTargetLane.load();
                        c.midiSnapIndex = snapId;
                        c.midiDefaultVelocity = curVel;
                        lane->setClips(std::move(list));
                        break;
                    }
                }
            }
        }
        grid.repaint();
    };
    addAndMakeVisible(snapBox);

    velLabel.setText("VEL", juce::dontSendNotification);
    velLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    addAndMakeVisible(velLabel);

    velSlider.setRange(1, 127, 1);
    velSlider.setValue(100, juce::dontSendNotification);
    velSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    velSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 34, 18);
    velSlider.onValueChange = [this]
    {
        const int v = static_cast<int>(velSlider.getValue());
        grid.defaultVelocity = v;
        std::set<int> targets = grid.selectedNoteIds;
        if (grid.selectedNoteId >= 0)
            targets.insert(grid.selectedNoteId);
        if (!targets.empty())
        {
            modifyTargetClip([targets, v](Clip& c)
            {
                for (auto& mn : c.midiNotes)
                    if (targets.count(mn.id) > 0)
                        mn.velocity = v;
            });
            grid.repaint();
            velocityLane.repaint();
        }
    };
    addAndMakeVisible(velSlider);

    splitBtn.setTooltip("Split note (S)");
    splitBtn.onClick = [this] { grid.splitNote(grid.selectedNoteId, -1.0); };
    addAndMakeVisible(splitBtn);

    extendBtn.setTooltip("Extend note (+)");
    extendBtn.onClick = [this] { grid.resizeSelectedNoteBy(grid.snapBeats > 0.0 ? grid.snapBeats : 0.25); };
    addAndMakeVisible(extendBtn);

    shortenBtn.setTooltip("Shorten note (-)");
    shortenBtn.onClick = [this] { grid.resizeSelectedNoteBy(-(grid.snapBeats > 0.0 ? grid.snapBeats : 0.25)); };
    addAndMakeVisible(shortenBtn);

    cutBtn.setTooltip("Cut note (Ctrl+X)");
    cutBtn.onClick = [this] { grid.cutSelectedNote(); };
    addAndMakeVisible(cutBtn);

    clearBtn.setTooltip("Clear notes");
    clearBtn.onClick = [this]
    {
        engine.pushUndoSnapshot();
        grid.selectedNoteId = -1;
        modifyTargetClip([](Clip& c) { c.midiNotes.clear(); });
        grid.repaint();
    };
    addAndMakeVisible(clearBtn);

    closeBtn.setTooltip("Close");
    closeBtn.onClick = [this]
    {
        if (onClose)
            onClose();
    };
    addAndMakeVisible(closeBtn);

    auto selectIterationInEditor = [this](int it)
    {
        activeIteration = juce::jlimit(-1, Clip::iterationCount - 1, it);
        if (auto* lane = engine.getLane(targetLane))
        {
            if (targetSeqSlot >= 0)
            {
                if (auto slot = lane->getSequenceSlot(targetSeqSlot))
                {
                    SequenceSlot updated = *slot;
                    updated.selectedIteration = activeIteration;
                    updated.iterationAutoCycle = false;
                    engine.setSequenceSlot(targetLane, targetSeqSlot, std::move(updated));
                }
            }
            else
            {
                ClipList copy = *lane->getClips();
                for (auto& c : copy)
                {
                    if (c.id == targetClipId)
                    {
                        c.selectedIteration = activeIteration;
                        c.iterationAutoCycle = false;
                    }
                }
                lane->setClips(std::move(copy));
            }
        }
        engine.markDirty();
        updateIterationButtons();
        grid.refreshSize();
        grid.repaint();
        velocityLane.repaint();
    };

    iterMainBtn.setTooltip("Main cell pattern");
    iterMainBtn.onClick = [selectIterationInEditor] { selectIterationInEditor(-1); };
    addAndMakeVisible(iterMainBtn);

    for (int it = 0; it < Clip::iterationCount; ++it)
    {
        auto& btn = iterBtns[static_cast<size_t>(it)];
        btn.setButtonText(juce::String(it + 1));
        btn.setTooltip("Iteration " + juce::String(it + 1) + " (mirrors main cell until edited; stays independent once edited)");
        btn.onClick = [selectIterationInEditor, it] { selectIterationInEditor(it); };
        addAndMakeVisible(btn);
    }

    iterCycleBtn.setClickingTogglesState(true);
    iterCycleBtn.setTooltip("Cellection: auto-cycle cell iterations during playback");
    iterCycleBtn.onClick = [this]
    {
        const bool cyc = iterCycleBtn.getToggleState();
        if (auto* lane = engine.getLane(targetLane))
        {
            if (targetSeqSlot >= 0)
            {
                if (auto slot = lane->getSequenceSlot(targetSeqSlot))
                {
                    SequenceSlot updated = *slot;
                    updated.iterationAutoCycle = cyc;
                    engine.setSequenceSlot(targetLane, targetSeqSlot, std::move(updated));
                }
            }
            else
            {
                ClipList copy = *lane->getClips();
                for (auto& c : copy)
                    if (c.id == targetClipId)
                        c.iterationAutoCycle = cyc;
                lane->setClips(std::move(copy));
            }
        }
        engine.markDirty();
        updateIterationButtons();
    };
    addAndMakeVisible(iterCycleBtn);

    iterCycleModeBox.addItem("M>1>2>3>4", 1);
    iterCycleModeBox.addItem("M>1>M>2>M>3>M>4", 2);
    iterCycleModeBox.setTooltip("Cellection cycle mode");
    iterCycleModeBox.onChange = [this]
    {
        const int mode = juce::jlimit(0, 1, iterCycleModeBox.getSelectedId() - 1);
        if (auto* lane = engine.getLane(targetLane))
        {
            if (targetSeqSlot >= 0)
            {
                if (auto slot = lane->getSequenceSlot(targetSeqSlot))
                {
                    SequenceSlot updated = *slot;
                    updated.iterationCycleMode = mode;
                    engine.setSequenceSlot(targetLane, targetSeqSlot, std::move(updated));
                }
            }
            else
            {
                ClipList copy = *lane->getClips();
                for (auto& c : copy)
                    if (c.id == targetClipId)
                        c.iterationCycleMode = mode;
                lane->setClips(std::move(copy));
            }
        }
        engine.markDirty();
        updateIterationButtons();
    };
    addAndMakeVisible(iterCycleModeBox);

    // Right-hand MIDI controls & random notes generator panel
    sideToolsLabel.setText("TOOLS & ACTIONS", juce::dontSendNotification);
    sideToolsLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    addAndMakeVisible(sideToolsLabel);

    drawToolBtn.setTooltip("Draw tool");
    brushToolBtn.setTooltip("Brush tool");
    drawToolBtn.setRadioGroupId(42);
    brushToolBtn.setRadioGroupId(42);
    drawToolBtn.setToggleState(true, juce::dontSendNotification);
    drawToolBtn.onClick = [this] { grid.brushMode = false; };
    brushToolBtn.onClick = [this] { grid.brushMode = true; };
    addAndMakeVisible(drawToolBtn);
    addAndMakeVisible(brushToolBtn);

    joinBtn.setTooltip("Join notes (J)");
    joinBtn.onClick = [this] { grid.joinSelectedNote(); };
    addAndMakeVisible(joinBtn);

    muteBtn.setTooltip("Mute note (M)");
    muteBtn.onClick = [this] { grid.toggleMuteSelectedNote(); };
    addAndMakeVisible(muteBtn);

    quantBtn.setTooltip("Quantize (Q)");
    quantBtn.onClick = [this] { grid.quantizeNotes(); };
    addAndMakeVisible(quantBtn);

    midiToolsLabel.setText("MIDI SETTINGS", juce::dontSendNotification);
    midiToolsLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    addAndMakeVisible(midiToolsLabel);

    auto shiftOctave = [this](int deltaSemitones)
    {
        std::set<int> targets = grid.selectedNoteIds;
        if (targets.empty() && grid.selectedNoteId >= 0)
            targets.insert(grid.selectedNoteId);
        modifyTargetClip([&](Clip& c)
        {
            for (auto& mn : c.midiNotes)
            {
                if (targets.empty() || targets.count(mn.id) > 0)
                    mn.note = juce::jlimit(0, 127, mn.note + deltaSemitones);
            }
        });
        grid.repaint();
        velocityLane.repaint();
    };
    octDownBtn.setTooltip("Shift octave down");
    octDownBtn.onClick = [shiftOctave] { shiftOctave(-12); };
    addAndMakeVisible(octDownBtn);

    octUpBtn.setTooltip("Shift octave up");
    octUpBtn.onClick = [shiftOctave] { shiftOctave(12); };
    addAndMakeVisible(octUpBtn);

    reverseBtn.setTooltip("Reverse note pattern");
    reverseBtn.onClick = [this]
    {
        modifyTargetClip([](Clip& c)
        {
            const double len = static_cast<double>(juce::jmax(1, c.lengthBeats));
            for (auto& mn : c.midiNotes)
            {
                const double endBeat = mn.startBeat + mn.lengthBeats;
                mn.startBeat = juce::jlimit(0.0, juce::jmax(0.0, len - mn.lengthBeats), len - endBeat);
            }
        });
        grid.repaint();
        velocityLane.repaint();
    };
    addAndMakeVisible(reverseBtn);

    humanizeLabel.setText("HUM AMT", juce::dontSendNotification);
    humanizeLabel.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    addAndMakeVisible(humanizeLabel);

    humanizeSlider.setRange(5.0, 60.0, 1.0);
    humanizeSlider.setValue(20.0, juce::dontSendNotification);
    humanizeSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    humanizeSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 34, 18);
    humanizeSlider.setTextValueSuffix("");
    humanizeSlider.setTooltip("Humanize velocity range");
    addAndMakeVisible(humanizeSlider);

    humanizeBtn.setTooltip("Humanize note velocities");
    humanizeBtn.onClick = [this]
    {
        std::set<int> targets = grid.selectedNoteIds;
        if (targets.empty() && grid.selectedNoteId >= 0)
            targets.insert(grid.selectedNoteId);
        const int amt = juce::roundToInt(humanizeSlider.getValue());
        juce::Random rng;
        modifyTargetClip([&](Clip& c)
        {
            for (auto& mn : c.midiNotes)
            {
                if (targets.empty() || targets.count(mn.id) > 0)
                {
                    const int delta = rng.nextInt(amt * 2 + 1) - amt;
                    mn.velocity = juce::jlimit(1, 127, mn.velocity + delta);
                }
            }
        });
        grid.repaint();
        velocityLane.repaint();
    };
    addAndMakeVisible(humanizeBtn);

    randVelBtn.setTooltip("Randomize note velocities");
    randVelBtn.onClick = [this]
    {
        std::set<int> targets = grid.selectedNoteIds;
        if (targets.empty() && grid.selectedNoteId >= 0)
            targets.insert(grid.selectedNoteId);
        juce::Random rng;
        modifyTargetClip([&](Clip& c)
        {
            for (auto& mn : c.midiNotes)
            {
                if (targets.empty() || targets.count(mn.id) > 0)
                    mn.velocity = juce::jlimit(1, 127, 30 + rng.nextInt(98));
            }
        });
        grid.repaint();
        velocityLane.repaint();
    };
    addAndMakeVisible(randVelBtn);

    sideExprLabel.setText("EXPRESSION (SELECTED NOTE)", juce::dontSendNotification);
    sideExprLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    addAndMakeVisible(sideExprLabel);

    bendLabel.setText("BEND", juce::dontSendNotification);
    bendLabel.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    addAndMakeVisible(bendLabel);

    bendSlider.setRange(-8192.0, 8191.0, 1.0);
    bendSlider.setValue(0.0, juce::dontSendNotification);
    bendSlider.setDoubleClickReturnValue(true, 0.0);
    bendSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 18);
    bendSlider.onValueChange = [this]
    {
        if (grid.selectedNoteId < 0) return;
        const int id = grid.selectedNoteId;
        const int pb = static_cast<int>(std::llround(bendSlider.getValue()));
        modifyTargetClip([id, pb](Clip& c)
        {
            for (auto& mn : c.midiNotes)
                if (mn.id == id) { mn.pitchBend = pb; break; }
        });
    };
    addAndMakeVisible(bendSlider);

    modLabel.setText("MOD", juce::dontSendNotification);
    modLabel.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    addAndMakeVisible(modLabel);

    modSlider.setRange(0.0, 127.0, 1.0);
    modSlider.setValue(0.0, juce::dontSendNotification);
    modSlider.setDoubleClickReturnValue(true, 0.0);
    modSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 18);
    modSlider.onValueChange = [this]
    {
        if (grid.selectedNoteId < 0) return;
        const int id = grid.selectedNoteId;
        const int mv = static_cast<int>(std::llround(modSlider.getValue()));
        modifyTargetClip([id, mv](Clip& c)
        {
            for (auto& mn : c.midiNotes)
                if (mn.id == id) { mn.modulation = mv; break; }
        });
    };
    addAndMakeVisible(modSlider);

    sideRandLabel.setText("RANDOM NOTES GENERATOR", juce::dontSendNotification);
    sideRandLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    addAndMakeVisible(sideRandLabel);

    modeBox.addItem("Classic", 1);
    modeBox.addItem("Acid RandomGen", 2);
    modeBox.addItem("Beat RandomGen", 3);
    modeBox.setSelectedId(1, juce::dontSendNotification);
    modeBox.onChange = [this]
    {
        updateRandomModeUi();
        resized();
    };
    addAndMakeVisible(modeBox);

    beatStyleBox.addItem("House", 1);
    beatStyleBox.addItem("Techno", 2);
    beatStyleBox.addItem("Breakbeat", 3);
    beatStyleBox.addItem("Hip Hop", 4);
    beatStyleBox.addItem("Hardcore", 5);
    beatStyleBox.addItem("Rock", 6);
    beatStyleBox.setSelectedId(1, juce::dontSendNotification);
    addChildComponent(beatStyleBox);

    scaleBox.addItem("Chromatic", 1);
    scaleBox.addItem("Major", 2);
    scaleBox.addItem("Minor", 3);
    scaleBox.addItem("Min. Pent.", 4);
    scaleBox.addItem("Harm. Minor", 5);
    scaleBox.addItem("Dorian", 6);
    scaleBox.addItem("Phrygian", 7);
    scaleBox.addItem("Phryg. Dom.", 8);
    scaleBox.addItem("Blues", 9);
    scaleBox.setSelectedId(3, juce::dontSendNotification);
    addAndMakeVisible(scaleBox);

    static const char* roots[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int i = 0; i < 12; ++i)
        rootBox.addItem(roots[i], i + 1);
    rootBox.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(rootBox);

    octBox.addItem("C1-C3", 1);
    octBox.addItem("C2-C4", 2);
    octBox.addItem("C3-C5", 3);
    octBox.addItem("C2-C5", 4);
    octBox.setSelectedId(2, juce::dontSendNotification);
    addAndMakeVisible(octBox);

    densityLabel.setText("DENS", juce::dontSendNotification);
    densityLabel.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    addAndMakeVisible(densityLabel);

    densitySlider.setRange(10.0, 100.0, 5.0);
    densitySlider.setValue(45.0, juce::dontSendNotification);
    densitySlider.setTextValueSuffix("%");
    densitySlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 18);
    addAndMakeVisible(densitySlider);

    randAuxLabel.setText("SLIDE", juce::dontSendNotification);
    randAuxLabel.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    addChildComponent(randAuxLabel);

    randAuxSlider.setRange(0.0, 100.0, 5.0);
    randAuxSlider.setValue(25.0, juce::dontSendNotification);
    randAuxSlider.setTextValueSuffix("%");
    randAuxSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 18);
    addChildComponent(randAuxSlider);

    genRandomBtn.setTooltip("Generate random pattern");
    genRandomBtn.onClick = [this]
    {
        int oMin = 2, oMax = 4;
        switch (octBox.getSelectedId())
        {
            case 1: oMin = 1; oMax = 3; break;
            case 2: oMin = 2; oMax = 4; break;
            case 3: oMin = 3; oMax = 5; break;
            case 4: oMin = 2; oMax = 5; break;
            default: break;
        }
        grid.generateRandomNotes(rootBox.getSelectedId() - 1,
                                 scaleBox.getSelectedId() - 1,
                                 oMin, oMax,
                                 densitySlider.getValue() / 100.0,
                                 modeBox.getSelectedId() - 1,
                                 beatStyleBox.getSelectedId() - 1,
                                 randAuxSlider.getValue() / 100.0);
    };
    addAndMakeVisible(genRandomBtn);
    updateRandomModeUi();

    viewport.setViewedComponent(&grid, false);
    viewport.setScrollBarsShown(true, true);
    addAndMakeVisible(viewport);
    addAndMakeVisible(velocityLane);

    setThemeColours(bgColour, panelColour, raisedColour, accentColour, textColour, dimColour, lineColour);
    startTimerHz(20);
}

PianoRollView::~PianoRollView()
{
    stopAuditionNote();
    stopTimer();
}

void PianoRollView::setTargetClip(int laneIndex, int clipId)
{
    stopAuditionNote();
    targetLane = laneIndex;
    targetClipId = clipId;
    targetSeqSlot = -1;
    activeIteration = -1;
    grid.selectedNoteId = -1;
    grid.selectedNoteIds.clear();
    if (auto* lane = engine.getLane(targetLane))
    {
        for (const auto& c : *lane->getClips())
        {
            if (c.id == targetClipId)
                activeIteration = juce::jlimit(-1, Clip::iterationCount - 1, c.selectedIteration);
            if (c.id == targetClipId && c.hasMidiSettings)
            {
                engine.setLaneMidiInputChannel(targetLane, c.midiInChannel);
                engine.setLaneMidiOutputChannel(targetLane, c.midiOutChannel);
                engine.setLaneMidiRouteChannel(targetLane, c.midiRouteChannel);
                engine.setLaneMidiTarget(targetLane, c.midiTargetLane);
                if (c.midiSnapIndex >= 1 && c.midiSnapIndex <= 9)
                    snapBox.setSelectedId(c.midiSnapIndex, juce::sendNotificationSync);
                grid.defaultVelocity = juce::jlimit(1, 127, c.midiDefaultVelocity);
                velSlider.setValue(grid.defaultVelocity, juce::dontSendNotification);
                break;
            }
        }
    }
    refreshHeader();
    grid.refreshSize();
    grid.repaint();
    velocityLane.repaint();
    repaint();

    // Scroll vertically so middle C (C4 / note 60) sits near the center.
    const int midY = (Grid::highestNote - 60) * Grid::rowHeight;
    viewport.setViewPosition(0, juce::jmax(0, midY - viewport.getHeight() / 2));
}

void PianoRollView::setTargetSequenceSlot(int laneIndex, int slotIndex)
{
    stopAuditionNote();
    targetLane = laneIndex;
    targetClipId = -1;
    targetSeqSlot = slotIndex;
    activeIteration = -1;
    grid.selectedNoteId = -1;
    grid.selectedNoteIds.clear();
    if (auto* lane = engine.getLane(targetLane))
    {
        if (auto slot = lane->getSequenceSlot(targetSeqSlot))
            activeIteration = juce::jlimit(-1, Clip::iterationCount - 1, slot->selectedIteration);
        if (auto slot = lane->getSequenceSlot(targetSeqSlot); slot != nullptr && slot->hasMidiSettings)
        {
            engine.setLaneMidiInputChannel(targetLane, slot->midiInChannel);
            engine.setLaneMidiOutputChannel(targetLane, slot->midiOutChannel);
            engine.setLaneMidiRouteChannel(targetLane, slot->midiRouteChannel);
            engine.setLaneMidiTarget(targetLane, slot->midiTargetLane);
            if (slot->midiSnapIndex >= 1 && slot->midiSnapIndex <= 9)
                snapBox.setSelectedId(slot->midiSnapIndex, juce::sendNotificationSync);
            grid.defaultVelocity = juce::jlimit(1, 127, slot->midiDefaultVelocity);
            velSlider.setValue(grid.defaultVelocity, juce::dontSendNotification);
        }
    }
    refreshHeader();
    grid.refreshSize();
    grid.repaint();
    velocityLane.repaint();
    repaint();

    const int midY = (Grid::highestNote - 60) * Grid::rowHeight;
    viewport.setViewPosition(0, juce::jmax(0, midY - viewport.getHeight() / 2));
}

void PianoRollView::setThemeColours(juce::Colour bg, juce::Colour pnl, juce::Colour raised,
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

    titleLabel.setColour(juce::Label::textColourId, textColour);
    snapLabel.setColour(juce::Label::textColourId, dimColour);
    velLabel.setColour(juce::Label::textColourId, dimColour);

    snapBox.setColour(juce::ComboBox::backgroundColourId, raisedColour);
    snapBox.setColour(juce::ComboBox::textColourId, textColour);
    snapBox.setColour(juce::ComboBox::outlineColourId, lineColour);

    velSlider.setColour(juce::Slider::trackColourId, accentColour);
    velSlider.setColour(juce::Slider::thumbColourId, textColour);
    velSlider.setColour(juce::Slider::backgroundColourId, raisedColour);
    velSlider.setColour(juce::Slider::textBoxTextColourId, textColour);

    for (auto* l : { &midiToolsLabel, &sideToolsLabel, &sideExprLabel, &sideRandLabel })
        l->setColour(juce::Label::textColourId, accentColour);
    for (auto* l : { &humanizeLabel, &bendLabel, &modLabel, &densityLabel, &randAuxLabel })
        l->setColour(juce::Label::textColourId, dimColour);
    humanizeSlider.setColour(juce::Slider::trackColourId, accentColour);
    humanizeSlider.setColour(juce::Slider::thumbColourId, textColour);
    humanizeSlider.setColour(juce::Slider::backgroundColourId, raisedColour);
    humanizeSlider.setColour(juce::Slider::textBoxTextColourId, textColour);
    humanizeSlider.setColour(juce::Slider::textBoxBackgroundColourId, raisedColour);
    humanizeSlider.setColour(juce::Slider::textBoxOutlineColourId, lineColour);
    for (auto* box : { &modeBox, &beatStyleBox, &scaleBox, &rootBox, &octBox })
    {
        box->setColour(juce::ComboBox::backgroundColourId, raisedColour);
        box->setColour(juce::ComboBox::textColourId, textColour);
        box->setColour(juce::ComboBox::outlineColourId, lineColour);
        box->setColour(juce::ComboBox::arrowColourId, accentColour);
    }
    for (auto* sl : { &bendSlider, &modSlider, &densitySlider, &randAuxSlider })
    {
        sl->setColour(juce::Slider::trackColourId, accentColour);
        sl->setColour(juce::Slider::thumbColourId, textColour);
        sl->setColour(juce::Slider::backgroundColourId, raisedColour);
        sl->setColour(juce::Slider::textBoxTextColourId, textColour);
        sl->setColour(juce::Slider::textBoxBackgroundColourId, raisedColour);
        sl->setColour(juce::Slider::textBoxOutlineColourId, lineColour);
    }
    instBtn.setColour(juce::TextButton::buttonColourId, raisedColour);
    instBtn.setColour(juce::TextButton::textColourOffId, accentColour);
    vstUiBtn.setColour(juce::TextButton::buttonColourId, raisedColour);
    vstUiBtn.setColour(juce::TextButton::buttonOnColourId, accentColour.withAlpha(0.32f));
    vstUiBtn.setColour(juce::TextButton::textColourOffId, textColour);
    vstUiBtn.setColour(juce::TextButton::textColourOnId, accentColour);
    for (auto* b : std::initializer_list<SymbolButton*> {
             &splitBtn, &extendBtn, &shortenBtn, &cutBtn, &clearBtn, &closeBtn,
             &octDownBtn, &octUpBtn, &reverseBtn, &humanizeBtn, &randVelBtn,
             &drawToolBtn, &brushToolBtn, &joinBtn, &muteBtn, &quantBtn, &genRandomBtn })
    {
        b->setColours(raisedColour, accentColour.withAlpha(0.28f), textColour, accentColour);
    }
    repaint();
    grid.repaint();
}

void PianoRollView::updateRandomModeUi()
{
    const int mode = modeBox.getSelectedId(); // 1=Classic, 2=Acid, 3=Beat
    const bool isBeat = (mode == 3);
    const bool isAcid = (mode == 2);

    beatStyleBox.setVisible(isBeat);
    scaleBox.setVisible(!isBeat);
    rootBox.setVisible(!isBeat);
    octBox.setVisible(!isBeat);

    densityLabel.setText(isBeat ? "VAR" : "DENS", juce::dontSendNotification);
    randAuxLabel.setText(isBeat ? "FILL" : "SLIDE", juce::dontSendNotification);
    randAuxLabel.setVisible(isAcid || isBeat);
    randAuxSlider.setVisible(isAcid || isBeat);
}

void PianoRollView::syncExpressionFromSelected()
{
    Clip clip;
    if (findClipCopy(clip) == nullptr || grid.selectedNoteId < 0)
        return;
    for (const auto& mn : clip.midiNotes)
    {
        if (mn.id == grid.selectedNoteId)
        {
            velSlider.setValue(mn.velocity, juce::dontSendNotification);
            bendSlider.setValue(mn.pitchBend, juce::dontSendNotification);
            modSlider.setValue(mn.modulation, juce::dontSendNotification);
            return;
        }
    }
}

void PianoRollView::updateIterationButtons()
{
    std::array<bool, Clip::iterationCount> customFlags {};
    bool autoCycle = false;
    int cycleMode = 0;

    if (auto* lane = engine.getLane(targetLane))
    {
        if (targetSeqSlot >= 0)
        {
            if (auto slot = lane->getSequenceSlot(targetSeqSlot))
            {
                customFlags = slot->iterationCustom;
                autoCycle = slot->iterationAutoCycle;
                cycleMode = juce::jlimit(0, 1, slot->iterationCycleMode);
            }
        }
        else if (auto clips = lane->getClips())
        {
            for (const auto& c : *clips)
            {
                if (c.id == targetClipId)
                {
                    customFlags = c.iterationCustom;
                    autoCycle = c.iterationAutoCycle;
                    cycleMode = juce::jlimit(0, 1, c.iterationCycleMode);
                    break;
                }
            }
        }
    }

    const bool mainSelected = (activeIteration < 0);
    iterMainBtn.setColour(juce::TextButton::buttonColourId,
                          mainSelected ? accentColour.darker(0.20f) : raisedColour);
    iterMainBtn.setColour(juce::TextButton::textColourOffId,
                          mainSelected ? juce::Colour(0xff0d1014) : textColour);

    for (int it = 0; it < Clip::iterationCount; ++it)
    {
        auto& btn = iterBtns[static_cast<size_t>(it)];
        const bool selected = (it == activeIteration);
        const bool custom = customFlags[static_cast<size_t>(it)];
        btn.setColour(juce::TextButton::buttonColourId,
                      selected ? accentColour.darker(0.20f)
                               : (custom ? accentColour.withAlpha(0.28f) : raisedColour));
        btn.setColour(juce::TextButton::textColourOffId,
                      selected ? juce::Colour(0xff0d1014)
                               : (custom ? textColour : dimColour));
    }

    iterCycleBtn.setToggleState(autoCycle, juce::dontSendNotification);
    iterCycleBtn.setColour(juce::TextButton::buttonColourId, raisedColour);
    iterCycleBtn.setColour(juce::TextButton::buttonOnColourId, accentColour.darker(0.20f));
    iterCycleBtn.setColour(juce::TextButton::textColourOffId, dimColour);
    iterCycleBtn.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff0d1014));

    iterCycleModeBox.setSelectedId(cycleMode + 1, juce::dontSendNotification);
    iterCycleModeBox.setEnabled(autoCycle);
    iterCycleModeBox.setColour(juce::ComboBox::backgroundColourId, raisedColour);
    iterCycleModeBox.setColour(juce::ComboBox::textColourId, autoCycle ? textColour : dimColour);
    iterCycleModeBox.setColour(juce::ComboBox::outlineColourId, lineColour);
    iterCycleModeBox.setColour(juce::ComboBox::arrowColourId, accentColour);
}

void PianoRollView::refreshHeader()
{
    updateIterationButtons();
    auto* lane = engine.getLane(targetLane);
    if (lane == nullptr)
    {
        titleLabel.setText("PIANO ROLL  |  No lane selected", juce::dontSendNotification);
        instBtn.setButtonText("INST: SELECT VST...");
        vstUiBtn.setToggleState(false, juce::dontSendNotification);
        return;
    }

    if (lane->fxRack.getNumSlots() > 0)
    {
        instBtn.setButtonText("INST: " + lane->fxRack.getPluginName(0));
        vstUiBtn.setToggleState(lane->fxRack.isEditorOpen(0), juce::dontSendNotification);
    }
    else
    {
        instBtn.setButtonText("INST: SELECT VST...");
        vstUiBtn.setToggleState(false, juce::dontSendNotification);
    }

    const char* kind = lane->type == LaneType::vst ? "VST" : "MIDI";
    Clip clip;
    if (findClipCopy(clip) == nullptr)
    {
        titleLabel.setText(juce::String(kind) + " PIANO ROLL  |  " + lane->name + "  |  No cell selected",
                           juce::dontSendNotification);
        return;
    }

    if (targetSeqSlot >= 0)
    {
        titleLabel.setText(juce::String(kind) + " SEQ PIANO ROLL  |  " + lane->name
                           + "  |  SCENE " + juce::String(targetSeqSlot + 1)
                           + "  (" + juce::String(clip.lengthBeats) + " beats)",
                           juce::dontSendNotification);
    }
    else
    {
        const int bar = static_cast<int>(std::floor(static_cast<double>(clip.startBeat) / engine.getBeatsPerBar())) + 1;
        titleLabel.setText(juce::String(kind) + " PIANO ROLL  |  " + lane->name
                           + "  |  Bar " + juce::String(bar)
                           + "  (" + juce::String(clip.lengthBeats) + " beats)",
                           juce::dontSendNotification);
    }
}

namespace
{
struct InstPickerEntry
{
    enum class Kind { CoreInstrument, Vst3Instrument, Vst3Effect };
    Kind kind = Kind::Vst3Instrument;
    juce::String id;
    juce::String name;
    juce::String category;
    juce::PluginDescription vstDesc;
};

class InstPickerPopup final : public juce::Component,
                              private juce::ListBoxModel,
                              private juce::TextEditor::Listener
{
public:
    std::function<void(const InstPickerEntry&)> onPick;
    std::function<void()> onOpenEditor;
    std::function<void()> onRemove;
    std::function<void()> onBrowseFile;
    std::function<void()> onScanVst3;

    InstPickerPopup(std::vector<InstPickerEntry> allEntries,
                    bool hasLoadedPlugin,
                    const juce::String& loadedName)
        : entries(std::move(allEntries)), hasPlugin(hasLoadedPlugin)
    {
        setSize(276, hasPlugin ? 386 : 360);

        const juce::String header = hasPlugin && loadedName.isNotEmpty()
            ? ("INSTRUMENT: " + loadedName.toUpperCase())
            : "SELECT INSTRUMENT / VST3";
        titleLabel.setText(header, juce::dontSendNotification);
        titleLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        titleLabel.setColour(juce::Label::textColourId, accent);
        addAndMakeVisible(titleLabel);

        if (hasPlugin)
        {
            openUiBtn.setButtonText("OPEN UI");
            openUiBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
            openUiBtn.setColour(juce::TextButton::textColourOffId, accent);
            openUiBtn.onClick = [this]
            {
                auto cb = onOpenEditor;
                dismissCallOut();
                if (cb) cb();
            };
            addAndMakeVisible(openUiBtn);

            removeBtn.setButtonText("REMOVE");
            removeBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
            removeBtn.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffe06c75));
            removeBtn.onClick = [this]
            {
                auto cb = onRemove;
                dismissCallOut();
                if (cb) cb();
            };
            addAndMakeVisible(removeBtn);
        }

        searchBox.setTextToShowWhenEmpty("Search instruments, VST3...", dimText);
        searchBox.setFont(juce::Font(juce::FontOptions(12.0f)));
        searchBox.setColour(juce::TextEditor::backgroundColourId, panelRaised);
        searchBox.setColour(juce::TextEditor::textColourId, textColour);
        searchBox.setColour(juce::TextEditor::outlineColourId, lineColour.brighter(0.2f));
        searchBox.setColour(juce::TextEditor::focusedOutlineColourId, accent);
        searchBox.setColour(juce::CaretComponent::caretColourId, accent);
        searchBox.setSelectAllWhenFocused(true);
        searchBox.addListener(this);
        searchBox.onReturnKey = [this] { pickSelected(); };
        searchBox.onEscapeKey = [this] { dismissCallOut(); };
        addAndMakeVisible(searchBox);

        clearSearchBtn.setButtonText("x");
        clearSearchBtn.setTooltip("Clear search");
        clearSearchBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        clearSearchBtn.setColour(juce::TextButton::textColourOffId, dimText);
        clearSearchBtn.onClick = [this]
        {
            searchBox.clear();
            searchBox.grabKeyboardFocus();
        };
        addAndMakeVisible(clearSearchBtn);

        listBox.setModel(this);
        listBox.setRowHeight(22);
        listBox.setColour(juce::ListBox::backgroundColourId, background);
        listBox.setColour(juce::ListBox::outlineColourId, lineColour);
        listBox.setOutlineThickness(1);
        addAndMakeVisible(listBox);

        countLabel.setFont(juce::Font(juce::FontOptions(9.5f)));
        countLabel.setColour(juce::Label::textColourId, dimText);
        addAndMakeVisible(countLabel);

        browseBtn.setButtonText("Load .vst3...");
        browseBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        browseBtn.setColour(juce::TextButton::textColourOffId, textColour);
        browseBtn.onClick = [this]
        {
            auto cb = onBrowseFile;
            dismissCallOut();
            if (cb) cb();
        };
        addAndMakeVisible(browseBtn);

        scanBtn.setButtonText("Scan VST3");
        scanBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        scanBtn.setColour(juce::TextButton::textColourOffId, textColour);
        scanBtn.onClick = [this]
        {
            auto cb = onScanVst3;
            dismissCallOut();
            if (cb) cb();
        };
        addAndMakeVisible(scanBtn);

        rebuildFilter();
    }

    void focusSearch() { searchBox.grabKeyboardFocus(); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(panel);
        g.setColour(lineColour.brighter(0.18f));
        g.drawRect(getLocalBounds(), 1);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(8);
        titleLabel.setBounds(area.removeFromTop(16));
        area.removeFromTop(4);

        if (hasPlugin)
        {
            auto actRow = area.removeFromTop(22);
            openUiBtn.setBounds(actRow.removeFromLeft((actRow.getWidth() - 4) / 2));
            actRow.removeFromLeft(4);
            removeBtn.setBounds(actRow);
            area.removeFromTop(5);
        }

        auto searchRow = area.removeFromTop(24);
        clearSearchBtn.setBounds(searchRow.removeFromRight(22));
        searchRow.removeFromRight(3);
        searchBox.setBounds(searchRow);
        area.removeFromTop(6);

        auto footer = area.removeFromBottom(24);
        scanBtn.setBounds(footer.removeFromRight(74));
        footer.removeFromRight(4);
        browseBtn.setBounds(footer.removeFromRight(86));
        countLabel.setBounds(footer);

        area.removeFromBottom(5);
        listBox.setBounds(area);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::downKey)
        {
            const int n = static_cast<int>(filteredIndices.size());
            if (n > 0)
                listBox.selectRow(juce::jlimit(0, n - 1, listBox.getSelectedRow() + 1));
            return true;
        }
        if (key == juce::KeyPress::upKey)
        {
            const int n = static_cast<int>(filteredIndices.size());
            if (n > 0)
                listBox.selectRow(juce::jlimit(0, n - 1, listBox.getSelectedRow() - 1));
            return true;
        }
        if (key == juce::KeyPress::returnKey)
        {
            pickSelected();
            return true;
        }
        if (key == juce::KeyPress::escapeKey)
        {
            dismissCallOut();
            return true;
        }
        return false;
    }

private:
    void textEditorTextChanged(juce::TextEditor&) override { rebuildFilter(); }

    void rebuildFilter()
    {
        filteredIndices.clear();
        const juce::String q = searchBox.getText().trim().toLowerCase();
        for (size_t i = 0; i < entries.size(); ++i)
        {
            if (q.isEmpty()
                || entries[i].name.toLowerCase().contains(q)
                || entries[i].category.toLowerCase().contains(q))
            {
                filteredIndices.push_back(i);
            }
        }
        listBox.updateContent();
        if (!filteredIndices.empty())
            listBox.selectRow(0, false, false);
        countLabel.setText(juce::String(static_cast<int>(filteredIndices.size())) + " items",
                           juce::dontSendNotification);
        repaint();
    }

    int getNumRows() override { return static_cast<int>(filteredIndices.size()); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (row < 0 || row >= static_cast<int>(filteredIndices.size()))
            return;
        const auto& e = entries[filteredIndices[static_cast<size_t>(row)]];

        if (selected)
        {
            g.setColour(panelRaised.interpolatedWith(accent, 0.30f));
            g.fillRoundedRectangle(2.0f, 1.0f, static_cast<float>(width - 4), static_cast<float>(height - 2), 3.0f);
        }

        juce::Colour badgeCol = dimText;
        const char* badgeText = "VST3";
        if (e.kind == InstPickerEntry::Kind::CoreInstrument)
        {
            badgeCol = accent;
            badgeText = "CORE";
        }
        else if (e.kind == InstPickerEntry::Kind::Vst3Instrument)
        {
            badgeCol = accent.brighter(0.15f);
            badgeText = "INST";
        }
        else
        {
            badgeCol = dimText;
            badgeText = "FX";
        }

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(badgeCol.withAlpha(0.90f));
        g.drawText(badgeText, width - 38, 0, 32, height, juce::Justification::centredRight, false);

        g.setFont(juce::Font(juce::FontOptions(11.5f)));
        g.setColour(selected ? textColour : textColour.withAlpha(0.92f));
        g.drawFittedText(e.name, 8, 0, width - 48, height, juce::Justification::centredLeft, 1);
    }

    void listBoxItemClicked(int row, const juce::MouseEvent&) override { pickRow(row); }
    void returnKeyPressed(int lastRowSelected) override { pickRow(lastRowSelected); }
    void pickSelected() { pickRow(listBox.getSelectedRow()); }

    void pickRow(int row)
    {
        if (row < 0 || row >= static_cast<int>(filteredIndices.size()))
            return;
        const InstPickerEntry chosen = entries[filteredIndices[static_cast<size_t>(row)]];
        auto cb = onPick;
        dismissCallOut();
        if (cb) cb(chosen);
    }

    void dismissCallOut()
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }

    std::vector<InstPickerEntry> entries;
    std::vector<size_t> filteredIndices;
    bool hasPlugin = false;

    juce::Label titleLabel;
    juce::TextButton openUiBtn;
    juce::TextButton removeBtn;
    juce::TextEditor searchBox;
    juce::TextButton clearSearchBtn;
    juce::ListBox listBox;
    juce::Label countLabel;
    juce::TextButton browseBtn;
    juce::TextButton scanBtn;
};
} // namespace

void PianoRollView::showInstrumentMenu()
{
    auto* lane = engine.getLane(targetLane);
    if (lane == nullptr)
        return;

    const bool hasPlugin = lane->fxRack.getNumSlots() > 0;
    const juce::String loadedName = hasPlugin ? lane->fxRack.getPluginName(0) : juce::String();

    std::vector<InstPickerEntry> entries;

    // 1. Built-in Core Instruments
    const auto& coreInst = getCoreInstrumentCatalog();
    for (const auto& ci : coreInst)
    {
        InstPickerEntry e;
        e.kind = InstPickerEntry::Kind::CoreInstrument;
        e.id = ci.id;
        e.name = ci.name;
        e.category = ci.category;
        entries.push_back(std::move(e));
    }

    // 2. Scanned VST3 Instruments, then VST3 FX (sorted alphabetically within each group)
    std::vector<InstPickerEntry> vstInst;
    std::vector<InstPickerEntry> vstFx;
    const auto types = engine.getKnownPlugins().getTypes();
    for (const auto& desc : types)
    {
        InstPickerEntry e;
        e.name = desc.name;
        e.category = desc.category.isNotEmpty() ? desc.category : (desc.isInstrument ? "Instrument" : "FX");
        e.vstDesc = desc;
        if (desc.isInstrument)
        {
            e.kind = InstPickerEntry::Kind::Vst3Instrument;
            vstInst.push_back(std::move(e));
        }
        else
        {
            e.kind = InstPickerEntry::Kind::Vst3Effect;
            vstFx.push_back(std::move(e));
        }
    }
    auto byName = [](const InstPickerEntry& a, const InstPickerEntry& b)
                  { return a.name.compareIgnoreCase(b.name) < 0; };
    std::sort(vstInst.begin(), vstInst.end(), byName);
    std::sort(vstFx.begin(), vstFx.end(), byName);
    for (auto& e : vstInst) entries.push_back(std::move(e));
    for (auto& e : vstFx)   entries.push_back(std::move(e));

    auto picker = std::make_unique<InstPickerPopup>(std::move(entries), hasPlugin, loadedName);
    auto* pickerRaw = picker.get();
    juce::Component::SafePointer<PianoRollView> safe(this);

    picker->onOpenEditor = [safe]
    {
        if (safe == nullptr) return;
        if (auto* l = safe->engine.getLane(safe->targetLane))
            l->fxRack.openEditor(0);
    };

    picker->onRemove = [safe]
    {
        if (safe == nullptr) return;
        if (auto* l = safe->engine.getLane(safe->targetLane))
            l->fxRack.removePlugin(0);
        safe->refreshHeader();
    };

    picker->onPick = [safe](const InstPickerEntry& chosen)
    {
        if (safe == nullptr) return;
        auto* l = safe->engine.getLane(safe->targetLane);
        if (l == nullptr) return;
        if (l->fxRack.getNumSlots() > 0)
            l->fxRack.removePlugin(0);
        juce::String err;
        bool ok = false;
        if (chosen.kind == InstPickerEntry::Kind::CoreInstrument)
            ok = safe->engine.addLaneCoreInstrument(safe->targetLane, chosen.id, err);
        else
            ok = safe->engine.addLaneEffect(safe->targetLane, chosen.vstDesc, err);
        if (ok)
            l->fxRack.openEditor(0);
        safe->refreshHeader();
    };

    picker->onBrowseFile = [safe]
    {
        if (safe == nullptr) return;
        safe->vstChooser = std::make_unique<juce::FileChooser>(
            "Select Instrument Plugin", juce::File(),
#if JUCE_MAC
            "*.vst3;*.component"
#else
            "*.vst3"
#endif
        );
        safe->vstChooser->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                | juce::FileBrowserComponent::canSelectDirectories,
            [safe](const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (!f.exists()) return;
            juce::String err;
            if (safe->engine.addVst3File(f, err))
            {
                const auto list = safe->engine.getKnownPlugins().getTypes();
                if (!list.isEmpty())
                {
                    if (auto* ln = safe->engine.getLane(safe->targetLane))
                    {
                        if (ln->fxRack.getNumSlots() > 0)
                            ln->fxRack.removePlugin(0);
                        juce::String loadErr;
                        if (safe->engine.addLaneEffect(safe->targetLane, list.getLast(), loadErr))
                            ln->fxRack.openEditor(0);
                    }
                }
                safe->refreshHeader();
            }
        });
    };

    picker->onScanVst3 = [safe]
    {
        if (safe == nullptr) return;
        safe->engine.scanDefaultVst3Plugins();
    };

    auto& box = juce::CallOutBox::launchAsynchronously(std::move(picker), instBtn.getScreenBounds(), nullptr);
    box.setAlwaysOnTop(true);
    box.toFront(true);

    juce::MessageManager::callAsync([safePicker = juce::Component::SafePointer<InstPickerPopup>(pickerRaw)]
    {
        if (safePicker != nullptr)
            safePicker->focusSearch();
    });
}

const Clip* PianoRollView::findClipCopy(Clip& outClip) const
{
    auto* lane = engine.getLane(targetLane);
    if (lane == nullptr)
        return nullptr;
    const int iter = juce::jlimit(-1, Clip::iterationCount - 1, activeIteration);
    if (targetSeqSlot >= 0)
    {
        if (auto slot = lane->getSequenceSlot(targetSeqSlot))
        {
            outClip = Clip {};
            outClip.id = targetSeqSlot;
            outClip.startBeat = 0;
            outClip.lengthBeats = juce::jmax(1, static_cast<int>(std::round(slot->lengthBeats)));
            outClip.midiNotes = slot->getIterationNotes(iter);
            outClip.nextNoteId = slot->nextNoteId;
            outClip.iterationNotes = slot->iterationNotes;
            outClip.iterationCustom = slot->iterationCustom;
            outClip.selectedIteration = slot->selectedIteration;
            outClip.iterationAutoCycle = slot->iterationAutoCycle;
            outClip.iterationCycleMode = slot->iterationCycleMode;
            return &outClip;
        }
        return nullptr;
    }
    for (const auto& c : *lane->getClips())
    {
        if (c.id == targetClipId)
        {
            outClip = c;
            outClip.midiNotes = c.getIterationNotes(iter);
            return &outClip;
        }
    }
    return nullptr;
}

void PianoRollView::modifyTargetClip(const std::function<void(Clip&)>& fn)
{
    auto* lane = engine.getLane(targetLane);
    if (lane == nullptr)
        return;

    const int iter = juce::jlimit(-1, Clip::iterationCount - 1, activeIteration);

    if (targetSeqSlot >= 0)
    {
        SequenceSlot slot;
        if (auto existing = lane->getSequenceSlot(targetSeqSlot))
            slot = *existing;
        else
            slot.name = "SEQ " + juce::String(targetSeqSlot + 1);

        Clip temp;
        temp.id = targetSeqSlot;
        temp.startBeat = 0;
        temp.lengthBeats = juce::jmax(1, static_cast<int>(std::round(slot.lengthBeats)));
        temp.midiNotes = slot.getIterationNotes(iter);
        temp.nextNoteId = slot.nextNoteId;

        engine.pushUndoSnapshot();
        fn(temp);

        slot.hasContent = true;
        slot.lengthBeats = static_cast<double>(juce::jmax(1, temp.lengthBeats));
        slot.nextNoteId = temp.nextNoteId;
        if (iter < 0)
        {
            slot.midiNotes = std::move(temp.midiNotes);
        }
        else
        {
            slot.iterationNotes[static_cast<size_t>(iter)] = std::move(temp.midiNotes);
            slot.iterationCustom[static_cast<size_t>(iter)] = true;
        }
        engine.setSequenceSlot(targetLane, targetSeqSlot, std::move(slot));
        updateIterationButtons();
        if (onNotesChanged)
            onNotesChanged();
        return;
    }

    ClipList copy = *lane->getClips();
    bool changed = false;
    for (auto& c : copy)
    {
        if (c.id == targetClipId)
        {
            if (iter < 0)
            {
                fn(c);
            }
            else
            {
                Clip temp = c;
                temp.midiNotes = c.getIterationNotes(iter);
                fn(temp);
                c.lengthBeats = temp.lengthBeats;
                c.nextNoteId = temp.nextNoteId;
                c.iterationNotes[static_cast<size_t>(iter)] = std::move(temp.midiNotes);
                c.iterationCustom[static_cast<size_t>(iter)] = true;
            }
            changed = true;
            break;
        }
    }
    if (changed)
    {
        engine.pushUndoSnapshot();
        lane->setClips(std::move(copy));
        engine.markDirty();
        updateIterationButtons();
        if (onNotesChanged)
            onNotesChanged();
    }
}

void PianoRollView::startAuditionNote(int note, int velocity, int durationMs)
{
    stopAuditionNote();
    if (targetLane < 0)
        return;
    auditionNote = juce::jlimit(0, 127, note);
    auditionLane = targetLane;
    auditionReleaseMs = (durationMs > 0)
        ? (juce::Time::getMillisecondCounterHiRes() + static_cast<double>(durationMs))
        : 0.0;
    engine.sendAuditionNoteOn(auditionLane, auditionNote, juce::jlimit(1, 127, velocity));
}

void PianoRollView::stopAuditionNote()
{
    if (auditionNote >= 0 && auditionLane >= 0)
        engine.sendAuditionNoteOff(auditionLane, auditionNote);
    auditionNote = -1;
    auditionLane = -1;
    auditionReleaseMs = 0.0;
}

void PianoRollView::timerCallback()
{
    if (auditionNote >= 0 && auditionReleaseMs > 0.0
        && juce::Time::getMillisecondCounterHiRes() >= auditionReleaseMs)
    {
        stopAuditionNote();
    }
    if (isVisible())
    {
        grid.repaint();
        velocityLane.repaint();
    }
}

void PianoRollView::paint(juce::Graphics& g)
{
    g.fillAll(panelColour);
    g.setColour(lineColour.brighter(0.2f));
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.drawHorizontalLine(29, 0.0f, static_cast<float>(getWidth()));
}

void PianoRollView::resized()
{
    auto bar = getLocalBounds().removeFromTop(30).reduced(8, 4);
    closeBtn.setBounds(bar.removeFromRight(28));
    bar.removeFromRight(6);
    clearBtn.setBounds(bar.removeFromRight(30));
    bar.removeFromRight(4);
    cutBtn.setBounds(bar.removeFromRight(30));
    bar.removeFromRight(4);
    shortenBtn.setBounds(bar.removeFromRight(30));
    bar.removeFromRight(4);
    extendBtn.setBounds(bar.removeFromRight(30));
    bar.removeFromRight(4);
    splitBtn.setBounds(bar.removeFromRight(30));
    bar.removeFromRight(10);
    velSlider.setBounds(bar.removeFromRight(120));
    bar.removeFromRight(4);
    velLabel.setBounds(bar.removeFromRight(26));
    bar.removeFromRight(12);
    snapBox.setBounds(bar.removeFromRight(66));
    bar.removeFromRight(4);
    snapLabel.setBounds(bar.removeFromRight(36));
    bar.removeFromRight(10);
    vstUiBtn.setBounds(bar.removeFromRight(30));
    bar.removeFromRight(4);
    instBtn.setBounds(bar.removeFromRight(140));
    bar.removeFromRight(8);
    iterCycleModeBox.setBounds(bar.removeFromRight(92));
    bar.removeFromRight(3);
    iterCycleBtn.setBounds(bar.removeFromRight(42));
    bar.removeFromRight(3);
    for (int it = Clip::iterationCount - 1; it >= 0; --it)
    {
        iterBtns[static_cast<size_t>(it)].setBounds(bar.removeFromRight(20));
        bar.removeFromRight(2);
    }
    iterMainBtn.setBounds(bar.removeFromRight(20));
    bar.removeFromRight(6);
    titleLabel.setBounds(bar);

    auto body = getLocalBounds().withTrimmedTop(30);
    const int sideW = juce::jmin(276, body.getWidth() / 3);
    auto side = body.removeFromRight(sideW).reduced(10, 8);
    const int midiW = juce::jmin(154, juce::jmax(120, body.getWidth() / 5));
    auto midiCol = body.removeFromRight(midiW).reduced(8, 8);
    auto velArea = body.removeFromBottom(58);
    viewport.setBounds(body);
    velocityLane.setBounds(velArea);
    grid.refreshSize();

    midiToolsLabel.setBounds(midiCol.removeFromTop(16));
    midiCol.removeFromTop(4);
    auto octRow = midiCol.removeFromTop(24);
    const int octHalf = (octRow.getWidth() - 4) / 2;
    octDownBtn.setBounds(octRow.removeFromLeft(octHalf));
    octRow.removeFromLeft(4);
    octUpBtn.setBounds(octRow);
    midiCol.removeFromTop(6);
    reverseBtn.setBounds(midiCol.removeFromTop(24));
    midiCol.removeFromTop(10);
    humanizeLabel.setBounds(midiCol.removeFromTop(14));
    midiCol.removeFromTop(2);
    humanizeSlider.setBounds(midiCol.removeFromTop(20));
    midiCol.removeFromTop(6);
    humanizeBtn.setBounds(midiCol.removeFromTop(24));
    midiCol.removeFromTop(4);
    randVelBtn.setBounds(midiCol.removeFromTop(24));

    sideToolsLabel.setBounds(side.removeFromTop(16));
    side.removeFromTop(3);
    auto toolRow = side.removeFromTop(24);
    const int halfW = (toolRow.getWidth() - 4) / 2;
    drawToolBtn.setBounds(toolRow.removeFromLeft(halfW));
    toolRow.removeFromLeft(4);
    brushToolBtn.setBounds(toolRow);
    side.removeFromTop(5);

    auto actRow = side.removeFromTop(24);
    const int thirdW = (actRow.getWidth() - 8) / 3;
    joinBtn.setBounds(actRow.removeFromLeft(thirdW));
    actRow.removeFromLeft(4);
    muteBtn.setBounds(actRow.removeFromLeft(thirdW));
    actRow.removeFromLeft(4);
    quantBtn.setBounds(actRow);
    side.removeFromTop(12);

    sideExprLabel.setBounds(side.removeFromTop(16));
    side.removeFromTop(3);
    auto bendRow = side.removeFromTop(20);
    bendLabel.setBounds(bendRow.removeFromLeft(36));
    bendSlider.setBounds(bendRow);
    side.removeFromTop(4);
    auto modRow = side.removeFromTop(20);
    modLabel.setBounds(modRow.removeFromLeft(36));
    modSlider.setBounds(modRow);
    side.removeFromTop(12);

    sideRandLabel.setBounds(side.removeFromTop(16));
    side.removeFromTop(3);
    modeBox.setBounds(side.removeFromTop(22));
    side.removeFromTop(4);
    const int modeId = modeBox.getSelectedId();
    auto srRow = side.removeFromTop(22);
    if (modeId == 3)
    {
        beatStyleBox.setBounds(srRow);
    }
    else
    {
        scaleBox.setBounds(srRow.removeFromLeft(srRow.getWidth() - 62));
        srRow.removeFromLeft(4);
        rootBox.setBounds(srRow);
    }
    side.removeFromTop(4);
    auto odRow = side.removeFromTop(22);
    if (modeId == 3)
    {
        densityLabel.setBounds(odRow.removeFromLeft(32));
        densitySlider.setBounds(odRow);
    }
    else
    {
        octBox.setBounds(odRow.removeFromLeft(72));
        odRow.removeFromLeft(6);
        densityLabel.setBounds(odRow.removeFromLeft(32));
        densitySlider.setBounds(odRow);
    }
    if (modeId == 2 || modeId == 3)
    {
        side.removeFromTop(4);
        auto auxRow = side.removeFromTop(20);
        randAuxLabel.setBounds(auxRow.removeFromLeft(36));
        randAuxSlider.setBounds(auxRow);
    }
    side.removeFromTop(6);
    genRandomBtn.setBounds(side.removeFromTop(26));
}

bool PianoRollView::keyPressed(const juce::KeyPress& key)
{
    return grid.keyPressed(key);
}

void PianoRollView::VelocityLane::paint(juce::Graphics& g)
{
    const int w = getWidth();
    const int h = getHeight();
    g.fillAll(owner.panelColour.darker(0.25f));
    g.setColour(owner.lineColour);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(w));

    const int scrollX = owner.viewport.getViewPositionX();
    Clip clip;
    const bool hasClip = (owner.findClipCopy(clip) != nullptr);

    // Subtle horizontal level lines (50%, 100%).
    g.setColour(owner.lineColour.withAlpha(0.35f));
    g.drawHorizontalLine(h / 2, static_cast<float>(Grid::keyWidth), static_cast<float>(w));

    if (hasClip)
    {
        const int lengthBeats = juce::jmax(1, clip.lengthBeats);
        g.saveState();
        g.reduceClipRegion(Grid::keyWidth, 1, w - Grid::keyWidth, h - 1);

        // Bar / beat ticks aligned with the piano roll grid above.
        for (int b = 0; b <= lengthBeats; ++b)
        {
            const int x = Grid::keyWidth + static_cast<int>(std::lround(b * owner.grid.pixelsPerBeat)) - scrollX;
            if (x < Grid::keyWidth - 2 || x > w + 2)
                continue;
            const bool isBar = std::abs(std::fmod(static_cast<double>(b), owner.engine.getBeatsPerBar())) < 1.0e-5;
            g.setColour(owner.lineColour.withAlpha(isBar ? 0.7f : 0.25f));
            g.drawVerticalLine(x, 1.0f, static_cast<float>(h));
        }

        // Velocity bars (1..127).
        const float maxBarH = static_cast<float>(juce::jmax(8, h - 10));
        for (const auto& mn : clip.midiNotes)
        {
            const float x = static_cast<float>(Grid::keyWidth) + static_cast<float>(mn.startBeat) * owner.grid.pixelsPerBeat - static_cast<float>(scrollX);
            if (x < Grid::keyWidth - 10 || x > w + 10)
                continue;
            const bool selected = (mn.id == owner.grid.selectedNoteId || owner.grid.selectedNoteIds.count(mn.id) > 0);
            const float frac = juce::jlimit(0.0f, 1.0f, static_cast<float>(mn.velocity) / 127.0f);
            const float barH = juce::jmax(3.0f, frac * maxBarH);
            const float barW = 7.0f;
            const float topY = static_cast<float>(h - 3) - barH;
            const juce::Colour col = mn.muted ? owner.dimColour
                                   : (selected ? owner.textColour : owner.accentColour);
            g.setColour(col.withAlpha(mn.muted ? 0.4f : (selected ? 0.95f : 0.78f)));
            g.fillRoundedRectangle(x, topY, barW, barH, 1.5f);
            g.setColour(col);
            g.fillRect(x - 1.0f, topY, barW + 2.0f, 2.5f);
        }

        // Playhead line in VelocityLane synced with Piano Roll grid.
        const double pos = owner.engine.getPositionBeats();
        const bool isPlay = owner.engine.isPlaying();
        bool showHead = false;
        double rel = 0.0;
        if (owner.targetSeqSlot >= 0)
        {
            const double loopLen = juce::jmax(1.0, static_cast<double>(clip.lengthBeats));
            auto* lane = owner.engine.getLane(owner.targetLane);
            const bool slotActive = (lane != nullptr && (lane->activeSeqSlot.load() == owner.targetSeqSlot
                                                         || lane->recSeqSlot.load() == owner.targetSeqSlot));
            if (slotActive || !isPlay)
            {
                rel = std::fmod(juce::jmax(0.0, pos), loopLen);
                showHead = true;
            }
        }
        else if (pos >= static_cast<double>(clip.startBeat) && pos < static_cast<double>(clip.endBeat()))
        {
            rel = pos - static_cast<double>(clip.startBeat);
            showHead = true;
        }
        if (showHead)
        {
            const float px = static_cast<float>(Grid::keyWidth) + static_cast<float>(rel) * owner.grid.pixelsPerBeat
                             - static_cast<float>(scrollX);
            g.setColour(isPlay ? owner.accentColour : owner.accentColour.withAlpha(0.65f));
            g.fillRect(px - 1.0f, 0.0f, 2.0f, static_cast<float>(h));
        }

        g.restoreState();
    }

    // Left key-column gutter label.
    g.setColour(owner.panelColour);
    g.fillRect(0, 1, Grid::keyWidth - 1, h - 1);
    g.setColour(owner.lineColour.brighter(0.25f));
    g.drawVerticalLine(Grid::keyWidth - 1, 0.0f, static_cast<float>(h));
    g.setColour(owner.dimColour);
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.drawText("VEL", 4, 2, Grid::keyWidth - 10, 16, juce::Justification::centredRight, false);
    g.setFont(juce::Font(juce::FontOptions(8.5f)));
    g.drawText("127", 4, 18, Grid::keyWidth - 10, 12, juce::Justification::centredRight, false);
    g.drawText("1", 4, h - 14, Grid::keyWidth - 10, 12, juce::Justification::centredRight, false);
}

void PianoRollView::VelocityLane::applyVelocityAt(juce::Point<int> pt, bool pushUndo)
{
    if (pt.x < Grid::keyWidth)
        return;

    Clip clip;
    if (owner.findClipCopy(clip) == nullptr)
        return;

    const int h = getHeight();
    const float maxBarH = static_cast<float>(juce::jmax(8, h - 10));
    const float frac = juce::jlimit(0.0f, 1.0f, static_cast<float>((h - 3) - pt.y) / maxBarH);
    const int newVel = juce::jlimit(1, 127, static_cast<int>(std::lround(frac * 127.0f)));
    const int scrollX = owner.viewport.getViewPositionX();

    int hitId = -1;
    float bestDist = 14.0f;
    for (const auto& mn : clip.midiNotes)
    {
        const float barX = static_cast<float>(Grid::keyWidth) + static_cast<float>(mn.startBeat) * owner.grid.pixelsPerBeat - static_cast<float>(scrollX) + 3.5f;
        const float d = std::abs(static_cast<float>(pt.x) - barX);
        if (d < bestDist)
        {
            bestDist = d;
            hitId = mn.id;
        }
    }

    if (hitId < 0)
        return;

    if (pushUndo && !pushedUndoThisDrag)
    {
        owner.engine.pushUndoSnapshot();
        pushedUndoThisDrag = true;
    }

    owner.grid.selectedNoteId = hitId;
    if (owner.grid.selectedNoteIds.count(hitId) == 0)
    {
        owner.grid.selectedNoteIds.clear();
        owner.grid.selectedNoteIds.insert(hitId);
    }
    owner.grid.defaultVelocity = newVel;
    owner.velSlider.setValue(static_cast<double>(newVel), juce::dontSendNotification);
    owner.modifyTargetClip([hitId, newVel](Clip& c)
    {
        for (auto& mn : c.midiNotes)
        {
            if (mn.id == hitId)
            {
                mn.velocity = newVel;
                break;
            }
        }
    });
    owner.grid.repaint();
    repaint();
}

void PianoRollView::VelocityLane::mouseDown(const juce::MouseEvent& event)
{
    pushedUndoThisDrag = false;
    applyVelocityAt(event.getPosition(), true);
}

void PianoRollView::VelocityLane::mouseDrag(const juce::MouseEvent& event)
{
    applyVelocityAt(event.getPosition(), true);
}

void PianoRollView::VelocityLane::mouseUp(const juce::MouseEvent&)
{
    pushedUndoThisDrag = false;
}
} // namespace studio
