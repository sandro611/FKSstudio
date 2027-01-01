#include "MixerView.h"
#include "../Shared.h"
#include <algorithm>
#include <cstring>

namespace studio
{
namespace
{
constexpr int stripWidth = 152;
constexpr int masterStripWidth = 156;
constexpr int slotRowHeight = 18;
constexpr int slotRowGap = 2;

// Compact rectangular button LookAndFeel so FX slot controls and ST/M/S buttons
// stay crisp and legible without rounded-pill padding clipping text.
class CompactRectButtonLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    explicit CompactRectButtonLookAndFeel(bool alignLeftIn = false)
        : alignLeft(alignLeftIn) {}

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override
    {
        auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        auto base = backgroundColour;
        if (shouldDrawButtonAsDown)
            base = base.brighter(0.14f);
        else if (shouldDrawButtonAsHighlighted)
            base = base.brighter(0.08f);

        if (!button.isEnabled())
            base = base.withAlpha(0.5f);

        g.setColour(base);
        g.fillRoundedRectangle(bounds, 2.0f);

        auto outline = button.findColour(juce::ComboBox::outlineColourId);
        if (outline.isTransparent())
            outline = juce::Colour(0xff38404d);
        if (button.getToggleState())
            outline = button.findColour(juce::TextButton::textColourOnId).withAlpha(0.65f);
        else if (shouldDrawButtonAsHighlighted)
            outline = outline.brighter(0.25f);

        g.setColour(outline.withAlpha(button.isEnabled() ? outline.getFloatAlpha() : 0.35f));
        g.drawRoundedRectangle(bounds, 2.0f, 1.0f);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button,
                        bool /*shouldDrawButtonAsHighlighted*/,
                        bool /*shouldDrawButtonAsDown*/) override
    {
        const auto textCol = button.findColour(button.getToggleState()
                                                   ? juce::TextButton::textColourOnId
                                                   : juce::TextButton::textColourOffId)
                                 .withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.45f);
        g.setColour(textCol);

        const float fontSize = alignLeft ? 10.0f : (button.getWidth() <= 18 ? 9.5f : 10.0f);
        g.setFont(juce::Font(juce::FontOptions(fontSize, alignLeft ? juce::Font::plain : juce::Font::bold)));

        const auto bounds = alignLeft
            ? button.getLocalBounds().reduced(4, 0)
            : button.getLocalBounds().reduced(1, 0);
        g.drawFittedText(button.getButtonText(), bounds,
                         alignLeft ? juce::Justification::centredLeft : juce::Justification::centred,
                         1, 0.85f);
    }

private:
    bool alignLeft = false;
};

CompactRectButtonLookAndFeel& compactRectLnf()
{
    static CompactRectButtonLookAndFeel inst(false);
    return inst;
}

CompactRectButtonLookAndFeel& compactRectLeftLnf()
{
    static CompactRectButtonLookAndFeel inst(true);
    return inst;
}

juce::Colour mixerLaneTypeColour(LaneType type)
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

juce::String formatDb(float linearGain)
{
    if (linearGain <= 0.0001f)
        return "-inf";
    const float db = juce::Decibels::gainToDecibels(linearGain, -60.0f);
    if (db > 0.0f)
        return "+" + juce::String(db, 1) + "dB";
    return juce::String(db, 1) + "dB";
}

// DustyDeck-matched vertical & horizontal fader LookAndFeel.
class MixerFaderLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float /*minSliderPos*/, float /*maxSliderPos*/,
                          const juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        const auto thumbCol = slider.findColour(juce::Slider::thumbColourId);
        const auto grooveCol = juce::Colour(0xff232830);
        const auto borderCol = juce::Colour(0xff38404d);

        if (style == juce::Slider::LinearVertical)
        {
            const float cx = static_cast<float>(x) + static_cast<float>(width) * 0.5f;
            const float trackW = 4.0f;
            const float topY = static_cast<float>(y);
            const float trackH = static_cast<float>(height);

            // Neutral dark grey groove (no coloured fill below thumb)
            g.setColour(grooveCol);
            g.fillRoundedRectangle(cx - trackW * 0.5f, topY, trackW, trackH, 2.0f);
            g.setColour(borderCol.withAlpha(0.6f));
            g.drawRoundedRectangle(cx - trackW * 0.5f, topY, trackW, trackH, 2.0f, 0.8f);

            // Subtle scale tick marks
            g.setColour(juce::Colour(0xff525c6b).withAlpha(0.55f));
            for (int t = 0; t <= 4; ++t)
            {
                const float ty = topY + (trackH * static_cast<float>(t)) / 4.0f;
                const float tw = (t == 2) ? 11.0f : 6.0f;
                g.drawHorizontalLine(static_cast<int>(ty), cx - tw - 5.0f, cx - 5.0f);
                g.drawHorizontalLine(static_cast<int>(ty), cx + 5.0f, cx + tw + 5.0f);
            }

            // Rectangular theme-coloured fader cap
            const float capW = juce::jlimit(18.0f, 34.0f, static_cast<float>(width) * 0.72f);
            const float capH = 12.0f;
            const float capY = juce::jlimit(topY, topY + trackH - capH, sliderPos - capH * 0.5f);
            const juce::Rectangle<float> cap(cx - capW * 0.5f, capY, capW, capH);
            g.setColour(thumbCol);
            g.fillRoundedRectangle(cap, 2.5f);
            g.setColour(juce::Colours::black.withAlpha(0.55f));
            g.drawRoundedRectangle(cap, 2.5f, 1.0f);
            g.setColour(thumbCol.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white);
            g.drawHorizontalLine(static_cast<int>(cap.getCentreY()), cap.getX() + 3.0f, cap.getRight() - 3.0f);
            return;
        }

        if (style == juce::Slider::LinearHorizontal)
        {
            const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
            const float trackH = 4.0f;
            const float leftX = static_cast<float>(x);
            const float trackW = static_cast<float>(width);

            g.setColour(grooveCol);
            g.fillRoundedRectangle(leftX, cy - trackH * 0.5f, trackW, trackH, 2.0f);
            g.setColour(borderCol.withAlpha(0.6f));
            g.drawRoundedRectangle(leftX, cy - trackH * 0.5f, trackW, trackH, 2.0f, 0.8f);

            const float capW = 12.0f;
            const float capH = juce::jlimit(14.0f, 22.0f, static_cast<float>(height) * 0.80f);
            const float capX = juce::jlimit(leftX, leftX + trackW - capW, sliderPos - capW * 0.5f);
            const juce::Rectangle<float> cap(capX, cy - capH * 0.5f, capW, capH);
            g.setColour(thumbCol);
            g.fillRoundedRectangle(cap, 2.5f);
            g.setColour(juce::Colours::black.withAlpha(0.55f));
            g.drawRoundedRectangle(cap, 2.5f, 1.0f);
            g.setColour(thumbCol.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white);
            g.drawVerticalLine(static_cast<int>(cap.getCentreX()), cap.getY() + 3.0f, cap.getBottom() - 3.0f);
            return;
        }

        juce::LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, 0.0f, 0.0f, style, slider);
    }
};

// Isolated compact PopupMenu LookAndFeel synced live to the active FKSstudio theme.
class FxPopupLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    void syncTheme()
    {
        setColour(juce::PopupMenu::backgroundColourId, panel);
        setColour(juce::PopupMenu::textColourId, textColour);
        setColour(juce::PopupMenu::headerTextColourId, accent);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, panelRaised.interpolatedWith(accent, 0.28f));
        setColour(juce::PopupMenu::highlightedTextColourId, textColour);
    }

    juce::Font getPopupMenuFont() override
    {
        return juce::Font(juce::FontOptions(11.5f));
    }

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override
    {
        const auto r = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
        g.setColour(panel);
        g.fillRoundedRectangle(r, 4.0f);
        g.setColour(lineColour.brighter(0.18f));
        g.drawRoundedRectangle(r.reduced(0.5f), 4.0f, 1.0f);
    }

    void drawPopupMenuSectionHeader(juce::Graphics& g, const juce::Rectangle<int>& area,
                                    const juce::String& sectionName) override
    {
        g.setColour(accent);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawFittedText(sectionName, area.reduced(10, 0), juce::Justification::bottomLeft, 1);
    }

    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                           bool isSeparator, bool isActive, bool isHighlighted,
                           bool isTicked, bool hasSubMenu,
                           const juce::String& text, const juce::String& shortcutKeyText,
                           const juce::Drawable* icon, const juce::Colour* textColourToUse) override
    {
        juce::ignoreUnused(icon, shortcutKeyText);
        if (isSeparator)
        {
            const auto r = area.reduced(8, 0).toFloat();
            g.setColour(lineColour.brighter(0.12f));
            g.fillRect(r.getX(), r.getCentreY(), r.getWidth(), 1.0f);
            return;
        }

        auto r = area.reduced(3, 1);
        if (isHighlighted && isActive)
        {
            g.setColour(panelRaised.interpolatedWith(accent, 0.28f));
            g.fillRoundedRectangle(r.toFloat(), 3.0f);
        }

        const auto fg = textColourToUse != nullptr
                            ? *textColourToUse
                            : (isActive ? (isHighlighted ? textColour : textColour.withAlpha(0.92f)) : dimText.withAlpha(0.55f));
        g.setColour(fg);
        g.setFont(getPopupMenuFont());

        auto textArea = r.reduced(8, 0);
        if (hasSubMenu)
        {
            const auto arrow = textArea.removeFromRight(10).toFloat();
            juce::Path p;
            p.addTriangle(arrow.getX() + 2.0f, arrow.getCentreY() - 3.5f,
                          arrow.getX() + 2.0f, arrow.getCentreY() + 3.5f,
                          arrow.getX() + 6.5f, arrow.getCentreY());
            g.setColour(isHighlighted ? accent : dimText);
            g.fillPath(p);
            g.setColour(fg);
        }

        if (isTicked)
        {
            g.setColour(accent);
            g.fillEllipse(static_cast<float>(textArea.getX()), textArea.toFloat().getCentreY() - 2.5f, 5.0f, 5.0f);
            textArea.removeFromLeft(9);
            g.setColour(fg);
        }

        g.drawFittedText(text, textArea, juce::Justification::centredLeft, 1);
    }

    void getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator,
                                   int standardMenuItemHeight, int& idealWidth, int& idealHeight) override
    {
        juce::ignoreUnused(standardMenuItemHeight);
        if (isSeparator)
        {
            idealWidth = 50;
            idealHeight = 6;
            return;
        }
        const auto font = getPopupMenuFont();
        juce::GlyphArrangement ga;
        ga.addLineOfText(font, text, 0.0f, 0.0f);
        idealWidth = juce::jlimit(128, 280, static_cast<int>(ga.getBoundingBox(0, -1, true).getWidth()) + 34);
        idealHeight = 20;
    }

    int getMenuWindowFlags() override { return 0; }
};

FxPopupLookAndFeel& getFxPopupLookAndFeel()
{
    static FxPopupLookAndFeel lnf;
    lnf.syncTheme();
    return lnf;
}

struct FxPickerEntry
{
    enum class Kind { CoreInstrument, CoreEffect, Vst3 };
    Kind kind = Kind::CoreEffect;
    juce::String id;
    juce::String name;
    juce::String category;
    juce::PluginDescription vstDesc;
};

class FxPickerPopup final : public juce::Component,
                            private juce::ListBoxModel,
                            private juce::TextEditor::Listener
{
public:
    std::function<void(const FxPickerEntry&)> onPick;
    std::function<void()> onBrowseFile;
    std::function<void()> onScanVst3;

    FxPickerPopup(std::vector<FxPickerEntry> allEntries,
                  const juce::String& headerTitle,
                  bool isSwapMode)
        : entries(std::move(allEntries)), swapMode(isSwapMode)
    {
        setSize(276, 360);

        titleLabel.setText(headerTitle, juce::dontSendNotification);
        titleLabel.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        titleLabel.setColour(juce::Label::textColourId, accent);
        addAndMakeVisible(titleLabel);

        searchBox.setTextToShowWhenEmpty("Search effects, instruments, VST3...", dimText);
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

        browseBtn.setButtonText(swapMode ? "Swap .vst3..." : "Load .vst3...");
        browseBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        browseBtn.setColour(juce::TextButton::textColourOffId, textColour);
        browseBtn.onClick = [this]
        {
            auto cb = onBrowseFile;
            dismissCallOut();
            if (cb) cb();
        };
        addAndMakeVisible(browseBtn);

        if (!swapMode)
        {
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
        }

        rebuildFilter();
    }

    void focusSearch()
    {
        searchBox.grabKeyboardFocus();
    }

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

        auto searchRow = area.removeFromTop(24);
        clearSearchBtn.setBounds(searchRow.removeFromRight(22));
        searchRow.removeFromRight(3);
        searchBox.setBounds(searchRow);
        area.removeFromTop(6);

        auto footer = area.removeFromBottom(24);
        if (!swapMode)
        {
            scanBtn.setBounds(footer.removeFromRight(74));
            footer.removeFromRight(4);
        }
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
    void textEditorTextChanged(juce::TextEditor&) override
    {
        rebuildFilter();
    }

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

    int getNumRows() override
    {
        return static_cast<int>(filteredIndices.size());
    }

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
        juce::String badgeText = e.vstDesc.pluginFormatName.containsIgnoreCase("AudioUnit")
            ? "AU"
            : (e.vstDesc.pluginFormatName.isNotEmpty() ? e.vstDesc.pluginFormatName.toUpperCase() : juce::String("VST3"));
        if (e.kind == FxPickerEntry::Kind::CoreInstrument)
        {
            badgeCol = accent;
            badgeText = "INST";
        }
        else if (e.kind == FxPickerEntry::Kind::CoreEffect)
        {
            badgeCol = accent.brighter(0.20f);
            badgeText = "CORE";
        }

        g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
        g.setColour(badgeCol.withAlpha(0.90f));
        g.drawText(badgeText, width - 38, 0, 32, height, juce::Justification::centredRight, false);

        g.setFont(juce::Font(juce::FontOptions(11.5f)));
        g.setColour(selected ? textColour : textColour.withAlpha(0.92f));
        g.drawFittedText(e.name, 8, 0, width - 48, height, juce::Justification::centredLeft, 1);
    }

    void listBoxItemClicked(int row, const juce::MouseEvent&) override
    {
        pickRow(row);
    }

    void returnKeyPressed(int lastRowSelected) override
    {
        pickRow(lastRowSelected);
    }

    void pickSelected()
    {
        pickRow(listBox.getSelectedRow());
    }

    void pickRow(int row)
    {
        if (row < 0 || row >= static_cast<int>(filteredIndices.size()))
            return;
        const FxPickerEntry chosen = entries[filteredIndices[static_cast<size_t>(row)]];
        auto cb = onPick;
        dismissCallOut();
        if (cb) cb(chosen);
    }

    void dismissCallOut()
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }

    std::vector<FxPickerEntry> entries;
    std::vector<size_t> filteredIndices;
    bool swapMode = false;

    juce::Label titleLabel;
    juce::TextEditor searchBox;
    juce::TextButton clearSearchBtn;
    juce::ListBox listBox;
    juce::Label countLabel;
    juce::TextButton browseBtn;
    juce::TextButton scanBtn;
};
} // namespace

//  ---- LevelMeter --------------------------------------------------------------------------------

float LevelMeter::toNormalisedDb(float linear)
{
    if (linear <= 0.0001f)
        return 0.0f;
    const float db = juce::Decibels::gainToDecibels(linear, -60.0f);
    return juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 66.0f); // -60 dB .. +6 dB
}

void LevelMeter::pushPeaks(float newL, float newR)
{
    const float prevL = levelL;
    const float prevR = levelR;
    const float prevHoldL = holdL;
    const float prevHoldR = holdR;

    levelL = juce::jmax(newL, levelL * 0.86f);
    levelR = juce::jmax(newR, levelR * 0.86f);
    if (levelL < 0.0005f) levelL = 0.0f;
    if (levelR < 0.0005f) levelR = 0.0f;

    if (levelL >= holdL) { holdL = levelL; holdTicksL = 18; }
    else if (holdTicksL > 0) { --holdTicksL; }
    else { holdL *= 0.92f; if (holdL < 0.0005f) holdL = 0.0f; }

    if (levelR >= holdR) { holdR = levelR; holdTicksR = 18; }
    else if (holdTicksR > 0) { --holdTicksR; }
    else { holdR *= 0.92f; if (holdR < 0.0005f) holdR = 0.0f; }

    if (std::abs(levelL - prevL) > 0.001f || std::abs(levelR - prevR) > 0.001f
        || std::abs(holdL - prevHoldL) > 0.001f || std::abs(holdR - prevHoldR) > 0.001f
        || holdTicksL == 17 || holdTicksR == 17)
    {
        repaint();
    }
}

void LevelMeter::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(background.darker(0.35f));
    g.fillRoundedRectangle(bounds, 2.0f);
    g.setColour(lineColour);
    g.drawRoundedRectangle(bounds, 2.0f, 1.0f);

    const auto inner = bounds.reduced(1.5f);
    const float barGap = 2.0f;
    const float barW = (inner.getWidth() - barGap) * 0.5f;
    const int numSegs = juce::jlimit(8, 24, static_cast<int>(inner.getHeight() / 8.0f));
    const float gap = 2.0f;
    const float segH = (inner.getHeight() - gap * static_cast<float>(numSegs - 1)) / static_cast<float>(numSegs);
    const juce::Colour goodCol(0xff2ecc40);
    const juce::Colour warnCol(0xffe8b339);
    const juce::Colour clipCol(0xffe04f4f);

    auto drawColumn = [&](float x, float lvl, float hold)
    {
        const float norm = toNormalisedDb(lvl);
        const float holdNorm = toNormalisedDb(hold);
        const int holdIdx = holdNorm > 0.01f
            ? juce::jlimit(0, numSegs - 1, static_cast<int>(std::floor(holdNorm * static_cast<float>(numSegs))))
            : -1;
        for (int i = 0; i < numSegs; ++i)
        {
            const float frac = static_cast<float>(i + 1) / static_cast<float>(numSegs);
            const float y = inner.getBottom() - static_cast<float>(i + 1) * segH - static_cast<float>(i) * gap;
            const juce::Rectangle<float> seg(x, y, barW, juce::jmax(1.5f, segH));
            const bool lit = norm >= (frac - 0.5f / static_cast<float>(numSegs));
            const bool isHold = (i == holdIdx);
            const juce::Colour c = frac > 0.90f ? clipCol : (frac > 0.72f ? warnCol : goodCol);
            g.setColour((lit || isHold) ? (isHold && !lit ? c.withAlpha(0.85f) : c) : lineColour.withAlpha(0.32f));
            g.fillRoundedRectangle(seg, 1.0f);
        }
    };

    drawColumn(inner.getX(), levelL, holdL);
    drawColumn(inner.getX() + barW + barGap, levelR, holdR);
}

//  ---- ChannelStrip ------------------------------------------------------------------------------

ChannelStrip::ChannelStrip(StudioEngine& engineToUse, int laneIndexOrMaster, int subTrackIndexIn)
    : engine(engineToUse), laneIndex(laneIndexOrMaster), subTrackIndex(subTrackIndexIn)
{
    nameLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    nameLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(nameLabel);

    addFxBtn.onClick = [this] { showAddEffectMenu(); };
    addFxBtn.setLookAndFeel(&compactRectLnf());
    addAndMakeVisible(addFxBtn);

    fxViewport.setScrollBarsShown(true, false);
    fxViewport.setViewedComponent(&fxListContent, false);
    addAndMakeVisible(fxViewport);

    faderLnf = std::make_unique<MixerFaderLookAndFeel>();
    fader.setLookAndFeel(faderLnf.get());
    fader.setSliderStyle(juce::Slider::LinearVertical);
    fader.setRange(0.0, 2.0, 0.005);
    fader.setSkewFactorFromMidPoint(0.75);
    fader.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    fader.setDoubleClickReturnValue(true, isMaster() ? static_cast<double>(defaultMasterGain) : 1.0);
    fader.onValueChange = [this]
    {
        const float g = static_cast<float>(fader.getValue());
        if (isMaster())
            engine.setMasterGain(g);
        else if (auto* lane = engine.getLane(laneIndex))
        {
            if (isSubTrack())
                lane->subTrackGain[static_cast<size_t>(subTrackIndex)].store(g, std::memory_order_relaxed);
            else
                lane->gain.store(g);
            engine.markDirty();
        }
        updateGainLabel();
    };
    addAndMakeVisible(fader);

    gainLabel.setFont(juce::Font(juce::FontOptions(10.0f)));
    gainLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(gainLabel);

    addAndMakeVisible(meter);

    monoBtn.setClickingTogglesState(true);
    monoBtn.setTooltip("Toggle Stereo (ST) / Mono (MO) mode");
    monoBtn.onClick = [this]
    {
        const bool isMono = monoBtn.getToggleState();
        monoBtn.setButtonText(isMono ? "MO" : "ST");
        if (isMaster())
            engine.setMasterMono(isMono);
        else if (auto* lane = engine.getLane(laneIndex))
        {
            if (isSubTrack())
                lane->subTrackMono[static_cast<size_t>(subTrackIndex)].store(isMono, std::memory_order_relaxed);
            else
                lane->mono.store(isMono);
            engine.markDirty();
        }
    };
    monoBtn.setLookAndFeel(&compactRectLnf());
    addAndMakeVisible(monoBtn);

    if (!isMaster())
    {
        panKnob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        panKnob.setRange(-1.0, 1.0, 0.01);
        panKnob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        panKnob.setDoubleClickReturnValue(true, 0.0);
        panKnob.setTooltip("Pan (double-click to center)");
        panKnob.onValueChange = [this]
        {
            if (auto* lane = engine.getLane(laneIndex))
            {
                const float p = static_cast<float>(panKnob.getValue());
                if (isSubTrack())
                    lane->subTrackPan[static_cast<size_t>(subTrackIndex)].store(p, std::memory_order_relaxed);
                else
                    lane->pan.store(p);
                engine.markDirty();
            }
        };
        addAndMakeVisible(panKnob);

        muteBtn.setClickingTogglesState(true);
        muteBtn.onClick = [this]
        {
            if (auto* lane = engine.getLane(laneIndex))
            {
                if (isSubTrack() && lane->processor != nullptr)
                    lane->processor->setTrackMuted(subTrackIndex, muteBtn.getToggleState());
                else if (!isSubTrack())
                    lane->mute.store(muteBtn.getToggleState());
                engine.markDirty();
            }
        };
        muteBtn.setLookAndFeel(&compactRectLnf());
        addAndMakeVisible(muteBtn);

        soloBtn.setClickingTogglesState(true);
        soloBtn.onClick = [this]
        {
            if (auto* lane = engine.getLane(laneIndex))
            {
                if (isSubTrack() && lane->processor != nullptr)
                    lane->processor->setTrackSoloed(subTrackIndex, soloBtn.getToggleState());
                else if (!isSubTrack())
                    lane->solo.store(soloBtn.getToggleState());
                engine.markDirty();
            }
        };
        soloBtn.setLookAndFeel(&compactRectLnf());
        addAndMakeVisible(soloBtn);

        inDeviceBox.setTooltip("Input device / audio interface channel");
        inChannelBox.setTooltip("MIDI input channel (ALL or 1-16)");
        outDeviceBox.setTooltip("MIDI output device");
        outChannelBox.setTooltip("MIDI output channel (1-16)");
        monitorBtn.setClickingTogglesState(true);
        monitorBtn.setTooltip("Input monitoring: hear live audio/MIDI input through this channel");
        monitorBtn.onClick = [this]
        {
            engine.setLaneInputMonitor(laneIndex, monitorBtn.getToggleState());
        };

        addChildComponent(inDeviceBox);
        addChildComponent(inChannelBox);
        addChildComponent(outDeviceBox);
        addChildComponent(outChannelBox);
        addChildComponent(monitorBtn);
        rebuildIoControls();
    }

    refreshTheme();
    syncFromEngine();
    rebuildSlots();
}

ChannelStrip::~ChannelStrip()
{
    addFxBtn.setLookAndFeel(nullptr);
    monoBtn.setLookAndFeel(nullptr);
    muteBtn.setLookAndFeel(nullptr);
    soloBtn.setLookAndFeel(nullptr);
    for (auto& r : slotRows)
    {
        if (r == nullptr) continue;
        r->bypassBtn.setLookAndFeel(nullptr);
        r->nameBtn.setLookAndFeel(nullptr);
        r->swapBtn.setLookAndFeel(nullptr);
        r->upBtn.setLookAndFeel(nullptr);
        r->downBtn.setLookAndFeel(nullptr);
        r->removeBtn.setLookAndFeel(nullptr);
    }
    fader.setLookAndFeel(nullptr);
    fxViewport.setViewedComponent(nullptr, false);
}

void ChannelStrip::setHighlighted(bool on)
{
    if (highlighted != on)
    {
        highlighted = on;
        repaint();
    }
}

PluginRack* ChannelStrip::getRack() const
{
    if (isMaster())
        return &engine.getMasterRack();
    if (auto* lane = engine.getLane(laneIndex))
    {
        if (isSubTrack())
            return &lane->subTrackRacks[static_cast<size_t>(subTrackIndex)];
        return &lane->fxRack;
    }
    return nullptr;
}

void ChannelStrip::syncFromEngine()
{
    if (isMaster())
    {
        nameLabel.setText("MASTER", juce::dontSendNotification);
        if (!fader.isMouseButtonDown())
            fader.setValue(engine.getMasterGain(), juce::dontSendNotification);
        const bool mMono = engine.isMasterMono();
        monoBtn.setToggleState(mMono, juce::dontSendNotification);
        monoBtn.setButtonText(mMono ? "MO" : "ST");
        updateGainLabel();
        return;
    }

    if (auto* lane = engine.getLane(laneIndex))
    {
        if (isSubTrack())
        {
            const auto idx = static_cast<size_t>(subTrackIndex);
            juce::String title = "T" + juce::String(subTrackIndex + 1);
            if (lane->processor != nullptr)
            {
                const auto samplePath = lane->processor->getSamplePath(subTrackIndex);
                if (samplePath.isNotEmpty())
                    title << " " << juce::File(samplePath).getFileNameWithoutExtension();
                muteBtn.setToggleState(lane->processor->isTrackMuted(subTrackIndex), juce::dontSendNotification);
                soloBtn.setToggleState(lane->processor->isTrackSoloed(subTrackIndex), juce::dontSendNotification);
            }
            nameLabel.setText(title, juce::dontSendNotification);
            if (!fader.isMouseButtonDown())
                fader.setValue(lane->subTrackGain[idx].load(std::memory_order_relaxed), juce::dontSendNotification);
            if (!panKnob.isMouseButtonDown())
                panKnob.setValue(lane->subTrackPan[idx].load(std::memory_order_relaxed), juce::dontSendNotification);
            const bool sMono = lane->subTrackMono[idx].load(std::memory_order_relaxed);
            monoBtn.setToggleState(sMono, juce::dontSendNotification);
            monoBtn.setButtonText(sMono ? "MO" : "ST");
            updateGainLabel();
            return;
        }

        nameLabel.setText(lane->name, juce::dontSendNotification);
        if (!fader.isMouseButtonDown())
            fader.setValue(lane->gain.load(), juce::dontSendNotification);
        if (!panKnob.isMouseButtonDown())
            panKnob.setValue(lane->pan.load(), juce::dontSendNotification);
        const bool lMono = lane->mono.load();
        monoBtn.setToggleState(lMono, juce::dontSendNotification);
        monoBtn.setButtonText(lMono ? "MO" : "ST");
        muteBtn.setToggleState(lane->mute.load(), juce::dontSendNotification);
        soloBtn.setToggleState(lane->solo.load(), juce::dontSendNotification);
        monitorBtn.setToggleState(lane->inputMonitor.load(), juce::dontSendNotification);
        if (lane->type == LaneType::midi || lane->type == LaneType::vst)
        {
            inChannelBox.setSelectedId(juce::jlimit(0, 16, lane->midiInChannel.load()) + 1, juce::dontSendNotification);
            outChannelBox.setSelectedId(juce::jlimit(1, 16, lane->midiOutChannel.load()), juce::dontSendNotification);
        }
        updateGainLabel();
    }
}

void ChannelStrip::updateMeters()
{
    if (isMaster())
    {
        meter.pushPeaks(engine.consumeMasterPeakL(), engine.consumeMasterPeakR());
    }
    else if (auto* lane = engine.getLane(laneIndex))
    {
        if (isSubTrack())
        {
            const auto idx = static_cast<size_t>(subTrackIndex);
            meter.pushPeaks(lane->subTrackPeakL[idx].exchange(0.0f, std::memory_order_relaxed),
                            lane->subTrackPeakR[idx].exchange(0.0f, std::memory_order_relaxed));
        }
        else
        {
            meter.pushPeaks(lane->peakL.exchange(0.0f), lane->peakR.exchange(0.0f));
        }
    }
}

void ChannelStrip::rebuildIoControls()
{
    if (isMaster() || isSubTrack())
    {
        inDeviceBox.setVisible(false);
        inChannelBox.setVisible(false);
        outDeviceBox.setVisible(false);
        outChannelBox.setVisible(false);
        monitorBtn.setVisible(false);
        return;
    }
    auto* lane = engine.getLane(laneIndex);
    if (lane == nullptr)
        return;

    inDeviceBox.clear(juce::dontSendNotification);
    inChannelBox.clear(juce::dontSendNotification);
    outDeviceBox.clear(juce::dontSendNotification);
    outChannelBox.clear(juce::dontSendNotification);
    midiInIds.clear();
    midiOutIds.clear();

    if (lane->type == LaneType::midi || lane->type == LaneType::vst)
    {
        inDeviceBox.setVisible(true);
        inChannelBox.setVisible(true);
        outDeviceBox.setVisible(true);
        outChannelBox.setVisible(true);
        monitorBtn.setVisible(true);

        inDeviceBox.addItem("IN: Off", 1);
        int selIn = 1;
        const auto inDevices = juce::MidiInput::getAvailableDevices();
        for (int d = 0; d < inDevices.size(); ++d)
        {
            midiInIds.add(inDevices[d].identifier);
            inDeviceBox.addItem(inDevices[d].name, d + 2);
            if (lane->midiInId == inDevices[d].identifier)
                selIn = d + 2;
        }
        inDeviceBox.setSelectedId(selIn, juce::dontSendNotification);
        inDeviceBox.onChange = [this]
        {
            const int sel = inDeviceBox.getSelectedId();
            const juce::String devId = (sel >= 2 && sel - 2 < midiInIds.size()) ? midiInIds[sel - 2] : juce::String();
            engine.setLaneMidiInput(laneIndex, devId);
        };

        inChannelBox.addItem("ALL", 1);
        for (int ch = 1; ch <= 16; ++ch)
            inChannelBox.addItem("I:" + juce::String(ch), ch + 1);
        inChannelBox.setSelectedId(juce::jlimit(0, 16, lane->midiInChannel.load()) + 1, juce::dontSendNotification);
        inChannelBox.onChange = [this]
        {
            engine.setLaneMidiInputChannel(laneIndex, inChannelBox.getSelectedId() - 1);
        };

        outDeviceBox.addItem("OUT: Off", 1);
        int selOut = 1;
        const auto outDevices = juce::MidiOutput::getAvailableDevices();
        for (int d = 0; d < outDevices.size(); ++d)
        {
            midiOutIds.add(outDevices[d].identifier);
            outDeviceBox.addItem(outDevices[d].name, d + 2);
            if (lane->midiOutId == outDevices[d].identifier)
                selOut = d + 2;
        }
        outDeviceBox.setSelectedId(selOut, juce::dontSendNotification);
        outDeviceBox.onChange = [this]
        {
            const int sel = outDeviceBox.getSelectedId();
            const juce::String devId = (sel >= 2 && sel - 2 < midiOutIds.size()) ? midiOutIds[sel - 2] : juce::String();
            engine.setLaneMidiOutput(laneIndex, devId);
        };

        for (int ch = 1; ch <= 16; ++ch)
            outChannelBox.addItem("O:" + juce::String(ch), ch);
        outChannelBox.setSelectedId(juce::jlimit(1, 16, lane->midiOutChannel.load()), juce::dontSendNotification);
        outChannelBox.onChange = [this]
        {
            engine.setLaneMidiOutputChannel(laneIndex, outChannelBox.getSelectedId());
        };
    }
    else if (lane->type == LaneType::audio)
    {
        inDeviceBox.setVisible(true);
        inChannelBox.setVisible(false);
        outDeviceBox.setVisible(false);
        outChannelBox.setVisible(false);
        monitorBtn.setVisible(true);

        inDeviceBox.addItem("IN: Off", 1);
        const int numIn = engine.getAvailableAudioInputChannels();
        const int curCh = lane->audioInputChannel.load();
        const bool curStereo = lane->audioInputStereo.load();
        int selId = 1;
        for (int ch = 0; ch < numIn; ++ch)
        {
            const int id = 100 + ch;
            inDeviceBox.addItem("In " + juce::String(ch + 1), id);
            if (!curStereo && curCh == ch)
                selId = id;
        }
        for (int ch = 0; ch + 1 < numIn; ch += 2)
        {
            const int id = 200 + ch;
            inDeviceBox.addItem("In " + juce::String(ch + 1) + "+" + juce::String(ch + 2), id);
            if (curStereo && curCh == ch)
                selId = id;
        }
        inDeviceBox.setSelectedId(selId, juce::dontSendNotification);
        inDeviceBox.onChange = [this]
        {
            const int id = inDeviceBox.getSelectedId();
            if (id >= 200)
                engine.setLaneAudioInput(laneIndex, id - 200, true);
            else if (id >= 100)
                engine.setLaneAudioInput(laneIndex, id - 100, false);
            else
                engine.setLaneAudioInput(laneIndex, -1, false);
        };
    }
    else
    {
        inDeviceBox.setVisible(false);
        inChannelBox.setVisible(false);
        outDeviceBox.setVisible(false);
        outChannelBox.setVisible(false);
        monitorBtn.setVisible(false);
    }
}

void ChannelStrip::updateGainLabel()
{
    gainLabel.setText(formatDb(static_cast<float>(fader.getValue())), juce::dontSendNotification);
}

void ChannelStrip::rebuildSlots()
{
    fxListContent.removeAllChildren();
    for (auto& r : slotRows)
    {
        if (r == nullptr) continue;
        r->bypassBtn.setLookAndFeel(nullptr);
        r->nameBtn.setLookAndFeel(nullptr);
        r->swapBtn.setLookAndFeel(nullptr);
        r->upBtn.setLookAndFeel(nullptr);
        r->downBtn.setLookAndFeel(nullptr);
        r->removeBtn.setLookAndFeel(nullptr);
    }
    slotRows.clear();

    auto* rack = getRack();
    if (rack == nullptr)
        return;

    const int count = rack->getNumSlots();
    const int totalH = count * (slotRowHeight + slotRowGap);
    const int vpH = juce::jmax(1, fxViewport.getHeight());
    const int sbPad = (totalH > vpH) ? (fxViewport.getScrollBarThickness() + 2) : 0;
    const int contentW = juce::jmax(80, fxViewport.getWidth() - sbPad);

    for (int i = 0; i < count; ++i)
    {
        auto row = std::make_unique<SlotRow>();
        const juce::String name = rack->getPluginName(i);
        const bool bypassed = rack->isBypassed(i);

        row->bypassBtn.setClickingTogglesState(true);
        row->bypassBtn.setToggleState(!bypassed, juce::dontSendNotification);
        row->bypassBtn.setTooltip("Bypass / enable effect");
        row->bypassBtn.setColour(juce::TextButton::buttonColourId, background);
        row->bypassBtn.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.4f));
        row->bypassBtn.setColour(juce::TextButton::textColourOffId, dimText);
        row->bypassBtn.setColour(juce::TextButton::textColourOnId, accent);
        row->bypassBtn.onClick = [this, i]
        {
            if (auto* r = getRack())
                r->setBypassed(i, !slotRows[static_cast<size_t>(i)]->bypassBtn.getToggleState());
        };

        const bool isCoreFx = rack->isCoreEffect(i);
        const bool isCoreInst = rack->isCoreInstrument(i);
        const bool isCore = isCoreFx || isCoreInst;
        row->nameBtn.setButtonText(isCore ? ("* " + name) : name);
        row->nameBtn.setTooltip((isCoreInst ? "Open Core Instrument: " : (isCoreFx ? "Open Core Effect: " : "Open VST3: ")) + name);
        row->nameBtn.setColour(juce::TextButton::buttonColourId, isCore ? panelRaised.brighter(0.06f) : panelRaised);
        row->nameBtn.setColour(juce::TextButton::textColourOffId, bypassed ? dimText : (isCore ? accent.brighter(0.15f) : textColour));
        row->nameBtn.onClick = [this, i]
        {
            if (auto* r = getRack())
                r->openEditor(i);
        };

        row->swapBtn.setTooltip("Swap effect (keep slot)");
        row->swapBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        row->swapBtn.setColour(juce::TextButton::textColourOffId, accent);
        row->swapBtn.onClick = [this, i]
        {
            if (i >= 0 && i < static_cast<int>(slotRows.size()))
                showPluginMenu(slotRows[static_cast<size_t>(i)]->swapBtn, i);
        };

        row->upBtn.setTooltip("Move effect up");
        row->upBtn.setEnabled(i > 0);
        row->upBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        row->upBtn.setColour(juce::TextButton::textColourOffId, i > 0 ? textColour : dimText.withAlpha(0.4f));
        row->upBtn.onClick = [this, i]
        {
            if (auto* r = getRack())
            {
                r->movePlugin(i, i - 1);
                rebuildSlots();
            }
        };

        row->downBtn.setTooltip("Move effect down");
        row->downBtn.setEnabled(i + 1 < count);
        row->downBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        row->downBtn.setColour(juce::TextButton::textColourOffId, (i + 1 < count) ? textColour : dimText.withAlpha(0.4f));
        row->downBtn.onClick = [this, i]
        {
            if (auto* r = getRack())
            {
                r->movePlugin(i, i + 1);
                rebuildSlots();
            }
        };

        row->removeBtn.setTooltip("Remove effect");
        row->removeBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        row->removeBtn.setColour(juce::TextButton::textColourOffId, dimText);
        row->removeBtn.onClick = [this, i]
        {
            if (auto* r = getRack())
            {
                r->removePlugin(i);
                rebuildSlots();
            }
        };

        row->bypassBtn.setLookAndFeel(&compactRectLnf());
        row->nameBtn.setLookAndFeel(&compactRectLeftLnf());
        row->swapBtn.setLookAndFeel(&compactRectLnf());
        row->upBtn.setLookAndFeel(&compactRectLnf());
        row->downBtn.setLookAndFeel(&compactRectLnf());
        row->removeBtn.setLookAndFeel(&compactRectLnf());

        const int y = i * (slotRowHeight + slotRowGap);
        const int bypassW = 14;
        const int removeW = 13;
        const int downW   = 12;
        const int upW     = 12;
        const int swapW   = 16;
        const int gap     = 1;

        int rx = contentW;
        rx -= removeW;
        row->removeBtn.setBounds(rx, y, removeW, slotRowHeight);
        rx -= (gap + downW);
        row->downBtn.setBounds(rx, y, downW, slotRowHeight);
        rx -= (gap + upW);
        row->upBtn.setBounds(rx, y, upW, slotRowHeight);
        rx -= (gap + swapW);
        row->swapBtn.setBounds(rx, y, swapW, slotRowHeight);

        row->bypassBtn.setBounds(0, y, bypassW, slotRowHeight);
        const int nameX = bypassW + gap;
        row->nameBtn.setBounds(nameX, y, juce::jmax(20, rx - gap - nameX), slotRowHeight);

        fxListContent.addAndMakeVisible(row->bypassBtn);
        fxListContent.addAndMakeVisible(row->nameBtn);
        fxListContent.addAndMakeVisible(row->swapBtn);
        fxListContent.addAndMakeVisible(row->upBtn);
        fxListContent.addAndMakeVisible(row->downBtn);
        fxListContent.addAndMakeVisible(row->removeBtn);
        slotRows.push_back(std::move(row));
    }

    fxListContent.setSize(contentW, juce::jmax(1, count * (slotRowHeight + slotRowGap)));
}

void ChannelStrip::showAddEffectMenu()
{
    showPluginMenu(addFxBtn, -1);
}

void ChannelStrip::showPluginMenu(juce::Component& target, int replaceSlotIndex)
{
    const bool isSwap = (replaceSlotIndex >= 0);
    std::vector<FxPickerEntry> entries;

    // 1. Built-in Core Instruments (lane racks only)
    if (!isMaster())
    {
        const auto& instCatalog = getCoreInstrumentCatalog();
        for (const auto& inst : instCatalog)
        {
            FxPickerEntry e;
            e.kind = FxPickerEntry::Kind::CoreInstrument;
            e.id = inst.id;
            e.name = inst.name;
            e.category = inst.category;
            entries.push_back(std::move(e));
        }
    }

    // 2. Built-in Core Effects
    const auto& catalog = getCoreEffectCatalog();
    for (const auto& fx : catalog)
    {
        FxPickerEntry e;
        e.kind = FxPickerEntry::Kind::CoreEffect;
        e.id = fx.id;
        e.name = fx.name;
        e.category = fx.category;
        entries.push_back(std::move(e));
    }

    // 3. External VST3 Plugins (sorted alphabetically)
    std::vector<FxPickerEntry> vstEntries;
    const auto types = engine.getKnownPlugins().getTypes();
    for (const auto& desc : types)
    {
        if (desc.isInstrument || isCoreEffectDescription(desc))
            continue;
        FxPickerEntry e;
        e.kind = FxPickerEntry::Kind::Vst3;
        e.name = desc.name;
        e.category = desc.category.isNotEmpty() ? desc.category : "VST3";
        e.vstDesc = desc;
        vstEntries.push_back(std::move(e));
    }
    std::sort(vstEntries.begin(), vstEntries.end(),
              [](const FxPickerEntry& a, const FxPickerEntry& b)
              { return a.name.compareIgnoreCase(b.name) < 0; });
    for (auto& ve : vstEntries)
        entries.push_back(std::move(ve));

    juce::String headerTitle = "ADD EFFECT / INSTRUMENT";
    if (isSwap)
    {
        juce::String curName;
        if (auto* r = getRack())
            curName = r->getPluginName(replaceSlotIndex);
        headerTitle = "SWAP: " + curName.toUpperCase();
    }

    auto picker = std::make_unique<FxPickerPopup>(std::move(entries), headerTitle, isSwap);
    auto* pickerRaw = picker.get();
    juce::Component::SafePointer<ChannelStrip> safe(this);

    picker->onPick = [safe, replaceSlotIndex, isSwap](const FxPickerEntry& chosen)
    {
        if (safe == nullptr)
            return;
        juce::String err;
        bool ok = false;
        if (chosen.kind == FxPickerEntry::Kind::CoreInstrument)
        {
            if (safe->isSubTrack())
                ok = isSwap
                    ? safe->engine.replaceSubTrackCoreInstrument(safe->laneIndex, safe->subTrackIndex, replaceSlotIndex, chosen.id, err)
                    : safe->engine.addSubTrackCoreInstrument(safe->laneIndex, safe->subTrackIndex, chosen.id, err);
            else
                ok = isSwap
                    ? safe->engine.replaceLaneCoreInstrument(safe->laneIndex, replaceSlotIndex, chosen.id, err)
                    : safe->engine.addLaneCoreInstrument(safe->laneIndex, chosen.id, err);
            if (!ok)
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                       isSwap ? "Core Instrument Swap Failed" : "Core Instrument Load Failed", err);
        }
        else if (chosen.kind == FxPickerEntry::Kind::CoreEffect)
        {
            if (safe->isSubTrack())
                ok = isSwap
                    ? safe->engine.replaceSubTrackCoreEffect(safe->laneIndex, safe->subTrackIndex, replaceSlotIndex, chosen.id, err)
                    : safe->engine.addSubTrackCoreEffect(safe->laneIndex, safe->subTrackIndex, chosen.id, err);
            else if (isSwap)
                ok = safe->isMaster()
                    ? safe->engine.replaceMasterCoreEffect(replaceSlotIndex, chosen.id, err)
                    : safe->engine.replaceLaneCoreEffect(safe->laneIndex, replaceSlotIndex, chosen.id, err);
            else
                ok = safe->isMaster()
                    ? safe->engine.addMasterCoreEffect(chosen.id, err)
                    : safe->engine.addLaneCoreEffect(safe->laneIndex, chosen.id, err);
            if (!ok)
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                       isSwap ? "Core Effect Swap Failed" : "Core Effect Load Failed", err);
        }
        else
        {
            if (safe->isSubTrack())
                ok = isSwap
                    ? safe->engine.replaceSubTrackEffect(safe->laneIndex, safe->subTrackIndex, replaceSlotIndex, chosen.vstDesc, err)
                    : safe->engine.addSubTrackEffect(safe->laneIndex, safe->subTrackIndex, chosen.vstDesc, err);
            else if (isSwap)
                ok = safe->isMaster()
                    ? safe->engine.replaceMasterEffect(replaceSlotIndex, chosen.vstDesc, err)
                    : safe->engine.replaceLaneEffect(safe->laneIndex, replaceSlotIndex, chosen.vstDesc, err);
            else
                ok = safe->isMaster()
                    ? safe->engine.addMasterEffect(chosen.vstDesc, err)
                    : safe->engine.addLaneEffect(safe->laneIndex, chosen.vstDesc, err);
            if (!ok)
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                       isSwap ? "VST3 Swap Failed" : "VST3 Load Failed", err);
        }
        safe->rebuildSlots();
    };

    picker->onBrowseFile = [safe, replaceSlotIndex]
    {
        if (safe != nullptr)
            safe->browseVst3AndAdd(replaceSlotIndex);
    };

    picker->onScanVst3 = [safe]
    {
        if (safe == nullptr)
            return;
        const int count = safe->engine.scanDefaultVst3Plugins();
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,
                                               "VST3 Scan Complete",
                                               "Scanned " + juce::String(count) + " plugin file(s).");
    };

    // Launch as its own top-level desktop window (parent = nullptr) so it always
    // renders cleanly above DocumentWindow, docked Mixer, OpenGL, and AlwaysOnTop.
    const auto screenArea = target.getScreenBounds();
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(picker), screenArea, nullptr);
    box.setArrowSize(6.0f);
    box.setAlwaysOnTop(true);
    box.toFront(true);
    juce::MessageManager::callAsync([safePicker = juce::Component::SafePointer<FxPickerPopup>(pickerRaw)]
    {
        if (safePicker != nullptr)
            safePicker->focusSearch();
    });
}

void ChannelStrip::browseVst3AndAdd(int replaceSlotIndex)
{
    fileChooser = std::make_unique<juce::FileChooser>(
        replaceSlotIndex >= 0 ? "Swap with VST3 Effect" : "Select VST3 Effect",
        juce::File(),
#if JUCE_MAC
        "*.vst3;*.component"
#else
        "*.vst3"
#endif
    );
    juce::Component::SafePointer<ChannelStrip> safe(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode
                                 | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::canSelectDirectories,
                             [safe, replaceSlotIndex](const juce::FileChooser& fc)
    {
        if (safe == nullptr)
            return;
        const auto file = fc.getResult();
        if (file == juce::File())
            return;

        juce::String err;
        if (!safe->engine.addVst3File(file, err))
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                   "VST3 Load Failed", err);
            return;
        }

        const auto types = safe->engine.getKnownPlugins().getTypes();
        for (int i = types.size() - 1; i >= 0; --i)
        {
            if (types[i].fileOrIdentifier == file.getFullPathName())
            {
                juce::String loadErr;
                bool ok = false;
                if (safe->isSubTrack())
                    ok = (replaceSlotIndex >= 0)
                        ? safe->engine.replaceSubTrackEffect(safe->laneIndex, safe->subTrackIndex, replaceSlotIndex, types[i], loadErr)
                        : safe->engine.addSubTrackEffect(safe->laneIndex, safe->subTrackIndex, types[i], loadErr);
                else
                    ok = (replaceSlotIndex >= 0)
                        ? (safe->isMaster()
                            ? safe->engine.replaceMasterEffect(replaceSlotIndex, types[i], loadErr)
                            : safe->engine.replaceLaneEffect(safe->laneIndex, replaceSlotIndex, types[i], loadErr))
                        : (safe->isMaster()
                            ? safe->engine.addMasterEffect(types[i], loadErr)
                            : safe->engine.addLaneEffect(safe->laneIndex, types[i], loadErr));
                if (!ok)
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                           "VST3 Load Failed", loadErr);
                break;
            }
        }
        safe->rebuildSlots();
    });
}

void ChannelStrip::refreshTheme()
{
    juce::Colour stripCol = accent;
    if (isSubTrack())
        stripCol = trackColour(subTrackIndex);
    else if (!isMaster())
    {
        if (auto* lane = engine.getLane(laneIndex))
            stripCol = mixerLaneTypeColour(lane->type);
    }
    nameLabel.setColour(juce::Label::textColourId, isMaster() ? accent : stripCol);
    gainLabel.setColour(juce::Label::textColourId, dimText);

    addFxBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
    addFxBtn.setColour(juce::TextButton::textColourOffId, accent);

    fader.setColour(juce::Slider::trackColourId, accent);
    fader.setColour(juce::Slider::thumbColourId, accent);
    fader.setColour(juce::Slider::backgroundColourId, background.darker(0.25f));

    monoBtn.setColour(juce::ComboBox::outlineColourId, lineColour);
    monoBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
    monoBtn.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.4f));
    monoBtn.setColour(juce::TextButton::textColourOffId, dimText);
    monoBtn.setColour(juce::TextButton::textColourOnId, textColour);

    if (!isMaster())
    {
        panKnob.setColour(juce::Slider::rotarySliderFillColourId, accent);
        panKnob.setColour(juce::Slider::rotarySliderOutlineColourId, lineColour);
        panKnob.setColour(juce::Slider::thumbColourId, textColour);

        muteBtn.setColour(juce::ComboBox::outlineColourId, lineColour);
        muteBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        muteBtn.setColour(juce::TextButton::buttonOnColourId, commandColour.darker(0.35f));
        muteBtn.setColour(juce::TextButton::textColourOffId, textColour);
        muteBtn.setColour(juce::TextButton::textColourOnId, commandColour);

        soloBtn.setColour(juce::ComboBox::outlineColourId, lineColour);
        soloBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        soloBtn.setColour(juce::TextButton::buttonOnColourId, warnColour.darker(0.4f));
        soloBtn.setColour(juce::TextButton::textColourOffId, textColour);
        soloBtn.setColour(juce::TextButton::textColourOnId, warnColour);

        monitorBtn.setColour(juce::TextButton::buttonColourId, panelRaised);
        monitorBtn.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.45f));
        monitorBtn.setColour(juce::TextButton::textColourOffId, dimText);
        monitorBtn.setColour(juce::TextButton::textColourOnId, juce::Colours::white);

        for (auto* box : { &inDeviceBox, &inChannelBox, &outDeviceBox, &outChannelBox })
        {
            box->setColour(juce::ComboBox::backgroundColourId, panelRaised);
            box->setColour(juce::ComboBox::textColourId, textColour);
            box->setColour(juce::ComboBox::outlineColourId, lineColour);
            box->setColour(juce::ComboBox::arrowColourId, dimText);
        }
    }

    rebuildIoControls();
    rebuildSlots();
    repaint();
}

void ChannelStrip::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    if (isSubTrack())
    {
        g.setColour(highlighted ? panelRaised.brighter(0.05f) : panel.darker(0.24f));
        g.fillRect(bounds);

        const auto subCol = trackColour(subTrackIndex);
        // Subtle tinted header wash + dashed-feel double top bar to distinguish from main mixer.
        g.setColour(subCol.withAlpha(highlighted ? 0.14f : 0.07f));
        g.fillRect(0, 0, bounds.getWidth(), 24);
        g.setColour(subCol);
        g.fillRect(0, 0, bounds.getWidth(), 2);
        g.setColour(subCol.withAlpha(0.35f));
        g.fillRect(0, 4, bounds.getWidth(), 1);

        if (highlighted)
        {
            g.setColour(subCol.withAlpha(0.65f));
            g.drawRect(bounds.reduced(0, 0), 1);
        }
    }
    else
    {
        g.setColour(isMaster() ? panelRaised.darker(0.2f) : panel);
        g.fillRect(bounds);

        juce::Colour stripCol = accent;
        if (!isMaster())
        {
            if (auto* lane = engine.getLane(laneIndex))
                stripCol = mixerLaneTypeColour(lane->type);
        }
        g.setColour(stripCol);
        g.fillRect(0, 0, bounds.getWidth(), 3);
    }

    g.setColour(lineColour);
    g.drawVerticalLine(bounds.getWidth() - 1, 0.0f, static_cast<float>(bounds.getHeight()));
}

void ChannelStrip::resized()
{
    auto area = getLocalBounds().reduced(5, 6);
    area.removeFromTop(2);

    nameLabel.setBounds(area.removeFromTop(18));
    area.removeFromTop(2);

    addFxBtn.setBounds(area.removeFromTop(19));
    area.removeFromTop(3);

    fxViewport.setBounds(area.removeFromTop(78));
    area.removeFromTop(3);

    if (!isMaster() && !isSubTrack())
    {
        if (auto* lane = engine.getLane(laneIndex))
        {
            if (lane->type == LaneType::midi || lane->type == LaneType::vst)
            {
                auto r1 = area.removeFromTop(17);
                inChannelBox.setBounds(r1.removeFromRight(40));
                r1.removeFromRight(2);
                inDeviceBox.setBounds(r1);
                area.removeFromTop(2);
                auto r2 = area.removeFromTop(17);
                monitorBtn.setBounds(r2.removeFromRight(32));
                r2.removeFromRight(2);
                outChannelBox.setBounds(r2.removeFromRight(38));
                r2.removeFromRight(2);
                outDeviceBox.setBounds(r2);
                area.removeFromTop(3);
            }
            else if (lane->type == LaneType::audio)
            {
                auto r1 = area.removeFromTop(17);
                monitorBtn.setBounds(r1.removeFromRight(34));
                r1.removeFromRight(2);
                inDeviceBox.setBounds(r1);
                area.removeFromTop(3);
            }
        }
    }

    gainLabel.setBounds(area.removeFromBottom(14));
    area.removeFromBottom(2);

    // Fader and LED meter extend all the way down to the dB readout.
    auto faderCol = area.removeFromLeft(28);
    fader.setBounds(faderCol);

    area.removeFromLeft(6);
    auto meterCol = area.removeFromLeft(22);
    meter.setBounds(meterCol);

    area.removeFromLeft(8);
    auto sideCol = area;

    if (!isMaster())
    {
        panKnob.setBounds(sideCol.removeFromTop(40).withSizeKeepingCentre(40, 40));
        sideCol.removeFromTop(8);

        auto stRow = sideCol.removeFromTop(18);
        monoBtn.setBounds(stRow.withSizeKeepingCentre(juce::jmin(48, stRow.getWidth()), 18));
        sideCol.removeFromTop(4);

        auto msRow = sideCol.removeFromTop(18);
        const int halfW = (msRow.getWidth() - 3) / 2;
        muteBtn.setBounds(msRow.removeFromLeft(halfW));
        msRow.removeFromLeft(3);
        soloBtn.setBounds(msRow);
    }
    else
    {
        auto stRow = sideCol.removeFromTop(20);
        monoBtn.setBounds(stRow.withSizeKeepingCentre(juce::jmin(48, stRow.getWidth()), 18));
    }

    rebuildSlots();
}

//  ---- MixerView ---------------------------------------------------------------------------------

MixerView::MixerView(StudioEngine& engineToUse)
    : engine(engineToUse)
{
    lanesViewport.setScrollBarsShown(false, true);
    lanesViewport.setViewedComponent(&lanesContainer, false);
    addAndMakeVisible(lanesViewport);

    masterStrip = std::make_unique<ChannelStrip>(engine, -1);
    addAndMakeVisible(*masterStrip);

    lanesChanged();
    startTimerHz(30);
}

MixerView::~MixerView()
{
    stopTimer();
    lanesViewport.setViewedComponent(nullptr, false);
}

void MixerView::lanesChanged()
{
    lanesContainer.removeAllChildren();
    laneStrips.clear();

    const int count = engine.getNumLanes();
    for (int i = 0; i < count; ++i)
    {
        auto strip = std::make_unique<ChannelStrip>(engine, i);
        lanesContainer.addAndMakeVisible(*strip);
        laneStrips.push_back(std::move(strip));
    }

    if (masterStrip != nullptr)
    {
        masterStrip->syncFromEngine();
        masterStrip->rebuildSlots();
    }

    resized();
}

void MixerView::refreshTheme()
{
    for (auto& strip : laneStrips)
        strip->refreshTheme();
    if (masterStrip != nullptr)
        masterStrip->refreshTheme();
    repaint();
}

void MixerView::timerCallback()
{
    for (auto& strip : laneStrips)
    {
        strip->syncFromEngine();
        strip->updateMeters();
    }
    if (masterStrip != nullptr)
    {
        masterStrip->syncFromEngine();
        masterStrip->updateMeters();
    }
}

void MixerView::paint(juce::Graphics& g)
{
    g.fillAll(background);
    g.setColour(lineColour);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.drawVerticalLine(getWidth() - masterStripWidth - 1, 0.0f, static_cast<float>(getHeight()));
}

void MixerView::resized()
{
    auto area = getLocalBounds().withTrimmedTop(1);
    auto masterArea = area.removeFromRight(masterStripWidth);
    if (masterStrip != nullptr)
        masterStrip->setBounds(masterArea);

    lanesViewport.setBounds(area);

    const int h = juce::jmax(200, area.getHeight());
    const int totalW = static_cast<int>(laneStrips.size()) * stripWidth;
    lanesContainer.setSize(juce::jmax(area.getWidth(), totalW), h);

    for (size_t i = 0; i < laneStrips.size(); ++i)
        laneStrips[i]->setBounds(static_cast<int>(i) * stripWidth, 0, stripWidth, h);
}

//  ---- SubMixerView ------------------------------------------------------------------------------

SubMixerView::SubMixerView(StudioEngine& engineToUse)
    : engine(engineToUse)
{
    badgeLabel.setText("SUB", juce::dontSendNotification);
    badgeLabel.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    badgeLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(badgeLabel);

    titleLabel.setText("SUB-MIXER", juce::dontSendNotification);
    titleLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    titleLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(titleLabel);

    openTrackerBtn.setLookAndFeel(&compactRectLnf());
    openTrackerBtn.setTooltip("Open this lane in the Tracker view");
    openTrackerBtn.onClick = [this]
    {
        if (onOpenTrackerRequested && laneIndex >= 0)
            onOpenTrackerRequested(laneIndex);
    };
    addAndMakeVisible(openTrackerBtn);

    closeBtn.setLookAndFeel(&compactRectLnf());
    closeBtn.setTooltip("Close sub-mixer");
    closeBtn.onClick = [this]
    {
        if (onCloseRequested)
            onCloseRequested();
    };
    addAndMakeVisible(closeBtn);

    stripsViewport.setScrollBarsShown(false, true);
    stripsViewport.setViewedComponent(&stripsContainer, false);
    addAndMakeVisible(stripsViewport);

    refreshTheme();
}

SubMixerView::~SubMixerView()
{
    stopTimer();
    openTrackerBtn.setLookAndFeel(nullptr);
    closeBtn.setLookAndFeel(nullptr);
    stripsViewport.setViewedComponent(nullptr, false);
}

void SubMixerView::visibilityChanged()
{
    if (isVisible())
        startTimerHz(30);
    else
        stopTimer();
}

void SubMixerView::setLane(int newLaneIndex, int focusSubTrack)
{
    const bool laneChanged = (newLaneIndex != laneIndex);
    laneIndex = newLaneIndex;
    focusedSubTrack = focusSubTrack;

    if (laneChanged || subStrips.empty())
        rebuildStrips();
    else
    {
        for (auto& strip : subStrips)
            strip->setHighlighted(strip->getSubTrackIndex() == focusedSubTrack);
    }

    if (auto* lane = engine.getLane(laneIndex))
    {
        const juce::String ln = lane->name.trim().isNotEmpty() ? lane->name.trim() : ("LANE " + juce::String(laneIndex + 1));
        titleLabel.setText("SUB-MIXER  -  " + ln.toUpperCase() + "  (T1-T8)", juce::dontSendNotification);
    }
    else
    {
        titleLabel.setText("SUB-MIXER", juce::dontSendNotification);
    }

    if (focusedSubTrack >= 0)
    {
        const int targetX = focusedSubTrack * stripWidth;
        const int viewW = stripsViewport.getWidth();
        if (viewW > 0)
        {
            const int curX = stripsViewport.getViewPositionX();
            if (targetX < curX)
                stripsViewport.setViewPosition(targetX, 0);
            else if (targetX + stripWidth > curX + viewW)
                stripsViewport.setViewPosition(juce::jmax(0, targetX + stripWidth - viewW), 0);
        }
    }

    repaint();
}

void SubMixerView::rebuildStrips()
{
    stripsContainer.removeAllChildren();
    subStrips.clear();

    auto* lane = engine.getLane(laneIndex);
    if (lane == nullptr || lane->type != LaneType::tracker || lane->processor == nullptr)
    {
        resized();
        return;
    }

    for (int ch = 0; ch < FrankensteinAudioProcessor::channelCount; ++ch)
    {
        auto strip = std::make_unique<ChannelStrip>(engine, laneIndex, ch);
        strip->setHighlighted(ch == focusedSubTrack);
        stripsContainer.addAndMakeVisible(*strip);
        subStrips.push_back(std::move(strip));
    }

    resized();
}

void SubMixerView::refreshTheme()
{
    badgeLabel.setColour(juce::Label::backgroundColourId, accent.withAlpha(0.22f));
    badgeLabel.setColour(juce::Label::textColourId, accent);
    badgeLabel.setColour(juce::Label::outlineColourId, accent.withAlpha(0.55f));
    titleLabel.setColour(juce::Label::textColourId, textColour);

    for (auto* btn : { &openTrackerBtn, &closeBtn })
    {
        btn->setColour(juce::TextButton::buttonColourId, panelRaised);
        btn->setColour(juce::TextButton::textColourOffId, textColour);
        btn->setColour(juce::ComboBox::outlineColourId, lineColour);
    }

    for (auto& strip : subStrips)
        strip->refreshTheme();

    repaint();
}

void SubMixerView::timerCallback()
{
    if (!isVisible())
        return;
    for (auto& strip : subStrips)
    {
        strip->syncFromEngine();
        strip->updateMeters();
    }
}

void SubMixerView::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.fillAll(background.darker(0.32f));

    // Header bar background
    g.setColour(panelRaised.darker(0.25f));
    g.fillRect(0, 0, bounds.getWidth(), 26);

    // Accent double-line divider at the top to separate from Arranger canvas
    g.setColour(accent.withAlpha(0.85f));
    g.fillRect(0, 0, bounds.getWidth(), 2);
    g.setColour(lineColour);
    g.drawHorizontalLine(26, 0.0f, static_cast<float>(bounds.getWidth()));
}

void SubMixerView::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop(26).reduced(8, 3);

    badgeLabel.setBounds(header.removeFromLeft(36));
    header.removeFromLeft(8);

    closeBtn.setBounds(header.removeFromRight(24));
    header.removeFromRight(6);
    openTrackerBtn.setBounds(header.removeFromRight(98));
    header.removeFromRight(8);

    titleLabel.setBounds(header);

    area.removeFromTop(1);
    stripsViewport.setBounds(area);

    const int numStrips = static_cast<int>(subStrips.size());
    const int contentW = juce::jmax(area.getWidth(), numStrips * stripWidth);
    const int sbH = (numStrips * stripWidth > area.getWidth()) ? stripsViewport.getScrollBarThickness() : 0;
    const int stripH = juce::jmax(100, area.getHeight() - sbH);

    stripsContainer.setSize(contentW, stripH);
    for (int i = 0; i < numStrips; ++i)
        subStrips[static_cast<size_t>(i)]->setBounds(i * stripWidth, 0, stripWidth, stripH);
}
} // namespace studio
