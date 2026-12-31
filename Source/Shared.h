#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <functional>

//  ---- Colours ------------------------------------------------------------------------
//
//  The interface is drawn from one orange palette (the "base"). A colour theme
//  does not use a second palette: it moves every colour's hue to the theme's and
//  scales its saturation, so the dark panels pick up the theme's undertone and
//  the accents take its colour. The names below are variables, not constants, so
//  the theme can change while the window is open.

struct ColourTheme
{
    const char* name;
    juce::uint32 accentArgb;   // the theme's main colour, exactly as chosen
    float panelTint;           // how strongly the dark panels pick up the accent's hue (1 = as the base palette)
};

inline const std::array<ColourTheme, 6> colourThemes { {
    { "Lemon", 0xFFFCBA00, 1.00f },     // #FCBA00
    { "Night", 0xFF32537A, 0.95f },     // #32537A
    { "Fire",  0xFFFF5900, 1.00f },     // #FF5900
    { "Toxic", 0xFF72D600, 0.85f },     // #72D600
    { "Chalk", 0xFFF1F2ED, 0.06f },     // #F1F2ED
    { "Gum",   0xFFFFBFBF, 0.80f }      // #FFBFBF
} };

struct TimeSignaturePreset
{
    int numerator;
    int denominator;
    const char* label;
};

inline constexpr std::array<TimeSignaturePreset, 13> commonTimeSignatures { {
    { 2, 4,  "2/4"  },
    { 3, 4,  "3/4"  },
    { 4, 4,  "4/4"  },
    { 5, 4,  "5/4"  },
    { 6, 4,  "6/4"  },
    { 7, 4,  "7/4"  },
    { 3, 8,  "3/8"  },
    { 5, 8,  "5/8"  },
    { 6, 8,  "6/8"  },
    { 7, 8,  "7/8"  },
    { 9, 8,  "9/8"  },
    { 12, 8, "12/8" },
    { 2, 2,  "2/2"  }
} };

inline constexpr int defaultTimeSignatureIndex = 2;   // 4/4

inline double quarterNotesPerBar(int numerator, int denominator)
{
    return static_cast<double>(juce::jmax(1, numerator)) * (4.0 / static_cast<double>(juce::jmax(1, denominator)));
}

inline constexpr int baseColourTheme = 2;   // Fire

inline const juce::Colour baseBackground    = juce::Colour::fromRGB(12, 10, 9);
inline const juce::Colour basePanel         = juce::Colour::fromRGB(20, 17, 14);
inline const juce::Colour basePanelRaised   = juce::Colour::fromRGB(28, 24, 20);
inline const juce::Colour baseLineColour    = juce::Colour::fromRGB(40, 35, 30);
inline const juce::Colour baseTextColour    = juce::Colour::fromRGB(214, 205, 196);
inline const juce::Colour baseDimText       = juce::Colour::fromRGB(116, 105, 94);
inline const juce::Colour baseAccent        = juce::Colour::fromRGB(236, 146, 62);   // the main orange
inline const juce::Colour baseWarnColour    = juce::Colour::fromRGB(240, 190, 90);   // amber, for trim handles
inline const juce::Colour baseCommandColour = juce::Colour::fromRGB(224, 122, 96);   // warmer red-orange

//  Light mode base palette: soft light gray with subtle warm undertone so retint()
//  gives every colour theme the same undertone in light mode as in dark mode.
inline const juce::Colour lightBaseBackground  = juce::Colour::fromRGB(228, 224, 220);
inline const juce::Colour lightBasePanel       = juce::Colour::fromRGB(238, 235, 232);
inline const juce::Colour lightBasePanelRaised = juce::Colour::fromRGB(246, 244, 242);
inline const juce::Colour lightBaseLineColour  = juce::Colour::fromRGB(196, 190, 184);
inline const juce::Colour lightBaseTextColour  = juce::Colour::fromRGB(32, 29, 26);
inline const juce::Colour lightBaseDimText     = juce::Colour::fromRGB(108, 102, 96);

// Eight track colours, all close together, so the panel reads as one instrument
// rather than a rainbow.
inline const std::array<juce::Colour, 8> baseTrackColours {
    juce::Colour::fromRGB(236, 146, 62),  juce::Colour::fromRGB(228, 122, 74),
    juce::Colour::fromRGB(244, 176, 88),  juce::Colour::fromRGB(214, 108, 66),
    juce::Colour::fromRGB(250, 196, 118), juce::Colour::fromRGB(222, 136, 84),
    juce::Colour::fromRGB(238, 162, 70),  juce::Colour::fromRGB(206, 116, 92)
};

//  The colours the interface actually paints with. applyColourTheme() fills them in.
inline juce::Colour background    = baseBackground;
inline juce::Colour panel         = basePanel;
inline juce::Colour panelRaised   = basePanelRaised;
inline juce::Colour lineColour    = baseLineColour;
inline juce::Colour textColour    = baseTextColour;
inline juce::Colour dimText       = baseDimText;
inline juce::Colour accent        = baseAccent;
inline juce::Colour warnColour    = baseWarnColour;
inline juce::Colour commandColour = baseCommandColour;
inline std::array<juce::Colour, 8> trackColours = baseTrackColours;

inline int currentColourTheme = baseColourTheme;
inline bool lightMode = false;
inline float bgBrightnessDark  = 0.0f;   // -0.5 .. +0.5 (0 = default dark background)
inline float bgBrightnessLight = 0.0f;   // -0.5 .. +0.5 (0 = default light gray background)

inline float getCurrentBgBrightness() { return lightMode ? bgBrightnessLight : bgBrightnessDark; }

//  Track (and lane) colours repeat after the eighth.
inline juce::Colour trackColour(int index)
{
    return trackColours[static_cast<size_t>(((index % 8) + 8) % 8)];
}

//  A base-palette colour as it looks in a theme.
inline juce::Colour retint(juce::Colour base, int theme)
{
    const auto& t = colourThemes[static_cast<size_t>(juce::jlimit(0, static_cast<int>(colourThemes.size()) - 1, theme))];

    const juce::Colour themeAccent(t.accentArgb);

    //  The base accent becomes the theme's accent exactly.
    if (base == baseAccent)
        return themeAccent;

    float accentH = 0.0f, accentS = 0.0f, accentB = 0.0f;
    themeAccent.getHSB(accentH, accentS, accentB);
    float baseH = 0.0f, baseS = 0.0f, baseB = 0.0f;
    baseAccent.getHSB(baseH, baseS, baseB);

    float h = 0.0f, s = 0.0f, b = 0.0f;
    base.getHSB(h, s, b);

    //  Every colour keeps its place relative to the accent on the colour wheel.
    h = std::fmod(h + (accentH - baseH) + 1.0f, 1.0f);

    if (s >= 0.45f)
    {
        //  A colourful colour (amber, the command colour, the track colours) follows the accent's
        //  saturation and brightness.
        s = juce::jlimit(0.0f, 1.0f, s * (baseS > 0.0f ? accentS / baseS : 1.0f));
        b = juce::jlimit(0.0f, 1.0f, b * (baseB > 0.0f ? accentB / baseB : 1.0f));
        if (lightMode && b > 0.80f && s > 0.15f)
            b = juce::jlimit(0.0f, 0.82f, b);
    }
    else
    {
        //  Neutral surfaces and text pick up the theme's undertone.
        s = juce::jlimit(0.0f, lightMode ? 0.14f : 1.0f, s * t.panelTint);
    }
    return juce::Colour::fromHSV(h, s, b, base.getFloatAlpha());
}

inline juce::Colour shiftBrightness(juce::Colour c, float delta, float minB, float maxB)
{
    float h = 0.0f, s = 0.0f, b = 0.0f;
    c.getHSB(h, s, b);
    b = juce::jlimit(minB, maxB, b + delta);
    return juce::Colour::fromHSV(h, s, b, c.getFloatAlpha());
}

inline void applyColourTheme(int theme)
{
    currentColourTheme = juce::jlimit(0, static_cast<int>(colourThemes.size()) - 1, theme);

    background    = retint(lightMode ? lightBaseBackground  : baseBackground,  currentColourTheme);
    panel         = retint(lightMode ? lightBasePanel       : basePanel,       currentColourTheme);
    panelRaised   = retint(lightMode ? lightBasePanelRaised : basePanelRaised, currentColourTheme);
    lineColour    = retint(lightMode ? lightBaseLineColour  : baseLineColour,  currentColourTheme);
    textColour    = retint(lightMode ? lightBaseTextColour  : baseTextColour,  currentColourTheme);
    dimText       = retint(lightMode ? lightBaseDimText     : baseDimText,     currentColourTheme);

    const float rawBr = getCurrentBgBrightness();
    const float brDelta = (lightMode && rawBr < 0.0f) ? (rawBr * 0.88f) : (rawBr * 0.24f);
    if (std::abs(brDelta) > 0.0001f)
    {
        if (lightMode)
        {
            background  = shiftBrightness(background,  brDelta, 0.34f, 0.96f);
            panel       = shiftBrightness(panel,       brDelta, 0.38f, 0.98f);
            panelRaised = shiftBrightness(panelRaised, brDelta, 0.42f, 0.99f);
            lineColour  = shiftBrightness(lineColour,  brDelta, 0.26f, 0.88f);
        }
        else
        {
            background  = shiftBrightness(background,  brDelta, 0.01f, 0.28f);
            panel       = shiftBrightness(panel,       brDelta, 0.03f, 0.32f);
            panelRaised = shiftBrightness(panelRaised, brDelta, 0.06f, 0.37f);
            lineColour  = shiftBrightness(lineColour,  brDelta, 0.10f, 0.42f);
        }
    }
    accent        = retint(baseAccent, currentColourTheme);
    if (lightMode)
    {
        float ah = 0.0f, as = 0.0f, ab = 0.0f;
        accent.getHSB(ah, as, ab);
        if (as < 0.15f && ab > 0.78f)
            accent = juce::Colour::fromHSV(ah, as, 0.36f, 1.0f);   // keep White readable on light gray
        else if (ab > 0.86f)
            accent = juce::Colour::fromHSV(ah, juce::jlimit(0.0f, 1.0f, as * 1.08f), 0.78f, 1.0f);
    }
    warnColour    = retint(baseWarnColour, currentColourTheme);
    commandColour = retint(baseCommandColour, currentColourTheme);

    for (size_t i = 0; i < trackColours.size(); ++i)
        trackColours[i] = retint(baseTrackColours[i], currentColourTheme);
}

inline void setLightMode(bool enabled)
{
    lightMode = enabled;
    applyColourTheme(currentColourTheme);
}

inline void setCurrentBgBrightness(float value)
{
    const float clamped = juce::jlimit(-0.5f, 0.5f, value);
    if (lightMode)
        bgBrightnessLight = clamped;
    else
        bgBrightnessDark = clamped;
    applyColourTheme(currentColourTheme);
}

//  The chosen theme is a user preference, kept beside the library folder setting
//  rather than in the project.
inline juce::File colourThemeFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
             .getChildFile("FrankensteinTracker")
             .getChildFile("theme.txt");
}

inline juce::File colourModeFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
             .getChildFile("FrankensteinTracker")
             .getChildFile("theme_mode.txt");
}

inline void loadSavedColourTheme()
{
    const auto modeFile = colourModeFile();
    if (modeFile.existsAsFile())
    {
        const auto parts = juce::StringArray::fromTokens(modeFile.loadFileAsString().trim(), "|", "");
        if (parts.size() >= 1)
            lightMode = parts[0].trim().equalsIgnoreCase("light");
        if (parts.size() >= 2)
            bgBrightnessDark = juce::jlimit(-0.5f, 0.5f, parts[1].getFloatValue());
        if (parts.size() >= 3)
            bgBrightnessLight = juce::jlimit(-0.5f, 0.5f, parts[2].getFloatValue());
    }

    const auto file = colourThemeFile();
    if (file.existsAsFile())
    {
        auto name = file.loadFileAsString().trim();
        if      (name.equalsIgnoreCase("Yellow")) name = "Lemon";
        else if (name.equalsIgnoreCase("Blue"))   name = "Night";
        else if (name.equalsIgnoreCase("Orange")) name = "Fire";
        else if (name.equalsIgnoreCase("Green"))  name = "Toxic";
        for (size_t i = 0; i < colourThemes.size(); ++i)
        {
            if (name.equalsIgnoreCase(colourThemes[i].name))
            {
                applyColourTheme(static_cast<int>(i));
                return;
            }
        }
        applyColourTheme(baseColourTheme);
        return;
    }
    applyColourTheme(currentColourTheme);
}

inline void saveColourTheme()
{
    const auto file = colourThemeFile();
    file.getParentDirectory().createDirectory();
    file.replaceWithText(colourThemes[static_cast<size_t>(currentColourTheme)].name);
    const juce::String modeStr = juce::String(lightMode ? "light" : "dark")
                                 + "|" + juce::String(bgBrightnessDark, 3)
                                 + "|" + juce::String(bgBrightnessLight, 3);
    colourModeFile().replaceWithText(modeStr);
}

inline juce::String hexByte(int value)
{
    return juce::String::toHexString(juce::jlimit(0, 255, value)).toUpperCase().paddedLeft('0', 2);
}

inline juce::String formatSeconds(int frames, double sampleRate)
{
    if (sampleRate <= 0.0)
        return juce::String(frames) + " fr";
    return juce::String(static_cast<double>(frames) / sampleRate, 3) + " s";
}

//  Unified vector-drawn symbol button shared by the Studio top bar and Tracker undo/redo.
class SymbolButton final : public juce::Button
{
public:
    enum class Symbol
    {
        rewind,
        playStop,
        rec,
        recAuto,
        loop,
        metronome,
        undo,
        redo,
        newFile,
        openFile,
        saveFile,
        saveAsFile,
        packSave,
        prefs,
        pin,
        tracker,
        arranger,
        seq,
        mixer,
        bake,
        autoCurve,
        split,
        extend,
        shorten,
        cut,
        clear,
        close,
        draw,
        brush,
        join,
        mute,
        quant,
        random,
        copy,
        normalize,
        reverse,
        folder,
        trash,
        slice,
        writeCmd,
        updateCmd,
        clearTrim,
        refresh,
        plus,
        minus,
        themeMode,
        plasticGen,
        dustyDeck,
        cellection,
        pianoRoll,
        headphones,
        trackerEdit,
        pluginUi,
        octDown,
        octUp,
        humanize,
        randVel,
        scan,
        saveChops,
        bpmAuto,
        midiSend,
        midiRecv
    };

    SymbolButton(const juce::String& name, Symbol sym, bool toggles = false)
        : juce::Button(name), symbol(sym)
    {
        setClickingTogglesState(toggles);
    }

    void setSymbol(Symbol sym)
    {
        symbol = sym;
        repaint();
    }

    void setColours(juce::Colour bg, juce::Colour bgOn, juce::Colour fg, juce::Colour fgOn)
    {
        colBg = bg;
        colBgOn = bgOn;
        colFg = fg;
        colFgOn = fgOn;
        repaint();
    }

    void setActiveRecording(bool isRec)
    {
        if (activeRecording != isRec)
        {
            activeRecording = isRec;
            repaint();
        }
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        const bool on = getToggleState();
        const bool enabled = isEnabled();
        juce::Colour bg = on ? colBgOn : colBg;
        if (down)
            bg = bg.darker(0.18f);
        else if (highlighted && enabled)
            bg = bg.brighter(0.10f);

        g.setColour(bg);
        g.fillRoundedRectangle(bounds, 4.0f);
        g.setColour(on ? colFgOn.withAlpha(0.65f) : lineColour);
        g.drawRoundedRectangle(bounds, 4.0f, 1.0f);

        const juce::Colour fg = (on ? colFgOn : colFg).withAlpha(enabled ? 1.0f : 0.35f);
        const auto cx = bounds.getCentreX();
        const auto cy = bounds.getCentreY();
        g.setColour(fg);

        switch (symbol)
        {
            case Symbol::copy:
            {
                g.drawRoundedRectangle(cx - 5.5f, cy - 5.5f, 7.5f, 8.5f, 1.2f, 1.2f);
                g.setColour(bg);
                g.fillRoundedRectangle(cx - 1.5f, cy - 2.0f, 7.5f, 8.5f, 1.2f);
                g.setColour(fg);
                g.drawRoundedRectangle(cx - 1.5f, cy - 2.0f, 7.5f, 8.5f, 1.2f, 1.2f);
                break;
            }
            case Symbol::normalize:
            {
                g.drawLine(cx - 6.5f, cy - 5.2f, cx + 6.5f, cy - 5.2f, 1.2f);
                g.drawLine(cx - 6.5f, cy + 5.2f, cx + 6.5f, cy + 5.2f, 1.2f);
                g.drawLine(cx - 3.5f, cy + 1.8f, cx - 3.5f, cy - 1.8f, 1.5f);
                g.drawLine(cx, cy + 4.4f, cx, cy - 4.4f, 1.7f);
                g.drawLine(cx + 3.5f, cy + 2.5f, cx + 3.5f, cy - 2.5f, 1.5f);
                break;
            }
            case Symbol::reverse:
            {
                g.fillRect(cx - 6.2f, cy - 5.0f, 1.8f, 10.0f);
                juce::Path p;
                p.addTriangle(cx + 5.6f, cy - 5.0f, cx + 5.6f, cy + 5.0f, cx - 3.2f, cy);
                g.fillPath(p);
                break;
            }
            case Symbol::folder:
            {
                juce::Path p;
                p.startNewSubPath(cx - 6.5f, cy - 4.8f);
                p.lineTo(cx - 1.5f, cy - 4.8f);
                p.lineTo(cx, cy - 2.8f);
                p.lineTo(cx + 6.5f, cy - 2.8f);
                p.lineTo(cx + 6.5f, cy + 5.0f);
                p.lineTo(cx - 6.5f, cy + 5.0f);
                p.closeSubPath();
                g.strokePath(p, juce::PathStrokeType(1.3f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                break;
            }
            case Symbol::trash:
            {
                g.drawLine(cx - 5.5f, cy - 3.8f, cx + 5.5f, cy - 3.8f, 1.3f);
                g.drawLine(cx - 2.2f, cy - 5.6f, cx + 2.2f, cy - 5.6f, 1.3f);
                juce::Path p;
                p.startNewSubPath(cx - 4.2f, cy - 3.6f);
                p.lineTo(cx - 3.4f, cy + 5.6f);
                p.lineTo(cx + 3.4f, cy + 5.6f);
                p.lineTo(cx + 4.2f, cy - 3.6f);
                g.strokePath(p, juce::PathStrokeType(1.25f));
                g.drawLine(cx - 1.4f, cy - 1.2f, cx - 1.2f, cy + 3.6f, 1.0f);
                g.drawLine(cx + 1.4f, cy - 1.2f, cx + 1.2f, cy + 3.6f, 1.0f);
                break;
            }
            case Symbol::slice:
            {
                g.drawRoundedRectangle(cx - 6.8f, cy - 4.2f, 13.6f, 8.4f, 1.0f, 1.15f);
                g.drawLine(cx - 2.3f, cy - 6.0f, cx - 2.3f, cy + 6.0f, 1.2f);
                g.drawLine(cx + 2.3f, cy - 6.0f, cx + 2.3f, cy + 6.0f, 1.2f);
                break;
            }
            case Symbol::writeCmd:
            {
                g.drawLine(cx - 6.0f, cy - 3.5f, cx + 1.0f, cy - 3.5f, 1.3f);
                g.drawLine(cx - 6.0f, cy, cx + 0.0f, cy, 1.3f);
                g.drawLine(cx - 6.0f, cy + 3.5f, cx - 1.0f, cy + 3.5f, 1.3f);
                g.drawLine(cx + 4.0f, cy - 2.5f, cx + 4.0f, cy + 4.5f, 1.5f);
                g.drawLine(cx + 0.5f, cy + 1.0f, cx + 7.5f, cy + 1.0f, 1.5f);
                break;
            }
            case Symbol::updateCmd:
            {
                g.drawLine(cx - 6.2f, cy + 4.8f, cx + 5.8f, cy + 4.8f, 1.2f);
                juce::Path p;
                p.startNewSubPath(cx - 3.8f, cy + 2.8f);
                p.lineTo(cx - 2.8f, cy - 0.8f);
                p.lineTo(cx + 3.4f, cy - 5.6f);
                p.lineTo(cx + 5.6f, cy - 3.2f);
                p.lineTo(cx - 0.6f, cy + 1.6f);
                p.closeSubPath();
                g.strokePath(p, juce::PathStrokeType(1.2f));
                break;
            }
            case Symbol::clearTrim:
            {
                g.drawLine(cx - 6.2f, cy - 5.2f, cx - 6.2f, cy + 5.2f, 1.35f);
                g.drawLine(cx + 6.2f, cy - 5.2f, cx + 6.2f, cy + 5.2f, 1.35f);
                g.drawLine(cx - 4.0f, cy, cx + 4.0f, cy, 1.25f);
                g.drawLine(cx - 2.0f, cy - 2.5f, cx - 4.4f, cy, 1.25f);
                g.drawLine(cx - 2.0f, cy + 2.5f, cx - 4.4f, cy, 1.25f);
                g.drawLine(cx + 2.0f, cy - 2.5f, cx + 4.4f, cy, 1.25f);
                g.drawLine(cx + 2.0f, cy + 2.5f, cx + 4.4f, cy, 1.25f);
                break;
            }
            case Symbol::plus:
            {
                g.drawLine(cx - 5.0f, cy, cx + 5.0f, cy, 1.8f);
                g.drawLine(cx, cy - 5.0f, cx, cy + 5.0f, 1.8f);
                break;
            }
            case Symbol::minus:
            {
                g.drawLine(cx - 5.0f, cy, cx + 5.0f, cy, 1.8f);
                break;
            }
            case Symbol::refresh:
            {
                juce::Path arc;
                arc.addCentredArc(cx, cy, 5.2f, 5.2f, 0.0f, 0.55f, juce::MathConstants<float>::twoPi - 0.35f, true);
                g.strokePath(arc, juce::PathStrokeType(1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                juce::Path head;
                head.addTriangle(cx + 3.0f, cy - 6.6f, cx + 6.4f, cy - 2.4f, cx + 1.4f, cy - 2.0f);
                g.fillPath(head);
                break;
            }
            case Symbol::metronome:
            {
                juce::Path body;
                body.startNewSubPath(cx - 2.6f, cy - 6.0f);
                body.lineTo(cx + 2.6f, cy - 6.0f);
                body.lineTo(cx + 5.6f, cy + 5.8f);
                body.lineTo(cx - 5.6f, cy + 5.8f);
                body.closeSubPath();
                g.strokePath(body, juce::PathStrokeType(1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.drawLine(cx - 3.6f, cy + 2.6f, cx + 3.6f, cy + 2.6f, 1.0f);
                g.drawLine(cx, cy + 2.6f, cx + 4.4f, cy - 4.4f, 1.4f);
                g.fillEllipse(cx + 2.2f, cy - 4.2f, 2.8f, 2.8f);
                break;
            }
            case Symbol::rewind:
            {
                g.fillRect(cx - 6.0f, cy - 5.2f, 2.0f, 10.4f);
                juce::Path p;
                p.addTriangle(cx + 5.2f, cy - 5.5f, cx + 5.2f, cy + 5.5f, cx - 3.6f, cy);
                g.fillPath(p);
                break;
            }
            case Symbol::playStop:
            {
                if (on)
                {
                    g.fillRoundedRectangle(cx - 5.0f, cy - 5.0f, 10.0f, 10.0f, 1.2f);
                }
                else
                {
                    juce::Path p;
                    p.addTriangle(cx - 4.5f, cy - 6.0f, cx - 4.5f, cy + 6.0f, cx + 6.0f, cy);
                    g.fillPath(p);
                }
                break;
            }
            case Symbol::rec:
            {
                const float r = activeRecording ? 6.0f : 5.2f;
                g.setColour((on ? juce::Colours::white : juce::Colour(0xffe04848)).withAlpha(enabled ? 1.0f : 0.35f));
                g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
                if (on && !activeRecording)
                {
                    g.setColour(juce::Colours::white.withAlpha(0.85f));
                    g.drawEllipse(cx - 7.8f, cy - 7.8f, 15.6f, 15.6f, 1.2f);
                }
                break;
            }
            case Symbol::recAuto:
            {
                g.setColour((on ? juce::Colours::white : juce::Colour(0xffe04848)).withAlpha(enabled ? 1.0f : 0.35f));
                g.fillEllipse(cx - 3.4f, cy - 6.8f, 6.8f, 6.8f);
                juce::Path curve;
                curve.startNewSubPath(cx - 7.2f, cy + 5.6f);
                curve.lineTo(cx - 2.0f, cy + 2.4f);
                curve.lineTo(cx + 2.8f, cy + 5.8f);
                curve.lineTo(cx + 7.2f, cy + 1.8f);
                g.setColour(on ? juce::Colours::white : fg);
                g.strokePath(curve, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.fillEllipse(cx - 3.5f, cy + 0.9f, 3.0f, 3.0f);
                g.fillEllipse(cx + 1.3f, cy + 4.3f, 3.0f, 3.0f);
                break;
            }
            case Symbol::loop:
            {
                juce::Path arc;
                arc.addRoundedRectangle(cx - 6.8f, cy - 4.6f, 13.6f, 9.2f, 3.6f);
                g.strokePath(arc, juce::PathStrokeType(1.5f));
                juce::Path a1;
                a1.addTriangle(cx + 1.2f, cy - 7.0f, cx + 1.2f, cy - 2.2f, cx + 5.0f, cy - 4.6f);
                g.fillPath(a1);
                juce::Path a2;
                a2.addTriangle(cx - 1.2f, cy + 2.2f, cx - 1.2f, cy + 7.0f, cx - 5.0f, cy + 4.6f);
                g.fillPath(a2);
                break;
            }
            case Symbol::undo:
            {
                juce::Path arc;
                arc.addArc(cx - 5.0f, cy - 3.0f, 10.5f, 8.6f, -1.6f, 2.2f, true);
                g.strokePath(arc, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                juce::Path head;
                head.addTriangle(cx - 6.8f, cy - 1.2f, cx - 1.6f, cy - 5.6f, cx - 1.6f, cy + 1.0f);
                g.fillPath(head);
                break;
            }
            case Symbol::redo:
            {
                juce::Path arc;
                arc.addArc(cx - 5.5f, cy - 3.0f, 10.5f, 8.6f, -2.2f, 1.6f, true);
                g.strokePath(arc, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                juce::Path head;
                head.addTriangle(cx + 6.8f, cy - 1.2f, cx + 1.6f, cy - 5.6f, cx + 1.6f, cy + 1.0f);
                g.fillPath(head);
                break;
            }
            case Symbol::newFile:
            {
                juce::Path doc;
                doc.startNewSubPath(cx - 4.8f, cy - 6.2f);
                doc.lineTo(cx + 2.0f, cy - 6.2f);
                doc.lineTo(cx + 4.8f, cy - 3.2f);
                doc.lineTo(cx + 4.8f, cy + 6.2f);
                doc.lineTo(cx - 4.8f, cy + 6.2f);
                doc.closeSubPath();
                g.strokePath(doc, juce::PathStrokeType(1.4f));
                g.drawLine(cx, cy - 1.2f, cx, cy + 3.6f, 1.4f);
                g.drawLine(cx - 2.4f, cy + 1.2f, cx + 2.4f, cy + 1.2f, 1.4f);
                break;
            }
            case Symbol::openFile:
            {
                juce::Path f;
                f.startNewSubPath(cx - 6.8f, cy - 4.8f);
                f.lineTo(cx - 1.8f, cy - 4.8f);
                f.lineTo(cx - 0.2f, cy - 2.6f);
                f.lineTo(cx + 6.8f, cy - 2.6f);
                f.lineTo(cx + 6.8f, cy + 5.2f);
                f.lineTo(cx - 6.8f, cy + 5.2f);
                f.closeSubPath();
                g.strokePath(f, juce::PathStrokeType(1.4f));
                break;
            }
            case Symbol::saveFile:
            {
                g.drawRoundedRectangle(cx - 5.8f, cy - 5.8f, 11.6f, 11.6f, 1.6f, 1.4f);
                g.drawRect(cx - 3.2f, cy - 5.8f, 6.4f, 4.0f, 1.2f);
                g.fillRect(cx - 3.2f, cy + 0.8f, 6.4f, 4.2f);
                break;
            }
            case Symbol::saveAsFile:
            {
                g.drawRoundedRectangle(cx - 6.6f, cy - 5.8f, 10.6f, 11.2f, 1.5f, 1.4f);
                g.drawRect(cx - 4.2f, cy - 5.8f, 5.8f, 3.6f, 1.1f);
                g.drawLine(cx + 5.2f, cy + 0.2f, cx + 5.2f, cy + 5.6f, 1.5f);
                g.drawLine(cx + 2.5f, cy + 2.9f, cx + 7.9f, cy + 2.9f, 1.5f);
                break;
            }
            case Symbol::packSave:
            {
                // Archive box with downward pack arrow
                g.drawRoundedRectangle(cx - 6.2f, cy - 1.4f, 12.4f, 7.6f, 1.4f, 1.4f);
                g.drawLine(cx - 4.8f, cy - 1.4f, cx - 3.6f, cy - 4.8f, 1.3f);
                g.drawLine(cx + 4.8f, cy - 1.4f, cx + 3.6f, cy - 4.8f, 1.3f);
                g.drawLine(cx - 3.6f, cy - 4.8f, cx + 3.6f, cy - 4.8f, 1.3f);
                g.drawLine(cx, cy - 2.0f, cx, cy + 3.6f, 1.5f);
                g.drawLine(cx - 2.6f, cy + 1.4f, cx, cy + 3.8f, 1.4f);
                g.drawLine(cx + 2.6f, cy + 1.4f, cx, cy + 3.8f, 1.4f);
                break;
            }
            case Symbol::prefs:
            {
                g.drawEllipse(cx - 3.2f, cy - 3.2f, 6.4f, 6.4f, 1.6f);
                for (int k = 0; k < 8; ++k)
                {
                    const float a = static_cast<float>(k) * (juce::MathConstants<float>::twoPi / 8.0f);
                    g.drawLine(cx + std::cos(a) * 4.4f, cy + std::sin(a) * 4.4f,
                               cx + std::cos(a) * 6.8f, cy + std::sin(a) * 6.8f, 1.8f);
                }
                break;
            }
            case Symbol::pin:
            {
                g.drawLine(cx - 3.6f, cy - 5.2f, cx + 3.6f, cy - 5.2f, 1.8f);
                g.fillRect(cx - 2.2f, cy - 5.0f, 4.4f, 4.4f);
                g.drawLine(cx - 4.5f, cy - 0.4f, cx + 4.5f, cy - 0.4f, 1.6f);
                g.drawLine(cx, cy - 0.2f, cx, cy + 6.4f, 1.6f);
                break;
            }
            case Symbol::tracker:
            {
                for (int col = 0; col < 3; ++col)
                {
                    const float x = cx - 5.5f + static_cast<float>(col) * 4.5f;
                    g.fillRect(x, cy - 5.5f, 2.2f, 3.0f);
                    g.fillRect(x, cy - 1.2f, 2.2f, 3.0f);
                    g.fillRect(x, cy + 3.1f, 2.2f, 3.0f);
                }
                break;
            }
            case Symbol::arranger:
            {
                g.fillRoundedRectangle(cx - 6.8f, cy - 5.4f, 8.2f, 2.8f, 1.0f);
                g.fillRoundedRectangle(cx - 3.2f, cy - 1.4f, 10.0f, 2.8f, 1.0f);
                g.fillRoundedRectangle(cx - 6.8f, cy + 2.6f, 11.4f, 2.8f, 1.0f);
                break;
            }
            case Symbol::seq:
            {
                for (int r = 0; r < 3; ++r)
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        const float x = cx - 5.6f + static_cast<float>(c) * 4.2f;
                        const float y = cy - 5.6f + static_cast<float>(r) * 4.2f;
                        if ((r + c) % 2 == 0)
                            g.fillRoundedRectangle(x, y, 2.9f, 2.9f, 0.7f);
                        else
                            g.drawRoundedRectangle(x, y, 2.9f, 2.9f, 0.7f, 1.0f);
                    }
                }
                break;
            }
            case Symbol::mixer:
            {
                for (int k = 0; k < 3; ++k)
                {
                    const float x = cx - 5.0f + static_cast<float>(k) * 5.0f;
                    g.drawLine(x, cy - 6.0f, x, cy + 6.0f, 1.4f);
                    const float knobY = (k == 0) ? (cy - 2.0f) : ((k == 1) ? (cy + 2.5f) : (cy - 0.5f));
                    g.fillRect(x - 2.0f, knobY - 1.4f, 4.0f, 2.8f);
                }
                break;
            }
            case Symbol::bake:
            {
                g.drawLine(cx, cy - 6.2f, cx, cy + 2.0f, 1.7f);
                juce::Path arr;
                arr.addTriangle(cx - 4.0f, cy - 0.2f, cx + 4.0f, cy - 0.2f, cx, cy + 4.2f);
                g.fillPath(arr);
                g.drawLine(cx - 5.8f, cy + 5.6f, cx + 5.8f, cy + 5.6f, 1.6f);
                break;
            }
            case Symbol::autoCurve:
            {
                juce::Path p;
                p.startNewSubPath(cx - 6.6f, cy + 4.6f);
                p.lineTo(cx - 2.0f, cy - 3.0f);
                p.lineTo(cx + 2.4f, cy + 1.8f);
                p.lineTo(cx + 6.6f, cy - 4.4f);
                g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.fillEllipse(cx - 3.6f, cy - 4.6f, 3.2f, 3.2f);
                g.fillEllipse(cx + 0.8f, cy + 0.2f, 3.2f, 3.2f);
                break;
            }
            case Symbol::split:
            {
                g.drawRoundedRectangle(cx - 6.8f, cy - 3.2f, 5.2f, 6.4f, 1.0f, 1.3f);
                g.drawRoundedRectangle(cx + 1.6f, cy - 3.2f, 5.2f, 6.4f, 1.0f, 1.3f);
                g.drawLine(cx, cy - 6.4f, cx, cy - 2.6f, 1.4f);
                g.drawLine(cx, cy - 1.0f, cx, cy + 1.2f, 1.4f);
                g.drawLine(cx, cy + 2.8f, cx, cy + 6.4f, 1.4f);
                break;
            }
            case Symbol::extend:
            {
                g.fillRoundedRectangle(cx - 6.8f, cy - 2.6f, 6.2f, 5.2f, 1.0f);
                g.drawLine(cx + 0.4f, cy, cx + 5.8f, cy, 1.6f);
                juce::Path arr;
                arr.addTriangle(cx + 3.2f, cy - 3.6f, cx + 3.2f, cy + 3.6f, cx + 7.2f, cy);
                g.fillPath(arr);
                break;
            }
            case Symbol::shorten:
            {
                g.fillRoundedRectangle(cx - 6.8f, cy - 2.6f, 6.2f, 5.2f, 1.0f);
                g.drawLine(cx + 1.2f, cy, cx + 6.8f, cy, 1.6f);
                juce::Path arr;
                arr.addTriangle(cx + 3.4f, cy - 3.6f, cx + 3.4f, cy + 3.6f, cx - 0.6f, cy);
                g.fillPath(arr);
                break;
            }
            case Symbol::cut:
            {
                g.drawEllipse(cx - 6.6f, cy + 1.6f, 4.4f, 4.4f, 1.4f);
                g.drawEllipse(cx - 6.6f, cy - 6.0f, 4.4f, 4.4f, 1.4f);
                g.drawLine(cx - 2.6f, cy - 2.6f, cx + 6.6f, cy + 4.4f, 1.5f);
                g.drawLine(cx - 2.6f, cy + 2.6f, cx + 6.6f, cy - 4.4f, 1.5f);
                break;
            }
            case Symbol::clear:
            {
                g.drawLine(cx - 5.8f, cy - 4.0f, cx + 5.8f, cy - 4.0f, 1.5f);
                g.drawLine(cx - 2.2f, cy - 6.0f, cx + 2.2f, cy - 6.0f, 1.5f);
                g.drawRoundedRectangle(cx - 4.4f, cy - 3.6f, 8.8f, 9.6f, 1.2f, 1.3f);
                g.drawLine(cx - 1.6f, cy - 1.2f, cx - 1.6f, cy + 3.8f, 1.2f);
                g.drawLine(cx + 1.6f, cy - 1.2f, cx + 1.6f, cy + 3.8f, 1.2f);
                break;
            }
            case Symbol::close:
            {
                g.drawLine(cx - 4.8f, cy - 4.8f, cx + 4.8f, cy + 4.8f, 1.9f);
                g.drawLine(cx - 4.8f, cy + 4.8f, cx + 4.8f, cy - 4.8f, 1.9f);
                break;
            }
            case Symbol::draw:
            {
                juce::Path p;
                p.startNewSubPath(cx - 5.6f, cy + 5.6f);
                p.lineTo(cx - 4.6f, cy + 1.8f);
                p.lineTo(cx + 2.8f, cy - 5.6f);
                p.lineTo(cx + 5.6f, cy - 2.8f);
                p.lineTo(cx - 1.8f, cy + 4.6f);
                p.closeSubPath();
                g.strokePath(p, juce::PathStrokeType(1.4f));
                g.drawLine(cx + 1.2f, cy - 4.0f, cx + 4.0f, cy - 1.2f, 1.3f);
                break;
            }
            case Symbol::brush:
            {
                g.drawLine(cx - 1.8f, cy + 1.2f, cx + 5.6f, cy - 6.0f, 2.0f);
                juce::Path tip;
                tip.startNewSubPath(cx - 6.2f, cy + 5.8f);
                tip.quadraticTo(cx - 4.8f, cy + 0.6f, cx - 1.6f, cy + 1.0f);
                tip.quadraticTo(cx - 0.8f, cy + 4.4f, cx - 6.2f, cy + 5.8f);
                g.fillPath(tip);
                break;
            }
            case Symbol::join:
            {
                g.fillRoundedRectangle(cx - 6.8f, cy - 2.8f, 5.2f, 5.6f, 1.0f);
                g.fillRoundedRectangle(cx + 1.6f, cy - 2.8f, 5.2f, 5.6f, 1.0f);
                g.drawLine(cx - 2.2f, cy, cx + 2.2f, cy, 1.8f);
                g.drawLine(cx - 4.2f, cy - 5.4f, cx + 4.2f, cy - 5.4f, 1.3f);
                g.drawLine(cx - 4.2f, cy - 5.4f, cx - 4.2f, cy - 3.6f, 1.3f);
                g.drawLine(cx + 4.2f, cy - 5.4f, cx + 4.2f, cy - 3.6f, 1.3f);
                break;
            }
            case Symbol::mute:
            {
                juce::Path spk;
                spk.startNewSubPath(cx - 6.2f, cy - 2.2f);
                spk.lineTo(cx - 3.4f, cy - 2.2f);
                spk.lineTo(cx + 0.4f, cy - 5.6f);
                spk.lineTo(cx + 0.4f, cy + 5.6f);
                spk.lineTo(cx - 3.4f, cy + 2.2f);
                spk.lineTo(cx - 6.2f, cy + 2.2f);
                spk.closeSubPath();
                g.fillPath(spk);
                g.drawLine(cx + 2.4f, cy - 2.6f, cx + 6.6f, cy + 2.6f, 1.6f);
                g.drawLine(cx + 6.6f, cy - 2.6f, cx + 2.4f, cy + 2.6f, 1.6f);
                break;
            }
            case Symbol::quant:
            {
                g.drawLine(cx - 5.8f, cy - 5.8f, cx - 5.8f, cy + 5.8f, 1.3f);
                g.drawLine(cx, cy - 5.8f, cx, cy + 5.8f, 1.8f);
                g.drawLine(cx + 5.8f, cy - 5.8f, cx + 5.8f, cy + 5.8f, 1.3f);
                g.fillRoundedRectangle(cx - 0.6f, cy - 2.6f, 5.2f, 5.2f, 1.0f);
                break;
            }
            case Symbol::random:
            {
                g.drawRoundedRectangle(cx - 5.8f, cy - 5.8f, 11.6f, 11.6f, 2.0f, 1.4f);
                const float d = 2.9f;
                const float r = 1.15f;
                g.fillEllipse(cx - d - r, cy - d - r, r * 2.0f, r * 2.0f);
                g.fillEllipse(cx + d - r, cy - d - r, r * 2.0f, r * 2.0f);
                g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
                g.fillEllipse(cx - d - r, cy + d - r, r * 2.0f, r * 2.0f);
                g.fillEllipse(cx + d - r, cy + d - r, r * 2.0f, r * 2.0f);
                break;
            }
            case Symbol::themeMode:
            {
                if (on)
                {
                    // Sun icon (Light mode active)
                    g.fillEllipse(cx - 3.2f, cy - 3.2f, 6.4f, 6.4f);
                    for (int k = 0; k < 8; ++k)
                    {
                        const float a = static_cast<float>(k) * (juce::MathConstants<float>::twoPi / 8.0f);
                        g.drawLine(cx + std::cos(a) * 4.5f, cy + std::sin(a) * 4.5f,
                                   cx + std::cos(a) * 6.8f, cy + std::sin(a) * 6.8f, 1.4f);
                    }
                }
                else
                {
                    // Crescent moon icon (Dark mode active)
                    juce::Path moon;
                    moon.addCentredArc(cx, cy, 5.4f, 5.4f, 0.0f, 0.45f, juce::MathConstants<float>::twoPi - 0.9f, true);
                    moon.addCentredArc(cx + 2.4f, cy - 1.2f, 4.4f, 4.4f, 0.0f, juce::MathConstants<float>::twoPi - 1.15f, 0.25f, false);
                    moon.closeSubPath();
                    g.fillPath(moon);
                }
                break;
            }
            case Symbol::dustyDeck:
            {
                // Vector vinyl turntable platter + spindle + tonearm
                const float r = 6.2f;
                g.drawEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f, 1.5f);
                g.drawEllipse(cx - 2.3f, cy - 2.3f, 4.6f, 4.6f, 1.2f);
                g.fillEllipse(cx - 0.9f, cy - 0.9f, 1.8f, 1.8f);
                g.drawLine(cx + r * 0.72f, cy - r * 0.72f, cx + 2.8f, cy + 1.8f, 1.4f);
                break;
            }
            case Symbol::plasticGen:
            {
                // Central hub connected diagonally to 4 corner nodes
                const float d = 5.4f;
                const float rOuter = 1.8f;
                const float rCenter = 3.6f;
                g.drawLine(cx - d, cy - d, cx + d, cy + d, 1.6f);
                g.drawLine(cx + d, cy - d, cx - d, cy + d, 1.6f);
                g.fillEllipse(cx - rCenter, cy - rCenter, rCenter * 2.0f, rCenter * 2.0f);
                g.fillEllipse(cx - d - rOuter, cy - d - rOuter, rOuter * 2.0f, rOuter * 2.0f);
                g.fillEllipse(cx + d - rOuter, cy - d - rOuter, rOuter * 2.0f, rOuter * 2.0f);
                g.fillEllipse(cx - d - rOuter, cy + d - rOuter, rOuter * 2.0f, rOuter * 2.0f);
                g.fillEllipse(cx + d - rOuter, cy + d - rOuter, rOuter * 2.0f, rOuter * 2.0f);
                break;
            }
            case Symbol::cellection:
            {
                // Top full bar + 3 bottom blocks (two left, one right)
                const float wTotal = 16.0f;
                const float left = cx - wTotal * 0.5f;
                const float hBar = 4.6f;
                const float topY = cy - 4.9f;
                const float botY = topY + hBar + 0.9f;
                const float blkW = 3.7f;
                const float smallGap = 0.6f;
                g.fillRect(left, topY, wTotal, hBar);
                g.fillRect(left, botY, blkW, hBar);
                g.fillRect(left + blkW + smallGap, botY, blkW, hBar);
                g.fillRect(left + wTotal - blkW, botY, blkW, hBar);
                break;
            }
            case Symbol::pianoRoll:
            {
                // Outer frame + 3 staggered note bars
                g.drawRoundedRectangle(cx - 7.0f, cy - 5.0f, 14.0f, 10.0f, 1.5f, 1.1f);
                g.fillRect(cx - 5.2f, cy - 3.2f, 4.4f, 1.9f);
                g.fillRect(cx - 1.4f, cy - 0.9f, 5.2f, 1.9f);
                g.fillRect(cx + 1.2f, cy + 1.4f, 4.0f, 1.9f);
                break;
            }
            case Symbol::headphones:
            {
                // Headband arc + two rounded earcups
                juce::Path arc;
                arc.addCentredArc(cx, cy + 0.8f, 5.2f, 5.2f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
                g.strokePath(arc, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.fillRoundedRectangle(cx - 6.6f, cy - 0.3f, 3.0f, 5.4f, 1.2f);
                g.fillRoundedRectangle(cx + 3.6f, cy - 0.3f, 3.0f, 5.4f, 1.2f);
                break;
            }
            case Symbol::trackerEdit:
            {
                // Compact 3x3 tracker step grid
                for (int r = 0; r < 3; ++r)
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        const float bx = cx - 5.5f + static_cast<float>(c) * 4.2f;
                        const float by = cy - 4.7f + static_cast<float>(r) * 3.8f;
                        g.fillRect(bx, by, 2.8f, 2.0f);
                    }
                }
                break;
            }
            case Symbol::pluginUi:
            {
                // Small plugin window with top bar and two knob dots
                g.drawRoundedRectangle(cx - 6.2f, cy - 4.6f, 12.4f, 9.2f, 1.5f, 1.15f);
                g.fillRect(cx - 5.6f, cy - 4.0f, 11.2f, 2.2f);
                g.fillEllipse(cx - 3.6f, cy + 0.4f, 2.4f, 2.4f);
                g.fillEllipse(cx + 1.2f, cy + 0.4f, 2.4f, 2.4f);
                break;
            }
            case Symbol::octDown:
            {
                // Downward octave shift: stacked chevrons / arrow
                juce::Path p;
                p.startNewSubPath(cx - 4.5f, cy - 4.2f);
                p.lineTo(cx, cy + 0.2f);
                p.lineTo(cx + 4.5f, cy - 4.2f);
                p.startNewSubPath(cx - 4.5f, cy + 0.2f);
                p.lineTo(cx, cy + 4.6f);
                p.lineTo(cx + 4.5f, cy + 0.2f);
                g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                break;
            }
            case Symbol::octUp:
            {
                // Upward octave shift: stacked chevrons / arrow
                juce::Path p;
                p.startNewSubPath(cx - 4.5f, cy - 0.2f);
                p.lineTo(cx, cy - 4.6f);
                p.lineTo(cx + 4.5f, cy - 0.2f);
                p.startNewSubPath(cx - 4.5f, cy + 4.2f);
                p.lineTo(cx, cy - 0.2f);
                p.lineTo(cx + 4.5f, cy + 4.2f);
                g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                break;
            }
            case Symbol::humanize:
            {
                // Organic wave / human timing curve with subtle center dots
                juce::Path p;
                p.startNewSubPath(cx - 6.0f, cy + 1.5f);
                p.cubicTo(cx - 3.0f, cy - 5.0f, cx - 1.0f, cy - 5.0f, cx, cy);
                p.cubicTo(cx + 1.0f, cy + 5.0f, cx + 3.0f, cy + 5.0f, cx + 6.0f, cy - 1.5f);
                g.strokePath(p, juce::PathStrokeType(1.45f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.fillEllipse(cx - 4.2f, cy - 1.6f, 2.2f, 2.2f);
                g.fillEllipse(cx + 2.0f, cy - 0.6f, 2.2f, 2.2f);
                break;
            }
            case Symbol::randVel:
            {
                // Staggered velocity bars (random velocity)
                g.fillRoundedRectangle(cx - 5.5f, cy - 0.5f, 2.6f, 5.5f, 0.8f);
                g.fillRoundedRectangle(cx - 1.3f, cy - 4.8f, 2.6f, 9.8f, 0.8f);
                g.fillRoundedRectangle(cx + 2.9f, cy - 2.4f, 2.6f, 7.4f, 0.8f);
                break;
            }
            case Symbol::scan:
            {
                // Magnifying glass (rescan library)
                g.drawEllipse(cx - 5.2f, cy - 5.2f, 8.2f, 8.2f, 1.5f);
                g.drawLine(cx + 1.8f, cy + 1.8f, cx + 5.8f, cy + 5.8f, 1.7f);
                break;
            }
            case Symbol::saveChops:
            {
                // Sliced chops box with tiny top/bottom notches (save chops)
                g.drawRoundedRectangle(cx - 5.2f, cy - 5.2f, 10.4f, 10.4f, 1.5f, 1.35f);
                g.drawRect(cx - 2.6f, cy - 5.2f, 5.2f, 3.0f, 1.1f);
                g.drawLine(cx - 2.4f, cy + 0.6f, cx - 2.4f, cy + 3.4f, 1.3f);
                g.drawLine(cx, cy - 0.8f, cx, cy + 3.8f, 1.3f);
                g.drawLine(cx + 2.4f, cy + 1.0f, cx + 2.4f, cy + 3.2f, 1.3f);
                break;
            }
            case Symbol::bpmAuto:
            {
                // Opposing curved sync arrows (auto BPM / fit lines)
                juce::Path a1;
                a1.addArc(cx - 5.2f, cy - 5.2f, 10.4f, 10.4f, -0.35f, 2.4f, true);
                g.strokePath(a1, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                juce::Path a2;
                a2.addArc(cx - 5.2f, cy - 5.2f, 10.4f, 10.4f, 2.79f, 5.54f, true);
                g.strokePath(a2, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                juce::Path h1;
                h1.addTriangle(cx + 5.6f, cy - 2.2f, cx + 2.2f, cy - 4.4f, cx + 2.0f, cy - 0.8f);
                g.fillPath(h1);
                juce::Path h2;
                h2.addTriangle(cx - 5.6f, cy + 2.2f, cx - 2.2f, cy + 4.4f, cx - 2.0f, cy + 0.8f);
                g.fillPath(h2);
                break;
            }
            case Symbol::midiSend:
            {
                // Rounded tray with outgoing arrow up-right (MIDI send)
                juce::Path box;
                box.startNewSubPath(cx + 0.8f, cy - 4.8f);
                box.lineTo(cx - 5.2f, cy - 4.8f);
                box.lineTo(cx - 5.2f, cy + 5.2f);
                box.lineTo(cx + 4.8f, cy + 5.2f);
                box.lineTo(cx + 4.8f, cy - 0.6f);
                g.strokePath(box, juce::PathStrokeType(1.35f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                g.drawLine(cx - 0.8f, cy + 0.8f, cx + 5.4f, cy - 5.4f, 1.5f);
                g.drawLine(cx + 1.8f, cy - 5.4f, cx + 5.4f, cy - 5.4f, 1.5f);
                g.drawLine(cx + 5.4f, cy - 5.4f, cx + 5.4f, cy - 1.8f, 1.5f);
                break;
            }
            case Symbol::midiRecv:
            {
                // Rounded tray with incoming arrow down (MIDI recv)
                juce::Path box;
                box.startNewSubPath(cx - 5.6f, cy - 1.0f);
                box.lineTo(cx - 5.6f, cy + 5.0f);
                box.lineTo(cx + 5.6f, cy + 5.0f);
                box.lineTo(cx + 5.6f, cy - 1.0f);
                g.strokePath(box, juce::PathStrokeType(1.35f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                g.drawLine(cx, cy - 5.6f, cx, cy + 1.6f, 1.5f);
                g.drawLine(cx - 3.0f, cy - 1.2f, cx, cy + 2.0f, 1.5f);
                g.drawLine(cx + 3.0f, cy - 1.2f, cx, cy + 2.0f, 1.5f);
                break;
            }
        }
    }

private:
    Symbol symbol;
    bool activeRecording = false;
    juce::Colour colBg   { 0xff222832 };
    juce::Colour colBgOn { 0xff3b5250 };
    juce::Colour colFg   { 0xffe6e9ef };
    juce::Colour colFgOn { 0xff4ecdc4 };
};

//  A small square toggle with a letter in it (M for mute, S for solo). Lit squares are filled.
class LetterToggle final : public juce::ToggleButton
{
public:
    void paintButton(juce::Graphics& g, bool highlighted, bool) override
    {
        const auto area = getLocalBounds().toFloat().reduced(2.0f);
        const auto on = getToggleState();
        const auto fill = findColour(juce::ToggleButton::tickColourId);

        g.setColour(on ? fill : panelRaised);
        g.fillRoundedRectangle(area, 3.0f);
        g.setColour(on ? fill : (highlighted ? textColour : lineColour.brighter(0.35f)));
        g.drawRoundedRectangle(area.reduced(0.5f), 3.0f, 1.2f);

        g.setColour(on ? background : (highlighted ? textColour : findColour(juce::ToggleButton::textColourId)));
        g.setFont(juce::Font(juce::FontOptions(juce::jmin(13.0f, area.getHeight() * 0.62f), juce::Font::bold)));
        g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred, false);
    }
};

//  Slider with middle-click + wheel control:
//  Hover over any slider, click the wheel (or hold it) and turn.
//  Moving off the slider or middle-clicking again disarms wheel control.
class WheelSlider final : public juce::Slider
{
public:
    WheelSlider()
    {
        setScrollWheelEnabled(false);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isMiddleButtonDown())
        {
            if (!isEnabled())
                return;
            middleHeld = true;
            movedWhileHeld = false;
            wheelArmed = !wheelArmed;
            repaint();
            return;
        }
        juce::Slider::mouseDown(event);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (middleHeld)
        {
            middleHeld = false;
            if (movedWhileHeld)
            {
                wheelArmed = false;
                repaint();
            }
            return;
        }
        juce::Slider::mouseUp(event);
    }

    void mouseExit(const juce::MouseEvent& event) override
    {
        if (wheelArmed && !middleHeld)
        {
            wheelArmed = false;
            repaint();
        }
        juce::Slider::mouseExit(event);
    }

    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        if (!isEnabled())
            return;

        if (wheelArmed || event.mods.isMiddleButtonDown())
        {
            if (middleHeld)
                movedWhileHeld = true;

            const double delta = std::abs(wheel.deltaY) >= std::abs(wheel.deltaX) ? wheel.deltaY : wheel.deltaX;
            if (std::abs(delta) < 1.0e-6)
                return;

            const double dir = delta > 0.0 ? 1.0 : -1.0;
            const double minV = getMinimum();
            const double maxV = getMaximum();
            const double span = maxV - minV;
            const double step = getInterval();

            double nextVal = getValue();
            if (step >= 1.0 && span <= 256.0)
            {
                const double mult = (event.mods.isShiftDown() || span <= 32.0) ? 1.0 : 4.0;
                nextVal = juce::jlimit(minV, maxV, nextVal + dir * step * mult);
            }
            else
            {
                const double notch = event.mods.isShiftDown() ? 0.005 : 0.025;
                const double prop = juce::jlimit(0.0, 1.0, valueToProportionOfLength(nextVal) + dir * notch);
                nextVal = proportionOfLengthToValue(prop);
                if (step > 0.0)
                    nextVal = snapValue(nextVal, juce::Slider::notDragging);
                nextVal = juce::jlimit(minV, maxV, nextVal);
            }

            if (onWheelGestureStart)
                onWheelGestureStart();
            setValue(nextVal, juce::sendNotificationSync);
            if (onWheelGestureEnd)
                onWheelGestureEnd();
            return;
        }

        if (auto* parent = getParentComponent())
            parent->mouseWheelMove(event.getEventRelativeTo(parent), wheel);
    }

    void paint(juce::Graphics& g) override
    {
        juce::Slider::paint(g);
        if (wheelArmed)
        {
            g.setColour(accent);
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 2.5f, 1.5f);
        }
    }

    std::function<void()> onWheelGestureStart;
    std::function<void()> onWheelGestureEnd;

private:
    bool wheelArmed = false;
    bool middleHeld = false;
    bool movedWhileHeld = false;
};
