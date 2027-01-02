#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

#include "Editor.h"
#include "Shared.h"
#include "BinaryData.h"

namespace
{
std::vector<FrankensteinAudioProcessorEditor*>& liveEditors()
{
    static std::vector<FrankensteinAudioProcessorEditor*> editors;
    return editors;
}

juce::StringArray makeCommandNames()
{
    return { "---", "X Extend (Slice Count)", "4 Vibrato", "0 Arpeggio",
             "E Note Roll", "D Note Delay", "C Note Cut / Off",
             "1 Slide Up", "2 Slide Down", "7 Tremolo", "A Volume Slide",
             "8 Pan", "9 Sample Offset", "R Retrigger", "F Reverse",
             "S TIME STRETCH", "W Stretch Window", "L Note Level" };
}

juce::StringArray makePatternNames()
{
    juce::StringArray names;
    for (int pattern = 0; pattern < FrankensteinAudioProcessor::patternCount; ++pattern)
        names.add(juce::String(pattern + 1).paddedLeft('0', 2));
    return names;
}

juce::StringArray makeLengthNames()
{
    return { "16", "32", "64", "128" };
}

juce::String parameterId(const juce::String& prefix, int index)
{
    return prefix + juce::String(index + 1);
}

int effectCommandForKey(int ch)
{
    if (ch >= 'a' && ch <= 'z') ch = ch - 'a' + 'A';
    switch (ch)
    {
        case '1': case 'X': return FrankensteinAudioProcessor::CmdExtend;
        case 'U': return FrankensteinAudioProcessor::CmdSlideUp;
        case 'N': return FrankensteinAudioProcessor::CmdSlideDown;
        case 'T': return FrankensteinAudioProcessor::CmdTremolo;
        case 'A': return FrankensteinAudioProcessor::CmdVolumeSlide;
        case 'P': return FrankensteinAudioProcessor::CmdPan;
        case 'O': return FrankensteinAudioProcessor::CmdSampleOffset;
        case 'W': return FrankensteinAudioProcessor::CmdStretchWindow;
        case 'L': return FrankensteinAudioProcessor::CmdLevel;
        case '2': return FrankensteinAudioProcessor::CmdVibrato;
        case '3': return FrankensteinAudioProcessor::CmdArpeggio;
        case '4': return FrankensteinAudioProcessor::CmdRoll;
        case '5': return FrankensteinAudioProcessor::CmdDelay;
        case '6': return FrankensteinAudioProcessor::CmdCut;
        case '7': return FrankensteinAudioProcessor::CmdStretch;
        case '8': return FrankensteinAudioProcessor::CmdRetrigger;
        case '9': return FrankensteinAudioProcessor::CmdReverse;
        default:  return -1;
    }
}

int heldEffectKey()
{
    static const char keys[] = "123456789XUNTAPOWL";
    for (const char ch : keys)
        if (ch != 0 && juce::KeyPress::isKeyCurrentlyDown(ch))
            return ch;
    return 0;
}

enum class EffectField { X, Y, XY, Extra1, Extra2, Extra3, Extra4, Slices };

struct EffectParam
{
    const char* name;
    EffectField field;
    int minimum, maximum, step;
};

const std::vector<EffectParam>& effectParameters(int command)
{
    using F = EffectField;
    static const std::vector<EffectParam> none;
    static const std::vector<EffectParam> extend { { "SLICE COUNT (0 = OFF)", F::Slices, 0, 6, 1 } };
    static const std::vector<EffectParam> slide { { "SPEED", F::XY, 0, 255, 2 } };
    static const std::vector<EffectParam> tremolo { { "SPEED", F::X, 0, 15, 1 }, { "DEPTH", F::Y, 0, 15, 1 } };
    static const std::vector<EffectParam> volumeSlide { { "UP PER TICK", F::X, 0, 15, 1 }, { "DOWN PER TICK", F::Y, 0, 15, 1 } };
    static const std::vector<EffectParam> pan { { "PAN (128 = CENTRE)", F::XY, 0, 255, 4 } };
    static const std::vector<EffectParam> sampleOffset { { "START POSITION (OF 255)", F::XY, 0, 255, 4 } };
    static const std::vector<EffectParam> stretchWindow { { "WINDOW SIZE (0-4)", F::X, 0, 4, 1 } };
    static const std::vector<EffectParam> level { { "LEVEL (255 = FULL)", F::XY, 0, 255, 5 } };
    static const std::vector<EffectParam> vibrato { { "SPEED", F::X, 0, 15, 1 }, { "DEPTH", F::Y, 0, 15, 1 } };
    static const std::vector<EffectParam> arpeggio { { "FIRST NOTE (SEMITONES UP)", F::X, 0, 15, 1 }, { "SECOND NOTE (SEMITONES UP)", F::Y, 0, 15, 1 } };
    static const std::vector<EffectParam> roll { { "REPEATS PER LINE", F::X, 1, 15, 1 }, { "LINES", F::Y, 1, 15, 1 },
                                                 { "VOLUME STEP %", F::Extra1, -100, 100, 5 }, { "PITCH STEP", F::Extra2, -12, 12, 1 },
                                                 { "GATE %", F::Extra3, 0, 100, 5 } };
    static const std::vector<EffectParam> ticks { { "TICKS INTO THE LINE", F::X, 0, 5, 1 } };
    static const std::vector<EffectParam> stretch { { "AMOUNT", F::XY, 0, 255, 2 }, { "WINDOW (0 = DEFAULT)", F::Extra1, 0, 5, 1 },
                                                    { "START POSITION %", F::Extra2, 0, 100, 5 }, { "BLUR %", F::Extra3, 0, 100, 5 },
                                                    { "MONO %", F::Extra4, 0, 100, 5 } };
    static const std::vector<EffectParam> retrigger { { "EVERY N TICKS", F::X, 0, 15, 1 }, { "FADE PER HIT", F::Y, 0, 15, 1 } };
    static const std::vector<EffectParam> reverse { { "BACKWARDS (0 OFF, 1 ON)", F::Y, 0, 1, 1 } };

    switch (command)
    {
        case FrankensteinAudioProcessor::CmdExtend:       return extend;
        case FrankensteinAudioProcessor::CmdSlideUp:
        case FrankensteinAudioProcessor::CmdSlideDown:    return slide;
        case FrankensteinAudioProcessor::CmdTremolo:      return tremolo;
        case FrankensteinAudioProcessor::CmdVolumeSlide:  return volumeSlide;
        case FrankensteinAudioProcessor::CmdPan:          return pan;
        case FrankensteinAudioProcessor::CmdSampleOffset: return sampleOffset;
        case FrankensteinAudioProcessor::CmdStretchWindow:return stretchWindow;
        case FrankensteinAudioProcessor::CmdLevel:        return level;
        case FrankensteinAudioProcessor::CmdVibrato:    return vibrato;
        case FrankensteinAudioProcessor::CmdArpeggio:   return arpeggio;
        case FrankensteinAudioProcessor::CmdRoll:       return roll;
        case FrankensteinAudioProcessor::CmdDelay:
        case FrankensteinAudioProcessor::CmdCut:        return ticks;
        case FrankensteinAudioProcessor::CmdStretch:    return stretch;
        case FrankensteinAudioProcessor::CmdRetrigger:  return retrigger;
        case FrankensteinAudioProcessor::CmdReverse:    return reverse;
        default:                                        return none;
    }
}

constexpr int kExtendChoices[6] { 1, 2, 4, 8, 16, 32 };

int readField(const FrankensteinAudioProcessor::CommandCell& c, EffectField field)
{
    switch (field)
    {
        case EffectField::X:      return c.valueX;
        case EffectField::Y:      return c.valueY;
        case EffectField::XY:     return (juce::jlimit(0, 15, c.valueX) << 4) | juce::jlimit(0, 15, c.valueY);
        case EffectField::Slices:
        {
            const auto count = FrankensteinAudioProcessor::extendSliceCountFromValue((juce::jlimit(0, 15, c.valueX) << 4) | juce::jlimit(0, 15, c.valueY));
            int index = 0;
            for (int i = 0; i < 6; ++i)
                if (kExtendChoices[i] == count)
                    index = i + 1;
            return index;
        }
        case EffectField::Extra1: return c.extra1;
        case EffectField::Extra2: return c.extra2;
        case EffectField::Extra3: return c.extra3;
        default:                  return c.extra4;
    }
}

void writeField(FrankensteinAudioProcessor::CommandCell& c, EffectField field, int value)
{
    switch (field)
    {
        case EffectField::X:      c.valueX = value; break;
        case EffectField::Y:      c.valueY = value; break;
        case EffectField::XY:     c.valueX = (value >> 4) & 15; c.valueY = value & 15; break;
        case EffectField::Slices:
        {
            const auto count = value <= 0 ? 0 : kExtendChoices[juce::jlimit(1, 6, value) - 1];
            c.valueX = (count >> 4) & 15;
            c.valueY = count & 15;
            break;
        }
        case EffectField::Extra1: c.extra1 = value; break;
        case EffectField::Extra2: c.extra2 = value; break;
        case EffectField::Extra3: c.extra3 = value; break;
        default:                  c.extra4 = value; break;
    }
}

juce::String describeEffectValue(int command, const EffectParam& param, int value)
{
    if (param.field == EffectField::Slices)
        return value <= 0 ? juce::String("OFF  (the sampler's own slice count)")
                          : juce::String(kExtendChoices[juce::jlimit(1, 6, value) - 1]) + " slices";
    if (command == FrankensteinAudioProcessor::CmdStretch && param.field == EffectField::XY)
        return value == 0 ? juce::String("OFF")
             : value >= 255 ? juce::String("FREEZE")
                            : juce::String(value) + "  (" + juce::String(std::pow(2.0, value / 20.0), value < 40 ? 2 : 1) + "x)";
    return juce::String(value);
}

juce::String commandText(const FrankensteinAudioProcessor::CommandCell& cell)
{
    if (cell.command == FrankensteinAudioProcessor::CmdNone)
        return "---";
    return juce::String::charToString(FrankensteinAudioProcessor::commandLetter(cell.command))
         + juce::String::toHexString(juce::jlimit(0, 15, cell.valueX)).toUpperCase()
         + juce::String::toHexString(juce::jlimit(0, 15, cell.valueY)).toUpperCase()
         + ((cell.extra1 | cell.extra2 | cell.extra3 | cell.extra4) != 0 ? "+" : "");
}

void setupLabel(juce::Label& label, const juce::String& text)
{
    label.setText(text, juce::dontSendNotification);
    label.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    label.setColour(juce::Label::textColourId, dimText);
    label.setJustificationType(juce::Justification::centredLeft);
}
} // namespace (file-local helpers)
//==============================================================================
TrackerGrid::TrackerGrid(FrankensteinAudioProcessor& processorToUse) : processor(processorToUse)
{
    setSize(1000, headerHeight + FrankensteinAudioProcessor::lineCount * rowHeight);
    lastPaintedLine = processor.getPlayingLine();
}

void TrackerGrid::parentHierarchyChanged()
{
    if (isShowing() && !isTimerRunning())
        startTimerHz(8);
}

void TrackerGrid::updateRepaintTimer()
{
    const auto line = processor.getPlayingLine();
    if (line == lastPaintedLine)
        return;
    lastPaintedLine = line;
    startTimerHz(line >= 0 ? 30 : 8);
}

void TrackerGrid::setNoteInput(int note, int velocity, int slice)
{
    inputNote = juce::jlimit(0, 127, note);
    inputVelocity = juce::jlimit(1, 127, velocity);
    inputSlice = juce::jlimit(0, 31, slice);
}

void TrackerGrid::setCommandInput(FrankensteinAudioProcessor::Command command, int valueX, int valueY,
                                  int extra1, int extra2, int extra3, int extra4)
{
    inputCommand.command = juce::jlimit(0, static_cast<int>(FrankensteinAudioProcessor::numCommands) - 1,
                                        static_cast<int>(command));
    inputCommand.valueX = juce::jlimit(0, 15, valueX);
    inputCommand.valueY = juce::jlimit(0, 15, valueY);
    inputCommand.extra1 = juce::jlimit(-127, 127, extra1);
    inputCommand.extra2 = juce::jlimit(-127, 127, extra2);
    inputCommand.extra3 = juce::jlimit(-127, 127, extra3);
    inputCommand.extra4 = juce::jlimit(-127, 127, extra4);
}

void TrackerGrid::applyCommandToSelectedLine()
{
    if (selectedLine < 0 || selectedTrack < 0)
        return;
    auto cell = processor.getCell(processor.getCurrentPattern(), selectedTrack, selectedLine);
    cell.command = inputCommand;
    processor.setCell(processor.getCurrentPattern(), selectedTrack, selectedLine, cell);
    repaint();
    if (onCellSelected)
        onCellSelected(selectedLine, selectedTrack);
}

void TrackerGrid::toggleCommandOnSelectedLine()
{
    if (selectedLine < 0 || selectedTrack < 0)
        return;
    auto cell = processor.getCell(processor.getCurrentPattern(), selectedTrack, selectedLine);
    if (cell.command.command == inputCommand.command
        && inputCommand.command != FrankensteinAudioProcessor::CmdNone)
        cell.command = {};
    else
        cell.command = inputCommand;
    processor.setCell(processor.getCurrentPattern(), selectedTrack, selectedLine, cell);
    repaint();
    if (onCellSelected)
        onCellSelected(selectedLine, selectedTrack);
}

bool TrackerGrid::effectKeyRepeat(int command)
{
    if (effectKeyActive && effectKeyCommand == command)
        return true;
    effectKeyActive = true;
    effectKeyCommand = command;
    effectParamCommand = -1;
    effectParamIndex = 0;
    activeParamBadge.clear();
    return false;
}

static int effectFieldToUiIndex(EffectField field) noexcept
{
    switch (field)
    {
        case EffectField::X:
        case EffectField::XY:
        case EffectField::Slices: return 0;
        case EffectField::Y:      return 1;
        case EffectField::Extra1: return 2;
        case EffectField::Extra2: return 3;
        case EffectField::Extra3: return 4;
        case EffectField::Extra4: return 5;
        default:                  return -1;
    }
}

void TrackerGrid::resetEffectEdit()
{
    effectKeyActive = false;
    effectKeyCommand = -1;
    effectParamCommand = -1;
    effectParamIndex = 0;
    activeParamBadge.clear();
    if (onEffectParamFocus)
        onEffectParamFocus(-1, -1);
}

void TrackerGrid::announceEffectParameter(int command, const juce::String& valueText)
{
    const auto& params = effectParameters(command);
    if (params.empty())
        return;
    const auto& param = params[static_cast<size_t>(effectParamIndex)];
    activeParamBadge = juce::String(param.name) + " ["
                     + juce::String(effectParamIndex + 1) + "/" + juce::String(static_cast<int>(params.size())) + "]"
                     + (valueText.isNotEmpty() ? "  " + valueText : juce::String());
    if (onEffectParamFocus)
        onEffectParamFocus(command, effectFieldToUiIndex(param.field));
    if (!onStatus)
        return;
    onStatus(FrankensteinAudioProcessor::commandName(command).toUpperCase() + "     " + param.name + "  ["
             + juce::String(effectParamIndex + 1) + " of " + juce::String(static_cast<int>(params.size())) + "]"
             + (valueText.isNotEmpty() ? "  =  " + valueText : juce::String())
             + (params.size() > 1 ? "     WHEEL BUTTON: NEXT PARAMETER" : juce::String()));
}

void TrackerGrid::nextEffectParameter()
{
    const auto command = effectCommandForKey(heldEffectKey());
    const auto& params = effectParameters(command);
    if (params.empty())
        return;
    if (command != effectParamCommand)
    {
        effectParamCommand = command;
        effectParamIndex = 0;
    }
    effectParamIndex = (effectParamIndex + 1) % static_cast<int>(params.size());
    juce::String valueText;
    if (selectedLine >= 0 && selectedTrack >= 0)
    {
        const auto cell = processor.getCell(processor.getCurrentPattern(), selectedTrack, selectedLine);
        if (cell.command.command == command)
            valueText = describeEffectValue(command, params[static_cast<size_t>(effectParamIndex)],
                                            readField(cell.command, params[static_cast<size_t>(effectParamIndex)].field));
    }
    announceEffectParameter(command, valueText);
}

void TrackerGrid::editEffectParameter(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel, int command)
{
    int line = 0;
    int track = -1;
    if (!hitTestCell(event.getPosition(), line, track) || track < 0)
        return;
    const auto& params = effectParameters(command);
    if (params.empty())
        return;
    if (command != effectParamCommand)
    {
        effectParamCommand = command;
        effectParamIndex = 0;
    }
    effectParamIndex = juce::jlimit(0, static_cast<int>(params.size()) - 1, effectParamIndex);
    selectTrack(track);
    selectedLine = line;
    const auto pattern = processor.getCurrentPattern();
    auto cell = processor.getCell(pattern, track, line);
    if (cell.command.command != command)
    {
        cell.command = FrankensteinAudioProcessor::CommandCell();
        cell.command.command = command;
        if (command == FrankensteinAudioProcessor::CmdLevel)
            cell.command.valueX = cell.command.valueY = 15;
        else if (command == FrankensteinAudioProcessor::CmdPan)
            cell.command.valueX = 8;
    }
    const auto& param = params[static_cast<size_t>(effectParamIndex)];
    const auto direction = wheel.deltaY > 0.0f ? 1 : -1;
    const auto value = juce::jlimit(param.minimum, param.maximum, readField(cell.command, param.field) + direction * param.step);
    writeField(cell.command, param.field, value);
    processor.setCell(pattern, track, line, cell);
    announceEffectParameter(command, describeEffectValue(command, param, value));
    repaint();
    if (onCellSelected)
        onCellSelected(selectedLine, selectedTrack);
}

void TrackerGrid::clearMarkSelection()
{
    if (hasMarkSelection || markDragActive || markDragPending)
    {
        hasMarkSelection = false;
        markDragActive = false;
        markDragPending = false;
        repaint();
    }
}

void TrackerGrid::getMarkSelectionBounds(int& minL, int& maxL, int& minT, int& maxT) const
{
    if (!hasMarkSelection)
    {
        minL = maxL = selectedLine;
        minT = maxT = selectedTrack;
        return;
    }
    minL = juce::jmin(selAnchorLine, selEndLine);
    maxL = juce::jmax(selAnchorLine, selEndLine);
    minT = juce::jmin(selAnchorTrack, selEndTrack);
    maxT = juce::jmax(selAnchorTrack, selEndTrack);
}

bool TrackerGrid::isCellInMarkSelection(int line, int track) const
{
    if (!hasMarkSelection)
        return false;
    const int minL = juce::jmin(selAnchorLine, selEndLine);
    const int maxL = juce::jmax(selAnchorLine, selEndLine);
    const int minT = juce::jmin(selAnchorTrack, selEndTrack);
    const int maxT = juce::jmax(selAnchorTrack, selEndTrack);
    return line >= minL && line <= maxL && track >= minT && track <= maxT;
}

void TrackerGrid::extendMarkSelectionBy(int deltaLine, int deltaTrack)
{
    const int maxLine = juce::jmax(0, processor.getPatternLength() - 1);
    const int maxTrack = FrankensteinAudioProcessor::channelCount - 1;
    if (!hasMarkSelection)
    {
        selAnchorLine = juce::jlimit(0, maxLine, selectedLine);
        selAnchorTrack = juce::jlimit(0, maxTrack, selectedTrack);
        selEndLine = selAnchorLine;
        selEndTrack = selAnchorTrack;
        hasMarkSelection = true;
    }
    selEndLine = juce::jlimit(0, maxLine, selEndLine + deltaLine);
    selEndTrack = juce::jlimit(0, maxTrack, selEndTrack + deltaTrack);
    selectedLine = selEndLine;
    selectTrack(selEndTrack);
    if (onStatus)
    {
        int minL = 0, maxL = 0, minT = 0, maxT = 0;
        getMarkSelectionBounds(minL, maxL, minT, maxT);
        onStatus("MARKED " + juce::String(maxL - minL + 1) + " rows x " + juce::String(maxT - minT + 1)
                 + " tracks   (Ctrl+C copy, Ctrl+V paste, Del clear, Esc unmark)");
    }
    repaint();
    if (onCellSelected)
        onCellSelected(selectedLine, selectedTrack);
}

bool TrackerGrid::copySelectedCell()
{
    if (selectedLine < 0 || selectedTrack < 0)
        return false;
    const int pattern = processor.getCurrentPattern();
    if (hasMarkSelection)
    {
        int minL = 0, maxL = 0, minT = 0, maxT = 0;
        getMarkSelectionBounds(minL, maxL, minT, maxT);
        const int rows = maxL - minL + 1;
        const int cols = maxT - minT + 1;
        if (rows > 1 || cols > 1)
        {
            blockClipboard.clear();
            blockClipboard.reserve(static_cast<size_t>(rows * cols));
            for (int r = 0; r < rows; ++r)
                for (int c = 0; c < cols; ++c)
                    blockClipboard.push_back(processor.getCell(pattern, minT + c, minL + r));
            blockCopyRows = rows;
            blockCopyCols = cols;
            if (onStatus)
                onStatus("COPIED " + juce::String(rows) + " x " + juce::String(cols) + " block");
            return true;
        }
    }
    blockCopyRows = 0;
    blockCopyCols = 0;
    blockClipboard.clear();
    processor.clipboardCell = processor.getCell(pattern, selectedTrack, selectedLine);
    processor.hasClipboardCell = true;
    return true;
}

bool TrackerGrid::pasteToSelectedCell()
{
    if (selectedLine < 0 || selectedTrack < 0)
        return false;
    const int pattern = processor.getCurrentPattern();
    if (blockCopyRows > 0 && blockCopyCols > 0 && static_cast<int>(blockClipboard.size()) == blockCopyRows * blockCopyCols)
    {
        const int patLen = processor.getPatternLength();
        processor.beginUndoGroup();
        for (int r = 0; r < blockCopyRows; ++r)
        {
            const int dstLine = selectedLine + r;
            if (dstLine < 0 || dstLine >= patLen)
                continue;
            for (int c = 0; c < blockCopyCols; ++c)
            {
                const int dstTrack = selectedTrack + c;
                if (dstTrack < 0 || dstTrack >= FrankensteinAudioProcessor::channelCount)
                    continue;
                auto cell = blockClipboard[static_cast<size_t>(r * blockCopyCols + c)];
                cell.slice = juce::jlimit(0, juce::jmax(0, processor.getSliceCount(dstTrack) - 1), cell.slice);
                processor.setCell(pattern, dstTrack, dstLine, cell);
            }
        }
        processor.endUndoGroup();
        repaint();
        if (onCellSelected)
            onCellSelected(selectedLine, selectedTrack);
        return true;
    }
    if (!processor.hasClipboardCell)
        return false;
    auto cell = processor.clipboardCell;
    cell.slice = juce::jlimit(0, juce::jmax(0, processor.getSliceCount(selectedTrack) - 1), cell.slice);
    processor.setCell(pattern, selectedTrack, selectedLine, cell);
    repaint();
    if (onCellSelected)
        onCellSelected(selectedLine, selectedTrack);
    return true;
}

bool TrackerGrid::deleteSelectedCell()
{
    if (selectedLine < 0 || selectedTrack < 0)
        return false;
    const int pattern = processor.getCurrentPattern();
    if (hasMarkSelection)
    {
        int minL = 0, maxL = 0, minT = 0, maxT = 0;
        getMarkSelectionBounds(minL, maxL, minT, maxT);
        if (maxL > minL || maxT > minT)
        {
            processor.beginUndoGroup();
            for (int l = minL; l <= maxL; ++l)
                for (int t = minT; t <= maxT; ++t)
                    processor.setCell(pattern, t, l, {});
            processor.endUndoGroup();
            repaint();
            if (onCellSelected)
                onCellSelected(selectedLine, selectedTrack);
            return true;
        }
    }
    processor.setCell(pattern, selectedTrack, selectedLine, {});
    repaint();
    if (onCellSelected)
        onCellSelected(selectedLine, selectedTrack);
    return true;
}

void TrackerGrid::copyPatternToPattern(int fromPattern, int toPattern)
{
    if (fromPattern == toPattern) return;
    if (fromPattern < 0 || fromPattern >= FrankensteinAudioProcessor::patternCount) return;
    if (toPattern < 0 || toPattern >= FrankensteinAudioProcessor::patternCount) return;
    const auto length = processor.getPatternLength();
    processor.beginUndoGroup();
    for (int track = 0; track < FrankensteinAudioProcessor::channelCount; ++track)
    {
        for (int line = 0; line < length; ++line)
        {
            const auto cell = processor.getCell(fromPattern, track, line);
            processor.setCell(toPattern, track, line, cell);
        }
        for (int line = length; line < FrankensteinAudioProcessor::lineCount; ++line)
            processor.setCell(toPattern, track, line, {});
    }
    processor.endUndoGroup();
    repaint();
}

void TrackerGrid::setSelectedTrack(int track)
{
    selectTrack(juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, track));
}

void TrackerGrid::setSelectedLine(int line)
{
    selectedLine = juce::jlimit(0, processor.getPatternLength() - 1, line);
    repaint();
}

void TrackerGrid::selectTrack(int track)
{
    if (selectedTrack == track)
        return;
    selectedTrack = track;
    repaint();
    if (onTrackSelected)
        onTrackSelected(selectedTrack);
}

juce::String TrackerGrid::noteName(int note) const
{
    return juce::MidiMessage::getMidiNoteName(note, true, true, 3);
}

bool TrackerGrid::hitTestCell(juce::Point<int> position, int& line, int& track) const
{
    if (position.y < headerHeight)
        return false;
    line = (position.y - headerHeight) / rowHeight;
    if (line < 0 || line >= processor.getPatternLength())
        return false;
    if (position.x < lineNumberWidth)
    {
        track = -1;
        return true;
    }
    const auto trackWidth = static_cast<float>(getWidth() - lineNumberWidth)
                          / static_cast<float>(FrankensteinAudioProcessor::channelCount);
    track = static_cast<int>(static_cast<float>(position.x - lineNumberWidth) / trackWidth);
    if (track < 0 || track >= FrankensteinAudioProcessor::channelCount)
    {
        track = -1;
        return true;
    }
    return true;
}

void TrackerGrid::paint(juce::Graphics& g)
{
    updateRepaintTimer();
    const auto trackWidth = static_cast<float>(juce::jmax(1, getWidth() - lineNumberWidth))
                          / static_cast<float>(FrankensteinAudioProcessor::channelCount);
    const auto clip = g.getClipBounds();
    g.fillAll(background);
    if (clip.getY() < headerHeight)
    {
        g.setColour(panel);
        g.fillRect(0, 0, getWidth(), headerHeight);
        g.setColour(lineColour);
        g.drawHorizontalLine(headerHeight - 1, 0.0f, static_cast<float>(getWidth()));
        g.setColour(dimText);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText("LINE", 8, 0, lineNumberWidth - 12, headerHeight, juce::Justification::centredLeft);
        for (int track = 0; track < FrankensteinAudioProcessor::channelCount; ++track)
        {
            const auto x = static_cast<float>(lineNumberWidth) + trackWidth * static_cast<float>(track);
            const auto trackIndex = static_cast<size_t>(track);
            const auto activeClip = processor.getCurrentPattern();
            const bool isMidiTrk = processor.isTrackMidi(activeClip, track);
            const auto sample = processor.getSampleView(track);
            auto title = isMidiTrk
                             ? ("MIDI CH" + juce::String(processor.getTrackMidiChannel(track)))
                             : (sample.name.isNotEmpty() ? sample.name : "EMPTY");
            title = juce::String(track + 1).paddedLeft('0', 2) + (isMidiTrk ? " [M] " : " [S] ") + title;
            if (!isMidiTrk && sample.settings.reverse)
                title = title + "  [REV]";
            g.setColour(track == selectedTrack ? trackColours[trackIndex] : dimText);
            g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
            g.drawText(title, static_cast<int>(x + 5.0f), 0, juce::jmax(1, static_cast<int>(trackWidth - 10.0f)),
                       headerHeight, juce::Justification::centredLeft, true);
        }
    }
    for (int track = 0; track < FrankensteinAudioProcessor::channelCount; ++track)
    {
        const auto x = static_cast<float>(lineNumberWidth) + trackWidth * static_cast<float>(track);
        g.setColour(track == selectedTrack ? trackColours[static_cast<size_t>(track)].withAlpha(0.8f) : lineColour);
        g.drawVerticalLine(static_cast<int>(x), static_cast<float>(clip.getY()), static_cast<float>(clip.getBottom()));
    }
    const auto currentPattern = processor.getCurrentPattern();
    const auto patternLength = processor.getPatternLength();
    const auto activeLine = processor.getPlayingLine();
    const auto firstVisible = juce::jmax(0, (clip.getY() - headerHeight) / rowHeight);
    const auto lastVisible = juce::jmin(FrankensteinAudioProcessor::lineCount - 1, (clip.getBottom() - headerHeight) / rowHeight);
    for (int line = firstVisible; line <= lastVisible; ++line)
    {
        const auto y = headerHeight + line * rowHeight;
        const auto active = line == activeLine;
        const auto selected = line == selectedLine;
        const auto outsidePattern = line >= patternLength;
        if (active) { g.setColour(accent.withAlpha(0.13f)); g.fillRect(0, y, getWidth(), rowHeight); }
        else if (line % 16 == 0) { g.setColour(panel.withAlpha(0.72f)); g.fillRect(0, y, getWidth(), rowHeight); }
        else if (line % 4 == 0) { g.setColour(panel.withAlpha(0.30f)); g.fillRect(0, y, getWidth(), rowHeight); }
        if (selected && !active) { g.setColour(accent.withAlpha(0.10f)); g.fillRect(0, y, getWidth(), rowHeight); }
        if (selected) { g.setColour(accent.withAlpha(0.55f)); g.drawHorizontalLine(y, 0.0f, static_cast<float>(getWidth())); g.drawHorizontalLine(y + rowHeight - 1, 0.0f, static_cast<float>(getWidth())); }
        g.setColour(outsidePattern ? dimText.withAlpha(0.4f) : dimText);
        g.setFont(juce::Font(juce::FontOptions(10.0f, line % 16 == 0 ? juce::Font::bold : juce::Font::plain)));
        g.drawText(juce::String(line + 1).paddedLeft('0', 3), 8, y, lineNumberWidth - 12, rowHeight, juce::Justification::centredLeft);
        g.setColour(lineColour.withAlpha(line % 4 == 3 ? 0.85f : 0.38f));
        g.drawHorizontalLine(y + rowHeight - 1, 0.0f, static_cast<float>(getWidth()));
        if (outsidePattern) continue;
        for (int track = 0; track < FrankensteinAudioProcessor::channelCount; ++track)
        {
            const auto x = static_cast<float>(lineNumberWidth) + trackWidth * static_cast<float>(track);
            const auto cell = processor.getCell(currentPattern, track, line);
            const auto hasCommand = cell.command.command != FrankensteinAudioProcessor::CmdNone;
            if (cell.note < 0 && !hasCommand) continue;
            const auto cellBounds = juce::Rectangle<float>(x + 4.0f, static_cast<float>(y + 3), trackWidth - 8.0f, static_cast<float>(rowHeight - 6));
            g.setColour(trackColours[static_cast<size_t>(track)].withAlpha(hasCommand ? 0.22f : 0.14f));
            g.fillRoundedRectangle(cellBounds, 3.0f);
            g.setColour(trackColours[static_cast<size_t>(track)]);
            g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
            const auto value = cell.note < 0 ? juce::String("---") : noteName(cell.note) + " " + juce::String(cell.slice + 1).paddedLeft('0', 2) + " " + hexByte(cell.velocity);
            auto textBounds = cellBounds.toNearestInt().reduced(4, 0);
            if (hasCommand) textBounds.setRight(textBounds.getRight() - 44);
            g.drawText(value, textBounds, juce::Justification::centredLeft, true);
            if (hasCommand)
            {
                const bool highlightParam = (line == selectedLine && track == selectedTrack
                                             && effectParamCommand == cell.command.command
                                             && activeParamBadge.isNotEmpty());
                auto commandBounds = cellBounds.toNearestInt().reduced(2, 0);
                commandBounds.setLeft(commandBounds.getRight() - 42);
                if (highlightParam)
                {
                    const auto pill = commandBounds.toFloat().expanded(2.0f, -1.0f);
                    g.setColour(accent.withAlpha(0.32f));
                    g.fillRoundedRectangle(pill, 2.5f);
                    g.setColour(accent);
                    g.drawRoundedRectangle(pill, 2.5f, 1.4f);
                }
                g.setColour(highlightParam ? accent : commandColour);
                g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
                g.drawText(commandText(cell.command), commandBounds, juce::Justification::centredRight, true);

                if (highlightParam)
                {
                    const int badgeW = juce::jlimit(88, 220, static_cast<int>(activeParamBadge.length()) * 7 + 16);
                    const int badgeH = 18;
                    const int bx = juce::jlimit(lineNumberWidth + 4, juce::jmax(lineNumberWidth + 4, getWidth() - badgeW - 6),
                                                static_cast<int>(cellBounds.getRight()) - badgeW);
                    const int by = y > headerHeight + badgeH + 4 ? y - badgeH - 2 : y + rowHeight + 2;
                    const juce::Rectangle<float> badge(static_cast<float>(bx), static_cast<float>(by),
                                                       static_cast<float>(badgeW), static_cast<float>(badgeH));
                    g.setColour(panel.withAlpha(0.95f));
                    g.fillRoundedRectangle(badge, 3.0f);
                    g.setColour(accent);
                    g.drawRoundedRectangle(badge, 3.0f, 1.2f);
                    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
                    g.drawText(activeParamBadge, badge.toNearestInt(), juce::Justification::centred, true);
                }
            }
        }
    }
    if (hasMarkSelection)
    {
        int minL = 0, maxL = 0, minT = 0, maxT = 0;
        getMarkSelectionBounds(minL, maxL, minT, maxT);
        const float x0 = static_cast<float>(lineNumberWidth) + trackWidth * static_cast<float>(minT) + 2.0f;
        const float y0 = static_cast<float>(headerHeight + minL * rowHeight) + 1.0f;
        const float w0 = trackWidth * static_cast<float>(maxT - minT + 1) - 4.0f;
        const float h0 = static_cast<float>((maxL - minL + 1) * rowHeight) - 2.0f;
        const juce::Rectangle<float> markRect(x0, y0, juce::jmax(1.0f, w0), juce::jmax(1.0f, h0));
        g.setColour(accent.withAlpha(0.16f));
        g.fillRoundedRectangle(markRect, 3.0f);
        g.setColour(accent.withAlpha(0.85f));
        g.drawRoundedRectangle(markRect.reduced(0.5f), 3.0f, 1.5f);
    }
    if (dragActive)
    {
        g.setColour(background.withAlpha(0.55f));
        g.fillRect(cellRect(dragFromLine, dragFromTrack));
        const auto target = cellRect(dragToLine, dragToTrack).toFloat();
        g.setColour(accent.withAlpha(0.25f));
        g.fillRoundedRectangle(target, 3.0f);
        g.setColour(accent);
        g.drawRoundedRectangle(target.reduced(0.5f), 3.0f, 1.5f);
    }
}

juce::Rectangle<int> TrackerGrid::cellRect(int line, int track) const
{
    const auto trackWidth = static_cast<float>(juce::jmax(1, getWidth() - lineNumberWidth))
                          / static_cast<float>(FrankensteinAudioProcessor::channelCount);
    return juce::Rectangle<float>(static_cast<float>(lineNumberWidth) + trackWidth * static_cast<float>(track) + 2.0f,
                                  static_cast<float>(headerHeight + line * rowHeight) + 3.0f,
                                  trackWidth - 4.0f, static_cast<float>(rowHeight - 6)).toNearestInt();
}

void TrackerGrid::mouseDown(const juce::MouseEvent& event)
{
    if (event.mods.isMiddleButtonDown() && heldEffectKey() != 0)
    { nextEffectParameter(); return; }
    int line = 0, track = -1;
    if (!hitTestCell(event.getPosition(), line, track))
    {
        if (event.y < headerHeight && event.x >= lineNumberWidth)
        {
            const auto trackWidth = static_cast<float>(getWidth() - lineNumberWidth) / static_cast<float>(FrankensteinAudioProcessor::channelCount);
            const auto headerTrack = static_cast<int>(static_cast<float>(event.x - lineNumberWidth) / trackWidth);
            if (headerTrack >= 0 && headerTrack < FrankensteinAudioProcessor::channelCount)
                selectTrack(headerTrack);
        }
        return;
    }
    const bool shiftHeld = event.mods.isShiftDown();
    const int clickedTrack = track >= 0 ? track : selectedTrack;

    dragPending = false; dragActive = false;
    markDragPending = false; markDragActive = false;

    if (event.mods.isLeftButtonDown() && !event.mods.isPopupMenu() && shiftHeld)
    {
        if (!hasMarkSelection)
        {
            selAnchorLine = selectedLine;
            selAnchorTrack = selectedTrack;
        }
        selEndLine = line;
        selEndTrack = clickedTrack;
        hasMarkSelection = true;
        selectedLine = line;
        if (track >= 0) selectTrack(track);
        markDragPending = true;
        beginDragAutoRepeat(40);
        if (onStatus)
        {
            int minL = 0, maxL = 0, minT = 0, maxT = 0;
            getMarkSelectionBounds(minL, maxL, minT, maxT);
            onStatus("MARKED " + juce::String(maxL - minL + 1) + " rows x " + juce::String(maxT - minT + 1)
                     + " tracks   (Ctrl+C copy, Ctrl+V paste, Del clear, Esc unmark)");
        }
        if (auto* editor = findParentComponentOfClass<juce::AudioProcessorEditor>())
            editor->grabKeyboardFocus();
        repaint();
        if (onCellSelected) onCellSelected(selectedLine, selectedTrack);
        return;
    }

    hasMarkSelection = false;
    selAnchorLine = selEndLine = line;
    selAnchorTrack = selEndTrack = clickedTrack;
    selectedLine = line;
    if (track >= 0) selectTrack(track);

    if (event.mods.isLeftButtonDown() && !event.mods.isPopupMenu() && track >= 0)
    {
        if (processor.getCell(processor.getCurrentPattern(), track, line).note >= 0)
        {
            dragPending = true;
            dragFromLine = dragToLine = line;
            dragFromTrack = dragToTrack = track;
            beginDragAutoRepeat(40);
        }
        else
        {
            markDragPending = true;
            beginDragAutoRepeat(40);
        }
    }
    if (auto* editor = findParentComponentOfClass<juce::AudioProcessorEditor>())
        editor->grabKeyboardFocus();
    repaint();
    if (onCellSelected) onCellSelected(selectedLine, selectedTrack);
}

void TrackerGrid::mouseDrag(const juce::MouseEvent& event)
{
    if (markDragPending || markDragActive)
    {
        if (!markDragActive)
        {
            if (event.getDistanceFromDragStart() < 4) return;
            markDragActive = true;
            hasMarkSelection = true;
            setMouseCursor(juce::MouseCursor::CrosshairCursor);
        }
        if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
            viewport->autoScroll(event.getEventRelativeTo(viewport).x, event.getEventRelativeTo(viewport).y, 24, 12);
        const auto trackWidth = static_cast<float>(juce::jmax(1, getWidth() - lineNumberWidth)) / static_cast<float>(FrankensteinAudioProcessor::channelCount);
        const auto position = event.getPosition();
        selEndLine = juce::jlimit(0, processor.getPatternLength() - 1, position.y < headerHeight ? 0 : (position.y - headerHeight) / rowHeight);
        selEndTrack = juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, static_cast<int>(std::floor(static_cast<float>(position.x - lineNumberWidth) / trackWidth)));
        selectedLine = selEndLine;
        selectTrack(selEndTrack);
        if (onStatus)
        {
            int minL = 0, maxL = 0, minT = 0, maxT = 0;
            getMarkSelectionBounds(minL, maxL, minT, maxT);
            onStatus("MARKED " + juce::String(maxL - minL + 1) + " rows x " + juce::String(maxT - minT + 1)
                     + " tracks   (Ctrl+C copy, Ctrl+V paste, Del clear, Esc unmark)");
        }
        repaint();
        return;
    }

    if (!dragPending && !dragActive) return;
    if (!dragActive) { if (event.getDistanceFromDragStart() < 5) return; dragActive = true; setMouseCursor(juce::MouseCursor::DraggingHandCursor); }
    dragCopy = event.mods.isCtrlDown() || event.mods.isCommandDown();
    if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
        viewport->autoScroll(event.getEventRelativeTo(viewport).x, event.getEventRelativeTo(viewport).y, 24, 12);
    const auto trackWidth = static_cast<float>(juce::jmax(1, getWidth() - lineNumberWidth)) / static_cast<float>(FrankensteinAudioProcessor::channelCount);
    const auto position = event.getPosition();
    dragToLine = juce::jlimit(0, processor.getPatternLength() - 1, position.y < headerHeight ? 0 : (position.y - headerHeight) / rowHeight);
    dragToTrack = juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, static_cast<int>(std::floor(static_cast<float>(position.x - lineNumberWidth) / trackWidth)));
    if (onStatus) onStatus(dragCopy ? "COPY NOTE   release on a line to copy it there" : "MOVE NOTE   release on a line to move it there   (hold Ctrl to copy)");
    repaint();
}

void TrackerGrid::mouseUp(const juce::MouseEvent&)
{
    if (markDragPending || markDragActive)
    {
        markDragPending = false;
        markDragActive = false;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
        return;
    }
    const auto wasDragging = dragActive;
    dragPending = false; dragActive = false;
    setMouseCursor(juce::MouseCursor::NormalCursor);
    if (!wasDragging) return;
    if (dragToLine == dragFromLine && dragToTrack == dragFromTrack) { repaint(); return; }
    const auto pattern = processor.getCurrentPattern();
    auto cell = processor.getCell(pattern, dragFromTrack, dragFromLine);
    if (cell.note < 0) { repaint(); return; }
    cell.slice = juce::jlimit(0, juce::jmax(0, processor.getSliceCount(dragToTrack) - 1), cell.slice);
    processor.beginUndoGroup();
    processor.setCell(pattern, dragToTrack, dragToLine, cell);
    if (!dragCopy) processor.setCell(pattern, dragFromTrack, dragFromLine, {});
    processor.endUndoGroup();
    selectedLine = dragToLine; selectTrack(dragToTrack); repaint();
    if (onCellSelected) onCellSelected(selectedLine, selectedTrack);
}

void TrackerGrid::mouseDoubleClick(const juce::MouseEvent& event)
{
    int line = 0, track = -1;
    if (!hitTestCell(event.getPosition(), line, track) || track < 0) return;
    selectedLine = line; selectTrack(track);
    auto cell = processor.getCell(processor.getCurrentPattern(), track, line);
    if (event.mods.isRightButtonDown() || event.mods.isAltDown()) cell = {};
    else if (cell.note >= 0) cell.note = -1;
    else { cell.note = inputNote; cell.velocity = inputVelocity; cell.slice = juce::jlimit(0, processor.getSliceCount(track) - 1, inputSlice); }
    processor.setCell(processor.getCurrentPattern(), track, line, cell);
    repaint();
    if (onCellSelected) onCellSelected(selectedLine, selectedTrack);
}

void TrackerGrid::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (!(event.mods.isCtrlDown() || event.mods.isCommandDown() || event.mods.isShiftDown() || event.mods.isAltDown()))
    {
        if (const auto key = heldEffectKey(); key != 0) { editEffectParameter(event, wheel, effectCommandForKey(key)); return; }
        resetEffectEdit();
        juce::Component::mouseWheelMove(event, wheel);
        return;
    }
    int line = 0, track = -1;
    if (!hitTestCell(event.getPosition(), line, track) || track < 0) return;
    selectTrack(track); selectedLine = line;
    auto cell = processor.getCell(processor.getCurrentPattern(), track, line);
    const auto direction = wheel.deltaY > 0.0f ? 1 : -1;
    if (cell.note >= 0)
    {
        if (event.mods.isAltDown()) cell.velocity = juce::jlimit(1, 127, cell.velocity + direction * 5);
        else if (event.mods.isShiftDown()) cell.note = juce::jlimit(0, 127, cell.note + direction);
        else cell.slice = (cell.slice + direction + processor.getSliceCount(track)) % processor.getSliceCount(track);
        processor.setCell(processor.getCurrentPattern(), track, line, cell);
    }
    else if (event.mods.isShiftDown()) inputNote = juce::jlimit(0, 127, inputNote + direction);
    repaint();
    if (onCellSelected) onCellSelected(selectedLine, selectedTrack);
}

void TrackerGrid::timerCallback()
{
    const auto line = processor.getPlayingLine();
    if (line == lastPaintedLine) return;
    for (const auto row : { lastPaintedLine, line })
        if (row >= 0 && row < FrankensteinAudioProcessor::lineCount)
            repaint(0, headerHeight + row * rowHeight, getWidth(), rowHeight);
    if (line < 0 || lastPaintedLine < 0) repaint();
}

//==============================================================================
OscilloscopeView::OscilloscopeView(FrankensteinAudioProcessor& processorToUse) : processor(processorToUse)
{
    setOpaque(false);
    startTimerHz(30);
}
void OscilloscopeView::setTrack(int newTrack) { track = juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, newTrack); repaint(); }
void OscilloscopeView::timerCallback()
{
    if (!isShowing()) return;
    processor.copyScope(track, snapshot.data(), snapshotSize);
    float peak = 0.0f;
    for (const auto value : snapshot) peak = juce::jmax(peak, std::abs(value));
    const auto silent = peak < 0.0005f;
    if (silent && wasSilent) return;
    wasSilent = silent;
    start = 0;
    for (int i = snapshotSize - windowSize - 1; i > 0; --i)
        if (snapshot[static_cast<size_t>(i - 1)] <= 0.0f && snapshot[static_cast<size_t>(i)] > 0.0f) { start = i; break; }
    repaint();
}
void OscilloscopeView::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour(background.withAlpha(0.85f)); g.fillRoundedRectangle(area, 4.0f);
    g.setColour(lineColour); g.drawRoundedRectangle(area.reduced(0.5f), 4.0f, 1.0f);
    const auto inner = area.reduced(4.0f, 5.0f);
    const auto middle = inner.getCentreY();
    g.setColour(lineColour.brighter(0.2f)); g.drawHorizontalLine(static_cast<int>(middle), inner.getX(), inner.getRight());
    g.setColour(dimText); g.setFont(juce::Font(juce::FontOptions(9.0f)));
    g.drawText("SCOPE  T" + juce::String(track + 1), getLocalBounds().reduced(6, 2), juce::Justification::topLeft);
    const auto columns = juce::jmax(1, static_cast<int>(inner.getWidth()));
    const auto half = inner.getHeight() * 0.5f;
    g.setColour(trackColours[static_cast<size_t>(track)]);
    juce::Path path;
    for (int column = 0; column < columns; ++column)
    {
        const auto from = start + column * windowSize / columns;
        const auto to = juce::jmin(snapshotSize, start + (column + 1) * windowSize / columns + 1);
        float low = 1.0f, high = -1.0f;
        for (int i = from; i < to; ++i) { low = juce::jmin(low, snapshot[static_cast<size_t>(i)]); high = juce::jmax(high, snapshot[static_cast<size_t>(i)]); }
        if (low > high) low = high = 0.0f;
        const auto x = inner.getX() + static_cast<float>(column);
        const auto top = middle - juce::jlimit(-1.0f, 1.0f, high) * half;
        const auto bottom = middle - juce::jlimit(-1.0f, 1.0f, low) * half;
        path.startNewSubPath(x, top); path.lineTo(x, juce::jmax(bottom, top + 1.0f));
    }
    g.strokePath(path, juce::PathStrokeType(1.0f));
}

SampleWaveformView::SampleWaveformView(FrankensteinAudioProcessor& processorToUse) : processor(processorToUse) {}
void SampleWaveformView::parentHierarchyChanged() { if (isShowing() && !isTimerRunning()) startTimerHz(4); }
void SampleWaveformView::setTrack(int trackToUse) { track = juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, trackToUse); repaint(); }
void SampleWaveformView::refreshSampleBounds()
{
    const auto sample = processor.getSampleView(track);
    sampleFrames = sample.buffer != nullptr ? sample.buffer->getNumSamples() : 0;
    if (sampleFrames > 0)
    {
        regionStartFraction = static_cast<float>(sample.settings.startFrame) / static_cast<float>(sampleFrames);
        const auto endFrame = sample.settings.endFrame > 0 ? sample.settings.endFrame : sampleFrames;
        regionEndFraction = static_cast<float>(endFrame) / static_cast<float>(sampleFrames);
    }
    else { regionStartFraction = 0.0f; regionEndFraction = 1.0f; }
}
bool SampleWaveformView::hitTestMarker(juce::Point<int> position, int& markerIndex) const
{
    markerIndex = -1;
    if (sampleFrames <= 0 || inner.getWidth() <= 1.0f) return false;
    const auto settings = processor.getSampleSettings(track);
    const auto markerCount = settings.slicePointCount > 1 ? settings.slicePointCount : 2;
    auto bestDistance = 8.0f;
    for (int i = 0; i < markerCount; ++i)
    {
        const auto fraction = settings.slicePoints[static_cast<size_t>(i)];
        const auto x = inner.getX() + (regionStartFraction + fraction * (regionEndFraction - regionStartFraction)) * inner.getWidth();
        const auto distance = std::abs(static_cast<float>(position.x) - x);
        if (distance < bestDistance) { bestDistance = distance; markerIndex = i; }
    }
    return markerIndex >= 0;
}
void SampleWaveformView::applyMarkerDrag(int markerIndex, float fraction)
{
    auto settings = processor.getSampleSettings(track);
    if (sampleFrames <= 0 || settings.slicePointCount < 2) return;
    fraction = juce::jlimit(0.0f, 1.0f, fraction);
    if (markerIndex == 0)
    {
        const auto frame = juce::roundToInt(fraction * static_cast<float>(sampleFrames));
        const auto endFrame = settings.endFrame > 0 ? settings.endFrame : sampleFrames;
        settings.startFrame = juce::jlimit(0, juce::jmax(0, endFrame - 1), frame);
        settings.endFrame = endFrame;
    }
    else if (markerIndex == settings.slicePointCount - 1)
    {
        const auto frame = juce::roundToInt(fraction * static_cast<float>(sampleFrames));
        settings.endFrame = juce::jlimit(settings.startFrame + 1, sampleFrames, frame);
    }
    else { processor.setSlicePoint(track, markerIndex, fraction); repaint(); if (onEdit) onEdit(); return; }
    processor.setSampleSettings(track, settings); repaint(); if (onEdit) onEdit();
}
void SampleWaveformView::mouseDown(const juce::MouseEvent& event)
{
    int marker = -1;
    if (hitTestMarker(event.getPosition(), marker)) { draggingMarker = marker; return; }
    if (sampleFrames > 0 && inner.contains(event.getPosition().toFloat()))
    {
        const auto fraction = juce::jlimit(0.0f, 1.0f, (static_cast<float>(event.x) - inner.getX()) / juce::jmax(1.0f, inner.getWidth()));
        const auto regionFraction = juce::jlimit(0.0f, 1.0f, (fraction - regionStartFraction) / juce::jmax(0.0001f, regionEndFraction - regionStartFraction));
        auto nearest = -1; auto bestDistance = 1.0f;
        const auto settings = processor.getSampleSettings(track);
        for (int i = 0; i < settings.slicePointCount; ++i)
        {
            const auto distance = std::abs(settings.slicePoints[static_cast<size_t>(i)] - regionFraction);
            if (distance < bestDistance) { bestDistance = distance; nearest = i; }
        }
        if (nearest >= 0) applyMarkerDrag(nearest, regionFraction);
    }
}
void SampleWaveformView::mouseDrag(const juce::MouseEvent& event)
{
    if (draggingMarker < 0 || sampleFrames <= 0) return;
    const auto clamped = juce::jlimit(static_cast<int>(inner.getX()), static_cast<int>(inner.getRight()), event.x);
    const auto fraction = (static_cast<float>(clamped) - inner.getX()) / juce::jmax(1.0f, inner.getWidth());
    const auto regionFraction = juce::jlimit(0.0f, 1.0f, (fraction - regionStartFraction) / juce::jmax(0.0001f, regionEndFraction - regionStartFraction));
    applyMarkerDrag(draggingMarker, regionFraction);
}
void SampleWaveformView::mouseUp(const juce::MouseEvent&) { draggingMarker = -1; }
void SampleWaveformView::mouseMove(const juce::MouseEvent& event)
{
    int marker = -1;
    const auto hovering = hitTestMarker(event.getPosition(), marker);
    if (hovering != (hoverMarker >= 0) || marker != hoverMarker)
    { hoverMarker = hovering ? marker : -1; setMouseCursor(hovering ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor); repaint(); }
}
void SampleWaveformView::mouseDoubleClick(const juce::MouseEvent&) { processor.setSliceCount(track, processor.getSliceCount(track)); repaint(); if (onEdit) onEdit(); }
void SampleWaveformView::paint(juce::Graphics& g)
{
    refreshSampleBounds();
    auto bounds = getLocalBounds().toFloat();
    g.setColour(panel); g.fillRoundedRectangle(bounds, 6.0f);
    g.setColour(lineColour); g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);
    const auto sample = processor.getSampleView(track);
    if (sample.buffer == nullptr || sample.buffer->getNumSamples() <= 1)
    {
        g.setColour(dimText); g.setFont(juce::Font(juce::FontOptions(10.0f)));
        g.drawText("Load a WAV, AIFF, FLAC or OGG sample to edit it here", getLocalBounds().reduced(8), juce::Justification::centredLeft);
        return;
    }
    inner = bounds.reduced(8.0f, 7.0f);
    const auto centerY = inner.getCentreY();
    const auto halfHeight = inner.getHeight() * 0.40f;
    const auto sampleCount = sample.buffer->getNumSamples();
    const auto width = juce::jmax(1, static_cast<int>(inner.getWidth()));
    const auto& settings = sample.settings;
    const auto regionX = inner.getX() + regionStartFraction * inner.getWidth();
    const auto regionRight = inner.getX() + regionEndFraction * inner.getWidth();
    g.setColour(background.withAlpha(0.55f));
    g.fillRect(inner.getX(), inner.getY(), juce::jmax(0.0f, regionX - inner.getX()), inner.getHeight());
    g.fillRect(regionRight, inner.getY(), juce::jmax(0.0f, inner.getRight() - regionRight), inner.getHeight());
    const auto playingSlice = sample.playingSlice;
    if (playingSlice >= 0 && playingSlice + 1 < settings.slicePointCount)
    {
        const auto startFraction = settings.slicePoints[static_cast<size_t>(playingSlice)];
        const auto endFraction = settings.slicePoints[static_cast<size_t>(playingSlice + 1)];
        const auto sliceX = regionX + startFraction * (regionRight - regionX);
        const auto sliceRight = regionX + endFraction * (regionRight - regionX);
        g.setColour(trackColours[static_cast<size_t>(track)].withAlpha(0.28f));
        g.fillRect(juce::Rectangle<float>(sliceX, inner.getY(), juce::jmax(1.0f, sliceRight - sliceX), inner.getHeight()));
    }
    g.setColour(lineColour.withAlpha(0.75f)); g.drawHorizontalLine(static_cast<int>(centerY), inner.getX(), inner.getRight());
    g.setColour(trackColours[static_cast<size_t>(track)]);
    for (int x = 0; x < width; ++x)
    {
        const auto start = x * sampleCount / width;
        const auto end = juce::jmax(start + 1, (x + 1) * sampleCount / width);
        auto minimum = 1.0f; auto maximum = -1.0f;
        for (auto index = start; index < juce::jmin(sampleCount, end); ++index)
        { const auto value = sample.buffer->getSample(0, index); minimum = juce::jmin(minimum, value); maximum = juce::jmax(maximum, value); }
        const auto px = inner.getX() + static_cast<float>(x);
        g.drawLine(px, centerY - maximum * halfHeight, px, centerY - minimum * halfHeight, 1.0f);
    }
    if (settings.fadeInFrames > 0.0f || settings.fadeOutFrames > 0.0f)
    {
        const auto framesPerPixel = static_cast<float>(sampleCount) / juce::jmax(1.0f, inner.getWidth());
        g.setColour(warnColour.withAlpha(0.8f));
        if (settings.fadeInFrames > 0.0f) { juce::Path fadeIn; fadeIn.startNewSubPath(regionX, inner.getBottom()); fadeIn.lineTo(regionX + settings.fadeInFrames / framesPerPixel, inner.getY()); g.strokePath(fadeIn, juce::PathStrokeType(1.2f)); }
        if (settings.fadeOutFrames > 0.0f) { juce::Path fadeOut; fadeOut.startNewSubPath(regionRight - settings.fadeOutFrames / framesPerPixel, inner.getY()); fadeOut.lineTo(regionRight, inner.getBottom()); g.strokePath(fadeOut, juce::PathStrokeType(1.2f)); }
    }
    for (int i = 0; i < settings.slicePointCount; ++i)
    {
        const auto fraction = settings.slicePoints[static_cast<size_t>(i)];
        const auto x = inner.getX() + (regionStartFraction + fraction * (regionEndFraction - regionStartFraction)) * inner.getWidth();
        const auto isTrimHandle = i == 0 || i == settings.slicePointCount - 1;
        const auto isHovered = i == hoverMarker || i == draggingMarker;
        g.setColour(isTrimHandle ? warnColour : accent.withAlpha(0.7f));
        g.drawVerticalLine(static_cast<int>(x), inner.getY(), inner.getBottom());
        if (isTrimHandle || isHovered) { g.setColour(isTrimHandle ? warnColour : accent); g.fillRect(x - 1.5f, inner.getY() - 4.0f, 3.0f, 8.0f); g.fillRect(x - 1.5f, inner.getBottom() - 4.0f, 3.0f, 8.0f); }
    }
    const auto regionFrames = juce::jmax(0, (settings.endFrame > 0 ? settings.endFrame : sampleCount) - settings.startFrame);
    g.setColour(dimText); g.setFont(juce::Font(juce::FontOptions(9.0f)));
    g.drawText("TRIM", static_cast<int>(regionX + 3.0f), static_cast<int>(inner.getY()) + 1, 40, 12, juce::Justification::centredLeft);
    g.drawText(formatSeconds(regionFrames, sample.sampleRate), getLocalBounds().reduced(8), juce::Justification::bottomRight);
}
void SampleWaveformView::timerCallback()
{
    if (draggingMarker >= 0 || !isShowing()) return;
    const auto sample = processor.getSampleView(track);
    const auto frames = sample.buffer != nullptr ? sample.buffer->getNumSamples() : 0;
    if (frames != sampleFrames) { repaint(); return; }
    if (frames > 0)
    {
        const auto endFrame = sample.settings.endFrame > 0 ? sample.settings.endFrame : frames;
        const auto startFraction = static_cast<float>(sample.settings.startFrame) / static_cast<float>(frames);
        const auto endFraction = static_cast<float>(endFrame) / static_cast<float>(frames);
        if (startFraction != regionStartFraction || endFraction != regionEndFraction || sample.playingSlice != playingSliceShown)
        { playingSliceShown = sample.playingSlice; repaint(); }
    }
}

//==============================================================================
FrankensteinAudioProcessorEditor::FrankensteinAudioProcessorEditor(FrankensteinAudioProcessor& processorToUse)
    : AudioProcessorEditor(&processorToUse), processor(processorToUse), grid(processorToUse), waveform(processorToUse), scope(processorToUse), lineLcd(processorToUse), fxPanel(processorToUse)
{
    if (liveEditors().empty()) loadSavedColourTheme();
    const auto wantedTheme = currentColourTheme;
    applyColourTheme(baseColourTheme);
    setSize(1580, 920);
    setResizable(true, true);
    setResizeLimits(720, 480, 2560, 1600);

    minimiseButton.setButtonText(juce::String::fromUTF8("\xe2\x80\x93"));
    minimiseButton.setTooltip("Minimise: shrink the window to the transport strip. Click again to restore");
    minimiseButton.setColour(juce::TextButton::buttonColourId, panelRaised);
    minimiseButton.setColour(juce::TextButton::textColourOffId, textColour);
    minimiseButton.onClick = [this] { toggleMinimised(); };
    addAndMakeVisible(minimiseButton);
    addAndMakeVisible(scope);

    pinButton.setButtonText("ON TOP");
    pinButton.setClickingTogglesState(true);
    pinButton.setToggleState(processor.alwaysOnTop.load(), juce::dontSendNotification);
    pinButton.setTooltip("Keep the plugin window above other windows (Windows)");
    pinButton.setColour(juce::TextButton::buttonColourId, panelRaised);
    pinButton.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.5f));
    pinButton.setColour(juce::TextButton::textColourOffId, dimText);
    pinButton.setColour(juce::TextButton::textColourOnId, textColour);
    pinButton.onClick = [this] { processor.alwaysOnTop.store(pinButton.getToggleState()); applyAlwaysOnTop(); };
    addAndMakeVisible(pinButton);

    fxButton.setClickingTogglesState(true);
    fxButton.setTooltip("Open the EQ and multiband compressor of the selected track. Every track has its own");
    fxButton.setColour(juce::TextButton::buttonColourId, panelRaised);
    fxButton.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.45f));
    fxButton.setColour(juce::TextButton::textColourOffId, textColour);
    fxButton.setColour(juce::TextButton::textColourOnId, textColour);
    fxButton.onClick = [this] { showFxPanel(fxButton.getToggleState()); };
    addAndMakeVisible(fxButton);

    manualButton.setTooltip("FKStracker Manual (controls, shortcuts, Track FX, MIDI routing)");
    manualButton.setColour(juce::TextButton::buttonColourId, panelRaised);
    manualButton.setColour(juce::TextButton::textColourOffId, textColour);
    manualButton.onClick = [this] { showManual(); };
    addAndMakeVisible(manualButton);

    fxPanel.onClose = [this] { showFxPanel(false); };
    fxPanel.onTrackChanged = [this](int track) { if (selectedTrackBox.getSelectedId() - 1 != track) selectedTrackBox.setSelectedId(track + 1, juce::sendNotification); };
    addChildComponent(fxPanel);

    for (size_t i = 0; i < colourThemes.size(); ++i)
        themeBox.addItem(colourThemes[i].name, static_cast<int>(i) + 1);
    styleCombo(themeBox);
    themeBox.setTooltip("Colour theme");
    themeBox.setSelectedId(baseColourTheme + 1, juce::dontSendNotification);
    themeBox.onChange = [this]
    {
        applyColourTheme(themeBox.getSelectedId() - 1);
        saveColourTheme();
        juce::MessageManager::callAsync([] { for (auto* editor : liveEditors()) editor->remapColours(); });
    };
    addAndMakeVisible(themeBox);

    scaleBox.addItem("AUTO", 1);
    scaleBox.addItem("65%", 2);
    scaleBox.addItem("75%", 3);
    scaleBox.addItem("85%", 4);
    scaleBox.addItem("100%", 5);
    scaleBox.addItem("115%", 6);
    scaleBox.addItem("125%", 7);
    scaleBox.addItem("150%", 8);
    scaleBox.setTooltip("UI scale (AUTO shrinks cleanly on smaller screens)");
    styleCombo(scaleBox);
    scaleBox.setSelectedId(1, juce::dontSendNotification);
    scaleBox.onChange = [this] { applyUiScale(scaleBox.getSelectedId()); };
    addAndMakeVisible(scaleBox);

    logoImage.setImage(juce::ImageCache::getFromMemory(BinaryData::logo_png, BinaryData::logo_pngSize));
    addAndMakeVisible(logoImage);
    subtitleLabel.setText("Minimodule", juce::dontSendNotification);
    subtitleLabel.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    subtitleLabel.setColour(juce::Label::textColourId, dimText);
    subtitleLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(subtitleLabel);

    auto setupLabel = [this](juce::Label& label, const juce::String& value)
    {
        label.setText(value, juce::dontSendNotification);
        label.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        label.setColour(juce::Label::textColourId, dimText);
        addAndMakeVisible(label);
    };

    setupLabel(patternLabel, "CELL");
    setupLabel(clipLabel, "CELL PAD");

    auto styleMemoBtn = [](juce::TextButton& b, const juce::String& tip)
    {
        b.setClickingTogglesState(true);
        b.setTooltip(tip);
        b.setColour(juce::TextButton::buttonColourId, panelRaised);
        b.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.45f));
        b.setColour(juce::TextButton::textColourOffId, dimText);
        b.setColour(juce::TextButton::textColourOnId, accent);
    };
    styleMemoBtn(muteMemoButton, "MuteMemo: memorize separate track mutes for each cell");
    muteMemoButton.setToggleState(processor.isMuteMemoEnabled(), juce::dontSendNotification);
    muteMemoButton.onClick = [this] { processor.setMuteMemoEnabled(muteMemoButton.getToggleState()); };
    addAndMakeVisible(muteMemoButton);

    styleMemoBtn(sampleMemoButton, "SamplMemo: memorize separate sample settings (pitch, trim, tune, reverse, etc.) for each cell");
    sampleMemoButton.setToggleState(processor.isSampleMemoEnabled(), juce::dontSendNotification);
    sampleMemoButton.onClick = [this] { processor.setSampleMemoEnabled(sampleMemoButton.getToggleState()); };
    addAndMakeVisible(sampleMemoButton);

    cellectionButton.setTooltip("Cellection: cycle cell iterations on/off");
    cellectionButton.setClickingTogglesState(true);
    cellectionButton.setColours(panelRaised, accent.darker(0.40f), dimText, accent);
    cellectionButton.setToggleState(processor.isIterationAutoCycleEnabled(), juce::dontSendNotification);
    cellectionButton.onClick = [this]
    {
        const bool on = cellectionButton.getToggleState();
        processor.setIterationAutoCycleEnabled(on);
        cellectionModeBox.setEnabled(on);
    };
    addAndMakeVisible(cellectionButton);

    cellectionModeBox.addItem("Main -> 1 -> 2 -> 3 -> 4", 1);
    cellectionModeBox.addItem("Main -> 1 -> Main -> 2 -> Main -> 3 -> Main -> 4", 2);
    cellectionModeBox.addItem("Random", 3);
    cellectionModeBox.setSelectedId(processor.getIterationCycleMode() + 1, juce::dontSendNotification);
    cellectionModeBox.setEnabled(processor.isIterationAutoCycleEnabled());
    cellectionModeBox.setTooltip("Cellection cycle order");
    cellectionModeBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
    cellectionModeBox.setColour(juce::ComboBox::textColourId, textColour);
    cellectionModeBox.setColour(juce::ComboBox::outlineColourId, lineColour);
    cellectionModeBox.setColour(juce::ComboBox::arrowColourId, accent);
    cellectionModeBox.onChange = [this]
    {
        processor.setIterationCycleMode(juce::jlimit(0, 2, cellectionModeBox.getSelectedId() - 1));
    };
    addAndMakeVisible(cellectionModeBox);

    setupLabel(clipModeLabel, "CELL CHANGE");
    setupLabel(lengthLabel, "LINES");
    setupLabel(effectLabel, "COMMAND");
    setupLabel(commandValueXLabel, "VALUE X");
    setupLabel(commandValueYLabel, "VALUE Y");
    setupLabel(selectedCellLabel, "LINE 001  /  TRACK 01");
    setupLabel(trackLabel, "SAMPLE TRACK");
    setupLabel(sliceLabel, "SLICE COUNT");
    setupLabel(noteLabel, "NOTE INPUT");
    setupLabel(velocityLabel, "VELOCITY");
    setupLabel(tempoLabel, "TEMPO");
    setupLabel(masterLabel, "MASTER");
    setupLabel(sampleNameLabel, "No sample loaded");
    setupLabel(editSectionLabel, "SAMPLE EDIT  -  DRAG ORANGE HANDLES TO TRIM, GREEN LINES TO SLICE");
    setupLabel(trimStartLabel, "TRIM IN");
    setupLabel(trimEndLabel, "TRIM OUT");
    setupLabel(fadeInLabel, "FADE IN");
    setupLabel(fadeOutLabel, "FADE OUT");
    setupLabel(gainLabel, "GAIN");
    setupLabel(tuneLabel, "TUNE");

    setupLabel(timeModeLabel, "TIME");
    timeModeBox.addItem("Original speed (pitch moves tempo)", 1);
    timeModeBox.addItem("Keep tempo (pitch only)", 2);
    timeModeBox.addItem("Fit to lines (follows tempo)", 3);
    styleCombo(timeModeBox);
    timeModeBox.setSelectedId(1, juce::dontSendNotification);
    timeModeBox.setTooltip("Original speed: pitching a sample changes its tempo, like a record.\nKeep tempo: pitch changes, the speed does not.\nFit to lines: the whole sample is stretched to last a set number of lines, at any pitch.");
    addAndMakeVisible(timeModeBox);

    setupLabel(fitLinesLabel, "");
    fitLinesSlider.setRange(0.0, 256.0, 1.0);
    fitLinesSlider.setValue(0.0, juce::dontSendNotification);
    styleSlider(fitLinesSlider);
    fitLinesSlider.setTooltip("Fit to lines: how many lines the sample lasts. 0 = the whole pattern");
    addAndMakeVisible(fitLinesSlider);

    setupLabel(sampleBpmLabel, "");
    sampleBpmSlider.setRange(0.0, 300.0, 0.1);
    sampleBpmSlider.setValue(0.0, juce::dontSendNotification);
    styleSlider(sampleBpmSlider);
    sampleBpmSlider.setTooltip("Keep tempo: the tempo the sample was made at. With it set, the sample follows the project tempo. 0 = off");
    addAndMakeVisible(sampleBpmSlider);

    fitAutoButton.setTooltip("Work out the number of lines (or the sample BPM) that matches the sample's length at the project tempo");
    setupLabel(hotkeyLabel, {});
    defaultFooter = "CLICK: highlight line    DOUBLE CLICK: write / clear note    WHEEL: scroll    SHIFT + WHEEL: transpose    CTRL + WHEEL: slice    HOLD 1-9 + WHEEL: edit effect    + WHEEL BUTTON: next parameter    RIGHT CLICK: clear cell";
    setupLabel(footerLabel, defaultFooter);
    grid.onStatus = [this](const juce::String& text) { showFooterMessage(text); };
    grid.onEffectParamFocus = [this](int cmd, int fieldId) { setHighlightedEffectParam(cmd, fieldId); };

    runButton.setTooltip("Run / Stop playback");
    runButton.setColours(panelRaised, accent.darker(0.4f), textColour, accent);
    addAndMakeVisible(runButton);

    hostSyncButton.setColour(juce::ToggleButton::textColourId, textColour);
    hostSyncButton.setColour(juce::ToggleButton::tickColourId, accent);
    addAndMakeVisible(hostSyncButton);

    patternBox.addItemList(makePatternNames(), 1);
    lengthBox.addItemList(makeLengthNames(), 1);
    styleCombo(patternBox);
    styleCombo(clipModeBox);
    clipModeBox.addItem("Free: any time", 1);
    clipModeBox.addItem("Quantized: at cell end", 2);
    clipModeBox.setTooltip("Free: a cell change happens at once. Quantized: it waits until the cell that is playing has finished");
    addAndMakeVisible(clipModeBox);
    styleCombo(lengthBox);
    lengthBox.setEditableText(true);
    lengthBox.setJustificationType(juce::Justification::centred);
    lengthBox.setTooltip("Type any pattern length (1-128) and press Enter, or pick a preset");
    lengthBox.setText(juce::String(processor.getPatternLength()), juce::dontSendNotification);
    addAndMakeVisible(patternBox);
    addAndMakeVisible(lengthBox);

    auto styleLenBtn = [&](juce::TextButton& b, const juce::String& tip)
    {
        b.setColour(juce::TextButton::buttonColourId, panelRaised);
        b.setColour(juce::TextButton::buttonOnColourId, accent);
        b.setColour(juce::TextButton::textColourOffId, textColour);
        b.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
        b.setTooltip(tip);
        addAndMakeVisible(b);
    };
    styleLenBtn(lengthMinusButton, "Remove 1 line (Shift+Click: -8)");
    styleLenBtn(lengthPlusButton, "Add 1 line (Shift+Click: +8)");

    //  STRETCH algorithm selector
    setupLabel(stretchAlgoLabel, "STRETCH");
    stretchAlgoBox.addItemList(FrankensteinAudioProcessor::stretchAlgorithmNames(), 1);
    styleCombo(stretchAlgoBox);
    stretchAlgoBox.setTooltip("Master time-stretching algorithm for TIME modes (Keep tempo / Fit to lines) and S command. Default: Warper.");
    stretchAlgoBox.setSelectedId(ft::kAlgoWarper + 1, juce::dontSendNotification);
    addAndMakeVisible(stretchAlgoBox);

    for (size_t i = 0; i < commonTimeSignatures.size(); ++i)
        timeSigBox.addItem(commonTimeSignatures[i].label, static_cast<int>(i) + 1);
    styleCombo(timeSigBox);
    timeSigBox.setTooltip("Time signature");
    timeSigBox.setSelectedId(processor.getTimeSignatureIndex() + 1, juce::dontSendNotification);
    timeSigBox.onChange = [this]
    {
        if (!updatingFromModel)
            processor.setTimeSignatureIndex(juce::jmax(0, timeSigBox.getSelectedId() - 1));
    };
    addAndMakeVisible(timeSigBox);
    addAndMakeVisible(stretchAlgoLabel);

    setupLabel(clipTypeLabel, "CELL TYPE");
    clipTypeBox.addItem("Sample", 1);
    clipTypeBox.addItem("MIDI", 2);
    styleCombo(clipTypeBox);
    clipTypeBox.setTooltip("Cell type (Sample / MIDI)");
    clipTypeBox.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(clipTypeLabel);
    addAndMakeVisible(clipTypeBox);

    setupLabel(trackTypeLabel, "TRK TYPE");
    trackTypeBox.addItem("Sample", 1);
    trackTypeBox.addItem("MIDI", 2);
    styleCombo(trackTypeBox);
    trackTypeBox.setTooltip("Track type (Sample / MIDI)");
    trackTypeBox.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(trackTypeLabel);
    addAndMakeVisible(trackTypeBox);

    setupLabel(midiChLabel, "CH");
    for (int ch = 1; ch <= 16; ++ch)
        midiChBox.addItem(juce::String(ch), ch);
    styleCombo(midiChBox);
    midiChBox.setTooltip("MIDI output channel");
    midiChBox.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(midiChLabel);
    addAndMakeVisible(midiChBox);

    setupLabel(audioInLabel, "AUDIO IN");
    audioInBox.addItem("Off", 1);
    audioInBox.addItem("In 1-2", 2);
    audioInBox.addItem("In 3-4", 3);
    audioInBox.addItem("In 5-6", 4);
    audioInBox.addItem("In 7-8", 5);
    audioInBox.addItem("In 1", 6);
    audioInBox.addItem("In 2", 7);
    styleCombo(audioInBox);
    audioInBox.setTooltip("Audio input for MIDI track");
    audioInBox.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(audioInLabel);
    addAndMakeVisible(audioInBox);

    auto initMidiSlider = [this](juce::Slider& s, double minV, double maxV, double stepV, double defV, const juce::String& tip)
    {
        styleSlider(s);
        s.setRange(minV, maxV, stepV);
        s.setValue(defV, juce::dontSendNotification);
        s.setTooltip(tip);
        addChildComponent(s); // shown only for MIDI tracks
    };
    initMidiSlider(midiAttackSlider,   0, 127, 1,   0, "MIDI attack (CC 73)");
    initMidiSlider(midiDecaySlider,    0, 127, 1,  64, "MIDI decay (CC 75)");
    initMidiSlider(midiSustainSlider,  0, 127, 1, 100, "MIDI sustain (CC 79)");
    initMidiSlider(midiReleaseSlider,  0, 127, 1,  32, "MIDI release (CC 72)");
    initMidiSlider(midiVelocitySlider, 0, 200, 1, 100, "MIDI velocity scale (%)");
    initMidiSlider(midiOctaveSlider,  -4,   4, 1,   0, "MIDI octave shift");

    setupLabel(midiSendRecvLabel, "MIDI I/O");
    addAndMakeVisible(midiSendRecvLabel);
    // midiSendButton and midiRecvButton are styled as SymbolButtons below.
    midiSendButton.setTooltip("Send MIDI from this track");
    midiRecvButton.setTooltip("Receive MIDI on this track");

    setupLabel(midiTargetLabel, "SEND TO");
    addAndMakeVisible(midiTargetLabel);
    styleCombo(midiTargetBox);
    midiTargetBox.setTooltip("Target VST/MIDI arranger lane");
    midiTargetBox.addItem("Off", 1);
    midiTargetBox.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(midiTargetBox);
    midiTargetRefreshBtn.setTooltip("Rescan MIDI targets");
    midiTargetRefreshBtn.setColours(panelRaised, accent.darker(0.4f), textColour, accent);
    midiTargetRefreshBtn.onClick = [this] { refreshMidiTargetList(true); };
    addAndMakeVisible(midiTargetRefreshBtn);

    for (int pattern = 0; pattern < FrankensteinAudioProcessor::patternCount; ++pattern)
    {
        auto& clip = clipButtons[static_cast<size_t>(pattern)];
        clip.setButtonText(juce::String(pattern + 1).paddedLeft('0', 2));
        clip.setTooltip("Launch Cell " + juce::String(pattern + 1) + " / Pattern " + juce::String(pattern + 1));
        clip.setClickingTogglesState(true);
        clip.setColour(juce::TextButton::buttonColourId, panelRaised);
        clip.setColour(juce::TextButton::buttonOnColourId, accent);
        clip.setColour(juce::TextButton::textColourOffId, textColour);
        clip.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff0d1014));
        clip.setLookAndFeel(&dustyPadLnf);
        addAndMakeVisible(clip);
        clip.onClick = [this, pattern]
        {
            processor.setActiveEditIteration(-1);
            if (patternBox.getSelectedId() != pattern + 1)
                patternBox.setSelectedId(pattern + 1, juce::sendNotification);
            else
            {
                grid.repaint();
                refreshClipButtons();
                refreshCellSelection(grid.getSelectedLine(), grid.getSelectedTrack());
            }
        };

        for (int iter = 0; iter < FrankensteinAudioProcessor::iterationCount; ++iter)
        {
            auto& sq = clipIterButtons[static_cast<size_t>(pattern)][static_cast<size_t>(iter)];
            sq.setButtonText(juce::String(iter + 1));
            sq.setColour(juce::TextButton::buttonColourId, panel);
            sq.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.30f));
            sq.setColour(juce::TextButton::textColourOffId, dimText);
            sq.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff0d1014));
            sq.setLookAndFeel(&dustyIterLnf);
            sq.setClickingTogglesState(false);
            sq.onClick = [this, pattern, iter]
            {
                const int curClip = juce::jlimit(0, FrankensteinAudioProcessor::patternCount - 1, patternBox.getSelectedId() - 1);
                const int curIter = processor.getActiveEditIteration();
                if (curClip == pattern && curIter == iter)
                    processor.setActiveEditIteration(-1);
                else
                    processor.setActiveEditIteration(iter);

                if (curClip != pattern)
                    patternBox.setSelectedId(pattern + 1, juce::sendNotification);
                else
                {
                    grid.repaint();
                    refreshClipButtons();
                    refreshCellSelection(grid.getSelectedLine(), grid.getSelectedTrack());
                }
            };
            sq.onRightClick = [this, pattern, iter] { showClipIterationMenu(pattern, iter); };
            addAndMakeVisible(sq);
        }
    }

    for (int track = 0; track < FrankensteinAudioProcessor::channelCount; ++track)
    {
        const auto index = static_cast<size_t>(track);
        const auto trackName = "TRACK " + juce::String(track + 1).paddedLeft('0', 2);
        trackLabels[index].setText(trackName, juce::dontSendNotification);
        trackLabels[index].setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        trackLabels[index].setColour(juce::Label::textColourId, trackColours[index]);
        addAndMakeVisible(trackLabels[index]);

        trackPlayButtons[index].setButtonText(">");
        trackPlayButtons[index].setTooltip("Enable track playback (syncs/quantizes to main tracker playback)");
        trackPlayButtons[index].onClick = [this, track]
        {
            processor.requestTrackPlay(track);
            refreshTrackPlaybackButtons();
            refreshMidiTargetList();
        };
        addAndMakeVisible(trackPlayButtons[index]);

        trackStopButtons[index].setButtonText("[]");
        trackStopButtons[index].setTooltip("Stop / disable this track from tracker playback");
        trackStopButtons[index].onClick = [this, track]
        {
            processor.stopTrackPlayback(track);
            refreshTrackPlaybackButtons();
        };
        addAndMakeVisible(trackStopButtons[index]);
        trackGains[index].setRange(0.0, 1.0, 0.001);
        styleSlider(trackGains[index]);
        trackFaderLnfs[index].setCapColour(trackColour(track));
        trackGains[index].setLookAndFeel(&trackFaderLnfs[index]);
        addAndMakeVisible(trackGains[index]);
        addAndMakeVisible(trackMeters[index]);
        trackMutes[index].setButtonText("M");
        trackMutes[index].setTooltip("Mute this sample track");
        trackMutes[index].setColour(juce::ToggleButton::textColourId, dimText);
        trackMutes[index].setColour(juce::ToggleButton::tickColourId, accent);
        addAndMakeVisible(trackMutes[index]);
        trackSolos[index].setButtonText("S");
        trackSolos[index].setTooltip("Solo this sample track: only soloed tracks are heard");
        trackSolos[index].setColour(juce::ToggleButton::textColourId, dimText);
        trackSolos[index].setColour(juce::ToggleButton::tickColourId, juce::Colour(0xffe8c547));
        addAndMakeVisible(trackSolos[index]);
        trackSoloAttachments[index] = std::make_unique<ButtonAttachment>(processor.parameters, parameterId("solo", track), trackSolos[index]);
        trackGainAttachments[index] = std::make_unique<SliderAttachment>(processor.parameters, parameterId("volume", track), trackGains[index]);
        trackMuteAttachments[index] = std::make_unique<ButtonAttachment>(processor.parameters, parameterId("mute", track), trackMutes[index]);
        trackMutes[index].onClick = [this]
        {
            if (processor.isMuteMemoEnabled())
                processor.saveMuteMemoForClip(processor.getCurrentPattern());
        };
    }

    for (int track = 0; track < FrankensteinAudioProcessor::channelCount; ++track)
        selectedTrackBox.addItem("Track " + juce::String(track + 1).paddedLeft('0', 2), track + 1);
    styleCombo(selectedTrackBox);
    selectedTrackBox.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(selectedTrackBox);

    for (const auto slices : { 1, 2, 4, 8, 16, 32 })
        sliceBox.addItem(juce::String(slices) + " slices", slices);
    styleCombo(sliceBox);
    sliceBox.setSelectedId(processor.getSliceCount(0), juce::dontSendNotification);
    addAndMakeVisible(sliceBox);

    for (int note = 0; note < 128; ++note)
        noteInputBox.addItem(juce::MidiMessage::getMidiNoteName(note, true, true, 3), note + 1);
    noteInputBox.setSelectedId(61, juce::dontSendNotification);
    styleCombo(noteInputBox);
    addAndMakeVisible(noteInputBox);

    commandBox.addItemList(makeCommandNames(), 1);
    styleCombo(commandBox);
    commandBox.setSelectedId(1, juce::dontSendNotification);
    commandBox.setTooltip("The command written to the highlighted line");
    addAndMakeVisible(commandBox);

    commandValueX.setRange(0.0, 15.0, 1.0);
    commandValueX.setValue(0.0, juce::dontSendNotification);
    styleSlider(commandValueX);
    addAndMakeVisible(commandValueX);
    commandValueY.setRange(0.0, 15.0, 1.0);
    commandValueY.setValue(0.0, juce::dontSendNotification);
    styleSlider(commandValueY);
    addAndMakeVisible(commandValueY);

    for (size_t i = 0; i < commandExtra.size(); ++i)
    {
        commandExtra[i].setRange(0.0, 100.0, 1.0);
        commandExtra[i].setValue(0.0, juce::dontSendNotification);
        styleSlider(commandExtra[i]);
        addChildComponent(commandExtra[i]);
        setupLabel(commandExtraLabel[i], "");
        addChildComponent(commandExtraLabel[i]);
    }

    velocitySlider.setRange(1.0, 127.0, 1.0);
    velocitySlider.setValue(100.0, juce::dontSendNotification);
    styleSlider(velocitySlider);
    addAndMakeVisible(velocitySlider);
    tempoSlider.setRange(40.0, 240.0, 0.1);
    tempoSlider.setValue(120.0, juce::dontSendNotification);
    styleSlider(tempoSlider, " BPM");
    addAndMakeVisible(tempoSlider);
    masterSlider.setRange(0.0, 1.0, 0.001);
    masterSlider.setValue(0.8, juce::dontSendNotification);
    styleSlider(masterSlider);
    addAndMakeVisible(masterSlider);

    for (auto* slider : { &trimStartSlider, &trimEndSlider, &fadeInSlider, &fadeOutSlider })
    { slider->setRange(0.0, 1.0, 0.0001); styleSlider(*slider); addAndMakeVisible(*slider); }
    gainSlider.setRange(0.0, 4.0, 0.01);
    gainSlider.setValue(1.0, juce::dontSendNotification);
    styleSlider(gainSlider, " x");
    addAndMakeVisible(gainSlider);
    tuneSemiSlider.setRange(-24.0, 24.0, 1.0);
    tuneSemiSlider.setValue(0.0, juce::dontSendNotification);
    styleSlider(tuneSemiSlider);
    addAndMakeVisible(tuneSemiSlider);
    tuneCentsSlider.setRange(-100.0, 100.0, 1.0);
    tuneCentsSlider.setValue(0.0, juce::dontSendNotification);
    styleSlider(tuneCentsSlider);
    addAndMakeVisible(tuneCentsSlider);

    clearTrimButton.setColours(panelRaised, accent.darker(0.4f), textColour, accent);
    addAndMakeVisible(clearTrimButton);
    normalizeButton.setTooltip("Normalize sample");
    reverseSampleButton.setTooltip("Reverse sample");
    clearTrimButton.setTooltip("Reset trim & fades");

    loopButton.setColour(juce::ToggleButton::textColourId, textColour);
    loopButton.setColour(juce::ToggleButton::tickColourId, accent);
    loopButton.setTooltip("When off, a slice plays once and stops instead of sustaining");
    addAndMakeVisible(loopButton);

    libraryFolderButton.setColour(juce::TextButton::buttonColourId, panelRaised);
    libraryFolderButton.setColour(juce::TextButton::textColourOffId, textColour);
    addAndMakeVisible(libraryFolderButton);
    chopButton.setTooltip("Even slices");
    updateCommandButton.setTooltip("Update command");
    writeCommandButton.setTooltip("Write command");
    libraryFolderButton.setTooltip("Choose the folder the sample library reads from");
    libraryRefreshButton.setTooltip("Rescan the library folder");
    saveChopsButton.setTooltip("Write the sample and one file per slice into the library folder");
    patternFolderButton.setTooltip("Choose the folder pattern files are saved into and loaded from");
    savePatternButton.setTooltip("Write the current pattern to a file, so it survives closing the project");
    loadPatternButton.setTooltip("Read a pattern file back into the plugin");

    setupLabel(libraryLabel, "SAMPLE LIBRARY");
    libraryList.setColour(juce::ListBox::backgroundColourId, panel);
    libraryList.setColour(juce::ListBox::outlineColourId, lineColour);
    libraryList.setOutlineThickness(1);
    libraryList.setRowHeight(16);
    addAndMakeVisible(libraryList);

    setupLabel(copyLabel, "COPY PATTERN");
    for (int pattern = 0; pattern < FrankensteinAudioProcessor::patternCount; ++pattern)
    { copyFromBox.addItem(juce::String(pattern + 1).paddedLeft('0', 2), pattern + 1); copyToBox.addItem(juce::String(pattern + 1).paddedLeft('0', 2), pattern + 1); }
    styleCombo(copyFromBox);
    styleCombo(copyToBox);
    copyFromBox.setSelectedId(1, juce::dontSendNotification);
    copyToBox.setSelectedId(2, juce::dontSendNotification);
    copyFromBox.setTooltip("Pattern to copy from");
    copyToBox.setTooltip("Pattern to copy into - replaced entirely");
    addAndMakeVisible(copyFromBox);
    addAndMakeVisible(copyToBox);

    for (auto* sb : std::initializer_list<SymbolButton*> {
             &copyPatternButton, &normalizeButton, &reverseSampleButton,
             &patternFolderButton, &savePatternButton, &loadPatternButton,
             &loadSampleButton, &clearSampleButton, &chopButton,
             &clearButton, &writeCommandButton, &updateCommandButton,
             &clearTrimButton, &midiTargetRefreshBtn,
             &libraryRefreshButton, &saveChopsButton, &fitAutoButton,
             &midiSendButton, &midiRecvButton, &runButton })
    {
        sb->setColours(panelRaised, accent.darker(0.4f), textColour, accent);
        addAndMakeVisible(*sb);
    }
    copyPatternButton.setTooltip("Copy pattern");

    for (auto* button : { &undoButton, &redoButton })
    { button->setColours(panelRaised, accent.darker(0.45f), textColour, accent); addAndMakeVisible(*button); }
    undoButton.setTooltip("Undo the last pattern edit (Ctrl+Z), up to 15 steps");
    redoButton.setTooltip("Redo (Ctrl+Y)");
    undoButton.onClick = [this] { performUndo(false); };
    redoButton.onClick = [this] { performUndo(true); };

    addAndMakeVisible(lineLcd);
    addAndMakeVisible(clipModeLabel);
    startTimerHz(30);

    trackerViewport.setViewedComponent(&grid, false);
    trackerViewport.setScrollBarsShown(true, false);
    trackerViewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    trackerViewport.setSingleStepSizes(24, 48);
    addAndMakeVisible(trackerViewport);
    addAndMakeVisible(waveform);

    patternAttachment = std::make_unique<ComboAttachment>(processor.parameters, "pattern", patternBox);
    clipModeAttachment = std::make_unique<ComboAttachment>(processor.parameters, "clipMode", clipModeBox);
    clipTypeBox.onChange = [this]
    {
        if (updatingFromModel) return;
        const int pat = processor.getCurrentPattern();
        const auto type = clipTypeBox.getSelectedId() == 2
                              ? FrankensteinAudioProcessor::ClipType::midi
                              : FrankensteinAudioProcessor::ClipType::sample;
        processor.setPatternClipType(pat, type);
        refreshSampleControls();
        grid.repaint();
    };
    trackTypeBox.onChange = [this]
    {
        if (updatingFromModel) return;
        const int pat = processor.getCurrentPattern();
        const int trk = grid.getSelectedTrack();
        const auto type = trackTypeBox.getSelectedId() == 2
                              ? FrankensteinAudioProcessor::TrackType::midi
                              : FrankensteinAudioProcessor::TrackType::sample;
        processor.setTrackType(pat, trk, type);
        refreshSampleControls();
        grid.repaint();
    };
    midiChBox.onChange = [this]
    {
        if (updatingFromModel) return;
        processor.setTrackMidiChannel(grid.getSelectedTrack(), juce::jlimit(1, 16, midiChBox.getSelectedId()));
        grid.repaint();
    };
    audioInBox.onChange = [this]
    {
        if (updatingFromModel) return;
        processor.setTrackAudioInputChannel(grid.getSelectedTrack(), juce::jmax(0, audioInBox.getSelectedId() - 1));
    };
    midiAttackSlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        processor.setTrackMidiAttack(grid.getSelectedTrack(), static_cast<int>(midiAttackSlider.getValue()));
        refreshSampleEditLabels();
    };
    midiDecaySlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        processor.setTrackMidiDecay(grid.getSelectedTrack(), static_cast<int>(midiDecaySlider.getValue()));
        refreshSampleEditLabels();
    };
    midiSustainSlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        processor.setTrackMidiSustain(grid.getSelectedTrack(), static_cast<int>(midiSustainSlider.getValue()));
        refreshSampleEditLabels();
    };
    midiReleaseSlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        processor.setTrackMidiRelease(grid.getSelectedTrack(), static_cast<int>(midiReleaseSlider.getValue()));
        refreshSampleEditLabels();
    };
    midiVelocitySlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        processor.setTrackMidiVelocity(grid.getSelectedTrack(), static_cast<int>(midiVelocitySlider.getValue()));
        refreshSampleEditLabels();
    };
    midiOctaveSlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        processor.setTrackMidiOctave(grid.getSelectedTrack(), static_cast<int>(midiOctaveSlider.getValue()));
        refreshSampleEditLabels();
    };
    midiSendButton.onClick = [this]
    {
        if (updatingFromModel) return;
        processor.setTrackMidiSend(grid.getSelectedTrack(), midiSendButton.getToggleState());
    };
    midiRecvButton.onClick = [this]
    {
        if (updatingFromModel) return;
        processor.setTrackMidiRecv(grid.getSelectedTrack(), midiRecvButton.getToggleState());
    };
    midiTargetBox.onChange = [this]
    {
        if (updatingFromModel) return;
        const int sel = midiTargetBox.getSelectedId();
        int targetLane = -1;
        if (sel >= 2 && sel - 2 < static_cast<int>(midiTargetLaneIds.size()))
            targetLane = midiTargetLaneIds[static_cast<size_t>(sel - 2)];
        processor.setTrackMidiTargetLane(grid.getSelectedTrack(), targetLane);
        grid.repaint();
    };
    lengthMinusButton.onClick = [this]
    {
        const int step = juce::ModifierKeys::currentModifiers.isShiftDown() ? 8 : 1;
        applyLengthFromEditor(processor.getPatternLength() - step);
    };
    lengthPlusButton.onClick = [this]
    {
        const int step = juce::ModifierKeys::currentModifiers.isShiftDown() ? 8 : 1;
        applyLengthFromEditor(processor.getPatternLength() + step);
    };
    runAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "run", runButton);
    syncAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "hostSync", hostSyncButton);

    if (processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        if (auto* parameter = processor.parameters.getParameter("hostSync"))
            parameter->setValueNotifyingHost(0.0f);
        hostSyncButton.setEnabled(false);
        hostSyncButton.setTooltip("The standalone app runs on its own transport and tempo");
        tempoSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 66, 24);
        tempoSlider.setColour(juce::Slider::textBoxTextColourId, textColour);
        tempoSlider.setColour(juce::Slider::textBoxBackgroundColourId, panelRaised);
        tempoSlider.setColour(juce::Slider::textBoxOutlineColourId, lineColour);
    }
    tempoAttachment = std::make_unique<SliderAttachment>(processor.parameters, "tempo", tempoSlider);
    masterAttachment = std::make_unique<SliderAttachment>(processor.parameters, "master", masterSlider);

    setWantsKeyboardFocus(true);

    const auto updateNoteInput = [this] { grid.setNoteInput(noteInputBox.getSelectedId() - 1, static_cast<int>(velocitySlider.getValue()), sliceBox.getSelectedId() - 1); };
    noteInputBox.onChange = updateNoteInput;
    velocitySlider.onValueChange = updateNoteInput;

    const auto updateCommandInput = [this]
    {
        const auto command = static_cast<FrankensteinAudioProcessor::Command>(commandBox.getSelectedId() - 1);
        juce::String labelX = "VALUE X";
        juce::String labelY = "VALUE Y";
        switch (command)
        {
            case FrankensteinAudioProcessor::CmdExtend:      labelX = "SLICES HI";   labelY = "SLICES LO";   break;
            case FrankensteinAudioProcessor::CmdVibrato:     labelX = "SPEED";       labelY = "DEPTH";       break;
            case FrankensteinAudioProcessor::CmdArpeggio:    labelX = "+ SEMITONES"; labelY = "+ SEMITONES"; break;
            case FrankensteinAudioProcessor::CmdRoll:        labelX = "REPEATS/ROW"; labelY = "ROWS";        break;
            case FrankensteinAudioProcessor::CmdDelay:       labelX = "TICKS (0-5)"; labelY = "(unused)";    break;
            case FrankensteinAudioProcessor::CmdCut:         labelX = "TICKS (0-5)"; labelY = "(unused)";    break;
            case FrankensteinAudioProcessor::CmdSlideUp:     labelX = "SPEED HI";    labelY = "SPEED LO";    break;
            case FrankensteinAudioProcessor::CmdSlideDown:   labelX = "SPEED HI";    labelY = "SPEED LO";    break;
            case FrankensteinAudioProcessor::CmdTremolo:     labelX = "SPEED";       labelY = "DEPTH";       break;
            case FrankensteinAudioProcessor::CmdVolumeSlide: labelX = "UP";          labelY = "DOWN";        break;
            case FrankensteinAudioProcessor::CmdPan:         labelX = "PAN HI"; labelY = "PAN LO";   break;
            case FrankensteinAudioProcessor::CmdSampleOffset:labelX = "OFFSET HI";   labelY = "OFFSET LO";   break;
            case FrankensteinAudioProcessor::CmdRetrigger:   labelX = "EVERY TICKS"; labelY = "FADE/HIT";  break;
            case FrankensteinAudioProcessor::CmdReverse:     labelX = "0/0 = FWD";   labelY = "ELSE = BACK"; break;
            case FrankensteinAudioProcessor::CmdStretch:     labelX = "AMOUNT HI"; labelY = "AMOUNT LO"; break;
            case FrankensteinAudioProcessor::CmdStretchWindow: labelX = "SIZE 0-4"; labelY = "(unused)"; break;
            case FrankensteinAudioProcessor::CmdLevel:       labelX = "LEVEL HI";    labelY = "LEVEL LO";    break;
            default: break;
        }
        if (command == FrankensteinAudioProcessor::CmdExtend)
        {
            const auto count = FrankensteinAudioProcessor::extendSliceCountFromValue((static_cast<int>(commandValueX.getValue()) << 4) | static_cast<int>(commandValueY.getValue()));
            labelX = count == 0 ? juce::String("EXTEND OFF") : "EXTEND " + juce::String(count) + " SLICES";
            labelY = "(08 = 8, 10 = 16, 20 = 32)";
        }
        if (command == FrankensteinAudioProcessor::CmdStretch)
        {
            const auto amount = (static_cast<int>(commandValueX.getValue()) << 4) | static_cast<int>(commandValueY.getValue());
            labelX = amount == 0 ? juce::String("STRETCH OFF") : amount >= 255 ? juce::String("STRETCH FREEZE") : "STRETCH " + juce::String(std::pow(2.0, amount / 20.0), amount < 40 ? 2 : 1) + "x";
            labelY = "(coarse x, fine y)";
        }
        commandValueXLabel.setText(labelX, juce::dontSendNotification);
        commandValueYLabel.setText(labelY, juce::dontSendNotification);
        if (configuredExtraCommand != static_cast<int>(command))
            configureExtraControls(static_cast<int>(command), true);
        updateExtraLabels();
        commitCommand();
    };
    commandBox.onChange = updateCommandInput;
    commandValueX.onValueChange = updateCommandInput;
    commandValueY.onValueChange = updateCommandInput;
    commandValueX.setDoubleClickReturnValue(true, 0.0);
    commandValueY.setDoubleClickReturnValue(true, 0.0);
    velocitySlider.setDoubleClickReturnValue(true, 100.0);
    gainSlider.setDoubleClickReturnValue(true, 1.0);
    tuneSemiSlider.setDoubleClickReturnValue(true, 0.0);
    tuneCentsSlider.setDoubleClickReturnValue(true, 0.0);
    trimStartSlider.setDoubleClickReturnValue(true, 0.0);
    trimEndSlider.setDoubleClickReturnValue(true, 1.0);
    fadeInSlider.setDoubleClickReturnValue(true, 0.0);
    fadeOutSlider.setDoubleClickReturnValue(true, 0.0);
    fitLinesSlider.setDoubleClickReturnValue(true, 0.0);
    sampleBpmSlider.setDoubleClickReturnValue(true, 0.0);
    for (auto& extra : commandExtra) extra.onValueChange = updateCommandInput;
    configureExtraControls(commandBox.getSelectedId() - 1, true);

    trimStartSlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        const auto track = selectedTrackBox.getSelectedId() - 1;
        const auto sample = processor.getSampleView(track);
        if (sample.buffer == nullptr) return;
        auto settings = sample.settings;
        const auto frames = sample.buffer->getNumSamples();
        const auto endFrame = settings.endFrame > 0 ? settings.endFrame : frames;
        settings.endFrame = endFrame;
        settings.startFrame = juce::jlimit(0, juce::jmax(0, endFrame - 1), juce::roundToInt(trimStartSlider.getValue() * static_cast<double>(frames)));
        processor.setSampleSettings(track, settings);
        commitSampleSettings();
    };
    trimEndSlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        const auto track = selectedTrackBox.getSelectedId() - 1;
        const auto sample = processor.getSampleView(track);
        if (sample.buffer == nullptr) return;
        auto settings = sample.settings;
        const auto frames = sample.buffer->getNumSamples();
        settings.endFrame = juce::jlimit(settings.startFrame + 1, frames, juce::roundToInt(trimEndSlider.getValue() * static_cast<double>(frames)));
        processor.setSampleSettings(track, settings);
        commitSampleSettings();
    };
    fadeInSlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        const auto track = selectedTrackBox.getSelectedId() - 1;
        auto settings = processor.getSampleSettings(track);
        const auto region = static_cast<float>(juce::jmax(1, settings.endFrame - settings.startFrame));
        settings.fadeInFrames = static_cast<float>(fadeInSlider.getValue()) * region;
        processor.setSampleSettings(track, settings);
        commitSampleSettings();
    };
    fadeOutSlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        const auto track = selectedTrackBox.getSelectedId() - 1;
        auto settings = processor.getSampleSettings(track);
        const auto region = static_cast<float>(juce::jmax(1, settings.endFrame - settings.startFrame));
        settings.fadeOutFrames = static_cast<float>(fadeOutSlider.getValue()) * region;
        processor.setSampleSettings(track, settings);
        commitSampleSettings();
    };
    gainSlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        const auto track = selectedTrackBox.getSelectedId() - 1;
        auto settings = processor.getSampleSettings(track);
        settings.gain = static_cast<float>(gainSlider.getValue());
        processor.setSampleSettings(track, settings);
        commitSampleSettings();
    };
    tuneSemiSlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        const auto track = selectedTrackBox.getSelectedId() - 1;
        auto settings = processor.getSampleSettings(track);
        settings.tuneSemitones = static_cast<int>(tuneSemiSlider.getValue());
        processor.setSampleSettings(track, settings);
        commitSampleSettings();
    };
    tuneCentsSlider.onValueChange = [this]
    {
        if (updatingFromModel) return;
        const auto track = selectedTrackBox.getSelectedId() - 1;
        auto settings = processor.getSampleSettings(track);
        settings.tuneCents = static_cast<int>(tuneCentsSlider.getValue());
        processor.setSampleSettings(track, settings);
        commitSampleSettings();
    };
    const auto commitTime = [this]
    {
        if (updatingFromModel) return;
        const auto track = selectedTrackBox.getSelectedId() - 1;
        auto settings = processor.getSampleSettings(track);
        settings.timeMode = timeModeBox.getSelectedId() - 1;
        settings.stretchAlgo = juce::jmax(0, stretchAlgoBox.getSelectedId() - 1);
        settings.fitLines = static_cast<int>(fitLinesSlider.getValue());
        settings.sampleBpm = static_cast<float>(sampleBpmSlider.getValue());
        processor.setSampleSettings(track, settings);
        updateTimeControls();
        commitSampleSettings();
    };
    timeModeBox.onChange = commitTime;
    stretchAlgoBox.onChange = commitTime;
    fitLinesSlider.onValueChange = commitTime;
    sampleBpmSlider.onValueChange = commitTime;

    fitAutoButton.onClick = [this]
    {
        const auto track = selectedTrackBox.getSelectedId() - 1;
        auto settings = processor.getSampleSettings(track);
        const auto sample = processor.getSampleView(track);
        if (sample.buffer == nullptr || sample.sampleRate <= 0.0) return;
        const auto endFrame = settings.endFrame > 0 ? settings.endFrame : sample.buffer->getNumSamples();
        const auto seconds = static_cast<double>(juce::jmax(1, endFrame - settings.startFrame)) / sample.sampleRate;
        const auto framesPerLine = processor.getFramesPerLine() > 0.0 ? processor.getFramesPerLine() : processor.getSampleRate() * 60.0 / (120.0 * 4.0);
        const auto secondsPerLine = framesPerLine / juce::jmax(1.0, processor.getSampleRate());
        auto lines = seconds / secondsPerLine;
        lines = lines >= 6.0 ? std::round(lines / 4.0) * 4.0 : std::round(lines);
        const auto n = juce::jlimit(1, 256, static_cast<int>(lines));
        if (settings.timeMode == 1) settings.sampleBpm = static_cast<float>(juce::jlimit(20.0, 300.0, n * 15.0 / seconds));
        else { settings.timeMode = 2; settings.fitLines = n; }
        processor.setSampleSettings(track, settings);
        refreshSampleControls();
        commitSampleSettings();
    };

    loopButton.onClick = [this]
    {
        if (updatingFromModel) return;
        const auto track = selectedTrackBox.getSelectedId() - 1;
        auto settings = processor.getSampleSettings(track);
        settings.loopSlices = loopButton.getToggleState();
        processor.setSampleSettings(track, settings);
        commitSampleSettings();
    };
    normalizeButton.onClick = [this] { processor.normaliseSample(selectedTrackBox.getSelectedId() - 1); commitSampleSettings(); };
    reverseSampleButton.onClick = [this] { const auto track = selectedTrackBox.getSelectedId() - 1; processor.reverseSample(track); processor.setSliceCount(track, processor.getSliceCount(track)); commitSampleSettings(); };
    clearTrimButton.onClick = [this] { processor.clearTrim(selectedTrackBox.getSelectedId() - 1); commitSampleSettings(); };

    waveform.onEdit = [this] { refreshSampleEditLabels(); grid.repaint(); };
    patternBox.onChange = [this]
    {
        if (updatingFromModel) return;
        const int nextClip = juce::jlimit(0, FrankensteinAudioProcessor::patternCount - 1, patternBox.getSelectedId() - 1);
        processor.switchClipMemo(previousClipForMemo, nextClip);
        previousClipForMemo = nextClip;
        if (processor.isSampleMemoEnabled())
            refreshSampleControls();
        grid.repaint();
        refreshClipButtons();
        refreshCellSelection(grid.getSelectedLine(), grid.getSelectedTrack());
    };
    lengthBox.onChange = [this]
    {
        if (updatingFromModel) return;
        const int parsed = lengthBox.getText().trim().getIntValue();
        applyLengthFromEditor(parsed > 0 ? parsed : processor.getPatternLength());
    };
    selectedTrackBox.onChange = [this]
    {
        if (updatingFromModel) return;
        const auto track = selectedTrackBox.getSelectedId() - 1;
        grid.setSelectedTrack(track); waveform.setTrack(track); scope.setTrack(track);
        if (fxPanel.isVisible() && fxPanel.getTrack() != track) fxPanel.setTrack(track);
        updatingFromModel = true;
        sliceBox.setSelectedId(processor.getSliceCount(track), juce::dontSendNotification);
        updatingFromModel = false;
        grid.setNoteInput(noteInputBox.getSelectedId() - 1, static_cast<int>(velocitySlider.getValue()), sliceBox.getSelectedId() - 1);
        refreshCellSelection(grid.getSelectedLine(), track);
        refreshSampleControls();
    };
    sliceBox.onChange = [this]
    {
        if (updatingFromModel) return;
        const auto track = selectedTrackBox.getSelectedId() - 1;
        processor.setSliceCount(track, sliceBox.getSelectedId());
        grid.setNoteInput(noteInputBox.getSelectedId() - 1, static_cast<int>(velocitySlider.getValue()), sliceBox.getSelectedId() - 1);
        grid.repaint(); waveform.repaint(); refreshSampleEditLabels();
    };
    grid.onTrackSelected = [this](int track) { selectedTrackBox.setSelectedId(track + 1, juce::sendNotification); };
    grid.onCellSelected = [this](int line, int track) { refreshCellSelection(line, track); };

    loadSampleButton.onClick = [this] { chooseSampleFile(); };
    addAndMakeVisible(clearSampleButton);
    clearSampleButton.setTooltip("Clear sample");
    clearSampleButton.onClick = [this] { processor.clearSample(selectedTrackBox.getSelectedId() - 1); refreshEverythingFromProcessor(); grid.repaint(); waveform.repaint(); };
    libraryFolderButton.onClick = [this] { chooseLibraryFolder(); };
    libraryRefreshButton.onClick = [this] { refreshLibraryList(); };
    saveChopsButton.onClick = [this] { exportChops(); };
    patternFolderButton.onClick = [this] { choosePatternFolder(); };
    savePatternButton.onClick = [this] { savePattern(); };
    loadPatternButton.onClick = [this] { loadPattern(); };

    libraryModel = std::make_unique<LibraryListModel>(processor);
    libraryModel->onEntryDoubleClicked = [this](const juce::String& name) { loadLibraryEntryNamed(name); };
    libraryList.setModel(libraryModel.get());
    refreshLibraryList();
    chopButton.onClick = [this] { const auto track = selectedTrackBox.getSelectedId() - 1; processor.setSliceCount(track, sliceBox.getSelectedId()); waveform.repaint(); grid.repaint(); refreshSampleEditLabels(); };
    updateCommandButton.onClick = [this] { grid.applyCommandToSelectedLine(); };
    writeCommandButton.onClick = [this] { grid.toggleCommandOnSelectedLine(); };
    copyPatternButton.onClick = [this] { grid.copyPatternToPattern(copyFromBox.getSelectedId() - 1, copyToBox.getSelectedId() - 1); patternBox.setSelectedId(copyToBox.getSelectedId(), juce::sendNotification); refreshClipButtons(); refreshCellSelection(grid.getSelectedLine(), grid.getSelectedTrack()); };
    clearButton.onClick = [this] { processor.clearCurrentPattern(); grid.repaint(); refreshCellSelection(grid.getSelectedLine(), grid.getSelectedTrack()); };

    refreshClipButtons();
    refreshCellSelection(grid.getSelectedLine(), grid.getSelectedTrack());
    refreshSampleControls();
    refreshCommandPanel();
    processor.onStateRestored = [this] { refreshEverythingFromProcessor(); };
    liveEditors().push_back(this);
    captureBaseColours();
    applyColourTheme(wantedTheme);
    themeBox.setSelectedId(wantedTheme + 1, juce::dontSendNotification);
    remapColours();
}

void FrankensteinAudioProcessorEditor::applyAlwaysOnTop()
{
#if defined(_WIN32)
    if (auto* app = juce::JUCEApplication::getInstance())
        if (app->getApplicationName() == "FKStracker Studio")
            return;
    auto* peer = getPeer();
    if (peer == nullptr) return;
    auto* child = static_cast<HWND>(peer->getNativeHandle());
    auto* root = child != nullptr ? GetAncestor(child, GA_ROOT) : nullptr;
    if (root == nullptr) return;
    RECT bounds {};
    GetWindowRect(root, &bounds);
    const auto looksLikePluginWindow = GetWindow(root, GW_OWNER) != nullptr
        || ((bounds.right - bounds.left) <= getWidth() + 80 && (bounds.bottom - bounds.top) <= getHeight() + 140);
    if (!looksLikePluginWindow) return;
    SetWindowPos(root, processor.alwaysOnTop.load() ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
#endif
}

void FrankensteinAudioProcessorEditor::parentHierarchyChanged()
{
    juce::Component::SafePointer<FrankensteinAudioProcessorEditor> safeThis(this);
    juce::Timer::callAfterDelay(250, [safeThis] { if (safeThis != nullptr) safeThis->applyAlwaysOnTop(); });
}

void FrankensteinAudioProcessorEditor::showFxPanel(bool show)
{
    fxButton.setToggleState(show, juce::dontSendNotification);
    if (show)
    {
        fxPanel.setTrack(selectedTrackBox.getSelectedId() - 1);
        fxPanel.setBounds(14, 140, getWidth() - 28, juce::jmax(300, getHeight() - 150));
        fxPanel.toFront(false);
    }
    fxPanel.setVisible(show);
}

void FrankensteinAudioProcessorEditor::toggleMinimised()
{
    constexpr int minimisedHeight = 116;
    if (!minimised)
    {
        heightBeforeMinimise = getHeight();
        minimised = true;
        setResizeLimits(760, minimisedHeight, 1900, 1300);
        setSize(getWidth(), minimisedHeight);
    }
    else
    {
        minimised = false;
        setResizeLimits(720, 480, 2560, 1600);
        setSize(getWidth(), juce::jlimit(760, 1300, heightBeforeMinimise));
    }
    minimiseButton.setButtonText(minimised ? juce::String::fromUTF8("\xe2\x96\xa1") : juce::String::fromUTF8("\xe2\x80\x93"));
}

namespace { bool isAudioFileName(const juce::String& path) { static const juce::StringArray extensions { ".wav", ".aif", ".aiff", ".flac", ".ogg", ".mp3" }; for (const auto& extension : extensions) if (path.endsWithIgnoreCase(extension)) return true; return false; } }

int FrankensteinAudioProcessorEditor::trackForDropPoint(juce::Point<int> point) const
{
    const auto viewportX = 20; const auto lineNumberWidth = 54;
    const auto trackWidth = (getWidth() - 40 - lineNumberWidth) / FrankensteinAudioProcessor::channelCount;
    const auto firstTrackX = viewportX + lineNumberWidth;
    if (point.y >= 186 && point.x >= firstTrackX && trackWidth > 0)
    {
        const auto track = (point.x - firstTrackX) / trackWidth;
        if (track >= 0 && track < FrankensteinAudioProcessor::channelCount) return track;
    }
    return juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, selectedTrackBox.getSelectedId() - 1);
}
bool FrankensteinAudioProcessorEditor::isInterestedInFileDrag(const juce::StringArray& files) { for (const auto& file : files) if (isAudioFileName(file)) return true; return false; }
void FrankensteinAudioProcessorEditor::fileDragEnter(const juce::StringArray&, int x, int y) { dropTrack = trackForDropPoint({ x, y }); repaint(); }
void FrankensteinAudioProcessorEditor::fileDragMove(const juce::StringArray&, int x, int y) { const auto track = trackForDropPoint({ x, y }); if (track != dropTrack) { dropTrack = track; repaint(); } }
void FrankensteinAudioProcessorEditor::fileDragExit(const juce::StringArray&) { dropTrack = -1; repaint(); }
void FrankensteinAudioProcessorEditor::filesDropped(const juce::StringArray& files, int x, int y)
{
    const auto firstTrack = trackForDropPoint({ x, y });
    dropTrack = -1;
    auto track = firstTrack;
    juce::String problems;
    for (const auto& path : files)
    {
        if (!isAudioFileName(path)) continue;
        if (track >= FrankensteinAudioProcessor::channelCount) { problems << "No free track left for " << juce::File(path).getFileName() << "\n"; continue; }
        juce::String error;
        if (processor.loadSample(track, juce::File(path), error)) { selectedTrackBox.setSelectedId(track + 1, juce::sendNotification); ++track; }
        else problems << juce::File(path).getFileName() << ": " << error << "\n";
    }
    refreshSampleControls(); repaint();
    if (problems.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Sample could not be loaded", problems);
}
void FrankensteinAudioProcessorEditor::paintOverChildren(juce::Graphics& g)
{
    if (highlightedParamField >= 0)
    {
        juce::Rectangle<int> target;
        if (highlightedParamField == 0 && commandValueX.isVisible())
            target = commandValueXLabel.getBounds().getUnion(commandValueX.getBounds());
        else if (highlightedParamField == 1 && commandValueY.isVisible())
            target = commandValueYLabel.getBounds().getUnion(commandValueY.getBounds());
        else if (highlightedParamField >= 2 && highlightedParamField <= 5)
        {
            const auto idx = static_cast<size_t>(highlightedParamField - 2);
            if (commandExtra[idx].isVisible())
                target = commandExtraLabel[idx].getBounds().getUnion(commandExtra[idx].getBounds());
        }

        if (!target.isEmpty())
        {
            const auto box = target.toFloat().expanded(3.0f, 2.0f);
            g.setColour(accent.withAlpha(0.11f));
            g.fillRoundedRectangle(box, 4.0f);
            g.setColour(accent);
            g.drawRoundedRectangle(box, 4.0f, 1.8f);
        }
    }

    if (dropTrack < 0) return;
    const auto lineNumberWidth = 54;
    const auto trackWidth = (getWidth() - 40 - lineNumberWidth) / FrankensteinAudioProcessor::channelCount;
    const auto area = juce::Rectangle<int>(20 + lineNumberWidth + dropTrack * trackWidth, 186, trackWidth, getHeight() - 186);
    g.setColour(accent.withAlpha(0.18f)); g.fillRect(area);
    g.setColour(accent); g.drawRect(area, 2);
    g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    g.drawText("DROP TO LOAD INTO TRACK " + juce::String(dropTrack + 1), area.withHeight(40), juce::Justification::centred);
}

namespace
{
void collectColours(juce::Component& component, std::vector<ThemedColour>& into)
{
    const auto& properties = component.getProperties();
    for (int i = 0; i < properties.size(); ++i)
    {
        const auto name = properties.getName(i).toString();
        if (name.startsWith("jcclr_"))
        {
            ThemedColour entry;
            entry.component = &component;
            entry.colourId = name.substring(6).getHexValue32();
            entry.base = juce::Colour(static_cast<juce::uint32>(static_cast<juce::int64>(properties.getValueAt(i))));
            into.push_back(entry);
        }
    }
    if (dynamic_cast<juce::ComboBox*>(&component) != nullptr || dynamic_cast<juce::Slider*>(&component) != nullptr
        || dynamic_cast<juce::ListBox*>(&component) != nullptr || dynamic_cast<juce::Button*>(&component) != nullptr
        || dynamic_cast<juce::Label*>(&component) != nullptr || dynamic_cast<juce::Viewport*>(&component) != nullptr)
        return;
    for (auto* child : component.getChildren()) collectColours(*child, into);
}
}

void FrankensteinAudioProcessorEditor::captureBaseColours() { baseColours.clear(); collectColours(*this, baseColours); }
void FrankensteinAudioProcessorEditor::setEmbedded(bool embedded)
{
    pinButton.setVisible(!embedded);
    minimiseButton.setVisible(!embedded);
    hostSyncButton.setVisible(!embedded);
    hostSyncButton.setEnabled(!embedded);
    subtitleLabel.setText(embedded ? "Studio" : "Minimodule", juce::dontSendNotification);
    if (embedded)
        setResizable(false, false);
    resized();
}
void FrankensteinAudioProcessorEditor::applyUiScale(int choiceId)
{
    float s = 1.0f;
    switch (choiceId)
    {
        case 2: s = 0.65f; break;
        case 3: s = 0.75f; break;
        case 4: s = 0.85f; break;
        case 5: s = 1.00f; break;
        case 6: s = 1.15f; break;
        case 7: s = 1.25f; break;
        case 8: s = 1.50f; break;
        default: // AUTO
        {
            if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            {
                const int h = display->userArea.getHeight();
                if (h < 760) s = 0.72f;
                else if (h < 860) s = 0.82f;
                else if (h < 960) s = 0.90f;
                else s = 1.0f;
            }
            break;
        }
    }
    uiScale = s;
    setScaleFactor(s);
    resized();
    repaint();
}

void FrankensteinAudioProcessorEditor::remapColours()
{
    for (const auto& entry : baseColours)
    {
        if (auto* component = entry.component.getComponent())
        {
            juce::Colour mapped;
            if      (entry.base == baseBackground)  mapped = background;
            else if (entry.base == basePanel)       mapped = panel;
            else if (entry.base == basePanelRaised) mapped = panelRaised;
            else if (entry.base == baseLineColour)  mapped = lineColour;
            else if (entry.base == baseTextColour)  mapped = textColour;
            else if (entry.base == baseDimText)     mapped = dimText;
            else if (entry.base == baseAccent)      mapped = accent;
            else                                    mapped = retint(entry.base, currentColourTheme);
            component->setColour(entry.colourId, mapped);
        }
    }
    const auto themeAccent = accent;
    const auto activeBg = lightMode ? panelRaised.interpolatedWith(themeAccent, 0.28f)
                                    : themeAccent.darker(0.40f);
    for (auto* sb : std::initializer_list<SymbolButton*> {
             &copyPatternButton, &normalizeButton, &reverseSampleButton,
             &patternFolderButton, &savePatternButton, &loadPatternButton,
             &loadSampleButton, &clearSampleButton, &chopButton,
             &clearButton, &writeCommandButton, &updateCommandButton,
             &clearTrimButton, &midiTargetRefreshBtn,
             &libraryRefreshButton, &saveChopsButton, &fitAutoButton,
             &midiSendButton, &midiRecvButton, &runButton })
    {
        sb->setColours(panelRaised, activeBg, textColour, themeAccent);
    }
    cellectionButton.setColours(panelRaised, activeBg, dimText, lightMode ? textColour : themeAccent);
    cellectionModeBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
    cellectionModeBox.setColour(juce::ComboBox::textColourId, textColour);
    cellectionModeBox.setColour(juce::ComboBox::outlineColourId, lineColour);
    cellectionModeBox.setColour(juce::ComboBox::arrowColourId, themeAccent);
    timeSigBox.setColour(juce::ComboBox::backgroundColourId, panelRaised);
    timeSigBox.setColour(juce::ComboBox::textColourId, textColour);
    timeSigBox.setColour(juce::ComboBox::outlineColourId, lineColour);
    timeSigBox.setColour(juce::ComboBox::arrowColourId, themeAccent);
    themeBox.setSelectedId(currentColourTheme + 1, juce::dontSendNotification);
    grid.repaint(); waveform.repaint(); logoImage.repaint(); repaint();
}
FrankensteinAudioProcessorEditor::~FrankensteinAudioProcessorEditor()
{
    for (auto* s : styledFaderSliders)
        if (s != nullptr)
            s->setLookAndFeel(nullptr);
    styledFaderSliders.clear();
    for (auto& s : trackGains)
        s.setLookAndFeel(nullptr);
    for (auto& c : clipButtons)
        c.setLookAndFeel(nullptr);
    for (auto& row : clipIterButtons)
        for (auto& sq : row)
            sq.setLookAndFeel(nullptr);
    stopTimer();
    auto& editors = liveEditors();
    editors.erase(std::remove(editors.begin(), editors.end(), this), editors.end());
    processor.onStateRestored = nullptr;
}

void FrankensteinAudioProcessorEditor::refreshEverythingFromProcessor()
{
    muteMemoButton.setToggleState(processor.isMuteMemoEnabled(), juce::dontSendNotification);
    sampleMemoButton.setToggleState(processor.isSampleMemoEnabled(), juce::dontSendNotification);
    const bool cellOn = processor.isIterationAutoCycleEnabled();
    cellectionButton.setToggleState(cellOn, juce::dontSendNotification);
    cellectionModeBox.setSelectedId(processor.getIterationCycleMode() + 1, juce::dontSendNotification);
    cellectionModeBox.setEnabled(cellOn);
    if (!timeSigBox.isPopupActive())
        timeSigBox.setSelectedId(processor.getTimeSignatureIndex() + 1, juce::dontSendNotification);
    previousClipForMemo = processor.getCurrentPattern();

    const auto track = juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, selectedTrackBox.getSelectedId() - 1);
    updatingFromModel = true;
    sliceBox.setSelectedId(processor.getSliceCount(track), juce::dontSendNotification);
    waveform.setTrack(track);
    scope.setTrack(track);
    fxPanel.reload();
    refreshSampleControls();
    if (auto* patternParam = processor.parameters.getParameter("pattern"))
        patternBox.setSelectedId(juce::roundToInt(patternParam->getValue() * (FrankensteinAudioProcessor::patternCount - 1)) + 1, juce::dontSendNotification);
    if (!lengthBox.hasKeyboardFocus(true))
        lengthBox.setText(juce::String(processor.getPatternLength()), juce::dontSendNotification);
    refreshClipButtons();
    refreshCellSelection(grid.getSelectedLine(), grid.getSelectedTrack());
    refreshCommandPanel();
    refreshLibraryList();
    updatingFromModel = false;
    grid.repaint(); repaint();
}

void FrankensteinAudioProcessorEditor::applyLengthFromEditor(int lines)
{
    const int clamped = juce::jlimit(1, FrankensteinAudioProcessor::lineCount, lines);
    processor.setPatternLength(clamped);
    updatingFromModel = true;
    lengthBox.setText(juce::String(clamped), juce::dontSendNotification);
    updatingFromModel = false;
    grid.repaint();
    refreshCellSelection(juce::jmin(grid.getSelectedLine(), clamped - 1), grid.getSelectedTrack());
    updateTimeControls();
}

void FrankensteinAudioProcessorEditor::commitCommand()
{
    grid.setCommandInput(static_cast<FrankensteinAudioProcessor::Command>(commandBox.getSelectedId() - 1),
                         static_cast<int>(commandValueX.getValue()),
                         static_cast<int>(commandValueY.getValue()),
                         static_cast<int>(commandExtra[0].getValue()),
                         static_cast<int>(commandExtra[1].getValue()),
                         static_cast<int>(commandExtra[2].getValue()),
                         static_cast<int>(commandExtra[3].getValue()));
}

void FrankensteinAudioProcessorEditor::updateTimeControls()
{
    const auto mode = timeModeBox.getSelectedId() - 1;
    const auto lines = static_cast<int>(fitLinesSlider.getValue());
    const auto bpm = sampleBpmSlider.getValue();
    fitLinesLabel.setText(lines == 0 ? juce::String("LINES   pattern (" + juce::String(processor.getPatternLength()) + ")") : "LINES   " + juce::String(lines), juce::dontSendNotification);
    sampleBpmLabel.setText(bpm <= 0.0 ? juce::String("SAMPLE BPM  off") : "SAMPLE BPM  " + juce::String(bpm, 1), juce::dontSendNotification);
    const auto hasSample = processor.getSampleView(juce::jmax(0, selectedTrackBox.getSelectedId() - 1)).buffer != nullptr;
    fitLinesSlider.setEnabled(hasSample && mode == 2);
    fitLinesLabel.setEnabled(mode == 2);
    sampleBpmSlider.setEnabled(hasSample && mode == 1);
    sampleBpmLabel.setEnabled(mode == 1);
    fitAutoButton.setEnabled(hasSample && mode != 0);
}

void FrankensteinAudioProcessorEditor::configureExtraControls(int command, bool resetValues)
{
    struct Spec { const char* name; double lo, hi, step; };
    std::array<Spec, 4> specs { { { "", 0, 1, 1 }, { "", 0, 1, 1 }, { "", 0, 1, 1 }, { "", 0, 1, 1 } } };
    int used = 0;
    if (command == FrankensteinAudioProcessor::CmdRoll)
    { specs[0] = { "VOLUME STEP", -100, 100, 5 }; specs[1] = { "PITCH STEP", -12, 12, 1 }; specs[2] = { "GATE", 0, 100, 5 }; used = 3; }
    else if (command == FrankensteinAudioProcessor::CmdStretch)
    { specs[0] = { "WINDOW", 0, 5, 1 }; specs[1] = { "START POSITION", 0, 100, 1 }; specs[2] = { "BLUR", 0, 100, 1 }; specs[3] = { "MONO", 0, 100, 1 }; used = 4; }
    configuredExtraCommand = command;
    for (size_t i = 0; i < commandExtra.size(); ++i)
    {
        const auto visible = static_cast<int>(i) < used;
        commandExtra[i].setRange(specs[i].lo, specs[i].hi, specs[i].step);
        commandExtra[i].setDoubleClickReturnValue(true, 0.0);
        if (resetValues) commandExtra[i].setValue(0.0, juce::dontSendNotification);
        commandExtraName[i] = specs[i].name;
        commandExtra[i].setVisible(visible);
        commandExtraLabel[i].setVisible(visible);
    }
    updateExtraLabels();
}

void FrankensteinAudioProcessorEditor::updateExtraLabels()
{
    const auto command = commandBox.getSelectedId() - 1;
    for (size_t i = 0; i < commandExtra.size(); ++i)
    {
        const auto v = static_cast<int>(commandExtra[i].getValue());
        juce::String value = juce::String(v);
        if (command == FrankensteinAudioProcessor::CmdRoll)
        {
            if (i == 0) value = (v > 0 ? "+" : "") + value + "% / hit";
            if (i == 1) value = (v > 0 ? "+" : "") + value + " st / hit";
            if (i == 2) value = v == 0 ? juce::String("full") : value + "%";
        }
        else if (command == FrankensteinAudioProcessor::CmdStretch)
        {
            static const char* sizes[] = { "default", "46 ms", "93 ms", "186 ms", "372 ms", "743 ms" };
            if (i == 0) value = sizes[juce::jlimit(0, 5, v)];
            if (i == 1) value = v == 0 ? juce::String("start") : value + "%";
            if (i == 2) value = v == 0 ? juce::String("off") : value + "%";
            if (i == 3) value = v == 0 ? juce::String("wide") : value + "%";
        }
        commandExtraLabel[i].setText(commandExtraName[i] + "   " + value, juce::dontSendNotification);
    }
}

void FrankensteinAudioProcessorEditor::refreshCommandPanel()
{
    const auto cell = processor.getCell(processor.getCurrentPattern(), grid.getSelectedTrack(), grid.getSelectedLine());
    updatingFromModel = true;
    commandBox.setSelectedId(cell.command.command + 1, juce::dontSendNotification);
    commandValueX.setValue(cell.command.valueX, juce::dontSendNotification);
    commandValueY.setValue(cell.command.valueY, juce::dontSendNotification);
    configureExtraControls(cell.command.command, true);
    commandExtra[0].setValue(cell.command.extra1, juce::dontSendNotification);
    commandExtra[1].setValue(cell.command.extra2, juce::dontSendNotification);
    commandExtra[2].setValue(cell.command.extra3, juce::dontSendNotification);
    commandExtra[3].setValue(cell.command.extra4, juce::dontSendNotification);
    updateExtraLabels();
    updatingFromModel = false;
    commitCommand();
}

void FrankensteinAudioProcessorEditor::commitSampleSettings()
{
    refreshSampleEditLabels();
    const auto track = juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, selectedTrackBox.getSelectedId() - 1);
    if (processor.isSampleMemoEnabled())
        processor.saveSampleMemoForClip(processor.getCurrentPattern());
    sliceBox.setSelectedId(processor.getSliceCount(track), juce::dontSendNotification);
    waveform.repaint(); grid.repaint();
}

void FrankensteinAudioProcessorEditor::refreshSampleEditLabels()
{
    const auto track = juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, selectedTrackBox.getSelectedId() - 1);
    const auto sample = processor.getSampleView(track);
    const auto& settings = sample.settings;
    const auto frames = sample.buffer != nullptr ? sample.buffer->getNumSamples() : 0;
    const auto endFrame = settings.endFrame > 0 ? settings.endFrame : frames;
    updatingFromModel = true;
    if (frames > 0)
    {
        trimStartSlider.setValue(static_cast<double>(settings.startFrame) / static_cast<double>(frames), juce::dontSendNotification);
        trimEndSlider.setValue(static_cast<double>(endFrame) / static_cast<double>(frames), juce::dontSendNotification);
        const auto region = static_cast<double>(juce::jmax(1, endFrame - settings.startFrame));
        fadeInSlider.setValue(static_cast<double>(settings.fadeInFrames) / region, juce::dontSendNotification);
        fadeOutSlider.setValue(static_cast<double>(settings.fadeOutFrames) / region, juce::dontSendNotification);
    }
    gainSlider.setValue(settings.gain, juce::dontSendNotification);
    tuneSemiSlider.setValue(settings.tuneSemitones, juce::dontSendNotification);
    tuneCentsSlider.setValue(settings.tuneCents, juce::dontSendNotification);
    loopButton.setToggleState(settings.loopSlices, juce::dontSendNotification);
    timeModeBox.setSelectedId(settings.timeMode + 1, juce::dontSendNotification);
    stretchAlgoBox.setSelectedId(settings.stretchAlgo + 1, juce::dontSendNotification);
    fitLinesSlider.setValue(settings.fitLines, juce::dontSendNotification);
    sampleBpmSlider.setValue(settings.sampleBpm, juce::dontSendNotification);
    normalizeButton.setToggleState(settings.normalize, juce::dontSendNotification);
    reverseSampleButton.setToggleState(settings.reverse, juce::dontSendNotification);
    const int activeClip = processor.getCurrentPattern();
    const int activeTrk = grid.getSelectedTrack();
    const bool isMidiTrk = processor.isTrackMidi(activeClip, activeTrk);
    clipTypeBox.setSelectedId(processor.getPatternClipType(activeClip) == FrankensteinAudioProcessor::ClipType::midi ? 2 : 1,
                              juce::dontSendNotification);
    trackTypeBox.setSelectedId(isMidiTrk ? 2 : 1, juce::dontSendNotification);
    midiChBox.setSelectedId(processor.getTrackMidiChannel(activeTrk), juce::dontSendNotification);
    audioInBox.setSelectedId(processor.getTrackAudioInputChannel(activeTrk) + 1, juce::dontSendNotification);
    stretchAlgoBox.setEnabled(!isMidiTrk);
    midiChBox.setEnabled(isMidiTrk);
    audioInBox.setEnabled(isMidiTrk);
    midiSendButton.setEnabled(isMidiTrk);
    midiRecvButton.setEnabled(isMidiTrk);
    midiSendButton.setToggleState(processor.getTrackMidiSend(activeTrk), juce::dontSendNotification);
    midiRecvButton.setToggleState(processor.getTrackMidiRecv(activeTrk), juce::dontSendNotification);
    refreshMidiTargetList();

    const int mAtk = processor.getTrackMidiAttack(activeTrk);
    const int mDec = processor.getTrackMidiDecay(activeTrk);
    const int mSus = processor.getTrackMidiSustain(activeTrk);
    const int mRel = processor.getTrackMidiRelease(activeTrk);
    const int mVel = processor.getTrackMidiVelocity(activeTrk);
    const int mOct = processor.getTrackMidiOctave(activeTrk);
    midiAttackSlider.setValue(mAtk, juce::dontSendNotification);
    midiDecaySlider.setValue(mDec, juce::dontSendNotification);
    midiSustainSlider.setValue(mSus, juce::dontSendNotification);
    midiReleaseSlider.setValue(mRel, juce::dontSendNotification);
    midiVelocitySlider.setValue(mVel, juce::dontSendNotification);
    midiOctaveSlider.setValue(mOct, juce::dontSendNotification);

    trimStartSlider.setVisible(!isMidiTrk);
    trimEndSlider.setVisible(!isMidiTrk);
    fadeInSlider.setVisible(!isMidiTrk);
    fadeOutSlider.setVisible(!isMidiTrk);
    gainSlider.setVisible(!isMidiTrk);
    tuneSemiSlider.setVisible(!isMidiTrk);
    tuneCentsSlider.setVisible(!isMidiTrk);
    clearTrimButton.setVisible(!isMidiTrk);
    normalizeButton.setVisible(!isMidiTrk);
    reverseSampleButton.setVisible(!isMidiTrk);
    loopButton.setVisible(!isMidiTrk);

    midiAttackSlider.setVisible(isMidiTrk);
    midiDecaySlider.setVisible(isMidiTrk);
    midiSustainSlider.setVisible(isMidiTrk);
    midiReleaseSlider.setVisible(isMidiTrk);
    midiVelocitySlider.setVisible(isMidiTrk);
    midiOctaveSlider.setVisible(isMidiTrk);

    updatingFromModel = false;
    if (isMidiTrk)
    {
        editSectionLabel.setText("MIDI EDIT  -  OCTAVE, VELOCITY & ADSR (CC 73 / 75 / 79 / 72)", juce::dontSendNotification);
        trimStartLabel.setText("ATTACK  " + juce::String(mAtk), juce::dontSendNotification);
        trimEndLabel.setText("DECAY  " + juce::String(mDec), juce::dontSendNotification);
        fadeInLabel.setText("SUSTAIN  " + juce::String(mSus), juce::dontSendNotification);
        fadeOutLabel.setText("RELEASE  " + juce::String(mRel), juce::dontSendNotification);
        gainLabel.setText("VELOCITY  " + juce::String(mVel) + "%", juce::dontSendNotification);
        tuneLabel.setText("OCTAVE  " + juce::String(mOct >= 0 ? "+" : "") + juce::String(mOct), juce::dontSendNotification);
    }
    else
    {
        editSectionLabel.setText("SAMPLE EDIT  -  DRAG ORANGE HANDLES TO TRIM, GREEN LINES TO SLICE", juce::dontSendNotification);
        trimStartLabel.setText("TRIM IN  " + formatSeconds(settings.startFrame, sample.sampleRate), juce::dontSendNotification);
        trimEndLabel.setText("TRIM OUT  " + formatSeconds(endFrame, sample.sampleRate), juce::dontSendNotification);
        fadeInLabel.setText("FADE IN  " + formatSeconds(juce::roundToInt(settings.fadeInFrames), sample.sampleRate), juce::dontSendNotification);
        fadeOutLabel.setText("FADE OUT  " + formatSeconds(juce::roundToInt(settings.fadeOutFrames), sample.sampleRate), juce::dontSendNotification);
        gainLabel.setText("GAIN  " + juce::String(settings.gain, 2) + " x", juce::dontSendNotification);
        tuneLabel.setText("TUNE  " + juce::String(settings.tuneSemitones) + " st  " + juce::String(settings.tuneCents) + " c", juce::dontSendNotification);
    }
}

void FrankensteinAudioProcessorEditor::timerCallback()
{
    refreshTrackPlaybackButtons();
    for (int track = 0; track < FrankensteinAudioProcessor::channelCount; ++track)
    {
        const float peak = processor.consumeTrackPeak(track);
        trackFaderLnfs[static_cast<size_t>(track)].setCapColour(trackColour(track));
        trackMeters[static_cast<size_t>(track)].setLevel(peak);
    }
    refreshClipIterations();
    const auto selected = juce::jlimit(0, FrankensteinAudioProcessor::patternCount - 1, patternBox.getSelectedId() - 1);
    const auto playing = processor.getPlayingPattern();
    const auto marker = playing != selected ? playing : -1;
    if (marker != shownPlayingClip)
    {
        shownPlayingClip = marker;
        for (int pattern = 0; pattern < FrankensteinAudioProcessor::patternCount; ++pattern)
        {
            const auto number = juce::String(pattern + 1).paddedLeft('0', 2);
            clipButtons[static_cast<size_t>(pattern)].setButtonText(pattern == marker ? "> " + number : number);
        }
    }
}

void FrankensteinAudioProcessorEditor::refreshMidiTargetList(bool force)
{
    if (!processor.onQueryMidiTargets)
    {
        midiTargetBox.setEnabled(false);
        midiTargetRefreshBtn.setEnabled(false);
        return;
    }

    const auto targets = processor.onQueryMidiTargets();
    const int curTarget = processor.getTrackMidiTargetLane(grid.getSelectedTrack());

    bool listChanged = (targets.size() != midiTargetLaneIds.size());
    if (!listChanged)
    {
        for (size_t i = 0; i < targets.size(); ++i)
        {
            if (targets[i].laneIndex != midiTargetLaneIds[i]
                || targets[i].label != midiTargetBox.getItemText(static_cast<int>(i) + 1))
            {
                listChanged = true;
                break;
            }
        }
    }

    int wantedId = 1;
    for (size_t i = 0; i < targets.size(); ++i)
        if (targets[i].laneIndex == curTarget)
            wantedId = static_cast<int>(i) + 2;

    if (force || listChanged)
    {
        const bool prev = updatingFromModel;
        updatingFromModel = true;
        midiTargetLaneIds.clear();
        midiTargetBox.clear(juce::dontSendNotification);
        midiTargetBox.addItem("Off", 1);
        for (size_t i = 0; i < targets.size(); ++i)
        {
            midiTargetLaneIds.push_back(targets[i].laneIndex);
            midiTargetBox.addItem(targets[i].label, static_cast<int>(i) + 2);
        }
        midiTargetBox.setSelectedId(wantedId, juce::dontSendNotification);
        updatingFromModel = prev;
    }
    else if (midiTargetBox.getSelectedId() != wantedId)
    {
        const bool prev = updatingFromModel;
        updatingFromModel = true;
        midiTargetBox.setSelectedId(wantedId, juce::dontSendNotification);
        updatingFromModel = prev;
    }

    midiTargetBox.setEnabled(true);
    midiTargetRefreshBtn.setEnabled(true);
}

void FrankensteinAudioProcessorEditor::refreshClipButtons()
{
    const auto selectedPattern = juce::jlimit(0, FrankensteinAudioProcessor::patternCount - 1, patternBox.getSelectedId() - 1);
    for (int pattern = 0; pattern < FrankensteinAudioProcessor::patternCount; ++pattern)
        clipButtons[static_cast<size_t>(pattern)].setToggleState(pattern == selectedPattern, juce::dontSendNotification);
    muteMemoButton.setToggleState(processor.isMuteMemoEnabled(), juce::dontSendNotification);
    sampleMemoButton.setToggleState(processor.isSampleMemoEnabled(), juce::dontSendNotification);
    refreshClipIterations();
    refreshTrackPlaybackButtons();
}

void FrankensteinAudioProcessorEditor::refreshClipIterations()
{
    const int selectedClip = juce::jlimit(0, FrankensteinAudioProcessor::patternCount - 1, patternBox.getSelectedId() - 1);
    const int editIter = processor.getActiveEditIteration();
    const int playIter = processor.getPlayingIteration();
    const int playClip = processor.getPlayingPattern();

    std::uint64_t customMask = 0;
    for (int clip = 0; clip < FrankensteinAudioProcessor::patternCount; ++clip)
        for (int iter = 0; iter < FrankensteinAudioProcessor::iterationCount; ++iter)
            if (processor.isClipIterationCustom(clip, iter))
                customMask |= (std::uint64_t { 1 } << (clip * FrankensteinAudioProcessor::iterationCount + iter));

    const bool stateUnchanged = (lastIterClip == selectedClip && lastIterEdit == editIter
                                 && lastPlayingIter == playIter && lastPlayingClip == playClip
                                 && lastIterCustomMask == customMask && lastIterTheme == accent.getARGB());
    if (stateUnchanged)
        return;

    lastIterClip = selectedClip;
    lastIterEdit = editIter;
    lastPlayingIter = playIter;
    lastPlayingClip = playClip;
    lastIterCustomMask = customMask;
    lastIterTheme = accent.getARGB();

    for (int clip = 0; clip < FrankensteinAudioProcessor::patternCount; ++clip)
    {
        for (int iter = 0; iter < FrankensteinAudioProcessor::iterationCount; ++iter)
        {
            auto& sq = clipIterButtons[static_cast<size_t>(clip)][static_cast<size_t>(iter)];
            const bool custom = (customMask & (std::uint64_t { 1 } << (clip * FrankensteinAudioProcessor::iterationCount + iter))) != 0;
            const bool selected = (clip == selectedClip && editIter == iter);
            const bool isPlayingIter = (clip == playClip && playIter == iter);

            sq.setButtonText(juce::String(iter + 1));
            sq.setToggleState(selected || isPlayingIter, juce::dontSendNotification);
            if (isPlayingIter)
            {
                sq.setColour(juce::TextButton::buttonColourId, accent.brighter(0.45f));
                sq.setColour(juce::TextButton::buttonOnColourId, accent.brighter(0.45f));
                sq.setColour(juce::TextButton::textColourOffId, juce::Colours::black);
                sq.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
            }
            else
            {
                sq.setColour(juce::TextButton::buttonColourId, custom ? accent.darker(0.45f) : panel);
                sq.setColour(juce::TextButton::buttonOnColourId, custom ? accent : panelRaised.brighter(0.25f));
                sq.setColour(juce::TextButton::textColourOffId, custom ? textColour : dimText);
                sq.setColour(juce::TextButton::textColourOnId, custom ? juce::Colours::black : textColour);
            }
            sq.setTooltip("Cell " + juce::String(clip + 1).paddedLeft('0', 2)
                          + " iteration " + juce::String(iter + 1)
                          + (custom ? " (custom version - detached from main)" : " (follows main cell until edited)")
                          + " | Right-click to reset");
        }
    }
}

void FrankensteinAudioProcessorEditor::refreshTrackPlaybackButtons()
{
    for (int track = 0; track < FrankensteinAudioProcessor::channelCount; ++track)
    {
        const auto idx = static_cast<size_t>(track);
        const bool enabled = processor.isTrackPlaybackEnabled(track);
        const bool queued = processor.isTrackPlaybackQueued(track);

        trackPlayButtons[idx].setColour(juce::TextButton::buttonColourId,
                                        enabled ? accent.darker(0.45f)
                                                : (queued ? warnColour.darker(0.45f) : panelRaised));
        trackPlayButtons[idx].setColour(juce::TextButton::textColourOffId,
                                        enabled ? accent : (queued ? warnColour : dimText));

        trackStopButtons[idx].setColour(juce::TextButton::buttonColourId,
                                        !enabled && !queued ? commandColour.darker(0.45f) : panelRaised);
        trackStopButtons[idx].setColour(juce::TextButton::textColourOffId,
                                        !enabled && !queued ? commandColour : dimText);
    }
}

void FrankensteinAudioProcessorEditor::showClipIterationMenu(int clip, int iter)
{
    const bool custom = processor.isClipIterationCustom(clip, iter);

    juce::PopupMenu menu;
    menu.addItem(1, "Edit iteration " + juce::String(iter + 1));
    menu.addItem(2, "Edit main cell (" + juce::String(clip + 1).paddedLeft('0', 2) + ")");
    menu.addSeparator();
    menu.addItem(4, "PG-Infusion (4 Iterations)");
    menu.addItem(3, "Reset to follow main cell", custom);

    juce::Component::SafePointer<FrankensteinAudioProcessorEditor> safe(this);
    auto& target = clipIterButtons[static_cast<size_t>(clip)][static_cast<size_t>(iter)];
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target),
                       [safe, clip, iter](int result)
    {
        if (safe == nullptr || result == 0)
            return;

        if (result == 1)
        {
            safe->processor.setActiveEditIteration(iter);
            safe->patternBox.setSelectedId(clip + 1, juce::sendNotification);
        }
        else if (result == 2)
        {
            safe->processor.setActiveEditIteration(-1);
            safe->patternBox.setSelectedId(clip + 1, juce::sendNotification);
        }
        else if (result == 3)
        {
            safe->processor.resetClipIterationToMain(clip, iter);
        }
        else if (result == 4)
        {
            safe->processor.applyPgInfusionToPattern(clip);
        }

        safe->grid.repaint();
        safe->refreshClipButtons();
        safe->refreshCellSelection(safe->grid.getSelectedLine(), safe->grid.getSelectedTrack());
    });
}

void FrankensteinAudioProcessorEditor::setHighlightedEffectParam(int /*command*/, int fieldId)
{
    if (highlightedParamField == fieldId)
        return;
    highlightedParamField = fieldId;

    auto styleLabel = [](juce::Label& lbl, bool active)
    {
        lbl.setColour(juce::Label::textColourId, active ? accent : dimText);
    };
    styleLabel(commandValueXLabel, fieldId == 0);
    styleLabel(commandValueYLabel, fieldId == 1);
    for (size_t i = 0; i < commandExtraLabel.size(); ++i)
        styleLabel(commandExtraLabel[i], fieldId == static_cast<int>(i) + 2);
    repaint();
}

void FrankensteinAudioProcessorEditor::refreshCellSelection(int line, int track)
{
    line = juce::jlimit(0, processor.getPatternLength() - 1, line);
    track = juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, track);
    grid.setSelectedLine(line);
    selectedCellLabel.setText("LINE " + juce::String(line + 1).paddedLeft('0', 3) + "  /  TRACK " + juce::String(track + 1).paddedLeft('0', 2), juce::dontSendNotification);
    refreshCommandPanel();
}

void FrankensteinAudioProcessorEditor::refreshSampleControls()
{
    const auto track = juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, selectedTrackBox.getSelectedId() - 1);
    const auto sample = processor.getSampleView(track);
    sampleNameLabel.setText(sample.name.isNotEmpty() ? sample.name : "No sample loaded", juce::dontSendNotification);
    sampleNameLabel.setTooltip(processor.getSamplePath(track));
    chopButton.setEnabled(sample.buffer != nullptr);
    clearSampleButton.setEnabled(sample.buffer != nullptr);
    const auto hasSample = sample.buffer != nullptr;
    for (auto* control : { static_cast<juce::Component*>(&trimStartSlider), static_cast<juce::Component*>(&trimEndSlider),
                           static_cast<juce::Component*>(&fadeInSlider), static_cast<juce::Component*>(&fadeOutSlider),
                           static_cast<juce::Component*>(&gainSlider), static_cast<juce::Component*>(&tuneSemiSlider),
                           static_cast<juce::Component*>(&tuneCentsSlider), static_cast<juce::Component*>(&normalizeButton),
                           static_cast<juce::Component*>(&reverseSampleButton), static_cast<juce::Component*>(&clearTrimButton),
                           static_cast<juce::Component*>(&loopButton), static_cast<juce::Component*>(&timeModeBox),
                           static_cast<juce::Component*>(&fitLinesSlider), static_cast<juce::Component*>(&sampleBpmSlider),
                           static_cast<juce::Component*>(&fitAutoButton) })
        control->setEnabled(hasSample);
    updateTimeControls();
    waveform.setTrack(track); waveform.repaint(); grid.repaint();
    refreshSampleEditLabels();
}

LibraryListModel::LibraryListModel(FrankensteinAudioProcessor& processorToUse) : processor(processorToUse) {}
int LibraryListModel::getNumRows() { return processor.getLibraryEntries().size(); }
void LibraryListModel::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= getNumRows()) return;
    if (selected) { g.setColour(accent.withAlpha(0.18f)); g.fillRect(0, 0, width, height); }
    g.setColour(textColour); g.setFont(juce::Font(juce::FontOptions(11.0f)));
    g.drawText(processor.getLibraryEntries()[row], 6, 0, width - 12, height, juce::Justification::centredLeft, true);
}
void LibraryListModel::listBoxItemDoubleClicked(int row, const juce::MouseEvent&)
{
    if (row < 0 || row >= getNumRows()) return;
    if (onEntryDoubleClicked) onEntryDoubleClicked(processor.getLibraryEntries()[row]);
}

void FrankensteinAudioProcessorEditor::refreshLibraryList()
{
    const auto folder = processor.getLibraryFolder();
    libraryFolderButton.setButtonText(folder.isDirectory() ? folder.getFileName() : "LIB FOLDER");
    const auto entries = processor.getLibraryEntries();
    libraryLabel.setText(entries.isEmpty() ? "SAMPLE LIBRARY" : "SAMPLE LIBRARY  -  " + juce::String(entries.size()) + (entries.size() == 1 ? " file" : " files"), juce::dontSendNotification);
    libraryList.updateContent(); libraryList.repaint();
}

void FrankensteinAudioProcessorEditor::chooseLibraryFolder()
{
    libraryChooser = std::make_unique<juce::FileChooser>("Choose the sample library folder", processor.getLibraryFolder(), juce::String(), true);
    juce::Component::SafePointer<FrankensteinAudioProcessorEditor> safeThis(this);
    libraryChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safeThis](const juce::FileChooser& chooser)
    {
        if (safeThis == nullptr) return;
        const auto folder = chooser.getResult();
        if (!folder.isDirectory()) return;
        safeThis->processor.setLibraryFolder(folder, true);
        safeThis->refreshLibraryList();
    });
}

void FrankensteinAudioProcessorEditor::loadLibraryEntryNamed(const juce::String& name)
{
    const auto track = selectedTrackBox.getSelectedId() - 1;
    juce::String error;
    if (!processor.loadLibraryEntry(track, name, error))
    { juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Sample could not be loaded", error); return; }
    refreshSampleControls();
}

void FrankensteinAudioProcessorEditor::exportChops()
{
    const auto track = selectedTrackBox.getSelectedId() - 1;
    juce::String error;
    const auto result = processor.exportCurrentSample(track, error);
    if (result.isEmpty())
    { juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Chops were not saved", error); return; }
    const auto folder = result.upToFirstOccurrenceOf("|", false, false);
    const auto count = result.fromFirstOccurrenceOf("|", false, false);
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Chops saved", count + " chop files written to\n" + folder);
    refreshLibraryList();
}

void FrankensteinAudioProcessorEditor::choosePatternFolder()
{
    patternChooser = std::make_unique<juce::FileChooser>("Choose the folder for pattern files", processor.getPatternFolder(), juce::String(), true);
    juce::Component::SafePointer<FrankensteinAudioProcessorEditor> safeThis(this);
    patternChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safeThis](const juce::FileChooser& chooser)
    {
        if (safeThis == nullptr) return;
        const auto folder = chooser.getResult();
        if (!folder.isDirectory()) return;
        safeThis->processor.setPatternFolder(folder, true);
        safeThis->patternFolderButton.setTooltip("Pattern folder: " + folder.getFileName());
    });
}

void FrankensteinAudioProcessorEditor::savePattern()
{
    auto* window = new juce::AlertWindow("Save pattern", "Name for this pattern file:", juce::MessageBoxIconType::NoIcon);
    window->addTextEditor("name", "pattern", juce::String());
    window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<FrankensteinAudioProcessorEditor> safeThis(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safeThis, window](int result)
    {
        std::unique_ptr<juce::AlertWindow> owned(window);
        if (safeThis == nullptr || result == 0) return;
        const auto name = owned->getTextEditorContents("name");
        juce::String error;
        const auto written = safeThis->processor.savePatternToFile(name, error);
        if (written.isEmpty())
        { juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Pattern was not saved", error); return; }
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Pattern saved", written);
    }), true);
}

void FrankensteinAudioProcessorEditor::loadPattern()
{
    const auto folder = processor.getPatternFolder();
    if (!folder.isDirectory())
    { juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "No pattern folder", "Choose a folder for pattern files first."); return; }
    patternLoadChooser = std::make_unique<juce::FileChooser>("Load a pattern file", folder, "*.fpat");
    juce::Component::SafePointer<FrankensteinAudioProcessorEditor> safeThis(this);
    patternLoadChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safeThis](const juce::FileChooser& chooser)
    {
        if (safeThis == nullptr) return;
        const auto file = chooser.getResult();
        if (!file.existsAsFile()) return;
        juce::String error;
        if (!safeThis->processor.loadPatternFromFile(file, error))
        { juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Pattern was not loaded", error); return; }
        safeThis->refreshEverythingFromProcessor();
    });
}

void FrankensteinAudioProcessorEditor::chooseSampleFile()
{
    const auto track = juce::jlimit(0, FrankensteinAudioProcessor::channelCount - 1, selectedTrackBox.getSelectedId() - 1);
    fileChooser = std::make_unique<juce::FileChooser>("Load sample into Track " + juce::String(track + 1), juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
    juce::Component::SafePointer<FrankensteinAudioProcessorEditor> safeThis(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safeThis, track](const juce::FileChooser& chooser)
    {
        if (safeThis == nullptr) return;
        const auto file = chooser.getResult();
        if (!file.existsAsFile()) return;
        juce::String error;
        if (!safeThis->processor.loadSample(track, file, error))
        { juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Sample could not be loaded", error); return; }
        safeThis->refreshSampleControls();
    });
}

void FrankensteinAudioProcessorEditor::showFooterMessage(const juce::String& text)
{
    footerLabel.setText(text, juce::dontSendNotification);
    const auto token = ++footerToken;
    juce::Component::SafePointer<FrankensteinAudioProcessorEditor> safeThis(this);
    juce::Timer::callAfterDelay(3500, [safeThis, token]
    {
        if (safeThis != nullptr && safeThis->footerToken == token)
            safeThis->footerLabel.setText(safeThis->defaultFooter, juce::dontSendNotification);
    });
}

bool FrankensteinAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    const auto character = key.getTextCharacter();
    if (code == juce::KeyPress::escapeKey && grid.hasBlockSelection()) { grid.clearMarkSelection(); return true; }
    if (key.getModifiers().isShiftDown() && !key.getModifiers().isCommandDown() && !key.getModifiers().isCtrlDown())
    {
        if (code == juce::KeyPress::upKey)    { grid.extendMarkSelectionBy(-1, 0); return true; }
        if (code == juce::KeyPress::downKey)  { grid.extendMarkSelectionBy(1, 0);  return true; }
        if (code == juce::KeyPress::leftKey)  { grid.extendMarkSelectionBy(0, -1); return true; }
        if (code == juce::KeyPress::rightKey) { grid.extendMarkSelectionBy(0, 1);  return true; }
    }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) return grid.deleteSelectedCell();
    if ((key.getModifiers().isCtrlDown() || key.getModifiers().isCommandDown()) && !key.getModifiers().isAltDown())
    {
        if (code == 'C' || code == 'c') return grid.copySelectedCell();
        if (code == 'V' || code == 'v') return grid.pasteToSelectedCell();
        if (code == 'Z' || code == 'z') return performUndo(key.getModifiers().isShiftDown());
        if (code == 'Y' || code == 'y') return performUndo(true);
    }
    const auto plainKey = !key.getModifiers().isCtrlDown() && !key.getModifiers().isCommandDown() && !key.getModifiers().isAltDown();
    if (plainKey && ((character >= '1' && character <= '9') || juce::CharacterFunctions::isLetter(character)))
    {
        const auto command = effectCommandForKey(static_cast<int>(character));
        if (command < 0) return false;
        if (grid.effectKeyRepeat(command)) return true;
        commandBox.setSelectedId(command + 1, juce::sendNotification);
        commitCommand();
        grid.applyCommandToSelectedLine();
        return true;
    }
    if (code == juce::KeyPress::returnKey) { grid.applyCommandToSelectedLine(); return true; }
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
    {
        const auto direction = code == juce::KeyPress::upKey ? 1 : -1;
        const auto commandCount = static_cast<int>(FrankensteinAudioProcessor::numCommands);
        const auto next = juce::jlimit(1, commandCount, commandBox.getSelectedId() + direction);
        commandBox.setSelectedId(next, juce::sendNotification);
        commitCommand();
        return true;
    }
    return false;
}
bool FrankensteinAudioProcessorEditor::keyStateChanged(bool) { if (heldEffectKey() == 0) grid.resetEffectEdit(); return false; }

void FrankensteinAudioProcessorEditor::styleSlider(juce::Slider& slider, const juce::String& suffix)
{
    accentFaderLnf.setUseAccentColour(true);
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setColour(juce::Slider::trackColourId, accent);
    slider.setColour(juce::Slider::thumbColourId, accent);
    slider.setColour(juce::Slider::backgroundColourId, panelRaised);
    slider.setColour(juce::Slider::textBoxTextColourId, textColour);
    slider.setTextValueSuffix(suffix);
    slider.setLookAndFeel(&accentFaderLnf);
    styledFaderSliders.push_back(&slider);
}
void FrankensteinAudioProcessorEditor::styleCombo(juce::ComboBox& combo)
{
    combo.setColour(juce::ComboBox::backgroundColourId, panelRaised);
    combo.setColour(juce::ComboBox::textColourId, textColour);
    combo.setColour(juce::ComboBox::outlineColourId, lineColour);
    combo.setColour(juce::ComboBox::arrowColourId, accent);
    combo.setColour(juce::PopupMenu::backgroundColourId, panel);
    combo.setColour(juce::PopupMenu::textColourId, textColour);
    combo.setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.darker(0.65f));
}

void FrankensteinAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);
    const auto width = static_cast<float>(getWidth() - 28);
    const auto drawCard = [&](float y, float h)
    {
        const juce::Rectangle<float> r(14.0f, y, width, h);
        g.setColour(panel);
        g.fillRoundedRectangle(r, 6.0f);
        g.setColour(juce::Colours::white.withAlpha(0.04f));
        g.drawHorizontalLine(static_cast<int>(y + 1.0f), r.getX() + 6.0f, r.getRight() - 6.0f);
        g.setColour(lineColour.withAlpha(0.85f));
        g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
    };
    drawCard(10.0f,  48.0f);
    drawCard(62.0f,  52.0f);
    drawCard(118.0f, 52.0f);
    drawCard(178.0f, 56.0f);
    drawCard(240.0f, 34.0f);
    drawCard(282.0f, 100.0f);
    drawCard(390.0f, 158.0f);
    g.setColour(accent);
    g.fillRoundedRectangle(22.0f, 20.0f, 3.0f, 26.0f, 1.5f);
}

void FrankensteinAudioProcessorEditor::resized()
{
    const auto left = 22;
    themeBox.setBounds(getWidth() - 232, 10, 100, 24);
    fxButton.setBounds(getWidth() - 318, 10, 80, 24);
    scaleBox.setBounds(getWidth() - 396, 10, 72, 24);
    fxPanel.setBounds(14, 140, getWidth() - 28, juce::jmax(300, getHeight() - 150));
    const auto scopeX = juce::jmax(680, getWidth() - 486);
    scope.setBounds(scopeX, 288, juce::jmax(120, getWidth() - 230 - scopeX), 48);
    minimiseButton.setBounds(getWidth() - 46, 10, 32, 24);
    pinButton.setBounds(getWidth() - 126, 10, 74, 24);
    logoImage.setBounds(39, 13, 36, 36);
    subtitleLabel.setBounds(82, 24, 120, 14);
    runButton.setBounds(left, 78, 36, 28);
    hostSyncButton.setBounds(100, 74, 100, 30);
    const int syncGap = hostSyncButton.isVisible() ? 0 : 106;
    patternLabel.setBounds(214 - syncGap, 64, 84, 12);
    patternBox.setBounds(214 - syncGap, 78, 84, 28);
    lengthLabel.setBounds(306 - syncGap, 64, 104, 12);
    lengthMinusButton.setBounds(306 - syncGap, 78, 22, 28);
    lengthBox.setBounds(330 - syncGap, 78, 56, 28);
    lengthPlusButton.setBounds(388 - syncGap, 78, 22, 28);
    tempoLabel.setBounds(420 - syncGap, 64, 150, 12);
    tempoSlider.setBounds(420 - syncGap, 80, 170, 24);
    masterLabel.setBounds(602 - syncGap, 64, 130, 12);
    masterSlider.setBounds(602 - syncGap, 80, 140, 24);
    noteLabel.setBounds(754 - syncGap, 64, 120, 12);
    noteInputBox.setBounds(754 - syncGap, 78, 104, 28);
    velocityLabel.setBounds(866 - syncGap, 64, 100, 12);
    velocitySlider.setBounds(866 - syncGap, 80, 92, 24);
    clearButton.setBounds(getWidth() - 62, 78, 36, 28);
    lineLcd.setBounds(getWidth() - 292, 67, 126, 56);
    trackLabel.setBounds(left, 122, 100, 12);
    selectedTrackBox.setBounds(left, 138, 96, 28);
    loadSampleButton.setBounds(126, 138, 36, 28);
    clearSampleButton.setBounds(168, 138, 36, 28);
    sampleNameLabel.setBounds(362, 138, 112, 28);
    sliceLabel.setBounds(482, 122, 100, 12);
    sliceBox.setBounds(482, 138, 92, 28);
    chopButton.setBounds(582, 138, 36, 28);
    waveform.setBounds(716, 126, juce::jmax(140, getWidth() - 738), 42);
    const auto viewportX = 20;
    const auto viewportWidth = getWidth() - 40;
    const auto lineNumberWidth = 54;
    const auto trackWidth = (viewportWidth - lineNumberWidth) / FrankensteinAudioProcessor::channelCount;
    for (int track = 0; track < FrankensteinAudioProcessor::channelCount; ++track)
    {
        const auto index = static_cast<size_t>(track);
        const auto x = viewportX + lineNumberWidth + track * trackWidth;
        trackLabels[index].setBounds(x + 4, 190, juce::jmax(34, trackWidth - 48), 13);
        trackPlayButtons[index].setBounds(x + trackWidth - 42, 188, 19, 16);
        trackStopButtons[index].setBounds(x + trackWidth - 22, 188, 19, 16);
        trackMutes[index].setBounds(x + 3, 206, 26, 25);
        trackSolos[index].setBounds(x + 29, 206, 26, 25);
        const int faderW = juce::jmax(30, trackWidth - 63);
        trackGains[index].setBounds(x + 57, 204, faderW, 17);
        trackMeters[index].setBounds(x + 57, 223, faderW, 8);
    }
    clipLabel.setBounds(left, 246, 124, 14);
    muteMemoButton.setBounds(left, 266, 42, 16);
    sampleMemoButton.setBounds(left + 46, 266, 42, 16);
    const int cellectionW = 166;
    const int cellectionX = juce::jmax(left + 430, scopeX - cellectionW - 10);
    cellectionButton.setBounds(cellectionX, 288, cellectionW, 21);
    cellectionModeBox.setBounds(cellectionX, 312, cellectionW, 24);
    const auto clipStartX = 140;
    const auto clipGap = 3;
    const auto clipWidth = juce::jmax(34, (getWidth() - clipStartX - 28 - (FrankensteinAudioProcessor::patternCount - 1) * clipGap) / FrankensteinAudioProcessor::patternCount);
    for (int pattern = 0; pattern < FrankensteinAudioProcessor::patternCount; ++pattern)
    {
        const int cx = clipStartX + pattern * (clipWidth + clipGap);
        clipButtons[static_cast<size_t>(pattern)].setBounds(cx, 246, clipWidth, 24);

        const int sqGap = 1;
        const int sqW = juce::jmax(6, (clipWidth - sqGap * (FrankensteinAudioProcessor::iterationCount - 1))
                                      / FrankensteinAudioProcessor::iterationCount);
        for (int iter = 0; iter < FrankensteinAudioProcessor::iterationCount; ++iter)
        {
            clipIterButtons[static_cast<size_t>(pattern)][static_cast<size_t>(iter)]
                .setBounds(cx + iter * (sqW + sqGap), 272, sqW, 14);
        }
    }
    effectLabel.setBounds(left, 290, 92, 14);
    commandBox.setBounds(left, 306, 150, 26);
    commandValueXLabel.setBounds(left + 162, 290, 110, 14);
    commandValueX.setBounds(left + 162, 307, 130, 24);
    commandValueYLabel.setBounds(left + 304, 290, 110, 14);
    commandValueY.setBounds(left + 304, 307, 130, 24);
    selectedCellLabel.setBounds(left + 448, 304, 200, 24);
    writeCommandButton.setBounds(getWidth() - 110, 292, 36, 26);
    updateCommandButton.setBounds(getWidth() - 68, 292, 36, 26);
    hotkeyLabel.setVisible(false);
    const auto extraX = left + 430;
    const auto extraWidth = juce::jmax(90, (getWidth() - extraX - 230) / 4 - 8);
    for (size_t i = 0; i < commandExtra.size(); ++i)
    {
        const auto x = extraX + static_cast<int>(i) * (extraWidth + 8);
        commandExtraLabel[i].setBounds(x, 340, extraWidth, 14);
        commandExtra[i].setBounds(x, 356, extraWidth, 24);
    }
    copyLabel.setBounds(left, 362, 110, 14);
    copyFromBox.setBounds(left + 116, 358, 70, 24);
    copyToBox.setBounds(left + 194, 358, 70, 24);
    copyPatternButton.setBounds(left + 272, 357, 40, 26);
    manualButton.setBounds(getWidth() - 512, 10, 30, 24);
    undoButton.setBounds(getWidth() - 476, 10, 34, 24);
    redoButton.setBounds(getWidth() - 436, 10, 34, 24);
    clipModeLabel.setBounds(250, 10, 78, 24);
    clipModeBox.setBounds(330, 10, 176, 24);
    timeSigBox.setBounds(514, 10, 66, 24);

    //  Stretch algorithm selector: centred in the free gap between TIME SIG and UNDO.
    {
        constexpr int labelW = 56;
        constexpr int gapW = 6;
        constexpr int leftEdge = 514 + 66 + 14;
        const int available = (getWidth() - 526) - leftEdge;
        const int comboW = juce::jlimit(100, 190, available - labelW - gapW);
        const int total = labelW + gapW + comboW;
        const int x = leftEdge + (available - total) / 2;
        const bool showLabel = available >= total;
        stretchAlgoLabel.setBounds(x, 10, labelW, 24);
        stretchAlgoBox.setBounds(x + (showLabel ? labelW + gapW : 0), 10, comboW, 24);
        stretchAlgoLabel.setVisible(showLabel);
    }

    editSectionLabel.setBounds(26, 398, getWidth() - 56, 13);
    trimStartLabel.setBounds(26, 418, 170, 13);
    trimStartSlider.setBounds(26, 432, 190, 22);
    trimEndLabel.setBounds(226, 418, 170, 13);
    trimEndSlider.setBounds(226, 432, 190, 22);
    fadeInLabel.setBounds(426, 418, 170, 13);
    fadeInSlider.setBounds(426, 432, 190, 22);
    fadeOutLabel.setBounds(626, 418, 170, 13);
    fadeOutSlider.setBounds(626, 432, 190, 22);
    clearTrimButton.setBounds(834, 432, 36, 24);
    gainLabel.setBounds(26, 458, 130, 13);
    gainSlider.setBounds(26, 472, 180, 22);
    tuneLabel.setBounds(218, 458, 220, 13);
    tuneSemiSlider.setBounds(218, 472, 180, 22);
    tuneCentsSlider.setBounds(410, 472, 168, 22);
    midiAttackSlider.setBounds(26, 432, 190, 22);
    midiDecaySlider.setBounds(226, 432, 190, 22);
    midiSustainSlider.setBounds(426, 432, 190, 22);
    midiReleaseSlider.setBounds(626, 432, 190, 22);
    midiVelocitySlider.setBounds(26, 472, 180, 22);
    midiOctaveSlider.setBounds(218, 472, 360, 22);
    normalizeButton.setBounds(594, 470, 34, 24);
    reverseSampleButton.setBounds(634, 470, 34, 24);
    loopButton.setBounds(834, 470, 124, 24);
    const auto libX = 980;
    const auto libRight = getWidth() - 26;
    libraryLabel.setBounds(libX, 393, juce::jmax(120, libRight - libX), 13);
    libraryFolderButton.setBounds(libX, 408, 100, 24);
    libraryRefreshButton.setBounds(libX + 106, 408, 30, 24);
    saveChopsButton.setBounds(libX + 142, 408, 30, 24);
    libraryList.setBounds(libX, 436, juce::jmax(140, libRight - libX), 62);
    const auto rowLabelY = 502;
    const auto rowY = 516;
    timeModeLabel.setBounds(26, rowLabelY, 120, 12);
    timeModeBox.setBounds(26, rowY, 228, 26);
    fitLinesLabel.setBounds(268, rowLabelY, 150, 12);
    fitLinesSlider.setBounds(268, rowY, 140, 26);
    sampleBpmLabel.setBounds(422, rowLabelY, 130, 12);
    sampleBpmSlider.setBounds(422, rowY, 118, 26);
    fitAutoButton.setBounds(548, rowY, 36, 26);
    patternFolderButton.setBounds(640, rowY, 36, 26);
    savePatternButton.setBounds(682, rowY, 36, 26);
    loadPatternButton.setBounds(724, rowY, 36, 26);
    clipTypeLabel.setBounds(996, rowLabelY, 64, 12);
    clipTypeBox.setBounds(996, rowY, 64, 26);
    trackTypeLabel.setBounds(1064, rowLabelY, 64, 12);
    trackTypeBox.setBounds(1064, rowY, 64, 26);
    midiChLabel.setBounds(1132, rowLabelY, 48, 12);
    midiChBox.setBounds(1132, rowY, 48, 26);
    audioInLabel.setBounds(1184, rowLabelY, 70, 12);
    audioInBox.setBounds(1184, rowY, 70, 26);
    midiSendRecvLabel.setBounds(1258, rowLabelY, 100, 12);
    midiSendButton.setBounds(1258, rowY, 36, 26);
    midiRecvButton.setBounds(1298, rowY, 36, 26);
    midiTargetLabel.setBounds(1364, rowLabelY, 170, 12);
    const int targetW = juce::jmax(100, juce::jmin(180, getWidth() - 1420));
    midiTargetBox.setBounds(1364, rowY, targetW, 26);
    midiTargetRefreshBtn.setBounds(1364 + targetW + 4, rowY, 26, 26);
    const auto gridTop = 556;
    trackerViewport.setBounds(viewportX, gridTop, viewportWidth, juce::jmax(220, getHeight() - gridTop - 32));
    grid.setSize(viewportWidth, 31 + FrankensteinAudioProcessor::lineCount * 24);
    footerLabel.setBounds(left, getHeight() - 24, getWidth() - 44, 18);
}


void FrankensteinAudioProcessorEditor::showManual()
{
    auto* viewer = new juce::TextEditor();
    viewer->setMultiLine(true);
    viewer->setReadOnly(true);
    viewer->setScrollbarsShown(true);
    viewer->setCaretVisible(false);
    viewer->setPopupMenuEnabled(true);
    viewer->setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 12.5f, juce::Font::plain)));
    viewer->setColour(juce::TextEditor::backgroundColourId, panel);
    viewer->setColour(juce::TextEditor::textColourId, textColour);
    viewer->setColour(juce::TextEditor::outlineColourId, lineColour);
    viewer->setColour(juce::TextEditor::highlightColourId, accent.withAlpha(0.35f));
    viewer->setBorder(juce::BorderSize<int>(10));

    viewer->setText(
        "FKStracker (VST3 & Standalone) - User Manual\n"
        "=============================================\n\n"
        "1. TRANSPORT & HEADER\n"
        "  RUN / Host Sync     Starts/stops playback or syncs to the DAW/Studio playhead.\n"
        "  CELL CHANGE         Free (immediate) or quantized switching between cells.\n"
        "  TIME SIG / STRETCH  Choose time signature and master time-stretch algorithm (Warper default, Paulstretch, WSOLA, Signalsmith, Paulstretch+, Granular, ESOLA).\n"
        "  PATTERN / LINES     Select pattern 01-16 and pattern length (1-128 lines; type or use -/+).\n"
        "  TEMPO / MASTER      Project BPM and master output gain.\n"
        "  UNDO / REDO         15-step undo/redo (Ctrl+Z / Ctrl+Y).\n"
        "  ?                   Opens this FKStracker Manual.\n"
        "  TRACK FX            Opens the per-track EQ, 4-band compressor, and 6 effects.\n"
        "  Theme / ON TOP      Switch colour theme, keep window on top, or minimise.\n\n"
        "2. PATTERN GRID & QUICK EDITING\n"
        "  Click               Highlight a line/cell.\n"
        "  Double-Click        Write or clear a note on the selected cell.\n"
        "  Enter               Write note at cursor using Note Input & Velocity.\n"
        "  Drag Note           Move note to another line/track (Ctrl+Drag: copy).\n"
        "  Ctrl+C / Ctrl+V     Copy / paste selected cell or pattern data.\n"
        "  Del                 Delete note on selected cell.\n"
        "  Right-Click         Clear cell.\n"
        "  Wheel               Scroll vertically.\n"
        "  Shift + Wheel       Transpose note.\n"
        "  Ctrl + Wheel        Change slice index.\n"
        "  Hold Key + Wheel    Quick-edit cell effect value (middle-click = next param):\n"
        "                        1 or X : Extend      2 : Vibrato     3 : Arpeggio\n"
        "                        4 : Roll             5 : Delay       6 : Cut\n"
        "                        7 : Stretch          8 : Retrigger   9 : Reverse\n"
        "                        U : Slide Up         N : Slide Down  T : Tremolo\n"
        "                        A : Volume Slide     P : Pan         O : Offset\n"
        "                        W : Window           L : Level\n\n"
        "3. CELLS & ITERATIONS\n"
        "  Cell Pads 01-16     Switch active cell. Each cell has 4 iteration tabs (1-4).\n"
        "  Cycle Mode          Choose M->1->2->3->4 or alternating cycle modes.\n"
        "  MMO / SMO           Mute/Solo helpers for the active track.\n"
        "  Copy Pattern        Copy pattern data from source slot to destination slot.\n\n"
        "4. SAMPLE EDIT & LIBRARY\n"
        "  Load / Clear        Load WAV, AIFF, FLAC, or OGG sample into the active track.\n"
        "  Trim / Fade         Drag orange handles on the waveform or use sliders.\n"
        "  Slice Count         Slice evenly into 1..64 slices; drag green slice lines.\n"
        "  Gain / Tune         Adjust clip gain, semitones, and cents.\n"
        "  Normalize / Rev     One-click normalize, reverse, and reset trim/fades.\n"
        "  LOOP SLICE          Sustains the slice instead of one-shot playback.\n"
        "  Time / Lines / BPM  Choose playback mode (Original speed, Keep tempo, etc.).\n"
        "  Auto BPM Icon       Auto-calculates lines or sample BPM to match project tempo.\n"
        "  Scan Icon           Rescan the selected sample library folder.\n"
        "  Save Chops Icon     Export the sample and each slice into the library folder.\n\n"
        "5. MIDI I/O & ROUTING\n"
        "  Cell Type / Trk     Switch between Sample and MIDI cell/track modes.\n"
        "  CH / AUDIO IN       MIDI channel and optional external audio input routing.\n"
        "  Send / Recv Icons   Toggle MIDI send/receive for the selected track.\n"
        "  SEND TO             Route tracker track MIDI output to another lane/plugin.\n\n"
        "6. TRACK FX (PER TRACK)\n"
        "  EQUALIZER           8-band parametric EQ + HPF/LPF with a subtle real-time\n"
        "                      1024-pt FFT spectrum visualizer drawn behind the grid.\n"
        "                      Drag points to adjust freq/gain; scroll wheel for Q;\n"
        "                      double-click a point to reset its gain to 0 dB.\n"
        "  4-BAND COMPRESSOR   Independent LOW, LOW MID, HIGH MID, HIGH bands with\n"
        "                      CROSSOVER 1-3 controls, per-band Bypass, Threshold,\n"
        "                      Ratio, Attack, Release, and Makeup gain.\n"
        "  EFFECTS (6)         Saturation, Echo (tempo-sync / ping-pong), Reverb,\n"
        "                      Delay, Chorus, and Phaser.\n"
        "  Output Controls     OWN OUTPUT (separate bus), STEREO/MONO, SOLO, TEST TONE,\n"
        "                      Pan, and Stereo Width.\n\n"
        "7. TIPS\n"
        "  - Use Shift+Wheel for fast octave/melody edits directly in the tracker grid.\n"
        "  - Press TRACK FX on any track for its own isolated EQ, spectrum, and FX chain.\n"
        "  - In FKSstudio, switching between Arranger, Sequences, and Tracker shares\n"
        "    the same patterns, cells, iterations, and Track FX state live.\n",
        false);
    viewer->setSize(720, 560);

    juce::DialogWindow::LaunchOptions opts;
    opts.content.setOwned(viewer);
    opts.dialogTitle = "FKStracker Manual";
    opts.dialogBackgroundColour = background;
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = true;
    opts.componentToCentreAround = this;
    opts.launchAsync();
}

bool FrankensteinAudioProcessorEditor::performUndo(bool redo)
{
    int pattern = 0;
    const auto done = redo ? processor.redo(pattern) : processor.undo(pattern);
    if (!done) { showFooterMessage(redo ? "NOTHING TO REDO" : "NOTHING TO UNDO"); return true; }
    if (patternBox.getSelectedId() != pattern + 1) patternBox.setSelectedId(pattern + 1, juce::sendNotificationSync);
    grid.repaint();
    refreshClipButtons();
    refreshCellSelection(grid.getSelectedLine(), grid.getSelectedTrack());
    showFooterMessage(redo ? "REDO" : "UNDO");
    return true;
}

namespace
{
    constexpr int kDigitSegments[10] { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
    void drawSevenSegment(juce::Graphics& g, juce::Rectangle<float> area, int mask, juce::Colour on, juce::Colour off)
    {
        const auto thickness = juce::jmax(2.5f, area.getWidth() * 0.18f);
        const auto half = thickness * 0.5f;
        const auto segment = [&](float cx, float cy, bool horizontal, float length, bool lit)
        {
            const auto l = length * 0.5f;
            juce::Path p;
            if (horizontal)
            { p.startNewSubPath(cx - l, cy); p.lineTo(cx - l + half, cy - half); p.lineTo(cx + l - half, cy - half); p.lineTo(cx + l, cy); p.lineTo(cx + l - half, cy + half); p.lineTo(cx - l + half, cy + half); }
            else
            { p.startNewSubPath(cx, cy - l); p.lineTo(cx + half, cy - l + half); p.lineTo(cx + half, cy + l - half); p.lineTo(cx, cy + l); p.lineTo(cx - half, cy + l - half); p.lineTo(cx - half, cy - l + half); }
            p.closeSubPath();
            g.setColour(lit ? on : off);
            g.fillPath(p);
        };
        const auto x0 = area.getX() + half, x1 = area.getRight() - half;
        const auto y0 = area.getY() + half, y1 = area.getBottom() - half;
        const auto ym = area.getCentreY(), cx = area.getCentreX();
        const auto horizontalLength = (x1 - x0) - 1.5f;
        const auto verticalLength = (ym - y0) - 1.5f;
        segment(cx, y0, true, horizontalLength, (mask & 1) != 0);
        segment(x1, (y0 + ym) * 0.5f, false, verticalLength, (mask & 2) != 0);
        segment(x1, (ym + y1) * 0.5f, false, verticalLength, (mask & 4) != 0);
        segment(cx, y1, true, horizontalLength, (mask & 8) != 0);
        segment(x0, (ym + y1) * 0.5f, false, verticalLength, (mask & 16) != 0);
        segment(x0, (y0 + ym) * 0.5f, false, verticalLength, (mask & 32) != 0);
        segment(cx, ym, true, horizontalLength, (mask & 64) != 0);
    }
}

PlayLineLcd::PlayLineLcd(FrankensteinAudioProcessor& processorToUse) : processor(processorToUse) { setInterceptsMouseClicks(false, false); startTimerHz(30); }
void PlayLineLcd::timerCallback()
{
    const auto line = processor.getPlayingLine();
    const auto length = processor.getPatternLength();
    if (line != shownLine || length != shownLength) { shownLine = line; shownLength = length; repaint(); }
}
void PlayLineLcd::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(background); g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(lineColour); g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(dimText);
    g.drawText("LINE", 9, 4, 50, 11, juce::Justification::centredLeft, false);
    g.drawText("OF " + juce::String(shownLength).paddedLeft('0', 3), getWidth() - 59, 4, 50, 11, juce::Justification::centredRight, false);
    const auto stopped = shownLine < 0;
    const auto value = juce::jlimit(0, 999, shownLine + 1);
    const int digits[3] { value / 100 % 10, value / 10 % 10, value % 10 };
    const auto on = accent;
    const auto off = accent.withAlpha(0.09f);
    constexpr float gap = 8.0f;
    const auto area = juce::Rectangle<float>(10.0f, 19.0f, bounds.getWidth() - 20.0f, bounds.getHeight() - 26.0f);
    const auto digitWidth = (area.getWidth() - gap * 2.0f) / 3.0f;
    for (int i = 0; i < 3; ++i)
    {
        const auto cell = juce::Rectangle<float>(area.getX() + static_cast<float>(i) * (digitWidth + gap), area.getY(), digitWidth, area.getHeight());
        drawSevenSegment(g, cell, stopped ? 0x40 : kDigitSegments[digits[i]], on, off);
    }
}
