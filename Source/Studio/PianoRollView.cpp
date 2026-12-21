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

    // Horizontal pitch rows.
    for (int note = lowestNote; note <= highestNote; ++note)
    {
        const int y = yForNote(note);
        const bool black = isBlackKey(note);
        const bool isC = ((note % 12) + 12) % 12 == 0;

        if (black)
        {
            g.setColour(owner.panelColour.darker(0.18f));
            g.fillRect(keyWidth, y, getWidth() - keyWidth, rowHeight);
        }
        g.setColour(isC ? owner.lineColour.brighter(0.25f) : owner.lineColour.withAlpha(0.55f));
        g.drawHorizontalLine(y + rowHeight - 1, static_cast<float>(keyWidth), static_cast<float>(getWidth()));
    }

    // Vertical grid lines (snap, beat, bar).
    const double step = snapBeats > 0.0 ? snapBeats : 1.0;
    for (double b = 0.0; b <= static_cast<double>(lengthBeats) + 1.0e-6; b += step)
    {
        const int x = xForBeat(b);
        const bool isBar = std::abs(std::fmod(b, static_cast<double>(beatsPerBar))) < 1.0e-5;
        const bool isBeat = std::abs(std::fmod(b, 1.0)) < 1.0e-5;

        if (isBar)
            g.setColour(owner.lineColour.brighter(0.45f));
        else if (isBeat)
            g.setColour(owner.lineColour.brighter(0.12f));
        else
            g.setColour(owner.lineColour.withAlpha(0.45f));

        g.drawVerticalLine(x, 0.0f, static_cast<float>(getHeight()));
    }

    // Shade beyond clip end.
    if (gridRight < getWidth())
    {
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRect(gridRight, 0, getWidth() - gridRight, getHeight());
    }

    // Notes.
    if (hasClip)
    {
        for (const auto& mn : clip.midiNotes)
        {
            const auto r = rectForNote(mn);
            const bool selected = (mn.id == selectedNoteId);
            const float velAlpha = 0.45f + 0.55f * (static_cast<float>(mn.velocity) / 127.0f);

            g.setColour(owner.accentColour.withAlpha(velAlpha));
            g.fillRoundedRectangle(r, 2.0f);

            g.setColour(selected ? owner.textColour : owner.accentColour.darker(0.55f));
            g.drawRoundedRectangle(r.reduced(0.5f), 2.0f, selected ? 1.5f : 1.0f);

            if (r.getWidth() >= 24.0f)
            {
                g.setColour(juce::Colours::black.withAlpha(0.75f));
                g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
                const int oct = (mn.note / 12) - 1;
                const juce::String name = juce::String(kNoteNames[mn.note % 12]) + juce::String(oct);
                g.drawText(name, r.reduced(3.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, false);
            }
        }
    }

    // Playhead relative to this clip.
    if (hasClip && owner.engine.isPlaying())
    {
        const double pos = owner.engine.getPositionBeats();
        if (pos >= static_cast<double>(clip.startBeat) && pos < static_cast<double>(clip.endBeat()))
        {
            const int px = xForBeat(pos - static_cast<double>(clip.startBeat));
            g.setColour(owner.accentColour);
            g.drawVerticalLine(px, 0.0f, static_cast<float>(getHeight()));
        }
    }

    // Piano keyboard strip on the left.
    g.setFont(juce::Font(juce::FontOptions(9.0f)));
    for (int note = lowestNote; note <= highestNote; ++note)
    {
        const int y = yForNote(note);
        const bool black = isBlackKey(note);
        const bool isC = ((note % 12) + 12) % 12 == 0;

        g.setColour(black ? juce::Colour(0xff23262e) : juce::Colour(0xffdfe4ec));
        g.fillRect(0, y, keyWidth - 1, rowHeight - 1);

        if (isC)
        {
            const int oct = (note / 12) - 1;
            g.setColour(juce::Colours::black.withAlpha(0.75f));
            g.drawText("C" + juce::String(oct), 4, y, keyWidth - 8, rowHeight,
                       juce::Justification::centredRight, false);
        }
    }
    g.setColour(owner.lineColour.brighter(0.25f));
    g.drawVerticalLine(keyWidth - 1, 0.0f, static_cast<float>(getHeight()));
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
        {
            selectedNoteId = hitId;
            deleteSelectedNote();
        }
        return;
    }

    if (hitId >= 0)
    {
        selectedNoteId = hitId;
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

bool PianoRollView::Grid::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        deleteSelectedNote();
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

    clearBtn.onClick = [this]
    {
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

    for (auto* b : { &clearBtn, &closeBtn })
    {
        b->setColour(juce::TextButton::buttonColourId, raisedColour);
        b->setColour(juce::TextButton::textColourOffId, textColour);
    }

    repaint();
    grid.repaint();
}

void PianoRollView::refreshHeader()
{
    auto* lane = engine.getLane(targetLane);
    Clip clip;
    if (lane == nullptr || findClipCopy(clip) == nullptr)
    {
        titleLabel.setText("PIANO ROLL  ·  No clip selected", juce::dontSendNotification);
        return;
    }

    const char* kind = lane->type == LaneType::vst ? "VST" : "MIDI";
    const int bar = (clip.startBeat / beatsPerBar) + 1;
    titleLabel.setText(juce::String(kind) + " PIANO ROLL  ·  " + lane->name
                       + "  ·  Bar " + juce::String(bar)
                       + "  (" + juce::String(clip.lengthBeats) + " beats)",
                       juce::dontSendNotification);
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
    clearBtn.setBounds(bar.removeFromRight(58));
    bar.removeFromRight(12);
    velSlider.setBounds(bar.removeFromRight(120));
    bar.removeFromRight(4);
    velLabel.setBounds(bar.removeFromRight(26));
    bar.removeFromRight(12);
    snapBox.setBounds(bar.removeFromRight(66));
    bar.removeFromRight(4);
    snapLabel.setBounds(bar.removeFromRight(36));
    bar.removeFromRight(8);
    titleLabel.setBounds(bar);

    viewport.setBounds(getLocalBounds().withTrimmedTop(30));
    grid.refreshSize();
}
} // namespace studio
