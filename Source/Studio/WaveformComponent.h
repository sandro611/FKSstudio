#pragma once
#include <JuceHeader.h>
#include "../../Shared.h"
#include "SliceTypes.h"
#include <functional>
#include <memory>

namespace studio::slicescr
{
class WaveformComponent : public juce::Component,
                          public juce::FileDragAndDropTarget
{
public:
    std::function<void(const juce::File&)> onFileDropped;
    std::function<void(int)> onSliceSelectedAndTriggered;
    std::function<void(int)> onSliceReleased;

    void setData(std::shared_ptr<const SampleData> newSample,
                 const SliceLayout& newLayout,
                 int selected,
                 uint32_t activeMask)
    {
        sample = std::move(newSample);
        layout = newLayout;
        selectedSlice = selected;
        activeSliceMask = activeMask;
        repaint();
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        for (const auto& f : files)
        {
            if (f.endsWithIgnoreCase(".wav") || f.endsWithIgnoreCase(".aif") ||
                f.endsWithIgnoreCase(".aiff") || f.endsWithIgnoreCase(".mp3") ||
                f.endsWithIgnoreCase(".flac") || f.endsWithIgnoreCase(".ogg"))
                return true;
        }
        return false;
    }

    void fileDragEnter(const juce::StringArray&, int, int) override { draggingOver = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { draggingOver = false; repaint(); }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        draggingOver = false;
        if (!files.isEmpty() && onFileDropped)
            onFileDropped(juce::File(files[0]));
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!sample || !sample->isValid() || getWidth() <= 0)
            return;

        const int total = sample->getNumSamples();
        const int clickedSample = static_cast<int>((static_cast<double>(e.x) / getWidth()) * total);

        for (int i = 0; i < layout.numSlices; ++i)
        {
            const size_t si = static_cast<size_t>(i);
            if (clickedSample >= layout.starts[si] && clickedSample <= layout.ends[si])
            {
                mouseHeldSlice = i;
                if (onSliceSelectedAndTriggered)
                    onSliceSelectedAndTriggered(i);
                break;
            }
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (mouseHeldSlice >= 0 && onSliceReleased)
            onSliceReleased(mouseHeldSlice);
        mouseHeldSlice = -1;
    }

    void paint(juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.setColour(background.darker(0.18f));
        g.fillRoundedRectangle(bounds, 6.0f);

        if (draggingOver)
        {
            g.setColour(accent);
            g.drawRoundedRectangle(bounds.reduced(1.5f), 6.0f, 2.5f);
        }
        else
        {
            g.setColour(lineColour);
            g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);
        }

        if (!sample || !sample->isValid())
        {
            g.setColour(dimText);
            g.setFont(juce::FontOptions(15.0f));
            g.drawText("Drop an audio sample here (WAV / AIFF / FLAC / MP3) or click Load Sample",
                       getLocalBounds(), juce::Justification::centred);
            return;
        }

        const int total = sample->getNumSamples();
        const float w = bounds.getWidth();
        const float h = bounds.getHeight();
        const float midY = bounds.getCentreY();

        for (int i = 0; i < layout.numSlices; ++i)
        {
            const size_t si = static_cast<size_t>(i);
            const float x0 = (static_cast<float>(layout.starts[si]) / total) * w;
            const float x1 = (static_cast<float>(layout.ends[si]) / total) * w;
            juce::Rectangle<float> sliceRect(x0, 2.0f, juce::jmax(1.0f, x1 - x0), h - 4.0f);

            const bool isSelected = (i == selectedSlice);
            const bool isPlaying = (activeSliceMask & (1u << i)) != 0;

            if (isPlaying)
                g.setColour(warnColour.withAlpha(0.28f));
            else if (isSelected)
                g.setColour(accent.withAlpha(0.20f));
            else if (i % 2 == 1)
                g.setColour(textColour.withAlpha(0.05f));
            else
                g.setColour(juce::Colours::transparentBlack);

            g.fillRect(sliceRect);
        }

        g.setColour(accent.brighter(0.20f));
        const int numPts = static_cast<int>(sample->minPeaks.size());
        for (int i = 0; i < numPts; ++i)
        {
            const float x = (static_cast<float>(i) / numPts) * w;
            const float yTop = midY - sample->maxPeaks[static_cast<size_t>(i)] * (h * 0.44f);
            const float yBot = midY - sample->minPeaks[static_cast<size_t>(i)] * (h * 0.44f);
            g.drawVerticalLine(static_cast<int>(x), yTop, juce::jmax(yTop + 1.0f, yBot));
        }

        g.setFont(juce::FontOptions(11.5f));
        for (int i = 0; i < layout.numSlices; ++i)
        {
            const size_t si = static_cast<size_t>(i);
            const float x0 = (static_cast<float>(layout.starts[si]) / total) * w;
            const float x1 = (static_cast<float>(layout.ends[si]) / total) * w;

            g.setColour(i == selectedSlice ? accent : lineColour.brighter(0.25f));
            if (i > 0)
                g.drawVerticalLine(static_cast<int>(x0), 2.0f, h - 2.0f);

            const int mapped = layout.scrambleOrder[si];
            juce::String label = juce::String(i + 1);
            if (mapped != i)
                label += "->" + juce::String(mapped + 1);

            g.setColour(i == selectedSlice ? accent : textColour);
            g.drawText(label, static_cast<int>(x0) + 4, 4, juce::jmax(20, static_cast<int>(x1 - x0) - 6), 16,
                       juce::Justification::left, false);
        }
    }

private:
    std::shared_ptr<const SampleData> sample;
    SliceLayout layout;
    int selectedSlice = 0;
    uint32_t activeSliceMask = 0;
    int mouseHeldSlice = -1;
    bool draggingOver = false;
};
} // namespace studio::slicescr
