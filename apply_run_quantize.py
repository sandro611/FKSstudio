#!/usr/bin/env python3
"""Apply RUN quantize to FKSstudio current sources. From repository root: python apply_run_quantize.py"""
from pathlib import Path

root = Path.cwd()
changes = {}

def edit(path, rules):
    p = root / path
    src = p.read_text(encoding='utf-8')
    out = src
    for old, new in rules:
        n = out.count(old)
        if n != 1:
            raise RuntimeError(f'{path}: expected one anchor, got {n}: {old[:100]!r}. No files were written.')
        out = out.replace(old, new, 1)
    changes[p] = out

edit('Source/Processor.h', [
    ('        std::atomic<float>* run = nullptr;',
     '        std::atomic<float>* run = nullptr;\n        std::atomic<float>* runQuantize = nullptr;'),
    ('    double internalPpq = 0.0;\n',
     '    double internalPpq = 0.0;\n    bool previousRun = false; // Audio-thread state: detect RUN off-to-on\n'),
])

edit('Source/Processor.cpp', [
    ('    layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { "run", 1 }, "Run", false));',
     '    layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { "run", 1 }, "Run", false));\n'
     '    layout.push_back(std::make_unique<AudioParameterBool>(ParameterID { "runQuantize", 1 }, "RUN quantize (restart on 001)", true));'),
    ('    cache.run = parameters.getRawParameterValue("run");',
     '    cache.run = parameters.getRawParameterValue("run");\n    cache.runQuantize = parameters.getRawParameterValue("runQuantize");'),
    ('    internalPpq = 0.0;\n    lastAbsoluteLine = -1;',
     '    internalPpq = 0.0;\n    previousRun = false;\n    lastAbsoluteLine = -1;'),
    ('    const auto isRunning = parameterPointers.run->load() > 0.5f;',
     '    const auto isRunning = parameterPointers.run->load() > 0.5f;\n'
     '    const auto quantizeRun = parameterPointers.runQuantize->load() > 0.5f;'),
    ('    const auto hostSync = parameterPointers.hostSync->load() > 0.5f && wrapperType != wrapperType_Standalone;',
     '    const auto hostSync = parameterPointers.hostSync->load() > 0.5f\n'
     '                       && (studioMode.load(std::memory_order_relaxed) || wrapperType != wrapperType_Standalone);'),
    ('    const auto arranged = arrangerPattern.load(std::memory_order_relaxed);',
     '    // RUN only owns the local position when the arranger/host is stopped.\n'
     '    // ON: restart at line 001 exactly at the next audio block.\n'
     '    // OFF: resume at the current tracker position without waiting for a bar.\n'
     '    if (isRunning && !previousRun && !hostPlaying)\n'
     '    {\n'
     '        if (quantizeRun)\n'
     '            ppqStart = internalPpq = 0.0;\n'
     '        else\n'
     '            ppqStart = internalPpq = std::floor(internalPpq * linesPerQuarter) / linesPerQuarter;\n'
     '        lastAbsoluteLine = -1;\n'
     '        lineActive = false;\n'
     '    }\n'
     '    previousRun = isRunning;\n\n'
     '    const auto arranged = arrangerPattern.load(std::memory_order_relaxed);'),
])

edit('Source/Studio/StudioEngine.cpp', [
    ('    processor->setPlayHead(&playHead);',
     '    processor->setPlayHead(&playHead);\n    processor->setStudioMode(true);'),
    ('            const bool lanePlaying = isPlaying && (active != nullptr || !hasAnyClips || trackerRun);',
     '            // The host timeline is stopped when main PLAY is off. RUN is handled\n'
     '            // separately by the tracker processor using its own clock.\n'
     '            const bool lanePlaying = isPlaying && (active != nullptr || !hasAnyClips || trackerRun);'),
])

edit('Source/Studio/StudioMain.cpp', [
    ('        rewindBtn.onClick = [this] { engine.setPositionBeats(0.0); };',
     '        rewindBtn.onClick = [this] { engine.setPositionBeats(0.0); };\n'
     '        runQuantizeBtn.setClickingTogglesState(true);\n'
     '        runQuantizeBtn.onClick = [this]\n'
     '        {\n'
     '            if (auto* lane = engine.getLane(currentLane))\n'
     '                if (auto* p = lane->processor->parameters.getParameter("runQuantize"))\n'
     '                    p->setValueNotifyingHost(runQuantizeBtn.getToggleState() ? 1.0f : 0.0f);\n'
     '        };'),
    ('&tempoSlider, &newBtn, &openBtn, &saveBtn, &audioBtn, &themeBox })',
     '&tempoSlider, &runQuantizeBtn, &newBtn, &openBtn, &saveBtn, &audioBtn, &themeBox })'),
    ('        tempoSlider.setBounds(top.removeFromLeft(165));',
     '        tempoSlider.setBounds(top.removeFromLeft(165));\n'
     '        top.removeFromLeft(8);\n'
     '        runQuantizeBtn.setBounds(top.removeFromLeft(82));'),
    ('            laneBox.setSelectedId(currentLane + 1, juce::dontSendNotification);\n            if (showingTracker)',
     '            laneBox.setSelectedId(currentLane + 1, juce::dontSendNotification);\n'
     '            if (auto* lane = engine.getLane(currentLane))\n'
     '                if (auto* q = lane->processor->parameters.getRawParameterValue("runQuantize"))\n'
     '                    runQuantizeBtn.setToggleState(q->load() > 0.5f, juce::dontSendNotification);\n'
     '            if (showingTracker)'),
    ('        currentLane = laneIndex;\n        laneBox.setSelectedId(laneIndex + 1, juce::dontSendNotification);',
     '        currentLane = laneIndex;\n        laneBox.setSelectedId(laneIndex + 1, juce::dontSendNotification);\n'
     '        if (auto* q = lane->processor->parameters.getRawParameterValue("runQuantize"))\n'
     '            runQuantizeBtn.setToggleState(q->load() > 0.5f, juce::dontSendNotification);'),
    ('&arrangerBtn, &trackerBtn, &rewindBtn, &playBtn, &newBtn, &openBtn, &saveBtn, &audioBtn })',
     '&arrangerBtn, &trackerBtn, &rewindBtn, &playBtn, &runQuantizeBtn, &newBtn, &openBtn, &saveBtn, &audioBtn })'),
    ('    juce::TextButton playBtn     { "PLAY" };',
     '    juce::TextButton playBtn     { "PLAY" };\n    juce::TextButton runQuantizeBtn { "RUN Q" };'),
])

# Avoid partial writes: all anchors resolve before anything changes.
for p, result in changes.items():
    p.write_text(result, encoding='utf-8')
    print('Updated', p.relative_to(root))
print('Done. Build and test on Windows; this script does not run a JUCE build.')
