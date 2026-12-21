FKSstudio RUN Quantize - source patch
======================================

This patch applies to the FKSstudio main branch examined at commit:
17c672fa317b0d26155eb9ad5cfbc63dc8bb714b

Change files:
  Source/Studio/StudioEngine.cpp
  Source/Studio/StudioMain.cpp
  Source/Processor.cpp
  Source/Processor.h

Instructions
1. Extract apply_run_quantize.py into the root of your FKSstudio clone
   (same folder where CMakeLists.txt lives).
2. From that folder, run: python apply_run_quantize.py
3. Inspect the changes (git diff).
4. Run cmake --build build --config Release, after configuring build.

Behavior
- Top bar "RUN Q" toggles quantize ON/OFF for currently selected Studio lane.
- ON: switching RUN on while arranger stopped resets tracker to line 001.
- OFF: switching RUN on while arranger stopped resumes from existing tracker cursor.
- Both begin processing immediately at the next device callback; neither waits for the next bar.
- Arranger global PLAY remains independent; RUN can continue when it is stopped.
- RUN quantize is stored in per-lane processor state as an APVTS parameter.

Limitations
- This patch has not been compiled or exercised on a Windows audio device.
- Existing historical Play/Stop crashes are not conclusively fixed.
- New plugin parameter changes may affect backwards compatibility in some DAWs.
