#include "BeatToMidiEditor.h"
#include "../../Shared.h"

namespace studio::beattomidi
{
namespace
{
    using APVTS = juce::AudioProcessorValueTreeState;

    juce::Colour classColour (int cls)
    {
        switch (cls)
        {
            case beat::Kick:      return juce::Colour (0xffe5484d);
            case beat::Snare:     return juce::Colour (0xfff5a623);
            case beat::ClosedHat: return juce::Colour (0xffffd60a);
            case beat::OpenHat:   return juce::Colour (0xff8bd450);
            default:              return juce::Colour (0xff30c4c9);
        }
    }

    const char* const classLabels[5] = { "Kick", "Snare", "Closed Hat", "Open Hat", "Tom" };

    bool isAudioFile (const juce::String& path)
    {
        const auto ext = juce::File (path).getFileExtension().toLowerCase();
        return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac"
            || ext == ".mp3" || ext == ".ogg";
    }

    class WaveView : public juce::Component,
                     public juce::FileDragAndDropTarget
    {
    public:
        WaveView (BeatToMidiProcessor& p, std::function<void (const juce::File&)> onFile)
            : proc (p), loadFile (std::move (onFile)) {}

        bool isInterestedInFileDrag (const juce::StringArray& files) override
        {
            for (auto& f : files) if (isAudioFile (f)) return true;
            return false;
        }

        void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
        void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }

        void filesDropped (const juce::StringArray& files, int, int) override
        {
            dragOver = false;
            for (auto& f : files)
                if (isAudioFile (f)) { loadFile (juce::File (f)); break; }
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat();
            g.fillAll (background.darker (0.15f));

            if (dragOver)
            {
                g.setColour (accent.withAlpha (0.28f));
                g.fillRect (b);
            }

            if (! proc.hasSample())
            {
                g.setColour (textColour.withAlpha (0.7f));
                g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
                g.drawText ("Drop a drum loop here", getLocalBounds().withTrimmedBottom (24), juce::Justification::centred);
                g.setColour (dimText);
                g.setFont (juce::FontOptions (14.0f));
                g.drawText ("wav, aiff, flac, mp3 or ogg - or use the Open button",
                            getLocalBounds().withTrimmedTop (28), juce::Justification::centred);
                g.setColour (dragOver ? accent : lineColour);
                g.drawRect (b.reduced (2.0f), 1.5f);
                return;
            }

            const double dur = std::max (0.01, proc.getDuration());
            const auto& thumb = proc.getThumb();
            const float w = b.getWidth();

            const double beatSec = 60.0 / std::max (1.0, proc.getEffectiveBpm());
            for (int i = 0;; ++i)
            {
                const double t = proc.getAlignOffset() + i * beatSec;
                if (t > dur) break;
                const float x = b.getX() + (float) (t / dur) * w;
                const bool bar = (i % 4 == 0);
                g.setColour (textColour.withAlpha (bar ? 0.24f : 0.08f));
                g.fillRect (x - 0.5f, b.getY(), bar ? 1.5f : 1.0f, b.getHeight());
            }

            const float mid = b.getCentreY(), half = b.getHeight() * 0.42f;
            g.setColour (accent.withAlpha (0.75f));
            for (int x = 0; x < (int) w; ++x)
            {
                const size_t idx = juce::jmin (thumb.size() - 1, (size_t) ((float) x / w * (float) thumb.size()));
                const float amp = thumb[idx] * half;
                g.drawVerticalLine (x, mid - amp, mid + amp);
            }

            for (const auto& h : proc.getHits())
            {
                const float x = b.getX() + (float) (h.time / dur) * w;
                const auto col = classColour (h.cls);
                g.setColour (col.withAlpha (0.5f));
                g.fillRect (x - 1.0f, b.getY(), 2.0f, b.getHeight());
                g.setColour (col);
                g.fillEllipse (x - 4.0f, b.getY() + 8.0f + (float) h.cls * 13.0f - 4.0f, 8.0f, 8.0f);
            }

            if (proc.isPreviewPlaying())
            {
                const float x = b.getX() + (float) (proc.getPreviewTime() / dur) * w;
                g.setColour (textColour);
                g.fillRect (x - 1.0f, b.getY(), 2.0f, b.getHeight());
            }

            g.setColour (lineColour);
            g.drawRect (b, 1.0f);
        }

    private:
        BeatToMidiProcessor& proc;
        std::function<void (const juce::File&)> loadFile;
        bool dragOver = false;
    };

    class LaneView : public juce::Component
    {
    public:
        explicit LaneView (BeatToMidiProcessor& p) : proc (p) {}

        void paint (juce::Graphics& g) override
        {
            g.fillAll (background.darker (0.12f));

            const int labelW = 84;
            auto area = getLocalBounds().withTrimmedLeft (labelW).toFloat();
            const float rowH = (float) getHeight() / 5.0f;
            const double loopBeats = proc.getLoopBars() * 4.0;

            for (int r = 0; r < 5; ++r)
            {
                g.setColour (r % 2 == 0 ? panel : panelRaised.darker (0.15f));
                g.fillRect (0.0f, (float) r * rowH, (float) getWidth(), rowH);

                g.setColour (classColour (r));
                g.setFont (juce::FontOptions (13.0f));
                g.drawText (classLabels[r], 8, (int) ((float) r * rowH), labelW - 8, (int) rowH, juce::Justification::centredLeft);
            }

            if (! proc.hasSample())
            {
                g.setColour (lineColour);
                g.drawRect (getLocalBounds().toFloat(), 1.0f);
                return;
            }

            const double grid = BeatToMidiProcessor::quantGridBeats ((int) proc.apvts.getRawParameterValue ("quant")->load());
            if (grid > 0.0 && loopBeats / grid <= 256.0)
            {
                g.setColour (textColour.withAlpha (0.05f));
                for (double t = 0.0; t < loopBeats; t += grid)
                    g.fillRect (area.getX() + (float) (t / loopBeats) * area.getWidth(), 0.0f, 1.0f, (float) getHeight());
            }

            for (int beatIdx = 0; beatIdx < (int) loopBeats; ++beatIdx)
            {
                const bool bar = (beatIdx % 4 == 0);
                g.setColour (textColour.withAlpha (bar ? 0.25f : 0.10f));
                g.fillRect (area.getX() + (float) (beatIdx / loopBeats) * area.getWidth(), 0.0f, bar ? 1.5f : 1.0f, (float) getHeight());
            }

            for (const auto& n : proc.getNotes())
            {
                const float x = area.getX() + (float) (n.pos / loopBeats) * area.getWidth();
                g.setColour (classColour (n.cls).withAlpha (0.45f + 0.55f * (float) n.velocity / 127.0f));
                g.fillRoundedRectangle (x, (float) n.cls * rowH + 3.0f, std::max (4.0f, area.getWidth() * (float) (n.len / loopBeats)),
                                        rowH - 6.0f, 2.0f);
            }

            g.setColour (lineColour);
            g.drawRect (getLocalBounds().toFloat(), 1.0f);
        }

    private:
        BeatToMidiProcessor& proc;
    };

    class MidiDragPad : public juce::Component
    {
    public:
        explicit MidiDragPad (BeatToMidiProcessor& p) : proc (p) {}

        void paint (juce::Graphics& g) override
        {
            const bool empty = proc.getNotes().empty();
            auto b = getLocalBounds().toFloat().reduced (1.0f);
            const auto fill = empty ? panelRaised : accent;
            g.setColour (fill);
            g.fillRoundedRectangle (b, 8.0f);
            g.setColour (empty ? lineColour : accent.brighter (0.2f));
            g.drawRoundedRectangle (b, 8.0f, 1.0f);

            const auto onAccentText = accent.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;
            g.setColour (empty ? dimText : onAccentText);
            g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
            g.drawText (empty ? "No MIDI yet - load a drum loop first" : "Drag this MIDI sequence into your DAW",
                        getLocalBounds(), juce::Justification::centred);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging || e.getDistanceFromDragStart() < 8) return;
            if (proc.getNotes().empty()) return;

            const auto file = proc.getTempExportFile();
            if (! proc.exportMidi (file)) return;

            dragging = true;
            juce::DragAndDropContainer::performExternalDragDropOfFiles (
                juce::StringArray (file.getFullPathName()), false, this,
                [safe = juce::Component::SafePointer<MidiDragPad> (this)] { if (safe != nullptr) safe->dragging = false; });
        }

        void mouseUp (const juce::MouseEvent&) override { dragging = false; }

    private:
        BeatToMidiProcessor& proc;
        bool dragging = false;
    };

    class BeatToMidiEditor : public juce::AudioProcessorEditor,
                             public juce::FileDragAndDropTarget,
                             private juce::Timer
    {
    public:
        explicit BeatToMidiEditor (BeatToMidiProcessor& p)
            : AudioProcessorEditor (&p), proc (p),
              wave (p, [this] (const juce::File& f) { loadFile (f); }),
              lanes (p), pad (p)
        {
            setLookAndFeel (&localLookAndFeel);

            openBtn.setButtonText ("Open file...");
            openBtn.onClick = [this] { openFileDialog(); };

            fileLabel.setFont (juce::Font (juce::FontOptions (14.0f)));

            playBtn.setClickingTogglesState (false);
            playBtn.setButtonText ("Play sample");
            playBtn.onClick = [this] { proc.setPreviewPlaying (! proc.isPreviewPlaying()); };

            addToggle (autoBtn, "Auto tempo", "autoBpm");
            addBar (bpmSlider, "bpm");
            halfBtn.setButtonText ("/2");
            doubleBtn.setButtonText ("x2");
            halfBtn.onClick   = [this] { setManualTempo (proc.getEffectiveBpm() * 0.5); };
            doubleBtn.onClick = [this] { setManualTempo (proc.getEffectiveBpm() * 2.0); };
            addToggle (snapBtn, "Snap to loop length", "snapLoop");
            addToggle (alignBtn, "Start at first hit", "align");
            initLabel (quantLabel, "Quantize");
            addCombo (quantBox, "quant");
            initLabel (strengthLabel, "Strength");
            addBar (strengthSlider, "qStrength");

            static const int sensIndex[5] = { 0, 1, 2, -1, 3 };
            for (int i = 0; i < 5; ++i)
            {
                initLabel (colLabels[(size_t) i], classLabels[i]);
                colLabels[(size_t) i].setColour (juce::Label::textColourId, classColour (i));
                colLabels[(size_t) i].setJustificationType (juce::Justification::centred);

                static const char* onIds[5]   = { "onKick", "onSnare", "onHat", "onOpen", "onTom" };
                static const char* noteIds[5] = { "noteKick", "noteSnare", "noteHat", "noteOpen", "noteTom" };
                static const char* sensIds[4] = { "sensKick", "sensSnare", "sensHat", "sensTom" };

                addToggle (onBtns[(size_t) i], "Detect", onIds[i]);
                addSpinner (noteSliders[(size_t) i], noteIds[i]);

                if (sensIndex[i] >= 0)
                    addBar (sensSliders[(size_t) sensIndex[i]], sensIds[sensIndex[i]]);
            }
            initLabel (rowLabels[0], "Detect");
            initLabel (rowLabels[1], "MIDI note");
            initLabel (rowLabels[2], "Sensitivity");
            initLabel (openNote, "(uses Hat sensitivity)");
            openNote.setJustificationType (juce::Justification::centred);

            saveBtn.setButtonText ("Save .mid...");
            saveBtn.onClick = [this] { saveFileDialog(); };
            addToggle (embedBtn, "Embed tempo in file", "embedTempo");
            addToggle (playMidiBtn, "Play MIDI with transport", "playMidi");
            initLabel (chLabel, "MIDI ch");
            addSpinner (chSlider, "channel");

            for (juce::Component* c : std::initializer_list<juce::Component*> {
                     &openBtn, &fileLabel, &infoLabel, &playBtn, &halfBtn, &doubleBtn,
                     &wave, &lanes, &pad, &saveBtn })
                addAndMakeVisible (*c);

            applyFksTheme();
            setResizable (true, true);
            setResizeLimits (900, 640, 1800, 1100);
            setSize (1100, 740);
            startTimerHz (20);
        }

        ~BeatToMidiEditor() override
        {
            stopTimer();
            setLookAndFeel (nullptr);
        }

        bool isInterestedInFileDrag (const juce::StringArray& files) override
        {
            for (auto& f : files) if (isAudioFile (f)) return true;
            return false;
        }

        void filesDropped (const juce::StringArray& files, int, int) override
        {
            for (auto& f : files)
                if (isAudioFile (f)) { loadFile (juce::File (f)); break; }
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (background);
        }

        void resized() override
        {
            auto b = getLocalBounds().reduced (8);
            auto place = [] (juce::Rectangle<int>& row, juce::Component& c, int w)
            {
                c.setBounds (row.removeFromLeft (w));
                row.removeFromLeft (6);
            };

            auto top = b.removeFromTop (30);
            openBtn.setBounds (top.removeFromLeft (110));
            top.removeFromLeft (8);
            playBtn.setBounds (top.removeFromRight (120));
            fileLabel.setBounds (top);
            b.removeFromTop (6);

            wave.setBounds (b.removeFromTop (170));
            infoLabel.setBounds (b.removeFromTop (26));
            b.removeFromTop (2);

            auto r1 = b.removeFromTop (30);
            place (r1, autoBtn, 110);
            place (r1, bpmSlider, 160);
            place (r1, halfBtn, 40);
            place (r1, doubleBtn, 40);
            place (r1, snapBtn, 170);
            place (r1, alignBtn, 150);
            place (r1, quantLabel, 62);
            place (r1, quantBox, 120);
            place (r1, strengthLabel, 56);
            place (r1, strengthSlider, 120);
            b.removeFromTop (8);

            const int captionW = 90;
            auto table = b.removeFromTop (20 + 28 + 30 + 28);
            auto head = table.removeFromTop (20);
            auto detect = table.removeFromTop (28);
            auto notes = table.removeFromTop (30);
            auto sens = table;
            head.removeFromLeft (captionW);
            rowLabels[0].setBounds (detect.removeFromLeft (captionW));
            rowLabels[1].setBounds (notes.removeFromLeft (captionW));
            rowLabels[2].setBounds (sens.removeFromLeft (captionW));

            const int colW = head.getWidth() / 5;
            static const int sensIndex[5] = { 0, 1, 2, -1, 3 };
            for (int i = 0; i < 5; ++i)
            {
                colLabels[(size_t) i].setBounds (head.removeFromLeft (colW));
                onBtns[(size_t) i].setBounds (detect.removeFromLeft (colW).reduced (10, 2));
                noteSliders[(size_t) i].setBounds (notes.removeFromLeft (colW).reduced (30, 2));
                auto cell = sens.removeFromLeft (colW).reduced (10, 3);
                if (sensIndex[i] >= 0) sensSliders[(size_t) sensIndex[i]].setBounds (cell);
                else                   openNote.setBounds (cell);
            }
            b.removeFromTop (8);

            auto bottom = b.removeFromBottom (92);
            b.removeFromBottom (6);
            lanes.setBounds (b);

            pad.setBounds (bottom.removeFromTop (56));
            bottom.removeFromTop (6);
            auto brow = bottom.removeFromTop (28);
            place (brow, saveBtn, 120);
            place (brow, embedBtn, 170);
            place (brow, playMidiBtn, 200);
            place (brow, chLabel, 54);
            place (brow, chSlider, 100);
        }

    private:
        void applyFksTheme()
        {
            lastBg = background;
            lastAccent = accent;

            const auto onAccentText = accent.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white;

            localLookAndFeel.setColour (juce::TextButton::buttonColourId, panelRaised);
            localLookAndFeel.setColour (juce::TextButton::textColourOffId, textColour);
            localLookAndFeel.setColour (juce::TextButton::buttonOnColourId, accent);
            localLookAndFeel.setColour (juce::TextButton::textColourOnId, onAccentText);

            localLookAndFeel.setColour (juce::ToggleButton::textColourId, textColour);
            localLookAndFeel.setColour (juce::ToggleButton::tickColourId, accent);
            localLookAndFeel.setColour (juce::ToggleButton::tickDisabledColourId, dimText);

            localLookAndFeel.setColour (juce::ComboBox::backgroundColourId, panelRaised);
            localLookAndFeel.setColour (juce::ComboBox::textColourId, textColour);
            localLookAndFeel.setColour (juce::ComboBox::outlineColourId, lineColour);
            localLookAndFeel.setColour (juce::ComboBox::arrowColourId, accent);

            localLookAndFeel.setColour (juce::PopupMenu::backgroundColourId, panel);
            localLookAndFeel.setColour (juce::PopupMenu::textColourId, textColour);
            localLookAndFeel.setColour (juce::PopupMenu::highlightedBackgroundColourId, panelRaised.interpolatedWith (accent, 0.30f));
            localLookAndFeel.setColour (juce::PopupMenu::highlightedTextColourId, textColour);

            localLookAndFeel.setColour (juce::Slider::backgroundColourId, panelRaised);
            localLookAndFeel.setColour (juce::Slider::trackColourId, accent);
            localLookAndFeel.setColour (juce::Slider::thumbColourId, accent);
            localLookAndFeel.setColour (juce::Slider::textBoxTextColourId, textColour);
            localLookAndFeel.setColour (juce::Slider::textBoxBackgroundColourId, background.darker (0.10f));
            localLookAndFeel.setColour (juce::Slider::textBoxOutlineColourId, lineColour);

            fileLabel.setColour (juce::Label::textColourId, textColour);
            infoLabel.setColour (juce::Label::textColourId, accent);
            playBtn.setColour (juce::TextButton::buttonOnColourId, warnColour);
            playBtn.setColour (juce::TextButton::textColourOnId,
                               warnColour.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white);

            for (auto* l : { &quantLabel, &strengthLabel, &chLabel, &openNote,
                             &rowLabels[0], &rowLabels[1], &rowLabels[2] })
                l->setColour (juce::Label::textColourId, dimText);

            repaint();
            wave.repaint();
            lanes.repaint();
            pad.repaint();
        }

        void initLabel (juce::Label& l, const juce::String& text)
        {
            l.setText (text, juce::dontSendNotification);
            l.setColour (juce::Label::textColourId, dimText);
            addAndMakeVisible (l);
        }

        void addCombo (juce::ComboBox& box, const juce::String& id)
        {
            if (auto* cp = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (id)))
                box.addItemList (cp->choices, 1);
            comboAtts.push_back (std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, id, box));
            addAndMakeVisible (box);
        }

        void addBar (juce::Slider& s, const juce::String& id)
        {
            s.setSliderStyle (juce::Slider::LinearBar);
            sliderAtts.push_back (std::make_unique<APVTS::SliderAttachment> (proc.apvts, id, s));
            addAndMakeVisible (s);
        }

        void addSpinner (juce::Slider& s, const juce::String& id)
        {
            s.setSliderStyle (juce::Slider::IncDecButtons);
            s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 40, 24);
            sliderAtts.push_back (std::make_unique<APVTS::SliderAttachment> (proc.apvts, id, s));
            addAndMakeVisible (s);
        }

        void addToggle (juce::ToggleButton& b, const juce::String& text, const juce::String& id)
        {
            b.setButtonText (text);
            buttonAtts.push_back (std::make_unique<APVTS::ButtonAttachment> (proc.apvts, id, b));
            addAndMakeVisible (b);
        }

        void setParam (const juce::String& id, float realValue)
        {
            if (auto* prm = proc.apvts.getParameter (id))
            {
                prm->beginChangeGesture();
                prm->setValueNotifyingHost (prm->convertTo0to1 (realValue));
                prm->endChangeGesture();
            }
        }

        void setManualTempo (double bpm)
        {
            setParam ("bpm", (float) juce::jlimit (40.0, 300.0, bpm));
            setParam ("autoBpm", 0.0f);
        }

        void loadFile (const juce::File& f)
        {
            if (! proc.loadSampleFile (f))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not load file",
                                                        "This file could not be read, or it contains no usable audio.");
            wave.repaint();
            lanes.repaint();
        }

        void openFileDialog()
        {
            chooser = std::make_unique<juce::FileChooser> ("Choose a drum loop", juce::File(),
                                                           "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe = juce::Component::SafePointer<BeatToMidiEditor> (this)] (const juce::FileChooser& fc)
                                  {
                                      const auto f = fc.getResult();
                                      if (safe != nullptr && f.existsAsFile()) safe->loadFile (f);
                                  });
        }

        void saveFileDialog()
        {
            const auto name = proc.getTempExportFile().getFileName();
            chooser = std::make_unique<juce::FileChooser> ("Save MIDI",
                juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (name), "*.mid");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode
                                      | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [p = &proc] (const juce::FileChooser& fc)
                                  {
                                      const auto f = fc.getResult();
                                      if (f != juce::File()) p->exportMidi (f.withFileExtension ("mid"));
                                  });
        }

        void timerCallback() override
        {
            if (lastBg != background || lastAccent != accent)
                applyFksTheme();

            juce::String info;
            if (! proc.hasSample())
                info = "Drop a drum loop onto this window to convert it to MIDI";
            else
            {
                const bool autoTempo = proc.apvts.getRawParameterValue ("autoBpm")->load() > 0.5f;
                info = juce::String (proc.getEffectiveBpm(), 1) + " BPM";
                if (autoTempo) info << "  (detected " << juce::String (proc.getDetectedBpm(), 1) << ")";
                info << "     " << proc.getLoopBars() << (proc.getLoopBars() == 1 ? " bar" : " bars")
                     << "     " << (int) proc.getNotes().size() << " MIDI notes";
            }
            if (infoLabel.getText() != info) infoLabel.setText (info, juce::dontSendNotification);

            const auto name = proc.hasSample() ? proc.getSampleName() : juce::String ("No file loaded");
            if (fileLabel.getText() != name) fileLabel.setText (name, juce::dontSendNotification);

            const bool previewing = proc.isPreviewPlaying();
            playBtn.setToggleState (previewing, juce::dontSendNotification);
            playBtn.setButtonText (previewing ? "Stop" : "Play sample");

            wave.repaint();
            lanes.repaint();
            pad.repaint();
        }

        BeatToMidiProcessor& proc;
        juce::LookAndFeel_V4 localLookAndFeel;
        juce::Colour lastBg;
        juce::Colour lastAccent;

        juce::TextButton openBtn, playBtn, halfBtn, doubleBtn, saveBtn;
        juce::Label fileLabel, infoLabel, quantLabel, strengthLabel, chLabel, openNote;
        std::array<juce::Label, 5> colLabels;
        std::array<juce::Label, 3> rowLabels;
        juce::ToggleButton autoBtn, snapBtn, alignBtn, embedBtn, playMidiBtn;
        std::array<juce::ToggleButton, 5> onBtns;
        std::array<juce::Slider, 5> noteSliders;
        std::array<juce::Slider, 4> sensSliders;
        juce::Slider bpmSlider, strengthSlider, chSlider;
        juce::ComboBox quantBox;

        WaveView wave;
        LaneView lanes;
        MidiDragPad pad;
        std::unique_ptr<juce::FileChooser> chooser;

        std::vector<std::unique_ptr<APVTS::ComboBoxAttachment>> comboAtts;
        std::vector<std::unique_ptr<APVTS::SliderAttachment>> sliderAtts;
        std::vector<std::unique_ptr<APVTS::ButtonAttachment>> buttonAtts;
    };
} // namespace

juce::AudioProcessorEditor* createBeatToMidiEditor (BeatToMidiProcessor& p)
{
    return new BeatToMidiEditor (p);
}
} // namespace studio::beattomidi
