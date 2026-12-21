#include "PianoRollView.h"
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

void PianoRollView::Grid::deleteSelectedNote()
{
    if (selectedNoteId < 0)
        return;
    const int toDelete = selectedNoteId;
    selectedNoteId = -1;
    owner.engine.pushUndoSnapshot();
    owner.modifyTargetClip([toDelete](Clip& c)
    {
        c.midiNotes.erase(
            std::remove_if(c.midiNotes.begin(), c.midiNotes.end(),
                           [toDelete](const MidiNote& mn) { return mn.id == toDelete; }),
            c.midiNotes.end());
    });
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
        const bool isBar = std::abs(std::fmod(b, static_cast<double>(beatsPerBar))) < 1.0e-5;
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
        const bool isBar = std::abs(std::fmod(b, static_cast<double>(beatsPerBar))) < 1.0e-5;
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

    // Playhead column band matching TrackerGrid active line highlight.
    if (hasClip && owner.engine.isPlaying())
    {
        const double pos = owner.engine.getPositionBeats();
        if (pos >= static_cast<double>(clip.startBeat) && pos < static_cast<double>(clip.endBeat()))
        {
            const double rel = pos - static_cast<double>(clip.startBeat);
            const int px = xForBeat(rel);
            const int bandW = juce::jmax(10, static_cast<int>(step * pixelsPerBeat));
            g.setColour(owner.accentColour.withAlpha(0.13f));
            g.fillRect(px, 0, bandW, getHeight());
            g.setColour(owner.accentColour);
            g.drawVerticalLine(px, 0.0f, static_cast<float>(getHeight()));
        }
    }

    // Notes drawn as TrackerGrid-style rounded pill cells: "C-4 64" (note + hex velocity).
    if (hasClip)
    {
        for (const auto& mn : clip.midiNotes)
        {
            const auto r = rectForNote(mn);
            const bool selected = (mn.id == selectedNoteId);
            const float fillAlpha = selected ? 0.34f : (0.14f + 0.16f * (static_cast<float>(mn.velocity) / 127.0f));

            g.setColour(owner.accentColour.withAlpha(fillAlpha));
            g.fillRoundedRectangle(r, 3.0f);

            g.setColour(selected ? owner.textColour : owner.accentColour.withAlpha(0.90f));
            g.drawRoundedRectangle(r.reduced(0.5f), 3.0f, selected ? 1.5f : 1.0f);

            if (r.getWidth() >= 22.0f)
            {
                const int oct = (mn.note / 12) - 1;
                juce::String nStr = juce::String(kNoteNames[mn.note % 12]);
                if (nStr.length() == 1) nStr += "-";
                nStr += juce::String(oct);
                if (r.getWidth() >= 48.0f)
                    nStr += " " + juce::String::toHexString(mn.velocity).toUpperCase().paddedLeft('0', 2);

                g.setColour(selected ? owner.textColour : owner.accentColour);
                g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
                g.drawText(nStr, r.reduced(4.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, false);
            }
        }
    }

    // Dark Tracker-styled note column strip on the left.
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    for (int note = lowestNote; note <= highestNote; ++note)
    {
        const int y = yForNote(note);
        const bool black = isBlackKey(note);
        const bool isC = ((note % 12) + 12) % 12 == 0;
        const bool isSelectedRow = (note == selectedNotePitch);

        g.setColour(isSelectedRow ? owner.accentColour.withAlpha(0.22f)
                                  : (black ? owner.bgColour.darker(0.15f) : owner.panelColour));
        g.fillRect(0, y, keyWidth - 1, rowHeight);

        g.setColour(owner.lineColour.withAlpha(isC ? 0.85f : 0.38f));
        g.drawHorizontalLine(y + rowHeight - 1, 0.0f, static_cast<float>(keyWidth));

        if (isC || isSelectedRow)
        {
            const int oct = (note / 12) - 1;
            juce::String lbl = juce::String(kNoteNames[note % 12]);
            if (lbl.length() == 1) lbl += "-";
            lbl += juce::String(oct);
            g.setColour(isC ? owner.accentColour : owner.textColour);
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
            default: break;
        }
    });
}

void PianoRollView::Grid::mouseDown(const juce::MouseEvent& event)
{
    grabKeyboardFocus();
    dragMode = DragMode::none;

    if (event.x < keyWidth)
        return;

    Clip clip;
    if (owner.findClipCopy(clip) == nullptr)
        return;

    bool onEdge = false;
    const int hitId = findNoteAt(event.getPosition(), onEdge);

    if (event.mods.isPopupMenu())
    {
        if (hitId >= 0)
            selectedNoteId = hitId;
        showNoteMenu(hitId, beatAtX(event.x));
        return;
    }

    if (hitId >= 0)
    {
        selectedNoteId = hitId;
        if (event.mods.isShiftDown())
        {
            splitNote(hitId, beatAtX(event.x));
            return;
        }
        for (const auto& mn : clip.midiNotes)
        {
            if (mn.id == hitId)
            {
                dragOriginal = mn;
                dragGrabBeatOffset = beatAtX(event.x) - mn.startBeat;
                dragGrabNoteOffset = noteAtY(event.y) - mn.note;
                owner.velSlider.setValue(mn.velocity, juce::dontSendNotification);
                break;
            }
        }
        owner.engine.pushUndoSnapshot();
        dragMode = onEdge ? DragMode::resize : DragMode::move;
        repaint();
        return;
    }

    // Add a new note snapped to the grid.
    const double start = snapBeat(beatAtX(event.x));
    if (start >= static_cast<double>(clip.lengthBeats))
        return;

    const int note = noteAtY(event.y);
    const double len = juce::jmin(defaultLength, static_cast<double>(clip.lengthBeats) - start);
    if (len <= 0.0)
        return;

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
    selectedNoteId = createdId;
    repaint();
}

void PianoRollView::Grid::mouseDrag(const juce::MouseEvent& event)
{
    if (dragMode == DragMode::none || selectedNoteId < 0)
        return;

    const int id = selectedNoteId;
    if (dragMode == DragMode::move)
    {
        const double rawStart = beatAtX(event.x) - dragGrabBeatOffset;
        const double newStart = snapBeat(rawStart);
        const int newNote = juce::jlimit(lowestNote, highestNote, noteAtY(event.y) - dragGrabNoteOffset);
        owner.modifyTargetClip([id, newStart, newNote](Clip& c)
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

void PianoRollView::Grid::mouseUp(const juce::MouseEvent&)
{
    dragMode = DragMode::none;
}

void PianoRollView::Grid::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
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
    if (key == juce::KeyPress('x', juce::ModifierKeys::commandModifier, 0))
    {
        cutSelectedNote();
        return true;
    }
    if (key == juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0))
    {
        copySelectedNote();
        return true;
    }
    if (key == juce::KeyPress('v', juce::ModifierKeys::commandModifier, 0))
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
    if (!key.getModifiers().isAnyModifierKeyDown() && (ch == 's' || ch == 'S'))
    {
        splitNote(selectedNoteId, -1.0);
        return true;
    }
    if (ch == '+' || ch == '=' || code == juce::KeyPress::rightKey)
    {
        resizeSelectedNoteBy(step);
        return true;
    }
    if (ch == '-' || code == juce::KeyPress::leftKey)
    {
        resizeSelectedNoteBy(-step);
        return true;
    }
    return false;
}

// ---- PianoRollView -------------------------------------------------------------------------------

PianoRollView::PianoRollView(StudioEngine& engineIn)
    : engine(engineIn), grid(*this)
{
    titleLabel.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    titleLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(titleLabel);

    instBtn.setTooltip("Select, open, or remove VST3 instrument for this lane");
    instBtn.onClick = [this] { showInstrumentMenu(); };
    addAndMakeVisible(instBtn);

    snapLabel.setText("SNAP", juce::dontSendNotification);
    snapLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    addAndMakeVisible(snapLabel);

    snapBox.addItem("1/4", 1);
    snapBox.addItem("1/8", 2);
    snapBox.addItem("1/16", 3);
    snapBox.addItem("1/32", 4);
    snapBox.addItem("Off", 5);
    snapBox.setSelectedId(3, juce::dontSendNotification);
    snapBox.onChange = [this]
    {
        switch (snapBox.getSelectedId())
        {
            case 1: grid.snapBeats = 1.0;     grid.defaultLength = 1.0;   break;
            case 2: grid.snapBeats = 0.5;     grid.defaultLength = 0.5;   break;
            case 3: grid.snapBeats = 0.25;    grid.defaultLength = 0.5;   break;
            case 4: grid.snapBeats = 0.125;   grid.defaultLength = 0.25;  break;
            default: grid.snapBeats = 0.0;    grid.defaultLength = 0.25;  break;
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
        if (grid.selectedNoteId >= 0)
        {
            const int id = grid.selectedNoteId;
            modifyTargetClip([id, v](Clip& c)
            {
                for (auto& mn : c.midiNotes)
                {
                    if (mn.id == id)
                    {
                        mn.velocity = v;
                        break;
                    }
                }
            });
            grid.repaint();
        }
    };
    addAndMakeVisible(velSlider);

    splitBtn.setTooltip("Split selected note in half (S or Shift+Click)");
    splitBtn.onClick = [this] { grid.splitNote(grid.selectedNoteId, -1.0); };
    addAndMakeVisible(splitBtn);

    extendBtn.setTooltip("Extend selected note by snap step (+ or Right)");
    extendBtn.onClick = [this] { grid.resizeSelectedNoteBy(grid.snapBeats > 0.0 ? grid.snapBeats : 0.25); };
    addAndMakeVisible(extendBtn);

    shortenBtn.setTooltip("Shorten selected note by snap step (- or Left)");
    shortenBtn.onClick = [this] { grid.resizeSelectedNoteBy(-(grid.snapBeats > 0.0 ? grid.snapBeats : 0.25)); };
    addAndMakeVisible(shortenBtn);

    cutBtn.setTooltip("Cut selected note (Ctrl+X)");
    cutBtn.onClick = [this] { grid.cutSelectedNote(); };
    addAndMakeVisible(cutBtn);

    clearBtn.onClick = [this]
    {
        engine.pushUndoSnapshot();
        grid.selectedNoteId = -1;
        modifyTargetClip([](Clip& c) { c.midiNotes.clear(); });
        grid.repaint();
    };
    addAndMakeVisible(clearBtn);

    closeBtn.onClick = [this]
    {
        if (onClose)
            onClose();
    };
    addAndMakeVisible(closeBtn);

    viewport.setViewedComponent(&grid, false);
    viewport.setScrollBarsShown(true, true);
    addAndMakeVisible(viewport);

    setThemeColours(bgColour, panelColour, raisedColour, accentColour, textColour, dimColour, lineColour);
    startTimerHz(20);
}

PianoRollView::~PianoRollView()
{
    stopTimer();
}

void PianoRollView::setTargetClip(int laneIndex, int clipId)
{
    targetLane = laneIndex;
    targetClipId = clipId;
    grid.selectedNoteId = -1;
    refreshHeader();
    grid.refreshSize();

    // Scroll vertically so middle C (C4 / note 60) sits near the center.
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

    for (auto* b : { &instBtn, &splitBtn, &extendBtn, &shortenBtn, &cutBtn, &clearBtn, &closeBtn })
    {
        b->setColour(juce::TextButton::buttonColourId, raisedColour);
        b->setColour(juce::TextButton::textColourOffId, textColour);
    }

    instBtn.setColour(juce::TextButton::textColourOffId, accentColour);
    repaint();
    grid.repaint();
}

void PianoRollView::refreshHeader()
{
    auto* lane = engine.getLane(targetLane);
    Clip clip;
    if (lane == nullptr || findClipCopy(clip) == nullptr)
    {
        titleLabel.setText("PIANO ROLL  |  No clip selected", juce::dontSendNotification);
        return;
    }

    const char* kind = lane->type == LaneType::vst ? "VST" : "MIDI";
    const int bar = (clip.startBeat / beatsPerBar) + 1;
    titleLabel.setText(juce::String(kind) + " PIANO ROLL  |  " + lane->name
                       + "  |  Bar " + juce::String(bar)
                       + "  (" + juce::String(clip.lengthBeats) + " beats)",
                       juce::dontSendNotification);
    if (lane->fxRack.getNumSlots() > 0)
        instBtn.setButtonText("INST: " + lane->fxRack.getPluginName(0));
    else
        instBtn.setButtonText("INST: SELECT VST...");
}

void PianoRollView::showInstrumentMenu()
{
    auto* lane = engine.getLane(targetLane);
    if (lane == nullptr)
        return;

    const bool hasPlugin = lane->fxRack.getNumSlots() > 0;
    const auto types = engine.getKnownPlugins().getTypes();

    juce::PopupMenu menu;
    menu.addItem(1, "Open Instrument Editor", hasPlugin);
    menu.addItem(2, "Remove Instrument", hasPlugin);
    menu.addSeparator();
    menu.addItem(3, "Browse .vst3 file...");
    menu.addSeparator();

    if (types.isEmpty())
    {
        menu.addItem(99, "(No VST3 scanned - open Preferences -> PLUGINS)", false);
    }
    else
    {
        bool addedAnyInst = false;
        for (int i = 0; i < types.size(); ++i)
        {
            if (types[i].isInstrument)
            {
                menu.addItem(100 + i, types[i].name);
                addedAnyInst = true;
            }
        }
        if (addedAnyInst)
            menu.addSeparator();
        for (int i = 0; i < types.size(); ++i)
        {
            if (!types[i].isInstrument)
                menu.addItem(100 + i, types[i].name + " (FX)");
        }
    }

    juce::Component::SafePointer<PianoRollView> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(instBtn),
                       [safe, types](int result)
    {
        if (safe == nullptr || result == 0)
            return;
        auto* l = safe->engine.getLane(safe->targetLane);
        if (l == nullptr)
            return;

        if (result == 1)
        {
            l->fxRack.openEditor(0);
            return;
        }
        if (result == 2)
        {
            l->fxRack.removePlugin(0);
            safe->refreshHeader();
            return;
        }
        if (result == 3)
        {
            safe->vstChooser = std::make_unique<juce::FileChooser>(
                "Select VST3 Instrument", juce::File(), "*.vst3");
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
            return;
        }
        if (result >= 100)
        {
            const int idx = result - 100;
            if (idx >= 0 && idx < types.size())
            {
                if (l->fxRack.getNumSlots() > 0)
                    l->fxRack.removePlugin(0);
                juce::String err;
                if (safe->engine.addLaneEffect(safe->targetLane, types[idx], err))
                    l->fxRack.openEditor(0);
                safe->refreshHeader();
            }
        }
    });
}

const Clip* PianoRollView::findClipCopy(Clip& outClip) const
{
    auto* lane = engine.getLane(targetLane);
    if (lane == nullptr)
        return nullptr;
    for (const auto& c : *lane->getClips())
    {
        if (c.id == targetClipId)
        {
            outClip = c;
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

    ClipList copy = *lane->getClips();
    bool changed = false;
    for (auto& c : copy)
    {
        if (c.id == targetClipId)
        {
            fn(c);
            changed = true;
            break;
        }
    }
    if (changed)
    {
        lane->setClips(std::move(copy));
        if (onNotesChanged)
            onNotesChanged();
    }
}

void PianoRollView::timerCallback()
{
    if (isVisible() && engine.isPlaying())
        grid.repaint();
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
    closeBtn.setBounds(bar.removeFromRight(26));
    bar.removeFromRight(6);
    clearBtn.setBounds(bar.removeFromRight(54));
    bar.removeFromRight(4);
    cutBtn.setBounds(bar.removeFromRight(40));
    bar.removeFromRight(4);
    shortenBtn.setBounds(bar.removeFromRight(40));
    bar.removeFromRight(4);
    extendBtn.setBounds(bar.removeFromRight(40));
    bar.removeFromRight(4);
    splitBtn.setBounds(bar.removeFromRight(48));
    bar.removeFromRight(10);
    velSlider.setBounds(bar.removeFromRight(120));
    bar.removeFromRight(4);
    velLabel.setBounds(bar.removeFromRight(26));
    bar.removeFromRight(12);
    snapBox.setBounds(bar.removeFromRight(66));
    bar.removeFromRight(4);
    snapLabel.setBounds(bar.removeFromRight(36));
    bar.removeFromRight(10);
    instBtn.setBounds(bar.removeFromRight(175));
    bar.removeFromRight(8);
    titleLabel.setBounds(bar);

    viewport.setBounds(getLocalBounds().withTrimmedTop(30));
    grid.refreshSize();
}
} // namespace studio
