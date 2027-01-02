# FKStracker & FKSstudio

**FKStracker** is an eight-track, sample-based tracker instrument available as a VST3 plugin and standalone application.

Notes run down the screen and tracks run across. Each pattern line can contain a note, slice, velocity, and effect command. Effects are timed within the line, allowing a note to start late, stop early, change pitch, or alter its playback behavior while it is playing.

**FKStracker Studio** extends the tracker into a standalone multi-lane DAW with **Tracker**, **Audio**, **MIDI**, and **VST** lanes, a docked **Piano Roll**, **Automation Lanes**, a **Mixer** with stereo/mono modes and reorderable inserts, a **62-effect Core Effects** bundle, a **DustyDeck** 4-deck DJ controller, external **VST3 hosting**, live **audio & MIDI recording**, an offline **Bake** renderer, and an optional **GPU-accelerated OpenGL GUI**.

## Contents

* [FKStracker](#fkstracker)
* [Samples and playback](#samples-and-playback)
* [Time and pitch modes](#time-and-pitch-modes)
* [Tracker effects](#tracker-effects)
* [Track FX & Stereo Width](#track-fx--stereo-width)
* [Track outputs and DAW routing](#track-outputs-and-daw-routing)
* [Cell Pad, Iterations & Memos](#cell-pad-iterations--memos)
* [Per-track primary / secondary playback](#per-track-primary--secondary-playback)
* [Editing patterns](#editing-patterns)
* [Sample library, oscilloscope, themes & undo](#sample-library-oscilloscope-themes--undo)
* [FKStracker Studio](#fkstracker-studio)
  * [Navigation, transport & recording](#navigation-transport--recording)
  * [Lane types & external I/O](#lane-types--external-io)
  * [Live Sequences (`SEQ`)](#live-sequences-seq)
  * [Loop selection markers](#loop-selection-markers)
  * [Piano Roll (MIDI & VST lanes)](#piano-roll-midi--vst-lanes)
  * [Audio lane editing](#audio-lane-editing)
  * [Automation Lanes & Record-Only mode](#automation-lanes--record-only-mode)
  * [Docked Mixer, Core Effects & VST3 Rack](#docked-mixer-core-effects--vst3-rack)
  * [Bake (offline export & loudness)](#bake-offline-export--loudness)
  * [PlasticGen (Experimental)](#plasticgen-experimental)
  * [DustyDeck (4-Deck DJ Controller)](#dustydeck-4-deck-dj-controller)
  * [Preferences & GPU-accelerated OpenGL GUI](#preferences--gpu-accelerated-opengl-gui)
* [Building and installation](#building-and-installation)
* [Project layout](#project-layout)
* [License](#license)

## FKStracker

FKStracker is the main tracker instrument. It provides **eight independent tracks**—each individually selectable as **Sample** or **MIDI** (per cell/sequence and per track)—with its own sample or MIDI routing, pattern data, playback settings, selectable time-stretching algorithm (7 modes for Sample tracks), and effects chain.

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

The **STRETCH** selector sets the master time-stretching algorithm for `TIME` modes (**Keep tempo** / **Fit to lines**) and the `S` command (**Warper** by default, plus **Paulstretch**, **WSOLA**, **Signalsmith**, **Paulstretch+**, **Granular**, and **ESOLA**). Choices are stored per track in `SampleSettings`, persisted in project state, and memorized by **SamplMemo**.

### Sample / MIDI Track Types & Per-Track Routing

* Switch **CELL TYPE** (all 8 tracks) or **TRK TYPE** (individual track) between **Sample** and **MIDI**.
* On **MIDI** tracks, the edit panel swaps automatically to MIDI-only controls (persisted under `<ClipTrackTypes>`):
  * **ADSR** (`ATTACK`, `DECAY`, `SUSTAIN`, `RELEASE`, `0–127`, sent as MIDI CCs `73 / 75 / 79 / 72`).
  * **VELOCITY** (`0%–200%` note-on velocity scale) and **OCTAVE** (`-4` to `+4` shift).
  * **AUDIO IN** (`Off`, `In 1-2`, `In 3-4`, `In 5-6`, `In 7-8`, `In 1`, `In 2`) to return hardware/external synth audio.
  * **MIDI I/O** (`SEND` / `RECV` toggles), **CH** (`1–16`), and a per-track **SEND TO** selector in FKSstudio that scans all arranger **VST**, **MIDI**, and **FX** lanes (showing loaded plugin names), with an instant **R** rescan button beside it.
* Each of the 8 tracks sends its MIDI notes, properly channeled note-offs, and ADSR CCs independently to its own selected arranger lane via a dedicated `internalMidiIn` buffer (no `MON`/`REC` arming required).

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
* **EFFECTS (6)** – Dedicated pure C++ DSP engines organized across Saturation, Echo, Reverb, plus:
  * **Delay** (`TIME 10..2000 ms`, `FEEDBACK 0..92%`, `STEREO SPREAD 0..100%`, `MIX 0..100%`)
  * **Chorus** (`RATE 0.05..5.00 Hz`, `DEPTH 0..100%`, `DELAY 2..30 ms`, `MIX 0..100%`)
  * **Phaser** (`RATE 0.05..5.00 Hz`, `DEPTH 0..100%`, `FEEDBACK -90..90%`, `MIX 0..100%`)
* **Signal chain**: `EQ > SATURATION > COMPRESSOR > ECHO > REVERB > DELAY > CHORUS > PHASER`.
* **Pan & Stereo Wideness** – Mid/Side **Wideness** slider (`0%–200%`, default `100%`) beside the Pan slider, paired with a live stereo **wideness meter**.

## Track outputs and DAW routing

All eight tracks can be routed through the main stereo output or individual multi-out channels in supported DAWs.

## Cell Pad, Iterations & Memos

* **Playback modes**: **Immediate** switches cells right away; **Quantized** queues the next cell until the current cell reaches its end (marked with `>` while waiting).
* **Cell Iterations (4 squares under every cell)**:
  * Each cell has **4 independent iteration versions** (`1`–`4`), placed directly underneath every cell in both the **Tracker Cell Pad** and the **Arranger timeline**.
  * By default, each iteration **follows the main cell pattern live**. Clicking an iteration square views/edits it; changing or clearing a cell forks a custom copy for that iteration.
  * In the Arranger, tracker cells auto-cycle through iterations `1 -> 2 -> 3 -> 4 -> 1...` per pattern loop, persisted under `<ClipIterations autoCycle="...">`.
* **MuteMemo (`M.MEMO`)**: Memorizes and recalls per-cell track mute states automatically when switching cells.
* **SamplMemo (`S.MEMO`)**: Memorizes and recalls per-cell sample settings when switching cells.

## Per-track primary / secondary playback

Above the tracker grid next to each loaded sample name are individual **PLAY (`>`)** and **STOP (`[]`)** buttons:

* **STOP (`[]`)** disables that track from tracker playback immediately.
* **PLAY (`>`)** enables the track immediately when stopped, or queues it to re-enter quantized to the main tracker playback when running.

## Editing patterns

* Left-click and drag notes to move cells (note, velocity, slice, and command move together).
* Standard copy, paste, delete, clear pattern, undo, and redo (up to 15 undo steps).

## Sample library, oscilloscope, themes & undo

Includes a built-in sample folder browser, live waveform oscilloscope, **8 selectable color themes** (Yellow, Blue, Red, Green, Orange, Chalk `#F1F2ED`, Pink `#FCBAFF`, and Gum `#FFBFBF`) with **Dark / Light mode** (light-gray surfaces carrying the active theme's undertone), an independent **per-mode background brightness slider** (`-50%` to `+50%`), and multi-step undo/redo.

## FKStracker Studio

**FKStracker Studio** is the standalone multi-lane arrangement application built alongside the plugin.

### Navigation, transport & recording

* **Startup & top bar**: Unified vector-drawn **symbol buttons** with hover **tooltips** (2-second pause, `juce::TooltipWindow`) ordered **`TRACKER`**, **`ARRANGER`**, **`SEQ`**, **`MIXER`**, **`BAKE`**, **`PG`**, **`AUTO`**, **`SAMPLES`**, plus transport, file, undo/redo, Preferences, pin, **Dark/Light mode** (sun/moon), **background brightness slider**, and theme selector — the app always opens on the **Tracker** page.
* **Transport controls**: `PLAY`/`STOP` (`Space`), **arm-first `REC`** button, **`REC AUTO`** (record-only automation), **`LOOP`**, position readout, tempo slider, live **CPU** and **RAM usage meters** (CPU shifts amber `> 60%`, red `> 85%`), **`ON TOP`** window toggle (pins the main window above plugin editors when on; keeps floating plugin editors on top when off).
* **Arm-first recording (`REC` then `PLAY`)**:
  * Click **`REC`** to arm recording, then press **`PLAY`** (or `Space`) to begin (`REC*` while active). Pressing `STOP` finishes the take and disarms `REC`.
  * **Audio lanes** with an interface input assigned stream continuous mono/stereo audio directly to a 24-bit WAV on disk via a background writer thread (no fixed duration limit, zero audio-thread allocations) under `<appData>/FKStrackerStudio/Recordings/`, and place it as an audio cell at the start beat.
  * **MIDI / VST lanes** record incoming `noteOn`/`noteOff` events with exact beat positions and velocities (`1..127`) into a new MIDI cell on stop.
* **Keyboard shortcuts**:
  * `Space` – Play / Stop (when stopped on the **Arranger** with a cell selected, starts playback from that cell or the earliest selected cell)
  * **Numpad `.`** (or `.` when no text field is focused) – Jump playhead straight to **`001:1`**
  * `Ctrl+S` / `Cmd+S` – Save (overwrites current project file, or opens Save As if unsaved)
  * `Ctrl+Shift+S` / `Cmd+Shift+S` – Save As
  * `Ctrl+Z` / `Ctrl+Y` (or `Ctrl+Shift+Z`) – Undo / Redo
* **Unsaved changes prompt**: Window title shows `*` when dirty and prompts Save / Don't Save / Cancel on close.

### Lane types & external I/O

Click the pinned **+ ADD LANE** button (top-left of the ruler strip, always visible when scrolling) on the Arrange page to add up to **99 total lanes** (left double-click empty space on Tracker, MIDI, or VST lanes to create a cell; scroll vertically with the mouse wheel or scrollbar, `Alt + Wheel` horizontally, `Ctrl/Cmd + Wheel` to zoom):

On the **Arranger** timeline, left-drag on empty space to draw a **marquee selection box** around multiple cells (`Shift`/`Ctrl` toggles or adds to selection, `Ctrl+A` selects all cells, and `Delete`/`Backspace` removes all selected cells in one undo step). Pressing `Space` while stopped starts playback from the selected cell (or earliest selected cell).

* **Tracker Lane** – A full 8-track, 16-cell FKStracker instance.
* **Audio Lane** – Waveform audio cells on the timeline, with OS **drag-and-drop** audio file placement (`.wav`, `.aiff`, `.aif`, `.flac`, `.ogg`, `.mp3`, `.m4a`, `.wma`; bar snap, `Alt` for 1-beat snap), **audio interface input** selector, and **`MON`** live input monitoring toggle.
* **MIDI Lane** – MIDI cells edited in the docked Piano Roll, with per-lane **external MIDI In / Out** device & channel selectors (`ALL` or `1-16`, echo-protected when input and output match) and **`MON`** live monitoring.
* **VST Lane** – Dedicated VST3 instrument lane with docked Piano Roll, mixer routing, a **`UI`** toggle button (on both the lane header and Piano Roll toolbar) to reopen closed plugin editor windows, per-lane **external MIDI In / Out** device & channel selectors, and **`MON`** live monitoring. Also receives routed MIDI directly from individual Tracker tracks.

### Live Sequences (`SEQ`)

Open the **`SEQ`** page (between **`ARRANGER`** and **`MIXER`**) for a horizontal sequence launcher grid connected directly to every lane's existing instrument, Core Effects / VST3 rack, mono mode, gain, pan, mute, solo, and peak meters:

* **Dynamic scenes (8–99)**: Starts with 8 scenes and lets you add or remove scenes up to **99 scenes** using **`+ SCENE`** / **`- SCENE`** or right-clicking any scene header. Lane headers stay pinned on the left while scene columns scroll smoothly horizontally via scrollbar or mouse wheel.
* **Per-lane sequence cells**: Fixed lane accent colours regardless of theme (Tracker **Green**, Audio **Yellow**, MIDI **Blue**, VST **Purple**). **Single-click** `>` launches quantized (waiting for the active cell's length when global `QUANT` is `OFF`); **double-click** triggers immediately. Launch whole scene columns (`SCENE N`), stop a single lane (`[]`), or **`STOP ALL`** to return lanes to the arranger timeline. Cells display mini MIDI note previews, audio waveforms, tracker `PAT XX` badges, and live looping progress bars.
* **Quantized start / stop (`QUANT`)**: Choose `OFF`, `1 Beat`, `1/2 Bar`, `1 Bar`, `2 Bars`, or `4 Bars` (default `1 Bar`). While playing, launches and stops queue cleanly to the next beat/bar boundary with blinking amber **`Q>`** / **`Q[]`** indicators.
* **Quick record (`R`) & embedded Piano Roll**: Every Audio, MIDI, and VST cell has a red **`R`** button (plus **`REC SLOT`** in the inline editor) to record directly into that slot (24-bit WAV for audio, loop-wrapped MIDI notes). Selecting a MIDI/VST slot opens the full **Piano Roll** with velocity, expression, and random generator.
* **Undo / Redo & keyboard shortcuts**: Dedicated **`UNDO`** / **`REDO`** buttons on the `SEQ` toolbar (plus `Ctrl+Z` / `Ctrl+Y` / `Ctrl+Shift+Z`), and **`Delete` / `Backspace`** clears the selected sequence slot.
* **Project persistence**: Scenes, sequence contents, and quantization setting save inside the project XML (`numScenes`, `seqQuantize`, and `<SEQUENCES>` per `<LANE>`).

### Loop selection markers

* Two draggable triangular **start / end markers** sit on the top arranger ruler with a shaded loop band across the ruler and a subtle vertical tint down all lanes.
* Drag either marker to adjust the loop range (snaps to bars; hold `Alt` for 1-beat snap).
* Toggle looping on/off via the **`LOOP`** transport button, by **double-clicking** the loop band on the ruler, or via **right-click** on the ruler (`Enable/Disable Loop`, `Reset Loop (Bars 1-5)`).
* Loop state and range persist with the project XML (`loopEnabled`, `loopStart`, `loopEnd`).

### Piano Roll (MIDI & VST lanes)

* Double-click any **MIDI** or **VST** cell on the timeline (or click **ROLL** on the lane header) to open the docked **Piano Roll**.
* **Multi-selection & editing**:
  * Drag on empty grid to draw a **rectangle marquee selection** (shift/ctrl-drag adds to selection).
  * **`Ctrl+A`** selects all notes; dragging a selected note moves all selected notes together.
  * **`Delete`/`Backspace`** deletes all selected notes (works whether focus is on the grid or Piano Roll panel).
  * Hovering over a note's right edge switches the pointer to a **horizontal resize cursor** (`LeftRightResizeCursor`) to extend or shrink the note.
* **Velocity Lane**: Synced `58 px` bar lane below the grid — click or drag bars to edit note velocities (`1..127`), synced with the Velocity slider and **`Alt + Wheel`** (`+/-5` velocity).
* **Always-visible playhead**: A 2 px playhead line and column highlight show position both while playing and when paused (synced across the grid and velocity lane in both Arranger and `SEQ`).
* **Symbol buttons & tooltips**: Unified vector symbol buttons (`SPLIT`, `EXT`, `SHR`, `CUT`, `CLEAR`, `CLOSE` in the top bar; `DRAW`, `BRUSH`, `JOIN`, `MUTE`, `QUANT`, `RANDOM` in the side panel) with hover tooltips, expanded snap menu, per-note `BEND`/`MOD`, and a searchable theme-matched **VST instrument picker**.
* **Random Notes Generator (3 selectable modes)**:
  * **Classic** – Scale-constrained random notes with selectable root, scale, octave range, and density (`DENS`).
  * **Acid RandomGen** – 16th-note 303 bassline generator with 9 scales (including **Min. Pent.**, **Phryg. Dom.**, and **Blues**), first-step root anchor, octave jumps, accents, and a **SLIDE** slider for legato note overlaps.
  * **Beat RandomGen** – 6-lane General MIDI drum pattern generator (`Kick`, `Snare`, `Clap`, `Closed Hat`, `Open Hat`, `Perc`) with **House**, **Techno**, **Breakbeat**, **Hip Hop**, **Hardcore**, and **Rock** templates, variation (`VAR`), last-4-step snare/perc **FILL** control, beat-weighted velocity humanization, and closed-hat choking of ringing open hats.
* MIDI and VST cells render miniature note previews on the Arranger timeline and persist inside project XML.

### Audio lane editing

Audio lanes display waveforms and status badges on cells, with a **LOAD** button, OS file drag-and-drop, and right-click cell actions: **Sync to Tempo**, **Split**, **Copy**, **Reverse**, **Gain** (`0.25x`–`2.0x`), **Stretch** (`0.50x`–`2.00x`), **Join / Consolidate Lane**, **Bounce to new Lane**, and **Delete**. Right-clicking cells on **Tracker**, **MIDI**, **VST**, or **Audio** lanes and choosing **Bounce to new Lane** captures the isolated lane to a 24-bit WAV under `<appData>/FKStrackerStudio/Bounces/` and places it on a new `<LaneName> BOUNCE` audio lane.

### Automation Lanes & Record-Only mode

* Toggle the docked **Automation Panel** via the **`AUTO`** button next to `PG`. Its toolbar uses vector symbol buttons (`REFRESH`, `+ ADD`, `ARM REC`, `REC AUTO ONLY`, `ON/OFF`, `CLEAR`, `CLEAR ALL`, `DEL`, `LFO`, `SYNC`) with tooltips and a per-lane selector (`Master` or any lane). On the automation grid, **Middle-Click + Drag** pans horizontally, **`Ctrl / Cmd + Wheel`** zooms around the cursor, **`Shift + Drag`** draws points, and **Right-Click** deletes a point.
* Toggle the right-side vertical **Sample Browser** dock via the **`SAMPLES`** folder button next to `AUTO` on **Arranger**, **Sequences**, and **DustyDeck** pages. It syncs with the **Sample Browsing Directory** in `SORTER` Preferences, filters audio files live, matches the active FKS theme, supports internal **drag-and-drop** (with themed preview pill) directly onto Arranger lanes, Sequence cells, and DustyDeck decks, and double-click loads samples at the playhead on the selected audio lane.
* Automates **Master Gain**, **Lane Gain**, **Lane Pan**, **Lane Mute**, and any loaded **Core Effect / VST3 plugin parameter**.
* Left-click to add/drag breakpoints, `Shift+drag` to draw curves, right-click to delete points.
* Toggle **`REC AUTO`** (red button on transport or inside the panel) to arm record-only automation capturing parameter moves at 20 Hz without overwriting sequences.
* **Per-Lane LFO**: Each automation lane includes an **LFO** toggle, waveform selector (**Sine**, **Tri**, **Saw**, **Square**, **S&H**), **RATE** (`0.0625–8.0` cycles/beat), **DEPTH** (`0–100%`), and **PHASE** (`0–100%`), with a live modulated curve preview overlaid on the canvas. Enabling **ARM REC** + **REC AUTO ONLY** during playback records the LFO-modulated values directly onto the lane curve without double-applying.
* **Clear All**: Click **CLEAR ALL** in the automation toolbar to remove all automation lanes at once. All curves and LFO settings persist under `<AUTOMATION>`.

### Docked Mixer, Core Effects & VST3 Rack

* Toggleable **MIXER** panel docked at the bottom of the Arrange page.
* Per-lane strips and a fixed **Master** strip with stereo L/R level meters (-60 dB to +6 dB with peak hold), volume faders, dB readouts, pan knobs, compact **`M` / `S`** buttons at the bottom, and a **`ST` / `MO`** stereo/mono mode toggle on every channel (including Master, persisted in XML).
* Up to **8 insert slots** per lane and on the Master bus, with bypass (`B`), **effect reorder buttons (`^` / `v`)**, remove (`x`), floating editors, and XML persistence.
* Clicking **`+ FX`** shows two **separate** sections:
  * **CORE EFFECTS (59 built-in effects across 7 categories)** – Implemented as native `juce::AudioPluginInstance` processors with custom dark-themed editors, live meters/readouts (OUT L/R, GR, LUFS, phase correlation, Tuner note/Hz/cents), full automation, and XML persistence:
    * **EQ & Dynamics (12)**: Channel EQ, Linear Phase EQ, Match EQ, Vintage EQ Collection, Compressor, Multipressor, DeEsser 2, Enveloper, Expander, Noise Gate, Adaptive Limiter, Mastering Assistant.
    * **Reverb & Delay (10)**: Space Designer, ChromaVerb, Quantec Room Simulator, SilverVerb, EnVerb, Delay Designer, Tape Delay, Tru-Tape Delay, Spring Box, Echo.
    * **Modulation (10)**: Chorus, Ensemble, Flanger, Phaser, Microphaser, Ringshifter, Rotor Cabinet, Scanner Vibrato, Tremolo, Spreader.
    * **Distortion & Filters (9)**: ChromaGlow, Bitcrusher, Clip Distortion, Overdrive, Phase Distortion, Vintage Drive, AutoFilter, EVOC 20 Filterbank/TrackOscillator, Spectral Gate.
    * **Multi-Effects (6)**: Beat Breaker, Phat FX, Step FX, Remix FX, **FluxRack** (theme-synced multi-effects rack), **StemDJMixer** (real-time 5-stem DJ mixer sharing the phase-coherent LR4 24 dB/oct splitter, with `KILL`/`S` solo, faders, meters, and `INST`/`ACAP`/`BEAT`/`RESET` macros).
    * **Amps, Pedals & Pitch (6)**: Amp Designer, Bass Amp Designer, Pedalboard, Pitch Correction, Pitch Shifter, Vocal Transformer.
    * **Imaging, Metering & Utilities (10)**: Direction Mixer, Stereo Spread, Binaural Post-Processing, Loudness Meter, MultiMeter, Tuner, Gain, I/O, **MixerCore** (live 16-input audio patch bay synced to the FKS theme: detects active engine lanes, sums selected inputs with per-slot gain/mute/meters, and routes to Local Out or any target lane with optional `SEND ONLY` mode), **StemAnalyzer** (5-stem real-time/offline analyzer & 24-bit WAV exporter for `DRUMS`, `BASS`, `VOCAL`, `MELODY`, `OTHER` powered by a phase-coherent 4-band Linkwitz-Riley 24 dB/oct crossover tree with all-pass compensation and per-band transient separation).
  * **VST3 EFFECTS** – External scanned `.vst3` plugins plus **Load `.vst3` File...** and **Scan VST3 Folders**.
* Inserted Core Effects display with a `* ` prefix and accent tint on the channel strip to distinguish them from VST3 inserts.
* **CORE INSTRUMENTS** (shown at the top of the **`+ FX`** menu on non-Master lanes with a `* ` prefix and accent tint):
  * **SliceScrambler** (`Sampler`) – Built-in slice sampler and scrambler synced live to the active FKSstudio theme.
  * **Beat to MIDI** (`MIDI & Drums`) – Built-in onset and drum audio-to-MIDI analyzer synced live to the active FKSstudio theme.
  * **MechDRUM** (`MIDI & Drums`) – 6-voice Elektron Machinedrum-inspired drum synthesizer (`TRX-BD` Kick `C1`, `TRX-SD` Snare `D1`, `TRX-CP` Clap `D#1`, `EFM-HH` Closed Hat `F#1`, `EFM-OH` Open Hat `A#1`, `EFM-PC` FM Perc `C#1`) with closed-hat choking, 5 built-in kits, kit randomizer, global 12-bit crush/drive/tone bus, and live FKS theme syncing.

### Bake (offline export & loudness)

Open the **`BAKE`** page to render the arrangement offline:

* Formats: **WAV** (`16`/`24`/`32f`), **AIFF** (`16`/`24`), **FLAC** (`16`/`24`), **Ogg Vorbis** (`64–500 kbps`).
* Sample rates: `44.1 / 48 / 88.2 / 96 kHz`, configurable tail (`0–16 s`), Master FX toggle, and metadata.
* **Loudness normalization** (ITU-R BS.1770-4 / EBU R128): presets for Streaming (`-14 LUFS`), Podcast (`-16 LUFS`), Club (`-9 LUFS`), Live broadcast (`-23 LUFS`), or Raw, with a stereo-linked 5 ms look-ahead peak limiter (`< -1.0 dBFS`) and 16-bit TPDF dither.

### DustyDeck (4-Deck DJ Controller)

Open **DustyDeck** from the turntable **`DD`** icon in the top bar (next to `PG`). It mixes straight into the Studio output before the master FX chain and peak meters, even when the DAW transport is stopped, and matches the live FKS theme:

* **4-Deck Pro Layout**: Decks **A & C** on the left, a **wide 4-channel DJ mixer** in the center (3 distinct knob groups: bipolar cyan `FLT`, amber `GAIN`, and center-detent `HI`/`MID`/`LOW` 3-band EQ with full kill; `HP` headphone cue send; `A`/`T`/`B` crossfader assign; `M` mute; vertical channel fader; segmented LED peak meter; crossfader; live stereo scope; and `HP LVL` with horizontal stereo LED cue meter), and Decks **B & D** on the right.
* **3-Band Area Waveforms & Mini Track Browsers**: Smooth symmetric **3-band filled area overview waveforms** (LOW `<250 Hz` red-orange, MID `250-2500 Hz` green, HIGH `>2500 Hz` cyan-blue) with beat-grid ticks, 8/16-bar phrase markers, hot cue markers (`1`-`4`), and a live 4-lane beatmatching overlay strip. Each deck also includes a compact **mini track browser** with `Analyze All` (shared cross-deck BPM cache), double-click loading, and MIDI scroll/load support.
* **Kick-Isolated Sync, Keylock & Time-Stretching**: Automatic kick-isolated BPM & beat-grid analysis (`76-168 BPM`, zero-mean autocorrelation with highest-kick-energy window selection), Camelot Wheel key detection, `MASTER` deck clock (crown icon), per-deck `SYNC` / `SYNC ALL` with half/double-time matching, `-50%..+50%` vertical tempo faders, momentary `<` / `>` nudge, and per-deck **Keylock / Time-Stretch** (`OFF`, `PAUL`, `WSOLA`, `PAUL+`, `GRAIN`, `ESOLA`).
* **Looping, Cues, FX & Beat Repeat**: Manual `IN`/`OUT`/`LOOP`, auto-loops (`1/2`, `1`, `2`, `4`, `8` beats), main `CUE`, 4 hot cues (`C1`-`C4`) with `CLR`, tempo-synced `DLY` echo, `REV` wash, `GRIT` vinyl lo-fi, and a per-deck **Beat Repeat** slip-roll module (`1`, `1/2`, `1/4`, `1/8`, `1/16`, `1/32` in `HOLD` momentary or `LATCH` toggle mode).
* **Armed WAV Recorder**: Red **`REC`** button arms (blinks) on first press and begins recording pure stereo Master `.wav` audio to the configured Output Directory on the first deck `PLAY`, showing elapsed **`HH:MM:SS`** in a theme-matched LCD timer.
* **Headphone Cue & Single-Headphone Blend (`HP`)**: Toggle **`HP`** on any deck header or mixer strip to send that deck to the cue bus. Supports 3-step separate headphone routing (**Driver -> Interface -> Output Pair**) in **Preferences -> Audio** as well as **Master Both + Cue Left / Right** single-headphone blend (toggled directly via `SPL` -> `+L` -> `+R` on `HP LVL`).
* **External DJ Controller MIDI Learn**: Dedicated DJ controller connection and MIDI Learn mapping in **Preferences -> MIDI** covering mixer controls, deck transport, EQ, filter, FX, Beat Repeat, and track browsers.

### PlasticGen (Experimental)

> **Note:** **PlasticGen** is **experimental** and under active development. Treat its analysis suggestions and auto-composed arrangements as starting points—you can always undo a composition with `Ctrl+Z` / `Cmd+Z`.

Open the **`PG`** page in the top bar for a native, in-process whole-song analyzer, Auto-Correct DSP hub, and Song Composer (ported directly into `StudioEngine` with no external Master/Slave VST3 pair or shared-memory bus required):

* **Per-lane & Master telemetry**: Automatically monitors every lane in real time with a 4-band TPT spectral split (`<100 Hz`, `100–400 Hz`, `400 Hz–3 kHz`, `>3 kHz`), RMS, peak, transient **crest factor**, stereo correlation, stereo width, MIDI note density/average pitch/polyphony/velocity (with `AllNotesOff`/`AllSoundOff` panic reset), a 4-bar section energy timeline, and live **K-weighted short-term `LUFS`** (ITU-R BS.1770-4 via `Loudness.h`, `~1.5 s` EMA) on the Master Bus panel.
* **Smarter `Auto` role detection**: Infers each lane's role from lane-name hints (such as `kick`, `drum`, `snare`, `hat`, `perc`, `clap`, `bass`, `sub`, `808`, `vox`, `vocal`, `fx`, `riser`, `lead`, `arp`, `chord`, `pad`, `key`, `piano`) and transient crest factor (`> 14.5 dB` routes to `KickDrums`) before falling back to MIDI and spectral heuristics.
* **Genre, Target & One-Click Suggestions**: Choose from **12 genres** (`Rock`, `Pop`, `Electronic`, `Techno`, `House`, `Trance`, `R&B`, `Dubstep`, `Drum & Bass`, `Electro`, `Hip-Hop`, `Hardcore`) and **4 loudness/ceiling targets** (`Streaming -14 LUFS`, `Club / DJ -7 LUFS`, `Broadcast -23 LUFS`, `Rough Demo -12 LUFS`). Surfaces Arrangement, Mixing, and Mastering suggestions (clipping, headroom, 250 Hz masking, low-end phase/correlation, low-register MIDI clashes, overcrowding, flat energy contrast, low sub, dark top-end, and over-compression). Actionable cards include clickable **`APPLY`** buttons to apply lane gain, width/mono, dynamic mud cut, air shelf, `+12 st` MIDI transpose (with undo snapshot), or master loudness gain directly.
* **Auto-Correct DSP**: Toggle **`AUTO-CORRECT`** globally (plus per-lane **`AUTO`** opt-in/out and manual **Role** overrides) to apply smoothed gain trim, stereo width scaling, a **dynamic 250 Hz peaking mud cut** (scaled proportionally to instantaneous low-mid energy above `-28 dBFS`), a 4 kHz air high shelf, K-weighted LUFS-driven master loudness targeting, and a Master Bus true-peak limiter (`80 ms` release).
* **Whole-Song Composer & Interactive Blueprint**: Use the **Arranger / Writer** switch beside `COMPOSER` to choose between arranging existing material (**Arranger**) or creating new cells (**Writer**). Pick a **Genre**, **Mood** (`Neutral`, `Dark`, `Uplifting`, `Aggressive`, `Minimal`, `Chill`), **Length** (`Auto (Template)`, `1:30`, `2:30`, `3:30`, `5:00`, `6:30`, `8:00`), and **Template** (`Quick Sketch 32 Bars`, `Standard Song 64 Bars`, `Club Extended 96 Bars`), edit the **section blueprint strip** directly (**left-click** cycles section type, **right-click** adds 4 bars, **`Shift`-click** removes 4 bars; changing `Template` or `Length` refreshes the plan), then click **`COMPOSE TO ARRANGER`** / **`WRITE TO ARRANGER`**. PlasticGen:
  * **Arranger mode**: Collects up to **8 source cell variations per lane** (Arranger cells first, then populated `SEQ` slots) and selects distinct variations across `Drop/Chorus`, `Breakdown`, and `Intro`/`Outro`.
  * **Writer mode**: Uses FKSstudio's built-in **Beat RandomGen** (drums), **Acid RandomGen** (bass), and **Classic RandomGen** (chords, leads, and other non-audio roles) to generate **2 in-key variations per lane**—auto-creating `Drums`, `Bass`, `Chords`, and `Lead` MIDI lanes if the project has no lanes yet. Clicking again rolls fresh variations.
  * Scales section lengths proportionally to the requested duration at the current project BPM and applies mood/genre shaping (`OctaveLift`, `PreDropMute`, active-layer density, and EQ tilt).
  * Writes real transition automation: `laneGain` automation lanes for Intro fade-ins, Build swells, and Outro fade-outs, Build MIDI note velocity ramps (`0.60x` -> `1.00x`), and scaled audio cell gains across transitions.
* **`BUILD MIX BUS` (`MixerCore` Integration)**: Creates or reuses a `PG MIX BUS` audio lane with `MixerCore` and automatically patches up to 16 active lanes with role-balanced initial gains.
* **Custom Brains (`.pgbrain` JSON models)**: Use **`LOAD BRAIN`**, **`SAVE BRAIN`**, and **`CLEAR BRAIN`** in the bottom Composer bar to swap in custom genre models overriding spectral/dynamic targets (`target`), section arrangement (`arrangement`), and per-role section rules (`roleRules`: `active`, `buildHpf`, `octaveLift`, `preDropMute`, `gainScale`, `sourceSlot`). Starter brains live in `PlasticGenBrains/` (`techno_warehouse.pgbrain`, `hiphop_boom_bap.pgbrain`).
  * **Building custom brains (`tools/train_pgbrain.py`)**: Pure-Python CLI script (uses `numpy` automatically if installed for faster FFTs) that scans a folder of MIDI stems (`.mid`/`.midi` from any DAW for BPM range, bar length, roles, and per-section activity) and/or 16/24/32-bit PCM `.wav` files (for 4-band spectral balance, crest factor, low-mid mud, and mono-sub check):

    ```bash
    python3 tools/train_pgbrain.py --input ./my_tracks --name "Deep Techno" --genre "Techno" --output deep_techno.pgbrain
    ```
* **Project persistence**: Genre, mood, target duration, target purpose, `AUTO-CORRECT`, `LIVE ANALYSIS`, and per-lane role overrides / `AUTO` toggles save inside the project XML under `<PLASTICGEN>`.

### Preferences & GPU-accelerated OpenGL GUI

Open **Preferences** from the top bar for four tabs:

* **AUDIO** – Audio device type, output/input devices (up to 32 inputs), sample rate, buffer size, **`SET AS DEFAULT`** button (persists the active audio configuration for future launches), and the **GPU-accelerated UI (OpenGL)** toggle (`<userApplicationData>/FKStrackerStudio/gpu_ui.xml`).
  * **GPU-accelerated OpenGL GUI**: When enabled, FKStracker Studio attaches a `juce::OpenGLContext` to offload UI drawing (timeline, waveforms, piano roll, and meters) to the GPU, leaving more CPU headroom for audio and plugins. Audio DSP and VST3 plugins always run on the CPU for deterministic low latency.
* **MIDI** – MIDI Clock In/Out routing.
* **AUDIO** – Audio device selector (up to 32 output channels), latency meter, recording delay offset, **Headphones** separate stereo cue output pair (`Out 3-4`+, routes DustyDeck `HP` cue decks exclusively to headphones and not Master), default audio settings save, and optional GPU OpenGL UI toggle.
* **SORTER** – Unified directory and plugin manager with **Sample Browsing Directory** (synced with the docked Sample Browser), **Output Directory** (recordings and exports; defaults to `<appData>/FKStrackerStudio/Recordings`), custom VST3 scan directories, **out-of-process crash-proof VST3 scanner** (child-process `--scan-vst3` probe with 15 s timeout and auto-blacklist), **Clear Blacklist** button, and discovered plugin list.
* **MANUAL** – Scrollable built-in quick reference manual.

## Building and installation

Requires **CMake >= 3.22** and a **C++17** compiler. **JUCE 8.0.4** is fetched automatically via `FetchContent`. On Windows, Steinberg's ASIO SDK is enabled via `FKS_ENABLE_ASIO=ON` (GPLv3) and MSVC builds with `/MP /utf-8`.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 2
```

(Linux uses `--parallel 2` to stay within runner memory limits; macOS builds universal `arm64;x86_64` binaries on `macos-15-intel` with `--parallel "$(sysctl -n hw.ncpu)"`.)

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
│   ├── Assets/ (fks_icon.png, fks_icon.ico, logo.png)
│   └── Studio/
│       ├── StudioEngine.h / StudioEngine.cpp
│       ├── StudioMain.cpp
│       ├── ArrangerView.h / ArrangerView.cpp
│       ├── SequencesView.h / SequencesView.cpp
│       ├── MixerView.h / MixerView.cpp
│       ├── PianoRollView.h / PianoRollView.cpp
│       ├── PluginRack.h / PluginRack.cpp
│       ├── CoreEffects.h / CoreEffects.cpp
│       ├── CoreInstruments.h / CoreInstruments.cpp
│       ├── SliceTypes.h / SliceVoice.h / WaveformComponent.h
│       ├── SliceScramblerProcessor.h / SliceScramblerProcessor.cpp
│       ├── SliceScramblerEditor.h / SliceScramblerEditor.cpp
│       ├── FluxRackProcessor.h / FluxRackProcessor.cpp
│       ├── FluxRackEditor.h / FluxRackEditor.cpp
│       ├── MixerCoreProcessor.h / MixerCoreProcessor.cpp
│       ├── MixerCoreEditor.h / MixerCoreEditor.cpp
│       ├── StemSeparatorDSP.h
│       ├── StemAnalyzerProcessor.h / StemAnalyzerProcessor.cpp
│       ├── StemAnalyzerEditor.h / StemAnalyzerEditor.cpp
│       ├── StemDJMixerProcessor.h / StemDJMixerProcessor.cpp
│       ├── StemDJMixerEditor.h / StemDJMixerEditor.cpp
│       ├── Analyzer.h
│       ├── BeatToMidiProcessor.h / BeatToMidiProcessor.cpp
│       ├── BeatToMidiEditor.h / BeatToMidiEditor.cpp
│       ├── MachineDrumProcessor.h / MachineDrumProcessor.cpp
│       ├── MachineDrumEditor.h / MachineDrumEditor.cpp
│       ├── MetastasynthProcessor.h / MetastasynthProcessor.cpp
│       ├── MetastasynthEditor.h / MetastasynthEditor.cpp
│       ├── NeverSamplerProcessor.h / NeverSamplerProcessor.cpp
│       ├── NeverSamplerEditor.h / NeverSamplerEditor.cpp
│       ├── AudioClipPanel.h / AudioClipPanel.cpp
│       ├── AutomationPanel.h / AutomationPanel.cpp
│       ├── SampleBrowserPanel.h / SampleBrowserPanel.cpp
│       ├── Loudness.h
│       ├── BakeView.h / BakeView.cpp
│       ├── PlasticGenEngine.h / PlasticGenEngine.cpp
│       ├── PlasticGenView.h / PlasticGenView.cpp
│       ├── DustyDeckEngine.h / DustyDeckEngine.cpp
│       └── DustyDeckView.h / DustyDeckView.cpp
├── PlasticGenBrains/
│   ├── techno_warehouse.pgbrain
│   └── hiphop_boom_bap.pgbrain
├── tools/
│   └── train_pgbrain.py
├── Tests/
│   ├── engine_test.cpp
│   ├── fx_test.cpp
│   └── loudness_test.cpp
└── .github/
    └── workflows/
        ├── build-windows.yml
        ├── build-macos.yml
        └── build-linux.yml
```

## License

The JUCE-linked **FKSstudio** and **FKStracker** source code is licensed under the **GNU General Public License v3 (GPLv3)**. Trademarks, logos, and branding—as well as separately licensed products and standalone tools (**PlasticGen Brain Creator**, **SliceScrambler**, and **DustyDeck**)—are governed by their own separate licenses/terms. See [LICENSE](https://www.google.com/search?q=LICENSE) for full details and third-party notices.

**Ownership of Music:** All music, audio, MIDI patterns, and other creative works created with FKSstudio belong solely to the **Musician/Creator** who made them. FKSstudio claims no ownership, copyright, or royalties over your original output (subject to the terms of any third-party samples, instruments, or plugins you choose to use).

## Recent Updates

### 2027-01-02

* **PlasticGen — Conventional Music Theory Writer (`PlasticGenEngine`, `PlasticGenView`)**:
  * Added a 3-way composer mode switcher: **Arranger** (existing cells), **RandomGen** (built-in random pattern generators), and **Theory Writer** (conventional music theory).
  * Added **KEY** (`Auto Key`, `C`–`B`) and **SCALE** (`Auto Scale`, `Major`, `Natural Minor`, `Harmonic Minor`, `Dorian`, `Phrygian`, `Lydian`, `Mixolydian`, `Minor Pentatonic`) selectors synced with `.pgbrain` v2 `composerDefaults` (`theoryKey`, `theoryScale`).
  * Theory Writer generates harmonically locked 4-bar diatonic progressions, voice-led triads/7ths (pads, stabs, or broken arpeggios), functional basslines (roots/fifths/passing tones), call-and-response melodies anchored to chord tones, and genre-authentic drum grooves.
* **PlasticGen — PG-Infusion Across All Cells (`Processor`, `PlasticGenEngine`, `ArrangerView`, `SequencesView`, `Editor`)**:
  * Added **PG-Infusion (4 Iterations)** to right-click popup menus on **Arranger** cells (MIDI/VST/Tracker + Tracker iteration squares), **Sequences** slots (MIDI/VST/Tracker), and **Tracker** cell iteration buttons (works in both standalone `FKStracker` VST3 and inside `FKSstudio`).
  * Auto-detects key/scale from the main cell's pitch-class histogram (or respects PlasticGen's chosen **KEY**/**SCALE**), detects drum cells to keep percussion locked to drum pitches, and writes 4 music-theory-guided iterations (groove/echo, time-division subdivisions, harmonic/octave lift, and turnaround/fill cadence).
* **Brain Trainers (`PlasticGenBrainCreator/brain_creator.py`, `FKSstudio/tools/train_pgbrain.py`)**:
  * Added `theory_writer` mode plus **Theory Key** / **Theory Scale** GUI dropdowns and `--key` / `--scale` CLI flags storing `theoryKey` and `theoryScale` in `.pgbrain` v2.
* **MasterRack v3 — 1-2-3 Mastering Desk & 4096-pt Spectrum Fix (`MasterRackProcessor`, `MasterRackEditor`)**:
  * Rebuilt MasterRack around a 1-2-3 workflow: Volume + Foundation tilt EQ + THD + DR gauge, calibrated Tone Stack (Bass/Mid/Treble/Presence), Cleanup/M-S (Low/High Resonance cuts, dynamic De-Esser, Mono Maker, Stereo Enhance), 4-Mode Glue Comp (Link + 86–100% Mix), and a 4x True-Peak look-ahead Limiter with Turbo.
  * Preserved ITU-R BS.1770-4 **LUFS-S/I**, **True Peak dBTP**, **Phase Correlation**, and latency-aligned **A/B loudness-matched bypass**.
  * Fixed the left-edge vertical cliff in the spectrum analyzer by raising `kScopeSize` / `kFftSize` from `1024` to `4096` and rendering a continuous 256-point log-frequency curve from `20 Hz` to `20 kHz`.
* **Tracker UI & Workflow (`Processor`, `Editor`)**:
  * Pattern length is now manually adjustable from `1` to `128` lines via the editable `LINES` box or `-` / `+` buttons (`Shift`+click steps by `8`).
  * Renamed `PATTERN` label to `CELL` and converted `RUN` into a compact `36 x 28` play/stop `SymbolButton`.
  * Fixed `lengthBox.hasKeyboardFocus(true)` MSVC `C2039` error.
* **Audio Lane Auto-BPM & Waveform Fix (`AudioClipPanel`, `ArrangerView`)**:
  * Audio cells now analyze BPM in the background via `DustyDeckEngine::estimateBpm` with thread-safe caching (skipping duplicate threads and caching negative results).
  * Fixed audio cell waveform rendering with 64-bit indexing and stereo peak envelopes honoring gain, reverse, and offset.
* **General Revision Fixes**:
  * Fixed `playHead` shadowing warning (`C4458`) in `FluxRackProcessor.cpp`.

**Last updated: 2027-01-01**

* **Tracker Master Stretcher Selection & Safety Guards**: The **STRETCH** selector now controls the **master** time-stretcher used by `TIME` modes (**Keep tempo** / **Fit to lines**) as well as the `S` note effect—defaulting to **Warper** while letting you switch between **Paulstretch**, **WSOLA**, **Signalsmith**, **Paulstretch+**, **Granular**, and **ESOLA** for distinct whole-track stretching characters. Added null, allocation, and bounds guards across `TrackerEngine.h` (`selectAlgo`, `renderWarp`) and `StretchAlgos.h` (`WsolaStretcher`, `PaulOriginalStretcher`, `GranularStretcher`) to prevent crashes on first sample load or mid-playback algorithm switches.

* **Default Master Gain (`-3.0 dB`)**: Lowered **FKSstudio**'s default master gain from `0.0 dB` (`1.0`) to **`-3.0 dB`** (`defaultMasterGain = 0.70794578f`) across startup, **New Project**, missing-attribute XML loads, **PlasticGen Reset Timeline**, and Master fader double-click reset.

* **Startup Window Overlay (`FKSstudio`)**: Launching FKSstudio now opens a centered, Bake-tab-styled startup card over a softly blurred/dimmed snapshot of the live workspace. Includes a persisted **Recent Projects** list (up to 12 `.fks` entries in `recent_projects.xml` with `MISSING` badges), a **Demo Song Project** slot (auto-detects bundled `Demo/*.fks` + samples next to the app, in `Contents/Resources/Demo` on macOS, or in app data), **New Project** and **Load Project...** buttons, live **Driver / Output Device / Sample Rate / Buffer Size** controls hooked to `deviceManager`, and **All Audio Preferences...** (`X` or `Esc` dismisses).

* **Dusty Lanes & Live Deck Recording (`DUSTY A`–`DUSTY D`)**: Added **`Dusty Lanes (Decks A-D -> Mixer)`** to the Arranger `+ ADD LANE` menu (`LaneType::dusty`), routing each DustyDeck channel separately into its own coral-accented mixer strip with `fxRack`, pan, mono, mute/solo, and peak metering (no double-audio on master). Fixed the Dusty lane header icon to open **DustyDeck** instead of Tracker view, and added stereo 24-bit WAV recording (`dusty_laneN_*.wav`) directly onto armed Dusty lanes with live waveform previews.

* **Track FX EQ Spectrum Visualizer & Cell-Style Buttons**: Added a subtle, real-time 1024-pt Hann-windowed FFT spectrum visualizer behind the EQ grid (20 Hz–20 kHz, `-72` to `-3 dB`, smooth attack/release ballistics so grid lines stay clear). Restyled all Track FX buttons to match Tracker's beveled cell-button aesthetic with top LED slots, renamed `XOVER` to `CROSSOVER`, and fixed the MSVC `reduceClipRegion(Rectangle<float>)` build error.

* **FKStracker Built-In Manual, Icon Buttons & Default Size**: Added a `?` button in **FKStracker** VST3 and standalone that opens a resizable, FKS-themed built-in manual window. Changed the default VST3 startup window size to **`1580 x 920`** so every control is visible without clipping. Converted `SCAN`, `SAVE CHOPS`, `AUTO`, `SEND`, and `RECV` to compact symbol buttons, removed the redundant `KEYS` hint line, and made the sample library list taller.

* **Automation Indicators & Full PlasticGen Reset**: The Automation tab now marks tracks with `[AUTO:N]` (or `[N]` empty stubs) and draws rounded point-count pills (e.g. `12p`) next to `LFO`. **PlasticGen Reset Timeline** now clears all automation lanes, trims, energies, master limiter/trims, suggestions, plans, and resets lane gain/pan/mono and master gain with an undo snapshot.

* **Cross-Platform Build & Audio Path Fixes**: Replaced `juce::jmin<size_t>` in `PlasticGenEngine.cpp` with `std::min<size_t>` to fix macOS ARM64 Clang NEON compilation, fixed the segmented tracker `mono` downmix loop bounds (`s < segment`), and added a `std::isfinite` guard after `lane->fxRack.process(part)`.

* **Sub-Lane Track Pattern Copy/Paste (Arranger)**: Click any Tracker sub-lane cell (`T1`–`T8`, populated or empty) inside a clip on the Arranger to select it (white outline), then press **Ctrl+C** / **Ctrl+V** to copy and paste that track's pattern lines across any cell, track (`T6` → `T3`), or Tracker lane (`LANE 1` → `LANE 2`). Press **Delete** / **Backspace** to clear the selected track's lines.

* **Sequences Tracker Menu & Navigation**: Right-clicking an empty Tracker cell in **Sequences** opens the same **Place Cell `XX`** menu of non-empty Tracker patterns as Arranger (**Change Cell** submenu on occupied cells). Double-clicking a Tracker cell in Sequences opens that lane and pattern in **Tracker** view.

* **Tracker Playback Gating & Clean Reset**: Hitting Play from **Sequences** or **Arranger** no longer starts empty Tracker lanes; free-run play only engages on **Tracker** view when neither Arranger nor Sequences contains Tracker cells (unless Tracker's **RUN** button is latched). Stopping or deleting the last Tracker clip cleanly resets the line cursor and `arrangerPattern` state.

* **Piano Roll Per-Lane Switching & Undo**: Selecting a MIDI/VST lane on Arranger or Sequences now immediately switches the Piano Roll to that lane's own notes, name, `INST:` label, and `UI` toggle (even on empty lanes or clips of the same length). Added missing Undo snapshots and dirty flags for Arranger MIDI/VST clip and iteration edits.

* **PlasticGen Iterations & `.pgbrain` v2 Brain Creator**: PlasticGen Writer mode now generates `1–4` cell iterations with role-appropriate cycle modes (`M>1>M>2>M>3>M>4` for Kick/Drums and Bass/Sub, `M>1>2>3>4` for others); Arranger mode preserves SEQ slot iterations; trimming, Octave Lift, Build velocity ramps, and Transpose suggestions apply across all custom iterations. Upgraded `.pgbrain` export to **v2** (backward-compatible with v1) to infer real `octaveLift`, `preDropMute`, velocity/gain `gainScale`, `sourceSlot`, `cycleMode`, `useIterations`, measured crest/low-mid dynamics, `mood`, ISO timestamp, and `stats`, with richer load/save status summaries.

* **MIDI/VST Cell Iterations & Cycle Modes**: Added **`M` (Main)** + **`1–4`** iteration buttons, **`CYCLE`** toggle, and two Tracker-style cycle modes (**`M>1>2>3>4`** and **`M>1>M>2>M>3>M>4`**) across **Sequences** (button steps `C` → `1-4` → `ALT` → `C`), **Arranger**, and **Piano Roll**. Unedited iterations mirror the main cell; editing any iteration `1–4` forks and permanently persists its own notes, and selecting `M` or `1–4` switches off auto-cycle so playback and editing stay locked to that iteration.

* **Drag-and-Drop Merge / Replace & Duplicate Overwrite**: Dropping one cell onto another existing cell in **Arranger** or **Sequences** now prompts **Merge**, **Replace**, or **Cancel** (merging keeps duplicate notes once and combines differences for MIDI/VST and Tracker cells; audio cells offer Replace). Duplicating onto an existing Arranger cell (`Shift+V` or context menu) now cleanly overwrites overlapping clips instead of stacking them.

* **Tracker Sub-Lane Sub-Mixer Drawer**: Clicking a Tracker sub-lane (`T1`–`T8`) in the Arranger now opens a visually distinct bottom **Sub-Mixer** drawer (`SUB` badge, recessed background, double accent bar, **OPEN TRACKER** button, and close `X`) instead of jumping to Tracker view. Each sub-lane (`T1`–`T8`) runs its own full `PluginRack` insert chain (Core Effects, Core Instruments, and VST3 plugins: add, bypass, swap, reorder, remove, open editor), gain fader, pan knob, `ST`/`MO` toggle, `M`/`S`, and post-FX stereo green/yellow/red LED meter.

* **Bake Individual & Selected Lane Stems**: Added **EXPORT MODE** on the Bake page (`Full Arrangement`, `All Individual Lanes`, `Selected Lanes`) plus a scrollable **LANES** checklist with **ALL** / **NONE** buttons. Stem exports prepare the engine once, isolate each requested lane with the full arrangement length + tail, share the same loudness/limiting/dither/metadata pipeline, and write `<prefix_><02d>_<LaneName>.<ext>` into the chosen folder.

* **Mixer Layout, Lane Colours & Standard LED Meters**: Redesigned Mixer FX slot rows with compact rectangular buttons (`B`, `<>`, `^`, `v`, `x`) and proper scrollbar insets, expanded the FX list height to show 4 full rows, moved `ST`/`M`/`S` neatly below the pan knob, and extended the fader and LED meter all the way down to the dB readout. Channel strip header bars and labels now match Arranger lane colours (`Tracker` green, `Audio` yellow, `MIDI` blue, `VST` purple), and LED meters always use standard green/yellow/red levels regardless of theme.

* **Piano Roll `Ctrl+wheel` Zoom & Sequences Progress Sync**: Added `Ctrl+wheel` (`Cmd+wheel` on macOS) horizontal zooming anchored under the cursor (`20`–`320 px/beat`, velocity lane synced). Fixed the thin bottom progress line on Sequences cells to track `posBeats - seqStartBeat` so it matches the exact part playing.

* **Tracker Track FX Faders & DustyDeck Hardware Buttons**: Unified Tracker **Track FX** tab sliders with the recessed fader style (tick marks, dark slot, rounded cap with center slit). Updated **DustyDeck** buttons (both inside FKSstudio and standalone) to match Tracker's tactile beveled hardware button styling with top LED slots.

* **Tracker Sub-Lanes on Arranger**: Active Tracker tracks (`T1`–`T8`) automatically appear as indented sub-lanes beneath their parent Tracker lane (empty tracks stay hidden). Each sub-lane displays the loaded sample name, track colour, live mini peak meter, working **M**/**S** toggles routed to that track's APVTS parameters, and clip step-activity previews.

* **Master BPM Automation**: Added **Master: BPM** (`20–300 BPM`) to the Automation tab alongside **Master: Gain**, supporting manual points, LFOs, waveform presets, recording, and live top-bar BPM readout sync.

* **Arranger & Sequences Lane Selection**: Clicking anywhere on an Arranger lane's name bar or empty header gap selects the lane and opens its bottom editor tab (`AudioClipPanel` for Audio lanes, `Piano Roll` for MIDI/VST lanes) while keeping double-click-to-rename intact. Sequence lane headers are now selectable with accent highlighting and open the full Piano Roll on MIDI/VST lanes.

* **Sequence Cells Restart from Beat 0**: Stopping and re-triggering a sequence cell (or pressing global Play) now restarts playback cleanly from beat 0 across audio, internal MIDI/VST, external MIDI, and Tracker sequence slots instead of resuming mid-loop from the global transport position.

* **Automation Ready-to-Apply Waveforms**: Added 6 one-click preset buttons (**Saw Down**, **Sine**, **Square**, **Bounce**, **Exp Up**, **Exp Down**) to fill the selected or active automation lane with undo support.

* **DustyDeck Monitor Mode (`HP` / `SP+H`)**: Added a monitor mode selector on the headphone level card in both FKSstudio and DustyDeck standalone to toggle between **Headphones Only** (master + cue mix) and **Speaker + Headphones** (clean master on speakers, PFL cue on headphones), persisted in project/app XML.

* **Tracker Visual Polish, Mixer Faders & Live LED Meters**: Added DustyDeck-inspired recessed faders with 5 tick marks and track/accent caps across the Tracker, 16-segment `MiniTrackMeter` LED strips under each track fader polled at 30 Hz, matte `DustyPadLookAndFeel` clip pads with top LED indicators, and subtle panel bezels without changing the existing layout.

* **Audio Editor In-Place Split, Normalize & Fades**: Splitting now slices the actual audio buffer using selection bounds, cursor, playhead, or center. Added **Divide in place** (`2/3/4/8` equal slices), **NORM** (`-0.4 dB`), and raised-cosine **F-IN** / **F-OUT** buttons and context menu actions.

* **Piano Roll Divide in Place & Tab Navigation**: Added a **Divide in place** note submenu (`Into 2/3/4/6/8 equal`, `By snap grid`). **Tab** cycles `Tracker -> Arranger -> Sequences`; **Shift+Tab** cycles `Mixer -> Piano Roll / Audio Editor -> Automation`.

* **Arranger Lane Colours & Plugin Format Support**: Unified lane accent colours (`Tracker` green, `Audio` yellow, `MIDI` blue, `VST` purple) across Arranger and Sequences. Enabled `JUCE_PLUGINHOST_AU=1` on macOS and generalized plugin scanning/badges beyond VST3.

* **NeverSampler Core Instrument**: Added **NeverSampler** (`core.neversampler`, `0x464B5305`), a 16-pad (4x4 MPC-style bottom-up layout, MIDI `C1`–`D#2`) sampler with drag-and-drop sample loading from both the FKS Sample Browser (`fks-sample:`) and OS file manager, waveform preview with start/end trim shading, 32-voice polyphony, `One-Shot`/`Gate` modes, choke groups (`1`–`4`), reverse, pitch (`-24` to `+24 st`), mute/solo, per-pad **ADSR** with curve preview, stereo TPT **SVF filter** (`OFF`/`LP`/`HP`/`BP`), **3-band EQ** with curve preview, master soft limiter + LED peak meter, FKS theme integration, and **SAVE KIT** / **LOAD KIT** (`.fkskit` XML manifest plus sibling `<KitName>_samples/` folder with relative paths).

* **Tracker Stretch & Stability Fixes**: Added `Warper` to the `STRETCH` selector and defaulted startup/new tracks to `Warper` while keeping `TIME` modes (`BPM`/`FIT`) strictly on the transient-preserving `Warper` and keeping the 6 `StretchEngine` algorithms (`Paulstretch`, `WSOLA`, `Signalsmith`, `Paulstretch+`, `Granular`, `ESOLA`) dedicated to the `S` command. Pre-allocated `WsolaStretcher` tail buffers off the audio thread, added null/allocation/frame-count guards across `Stretcher` and `StretchAlgos.h`, reset track voices on `loadSample()`, and fixed the Linux GCC `juce::jmin` `juce::int64` mismatch in `NeverSamplerProcessor.cpp`.

* **Arranger-to-Tracker Playback Crash Fix**: Replaced 30 Hz `patternLock`-heavy `trackHasData()` scans with lock-free atomic `trackPatternDataMask` bitmasks in `Source/Processor.h/.cpp`, skipped `TimelineCanvas::timerCallback()` when hidden, null-guarded `getClips()`, and ensured `showPage(ActivePage::tracker)` falls back to a valid Tracker lane.

* **Metastasynth Core Instrument & MIDI Hot-Plug**: Added **Metastasynth** (`core.metastasynth`), a native 12-voice dual-oscillator synth with TPT SVF filter, dual ADSRs, LFO, stereo chorus, reverb, and 6 presets. Added automatic external MIDI device hot-plug detection and auto-reconnect.

* **Sequences External MIDI & I/O Routing**: Active sequence MIDI cells send directly to the lane's configured external MIDI Out (including loop wrap-around, pitch bend, CC1 modulation, and round-trip latency compensation). Every sequence lane header now includes an **I/O** button for MIDI In/Out, channels, target lane, Audio In (mono/stereo), and Input Monitor.

* **Sequences Cell Drag-and-Drop**: Grab and drag any populated sequence cell to move it to an empty slot or swap with an occupied slot (hold **Ctrl/Cmd** to copy).

* **Lane, Cell & Scene Renaming**: Right-click any lane header, arranger clip, sequence cell, or scene header to rename it. Custom names persist across undo/redo and project XML saves.

* **Per-Lane & Per-Cell MIDI Settings Memory**: Both lanes and individual clips/sequence cells remember their MIDI settings (channels, target lane, snap grid, and default velocity) across undo/redo and saved sessions.

* **Piano Roll Instant Audition & Low-Latency MIDI**: Placing, brushing, clicking, vertically dragging, or playing piano-roll keys auditions notes instantly. External MIDI Out dispatches directly via `sendMessageNow()` with live `masterRack` latency compensation.

* **MIDI File Drag-and-Drop**: Drag `.mid`/`.midi` files from the OS or docked Sample Browser onto MIDI/VST clips to replace notes, or onto empty lane space to create a new clip.

* **MechDRUM v2**: Added per-channel **Mute (`M`)** and **Solo (`S`)** buttons, cleaner headroom with a soft-knee safety limiter (zero crush/drive by default), and 4 selectable engine modes: **TR-808**, **TR-909**, **TRX Clean**, and **MD Grit**.

* **Core MIDI FX & VST MIDI Routing**: Added 6 built-in Core MIDI Effects (`MIDI Arpeggiator`, `MIDI Chord Trigger`, `MIDI Transpose`, `MIDI Scale Quantize`, `MIDI Humanizer`, `MIDI Note Echo`) and automatic MIDI output detection/routing from VST plugins.