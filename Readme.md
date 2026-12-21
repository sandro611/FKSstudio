# FKStracker & FKSstudio

**FKStracker** is an eight-track, sample-based tracker instrument available as a VST3 plugin and standalone application.

Notes run down the screen and tracks run across. Each pattern line can contain a note, slice, velocity, and effect command. Effects are timed within the line, allowing a note to start late, stop early, change pitch, or alter its playback behavior while it is playing.

**FKStracker Studio** extends the tracker into a multi-lane arrangement environment with **Tracker**, **Audio**, **MIDI**, and **VST** lanes, a docked **Piano Roll**, a docked **Mixer** with stereo meters, and per-channel / master **VST3 Effects Racks**.

## Contents

* [FKStracker](#fkstracker)
* [Samples and playback](#samples-and-playback)
* [Time and pitch modes](#time-and-pitch-modes)
* [Tracker effects](#tracker-effects)
* [Track FX & Stereo Width](#track-fx--stereo-width)
* [Track outputs and DAW routing](#track-outputs-and-daw-routing)
* [Clip launcher, Iterations & Memos](#clip-launcher-iterations--memos)
* [Per-track primary / secondary playback](#per-track-primary--secondary-playback)
* [Editing patterns](#editing-patterns)
* [Sample library, oscilloscope, themes & undo](#sample-library-oscilloscope-themes--undo)
* [FKStracker Studio](#fkstracker-studio)
  * [Lane types (Tracker, Audio, MIDI, VST)](#lane-types-tracker-audio-midi-vst)
  * [Piano Roll (MIDI & VST lanes)](#piano-roll-midi--vst-lanes)
  * [Audio lane editing](#audio-lane-editing)
  * [Docked Mixer & VST3 Effects Rack](#docked-mixer--vst3-effects-rack)
  * [Preferences window](#preferences-window)
* [Building and installation](#building-and-installation)
* [Project layout](#project-layout)
* [License](#license)

## FKStracker

FKStracker is the main tracker instrument. It provides **eight independent sample-based tracks**, each with its own sample, pattern data, playback settings, time-stretching algorithm, and effects chain.

### Pattern structure

Each line can contain:

* **Note** – the pitch to play.
* **Slice** – the selected region of the loaded sample.
* **Velocity** – the note's velocity.
* **Effect** – an effect command and its two hexadecimal parameters (`x` followed by `y`).

Each track is monophonic: triggering a new note fades the previous note out like a traditional tracker channel. A command on an empty line acts on the note that is still sounding, and `C00` on an empty line triggers note-off.

Each pattern line is divided into **6 ticks**. Tick-based effects (arpeggio, slides, retrigger, delay, cut) operate on these ticks; roll, vibrato, and tremolo operate continuously per sample.

## Samples and playback

Each track loads its own audio file (`WAV`, `AIFF`, `FLAC`, `OGG`, etc.) with per-track controls for trim start/end, gain, fade in/out, reverse, normalize, loop slices, coarse/fine tune, and slice points (up to 32 slices).

## Time and pitch modes

Each track has a **TIME** mode and **per-track time-stretching algorithm** selector (`stretchAlgo`) beneath its sample controls:

* **Original speed** – Pitch and playback speed move together like a record.
* **Keep tempo** – Pitch changes without changing playback speed. Set `SAMPLE BPM` to match the loop's original tempo (`0` keeps the sample's own speed).
* **Fit to lines** – Stretches the sample region to fit a specified number of pattern lines regardless of pitch.

Time-stretch algorithm choices are stored per track in `SampleSettings`, persisted in project state, and memorized by **SamplMemo**.

## Tracker effects

Commands use a single letter/digit followed by two hex digits (`xy`):

* `0xy` – Arpeggio (root, `+x`, `+y` semitones)
* `1xy` / `2xy` – Pitch slide up / down (`xy/32` semitones per tick)
* `4xy` – Vibrato (`x` speed, `y` depth)
* `7xy` – Tremolo (`x` speed, `y` depth)
* `8xy` – Pan (`00` left, `80` center, `FF` right)
* `9xy` – Sample offset (`xy/256` into slice)
* `Axy` – Volume slide (`x` up, `y` down per tick)
* `Cx` – Note cut at tick `x` (`C00` = note off)
* `Dx` – Note delay by `x` ticks
* `Exy` – Roll (repeat note `x` times per row for `y` rows)
* `Fxy` – Reverse (`00` forward, non-zero backwards)
* `Lxy` – Note level (`FF` full)
* `Rxy` – Retrigger every `x` ticks with fade `y`
* `Sxy` – Time stretch (`00` off, `FF` freeze, else `2^(xy/20)`)
* `Wx` – Stretch window (`0` = 46 ms to `4` = 740 ms)
* `Xxy` – Extend / override slice count (`1, 2, 4, 8, 16, 32`)

## Track FX & Stereo Width

Each track has its own independent effects panel (`TRACK FX` in the top-right corner). Processing runs after sample playback and tracker effects, before the tracks are mixed, and saves with the project.

* **8-point Graphic EQ** – Low shelf, 6 bell filters, and high shelf (drag to move, Shift for level only, Ctrl for frequency only, wheel for width, double-click to flatten).
* **Modulation & Time-Based Effects** – Dedicated pure C++ DSP engines with on/off toggles and parameter controls via the modulation selector:
  * **Delay**
  * **Phaser**
  * **Chorus**
  * **Flanger**
* **Pan & Stereo Wideness** – Mid/Side **Wideness** slider (`0%–200%`, default `100%`) beside the Pan slider, paired with a live stereo **wideness meter**.

## Track outputs and DAW routing

All eight tracks can be routed through the main stereo output or individual multi-out channels in supported DAWs.

## Clip launcher, Iterations & Memos

* **Playback modes**: **Immediate** switches clips right away; **Quantized** queues the next clip until the current clip reaches its end (marked with `>` while waiting).
* **Clip Iterations (4 squares under every clip)**:
  * Each clip has **4 independent iteration versions** (`1`–`4`), placed directly underneath every clip in both the **Tracker clip launcher** and the **Arranger timeline**.
  * By default, each iteration **follows the main clip pattern live** — any edits you make to the main clip appear in uncustomized iterations automatically.
  * **Left-click** an iteration square to view and edit it (clicking the active square again returns to the main clip).
  * The moment you change or clear a cell inside an iteration, it **forks a copy** of the main clip pattern and stops following the main clip (the square lights up with the accent color).
  * **Right-click** an iteration square to edit it, jump to the main clip, or **Reset to follow main clip**.
  * In the Arranger, each quarter of a tracker clip plays its corresponding iteration (`1`–`4`) with sample-accurate switching.
  * Custom iteration patterns persist inside the project state (`<ClipIterations>`).
* **MuteMemo (`M.MEMO`)**: Toggle under `CLIP LAUNCHER`. When on, memorizes and recalls per-clip track mute states automatically when switching clips.
* **SamplMemo (`S.MEMO`)**: Toggle under `CLIP LAUNCHER`. When on, memorizes and recalls per-clip sample settings (trim, gain, fade, reverse, normalize, loop, tune, time mode, fit lines, sample BPM, slice points, and stretch algorithm) when switching clips.

## Per-track primary / secondary playback

Above the tracker grid next to each loaded sample name are individual **PLAY (`>`)** and **STOP (`[]`)** buttons:

* **STOP (`[]`)** disables that track from tracker playback immediately.
* **PLAY (`>`)** enables the track immediately when stopped, or queues it to re-enter quantized to the main tracker playback when running.

## Editing patterns

* Left-click and drag notes to move cells (note, velocity, slice, and command move together).
* Standard copy, paste, delete, clear pattern, undo, and redo (up to 15 undo steps).

## Sample library, oscilloscope, themes & undo

Includes a built-in sample folder browser, live waveform oscilloscope, selectable color themes synced across the Tracker, Mixer, Arranger, and Piano Roll, and multi-step undo/redo.

## FKStracker Studio

**FKStracker Studio** is the standalone multi-lane arrangement application built alongside the plugin.

### Lane types (Tracker, Audio, MIDI, VST)

Click **+ ADD LANE** on the Arrange page to choose up to 8 total lanes:

* **Tracker Lane** – A full 8-track, 16-clip FKStracker instance (up to 64 tracker tracks total).
* **Audio Lane** – Waveform audio clips directly on the timeline.
* **MIDI Lane** – MIDI clips edited in the docked Piano Roll, routed through the lane's VST3 rack.
* **VST Lane** – Dedicated VST3 instrument lane with docked Piano Roll and mixer routing.

### Piano Roll (MIDI & VST lanes)

* Double-click any **MIDI** or **VST** clip on the timeline (or click **ROLL** on the lane header, which creates a 16-beat clip automatically if empty) to open the docked **Piano Roll** at the bottom of the Arrange page.
* Features a C1–B6 piano keyboard, bar/beat/snap grid (`1/4`, `1/8`, `1/16`, `1/32`, `Off`), synced playhead, **Velocity** slider, **Clear** button, and **Close (`X`)** button (returns to the Mixer).
* **Mouse controls**: Left-click empty grid to add a note, drag note body to move pitch/time, drag right edge to resize length, right-click or press `Delete`/`Backspace` to delete.
* MIDI and VST clips render miniature note previews directly on the Arranger timeline.
* During playback, notes emit sample-accurate MIDI `noteOn`/`noteOff` events (plus `allNotesOff` on stop) straight into the lane's VST3 instrument/effects rack and mix through gain, pan, mute/solo, and peak meters.
* Notes are saved and loaded inside project XML (`<NOTE .../>`).

### Audio lane editing

Audio lanes display waveforms and status badges on clips, with a **LOAD** button on the lane header and right-click clip actions:

* **Sync to Tempo**
* **Split** (at playhead / center)
* **Copy** (to the right)
* **Reverse**
* **Gain** (`0.25x` – `2.0x` presets)
* **Stretch** (`0.50x` – `2.00x` presets)
* **Join / Consolidate Lane**
* **Delete**

### Docked Mixer & VST3 Effects Rack

* Toggleable **MIXER** panel docked at the bottom of the Arrange page (on by default).
* Per-lane channel strips and a fixed **Master** strip with stereo L/R level meters (-60 dB to +6 dB with peak hold), volume faders, dB readouts, equal-power pan knobs, and mute/solo buttons.
* Up to **8 VST3 insert slots** per lane and on the Master bus, with bypass toggles, floating native plugin editor windows, and XML persistence.

### Preferences window

Open **Preferences** from the top bar for three dedicated tabs:

* **AUDIO** – Audio device type, output/input devices, sample rate, and buffer size.
* **MIDI** – MIDI Clock In/Out routing.
* **PLUGINS** – Custom VST3 scan directories, crash-safe plugin scanning (dead-man's pedal file `FKStracker/vst3-deadman.txt`, exception catching, and automatic blacklisting of crashing plugins), and discovered plugin list.

## Building and installation

Requires **CMake >= 3.22** and a **C++17** compiler. **JUCE 8.0.4** is fetched automatically via `FetchContent`.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

Prebuilt artifacts for Windows, macOS, and Linux are produced automatically by GitHub Actions workflows in `.github/workflows/`.

## Project layout

```text
FKSstudio/
├── CMakeLists.txt
├── Readme.md
├── Source/
│   ├── Shared.h
│   ├── Processor.h / Processor.cpp
│   ├── Editor.h / Editor.cpp
│   ├── TrackFx.h
│   ├── FxPanel.h / FxPanel.cpp
│   └── Studio/
│       ├── StudioEngine.h / StudioEngine.cpp
│       ├── StudioMain.cpp
│       ├── ArrangerView.h / ArrangerView.cpp
│       ├── MixerView.h / MixerView.cpp
│       ├── PianoRollView.h / PianoRollView.cpp
│       └── PluginRack.h / PluginRack.cpp
├── Tests/
│   ├── engine_test.cpp
│   └── fx_test.cpp
└── .github/
    └── workflows/
        ├── build-windows.yml
        ├── build-macos.yml
        └── build-linux.yml
```

## License

See [LICENSE](https://www.google.com/search?q=LICENSE) for details.