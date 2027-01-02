#include "AudioClipPanel.h"
#include "DustyDeckEngine.h"
#include <algorithm>
#include <cmath>
#include <thread>

namespace studio
{
void AudioClipPanel::PanelIconBtn::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto b = getLocalBounds().toFloat();
    auto bg = findColour(juce::TextButton::buttonColourId);
    if (down) bg = bg.darker(0.18f);
    else if (highlighted) bg = bg.brighter(0.12f);
    g.setColour(bg);
    g.fillRoundedRectangle(b, 3.0f);
    g.setColour(bg.brighter(0.22f));
    g.drawRoundedRectangle(b.reduced(0.5f), 3.0f, 1.0f);

    const auto fg = findColour(juce::TextButton::textColourOffId);
    g.setColour(fg);
    const auto c = b.getCentre();
    const float s = juce::jmin(b.getWidth(), b.getHeight()) * 0.28f;

    switch (kind)
    {
        case Load:
        {
            juce::Path folder;
            folder.startNewSubPath(c.x - s * 1.15f, c.y - s * 0.65f);
            folder.lineTo(c.x - s * 0.25f, c.y - s * 0.65f);
            folder.lineTo(c.x, c.y - s * 0.30f);
            folder.lineTo(c.x + s * 1.15f, c.y - s * 0.30f);
            folder.lineTo(c.x + s * 1.15f, c.y + s * 0.85f);
            folder.lineTo(c.x - s * 1.15f, c.y + s * 0.85f);
            folder.closeSubPath();
            g.strokePath(folder, juce::PathStrokeType(1.4f));
            g.drawLine(c.x, c.y - s * 0.1f, c.x, c.y + s * 0.55f, 1.4f);
            g.drawLine(c.x - s * 0.35f, c.y + s * 0.22f, c.x, c.y + s * 0.55f, 1.4f);
            g.drawLine(c.x + s * 0.35f, c.y + s * 0.22f, c.x, c.y + s * 0.55f, 1.4f);
            break;
        }
        case Split:
        {
            g.drawLine(c.x, c.y - s * 1.05f, c.x, c.y + s * 1.05f, 1.5f);
            juce::Path triL, triR;
            triL.addTriangle(c.x - s * 1.05f, c.y - s * 0.45f,
                             c.x - s * 1.05f, c.y + s * 0.45f,
                             c.x - s * 0.35f, c.y);
            triR.addTriangle(c.x + s * 1.05f, c.y - s * 0.45f,
                             c.x + s * 1.05f, c.y + s * 0.45f,
                             c.x + s * 0.35f, c.y);
            g.fillPath(triL);
            g.fillPath(triR);
            break;
        }
        case Copy:
        {
            g.drawRect(c.x - s * 0.95f, c.y - s * 0.95f, s * 1.25f, s * 1.35f, 1.3f);
            g.setColour(bg);
            g.fillRect(c.x - s * 0.30f, c.y - s * 0.35f, s * 1.25f, s * 1.35f);
            g.setColour(fg);
            g.drawRect(c.x - s * 0.30f, c.y - s * 0.35f, s * 1.25f, s * 1.35f, 1.3f);
            break;
        }
        case Join:
        {
            g.fillRoundedRectangle(c.x - s * 1.15f, c.y - s * 0.65f, s * 0.85f, s * 1.30f, 1.2f);
            g.fillRoundedRectangle(c.x + s * 0.30f, c.y - s * 0.65f, s * 0.85f, s * 1.30f, 1.2f);
            g.fillRect(c.x - s * 0.35f, c.y - s * 0.18f, s * 0.70f, s * 0.36f);
            break;
        }
        case Delete:
        {
            g.drawLine(c.x - s * 0.95f, c.y - s * 0.65f, c.x + s * 0.95f, c.y - s * 0.65f, 1.5f);
            g.drawRect(c.x - s * 0.35f, c.y - s * 1.00f, s * 0.70f, s * 0.35f, 1.2f);
            g.drawRect(c.x - s * 0.70f, c.y - s * 0.60f, s * 1.40f, s * 1.55f, 1.3f);
            g.drawLine(c.x - s * 0.25f, c.y - s * 0.25f, c.x - s * 0.25f, c.y + s * 0.60f, 1.1f);
            g.drawLine(c.x + s * 0.25f, c.y - s * 0.25f, c.x + s * 0.25f, c.y + s * 0.60f, 1.1f);
            break;
        }
    }
}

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

    splitBtn.setTooltip("Split sample in place at selection, grid cursor, playhead, or center");
    splitBtn.onClick = [this]
    {
        if (hasValidSelection())
        {
            splitSelection();
            return;
        }
        if (hasCursor)
        {
            splitClipAtNorm(cursorNorm);
            return;
        }
        Clip clip;
        if (findClipCopy(clip) != nullptr && clip.lengthBeats >= 2)
        {
            const double playBeat = engine.getPositionBeats();
            if (playBeat > static_cast<double>(clip.startBeat) && playBeat < static_cast<double>(clip.endBeat()))
            {
                const double norm = (playBeat - static_cast<double>(clip.startBeat)) / static_cast<double>(clip.lengthBeats);
                splitClipAtNorm(norm);
                return;
            }
        }
        splitClipAtNorm(0.5);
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

    gridLabel.setText("GRID", juce::dontSendNotification);
    gridLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    addAndMakeVisible(gridLabel);

    gridBox.addItem("OFF",   1);
    gridBox.addItem("1 Bar", 2);
    gridBox.addItem("1/2",   3);
    gridBox.addItem("1/4",   4);
    gridBox.addItem("1/8",   5);
    gridBox.addItem("1/16",  6);
    gridBox.addItem("1/32",  7);
    gridBox.setSelectedId(4, juce::dontSendNotification);
    gridBox.setTooltip("Grid division for waveform overlay and marker quantization");
    gridBox.onChange = [this] { repaint(); };
    addAndMakeVisible(gridBox);

    snapBtn.setToggleState(true, juce::dontSendNotification);
    snapBtn.setTooltip("Snap warp markers to the selected grid when adding or dragging");
    addAndMakeVisible(snapBtn);

    quantizeBtn.setTooltip("Quantize all existing warp markers to the nearest grid line");
    quantizeBtn.onClick = [this]
    {
        engine.pushUndoSnapshot();
        modifyTargetClip([this](Clip& c)
        {
            const int lenBeats = juce::jmax(1, c.lengthBeats);
            for (auto& m : c.warpMarkers)
                m.dstNorm = juce::jlimit(0.0001, 0.9999, snapNormToGrid(m.dstNorm, lenBeats));
            std::sort(c.warpMarkers.begin(), c.warpMarkers.end(),
                      [](const Clip::WarpMarker& a, const Clip::WarpMarker& b) { return a.dstNorm < b.dstNorm; });
            for (size_t i = 1; i < c.warpMarkers.size(); ++i)
                if (c.warpMarkers[i].dstNorm < c.warpMarkers[i - 1].dstNorm + 0.0002)
                    c.warpMarkers[i].dstNorm = juce::jmin(0.9999, c.warpMarkers[i - 1].dstNorm + 0.0002);
        });
        repaint();
    };
    addAndMakeVisible(quantizeBtn);

    clearMkBtn.setTooltip("Remove all warp markers from this audio cell");
    clearMkBtn.onClick = [this]
    {
        engine.pushUndoSnapshot();
        modifyTargetClip([](Clip& c) { c.warpMarkers.clear(); });
        repaint();
    };
    addAndMakeVisible(clearMkBtn);

    editModeBtn.setClickingTogglesState(true);
    setWantsKeyboardFocus(true);
    editModeBtn.setTooltip("Sample Edit mode: drag to mark-select on grid, Ctrl+X splits at grid line, Right-click for Split/Join/Reverse/Pitch menu");
    editModeBtn.onClick = [this]
    {
        editSampleMode = editModeBtn.getToggleState();
        editModeBtn.setColour(juce::TextButton::buttonColourId, editSampleMode ? accentColour : raisedColour);
        editModeBtn.setColour(juce::TextButton::textColourOffId, editSampleMode ? juce::Colour(0xff0d1014) : textColour);
        setMouseCursor(editSampleMode ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
        if (editSampleMode)
            grabKeyboardFocus();
        repaint();
    };
    addAndMakeVisible(editModeBtn);

    normBtn.setTooltip("Normalize selection (or whole clip) in place to -0.4 dB");
    normBtn.onClick = [this] { normalizeRangeOrClip(); };
    addAndMakeVisible(normBtn);

    fadeInBtn.setTooltip("Apply smooth fade-in to selection (or first 10% of clip)");
    fadeInBtn.onClick = [this] { applyFade(true); };
    addAndMakeVisible(fadeInBtn);

    fadeOutBtn.setTooltip("Apply smooth fade-out to selection (or last 10% of clip)");
    fadeOutBtn.onClick = [this] { applyFade(false); };
    addAndMakeVisible(fadeOutBtn);

    detectBeatsBtn.setTooltip("Run DustyDeck beat detection and place inactive beat markers (double-click any marker to activate)");
    detectBeatsBtn.onClick = [this] { detectBeatsAndPlaceMarkers(); };
    addAndMakeVisible(detectBeatsBtn);

    zoomLabel.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 10.0f, juce::Font::bold)));
    zoomLabel.setJustificationType(juce::Justification::centredRight);
    zoomLabel.setText("1.0x", juce::dontSendNotification);
    addAndMakeVisible(zoomLabel);

    setThemeColours(bgColour, panelColour, raisedColour, accentColour, textColour, dimColour, lineColour);
}

void AudioClipPanel::setTargetClip(int laneIndex, int clipId)
{
    targetLane = laneIndex;
    targetClipId = clipId;
    draggingMarkerIdx = -1;
    hoverMarkerIdx = -1;
    viewZoom = 1.0;
    viewOffsetNorm = 0.0;
    lastDetectedBpm = 0.0;
    analyzingBpm = false;
    currentBpmKey = {};
    draggingSelection = false;
    hasSelection = false;
    selStartNorm = selEndNorm = selAnchorNorm = 0.0;
    hasCursor = false;
    cursorNorm = 0.5;
    zoomLabel.setText("1.0x", juce::dontSendNotification);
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
    gridLabel.setColour(juce::Label::textColourId, dimColour);
    zoomLabel.setColour(juce::Label::textColourId, accentColour);

    for (auto* b : { static_cast<juce::TextButton*>(&loadBtn),
                     static_cast<juce::TextButton*>(&splitBtn),
                     static_cast<juce::TextButton*>(&copyBtn),
                     static_cast<juce::TextButton*>(&consolidateBtn),
                     static_cast<juce::TextButton*>(&deleteBtn),
                     &closeBtn, &quantizeBtn, &clearMkBtn, &detectBeatsBtn })
    {
        b->setColour(juce::TextButton::buttonColourId, raisedColour);
        b->setColour(juce::TextButton::textColourOffId, textColour);
    }
    loadBtn.setColour(juce::TextButton::textColourOffId, accentColour);
    editModeBtn.setColour(juce::TextButton::buttonColourId, editSampleMode ? accentColour : raisedColour);
    editModeBtn.setColour(juce::TextButton::buttonOnColourId, accentColour);
    editModeBtn.setColour(juce::TextButton::textColourOffId, editSampleMode ? juce::Colour(0xff0d1014) : textColour);
    editModeBtn.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff0d1014));
    for (auto* b : { &normBtn, &fadeInBtn, &fadeOutBtn })
    {
        b->setColour(juce::TextButton::buttonColourId, raisedColour);
        b->setColour(juce::TextButton::textColourOffId, textColour);
    }

    gridBox.setColour(juce::ComboBox::backgroundColourId, raisedColour);
    gridBox.setColour(juce::ComboBox::textColourId, textColour);
    gridBox.setColour(juce::ComboBox::outlineColourId, lineColour);
    gridBox.setColour(juce::ComboBox::arrowColourId, accentColour);

    for (auto* sl : { &gainSlider, &stretchSlider, &offsetSlider })
    {
        sl->setColour(juce::Slider::trackColourId, accentColour);
        sl->setColour(juce::Slider::thumbColourId, textColour);
        sl->setColour(juce::Slider::backgroundColourId, raisedColour);
        sl->setColour(juce::Slider::textBoxTextColourId, textColour);
        sl->setColour(juce::Slider::textBoxOutlineColourId, lineColour);
    }

    for (auto* tb : { &reverseBtn, &syncBtn, &snapBtn })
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

void AudioClipPanel::clampViewOffset()
{
    const double span = visibleSpanNorm();
    viewOffsetNorm = juce::jlimit(0.0, juce::jmax(0.0, 1.0 - span), viewOffsetNorm);
}

double AudioClipPanel::xToNorm(float x) const
{
    const float w = static_cast<float>(juce::jmax(1, waveBounds.getWidth() - 4));
    const double local = juce::jlimit(0.0, 1.0, static_cast<double>(x - (waveBounds.getX() + 2)) / static_cast<double>(w));
    return juce::jlimit(0.0, 1.0, viewOffsetNorm + local * visibleSpanNorm());
}

float AudioClipPanel::normToX(double norm) const
{
    const float w = static_cast<float>(juce::jmax(1, waveBounds.getWidth() - 4));
    const double span = visibleSpanNorm();
    const double rel = (norm - viewOffsetNorm) / juce::jmax(1.0e-6, span);
    return static_cast<float>(waveBounds.getX() + 2) + static_cast<float>(rel) * w;
}

double AudioClipPanel::snapNormToGrid(double norm, int lengthBeats) const
{
    const int gid = gridBox.getSelectedId();
    if (gid <= 1 || lengthBeats <= 0)
        return norm;
    const double bpb = juce::jmax(1.0, engine.getBeatsPerBar());
    double divBeats = 1.0;
    switch (gid)
    {
        case 2: divBeats = bpb; break;
        case 3: divBeats = 2.0; break;
        case 4: divBeats = 1.0; break;
        case 5: divBeats = 0.5; break;
        case 6: divBeats = 0.25; break;
        case 7: divBeats = 0.125; break;
        default: return norm;
    }
    const double beatPos = norm * static_cast<double>(lengthBeats);
    const double snappedBeat = std::round(beatPos / divBeats) * divBeats;
    return juce::jlimit(0.0, 1.0, snappedBeat / static_cast<double>(lengthBeats));
}

int AudioClipPanel::findMarkerAt(juce::Point<float> p, const Clip& clip) const
{
    if (!waveBounds.toFloat().expanded(4.0f, 4.0f).contains(p))
        return -1;
    int best = -1;
    float bestDist = 6.0f;
    for (int i = 0; i < static_cast<int>(clip.warpMarkers.size()); ++i)
    {
        const float mx = normToX(clip.warpMarkers[static_cast<size_t>(i)].dstNorm);
        const float dist = std::abs(p.x - mx);
        if (dist < bestDist)
        {
            bestDist = dist;
            best = i;
        }
    }
    return best;
}

void AudioClipPanel::splitClipAtNorm(double norm)
{
    auto* lane = engine.getLane(targetLane);
    if (lane == nullptr)
        return;

    const double n = juce::jlimit(0.01, 0.99, norm);
    ClipList list = *lane->getClips();
    for (size_t i = 0; i < list.size(); ++i)
    {
        if (list[i].id != targetClipId)
            continue;
        Clip& left = list[i];
        if (left.audioData == nullptr || left.audioData->getNumSamples() < 4 || left.lengthBeats < 2)
            return;

        engine.pushUndoSnapshot();

        const int totalSamples = left.audioData->getNumSamples();
        const int numCh = left.audioData->getNumChannels();
        const int splitSample = juce::jlimit(1, totalSamples - 1, static_cast<int>(std::round(n * totalSamples)));
        const int leftLenBeats = juce::jlimit(1, left.lengthBeats - 1,
                                              static_cast<int>(std::round(n * static_cast<double>(left.lengthBeats))));
        const int rightLenBeats = left.lengthBeats - leftLenBeats;
        if (rightLenBeats < 1)
            return;

        auto leftBuf = std::make_shared<juce::AudioBuffer<float>>(numCh, splitSample);
        auto rightBuf = std::make_shared<juce::AudioBuffer<float>>(numCh, totalSamples - splitSample);
        for (int ch = 0; ch < numCh; ++ch)
        {
            leftBuf->copyFrom(ch, 0, *left.audioData, ch, 0, splitSample);
            rightBuf->copyFrom(ch, 0, *left.audioData, ch, splitSample, totalSamples - splitSample);
        }

        Clip right = left;
        right.id = lane->nextClipId++;
        right.startBeat = left.startBeat + leftLenBeats;
        right.lengthBeats = rightLenBeats;
        right.audioData = rightBuf;
        right.audioOffsetSeconds = 0.0;
        right.warpMarkers.clear();

        left.lengthBeats = leftLenBeats;
        left.audioData = leftBuf;
        left.audioOffsetSeconds = 0.0;
        left.warpMarkers.clear();

        list.push_back(right);
        lane->setClips(std::move(list));
        hasSelection = false;
        refreshFromClip();
        if (onClipChanged)
            onClipChanged();
        return;
    }
}

void AudioClipPanel::splitSelection()
{
    if (!hasValidSelection())
        return;
    double a = 0.0, b = 0.0;
    getOrderedSelection(a, b);
    // Split right boundary first so the left normalized offset stays accurate on the left clip
    if (b < 0.99)
        splitClipAtNorm(b);
    if (a > 0.01)
    {
        const double scaledA = (b > 0.01) ? juce::jlimit(0.01, 0.99, a / b) : a;
        splitClipAtNorm(scaledA);
    }
    hasSelection = false;
    repaint();
}

void AudioClipPanel::divideClipInPlace(int parts)
{
    if (parts < 2)
        return;
    auto* lane = engine.getLane(targetLane);
    if (lane == nullptr)
        return;

    ClipList list = *lane->getClips();
    for (size_t i = 0; i < list.size(); ++i)
    {
        if (list[i].id != targetClipId)
            continue;
        Clip& orig = list[i];
        if (orig.audioData == nullptr || orig.audioData->getNumSamples() < parts * 2 || orig.lengthBeats < parts)
            return;

        engine.pushUndoSnapshot();

        const int totalSamples = orig.audioData->getNumSamples();
        const int numCh = orig.audioData->getNumChannels();
        const int origStartBeat = orig.startBeat;
        const int origLenBeats = orig.lengthBeats;
        const Clip templateClip = orig;

        std::vector<Clip> slices;
        int prevBeat = origStartBeat;
        int prevSample = 0;
        for (int k = 1; k <= parts; ++k)
        {
            const int nextBeat = (k == parts)
                ? (origStartBeat + origLenBeats)
                : (origStartBeat + static_cast<int>(std::round(static_cast<double>(origLenBeats) * k / parts)));
            const int nextSample = (k == parts)
                ? totalSamples
                : juce::jlimit(prevSample + 1, totalSamples - (parts - k),
                               static_cast<int>(std::round(static_cast<double>(totalSamples) * k / parts)));
            const int lenBeats = juce::jmax(1, nextBeat - prevBeat);
            const int lenSamples = juce::jmax(1, nextSample - prevSample);

            auto buf = std::make_shared<juce::AudioBuffer<float>>(numCh, lenSamples);
            for (int ch = 0; ch < numCh; ++ch)
                buf->copyFrom(ch, 0, *templateClip.audioData, ch, prevSample, lenSamples);

            Clip seg = templateClip;
            seg.id = (k == 1) ? templateClip.id : lane->nextClipId++;
            seg.startBeat = prevBeat;
            seg.lengthBeats = lenBeats;
            seg.audioData = buf;
            seg.audioOffsetSeconds = 0.0;
            seg.warpMarkers.clear();
            slices.push_back(std::move(seg));

            prevBeat = nextBeat;
            prevSample = nextSample;
        }

        list[i] = std::move(slices.front());
        for (size_t k = 1; k < slices.size(); ++k)
            list.push_back(std::move(slices[k]));

        lane->setClips(std::move(list));
        hasSelection = false;
        refreshFromClip();
        if (onClipChanged)
            onClipChanged();
        return;
    }
}

void AudioClipPanel::normalizeRangeOrClip()
{
    Clip clip;
    if (findClipCopy(clip) == nullptr || clip.audioData == nullptr || clip.audioData->getNumSamples() < 2)
        return;

    const int totalSamples = clip.audioData->getNumSamples();
    const int numCh = clip.audioData->getNumChannels();
    int s0 = 0;
    int s1 = totalSamples;
    if (hasValidSelection())
    {
        double a = 0.0, b = 1.0;
        getOrderedSelection(a, b);
        s0 = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::round(a * totalSamples)));
        s1 = juce::jlimit(s0 + 1, totalSamples, static_cast<int>(std::round(b * totalSamples)));
    }

    float peak = 0.0f;
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* ptr = clip.audioData->getReadPointer(ch);
        for (int s = s0; s < s1; ++s)
            peak = juce::jmax(peak, std::abs(ptr[s]));
    }
    if (peak < 1.0e-5f)
        return;

    const float scale = 0.95f / peak;
    engine.pushUndoSnapshot();
    auto newBuf = std::make_shared<juce::AudioBuffer<float>>(*clip.audioData);
    for (int ch = 0; ch < numCh; ++ch)
    {
        float* ptr = newBuf->getWritePointer(ch);
        for (int s = s0; s < s1; ++s)
            ptr[s] *= scale;
    }
    modifyTargetClip([newBuf](Clip& c) { c.audioData = newBuf; });
    repaint();
    if (onClipChanged)
        onClipChanged();
}

void AudioClipPanel::applyFade(bool fadeIn)
{
    Clip clip;
    if (findClipCopy(clip) == nullptr || clip.audioData == nullptr || clip.audioData->getNumSamples() < 4)
        return;

    const int totalSamples = clip.audioData->getNumSamples();
    const int numCh = clip.audioData->getNumChannels();
    int s0 = 0;
    int s1 = totalSamples;
    if (hasValidSelection())
    {
        double a = 0.0, b = 1.0;
        getOrderedSelection(a, b);
        s0 = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::round(a * totalSamples)));
        s1 = juce::jlimit(s0 + 2, totalSamples, static_cast<int>(std::round(b * totalSamples)));
    }
    else
    {
        const int fadeLen = juce::jmax(2, totalSamples / 10);
        if (fadeIn) { s0 = 0; s1 = fadeLen; }
        else        { s0 = totalSamples - fadeLen; s1 = totalSamples; }
    }

    const int len = s1 - s0;
    if (len < 2)
        return;

    engine.pushUndoSnapshot();
    auto newBuf = std::make_shared<juce::AudioBuffer<float>>(*clip.audioData);
    for (int ch = 0; ch < numCh; ++ch)
    {
        float* ptr = newBuf->getWritePointer(ch);
        for (int i = 0; i < len; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(len - 1);
            const float curve = fadeIn
                ? (0.5f - 0.5f * std::cos(t * juce::MathConstants<float>::pi))
                : (0.5f + 0.5f * std::cos(t * juce::MathConstants<float>::pi));
            ptr[s0 + i] *= curve;
        }
    }
    modifyTargetClip([newBuf](Clip& c) { c.audioData = newBuf; });
    repaint();
    if (onClipChanged)
        onClipChanged();
}

void AudioClipPanel::joinLane()
{
    engine.pushUndoSnapshot();
    if (engine.consolidateAudioLane(targetLane))
    {
        if (auto* lane = engine.getLane(targetLane))
        {
            const auto list = lane->getClips();
            targetClipId = !list->empty() ? list->front().id : -1;
        }
        hasSelection = false;
        refreshFromClip();
        if (onClipChanged)
            onClipChanged();
    }
}

void AudioClipPanel::reverseRangeOrClip()
{
    Clip clip;
    if (findClipCopy(clip) == nullptr || clip.audioData == nullptr || clip.audioData->getNumSamples() <= 0)
        return;

    engine.pushUndoSnapshot();
    if (hasValidSelection())
    {
        double a = 0.0, b = 0.0;
        getOrderedSelection(a, b);
        auto buf = std::make_shared<juce::AudioBuffer<float>>(*clip.audioData);
        const int total = buf->getNumSamples();
        const int s0 = juce::jlimit(0, total - 1, static_cast<int>(std::round(a * (total - 1))));
        const int s1 = juce::jlimit(s0, total - 1, static_cast<int>(std::round(b * (total - 1))));
        for (int ch = 0; ch < buf->getNumChannels(); ++ch)
        {
            float* ptr = buf->getWritePointer(ch);
            std::reverse(ptr + s0, ptr + s1 + 1);
        }
        auto sharedBuf = std::shared_ptr<const juce::AudioBuffer<float>>(buf);
        modifyTargetClip([sharedBuf](Clip& c) { c.audioData = sharedBuf; });
    }
    else
    {
        modifyTargetClip([](Clip& c) { c.reverse = !c.reverse; });
    }
    refreshFromClip();
    if (onClipChanged)
        onClipChanged();
}

void AudioClipPanel::pitchShiftRangeOrClip(float semitones)
{
    Clip clip;
    if (findClipCopy(clip) == nullptr || clip.audioData == nullptr || clip.audioData->getNumSamples() < 4)
        return;

    const double ratio = std::pow(2.0, static_cast<double>(semitones) / 12.0);
    auto src = clip.audioData;
    const int total = src->getNumSamples();
    const int numCh = src->getNumChannels();
    int s0 = 0;
    int s1 = total - 1;
    if (hasValidSelection())
    {
        double a = 0.0, b = 0.0;
        getOrderedSelection(a, b);
        s0 = juce::jlimit(0, total - 2, static_cast<int>(std::round(a * (total - 1))));
        s1 = juce::jlimit(s0 + 1, total - 1, static_cast<int>(std::round(b * (total - 1))));
    }
    const int segLen = s1 - s0 + 1;
    if (segLen < 2)
        return;

    engine.pushUndoSnapshot();
    auto out = std::make_shared<juce::AudioBuffer<float>>(*src);
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* inPtr = src->getReadPointer(ch);
        float* outPtr = out->getWritePointer(ch);
        for (int i = 0; i < segLen; ++i)
        {
            const double srcOffset = static_cast<double>(i) * ratio;
            if (srcOffset >= static_cast<double>(segLen - 1))
            {
                outPtr[s0 + i] = 0.0f;
            }
            else
            {
                const int idx0 = static_cast<int>(srcOffset);
                const float frac = static_cast<float>(srcOffset - static_cast<double>(idx0));
                outPtr[s0 + i] = inPtr[s0 + idx0] * (1.0f - frac) + inPtr[s0 + idx0 + 1] * frac;
            }
        }
    }
    auto sharedOut = std::shared_ptr<const juce::AudioBuffer<float>>(out);
    modifyTargetClip([sharedOut](Clip& c) { c.audioData = sharedOut; });
    refreshFromClip();
    if (onClipChanged)
        onClipChanged();
}

void AudioClipPanel::silenceSelection()
{
    if (!hasValidSelection())
        return;
    Clip clip;
    if (findClipCopy(clip) == nullptr || clip.audioData == nullptr || clip.audioData->getNumSamples() <= 0)
        return;

    double a = 0.0, b = 0.0;
    getOrderedSelection(a, b);
    engine.pushUndoSnapshot();
    auto buf = std::make_shared<juce::AudioBuffer<float>>(*clip.audioData);
    const int total = buf->getNumSamples();
    const int s0 = juce::jlimit(0, total - 1, static_cast<int>(std::round(a * (total - 1))));
    const int s1 = juce::jlimit(s0, total - 1, static_cast<int>(std::round(b * (total - 1))));
    buf->clear(s0, s1 - s0 + 1);
    auto sharedBuf = std::shared_ptr<const juce::AudioBuffer<float>>(buf);
    modifyTargetClip([sharedBuf](Clip& c) { c.audioData = sharedBuf; });
    refreshFromClip();
    if (onClipChanged)
        onClipChanged();
}

void AudioClipPanel::trimToSelection()
{
    if (!hasValidSelection())
        return;
    Clip clip;
    if (findClipCopy(clip) == nullptr || clip.audioData == nullptr || clip.audioData->getNumSamples() <= 0)
        return;

    double a = 0.0, b = 0.0;
    getOrderedSelection(a, b);
    const int total = clip.audioData->getNumSamples();
    const int s0 = juce::jlimit(0, total - 2, static_cast<int>(std::round(a * (total - 1))));
    const int s1 = juce::jlimit(s0 + 1, total - 1, static_cast<int>(std::round(b * (total - 1))));
    const int newLen = s1 - s0 + 1;
    engine.pushUndoSnapshot();
    auto buf = std::make_shared<juce::AudioBuffer<float>>(clip.audioData->getNumChannels(), newLen);
    for (int ch = 0; ch < clip.audioData->getNumChannels(); ++ch)
        buf->copyFrom(ch, 0, *clip.audioData, ch, s0, newLen);
    auto sharedBuf = std::shared_ptr<const juce::AudioBuffer<float>>(buf);
    modifyTargetClip([sharedBuf](Clip& c)
    {
        c.audioData = sharedBuf;
        c.audioOffsetSeconds = 0.0;
        c.warpMarkers.clear();
    });
    hasSelection = false;
    refreshFromClip();
    if (onClipChanged)
        onClipChanged();
}

void AudioClipPanel::showEditContextMenu(juce::Point<int> screenPos, int hitMarkerIdx)
{
    Clip clip;
    if (findClipCopy(clip) == nullptr)
        return;

    const bool sel = hasValidSelection();
    juce::PopupMenu menu;
    menu.addItem(1, "Split at Grid Line  (Ctrl+X)");
    menu.addItem(2, "Split Selection Boundaries", sel);
    juce::PopupMenu divMenu;
    divMenu.addItem(20, "Into 2 equal");
    divMenu.addItem(21, "Into 3 equal");
    divMenu.addItem(22, "Into 4 equal");
    divMenu.addItem(23, "Into 8 equal");
    menu.addSubMenu("Divide in Place", divMenu);
    menu.addItem(3, "Join / Consolidate Lane");
    menu.addSeparator();
    menu.addItem(4, sel ? "Reverse Selection" : "Reverse Clip");

    juce::PopupMenu pitchMenu;
    const int semiOpts[] = { -12, -7, -5, -2, -1, 1, 2, 5, 7, 12 };
    for (int idx = 0; idx < 10; ++idx)
    {
        const int st = semiOpts[idx];
        const juce::String lbl = (st > 0 ? "+" : "") + juce::String(st) + " st";
        pitchMenu.addItem(100 + idx, lbl);
    }
    menu.addSubMenu(sel ? "Pitch Selection" : "Pitch Clip", pitchMenu);
    menu.addSeparator();
    menu.addItem(5, "Silence Selection", sel);
    menu.addItem(6, "Trim to Selection", sel);
    menu.addItem(13, sel ? "Normalize Selection" : "Normalize Clip");
    menu.addItem(14, sel ? "Fade In Selection" : "Fade In (10%)");
    menu.addItem(15, sel ? "Fade Out Selection" : "Fade Out (10%)");
    menu.addSeparator();
    menu.addItem(7, "Detect Beats (DustyDeck)");
    menu.addItem(8, "Quantize Markers to Grid", !clip.warpMarkers.empty());
    if (hitMarkerIdx >= 0 && hitMarkerIdx < static_cast<int>(clip.warpMarkers.size()))
    {
        menu.addSeparator();
        if (!clip.warpMarkers[static_cast<size_t>(hitMarkerIdx)].active)
            menu.addItem(9, "Activate Marker");
        menu.addItem(10, "Delete Marker");
    }
    menu.addSeparator();
    menu.addItem(11, "Clear Selection", sel);
    menu.addItem(12, "Clear All Markers", !clip.warpMarkers.empty());

    auto safe = juce::Component::SafePointer<AudioClipPanel>(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screenPos.x, screenPos.y, 1, 1 }),
                       [safe, hitMarkerIdx](int res)
    {
        if (safe == nullptr || res == 0)
            return;
        switch (res)
        {
            case 1:
                safe->splitClipAtNorm(safe->hasCursor ? safe->cursorNorm : 0.5);
                break;
            case 2:
                safe->splitSelection();
                break;
            case 3:
                safe->joinLane();
                break;
            case 4:
                safe->reverseRangeOrClip();
                break;
            case 5:
                safe->silenceSelection();
                break;
            case 6:
                safe->trimToSelection();
                break;
            case 13:
                safe->normalizeRangeOrClip();
                break;
            case 14:
                safe->applyFade(true);
                break;
            case 15:
                safe->applyFade(false);
                break;
            case 20:
                safe->divideClipInPlace(2);
                break;
            case 21:
                safe->divideClipInPlace(3);
                break;
            case 22:
                safe->divideClipInPlace(4);
                break;
            case 23:
                safe->divideClipInPlace(8);
                break;
            case 7:
                safe->detectBeatsAndPlaceMarkers();
                break;
            case 8:
                safe->quantizeBtn.triggerClick();
                break;
            case 9:
                safe->engine.pushUndoSnapshot();
                safe->modifyTargetClip([hitMarkerIdx](Clip& c)
                {
                    if (hitMarkerIdx >= 0 && hitMarkerIdx < static_cast<int>(c.warpMarkers.size()))
                        c.warpMarkers[static_cast<size_t>(hitMarkerIdx)].active = true;
                });
                safe->repaint();
                break;
            case 10:
                safe->engine.pushUndoSnapshot();
                safe->modifyTargetClip([hitMarkerIdx](Clip& c)
                {
                    if (hitMarkerIdx >= 0 && hitMarkerIdx < static_cast<int>(c.warpMarkers.size()))
                        c.warpMarkers.erase(c.warpMarkers.begin() + hitMarkerIdx);
                });
                safe->repaint();
                break;
            case 11:
                safe->hasSelection = false;
                safe->repaint();
                break;
            case 12:
                safe->clearMkBtn.triggerClick();
                break;
            default:
                if (res >= 100 && res < 110)
                {
                    const int opts[] = { -12, -7, -5, -2, -1, 1, 2, 5, 7, 12 };
                    safe->pitchShiftRangeOrClip(static_cast<float>(opts[res - 100]));
                }
                break;
        }
    });
}

void AudioClipPanel::detectBeatsAndPlaceMarkers()
{
    Clip clip;
    if (findClipCopy(clip) == nullptr || clip.audioData == nullptr || clip.audioData->getNumSamples() <= 0 || clip.audioSampleRate <= 0.0)
        return;

    const double bpm = DustyDeckEngine::estimateBpm(*clip.audioData, clip.audioSampleRate);
    if (bpm <= 1.0)
        return;
    const double offsetSec = DustyDeckEngine::estimateBeatOffset(*clip.audioData, clip.audioSampleRate, bpm);
    const double durSec = static_cast<double>(clip.audioData->getNumSamples()) / clip.audioSampleRate;
    if (durSec <= 0.01)
        return;

    const double beatPeriodSec = 60.0 / bpm;
    lastDetectedBpm = bpm;
    analyzingBpm = false;
    bpmCache[BpmCacheKey { clip.audioData.get(), clip.audioData->getNumSamples(), clip.audioSampleRate }] = bpm;

    engine.pushUndoSnapshot();
    modifyTargetClip([offsetSec, beatPeriodSec, durSec](Clip& c)
    {
        // Keep user-activated warp markers, replace old inactive beat candidates
        c.warpMarkers.erase(
            std::remove_if(c.warpMarkers.begin(), c.warpMarkers.end(),
                           [](const Clip::WarpMarker& m) { return !m.active; }),
            c.warpMarkers.end());

        double tSec = offsetSec;
        while (tSec < 0.0)
            tSec += beatPeriodSec;

        const int maxMarkers = 512;
        int added = 0;
        for (; tSec < durSec && added < maxMarkers; tSec += beatPeriodSec)
        {
            const double norm = juce::jlimit(0.0001, 0.9999, tSec / durSec);
            bool tooClose = false;
            for (const auto& existing : c.warpMarkers)
            {
                if (std::abs(existing.dstNorm - norm) < 0.0002)
                {
                    tooClose = true;
                    break;
                }
            }
            if (!tooClose)
            {
                c.warpMarkers.push_back({ norm, norm, false });
                ++added;
            }
        }
        std::sort(c.warpMarkers.begin(), c.warpMarkers.end(),
                  [](const Clip::WarpMarker& a, const Clip::WarpMarker& b) { return a.dstNorm < b.dstNorm; });
    });
    refreshFromClip();
}

void AudioClipPanel::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (!waveBounds.contains(e.getPosition()))
    {
        Component::mouseWheelMove(e, wheel);
        return;
    }

    if (e.mods.isCtrlDown() || e.mods.isCommandDown())
    {
        const double anchorNorm = xToNorm(e.position.x);
        const double factor = (wheel.deltaY > 0.0f) ? 1.25 : (1.0 / 1.25);
        viewZoom = juce::jlimit(1.0, 64.0, viewZoom * factor);
        const float w = static_cast<float>(juce::jmax(1, waveBounds.getWidth() - 4));
        const double cursorLocal = juce::jlimit(0.0, 1.0, static_cast<double>(e.position.x - (waveBounds.getX() + 2)) / static_cast<double>(w));
        viewOffsetNorm = anchorNorm - cursorLocal * visibleSpanNorm();
        clampViewOffset();
        zoomLabel.setText(juce::String(viewZoom, 1) + "x", juce::dontSendNotification);
        repaint();
    }
    else
    {
        // Plain wheel pans horizontally when zoomed in
        const double panDelta = (static_cast<double>(-wheel.deltaY) + static_cast<double>(-wheel.deltaX)) * visibleSpanNorm() * 0.18;
        viewOffsetNorm += panDelta;
        clampViewOffset();
        repaint();
    }
}

void AudioClipPanel::mouseMove(const juce::MouseEvent& e)
{
    if (editSampleMode)
    {
        setMouseCursor(waveBounds.contains(e.getPosition()) ? juce::MouseCursor::CrosshairCursor
                                                            : juce::MouseCursor::NormalCursor);
        return;
    }
    Clip clip;
    if (findClipCopy(clip) != nullptr)
    {
        const int hit = findMarkerAt(e.position, clip);
        if (hit != hoverMarkerIdx)
        {
            hoverMarkerIdx = hit;
            setMouseCursor(hit >= 0 ? juce::MouseCursor::LeftRightResizeCursor
                                    : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }
}

void AudioClipPanel::mouseDown(const juce::MouseEvent& e)
{
    if (!waveBounds.contains(e.getPosition()))
        return;

    grabKeyboardFocus();

    // Middle mouse button (wheel click) grabs and pans the grid view
    if (e.mods.isMiddleButtonDown())
    {
        panningView = true;
        panStartX = e.position.x;
        panStartOffset = viewOffsetNorm;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }

    Clip clip;
    if (findClipCopy(clip) == nullptr)
        return;

    const int hit = findMarkerAt(e.position, clip);

    // Right-click brings up the full editing menu (Split, Join, Reverse, Pitch, etc.)
    if (e.mods.isRightButtonDown())
    {
        showEditContextMenu(e.getScreenPosition(), hit);
        return;
    }

    // Track cursor snapped to grid line for Ctrl+X splitting
    const double rawNorm = juce::jlimit(0.0, 1.0, xToNorm(e.position.x));
    const double snappedNorm = snapBtn.getToggleState()
                                   ? snapNormToGrid(rawNorm, juce::jmax(1, clip.lengthBeats))
                                   : rawNorm;
    cursorNorm = snappedNorm;
    hasCursor = true;

    if (editSampleMode)
    {
        draggingSelection = true;
        selAnchorNorm = snappedNorm;
        selStartNorm = snappedNorm;
        selEndNorm = snappedNorm;
        hasSelection = false;
        repaint();
        return;
    }

    if (hit < 0)
    {
        repaint();
        return;
    }

    engine.pushUndoSnapshot();
    draggingMarkerIdx = hit;
}

void AudioClipPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (panningView)
    {
        const float w = static_cast<float>(juce::jmax(1, waveBounds.getWidth() - 4));
        const double dxNorm = (static_cast<double>(e.position.x - panStartX) / static_cast<double>(w)) * visibleSpanNorm();
        viewOffsetNorm = panStartOffset - dxNorm;
        clampViewOffset();
        repaint();
        return;
    }

    if (draggingSelection)
    {
        Clip clip;
        if (findClipCopy(clip) == nullptr)
            return;
        const double rawNorm = juce::jlimit(0.0, 1.0, xToNorm(e.position.x));
        const double curNorm = snapBtn.getToggleState()
                                   ? snapNormToGrid(rawNorm, juce::jmax(1, clip.lengthBeats))
                                   : rawNorm;
        selStartNorm = selAnchorNorm;
        selEndNorm = curNorm;
        cursorNorm = curNorm;
        hasCursor = true;
        hasSelection = (std::abs(selEndNorm - selStartNorm) > 0.002);
        repaint();
        return;
    }

    if (draggingMarkerIdx < 0)
        return;
    double dst = xToNorm(e.position.x);
    modifyTargetClip([this, dst](Clip& c)
    {
        const int idx = draggingMarkerIdx;
        if (idx < 0 || idx >= static_cast<int>(c.warpMarkers.size()))
            return;
        double target = snapBtn.getToggleState() ? snapNormToGrid(dst, juce::jmax(1, c.lengthBeats)) : dst;
        const double minD = (idx > 0) ? (c.warpMarkers[static_cast<size_t>(idx - 1)].dstNorm + 0.0002) : 0.0001;
        const double maxD = (idx + 1 < static_cast<int>(c.warpMarkers.size()))
                                ? (c.warpMarkers[static_cast<size_t>(idx + 1)].dstNorm - 0.0002)
                                : 0.9999;
        c.warpMarkers[static_cast<size_t>(idx)].dstNorm = juce::jlimit(minD, maxD, target);
        c.warpMarkers[static_cast<size_t>(idx)].active = true;
    });
    repaint();
}

void AudioClipPanel::mouseUp(const juce::MouseEvent&)
{
    if (panningView)
    {
        panningView = false;
        setMouseCursor(editSampleMode ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
    }
    draggingSelection = false;
    draggingMarkerIdx = -1;
}

void AudioClipPanel::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (editSampleMode)
        return;
    if (!waveBounds.contains(e.getPosition()))
        return;
    if (!e.mods.isLeftButtonDown())
        return;

    Clip clip;
    if (findClipCopy(clip) == nullptr || clip.audioData == nullptr || clip.audioData->getNumSamples() <= 0)
        return;

    const int hit = findMarkerAt(e.position, clip);
    if (hit >= 0)
    {
        if (!clip.warpMarkers[static_cast<size_t>(hit)].active)
        {
            engine.pushUndoSnapshot();
            modifyTargetClip([hit](Clip& c)
            {
                if (hit >= 0 && hit < static_cast<int>(c.warpMarkers.size()))
                    c.warpMarkers[static_cast<size_t>(hit)].active = true;
            });
            repaint();
        }
        return;
    }

    const double clickNorm = juce::jlimit(0.0001, 0.9999, xToNorm(e.position.x));
    const double srcNorm = clip.mapDstToSrc(clickNorm);
    const double dstNorm = snapBtn.getToggleState()
                               ? juce::jlimit(0.0001, 0.9999, snapNormToGrid(clickNorm, juce::jmax(1, clip.lengthBeats)))
                               : clickNorm;

    engine.pushUndoSnapshot();
    modifyTargetClip([srcNorm, dstNorm](Clip& c)
    {
        for (auto& m : c.warpMarkers)
        {
            if (std::abs(m.dstNorm - dstNorm) < 0.0002)
            {
                m.active = true;
                return;
            }
        }
        c.warpMarkers.push_back({ srcNorm, dstNorm, true });
        std::sort(c.warpMarkers.begin(), c.warpMarkers.end(),
                  [](const Clip::WarpMarker& a, const Clip::WarpMarker& b) { return a.dstNorm < b.dstNorm; });
    });
    repaint();
}

bool AudioClipPanel::keyPressed(const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const bool isCtrlOrCmd = mods.isCtrlDown() || mods.isCommandDown();
    const int code = key.getKeyCode();
    if (isCtrlOrCmd && (code == 'x' || code == 'X'))
    {
        if (hasValidSelection())
            splitSelection();
        else
            splitClipAtNorm(hasCursor ? cursorNorm : 0.5);
        return true;
    }
    return false;
}

void AudioClipPanel::requestBpmAnalysisIfNeeded(const Clip& clip)
{
    if (clip.audioData == nullptr || clip.audioData->getNumSamples() <= 0 || clip.audioSampleRate <= 0.0)
    {
        currentBpmKey = {};
        analyzingBpm = false;
        lastDetectedBpm = 0.0;
        return;
    }

    const BpmCacheKey key { clip.audioData.get(), clip.audioData->getNumSamples(), clip.audioSampleRate };
    if (analyzingBpm
        && currentBpmKey.bufferPtr == key.bufferPtr
        && currentBpmKey.numSamples == key.numSamples
        && currentBpmKey.sampleRate == key.sampleRate)
    {
        return;
    }
    currentBpmKey = key;

    if (const auto it = bpmCache.find(key); it != bpmCache.end())
    {
        lastDetectedBpm = (it->second > 1.0) ? it->second : 0.0;
        analyzingBpm = false;
        return;
    }

    lastDetectedBpm = 0.0;
    analyzingBpm = true;

    std::shared_ptr<const juce::AudioBuffer<float>> bufCopy = clip.audioData;
    const double sr = clip.audioSampleRate;
    juce::Component::SafePointer<AudioClipPanel> safe(this);
    std::thread([safe, bufCopy, sr, key]()
    {
        const double bpm = (bufCopy != nullptr && bufCopy->getNumSamples() > 0 && sr > 0.0)
                               ? DustyDeckEngine::estimateBpm(*bufCopy, sr)
                               : 0.0;
        juce::MessageManager::callAsync([safe, key, bpm]()
        {
            if (safe == nullptr)
                return;
            safe->bpmCache[key] = (bpm > 1.0) ? bpm : -1.0;
            if (safe->currentBpmKey.bufferPtr == key.bufferPtr
                && safe->currentBpmKey.numSamples == key.numSamples
                && safe->currentBpmKey.sampleRate == key.sampleRate)
            {
                safe->analyzingBpm = false;
                if (bpm > 1.0)
                    safe->lastDetectedBpm = bpm;
                safe->refreshFromClip();
            }
        });
    }).detach();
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

    const BpmCacheKey key { clip.audioData.get(), clip.audioData->getNumSamples(), clip.audioSampleRate };
    const bool keyChanged = (key.bufferPtr != currentBpmKey.bufferPtr
                             || key.numSamples != currentBpmKey.numSamples
                             || key.sampleRate != currentBpmKey.sampleRate);
    if (keyChanged || (lastDetectedBpm <= 1.0 && !analyzingBpm && clip.audioData != nullptr && clip.audioData->getNumSamples() > 0 && clip.audioSampleRate > 0.0))
        requestBpmAnalysisIfNeeded(clip);

    const juce::String mkInfo = clip.warpMarkers.empty()
                                    ? ""
                                    : (" | " + juce::String(static_cast<int>(clip.warpMarkers.size())) + " mk");
    const juce::String bpmInfo = (lastDetectedBpm > 1.0)
                                     ? (" | " + juce::String(lastDetectedBpm, 1) + " BPM")
                                     : (analyzingBpm ? " | BPM: ..." : juce::String());
    infoLabel.setText("Bar " + juce::String(bar)
                      + " (" + juce::String(clip.lengthBeats) + "b) | "
                      + juce::String(durSec, 2) + "s | "
                      + juce::String(static_cast<int>(std::round(clip.audioSampleRate))) + "Hz"
                      + mkInfo
                      + bpmInfo
                      + "   [Ctrl+Wheel: Zoom | Mid-Drag: Pan | Ctrl+X: Split | Right-Click: Edit Menu | DblClick: Marker]",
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
    g.setColour(editSampleMode ? accentColour : lineColour);
    g.drawRoundedRectangle(wf.reduced(0.5f), 4.0f, editSampleMode ? 1.5f : 1.0f);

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

    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(waveBounds.reduced(2, 2));

    // Beat / bar grid overlay inside visible zoom window
    const int gid = gridBox.getSelectedId();
    const int lenBeats = juce::jmax(1, clip.lengthBeats);
    const int bpb = juce::jmax(1, static_cast<int>(std::round(engine.getBeatsPerBar())));
    const double vStart = viewOffsetNorm;
    const double vEnd = juce::jmin(1.0, viewOffsetNorm + visibleSpanNorm());
    if (gid > 1)
    {
        double divBeats = 1.0;
        switch (gid)
        {
            case 2: divBeats = static_cast<double>(bpb); break;
            case 3: divBeats = 2.0; break;
            case 4: divBeats = 1.0; break;
            case 5: divBeats = 0.5; break;
            case 6: divBeats = 0.25; break;
        case 7: divBeats = 0.125; break;
            default: break;
        }
        const int maxLines = 512;
        const double visibleBeats = (vEnd - vStart) * static_cast<double>(lenBeats);
        const double step = juce::jmax(divBeats, visibleBeats / static_cast<double>(maxLines));
        const double firstBeat = std::floor((vStart * lenBeats) / step) * step;
        for (double b = firstBeat; b <= vEnd * lenBeats + step; b += step)
        {
            if (b < 0.0 || b > lenBeats)
                continue;
            const float gx = normToX(b / static_cast<double>(lenBeats));
            const bool isBar = (std::abs(std::fmod(b, static_cast<double>(bpb))) < 1.0e-3);
            g.setColour(isBar ? lineColour.brighter(0.55f).withAlpha(0.75f)
                              : lineColour.withAlpha(0.35f));
            g.drawVerticalLine(static_cast<int>(gx), wf.getY() + 2.0f, wf.getBottom() - 2.0f);
        }
    }

    // Warped waveform rendering across visible zoomed window
    const int total = clip.audioData->getNumSamples();
    const int numCh = clip.audioData->getNumChannels();
    const float* dL = clip.audioData->getReadPointer(0);
    const float* dR = numCh > 1 ? clip.audioData->getReadPointer(1) : dL;
    const int widthPx = juce::jmax(1, waveBounds.getWidth() - 4);
    const float halfH = wf.getHeight() * 0.44f;

    const double visibleSamples = static_cast<double>(total) * (vEnd - vStart);
    if (visibleSamples <= static_cast<double>(widthPx) * 2.0)
    {
        // High-zoom sample polyline mode (ideal for direct pencil sample editing)
        juce::Path wavePath;
        bool started = false;
        for (int px = 0; px < widthPx; ++px)
        {
            const double dstNorm = vStart + (static_cast<double>(px) / static_cast<double>(widthPx)) * (vEnd - vStart);
            const double srcNorm = clip.mapDstToSrc(dstNorm);
            const double mapped = clip.reverse ? (1.0 - srcNorm) : srcNorm;
            const int sIdx = juce::jlimit(0, total - 1, static_cast<int>(mapped * (total - 1)));
            const float sample = juce::jlimit(-1.0f, 1.0f, 0.5f * (dL[sIdx] + dR[sIdx]) * clip.gain);
            const float x = wf.getX() + 2.0f + static_cast<float>(px);
            const float y = midY - sample * halfH;
            if (!started) { wavePath.startNewSubPath(x, y); started = true; }
            else wavePath.lineTo(x, y);
        }
        g.setColour(accentColour);
        g.strokePath(wavePath, juce::PathStrokeType(1.6f));
    }
    else
    {
        const int baseSpan = juce::jmax(1, static_cast<int>(visibleSamples / static_cast<double>(widthPx)));
        const int stride = juce::jmax(1, baseSpan / 8);
        g.setColour(accentColour.withAlpha(0.78f));
        for (int px = 0; px < widthPx; ++px)
        {
            const double dstNorm = vStart + (static_cast<double>(px) / static_cast<double>(widthPx)) * (vEnd - vStart);
            const double srcNorm = clip.mapDstToSrc(dstNorm);
            const double mapped = clip.reverse ? (1.0 - srcNorm) : srcNorm;
            const int sIdx = juce::jlimit(0, total - 1, static_cast<int>(mapped * (total - 1)));
            const int endIdx = juce::jmin(total, sIdx + baseSpan);
            float peak = 0.0f;
            for (int i = sIdx; i < endIdx; i += stride)
                peak = juce::jmax(peak, 0.5f * (std::abs(dL[i]) + std::abs(dR[i])));
            peak = juce::jmin(1.0f, peak * clip.gain);
            const float x = wf.getX() + 2.0f + static_cast<float>(px);
            g.drawVerticalLine(static_cast<int>(x), midY - peak * halfH, midY + peak * halfH);
        }
    }

    // Offset marker line (when no warp markers override source mapping)
    const bool hasActiveWarp = std::any_of(clip.warpMarkers.begin(), clip.warpMarkers.end(),
                                           [](const Clip::WarpMarker& m) { return m.active; });
    if (!hasActiveWarp && clip.audioSampleRate > 0.0 && total > 0)
    {
        const double dur = static_cast<double>(total) / clip.audioSampleRate;
        const double frac = juce::jlimit(0.0, 1.0, clip.audioOffsetSeconds / juce::jmax(0.001, dur));
        if (frac >= vStart && frac <= vEnd)
        {
            const float ox = normToX(frac);
            g.setColour(textColour.withAlpha(0.75f));
            g.drawVerticalLine(static_cast<int>(ox), wf.getY() + 2.0f, wf.getBottom() - 2.0f);
        }
    }

    // Mark-select grid range highlight (active in EDIT mode)
    if (hasValidSelection())
    {
        double a = 0.0, b = 0.0;
        getOrderedSelection(a, b);
        const float x0 = normToX(a);
        const float x1 = normToX(b);
        const juce::Rectangle<float> selRect(x0, wf.getY() + 2.0f, juce::jmax(1.0f, x1 - x0), wf.getHeight() - 4.0f);
        g.setColour(accentColour.withAlpha(0.20f));
        g.fillRect(selRect);
        g.setColour(accentColour.withAlpha(0.85f));
        g.drawVerticalLine(static_cast<int>(x0), wf.getY() + 2.0f, wf.getBottom() - 2.0f);
        g.drawVerticalLine(static_cast<int>(x1), wf.getY() + 2.0f, wf.getBottom() - 2.0f);
        const double selBeats = (b - a) * static_cast<double>(lenBeats);
        const juce::String selTxt = juce::String(selBeats, 2) + "b";
        g.setColour(accentColour.withAlpha(0.90f));
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.drawText(selTxt, static_cast<int>(x0) + 4, static_cast<int>(wf.getY()) + 4, 48, 12,
                   juce::Justification::centredLeft, false);
    }

    // Selected grid split cursor line (used by Ctrl+X)
    if (hasCursor && cursorNorm >= vStart && cursorNorm <= vEnd)
    {
        const float cx = normToX(cursorNorm);
        g.setColour(textColour.withAlpha(0.90f));
        g.drawVerticalLine(static_cast<int>(cx), wf.getY() + 2.0f, wf.getBottom() - 2.0f);
        juce::Path tri;
        tri.addTriangle(cx - 4.5f, wf.getY() + 2.0f, cx + 4.5f, wf.getY() + 2.0f, cx, wf.getY() + 8.0f);
        g.fillPath(tri);
    }

    // Warp markers: active = solid red handle, inactive beat candidate = hollow amber handle (double-click to activate)
    const float dashes[2] = { 5.0f, 4.0f };
    const float candDashes[2] = { 3.0f, 5.0f };
    for (int i = 0; i < static_cast<int>(clip.warpMarkers.size()); ++i)
    {
        const auto& wm = clip.warpMarkers[static_cast<size_t>(i)];
        if (wm.dstNorm < vStart - 0.01 || wm.dstNorm > vEnd + 0.01)
            continue;
        const float mx = normToX(wm.dstNorm);
        const bool focused = (i == draggingMarkerIdx || i == hoverMarkerIdx);
        if (wm.active)
        {
            const auto mCol = focused ? juce::Colour(0xffff758f) : juce::Colour(0xffe63946);
            g.setColour(mCol.withAlpha(focused ? 1.0f : 0.90f));
            g.drawDashedLine(juce::Line<float>(mx, wf.getY() + 9.0f, mx, wf.getBottom() - 2.0f),
                             dashes, 2, focused ? 2.2f : 1.6f);
            g.fillEllipse(mx - 4.5f, wf.getY() + 2.0f, 9.0f, 9.0f);
            g.setColour(juce::Colours::white.withAlpha(0.85f));
            g.drawEllipse(mx - 4.5f, wf.getY() + 2.0f, 9.0f, 9.0f, 1.0f);
        }
        else
        {
            const auto cCol = focused ? juce::Colour(0xffffd166) : juce::Colour(0xfff4a261);
            g.setColour(cCol.withAlpha(focused ? 0.90f : 0.50f));
            g.drawDashedLine(juce::Line<float>(mx, wf.getY() + 10.0f, mx, wf.getBottom() - 2.0f),
                             candDashes, 2, focused ? 1.6f : 1.1f);
            g.drawEllipse(mx - 4.0f, wf.getY() + 2.5f, 8.0f, 8.0f, focused ? 1.8f : 1.2f);
        }
    }
}

void AudioClipPanel::resized()
{
    auto area = getLocalBounds();
    auto bar = area.removeFromTop(30).reduced(8, 4);
    closeBtn.setBounds(bar.removeFromRight(26));
    bar.removeFromRight(6);
    deleteBtn.setBounds(bar.removeFromRight(30));
    bar.removeFromRight(4);
    consolidateBtn.setBounds(bar.removeFromRight(30));
    bar.removeFromRight(4);
    copyBtn.setBounds(bar.removeFromRight(30));
    bar.removeFromRight(4);
    splitBtn.setBounds(bar.removeFromRight(30));
    bar.removeFromRight(4);
    loadBtn.setBounds(bar.removeFromRight(32));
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
    reverseBtn.setBounds(row2.removeFromLeft(90));
    row2.removeFromLeft(6);
    syncBtn.setBounds(row2.removeFromLeft(126));
    row2.removeFromLeft(12);
    gridLabel.setBounds(row2.removeFromLeft(34));
    gridBox.setBounds(row2.removeFromLeft(74));
    row2.removeFromLeft(6);
    snapBtn.setBounds(row2.removeFromLeft(60));
    row2.removeFromLeft(6);
    quantizeBtn.setBounds(row2.removeFromLeft(78));
    row2.removeFromLeft(6);
    clearMkBtn.setBounds(row2.removeFromLeft(60));
    row2.removeFromLeft(6);
    editModeBtn.setBounds(row2.removeFromLeft(56));
    row2.removeFromLeft(6);
    detectBeatsBtn.setBounds(row2.removeFromLeft(58));
    row2.removeFromLeft(6);
    normBtn.setBounds(row2.removeFromLeft(46));
    row2.removeFromLeft(4);
    fadeInBtn.setBounds(row2.removeFromLeft(42));
    row2.removeFromLeft(4);
    fadeOutBtn.setBounds(row2.removeFromLeft(46));
    zoomLabel.setBounds(row2.removeFromRight(52));

    body.removeFromBottom(8);
    waveBounds = body;
}
} // namespace studio
