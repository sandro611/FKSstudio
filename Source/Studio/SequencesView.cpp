#include "SequencesView.h"

#include <cmath>

namespace studio
{
namespace
{
std::vector<MidiNote> mergeSeqMidiNotes(const std::vector<MidiNote>& dst,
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

int mergeSeqTrackerPatterns(FrankensteinAudioProcessor& proc, int dstPattern, int srcPattern)
{
    if (dstPattern == srcPattern)
        return dstPattern;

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
                continue;
            if (dstCell.note < 0)
            {
                proc.setCell(outPattern, ch, line, srcCell);
            }
            else
            {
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
const char* noteNameForOffset(int midiNote)
{
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[static_cast<size_t>(midiNote % 12)];
}

juce::String formatMidiNoteName(int midiNote)
{
    const int oct = (midiNote / 12) - 1;
    return juce::String(noteNameForOffset(midiNote)) + juce::String(oct);
}

juce::String formatBars(double beats)
{
    const int bars = juce::jmax(1, static_cast<int>(std::round(beats / static_cast<double>(beatsPerBar))));
    return juce::String(bars) + "B";
}

int quantBoxIdForBeats(double beats)
{
    if (beats <= 0.0) return 1;
    if (beats < 1.5)  return 2; // 1 Beat
    if (beats < 3.0)  return 3; // 1/2 Bar
    if (beats < 6.0)  return 4; // 1 Bar
    if (beats < 12.0) return 5; // 2 Bars
    return 6;                   // 4 Bars
}

double beatsForQuantBoxId(int id)
{
    switch (id)
    {
        case 1: return 0.0;
        case 2: return 1.0;
        case 3: return 2.0;
        case 4: return 4.0;
        case 5: return 8.0;
        case 6: return 16.0;
        default: return 4.0;
    }
}
} // namespace

//  ---- Inline bottom editor for the currently selected sequence slot ----------------------------
class SequencesView::InlineEditor final : public juce::Component
{
public:
    explicit InlineEditor(SequencesView& ownerRef) : owner(ownerRef)
    {
        titleLabel.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        addAndMakeVisible(titleLabel);

        lengthBox.addItem("1 Bar (4 beats)", 1);
        lengthBox.addItem("2 Bars (8 beats)", 2);
        lengthBox.addItem("4 Bars (16 beats)", 4);
        lengthBox.addItem("8 Bars (32 beats)", 8);
        lengthBox.addItem("16 Bars (64 beats)", 16);
        lengthBox.setSelectedId(4, juce::dontSendNotification);
        lengthBox.onChange = [this] { applyLengthChange(); };
        addAndMakeVisible(lengthBox);

        patternBox.setTooltip("Tracker pattern");
        for (int p = 0; p < FrankensteinAudioProcessor::patternCount; ++p)
            patternBox.addItem("PAT " + juce::String(p).paddedLeft('0', 2), p + 1);
        patternBox.onChange = [this] { applyPatternChange(); };
        addChildComponent(patternBox);

        octDownBtn.setTooltip("Octave down");
        octUpBtn.setTooltip("Octave up");
        octDownBtn.onClick = [this] { baseNote = juce::jmax(12, baseNote - 12); repaint(); };
        octUpBtn.onClick = [this] { baseNote = juce::jmin(96, baseNote + 12); repaint(); };
        addChildComponent(octDownBtn);
        addChildComponent(octUpBtn);

        fullRollBtn.setTooltip("Full Piano Roll");
        fullRollBtn.onClick = [this]
        {
            if (owner.hasSelection)
                owner.openFullPianoRoll(owner.selectedLane, owner.selectedSlot);
        };
        addChildComponent(fullRollBtn);

        loadAudioBtn.onClick = [this]
        {
            if (owner.hasSelection)
                owner.openAudioChooser(owner.selectedLane, owner.selectedSlot);
        };
        addChildComponent(loadAudioBtn);

        syncBtn.setClickingTogglesState(true);
        syncBtn.onClick = [this] { applyAudioProps(); };
        addChildComponent(syncBtn);

        revBtn.setClickingTogglesState(true);
        revBtn.onClick = [this] { applyAudioProps(); };
        addChildComponent(revBtn);

        gainSlider.setRange(0.0, 2.0, 0.01);
        gainSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        gainSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 18);
        gainSlider.onValueChange = [this] { applyAudioProps(); };
        addChildComponent(gainSlider);

        playSlotBtn.onClick = [this]
        {
            if (owner.hasSelection)
            {
                owner.engine.triggerSequence(owner.selectedLane, owner.selectedSlot);
                refreshFromSelection();
                owner.repaint();
            }
        };
        addAndMakeVisible(playSlotBtn);

        recSlotBtn.setTooltip("Record sequence");
        recSlotBtn.onClick = [this]
        {
            if (owner.hasSelection)
            {
                owner.engine.toggleSequenceRecord(owner.selectedLane, owner.selectedSlot);
                refreshFromSelection();
                owner.repaint();
            }
        };
        addAndMakeVisible(recSlotBtn);

        clearSlotBtn.setTooltip("Clear sequence (Del)");
        clearSlotBtn.onClick = [this] { owner.clearSelectedSlot(); };
        addAndMakeVisible(clearSlotBtn);
    }

    void refreshFromSelection()
    {
        if (!owner.hasSelection)
        {
            titleLabel.setText("Select or double-click any sequence cell above to edit", juce::dontSendNotification);
            patternBox.setVisible(false);
            octDownBtn.setVisible(false);
            octUpBtn.setVisible(false);
            fullRollBtn.setVisible(false);
            loadAudioBtn.setVisible(false);
            syncBtn.setVisible(false);
            revBtn.setVisible(false);
            gainSlider.setVisible(false);
            playSlotBtn.setEnabled(false);
            recSlotBtn.setEnabled(false);
            clearSlotBtn.setEnabled(false);
            lengthBox.setEnabled(false);
            repaint();
            return;
        }

        auto* lane = owner.engine.getLane(owner.selectedLane);
        if (lane == nullptr)
            return;

        const auto slot = lane->getSequenceSlot(owner.selectedSlot);
        const bool isActive = (lane->activeSeqSlot.load() == owner.selectedSlot);
        const int pending = lane->pendingSeqSlot.load();
        const bool hasSlot = (slot != nullptr && (slot->hasContent || !slot->midiNotes.empty() || slot->audioData != nullptr));

        juce::String title = lane->name + "  /  " + owner.engine.getSceneName(owner.selectedSlot);
        if (hasSlot)
            title += "  -  " + (slot->name.isNotEmpty() ? slot->name : juce::String("Cell"));
        else
            title += "  (Empty)";
        titleLabel.setText(title, juce::dontSendNotification);

        const bool canRec = (lane->type != LaneType::tracker);
        const bool isRecSlot = owner.engine.isSequenceRecording(owner.selectedLane, owner.selectedSlot);
        recSlotBtn.setEnabled(canRec);
        recSlotBtn.setButtonText(isRecSlot ? "STOP REC" : "REC SLOT");
        recSlotBtn.setColour(juce::TextButton::buttonColourId,
                             isRecSlot ? juce::Colour(0xffc93b3b) : owner.panelRaised);
        recSlotBtn.setColour(juce::TextButton::textColourOffId,
                             isRecSlot ? juce::Colours::white : owner.textColour);

        playSlotBtn.setEnabled(hasSlot);
        if (pending == owner.selectedSlot)
            playSlotBtn.setButtonText("QUEUED >");
        else if (isActive && pending == -1)
            playSlotBtn.setButtonText("QUEUED []");
        else
            playSlotBtn.setButtonText(isActive ? "STOP SLOT" : "PLAY SLOT");

        clearSlotBtn.setEnabled(hasSlot);
        lengthBox.setEnabled(true);

        if (hasSlot)
        {
            const int bars = juce::jlimit(1, 16, static_cast<int>(std::round(slot->lengthBeats / owner.engine.getBeatsPerBar())));
            if (bars <= 1) lengthBox.setSelectedId(1, juce::dontSendNotification);
            else if (bars <= 2) lengthBox.setSelectedId(2, juce::dontSendNotification);
            else if (bars <= 4) lengthBox.setSelectedId(4, juce::dontSendNotification);
            else if (bars <= 8) lengthBox.setSelectedId(8, juce::dontSendNotification);
            else lengthBox.setSelectedId(16, juce::dontSendNotification);
        }

        const bool isTracker = (lane->type == LaneType::tracker);
        const bool isAudio   = (lane->type == LaneType::audio);
        const bool isMidi    = (lane->type == LaneType::midi || lane->type == LaneType::vst);

        patternBox.setVisible(isTracker);
        octDownBtn.setVisible(isMidi);
        octUpBtn.setVisible(isMidi);
        fullRollBtn.setVisible(isMidi);
        loadAudioBtn.setVisible(isAudio);
        syncBtn.setVisible(isAudio);
        revBtn.setVisible(isAudio);
        gainSlider.setVisible(isAudio);

        if (isTracker && hasSlot)
            patternBox.setSelectedId(juce::jlimit(1, FrankensteinAudioProcessor::patternCount, slot->pattern + 1),
                                     juce::dontSendNotification);
        if (isAudio && hasSlot)
        {
            syncBtn.setToggleState(slot->syncToTempo, juce::dontSendNotification);
            revBtn.setToggleState(slot->reverse, juce::dontSendNotification);
            gainSlider.setValue(slot->gain, juce::dontSendNotification);
        }

        resized();
        repaint();
    }

    void applyTheme()
    {
        titleLabel.setColour(juce::Label::textColourId, owner.textColour);
        for (auto* b : std::initializer_list<juce::TextButton*> {
                 &playSlotBtn, &clearSlotBtn, &octDownBtn, &octUpBtn, &fullRollBtn, &loadAudioBtn, &syncBtn, &revBtn })
        {
            b->setColour(juce::TextButton::buttonColourId, owner.panelRaised);
            b->setColour(juce::TextButton::buttonOnColourId, owner.accent.darker(0.4f));
            b->setColour(juce::TextButton::textColourOffId, owner.textColour);
            b->setColour(juce::TextButton::textColourOnId, owner.accent);
        }
        for (auto* c : std::initializer_list<juce::ComboBox*> { &lengthBox, &patternBox })
        {
            c->setColour(juce::ComboBox::backgroundColourId, owner.panelRaised);
            c->setColour(juce::ComboBox::textColourId, owner.textColour);
            c->setColour(juce::ComboBox::outlineColourId, owner.lineColour);
            c->setColour(juce::ComboBox::arrowColourId, owner.accent);
        }
        gainSlider.setColour(juce::Slider::trackColourId, owner.accent);
        gainSlider.setColour(juce::Slider::thumbColourId, owner.textColour);
        gainSlider.setColour(juce::Slider::textBoxTextColourId, owner.textColour);
        gainSlider.setColour(juce::Slider::textBoxBackgroundColourId, owner.panelRaised);
        gainSlider.setColour(juce::Slider::textBoxOutlineColourId, owner.lineColour);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(owner.panel);
        g.setColour(owner.lineColour);
        g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));

        if (!owner.hasSelection)
            return;
        auto* lane = owner.engine.getLane(owner.selectedLane);
        if (lane == nullptr)
            return;

        const auto body = getLocalBounds().withTrimmedTop(36).reduced(10, 6);
        const auto slot = lane->getSequenceSlot(owner.selectedSlot);

        if (lane->type == LaneType::midi || lane->type == LaneType::vst)
        {
            paintMidiGrid(g, body, slot.get(), owner.laneAccentColour(owner.selectedLane, lane->type));
        }
        else if (lane->type == LaneType::audio)
        {
            paintAudioPreview(g, body, slot.get(), owner.laneAccentColour(owner.selectedLane, lane->type));
        }
        else
        {
            g.setColour(owner.panelRaised);
            g.fillRoundedRectangle(body.toFloat(), 4.0f);
            g.setColour(owner.lineColour);
            g.drawRoundedRectangle(body.toFloat(), 4.0f, 1.0f);
            g.setColour(owner.dimText);
            g.setFont(juce::FontOptions(12.0f));
            const int pat = (slot != nullptr) ? slot->pattern : 0;
            g.drawText("Tracker Pattern PAT " + juce::String(pat).paddedLeft('0', 2)
                       + " loops through this lane's tracker engine and FX chain when launched.",
                       body, juce::Justification::centred, false);
        }
    }

    void resized() override
    {
        auto top = getLocalBounds().removeFromTop(34).reduced(10, 5);
        titleLabel.setBounds(top.removeFromLeft(340));
        clearSlotBtn.setBounds(top.removeFromRight(76));
        top.removeFromRight(6);
        playSlotBtn.setBounds(top.removeFromRight(88));
        top.removeFromRight(6);
        recSlotBtn.setBounds(top.removeFromRight(78));
        top.removeFromRight(8);
        lengthBox.setBounds(top.removeFromRight(130));
        top.removeFromRight(8);

        if (patternBox.isVisible())
            patternBox.setBounds(top.removeFromRight(92));
        if (octUpBtn.isVisible())
        {
            fullRollBtn.setBounds(top.removeFromRight(84));
            top.removeFromRight(4);
            octUpBtn.setBounds(top.removeFromRight(42));
            top.removeFromRight(4);
            octDownBtn.setBounds(top.removeFromRight(42));
        }
        if (loadAudioBtn.isVisible())
        {
            gainSlider.setBounds(top.removeFromRight(130));
            top.removeFromRight(6);
            revBtn.setBounds(top.removeFromRight(44));
            top.removeFromRight(4);
            syncBtn.setBounds(top.removeFromRight(52));
            top.removeFromRight(6);
            loadAudioBtn.setBounds(top.removeFromRight(96));
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        owner.grabKeyboardFocus();
        if (!owner.hasSelection)
            return;
        auto* lane = owner.engine.getLane(owner.selectedLane);
        if (lane == nullptr || (lane->type != LaneType::midi && lane->type != LaneType::vst))
            return;

        const auto gridArea = getMidiGridArea();
        if (!gridArea.contains(e.getPosition()))
            return;

        const int step = juce::jlimit(0, numSteps - 1,
                                      ((e.x - gridArea.getX()) * numSteps) / juce::jmax(1, gridArea.getWidth()));
        const int rowFromTop = juce::jlimit(0, numRows - 1,
                                            ((e.y - gridArea.getY()) * numRows) / juce::jmax(1, gridArea.getHeight()));
        const int midiNote = baseNote + (numRows - 1 - rowFromTop);

        owner.engine.pushUndoSnapshot();

        SequenceSlot slot;
        if (auto existing = lane->getSequenceSlot(owner.selectedSlot))
            slot = *existing;
        else
            slot.name = "SEQ " + juce::String(owner.selectedSlot + 1);
        slot.hasContent = true;

        const double stepLen = juce::jmax(0.25, slot.lengthBeats / static_cast<double>(numSteps));
        const double startBeat = static_cast<double>(step) * stepLen;

        bool removed = false;
        for (auto it = slot.midiNotes.begin(); it != slot.midiNotes.end(); ++it)
        {
            if (it->note == midiNote && std::abs(it->startBeat - startBeat) < stepLen * 0.45)
            {
                slot.midiNotes.erase(it);
                removed = true;
                break;
            }
        }
        if (!removed)
        {
            MidiNote mn;
            mn.id = slot.nextNoteId++;
            mn.note = midiNote;
            mn.velocity = 104;
            mn.startBeat = startBeat;
            mn.lengthBeats = stepLen * 0.92;
            slot.midiNotes.push_back(mn);
        }

        owner.engine.setSequenceSlot(owner.selectedLane, owner.selectedSlot, std::move(slot));
        refreshFromSelection();
        owner.repaint();
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (!owner.hasSelection)
        {
            juce::Component::mouseWheelMove(e, wheel);
            return;
        }
        auto* lane = owner.engine.getLane(owner.selectedLane);
        if (lane == nullptr || (lane->type != LaneType::midi && lane->type != LaneType::vst))
        {
            juce::Component::mouseWheelMove(e, wheel);
            return;
        }
        if (std::abs(wheel.deltaY) < 0.001f)
            return;
        const int step = (wheel.deltaY > 0.0f) ? 2 : -2;
        const int nextBase = juce::jlimit(0, 128 - numRows, baseNote + step);
        if (nextBase != baseNote)
        {
            baseNote = nextBase;
            repaint();
        }
    }

private:
    static constexpr int numSteps = 16;
    static constexpr int numRows = 12;
    static constexpr int keyLabelWidth = 42;

    juce::Rectangle<int> getMidiGridArea() const
    {
        return getLocalBounds().withTrimmedTop(36).reduced(10, 6).withTrimmedLeft(keyLabelWidth);
    }

    void paintMidiGrid(juce::Graphics& g, juce::Rectangle<int> body, const SequenceSlot* slot, juce::Colour col)
    {
        const auto labelCol = body.removeFromLeft(keyLabelWidth);
        const float rowH = static_cast<float>(body.getHeight()) / static_cast<float>(numRows);
        const float stepW = static_cast<float>(body.getWidth()) / static_cast<float>(numSteps);
        const double loopLen = (slot != nullptr && slot->lengthBeats > 0.0) ? slot->lengthBeats : 16.0;

        auto* activeLane = owner.engine.getLane(owner.selectedLane);
        for (int r = 0; r < numRows; ++r)
        {
            const int note = baseNote + (numRows - 1 - r);
            const int pitchClass = note % 12;
            const bool isBlack = (pitchClass == 1 || pitchClass == 3 || pitchClass == 6 || pitchClass == 8 || pitchClass == 10);
            const bool isHeld = (activeLane != nullptr && note >= 0 && note < 128 && activeLane->liveKeysHeld[static_cast<size_t>(note)].load());
            const float y = static_cast<float>(body.getY()) + rowH * static_cast<float>(r);

            g.setColour(isHeld ? owner.accent.brighter(0.25f)
                               : (isBlack ? owner.background.darker(0.15f) : owner.panelRaised));
            g.fillRect(static_cast<float>(labelCol.getX()), y, static_cast<float>(labelCol.getWidth()), rowH);
            g.setColour(isHeld ? owner.background : owner.dimText);
            g.setFont(juce::FontOptions(9.5f));
            g.drawText(formatMidiNoteName(note), labelCol.getX(), static_cast<int>(y), labelCol.getWidth() - 4,
                       static_cast<int>(rowH) + 1, juce::Justification::centredRight, false);

            g.setColour(isBlack ? owner.background.brighter(0.03f) : owner.background.brighter(0.08f));
            g.fillRect(static_cast<float>(body.getX()), y, static_cast<float>(body.getWidth()), rowH);
            g.setColour(owner.lineColour.withAlpha(0.55f));
            g.drawHorizontalLine(static_cast<int>(y), static_cast<float>(body.getX()), static_cast<float>(body.getRight()));
        }

        for (int s = 0; s <= numSteps; ++s)
        {
            const float x = static_cast<float>(body.getX()) + stepW * static_cast<float>(s);
            g.setColour((s % 4 == 0) ? owner.lineColour.brighter(0.35f) : owner.lineColour.withAlpha(0.45f));
            g.drawVerticalLine(static_cast<int>(x), static_cast<float>(body.getY()), static_cast<float>(body.getBottom()));
        }

        if (slot != nullptr)
        {
            for (const auto& mn : slot->midiNotes)
            {
                if (mn.note < baseNote || mn.note >= baseNote + numRows)
                    continue;
                const int r = (numRows - 1) - (mn.note - baseNote);
                const float x = static_cast<float>(body.getX())
                                + static_cast<float>(mn.startBeat / loopLen) * static_cast<float>(body.getWidth());
                const float w = juce::jmax(6.0f, static_cast<float>(mn.lengthBeats / loopLen) * static_cast<float>(body.getWidth()));
                const float y = static_cast<float>(body.getY()) + rowH * static_cast<float>(r) + 1.0f;
                g.setColour(mn.muted ? owner.dimText.withAlpha(0.5f) : col);
                g.fillRoundedRectangle(x + 1.0f, y, juce::jmax(4.0f, w - 2.0f), juce::jmax(4.0f, rowH - 2.0f), 2.5f);
            }
        }

        if (auto* lane = owner.engine.getLane(owner.selectedLane);
            lane != nullptr && lane->activeSeqSlot.load() == owner.selectedSlot && owner.engine.isPlaying())
        {
            const double rel = std::fmod(juce::jmax(0.0, owner.engine.getPositionBeats()), loopLen);
            const float px = static_cast<float>(body.getX())
                             + static_cast<float>(rel / loopLen) * static_cast<float>(body.getWidth());
            g.setColour(owner.accent);
            g.drawVerticalLine(static_cast<int>(px), static_cast<float>(body.getY()), static_cast<float>(body.getBottom()));
        }
    }

    void paintAudioPreview(juce::Graphics& g, juce::Rectangle<int> body, const SequenceSlot* slot, juce::Colour col)
    {
        g.setColour(owner.background.brighter(0.05f));
        g.fillRoundedRectangle(body.toFloat(), 4.0f);
        g.setColour(owner.lineColour);
        g.drawRoundedRectangle(body.toFloat(), 4.0f, 1.0f);

        if (slot == nullptr || slot->audioData == nullptr || slot->audioData->getNumSamples() <= 0)
        {
            g.setColour(owner.dimText);
            g.setFont(juce::FontOptions(12.0f));
            g.drawText("No audio file loaded. Click LOAD AUDIO... or double-click the slot above.",
                       body, juce::Justification::centred, false);
            return;
        }

        const int numSamples = slot->audioData->getNumSamples();
        const int w = juce::jmax(1, body.getWidth() - 12);
        const float midY = static_cast<float>(body.getCentreY());
        const float maxAmp = static_cast<float>(body.getHeight()) * 0.42f;
        const float* data = slot->audioData->getReadPointer(0);

        g.setColour(col.withAlpha(0.85f));
        for (int x = 0; x < w; ++x)
        {
            const int s0 = static_cast<int>((static_cast<double>(x) / static_cast<double>(w)) * static_cast<double>(numSamples));
            const int s1 = juce::jmin(numSamples,
                static_cast<int>((static_cast<double>(x + 1) / static_cast<double>(w)) * static_cast<double>(numSamples)));
            float peak = 0.0f;
            for (int s = s0; s < s1; ++s)
                peak = juce::jmax(peak, std::abs(data[slot->reverse ? (numSamples - 1 - s) : s]));
            const float h = peak * maxAmp;
            g.drawVerticalLine(body.getX() + 6 + x, midY - h, midY + h);
        }

        if (auto* lane = owner.engine.getLane(owner.selectedLane);
            lane != nullptr && lane->activeSeqSlot.load() == owner.selectedSlot && owner.engine.isPlaying())
        {
            const double loopLen = juce::jmax(1.0, slot->lengthBeats);
            const double rel = std::fmod(juce::jmax(0.0, owner.engine.getPositionBeats()), loopLen);
            const float px = static_cast<float>(body.getX() + 6)
                             + static_cast<float>(rel / loopLen) * static_cast<float>(w);
            g.setColour(owner.accent);
            g.drawVerticalLine(static_cast<int>(px), static_cast<float>(body.getY()), static_cast<float>(body.getBottom()));
        }
    }

    void applyLengthChange()
    {
        if (!owner.hasSelection)
            return;
        auto* lane = owner.engine.getLane(owner.selectedLane);
        if (lane == nullptr)
            return;
        const int bars = lengthBox.getSelectedId();
        if (bars <= 0)
            return;
        owner.engine.pushUndoSnapshot();
        SequenceSlot slot;
        if (auto existing = lane->getSequenceSlot(owner.selectedSlot))
            slot = *existing;
        else
            slot.name = "SEQ " + juce::String(owner.selectedSlot + 1);
        slot.hasContent = true;
        slot.lengthBeats = static_cast<double>(bars) * owner.engine.getBeatsPerBar();
        owner.engine.setSequenceSlot(owner.selectedLane, owner.selectedSlot, std::move(slot));
        owner.repaint();
    }

    void applyPatternChange()
    {
        if (!owner.hasSelection)
            return;
        auto* lane = owner.engine.getLane(owner.selectedLane);
        if (lane == nullptr || lane->type != LaneType::tracker)
            return;
        const int pat = patternBox.getSelectedId() - 1;
        if (pat < 0)
            return;
        owner.engine.pushUndoSnapshot();
        SequenceSlot slot;
        if (auto existing = lane->getSequenceSlot(owner.selectedSlot))
            slot = *existing;
        slot.hasContent = true;
        slot.pattern = pat;
        slot.name = "PAT " + juce::String(pat).paddedLeft('0', 2);
        owner.engine.setSequenceSlot(owner.selectedLane, owner.selectedSlot, std::move(slot));
        owner.repaint();
    }

    void applyAudioProps()
    {
        if (!owner.hasSelection)
            return;
        auto* lane = owner.engine.getLane(owner.selectedLane);
        if (lane == nullptr || lane->type != LaneType::audio)
            return;
        auto existing = lane->getSequenceSlot(owner.selectedSlot);
        if (existing == nullptr)
            return;
        owner.engine.pushUndoSnapshot();
        SequenceSlot slot = *existing;
        slot.syncToTempo = syncBtn.getToggleState();
        slot.reverse = revBtn.getToggleState();
        slot.gain = static_cast<float>(gainSlider.getValue());
        owner.engine.setSequenceSlot(owner.selectedLane, owner.selectedSlot, std::move(slot));
        repaint();
    }

    SequencesView& owner;
    int baseNote = 48; // C3..B3

    juce::Label titleLabel;
    juce::ComboBox lengthBox;
    juce::ComboBox patternBox;
    juce::TextButton octDownBtn  { "OCT-" };
    juce::TextButton octUpBtn    { "OCT+" };
    juce::TextButton fullRollBtn { "PIANO ROLL" };
    juce::TextButton loadAudioBtn { "LOAD AUDIO..." };
    juce::TextButton syncBtn { "SYNC" };
    juce::TextButton revBtn  { "REV" };
    juce::Slider gainSlider;
    juce::TextButton recSlotBtn   { "REC SLOT" };
    juce::TextButton playSlotBtn  { "PLAY SLOT" };
    juce::TextButton clearSlotBtn { "CLEAR" };
};

//  ---- SequencesView ----------------------------------------------------------------------------
SequencesView::SequencesView(StudioEngine& engineRef)
    : engine(engineRef), seqPianoRoll(engineRef)
{
    setWantsKeyboardFocus(true);

    hintLabel.setText("LIVE SEQUENCES  (8-99 Scenes)", juce::dontSendNotification);
    hintLabel.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    addAndMakeVisible(hintLabel);

    addSceneBtn.setTooltip("Add scene");
    addSceneBtn.onClick = [this]
    {
        engine.addScene();
        updateScrollBar();
        const int n = engine.getNumScenes();
        const auto area = getClipAreaBounds();
        const int cellW = getSceneColumnWidth();
        const int maxScroll = juce::jmax(0, n * cellW - area.getWidth());
        scrollX = maxScroll;
        hScrollBar.setCurrentRangeStart(static_cast<double>(scrollX), juce::dontSendNotification);
        repaint();
    };
    addAndMakeVisible(addSceneBtn);

    removeSceneBtn.setTooltip("Remove scene");
    removeSceneBtn.onClick = [this]
    {
        const int n = engine.getNumScenes();
        if (n <= 1)
            return;
        const int target = hasSelection ? juce::jlimit(0, n - 1, selectedSlot) : (n - 1);
        engine.removeScene(target);
        if (selectedSlot >= engine.getNumScenes())
            selectedSlot = juce::jmax(0, engine.getNumScenes() - 1);
        updateScrollBar();
        if (editorPanel != nullptr)
            editorPanel->refreshFromSelection();
        repaint();
    };
    addAndMakeVisible(removeSceneBtn);

    seqUndoBtn.setTooltip("Undo (Ctrl+Z)");
    seqUndoBtn.onClick = [this] { performUndo(); };
    addAndMakeVisible(seqUndoBtn);

    seqRedoBtn.setTooltip("Redo (Ctrl+Y)");
    seqRedoBtn.onClick = [this] { performRedo(); };
    addAndMakeVisible(seqRedoBtn);

    addLaneBtn.setTooltip("Add lane");
    addLaneBtn.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Tracker Lane (8 tracks, 16 cells)");
        menu.addItem(2, "Audio Lane (waveforms, stretch, reverse)");
        menu.addItem(3, "MIDI Lane (Piano Roll + MIDI routing)");
        menu.addItem(4, "VST Lane (VST3 instrument + Piano Roll)");
        juce::Component::SafePointer<SequencesView> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(addLaneBtn),
                           [safe](int result)
        {
            if (safe == nullptr || result == 0)
                return;
            if (result == 1) safe->engine.addLane(LaneType::tracker);
            else if (result == 2) safe->engine.addLane(LaneType::audio);
            else if (result == 3) safe->engine.addLane(LaneType::midi);
            else if (result == 4) safe->engine.addLane(LaneType::vst);
        });
    };
    addAndMakeVisible(addLaneBtn);

    quantLabel.setText("QUANT:", juce::dontSendNotification);
    quantLabel.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    quantLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(quantLabel);

    quantBox.setTooltip("Sequence quantize");
    quantBox.addItem("OFF", 1);
    quantBox.addItem("1 Beat", 2);
    quantBox.addItem("1/2 Bar", 3);
    quantBox.addItem("1 Bar", 4);
    quantBox.addItem("2 Bars", 5);
    quantBox.addItem("4 Bars", 6);
    quantBox.setSelectedId(quantBoxIdForBeats(engine.getSequenceQuantizeBeats()), juce::dontSendNotification);
    quantBox.onChange = [this]
    {
        engine.setSequenceQuantizeBeats(beatsForQuantBoxId(quantBox.getSelectedId()));
    };
    addAndMakeVisible(quantBox);

    stopAllBtn.setTooltip("Stop all sequences");
    stopAllBtn.onClick = [this]
    {
        engine.stopAllSequences();
        if (editorPanel != nullptr)
            editorPanel->refreshFromSelection();
        repaint();
    };
    addAndMakeVisible(stopAllBtn);

    hScrollBar.addListener(this);
    hScrollBar.setAutoHide(false);
    addAndMakeVisible(hScrollBar);

    editorPanel = std::make_unique<InlineEditor>(*this);
    addChildComponent(*editorPanel);

    seqPianoRoll.onClose = [this]
    {
        showingFullPianoRoll = false;
        seqPianoRoll.setVisible(false);
        if (editorPanel != nullptr)
            editorPanel->setVisible(false);
        if (onPianoRollToggled)
            onPianoRollToggled(false);
        resized();
        repaint();
    };
    seqPianoRoll.onNotesChanged = [this]
    {
        engine.markDirty();
        repaint();
    };
    addChildComponent(seqPianoRoll);

    setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
    updateScrollBar();
    startTimerHz(20);
}

SequencesView::~SequencesView()
{
    stopTimer();
    hScrollBar.removeListener(this);
}

void SequencesView::lanesChanged()
{
    const int count = engine.getNumLanes();
    if (count <= 0)
        hasSelection = false;
    else if (selectedLane >= count)
        selectedLane = count - 1;

    const int nScenes = engine.getNumScenes();
    if (selectedSlot >= nScenes)
        selectedSlot = juce::jmax(0, nScenes - 1);

    quantBox.setSelectedId(quantBoxIdForBeats(engine.getSequenceQuantizeBeats()), juce::dontSendNotification);
    addSceneBtn.setEnabled(nScenes < maxSequenceSlots);
    removeSceneBtn.setEnabled(nScenes > 1);
    updateScrollBar();
    if (showingFullPianoRoll)
    {
        auto* lane = engine.getLane(selectedLane);
        if (lane == nullptr || (lane->type != LaneType::midi && lane->type != LaneType::vst))
        {
            showingFullPianoRoll = false;
            seqPianoRoll.setVisible(false);
            if (editorPanel != nullptr)
                editorPanel->setVisible(false);
            if (onPianoRollToggled) onPianoRollToggled(false);
            resized();
        }
        else
        {
            seqPianoRoll.setTargetSequenceSlot(selectedLane, selectedSlot);
        }
    }
    if (editorPanel != nullptr)
        editorPanel->refreshFromSelection();
    repaint();
}

void SequencesView::setThemeColours(juce::Colour bg, juce::Colour pnl, juce::Colour raised,
                                    juce::Colour acc, juce::Colour txt, juce::Colour dim, juce::Colour line)
{
    background = bg;
    panel = pnl;
    panelRaised = raised;
    accent = acc;
    textColour = txt;
    dimText = dim;
    lineColour = line;

    hintLabel.setColour(juce::Label::textColourId, textColour);
    quantLabel.setColour(juce::Label::textColourId, dimText);
    for (auto* sb : std::initializer_list<SymbolButton*> {
             &addSceneBtn, &removeSceneBtn, &seqUndoBtn, &seqRedoBtn })
    {
        sb->setColours(panelRaised, panelRaised.interpolatedWith(accent, 0.24f), textColour, accent);
    }
    for (auto* b : std::initializer_list<juce::TextButton*> { &addLaneBtn, &stopAllBtn })
    {
        b->setColour(juce::TextButton::buttonColourId, panelRaised);
        b->setColour(juce::TextButton::textColourOffId, textColour);
    }
    quantBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
    quantBox.setColour(juce::ComboBox::textColourId, textColour);
    quantBox.setColour(juce::ComboBox::outlineColourId, lineColour);
    quantBox.setColour(juce::ComboBox::arrowColourId, accent);
    hScrollBar.setColour(juce::ScrollBar::thumbColourId, lineColour.brighter(0.35f));
    hScrollBar.setColour(juce::ScrollBar::backgroundColourId, background);

    if (editorPanel != nullptr)
        editorPanel->applyTheme();
    seqPianoRoll.setThemeColours(background, panel, panelRaised, accent, textColour, dimText, lineColour);
    repaint();
}

void SequencesView::timerCallback()
{
    blinkPhase = (blinkPhase + 1) % 20;
    seqUndoBtn.setEnabled(engine.canUndo());
    seqRedoBtn.setEnabled(engine.canRedo());
    addSceneBtn.setEnabled(engine.getNumScenes() < maxSequenceSlots);
    removeSceneBtn.setEnabled(engine.getNumScenes() > 1);

    const int count = engine.getNumLanes();
    for (int i = 0; i < count && i < maxLanes; ++i)
    {
        if (auto* lane = engine.getLane(i))
        {
            const float peak = juce::jmax(lane->peakL.load(), lane->peakR.load());
            const float prev = laneMeters[static_cast<size_t>(i)];
            laneMeters[static_cast<size_t>(i)] = peak > prev ? peak : prev * 0.85f;
        }
    }
    if (isVisible())
    {
        if (editorPanel != nullptr && editorPanel->isVisible())
            editorPanel->repaint();
        repaint();
        if (editorPanel != nullptr)
        {
            bool anyPending = false;
            for (int i = 0; i < count; ++i)
                if (engine.getPendingSequenceSlot(i) != -2)
                    anyPending = true;
            if (engine.isPlaying() || anyPending)
            {
                editorPanel->refreshFromSelection();
                editorPanel->repaint();
            }
        }
    }
}

void SequencesView::scrollBarMoved(juce::ScrollBar*, double newRangeStart)
{
    scrollX = juce::jmax(0, static_cast<int>(std::round(newRangeStart)));
    repaint();
}

int SequencesView::getSceneColumnWidth() const
{
    const auto clipArea = getClipAreaBounds();
    const int nScenes = juce::jmax(1, engine.getNumScenes());
    if (nScenes <= 8)
        return juce::jmax(minCellWidth, clipArea.getWidth() / nScenes);
    return minCellWidth;
}

void SequencesView::updateScrollBar()
{
    const auto clipArea = getClipAreaBounds();
    const int nScenes = juce::jmax(1, engine.getNumScenes());
    const int totalW = nScenes * getSceneColumnWidth();
    const int visibleW = juce::jmax(1, clipArea.getWidth());
    const int maxScroll = juce::jmax(0, totalW - visibleW);
    scrollX = juce::jlimit(0, maxScroll, scrollX);
    hScrollBar.setRangeLimits(0.0, static_cast<double>(juce::jmax(totalW, visibleW)));
    hScrollBar.setCurrentRange(static_cast<double>(scrollX), static_cast<double>(visibleW), juce::dontSendNotification);
}

int SequencesView::getActiveEditorHeight() const
{
    if (showingFullPianoRoll)
        return juce::jlimit(260, 420, getHeight() / 2);
    return 0;
}

void SequencesView::openFullPianoRoll(int laneIdx, int slotIdx)
{
    auto* lane = engine.getLane(laneIdx);
    if (lane == nullptr || (lane->type != LaneType::midi && lane->type != LaneType::vst))
        return;
    if (lane->getSequenceSlot(slotIdx) == nullptr)
        createDefaultSlot(laneIdx, slotIdx);
    selectedLane = laneIdx;
    selectedSlot = slotIdx;
    hasSelection = true;
    showingFullPianoRoll = true;
    if (editorPanel != nullptr)
        editorPanel->setVisible(false);
    seqPianoRoll.setTargetSequenceSlot(laneIdx, slotIdx);
    seqPianoRoll.setVisible(true);
    if (onPianoRollToggled)
        onPianoRollToggled(true);
    resized();
    repaint();
}

juce::Rectangle<int> SequencesView::getGridBounds() const
{
    return getLocalBounds()
        .withTrimmedTop(topBarHeight)
        .withTrimmedBottom(getActiveEditorHeight() + hScrollHeight)
        .reduced(gridPad, 6);
}

juce::Rectangle<int> SequencesView::getClipAreaBounds() const
{
    return getGridBounds().withTrimmedLeft(laneHeaderWidth);
}

juce::Rectangle<int> SequencesView::getSceneHeaderBounds(int slotIdx) const
{
    const auto area = getClipAreaBounds();
    const int cellW = getSceneColumnWidth();
    const int x = area.getX() + slotIdx * cellW - scrollX;
    return { x + 2, area.getY(), cellW - 4, sceneHeaderHeight - 4 };
}

juce::Rectangle<int> SequencesView::getLaneHeaderBounds(int laneIdx) const
{
    const auto grid = getGridBounds();
    const int y = grid.getY() + sceneHeaderHeight + laneIdx * rowHeight;
    return { grid.getX(), y + 2, laneHeaderWidth - 6, rowHeight - 4 };
}

juce::Rectangle<int> SequencesView::getLaneIoBounds(int laneIdx) const
{
    const auto h = getLaneHeaderBounds(laneIdx);
    return { h.getRight() - 104, h.getBottom() - 24, 29, 18 };
}

juce::Rectangle<int> SequencesView::getLaneStopBounds(int laneIdx) const
{
    const auto h = getLaneHeaderBounds(laneIdx);
    return { h.getRight() - 72, h.getBottom() - 24, 22, 18 };
}

juce::Rectangle<int> SequencesView::getLaneMuteBounds(int laneIdx) const
{
    const auto h = getLaneHeaderBounds(laneIdx);
    return { h.getRight() - 48, h.getBottom() - 24, 20, 18 };
}

juce::Rectangle<int> SequencesView::getLaneSoloBounds(int laneIdx) const
{
    const auto h = getLaneHeaderBounds(laneIdx);
    return { h.getRight() - 26, h.getBottom() - 24, 20, 18 };
}

juce::Rectangle<int> SequencesView::getCellBounds(int laneIdx, int slotIdx) const
{
    const auto area = getClipAreaBounds();
    const int cellW = getSceneColumnWidth();
    const int x = area.getX() + slotIdx * cellW - scrollX;
    const int y = area.getY() + sceneHeaderHeight + laneIdx * rowHeight;
    return { x + 2, y + 2, cellW - 4, rowHeight - 18 };
}

juce::Rectangle<int> SequencesView::getCellPlayBounds(int laneIdx, int slotIdx) const
{
    const auto c = getCellBounds(laneIdx, slotIdx);
    return { c.getX() + 4, c.getY() + 4, 20, 20 };
}

juce::Rectangle<int> SequencesView::getCellRecBounds(int laneIdx, int slotIdx) const
{
    const auto c = getCellBounds(laneIdx, slotIdx);
    return { c.getRight() - 22, c.getBottom() - 21, 18, 17 };
}

juce::Rectangle<int> SequencesView::getCellIterBounds(int laneIdx, int slotIdx, int iterIdx) const
{
    const auto c = getCellBounds(laneIdx, slotIdx);
    const int stripY = c.getBottom() + 2;
    const int stripH = 12;
    const int cycleW = 18;
    const int gap = 2;
    const int totalW = juce::jmax(20, c.getWidth() - cycleW - gap);
    const int tabW = (totalW - gap * (Clip::iterationCount - 1)) / Clip::iterationCount;
    const int x = c.getX() + iterIdx * (tabW + gap);
    return { x, stripY, tabW, stripH };
}

juce::Rectangle<int> SequencesView::getCellCycleBounds(int laneIdx, int slotIdx) const
{
    const auto c = getCellBounds(laneIdx, slotIdx);
    return { c.getRight() - 18, c.getBottom() + 2, 18, 12 };
}

juce::Colour SequencesView::laneAccentColour(int laneIdx, LaneType type) const
{
    juce::ignoreUnused(laneIdx);
    switch (type)
    {
        case LaneType::tracker: return juce::Colour(0xff4caf50); // Green (always)
        case LaneType::audio:   return juce::Colour(0xffe6c229); // Yellow (always)
        case LaneType::midi:    return juce::Colour(0xff64b5f6); // Blue (always)
        case LaneType::vst:     return juce::Colour(0xffba68c8); // Purple (always)
    }
    return accent;
}

const char* SequencesView::laneTypeLabel(LaneType type)
{
    switch (type)
    {
        case LaneType::tracker: return "TRK";
        case LaneType::audio:   return "AUD";
        case LaneType::midi:    return "MIDI";
        case LaneType::vst:     return "VST";
    }
    return "TRK";
}

void SequencesView::paint(juce::Graphics& g)
{
    g.fillAll(background);

    // Top bar
    g.setColour(panel);
    g.fillRect(0, 0, getWidth(), topBarHeight);
    g.setColour(lineColour);
    g.drawHorizontalLine(topBarHeight - 1, 0.0f, static_cast<float>(getWidth()));

    const auto grid = getGridBounds();
    const auto clipArea = getClipAreaBounds();
    const int nScenes = engine.getNumScenes();
    const bool blinkOn = (blinkPhase < 10);
    const juce::Colour queuedColour(0xfff0a500);

    // Left corner header
    const juce::Rectangle<int> corner { grid.getX(), grid.getY(), laneHeaderWidth - 6, sceneHeaderHeight - 4 };
    g.setColour(panel);
    g.fillRoundedRectangle(corner.toFloat(), 4.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(corner.toFloat(), 4.0f, 1.0f);
    g.setColour(dimText);
    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    g.drawText("LANES  (" + juce::String(nScenes) + " SCENES)", corner.reduced(8, 0),
               juce::Justification::centredLeft, false);

    // Scene headers & clip grid (clipped to clipArea so headers stay pinned)
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(clipArea);

        for (int s = 0; s < nScenes; ++s)
        {
            const auto sh = getSceneHeaderBounds(s);
            if (sh.getRight() < clipArea.getX() || sh.getX() > clipArea.getRight())
                continue;
            g.setColour(panelRaised);
            g.fillRoundedRectangle(sh.toFloat(), 4.0f);
            g.setColour(hasSelection && selectedSlot == s ? accent.withAlpha(0.75f) : lineColour);
            g.drawRoundedRectangle(sh.toFloat(), 4.0f, 1.0f);
            g.setColour(accent);
            g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            g.drawText(">", sh.getX() + 6, sh.getY(), 14, sh.getHeight(), juce::Justification::centredLeft, false);
            g.setColour(textColour);
            g.drawText(engine.getSceneName(s), sh.withTrimmedLeft(20).withTrimmedRight(22),
                       juce::Justification::centredLeft, false);
            // Stop whole scene square button
            const auto stopR = juce::Rectangle<float>(static_cast<float>(sh.getRight() - 18),
                                                      static_cast<float>(sh.getCentreY() - 5),
                                                      10.0f, 10.0f);
            g.setColour(dimText.withAlpha(0.85f));
            g.fillRoundedRectangle(stopR, 1.5f);
        }
    }

    const int laneCount = engine.getNumLanes();
    const bool playing = engine.isPlaying();
    const double posBeats = engine.getPositionBeats();

    for (int i = 0; i < laneCount; ++i)
    {
        auto* lane = engine.getLane(i);
        if (lane == nullptr)
            continue;

        const juce::Colour col = laneAccentColour(i, lane->type);
        const int activeSlot = lane->activeSeqSlot.load();
        const int pendingSlot = lane->pendingSeqSlot.load();

        // Pinned lane header
        const auto lh = getLaneHeaderBounds(i);
        const bool isLaneSelected = hasSelection && selectedLane == i;
        g.setColour(isLaneSelected ? col.withAlpha(0.14f) : panel);
        g.fillRoundedRectangle(lh.toFloat(), 4.0f);
        g.setColour(isLaneSelected ? col : lineColour);
        g.drawRoundedRectangle(lh.toFloat(), 4.0f, isLaneSelected ? 1.5f : 1.0f);
        g.setColour(col);
        g.fillRoundedRectangle(static_cast<float>(lh.getX()), static_cast<float>(lh.getY()),
                               5.0f, static_cast<float>(lh.getHeight()), 2.0f);

        g.setColour(textColour);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(lane->name, lh.getX() + 11, lh.getY() + 6, lh.getWidth() - 56, 18,
                   juce::Justification::centredLeft, true);

        g.setColour(col.withAlpha(0.22f));
        g.fillRoundedRectangle(static_cast<float>(lh.getRight() - 42), static_cast<float>(lh.getY() + 6),
                               36.0f, 16.0f, 3.0f);
        g.setColour(col);
        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText(laneTypeLabel(lane->type), lh.getRight() - 42, lh.getY() + 6, 36, 16,
                   juce::Justification::centred, false);

        // Mini live peak meter bar
        const float level = juce::jlimit(0.0f, 1.0f, laneMeters[static_cast<size_t>(i)]);
        const juce::Rectangle<float> meterBg { static_cast<float>(lh.getX() + 11),
                                               static_cast<float>(lh.getBottom() - 18),
                                               static_cast<float>(lh.getWidth() - 122), 6.0f };
        g.setColour(background);
        g.fillRoundedRectangle(meterBg, 2.0f);
        if (level > 0.005f)
        {
            g.setColour(level > 0.92f ? juce::Colour(0xffd94b4b) : col);
            g.fillRoundedRectangle(meterBg.withWidth(meterBg.getWidth() * level), 2.0f);
        }

        // I/O routing, Stop lane, M, S buttons
        const auto ioR = getLaneIoBounds(i);
        const bool ioActive = lane->midiInId.isNotEmpty() || lane->midiOutId.isNotEmpty()
                           || lane->audioInputChannel.load() >= 0 || lane->inputMonitor.load();
        g.setColour(ioActive ? accent.withAlpha(0.28f) : panelRaised);
        g.fillRoundedRectangle(ioR.toFloat(), 3.0f);
        g.setColour(ioActive ? accent : dimText);
        g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
        g.drawText("I/O", ioR, juce::Justification::centred, false);

        const auto stopR = getLaneStopBounds(i);
        const bool stopQueued = (pendingSlot == -1);
        g.setColour(stopQueued ? (blinkOn ? queuedColour : panelRaised)
                               : (activeSlot >= 0 ? accent.darker(0.35f) : panelRaised));
        g.fillRoundedRectangle(stopR.toFloat(), 3.0f);
        g.setColour(stopQueued ? juce::Colours::black : (activeSlot >= 0 ? accent : dimText));
        g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
        g.drawText(stopQueued ? "Q" : "[]", stopR, juce::Justification::centred, false);

        const bool isMute = lane->mute.load();
        const auto mR = getLaneMuteBounds(i);
        g.setColour(isMute ? juce::Colour(0xffc93b3b) : panelRaised);
        g.fillRoundedRectangle(mR.toFloat(), 3.0f);
        g.setColour(isMute ? juce::Colours::white : dimText);
        g.drawText("M", mR, juce::Justification::centred, false);

        const bool isSolo = lane->solo.load();
        const auto sR = getLaneSoloBounds(i);
        g.setColour(isSolo ? juce::Colour(0xffe09f3e) : panelRaised);
        g.fillRoundedRectangle(sR.toFloat(), 3.0f);
        g.setColour(isSolo ? juce::Colours::black : dimText);
        g.drawText("S", sR, juce::Justification::centred, false);

        // Scrollable sequence slot cells
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(clipArea);

        for (int s = 0; s < nScenes; ++s)
        {
            const auto cell = getCellBounds(i, s);
            if (cell.getRight() < clipArea.getX() || cell.getX() > clipArea.getRight())
                continue;

            const auto slot = lane->getSequenceSlot(s);
            const bool hasSlot = (slot != nullptr && (slot->hasContent || !slot->midiNotes.empty() || slot->audioData != nullptr));
            const bool isSelected = (hasSelection && selectedLane == i && selectedSlot == s);
            const bool isActive = (activeSlot == s);
            const bool isQueuedLaunch = (pendingSlot == s);
            const bool isQueuedStop = (isActive && pendingSlot == -1);
            const bool isRecCell = (lane->recSeqSlot.load() == s);
            const juce::Colour recRed(0xffc93b3b);

            if (hasSlot)
            {
                juce::Colour fill = isActive ? col.withAlpha(0.30f) : panelRaised;
                if (isQueuedLaunch)
                    fill = blinkOn ? queuedColour.withAlpha(0.32f) : panelRaised;
                else if (isQueuedStop)
                    fill = blinkOn ? queuedColour.withAlpha(0.28f) : col.withAlpha(0.18f);

                g.setColour(fill);
                g.fillRoundedRectangle(cell.toFloat(), 4.0f);

                const juce::Colour borderCol = isRecCell ? recRed
                                             : (isQueuedLaunch || isQueuedStop) ? queuedColour
                                             : isActive ? col
                                             : isSelected ? textColour
                                             : lineColour.brighter(0.18f);
                g.setColour(borderCol);
                g.drawRoundedRectangle(cell.toFloat(), 4.0f,
                                       (isActive || isSelected || isQueuedLaunch || isQueuedStop) ? 1.8f : 1.0f);

                // Play / Stop / Queued icon badge
                const auto playR = getCellPlayBounds(i, s);
                g.setColour((isQueuedLaunch || isQueuedStop) ? queuedColour
                            : (isActive ? col : background.withAlpha(0.75f)));
                g.fillRoundedRectangle(playR.toFloat(), 3.0f);
                g.setColour((isActive || isQueuedLaunch || isQueuedStop) ? juce::Colours::black : col);
                g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
                const char* badge = isQueuedLaunch ? "Q>" : (isQueuedStop ? "Q[]" : (isActive ? "[]" : ">"));
                g.drawText(badge, playR, juce::Justification::centred, false);

                // Slot label and length badge
                g.setColour(textColour);
                g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
                const juce::String name = slot->name.isNotEmpty() ? slot->name : ("SEQ " + juce::String(s + 1));
                g.drawText(name, cell.getX() + 27, cell.getY() + 4, cell.getWidth() - 54, 18,
                           juce::Justification::centredLeft, true);

                g.setColour(dimText);
                g.setFont(juce::FontOptions(9.0f));
                g.drawText(formatBars(slot->lengthBeats), cell.getRight() - 26, cell.getY() + 5, 22, 16,
                           juce::Justification::centredRight, false);

                // Mini content preview
                const auto preview = cell.reduced(6, 0).withTrimmedTop(26).withTrimmedBottom(6);
                if (lane->type == LaneType::midi || lane->type == LaneType::vst)
                {
                    g.setColour(background.withAlpha(0.55f));
                    g.fillRoundedRectangle(preview.toFloat(), 2.0f);
                    const double loopLen = juce::jmax(1.0, slot->lengthBeats);
                    g.setColour(col.withAlpha(0.9f));
                    for (const auto& mn : slot->midiNotes)
                    {
                        const float nx = static_cast<float>(preview.getX())
                                         + static_cast<float>(mn.startBeat / loopLen) * static_cast<float>(preview.getWidth());
                        const float nw = juce::jmax(3.0f,
                                         static_cast<float>(mn.lengthBeats / loopLen) * static_cast<float>(preview.getWidth()));
                        const float normY = 1.0f - juce::jlimit(0.0f, 1.0f, static_cast<float>(mn.note - 36) / 48.0f);
                        const float ny = static_cast<float>(preview.getY() + 2)
                                         + normY * static_cast<float>(juce::jmax(2, preview.getHeight() - 5));
                        g.fillRect(nx, ny, nw, 2.5f);
                    }
                }
                else if (lane->type == LaneType::audio && slot->audioData != nullptr)
                {
                    const int nSamp = slot->audioData->getNumSamples();
                    const float* data = slot->audioData->getReadPointer(0);
                    const float midY = static_cast<float>(preview.getCentreY());
                    const float maxH = static_cast<float>(preview.getHeight()) * 0.45f;
                    g.setColour(col.withAlpha(0.85f));
                    for (int px = 0; px < preview.getWidth(); px += 2)
                    {
                        const int idx = juce::jlimit(0, nSamp - 1,
                            static_cast<int>((static_cast<double>(px) / static_cast<double>(juce::jmax(1, preview.getWidth()))) * nSamp));
                        const float h = std::abs(data[idx]) * maxH;
                        g.drawVerticalLine(preview.getX() + px, midY - h, midY + h);
                    }
                }
                else if (lane->type == LaneType::tracker)
                {
                    g.setColour(col.withAlpha(0.18f));
                    g.fillRoundedRectangle(preview.toFloat(), 2.0f);
                    g.setColour(textColour);
                    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
                    g.drawText("PAT " + juce::String(slot->pattern).paddedLeft('0', 2),
                               preview, juce::Justification::centred, false);
                }

                // Live looping progress bar sweep (relative to lane seqStartBeat so it matches playback)
                if (isActive && playing)
                {
                    const double loopLen = juce::jmax(1.0, slot->lengthBeats);
                    const double seqOrigin = lane->seqStartBeat.load(std::memory_order_relaxed);
                    const double elapsed = juce::jmax(0.0, posBeats - seqOrigin);
                    const double prog = std::fmod(elapsed, loopLen) / loopLen;
                    g.setColour(isRecCell ? recRed : (isQueuedStop ? queuedColour : col));
                    g.fillRect(static_cast<float>(cell.getX() + 2),
                               static_cast<float>(cell.getBottom() - 4),
                               static_cast<float>(cell.getWidth() - 4) * static_cast<float>(prog),
                               2.5f);
                }
            }
            else
            {
                g.setColour(isRecCell ? recRed.withAlpha(blinkOn ? 0.25f : 0.10f) : panel.withAlpha(0.65f));
                g.fillRoundedRectangle(cell.toFloat(), 4.0f);
                g.setColour(isRecCell ? recRed : (isSelected ? accent.withAlpha(0.75f) : lineColour.withAlpha(0.65f)));
                g.drawRoundedRectangle(cell.toFloat(), 4.0f, (isRecCell || isSelected) ? 1.5f : 1.0f);
            }

            // 1 | 2 | 3 | 4 iteration tabs + C auto-cycle button underneath MIDI/VST cells
            if (slot != nullptr && (lane->type == LaneType::midi || lane->type == LaneType::vst))
            {
                const int activeSeqIter = slot->iterationAutoCycle
                    ? (isActive && playing
                        ? Clip::cycleIterationForLoop(
                            static_cast<int>(std::floor(juce::jmax(0.0, posBeats - lane->seqStartBeat.load(std::memory_order_relaxed)) / juce::jmax(1.0, slot->lengthBeats))),
                            slot->iterationCycleMode)
                        : slot->selectedIteration)
                    : slot->selectedIteration;

                g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
                for (int it = 0; it < Clip::iterationCount; ++it)
                {
                    const auto tab = getCellIterBounds(i, s, it).toFloat();
                    if (tab.getWidth() < 4.0f)
                        continue;
                    const bool custom = slot->iterationCustom[static_cast<size_t>(it)];
                    const bool iterActive = (it == activeSeqIter);
                    g.setColour(custom ? col.withAlpha(0.55f) : panelRaised);
                    g.fillRoundedRectangle(tab, 2.0f);
                    g.setColour(iterActive ? accent : (custom ? col : lineColour));
                    g.drawRoundedRectangle(tab.reduced(0.5f), 2.0f, iterActive ? 1.4f : 0.9f);
                    g.setColour(iterActive ? textColour : (custom ? textColour : dimText));
                    g.drawText(juce::String(it + 1), tab.toNearestInt(), juce::Justification::centred, false);
                }

                const auto cycR = getCellCycleBounds(i, s).toFloat();
                const bool cycOn = slot->iterationAutoCycle;
                g.setColour(cycOn ? accent.darker(0.25f) : panelRaised);
                g.fillRoundedRectangle(cycR, 2.0f);
                g.setColour(cycOn ? accent : lineColour);
                g.drawRoundedRectangle(cycR.reduced(0.5f), 2.0f, 1.0f);
                g.setColour(cycOn ? juce::Colour(0xff0d1014) : dimText);
                const juce::String cycLabel = !cycOn ? "C" : (slot->iterationCycleMode == 1 ? "ALT" : "1-4");
                g.setFont(juce::FontOptions(7.0f, juce::Font::bold));
                g.drawText(cycLabel, cycR.toNearestInt(), juce::Justification::centred, false);
            }

            // Compact quick-record button (R) on Audio / MIDI / VST cells
            if (lane->type != LaneType::tracker)
            {
                const auto recR = getCellRecBounds(i, s);
                g.setColour(isRecCell ? (blinkOn ? recRed : recRed.darker(0.35f))
                                      : background.withAlpha(0.72f));
                g.fillRoundedRectangle(recR.toFloat(), 3.0f);
                g.setColour(isRecCell ? juce::Colours::white : recRed.brighter(0.2f));
                g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
                g.drawText(isRecCell ? "R*" : "R", recR, juce::Justification::centred, false);
            }

            if (i == dragHoverLane && s == dragHoverSlot)
            {
                if (cellDragActive)
                {
                    auto* srcLane = engine.getLane(cellDragSrcLane);
                    const bool sameType = (srcLane != nullptr && srcLane->type == lane->type);
                    const bool sameCell = (i == cellDragSrcLane && s == cellDragSrcSlot);
                    const bool copyMode = juce::ModifierKeys::currentModifiers.isCommandDown()
                                       || juce::ModifierKeys::currentModifiers.isCtrlDown();
                    const bool hasTarget = (lane->getSequenceSlot(s) != nullptr);
                    const juce::Colour hi = (sameType && !sameCell) ? accent : juce::Colour(0xffe06c75);
                    if (!sameCell)
                    {
                        g.setColour(hi.withAlpha(0.22f));
                        g.fillRoundedRectangle(cell.toFloat().reduced(1.5f), 4.0f);
                        g.setColour(hi);
                        g.drawRoundedRectangle(cell.toFloat().reduced(1.5f), 4.0f, 2.0f);
                        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
                        const juce::String label = !sameType ? "TYPE MISMATCH"
                                                 : copyMode ? "COPY"
                                                 : hasTarget ? "SWAP" : "MOVE";
                        g.drawText(label, cell.reduced(4), juce::Justification::centred, false);
                    }
                }
                else
                {
                    const bool ok = (lane->type == LaneType::audio);
                    const juce::Colour hi = ok ? accent : juce::Colour(0xffe06c75);
                    g.setColour(hi.withAlpha(0.22f));
                    g.fillRoundedRectangle(cell.toFloat().reduced(1.5f), 4.0f);
                    g.setColour(hi);
                    g.drawRoundedRectangle(cell.toFloat().reduced(1.5f), 4.0f, 2.0f);
                    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
                    g.drawText(ok ? "DROP AUDIO" : "AUDIO LANE ONLY",
                               cell.reduced(4), juce::Justification::centred, false);
                }
            }
        }
    }

    if (cellDragActive)
    {
        if (auto src = engine.getSequenceSlot(cellDragSrcLane, cellDragSrcSlot))
        {
            const juce::Rectangle<int> ghost(cellDragPos.x - 52, cellDragPos.y - 16, 104, 32);
            g.setColour(panelRaised.withAlpha(0.88f));
            g.fillRoundedRectangle(ghost.toFloat(), 5.0f);
            g.setColour(accent);
            g.drawRoundedRectangle(ghost.toFloat(), 5.0f, 1.5f);
            g.setColour(textColour);
            g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            const juce::String title = src->name.isNotEmpty()
                ? src->name
                : ("Slot " + juce::String(cellDragSrcSlot + 1));
            g.drawText(title, ghost.reduced(6, 2), juce::Justification::centred, true);
        }
    }
}

namespace
{
bool isSupportedSequenceAudioFile(const juce::String& path)
{
    const auto ext = juce::File(path).getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac"
        || ext == ".ogg" || ext == ".mp3" || ext == ".m4a" || ext == ".caf" || ext == ".wma";
}
} // namespace

static juce::String extractSeqSampleDragPath(const juce::var& desc)
{
    if (!desc.isString())
        return {};
    const auto s = desc.toString();
    if (!s.startsWith("fks-sample:"))
        return {};
    return s.fromFirstOccurrenceOf("fks-sample:", false, false);
}

bool SequencesView::isInterestedInDragSource(const SourceDetails& details)
{
    const auto path = extractSeqSampleDragPath(details.description);
    return path.isNotEmpty() && isSupportedSequenceAudioFile(path);
}

void SequencesView::itemDragEnter(const SourceDetails& details)
{
    itemDragMove(details);
}

void SequencesView::itemDragMove(const SourceDetails& details)
{
    const auto path = extractSeqSampleDragPath(details.description);
    if (path.isEmpty())
    {
        fileDragExit({});
        return;
    }
    fileDragMove({ path }, details.localPosition.x, details.localPosition.y);
}

void SequencesView::itemDragExit(const SourceDetails&)
{
    fileDragExit({});
}

void SequencesView::itemDropped(const SourceDetails& details)
{
    const auto path = extractSeqSampleDragPath(details.description);
    if (path.isEmpty())
    {
        fileDragExit({});
        return;
    }
    filesDropped({ path }, details.localPosition.x, details.localPosition.y);
}

bool SequencesView::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
        if (isSupportedSequenceAudioFile(f))
            return true;
    return false;
}

void SequencesView::fileDragMove(const juce::StringArray&, int x, int y)
{
    int foundLane = -1;
    int foundSlot = -1;
    const int nLanes = engine.getNumLanes();
    const int nScenes = engine.getNumScenes();
    const auto clipArea = getClipAreaBounds();
    if (clipArea.contains(x, y))
    {
        for (int i = 0; i < nLanes && foundLane < 0; ++i)
        {
            auto* lane = engine.getLane(i);
            if (lane == nullptr || lane->type != LaneType::audio)
                continue;
            for (int s = 0; s < nScenes; ++s)
            {
                if (getCellBounds(i, s).contains(x, y))
                {
                    foundLane = i;
                    foundSlot = s;
                    break;
                }
            }
        }
    }
    if (foundLane != dragHoverLane || foundSlot != dragHoverSlot)
    {
        dragHoverLane = foundLane;
        dragHoverSlot = foundSlot;
        repaint();
    }
}

void SequencesView::fileDragExit(const juce::StringArray&)
{
    if (dragHoverLane != -1 || dragHoverSlot != -1)
    {
        dragHoverLane = -1;
        dragHoverSlot = -1;
        repaint();
    }
}

void SequencesView::filesDropped(const juce::StringArray& files, int x, int y)
{
    fileDragMove(files, x, y);
    const int laneIdx = dragHoverLane;
    const int startSlot = dragHoverSlot;
    dragHoverLane = -1;
    dragHoverSlot = -1;

    if (laneIdx < 0 || startSlot < 0)
    {
        repaint();
        return;
    }

    auto* lane = engine.getLane(laneIdx);
    if (lane == nullptr || lane->type != LaneType::audio)
    {
        repaint();
        return;
    }

    juce::StringArray audioFiles;
    for (const auto& f : files)
        if (isSupportedSequenceAudioFile(f))
            audioFiles.add(f);

    if (audioFiles.isEmpty())
    {
        repaint();
        return;
    }

    engine.pushUndoSnapshot();
    int targetSlot = startSlot;
    int lastLoadedSlot = -1;
    for (const auto& path : audioFiles)
    {
        if (targetSlot >= maxSequenceSlots)
            break;
        while (targetSlot >= engine.getNumScenes() && engine.getNumScenes() < maxSequenceSlots)
            engine.addScene();
        if (engine.loadSequenceAudio(laneIdx, targetSlot, juce::File(path)))
        {
            lastLoadedSlot = targetSlot;
            ++targetSlot;
        }
    }

    if (lastLoadedSlot >= 0)
    {
        updateScrollBar();
        selectSlot(laneIdx, startSlot);
    }
    repaint();
}

void SequencesView::resized()
{
    auto top = getLocalBounds().removeFromTop(topBarHeight).reduced(10, 6);
    hintLabel.setBounds(top.removeFromLeft(220));
    top.removeFromLeft(6);
    addSceneBtn.setBounds(top.removeFromLeft(30));
    top.removeFromLeft(4);
    removeSceneBtn.setBounds(top.removeFromLeft(30));
    top.removeFromLeft(10);
    seqUndoBtn.setBounds(top.removeFromLeft(30));
    top.removeFromLeft(4);
    seqRedoBtn.setBounds(top.removeFromLeft(30));
    top.removeFromLeft(10);
    addLaneBtn.setBounds(top.removeFromLeft(90));

    stopAllBtn.setBounds(top.removeFromRight(84));
    top.removeFromRight(8);
    quantBox.setBounds(top.removeFromRight(92));
    top.removeFromRight(4);
    quantLabel.setBounds(top.removeFromRight(52));

    const int activeH = getActiveEditorHeight();
    auto bottom = getLocalBounds().removeFromBottom(activeH);
    if (editorPanel != nullptr)
        editorPanel->setBounds(bottom);
    seqPianoRoll.setBounds(bottom);

    auto scrollRow = getLocalBounds().withTrimmedBottom(activeH).removeFromBottom(hScrollHeight);
    hScrollBar.setBounds(scrollRow.withTrimmedLeft(gridPad + laneHeaderWidth).withTrimmedRight(gridPad));
    updateScrollBar();
}

void SequencesView::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const float delta = (std::abs(wheel.deltaX) > 0.001f) ? wheel.deltaX : (wheel.deltaY * 0.8f);
    if (std::abs(delta) < 0.001f)
        return;
    const auto clipArea = getClipAreaBounds();
    const int nScenes = juce::jmax(1, engine.getNumScenes());
    const int maxScroll = juce::jmax(0, nScenes * getSceneColumnWidth() - clipArea.getWidth());
    scrollX = juce::jlimit(0, maxScroll, scrollX - static_cast<int>(std::round(delta * 180.0f)));
    hScrollBar.setCurrentRangeStart(static_cast<double>(scrollX), juce::dontSendNotification);
    repaint();
}

bool SequencesView::keyPressed(const juce::KeyPress& key)
{
    if (key.getModifiers().isShiftDown() && !key.getModifiers().isCommandDown()
        && (key.getKeyCode() == 'V' || key.getKeyCode() == 'v' || key.getTextCharacter() == 'V' || key.getTextCharacter() == 'v'))
    {
        if (hasSelection)
        {
            const int targetSlot = selectedSlot + 1;
            if (targetSlot < maxSequenceSlots)
            {
                if (targetSlot >= engine.getNumScenes())
                    engine.addScene();
                if (engine.copySequenceToClipboard(selectedLane, selectedSlot))
                {
                    engine.pasteClipboardToSequence(selectedLane, targetSlot);
                    selectedSlot = targetSlot;
                    if (editorPanel != nullptr)
                        editorPanel->refreshFromSelection();
                    repaint();
                    return true;
                }
            }
        }
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        if (hasSelection)
        {
            clearSelectedSlot();
            return true;
        }
    }
    if (key == juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0))
    {
        if (hasSelection && engine.copySequenceToClipboard(selectedLane, selectedSlot))
            return true;
    }
    if (key == juce::KeyPress('v', juce::ModifierKeys::commandModifier, 0))
    {
        if (hasSelection && engine.hasClipClipboard())
        {
            engine.pasteClipboardToSequence(selectedLane, selectedSlot);
            if (editorPanel != nullptr)
                editorPanel->refreshFromSelection();
            repaint();
            return true;
        }
    }
    if (key == juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0))
    {
        performUndo();
        return true;
    }
    if (key == juce::KeyPress('y', juce::ModifierKeys::commandModifier, 0)
        || key == juce::KeyPress('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0))
    {
        performRedo();
        return true;
    }
    return false;
}

void SequencesView::clearSelectedSlot()
{
    if (!hasSelection)
        return;
    auto* lane = engine.getLane(selectedLane);
    if (lane == nullptr || lane->getSequenceSlot(selectedSlot) == nullptr)
        return;
    engine.pushUndoSnapshot();
    engine.clearSequenceSlot(selectedLane, selectedSlot);
    if (editorPanel != nullptr)
        editorPanel->refreshFromSelection();
    repaint();
}

void SequencesView::performUndo()
{
    if (!engine.undo())
        return;
    lanesChanged();
}

void SequencesView::performRedo()
{
    if (!engine.redo())
        return;
    lanesChanged();
}

void SequencesView::mouseDown(const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto clipArea = getClipAreaBounds();
    const int nScenes = engine.getNumScenes();

    // Scene header launch / menu
    if (clipArea.contains(e.x, clipArea.getY()) || (e.x >= clipArea.getX() && e.x <= clipArea.getRight()))
    {
        for (int s = 0; s < nScenes; ++s)
        {
            if (getSceneHeaderBounds(s).contains(e.getPosition()))
            {
                if (e.mods.isRightButtonDown())
                {
                    showSceneContextMenu(s);
                    return;
                }
                const auto stopHit = juce::Rectangle<int>(getSceneHeaderBounds(s).getRight() - 22,
                                                            getSceneHeaderBounds(s).getY(),
                                                            22,
                                                            getSceneHeaderBounds(s).getHeight());
                if (stopHit.contains(e.getPosition()))
                    engine.stopScene(s);
                else
                    engine.triggerScene(s);
                if (editorPanel != nullptr)
                    editorPanel->refreshFromSelection();
                repaint();
                return;
            }
        }
    }

    const int laneCount = engine.getNumLanes();
    for (int i = 0; i < laneCount; ++i)
    {
        auto* lane = engine.getLane(i);
        if (lane == nullptr)
            continue;

        if (e.mods.isRightButtonDown() && getLaneHeaderBounds(i).contains(e.getPosition()))
        {
            juce::PopupMenu lmenu;
            lmenu.addItem(1, "Rename Lane...");
            lmenu.showMenuAsync(juce::PopupMenu::Options(), [this, i](int r)
            {
                if (r != 1)
                    return;
                auto* l = engine.getLane(i);
                if (l == nullptr)
                    return;
                auto* aw = new juce::AlertWindow("Rename Lane", "Enter a new name for this lane:", juce::MessageBoxIconType::NoIcon);
                aw->addTextEditor("name", l->name, "Lane name:");
                aw->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
                aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
                aw->enterModalState(true, juce::ModalCallbackFunction::create([this, i, aw](int ok)
                {
                    if (ok == 1)
                    {
                        if (auto* target = engine.getLane(i))
                        {
                            const auto newName = aw->getTextEditorContents("name").trim();
                            if (newName.isNotEmpty())
                            {
                                engine.pushUndoSnapshot();
                                target->name = newName;
                                engine.markDirty();
                                repaint();
                            }
                        }
                    }
                }), true);
            });
            return;
        }
        if (getLaneIoBounds(i).contains(e.getPosition()))
        {
            showLaneIoMenu(i);
            return;
        }
        if (getLaneStopBounds(i).contains(e.getPosition()))
        {
            engine.stopLaneSequence(i);
            if (editorPanel != nullptr)
                editorPanel->refreshFromSelection();
            repaint();
            return;
        }
        if (getLaneMuteBounds(i).contains(e.getPosition()))
        {
            lane->mute.store(!lane->mute.load());
            engine.markDirty();
            repaint();
            return;
        }
        if (getLaneSoloBounds(i).contains(e.getPosition()))
        {
            lane->solo.store(!lane->solo.load());
            engine.markDirty();
            repaint();
            return;
        }
        if (getLaneHeaderBounds(i).contains(e.getPosition()))
        {
            const int targetSlot = (selectedLane == i && hasSelection && selectedSlot >= 0 && selectedSlot < nScenes)
                                       ? selectedSlot
                                       : juce::jmax(0, engine.getActiveSequenceSlot(i));
            selectSlot(i, targetSlot);
            if (lane->type == LaneType::midi || lane->type == LaneType::vst)
                openFullPianoRoll(i, targetSlot);
            repaint();
            return;
        }

        if (e.x >= clipArea.getX() && e.x <= clipArea.getRight())
        {
            for (int s = 0; s < nScenes; ++s)
            {
                if (lane->type == LaneType::midi || lane->type == LaneType::vst)
                {
                    if (auto slotPtr = lane->getSequenceSlot(s))
                    {
                        if (getCellCycleBounds(i, s).contains(e.getPosition()))
                        {
                            SequenceSlot updated = *slotPtr;
                            if (!updated.iterationAutoCycle)
                            {
                                updated.iterationAutoCycle = true;
                                updated.iterationCycleMode = 0; // Main -> 1 -> 2 -> 3 -> 4
                            }
                            else if (updated.iterationCycleMode == 0)
                            {
                                updated.iterationCycleMode = 1; // Main -> 1 -> Main -> 2 -> Main -> 3 -> Main -> 4
                            }
                            else
                            {
                                updated.iterationAutoCycle = false;
                                updated.iterationCycleMode = 0;
                            }
                            engine.setSequenceSlot(i, s, std::move(updated));
                            selectSlot(i, s);
                            engine.markDirty();
                            repaint();
                            return;
                        }
                        for (int it = 0; it < Clip::iterationCount; ++it)
                        {
                            if (getCellIterBounds(i, s, it).contains(e.getPosition()))
                            {
                                SequenceSlot updated = *slotPtr;
                                updated.selectedIteration = (updated.selectedIteration == it && !updated.iterationAutoCycle) ? -1 : it;
                                updated.iterationAutoCycle = false;
                                engine.setSequenceSlot(i, s, std::move(updated));
                                selectSlot(i, s);
                                engine.markDirty();
                                repaint();
                                return;
                            }
                        }
                    }
                }
                if (getCellBounds(i, s).contains(e.getPosition()))
                {
                    if (e.mods.isRightButtonDown())
                    {
                        selectSlot(i, s);
                        showSlotContextMenu(i, s);
                        return;
                    }
                    if (lane->type != LaneType::tracker && getCellRecBounds(i, s).contains(e.getPosition()))
                    {
                        engine.toggleSequenceRecord(i, s);
                        selectSlot(i, s);
                        repaint();
                        return;
                    }
                    if (getCellPlayBounds(i, s).contains(e.getPosition()) && lane->getSequenceSlot(s) != nullptr)
                    {
                        engine.triggerSequence(i, s);
                        selectSlot(i, s);
                        repaint();
                        return;
                    }
                    selectSlot(i, s);
                    if (lane->getSequenceSlot(s) != nullptr)
                    {
                        cellDragPending = true;
                        cellDragActive = false;
                        cellDragSrcLane = i;
                        cellDragSrcSlot = s;
                        cellDragStart = e.getPosition();
                        cellDragPos = e.getPosition();
                    }
                    return;
                }
            }
        }
    }
}

void SequencesView::mouseDrag(const juce::MouseEvent& e)
{
    if (!cellDragPending && !cellDragActive)
        return;

    cellDragPos = e.getPosition();
    if (cellDragPending && e.getPosition().getDistanceFrom(cellDragStart) >= 6)
    {
        cellDragPending = false;
        cellDragActive = true;
    }

    if (!cellDragActive)
        return;

    int foundLane = -1;
    int foundSlot = -1;
    const auto clipArea = getClipAreaBounds();
    if (e.x >= clipArea.getX() && e.x <= clipArea.getRight())
    {
        const int laneCount = engine.getNumLanes();
        const int nScenes = engine.getNumScenes();
        for (int i = 0; i < laneCount && foundLane < 0; ++i)
        {
            for (int s = 0; s < nScenes; ++s)
            {
                if (getCellBounds(i, s).contains(e.getPosition()))
                {
                    foundLane = i;
                    foundSlot = s;
                    break;
                }
            }
        }
    }

    dragHoverLane = foundLane;
    dragHoverSlot = foundSlot;
    repaint();
}

void SequencesView::mouseUp(const juce::MouseEvent& e)
{
    const bool wasDragging = cellDragActive;
    const int srcL = cellDragSrcLane;
    const int srcS = cellDragSrcSlot;
    const int dstL = dragHoverLane;
    const int dstS = dragHoverSlot;

    cellDragPending = false;
    cellDragActive = false;
    cellDragSrcLane = -1;
    cellDragSrcSlot = -1;

    if (wasDragging)
    {
        dragHoverLane = -1;
        dragHoverSlot = -1;
        if (dstL >= 0 && dstS >= 0 && !(dstL == srcL && dstS == srcS))
        {
            auto* srcLane = engine.getLane(srcL);
            auto* dstLane = engine.getLane(dstL);
            if (srcLane != nullptr && dstLane != nullptr && srcLane->type == dstLane->type)
            {
                auto srcData = engine.getSequenceSlot(srcL, srcS);
                if (srcData != nullptr)
                {
                    const bool copyMode = e.mods.isCommandDown() || e.mods.isCtrlDown();
                    auto dstData = engine.getSequenceSlot(dstL, dstS);
                    if (dstData != nullptr)
                    {
                        const bool canMerge = (dstLane->type == LaneType::midi || dstLane->type == LaneType::vst || dstLane->type == LaneType::tracker);
                        juce::PopupMenu menu;
                        menu.addItem(1, "Merge", canMerge);
                        menu.addItem(2, "Replace");
                        menu.addSeparator();
                        menu.addItem(3, "Cancel");

                        juce::Component::SafePointer<SequencesView> safe(this);
                        menu.showMenuAsync(juce::PopupMenu::Options(), [safe, srcL, srcS, dstL, dstS, srcData, dstData, copyMode](int choice)
                        {
                            if (safe == nullptr || choice == 0 || choice == 3)
                                return;
                            auto* dl = safe->engine.getLane(dstL);
                            if (dl == nullptr)
                                return;

                            safe->engine.pushUndoSnapshot();
                            if (choice == 1) // Merge
                            {
                                SequenceSlot merged = *dstData;
                                if (dl->type == LaneType::midi || dl->type == LaneType::vst)
                                {
                                    merged.midiNotes = mergeSeqMidiNotes(dstData->midiNotes, srcData->midiNotes);
                                    merged.lengthBeats = juce::jmax(dstData->lengthBeats, srcData->lengthBeats);
                                }
                                else if (dl->type == LaneType::tracker && dl->processor != nullptr)
                                {
                                    merged.pattern = mergeSeqTrackerPatterns(*dl->processor, dstData->pattern, srcData->pattern);
                                    merged.lengthBeats = juce::jmax(dstData->lengthBeats, srcData->lengthBeats);
                                }
                                safe->engine.setSequenceSlot(dstL, dstS, merged);
                                if (!copyMode)
                                    safe->engine.clearSequenceSlot(srcL, srcS);
                            }
                            else if (choice == 2) // Replace
                            {
                                safe->engine.setSequenceSlot(dstL, dstS, *srcData);
                                if (!copyMode)
                                    safe->engine.clearSequenceSlot(srcL, srcS);
                            }
                            safe->engine.markDirty();
                            safe->selectSlot(dstL, dstS);
                            safe->repaint();
                        });
                    }
                    else
                    {
                        engine.pushUndoSnapshot();
                        engine.setSequenceSlot(dstL, dstS, *srcData);
                        if (!copyMode)
                            engine.clearSequenceSlot(srcL, srcS);
                        engine.markDirty();
                        selectSlot(dstL, dstS);
                    }
                }
            }
        }
        repaint();
    }
}

void SequencesView::mouseDoubleClick(const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto clipArea = getClipAreaBounds();
    if (e.x < clipArea.getX() || e.x > clipArea.getRight())
        return;

    const int nScenes = engine.getNumScenes();
    const int laneCount = engine.getNumLanes();
    for (int i = 0; i < laneCount; ++i)
    {
        auto* lane = engine.getLane(i);
        if (lane == nullptr)
            continue;
        for (int s = 0; s < nScenes; ++s)
        {
            if (getCellBounds(i, s).contains(e.getPosition()))
            {
                selectSlot(i, s);
                // Double-click play button switches the cell immediately (bypasses quantize)
                if (getCellPlayBounds(i, s).contains(e.getPosition()) && lane->getSequenceSlot(s) != nullptr)
                    engine.triggerSequenceImmediate(i, s);
                else if (lane->type == LaneType::audio)
                    openAudioChooser(i, s);
                else if (lane->type == LaneType::midi || lane->type == LaneType::vst)
                    openFullPianoRoll(i, s);
                else if (lane->type == LaneType::tracker)
                {
                    if (lane->getSequenceSlot(s) == nullptr)
                        createDefaultSlot(i, s);
                    if (auto slot = lane->getSequenceSlot(s); slot != nullptr && onOpenTrackerClip)
                        onOpenTrackerClip(i, slot->pattern, slot->selectedIteration);
                }
                else if (lane->getSequenceSlot(s) == nullptr)
                    createDefaultSlot(i, s);
                else
                    engine.triggerSequenceImmediate(i, s);

                if (editorPanel != nullptr)
                    editorPanel->refreshFromSelection();
                repaint();
                return;
            }
        }
    }
}

void SequencesView::selectSlot(int laneIdx, int slotIdx)
{
    selectedLane = laneIdx;
    selectedSlot = slotIdx;
    hasSelection = true;
    if (showingFullPianoRoll)
    {
        auto* lane = engine.getLane(laneIdx);
        if (lane != nullptr && (lane->type == LaneType::midi || lane->type == LaneType::vst))
        {
            if (lane->getSequenceSlot(slotIdx) == nullptr)
                createDefaultSlot(laneIdx, slotIdx);
            seqPianoRoll.setTargetSequenceSlot(laneIdx, slotIdx);
        }
        else
        {
            showingFullPianoRoll = false;
            seqPianoRoll.setVisible(false);
            if (editorPanel != nullptr)
                editorPanel->setVisible(false);
            if (onPianoRollToggled) onPianoRollToggled(false);
            resized();
        }
    }
    if (editorPanel != nullptr)
        editorPanel->refreshFromSelection();
    repaint();
}

void SequencesView::createDefaultSlot(int laneIdx, int slotIdx)
{
    auto* lane = engine.getLane(laneIdx);
    if (lane == nullptr)
        return;
    engine.pushUndoSnapshot();
    SequenceSlot slot;
    slot.hasContent = true;
    slot.lengthBeats = 16.0;
    if (lane->type == LaneType::tracker)
    {
        slot.pattern = slotIdx % FrankensteinAudioProcessor::patternCount;
        slot.name = "PAT " + juce::String(slot.pattern).paddedLeft('0', 2);
    }
    else
    {
        slot.name = "SEQ " + juce::String(slotIdx + 1);
    }
    engine.setSequenceSlot(laneIdx, slotIdx, std::move(slot));
}

void SequencesView::openAudioChooser(int laneIdx, int slotIdx)
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Load Audio Sample for Sequence Slot",
        juce::File(),
        "*.wav;*.aiff;*.aif;*.flac;*.ogg;*.mp3");
    const auto chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    juce::Component::SafePointer<SequencesView> safe(this);
    fileChooser->launchAsync(chooserFlags, [safe, laneIdx, slotIdx](const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;
        const auto f = fc.getResult();
        if (f.existsAsFile())
        {
            safe->engine.pushUndoSnapshot();
            safe->engine.loadSequenceAudio(laneIdx, slotIdx, f);
            safe->selectSlot(laneIdx, slotIdx);
            safe->repaint();
        }
    });
}

void SequencesView::showLaneIoMenu(int laneIdx)
{
    auto* lane = engine.getLane(laneIdx);
    if (lane == nullptr)
        return;

    const auto inDevs = juce::MidiInput::getAvailableDevices();
    const auto outDevs = juce::MidiOutput::getAvailableDevices();
    const int numIn = juce::jlimit(2, 32, engine.getAvailableAudioInputChannels());
    const int curAudioCh = lane->audioInputChannel.load();
    const bool curAudioSt = lane->audioInputStereo.load();
    const int curMidiInCh = lane->midiInChannel.load();
    const int curMidiOutCh = lane->midiOutChannel.load();
    const int curTarget = lane->midiTargetLane.load();
    const int curRouteCh = lane->midiRouteChannel.load();
    const bool curMon = lane->inputMonitor.load();

    juce::PopupMenu menu;

    juce::PopupMenu midiInMenu;
    midiInMenu.addItem(100, "Off", true, lane->midiInId.isEmpty());
    for (int d = 0; d < inDevs.size(); ++d)
        midiInMenu.addItem(101 + d, inDevs[d].name, true, lane->midiInId == inDevs[d].identifier);
    menu.addSubMenu("MIDI In", midiInMenu);

    juce::PopupMenu midiInChMenu;
    midiInChMenu.addItem(200, "ALL", true, curMidiInCh == 0);
    for (int ch = 1; ch <= 16; ++ch)
        midiInChMenu.addItem(200 + ch, "Ch " + juce::String(ch), true, curMidiInCh == ch);
    menu.addSubMenu("MIDI In Channel", midiInChMenu);

    juce::PopupMenu midiOutMenu;
    midiOutMenu.addItem(300, "Off", true, lane->midiOutId.isEmpty());
    for (int d = 0; d < outDevs.size(); ++d)
        midiOutMenu.addItem(301 + d, outDevs[d].name, true, lane->midiOutId == outDevs[d].identifier);
    menu.addSubMenu("MIDI Out", midiOutMenu);

    juce::PopupMenu midiOutChMenu;
    for (int ch = 1; ch <= 16; ++ch)
        midiOutChMenu.addItem(400 + ch, "Ch " + juce::String(ch), true, curMidiOutCh == ch);
    menu.addSubMenu("MIDI Out Channel", midiOutChMenu);

    juce::PopupMenu targetMenu;
    targetMenu.addItem(500, "None", true, curTarget < 0);
    for (int li = 0; li < engine.getNumLanes(); ++li)
    {
        if (li == laneIdx)
            continue;
        if (auto* tl = engine.getLane(li); tl != nullptr && (tl->type == LaneType::midi || tl->type == LaneType::vst))
            targetMenu.addItem(501 + li, tl->name, true, curTarget == li);
    }
    menu.addSubMenu("MIDI Target Lane", targetMenu);

    juce::PopupMenu routeChMenu;
    routeChMenu.addItem(600, "ALL", true, curRouteCh == 0);
    for (int ch = 1; ch <= 16; ++ch)
        routeChMenu.addItem(600 + ch, "Ch " + juce::String(ch), true, curRouteCh == ch);
    menu.addSubMenu("MIDI Route Channel", routeChMenu);

    menu.addSeparator();

    juce::PopupMenu audioInMenu;
    audioInMenu.addItem(700, "Off", true, curAudioCh < 0);
    for (int ch = 0; ch < numIn; ++ch)
        audioInMenu.addItem(710 + ch, "In " + juce::String(ch + 1), true, !curAudioSt && curAudioCh == ch);
    for (int ch = 0; ch + 1 < numIn; ch += 2)
        audioInMenu.addItem(800 + ch, "In " + juce::String(ch + 1) + "+" + juce::String(ch + 2), true, curAudioSt && curAudioCh == ch);
    menu.addSubMenu("Audio In", audioInMenu);

    menu.addItem(900, "Input Monitor", true, curMon);

    menu.showMenuAsync(juce::PopupMenu::Options(), [this, laneIdx, inDevs, outDevs, curMon](int r)
    {
        if (r == 0 || engine.getLane(laneIdx) == nullptr)
            return;
        engine.pushUndoSnapshot();
        if (r == 100)
            engine.setLaneMidiInput(laneIdx, {});
        else if (r >= 101 && r < 101 + inDevs.size())
            engine.setLaneMidiInput(laneIdx, inDevs[r - 101].identifier);
        else if (r >= 200 && r <= 216)
            engine.setLaneMidiInputChannel(laneIdx, r - 200);
        else if (r == 300)
            engine.setLaneMidiOutput(laneIdx, {});
        else if (r >= 301 && r < 301 + outDevs.size())
            engine.setLaneMidiOutput(laneIdx, outDevs[r - 301].identifier);
        else if (r >= 401 && r <= 416)
            engine.setLaneMidiOutputChannel(laneIdx, r - 400);
        else if (r == 500)
            engine.setLaneMidiTarget(laneIdx, -1);
        else if (r >= 501 && r < 501 + maxLanes)
            engine.setLaneMidiTarget(laneIdx, r - 501);
        else if (r >= 600 && r <= 616)
            engine.setLaneMidiRouteChannel(laneIdx, r - 600);
        else if (r == 700)
            engine.setLaneAudioInput(laneIdx, -1, false);
        else if (r >= 710 && r < 742)
            engine.setLaneAudioInput(laneIdx, r - 710, false);
        else if (r >= 800 && r < 832)
            engine.setLaneAudioInput(laneIdx, r - 800, true);
        else if (r == 900)
            engine.setLaneInputMonitor(laneIdx, !curMon);
        engine.markDirty();
        repaint();
    });
}

void SequencesView::showSceneContextMenu(int slotIdx)
{
    juce::PopupMenu menu;
    menu.addItem(1, "Launch " + engine.getSceneName(slotIdx));
    menu.addItem(4, "Rename Scene...");
    menu.addItem(2, "Add New Scene", engine.getNumScenes() < maxSequenceSlots);
    menu.addSeparator();
    menu.addItem(3, "Delete " + engine.getSceneName(slotIdx), engine.getNumScenes() > 1);

    menu.showMenuAsync(juce::PopupMenu::Options(), [this, slotIdx](int r)
    {
        if (r == 1)
            engine.triggerScene(slotIdx);
        else if (r == 2)
            engine.addScene();
        else if (r == 3)
            engine.removeScene(slotIdx);
        else if (r == 4)
        {
            auto* aw = new juce::AlertWindow("Rename Scene", "Enter a new name for this scene:", juce::MessageBoxIconType::NoIcon);
            aw->addTextEditor("name", engine.getSceneName(slotIdx), "Scene name:");
            aw->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
            aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
            aw->enterModalState(true, juce::ModalCallbackFunction::create([this, slotIdx, aw](int ok)
            {
                if (ok == 1)
                {
                    engine.pushUndoSnapshot();
                    engine.setSceneName(slotIdx, aw->getTextEditorContents("name"));
                    repaint();
                }
            }), true);
            return;
        }
        lanesChanged();
    });
}

void SequencesView::showSlotContextMenu(int laneIdx, int slotIdx)
{
    auto* lane = engine.getLane(laneIdx);
    if (lane == nullptr)
        return;
    const auto slot = lane->getSequenceSlot(slotIdx);
    const bool hasSlot = (slot != nullptr && (slot->hasContent || !slot->midiNotes.empty() || slot->audioData != nullptr));
    const bool isActive = (lane->activeSeqSlot.load() == slotIdx);
    const int nScenes = engine.getNumScenes();

    juce::PopupMenu menu;
    menu.addItem(1, isActive ? "Stop Slot" : "Play Slot", hasSlot);
    menu.addSeparator();
    if (lane->type == LaneType::audio)
        menu.addItem(2, "Load Audio File...");
    else if (lane->type == LaneType::tracker)
    {
        menu.addItem(2, hasSlot ? "Cycle Pattern" : "Create Tracker Slot");
        if (lane->processor != nullptr)
        {
            auto trackerPatternHasContent = [](FrankensteinAudioProcessor& proc, int pattern) -> bool
            {
                const int len = proc.getPatternLength();
                for (int ch = 0; ch < FrankensteinAudioProcessor::channelCount; ++ch)
                {
                    for (int row = 0; row < len; ++row)
                    {
                        const auto cell = proc.getCell(pattern, ch, row);
                        if (cell.note >= 0 || cell.command.command != FrankensteinAudioProcessor::CmdNone)
                            return true;
                    }
                }
                return false;
            };

            juce::PopupMenu placeMenu;
            juce::PopupMenu& targetMenu = hasSlot ? placeMenu : menu;
            if (!hasSlot)
                menu.addSeparator();
            int added = 0;
            for (int p = 0; p < FrankensteinAudioProcessor::patternCount; ++p)
            {
                if (!trackerPatternHasContent(*lane->processor, p))
                    continue;
                targetMenu.addItem(100 + p, "Place Cell " + juce::String(p).paddedLeft('0', 2), true,
                                   hasSlot && slot->pattern == p);
                ++added;
            }
            if (added == 0)
                targetMenu.addItem(99, "No cells with pattern info", false);
            if (hasSlot)
                menu.addSubMenu("Change Cell", placeMenu);
        }
    }
    else
        menu.addItem(2, hasSlot ? "Edit Notes Below" : "Create MIDI Cell");

    if (hasSlot)
    {
        juce::PopupMenu lenMenu;
        lenMenu.addItem(10, "1 Bar (4 beats)");
        lenMenu.addItem(11, "2 Bars (8 beats)");
        lenMenu.addItem(12, "4 Bars (16 beats)");
        lenMenu.addItem(13, "8 Bars (32 beats)");
        lenMenu.addItem(14, "16 Bars (64 beats)");
        menu.addSubMenu("Length", lenMenu);

        if (lane->type == LaneType::audio)
        {
            menu.addItem(20, "Tempo Sync", true, slot->syncToTempo);
            menu.addItem(21, "Reverse", true, slot->reverse);
        }
        if (lane->type == LaneType::midi || lane->type == LaneType::vst || lane->type == LaneType::tracker)
            menu.addItem(75, "PG-Infusion (4 Iterations)");
        menu.addItem(60, "Rename Cell...");
        menu.addItem(30, "Duplicate Right", slotIdx + 1 < nScenes);
        menu.addItem(50, "Copy Cell (Ctrl+C)");
        menu.addSeparator();
        menu.addItem(40, "Clear Slot (Del)");
    }
    menu.addItem(51, "Paste Cell (Ctrl+V)", engine.hasClipClipboard());

    menu.showMenuAsync(juce::PopupMenu::Options(), [this, laneIdx, slotIdx](int r)
    {
        auto* l = engine.getLane(laneIdx);
        if (l == nullptr || r == 0)
            return;
        if (r >= 100 && r < 100 + FrankensteinAudioProcessor::patternCount && l->type == LaneType::tracker)
        {
            const int chosenPat = r - 100;
            engine.pushUndoSnapshot();
            SequenceSlot s;
            if (auto ex = l->getSequenceSlot(slotIdx))
                s = *ex;
            s.hasContent = true;
            s.pattern = chosenPat;
            s.name = "PAT " + juce::String(chosenPat).paddedLeft('0', 2);
            if (s.lengthBeats <= 0.0)
                s.lengthBeats = 16.0;
            engine.setSequenceSlot(laneIdx, slotIdx, std::move(s));
            selectSlot(laneIdx, slotIdx);
            engine.markDirty();
            repaint();
            return;
        }
        if (r == 75)
        {
            const int bpb = juce::jmax(1, static_cast<int>(std::round(engine.getBeatsPerBar())));
            if (l->type == LaneType::tracker && l->processor != nullptr)
            {
                if (auto slot = l->getSequenceSlot(slotIdx); slot != nullptr && slot->hasContent)
                {
                    engine.pushUndoSnapshot();
                    engine.getPlasticGen().infuseTrackerCell(*l->processor, slot->pattern);
                    engine.markDirty();
                    repaint();
                }
            }
            else if (auto slot = l->getSequenceSlot(slotIdx); slot != nullptr && slot->hasContent)
            {
                SequenceSlot updated = *slot;
                if (engine.getPlasticGen().infuseSequenceSlot(updated, l->name, laneIdx, bpb))
                {
                    engine.pushUndoSnapshot();
                    engine.setSequenceSlot(laneIdx, slotIdx, std::move(updated));
                    engine.markDirty();
                    repaint();
                }
            }
            return;
        }
        if (r == 1)
        {
            engine.triggerSequence(laneIdx, slotIdx);
        }
        else if (r == 2)
        {
            if (l->type == LaneType::audio)
                openAudioChooser(laneIdx, slotIdx);
            else if (l->type == LaneType::midi || l->type == LaneType::vst)
                openFullPianoRoll(laneIdx, slotIdx);
            else if (l->getSequenceSlot(slotIdx) == nullptr)
                createDefaultSlot(laneIdx, slotIdx);
            else if (l->type == LaneType::tracker)
            {
                engine.pushUndoSnapshot();
                SequenceSlot s = *l->getSequenceSlot(slotIdx);
                s.pattern = (s.pattern + 1) % FrankensteinAudioProcessor::patternCount;
                s.name = "PAT " + juce::String(s.pattern).paddedLeft('0', 2);
                engine.setSequenceSlot(laneIdx, slotIdx, std::move(s));
            }
        }
        else if (r == 60)
        {
            if (auto ex = l->getSequenceSlot(slotIdx))
            {
                auto* aw = new juce::AlertWindow("Rename Cell", "Enter a new name for this cell:", juce::MessageBoxIconType::NoIcon);
                aw->addTextEditor("name", ex->name, "Cell name:");
                aw->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
                aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
                aw->enterModalState(true, juce::ModalCallbackFunction::create([this, laneIdx, slotIdx, aw](int ok)
                {
                    if (ok == 1)
                    {
                        if (auto* targetLane = engine.getLane(laneIdx))
                        {
                            if (auto existing = targetLane->getSequenceSlot(slotIdx))
                            {
                                engine.pushUndoSnapshot();
                                SequenceSlot updated = *existing;
                                updated.name = aw->getTextEditorContents("name").trim();
                                engine.setSequenceSlot(laneIdx, slotIdx, std::move(updated));
                                engine.markDirty();
                                repaint();
                            }
                        }
                    }
                }), true);
                return;
            }
        }
        else if (r >= 10 && r <= 14)
        {
            if (auto ex = l->getSequenceSlot(slotIdx))
            {
                engine.pushUndoSnapshot();
                static constexpr double bars[5] = { 4.0, 8.0, 16.0, 32.0, 64.0 };
                SequenceSlot s = *ex;
                s.lengthBeats = bars[static_cast<size_t>(r - 10)];
                engine.setSequenceSlot(laneIdx, slotIdx, std::move(s));
            }
        }
        else if (r == 20)
        {
            if (auto ex = l->getSequenceSlot(slotIdx))
            {
                engine.pushUndoSnapshot();
                SequenceSlot s = *ex;
                s.syncToTempo = !s.syncToTempo;
                engine.setSequenceSlot(laneIdx, slotIdx, std::move(s));
            }
        }
        else if (r == 21)
        {
            if (auto ex = l->getSequenceSlot(slotIdx))
            {
                engine.pushUndoSnapshot();
                SequenceSlot s = *ex;
                s.reverse = !s.reverse;
                engine.setSequenceSlot(laneIdx, slotIdx, std::move(s));
            }
        }
        else if (r == 30 && slotIdx + 1 < engine.getNumScenes())
        {
            if (auto ex = l->getSequenceSlot(slotIdx))
            {
                engine.pushUndoSnapshot();
                engine.setSequenceSlot(laneIdx, slotIdx + 1, *ex);
            }
        }
        else if (r == 40)
        {
            engine.pushUndoSnapshot();
            engine.clearSequenceSlot(laneIdx, slotIdx);
        }
        else if (r == 50)
        {
            engine.copySequenceToClipboard(laneIdx, slotIdx);
        }
        else if (r == 51)
        {
            engine.pasteClipboardToSequence(laneIdx, slotIdx);
        }
        if (editorPanel != nullptr)
            editorPanel->refreshFromSelection();
        repaint();
    });
}
} // namespace studio
