#include "AudioClipPanel.h"
#include <algorithm>
#include <cmath>

namespace studio
{
AudioClipPanel::AudioClipPanel(StudioEngine& engineIn) : engine(engineIn)
{
    titleLabel.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    titleLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(titleLabel);

    infoLabel.setFont(juce::Font(juce::FontOptions(10.0f)));
    infoLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(infoLabel);

    loadBtn.setTooltip("Load or replace the audio file for this cell");
    loadBtn.onClick = [this]
    {
        auto* lane = engine.getLane(targetLane);
        if (lane == nullptr)
            return;
        fileChooser = std::make_unique<juce::FileChooser>(
            "Load Audio File", juce::File(), "*.wav;*.aiff;*.aif;*.flac;*.mp3;*.ogg");
        juce::Component::SafePointer<AudioClipPanel> safe(this);
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                 [safe](const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;
            const auto f = fc.getResult();
            if (!f.existsAsFile())
                return;
            auto* l = safe->engine.getLane(safe->targetLane);
            if (l == nullptr)
                return;
            Clip clipCopy;
            const int startBeat = safe->findClipCopy(clipCopy) != nullptr
                                    ? clipCopy.startBeat
                                    : static_cast<int>(safe->engine.getPositionBeats());
            // Remove old clip if replacing, then load new one at the same beat.
            if (safe->targetClipId >= 0)
            {
                ClipList list = *l->getClips();
                list.erase(std::remove_if(list.begin(), list.end(),
                                          [id = safe->targetClipId](const Clip& c) { return c.id == id; }),
                           list.end());
                l->setClips(std::move(list));
            }
            if (safe->engine.loadAudioClip(safe->targetLane, startBeat, f))
            {
                const auto updated = l->getClips();
                if (!updated->empty())
                    safe->targetClipId = updated->back().id;
                safe->refreshFromClip();
                if (safe->onClipChanged)
                    safe->onClipChanged();
            }
        });
    };
    addAndMakeVisible(loadBtn);

    splitBtn.setTooltip("Split this cell at the playhead (or center)");
    splitBtn.onClick = [this]
    {
        auto* lane = engine.getLane(targetLane);
        if (lane == nullptr)
            return;
        engine.pushUndoSnapshot();
        ClipList list = *lane->getClips();
        for (size_t i = 0; i < list.size(); ++i)
        {
            if (list[i].id != targetClipId || list[i].lengthBeats < 2)
                continue;
            const int playBeat = static_cast<int>(std::round(engine.getPositionBeats()));
            const int splitBeat = (playBeat > list[i].startBeat && playBeat < list[i].endBeat())
                                    ? playBeat
                                    : (list[i].startBeat + list[i].lengthBeats / 2);
            const int leftLen = splitBeat - list[i].startBeat;
            const int rightLen = list[i].lengthBeats - leftLen;
            if (leftLen < 1 || rightLen < 1)
                break;

            Clip right = list[i];
            right.id = lane->nextClipId++;
            right.startBeat = splitBeat;
            right.lengthBeats = rightLen;
            const double secPerBeat = 60.0 / juce::jmax(1.0, engine.getTempo());
            right.audioOffsetSeconds += static_cast<double>(leftLen) * secPerBeat
                                        * static_cast<double>(juce::jmax(0.1f, right.stretchRatio));
            list[i].lengthBeats = leftLen;
            list.push_back(right);
            lane->setClips(std::move(list));
            refreshFromClip();
            if (onClipChanged)
                onClipChanged();
            break;
        }
    };
    addAndMakeVisible(splitBtn);

    copyBtn.setTooltip("Duplicate this cell to the right");
    copyBtn.onClick = [this]
    {
        auto* lane = engine.getLane(targetLane);
        if (lane == nullptr)
            return;
        ClipList list = *lane->getClips();
        for (const auto& c : list)
        {
            if (c.id == targetClipId)
            {
                Clip dup = c;
                dup.id = lane->nextClipId++;
                dup.startBeat = juce::jmin(maxTimelineBeats - 1, c.endBeat());
                list.push_back(dup);
                lane->setClips(std::move(list));
                if (onClipChanged)
                    onClipChanged();
                break;
            }
        }
    };
    addAndMakeVisible(copyBtn);

    consolidateBtn.setTooltip("Join / consolidate all cells on this audio lane");
    consolidateBtn.onClick = [this]
    {
        engine.pushUndoSnapshot();
        if (engine.consolidateAudioLane(targetLane))
        {
            if (auto* lane = engine.getLane(targetLane))
            {
                const auto list = lane->getClips();
                targetClipId = !list->empty() ? list->front().id : -1;
            }
            refreshFromClip();
            if (onClipChanged)
                onClipChanged();
        }
    };
    addAndMakeVisible(consolidateBtn);

    deleteBtn.setTooltip("Delete this audio cell");
    deleteBtn.onClick = [this]
    {
        auto* lane = engine.getLane(targetLane);
        if (lane == nullptr)
            return;
        engine.pushUndoSnapshot();
        ClipList list = *lane->getClips();
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [this](const Clip& c) { return c.id == targetClipId; }),
                   list.end());
        lane->setClips(std::move(list));
        targetClipId = -1;
        if (onClipChanged)
            onClipChanged();
        if (onClose)
            onClose();
    };
    addAndMakeVisible(deleteBtn);

    closeBtn.onClick = [this]
    {
        if (onClose)
            onClose();
    };
    addAndMakeVisible(closeBtn);

    auto setupSlider = [this](juce::Label& lbl, const juce::String& text, juce::Slider& sl,
                              double minV, double maxV, double step, double defV, const juce::String& suffix)
    {
        lbl.setText(text, juce::dontSendNotification);
        lbl.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        addAndMakeVisible(lbl);

        sl.setRange(minV, maxV, step);
        sl.setValue(defV, juce::dontSendNotification);
        sl.setDoubleClickReturnValue(true, defV);
        sl.setSliderStyle(juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle(juce::Slider::TextBoxRight, false, 58, 18);
        sl.setTextValueSuffix(suffix);
        sl.onDragStart = [this] { if (!updating) engine.pushUndoSnapshot(); };
        addAndMakeVisible(sl);
    };

    setupSlider(gainLabel,    "GAIN",    gainSlider,    0.0,  2.0, 0.01, 1.0, " x");
    setupSlider(stretchLabel, "STRETCH", stretchSlider, 0.25, 4.0, 0.01, 1.0, " x");
    setupSlider(offsetLabel,  "OFFSET",  offsetSlider,  0.0, 60.0, 0.01, 0.0, " s");

    gainSlider.onValueChange = [this]
    {
        if (updating) return;
        const float v = static_cast<float>(gainSlider.getValue());
        modifyTargetClip([v](Clip& c) { c.gain = v; });
        repaint();
    };
    stretchSlider.onValueChange = [this]
    {
        if (updating) return;
        const float v = static_cast<float>(stretchSlider.getValue());
        modifyTargetClip([v](Clip& c) { c.stretchRatio = v; });
        repaint();
    };
    offsetSlider.onValueChange = [this]
    {
        if (updating) return;
        const double v = offsetSlider.getValue();
        modifyTargetClip([v](Clip& c) { c.audioOffsetSeconds = v; });
        repaint();
    };

    reverseBtn.onClick = [this]
    {
        if (updating) return;
        engine.pushUndoSnapshot();
        const bool v = reverseBtn.getToggleState();
        modifyTargetClip([v](Clip& c) { c.reverse = v; });
        repaint();
    };
    addAndMakeVisible(reverseBtn);

    syncBtn.onClick = [this]
    {
        if (updating) return;
        engine.pushUndoSnapshot();
        const bool v = syncBtn.getToggleState();
        modifyTargetClip([v](Clip& c) { c.syncToTempo = v; });
        repaint();
    };
    addAndMakeVisible(syncBtn);

    setThemeColours(bgColour, panelColour, raisedColour, accentColour, textColour, dimColour, lineColour);
}

void AudioClipPanel::setTargetClip(int laneIndex, int clipId)
{
    targetLane = laneIndex;
    targetClipId = clipId;
    refreshFromClip();
}

void AudioClipPanel::setThemeColours(juce::Colour bg, juce::Colour pnl, juce::Colour raised,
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
    infoLabel.setColour(juce::Label::textColourId, dimColour);
    gainLabel.setColour(juce::Label::textColourId, dimColour);
    stretchLabel.setColour(juce::Label::textColourId, dimColour);
    offsetLabel.setColour(juce::Label::textColourId, dimColour);

    for (auto* b : { &loadBtn, &splitBtn, &copyBtn, &consolidateBtn, &deleteBtn, &closeBtn })
    {
        b->setColour(juce::TextButton::buttonColourId, raisedColour);
        b->setColour(juce::TextButton::textColourOffId, textColour);
    }
    loadBtn.setColour(juce::TextButton::textColourOffId, accentColour);

    for (auto* sl : { &gainSlider, &stretchSlider, &offsetSlider })
    {
        sl->setColour(juce::Slider::trackColourId, accentColour);
        sl->setColour(juce::Slider::thumbColourId, textColour);
        sl->setColour(juce::Slider::backgroundColourId, raisedColour);
        sl->setColour(juce::Slider::textBoxTextColourId, textColour);
        sl->setColour(juce::Slider::textBoxOutlineColourId, lineColour);
    }

    for (auto* tb : { &reverseBtn, &syncBtn })
    {
        tb->setColour(juce::ToggleButton::textColourId, textColour);
        tb->setColour(juce::ToggleButton::tickColourId, accentColour);
    }

    repaint();
}

const Clip* AudioClipPanel::findClipCopy(Clip& outClip) const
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

void AudioClipPanel::modifyTargetClip(const std::function<void(Clip&)>& fn)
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
        if (onClipChanged)
            onClipChanged();
    }
}

void AudioClipPanel::refreshFromClip()
{
    updating = true;
    auto* lane = engine.getLane(targetLane);
    Clip clip;
    if (lane == nullptr || findClipCopy(clip) == nullptr)
    {
        titleLabel.setText("AUDIO CONTROLS  |  No cell selected", juce::dontSendNotification);
        infoLabel.setText("Click LOAD to add an audio cell.", juce::dontSendNotification);
        updating = false;
        repaint();
        return;
    }

    const int bar = static_cast<int>(std::floor(static_cast<double>(clip.startBeat) / engine.getBeatsPerBar())) + 1;
    const juce::String fname = clip.audioFile.existsAsFile()
                                   ? clip.audioFile.getFileName()
                                   : "Audio Cell";
    titleLabel.setText("AUDIO CONTROLS  |  " + lane->name + "  |  " + fname,
                       juce::dontSendNotification);

    double durSec = 0.0;
    if (clip.audioData != nullptr && clip.audioSampleRate > 0.0)
        durSec = static_cast<double>(clip.audioData->getNumSamples()) / clip.audioSampleRate;

    infoLabel.setText("Bar " + juce::String(bar)
                      + "  (" + juce::String(clip.lengthBeats) + " beats)   |   "
                      + juce::String(durSec, 2) + " s   |   "
                      + juce::String(static_cast<int>(std::round(clip.audioSampleRate))) + " Hz",
                      juce::dontSendNotification);

    gainSlider.setValue(clip.gain, juce::dontSendNotification);
    stretchSlider.setValue(clip.stretchRatio, juce::dontSendNotification);
    offsetSlider.setRange(0.0, juce::jmax(1.0, durSec), 0.01);
    offsetSlider.setValue(juce::jlimit(0.0, juce::jmax(1.0, durSec), clip.audioOffsetSeconds),
                          juce::dontSendNotification);
    reverseBtn.setToggleState(clip.reverse, juce::dontSendNotification);
    syncBtn.setToggleState(clip.syncToTempo, juce::dontSendNotification);

    updating = false;
    repaint();
}

void AudioClipPanel::paint(juce::Graphics& g)
{
    g.fillAll(panelColour);
    g.setColour(lineColour.brighter(0.2f));
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.drawHorizontalLine(29, 0.0f, static_cast<float>(getWidth()));

    if (waveBounds.isEmpty())
        return;

    const auto wf = waveBounds.toFloat();
    g.setColour(bgColour);
    g.fillRoundedRectangle(wf, 4.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(wf.reduced(0.5f), 4.0f, 1.0f);

    const float midY = wf.getCentreY();
    g.setColour(lineColour.withAlpha(0.5f));
    g.drawHorizontalLine(static_cast<int>(midY), wf.getX() + 2.0f, wf.getRight() - 2.0f);

    Clip clip;
    if (findClipCopy(clip) == nullptr || clip.audioData == nullptr || clip.audioData->getNumSamples() <= 0)
    {
        g.setColour(dimColour);
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.drawText("No audio loaded - click LOAD", waveBounds, juce::Justification::centred, false);
        return;
    }

    const int total = clip.audioData->getNumSamples();
    const int numCh = clip.audioData->getNumChannels();
    const float* dL = clip.audioData->getReadPointer(0);
    const float* dR = numCh > 1 ? clip.audioData->getReadPointer(1) : dL;
    const int widthPx = juce::jmax(1, waveBounds.getWidth() - 4);
    const float halfH = wf.getHeight() * 0.44f;

    const int span = juce::jmax(1, total / widthPx);
    const int stride = juce::jmax(1, span / 8);
    g.setColour(accentColour.withAlpha(0.75f));
    for (int px = 0; px < widthPx; ++px)
    {
        const double norm = static_cast<double>(px) / static_cast<double>(widthPx);
        const double mapped = clip.reverse ? (1.0 - norm) : norm;
        const int sIdx = juce::jlimit(0, total - 1, static_cast<int>(mapped * (total - 1)));
        const int endIdx = juce::jmin(total, sIdx + span);
        float peak = 0.0f;
        for (int i = sIdx; i < endIdx; i += stride)
            peak = juce::jmax(peak, 0.5f * (std::abs(dL[i]) + std::abs(dR[i])));
        peak = juce::jmin(1.0f, peak * clip.gain);

        const float x = wf.getX() + 2.0f + static_cast<float>(px);
        g.drawVerticalLine(static_cast<int>(x), midY - peak * halfH, midY + peak * halfH);
    }

    // Offset marker line.
    if (clip.audioSampleRate > 0.0 && total > 0)
    {
        const double dur = static_cast<double>(total) / clip.audioSampleRate;
        const double frac = juce::jlimit(0.0, 1.0, clip.audioOffsetSeconds / juce::jmax(0.001, dur));
        const float ox = wf.getX() + 2.0f + static_cast<float>(frac) * static_cast<float>(widthPx);
        g.setColour(textColour.withAlpha(0.85f));
        g.drawVerticalLine(static_cast<int>(ox), wf.getY() + 2.0f, wf.getBottom() - 2.0f);
    }
}

void AudioClipPanel::resized()
{
    auto area = getLocalBounds();
    auto bar = area.removeFromTop(30).reduced(8, 4);
    closeBtn.setBounds(bar.removeFromRight(26));
    bar.removeFromRight(6);
    deleteBtn.setBounds(bar.removeFromRight(42));
    bar.removeFromRight(4);
    consolidateBtn.setBounds(bar.removeFromRight(48));
    bar.removeFromRight(4);
    copyBtn.setBounds(bar.removeFromRight(48));
    bar.removeFromRight(4);
    splitBtn.setBounds(bar.removeFromRight(48));
    bar.removeFromRight(4);
    loadBtn.setBounds(bar.removeFromRight(52));
    bar.removeFromRight(10);
    titleLabel.setBounds(bar);

    auto body = area.reduced(10, 8);
    infoLabel.setBounds(body.removeFromTop(18));
    body.removeFromTop(4);

    auto controls = body.removeFromBottom(58);
    auto row1 = controls.removeFromTop(26);
    const int third = juce::jmax(120, (row1.getWidth() - 24) / 3);
    auto gBox = row1.removeFromLeft(third);
    gainLabel.setBounds(gBox.removeFromLeft(52));
    gainSlider.setBounds(gBox);
    row1.removeFromLeft(12);
    auto sBox = row1.removeFromLeft(third);
    stretchLabel.setBounds(sBox.removeFromLeft(60));
    stretchSlider.setBounds(sBox);
    row1.removeFromLeft(12);
    auto oBox = row1;
    offsetLabel.setBounds(oBox.removeFromLeft(54));
    offsetSlider.setBounds(oBox);

    controls.removeFromTop(6);
    auto row2 = controls.removeFromTop(24);
    reverseBtn.setBounds(row2.removeFromLeft(105));
    row2.removeFromLeft(12);
    syncBtn.setBounds(row2.removeFromLeft(140));

    body.removeFromBottom(8);
    waveBounds = body;
}
} // namespace studio
