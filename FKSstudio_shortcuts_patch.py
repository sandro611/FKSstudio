"""Narrow, verified-anchor feature patch for FKSstudio/main.
Run from the repository root; writes a new StudioMain.cpp only after matching expected code.
"""
from pathlib import Path
p=Path('Source/Studio/StudioMain.cpp')
s=p.read_text(encoding='utf-8')
original=s
old='''    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::spaceKey)
        {
            if (engine.isPlaying()) engine.stop(); else engine.play();
            return true;
        }
        return false;
    }
'''
new='''    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto code = key.getKeyCode();
        if (code == juce::KeyPress::spaceKey)
        {
            // Delay a single-space rewind to allow double-space to toggle playback.
            const auto now = juce::Time::getMillisecondCounter();
            if (now - previousSpaceTime < 300)
            {
                ++spaceSequence;
                previousSpaceTime = 0;
                if (engine.isPlaying()) engine.stop(); else engine.play();
            }
            else
            {
                previousSpaceTime = now;
                const auto sequence = ++spaceSequence;
                juce::Component::SafePointer<StudioMainComponent> safe(this);
                juce::Timer::callAfterDelay(310, [safe, sequence]
                {
                    if (safe != nullptr && safe->spaceSequence == sequence)
                    {
                        safe->engine.setPositionBeats(0.0);
                        safe->previousSpaceTime = 0;
                    }
                });
            }
            return true;
        }
        if (code >= juce::KeyPress::F1Key && code <= juce::KeyPress::F8Key)
        {
            const int lane = code - juce::KeyPress::F1Key;
            if (lane < engine.getNumLanes())
            {
                openLane(lane, -1);
                return true;
            }
        }
        if (code == juce::KeyPress::returnKey)
        {
            int lane = currentLane;
            for (int i = 0; i < juce::jmin(8, engine.getNumLanes()); ++i)
                if (juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::F1Key + i))
                    lane = i;
            if (auto* target = engine.getLane(lane))
            {
                if (target->processor != nullptr)
                    if (auto* button = target->processor->parameters.getParameter("run"))
                        button->setValueNotifyingHost(target->processor->isRunEnabled() ? 0.0f : 1.0f);
                return true;
            }
        }
        return false;
    }
'''
if s.count(old)!=1:
 raise SystemExit('Unsupported StudioMain.cpp revision; no changes made')
s=s.replace(old,new)
old='''    int currentLane = 0;
    bool showingTracker = false;
'''
new='''    int currentLane = 0;
    bool showingTracker = false;
    juce::uint32 previousSpaceTime = 0;
    unsigned int spaceSequence = 0;
'''
if s.count(old)!=1:
 raise SystemExit('Unsupported StudioMain member layout; no changes made')
s=s.replace(old,new)
p.write_text(s,encoding='utf-8')
print('Updated',p,'with transport/lane keyboard shortcuts')
