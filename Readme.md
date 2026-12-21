FKStracker & FKSstudio

FKStracker is an eight-track, sample-based tracker instrument available as a VST3 plugin and standalone application.

Notes run down the screen and tracks run across. Each pattern line can contain a note, slice, velocity and effect command. Effects are timed within the line, allowing a note to start late, stop early, change pitch, or alter its playback behavior while it is playing.

FKStracker Studio extends the tracker into a multi-lane arrangement environment. It allows several independent tracker instances to play together, with clips arranged on a timeline and synchronized through the Studio transport or MIDI clock.

---

Contents

- "FKStracker" (#fkstracker)
- "Samples and playback" (#samples-and-playback)
- "Time and pitch modes" (#time-and-pitch-modes)
- "Tracker effects" (#tracker-effects)
- "Effect parameters" (#effect-parameters)
- "Effect keyboard and mouse editing" (#effect-keyboard-and-mouse-editing)
- "Track FX" (#track-fx)
- "Track outputs and DAW routing" (#track-outputs-and-daw-routing)
- "Oscilloscope" (#oscilloscope)
- "Colour themes" (#colour-themes)
- "Mute, solo and automation" (#mute-solo-and-automation)
- "Clip launcher" (#clip-launcher)
- "Editing patterns" (#editing-patterns)
- "Sample library" (#sample-library)
- "Undo and redo" (#undo-and-redo)
- "Standalone application" (#standalone-application)
- "FKStracker Studio" (#fkstracker-studio)
- "Building and installation" (#building-and-installation)
- "Tests" (#tests)
- "Known limitations" (#known-limitations)
- "Project layout" (#project-layout)
- "License" (#license)

---

FKStracker

FKStracker is the main tracker instrument.

It provides eight independent sample-based tracks. Each track has its own sample, pattern data, playback settings and effects.

Pattern structure

Each line can contain:

- Note – the pitch to play.
- Slice – the selected region of the loaded sample.
- Velocity – the note's velocity.
- Effect – an effect command and its two hexadecimal parameters.

The track is monophonic: triggering a new note fades the previous note out, like a traditional tracker channel.

A command on a line without a note acts on the note that is still sounding. This allows slides, stretching and note cuts to be programmed on otherwise empty lines.

"C00" on an empty line is a note-off.

Effect timing

Each pattern line is divided into 6 ticks.

Tick-based effects, including arpeggio, slides, retrigger, delay and cut, operate on these ticks. Roll, vibrato and tremolo operate continuously per sample.

Effect values use two hexadecimal digits: "x" followed by "y".

For example:

- "S28" means x = 2, y = 8.
- "C03" means a note cut after 3 ticks.
- "D02" delays a note by 2 ticks.

Effect lifetime

Every effect belongs to the note it is written next to.

The track does not carry effect settings over to the next note. A new note starts clean: no stretch, forward playback, full level and centred pan.

There are two effect lifetimes:

- Line effects – vibrato, slides, arpeggio and similar effects stop at the next line. The pitch or volume they have changed remains with the sounding note.
- Note effects – stretch, reverse, level and pan remain active for the lifetime of that note.

---

Samples and playback

Each track can load and play its own audio sample.

Supported drag-and-drop formats include:

- WAV
- AIFF
- FLAC
- OGG
- MP3

Drop an audio file over a track's column to load it into that track. Dropping anywhere else loads it into the selected track.

Dropping several files fills successive tracks starting from the drop target.

Clear Sample

CLEAR SAMPLE, next to LOAD SAMPLE, removes the sample from the selected track and resets its trim, slices and sample settings.

The pattern is preserved.

Sample slices

Samples can be divided into slices for triggering different sections of the same audio file.

The slice number is part of the pattern cell and moves with the note when editing or copying cells.

Sample offset

Effect "9" sets the starting position within the selected slice:

"xy" = position as a fraction of the slice, where "00" is the beginning and "FF" is near the end.

Extend

The Extend command changes the slice count for an individual note, independently of the sampler's normal slice count.

Available counts:

"1, 2, 4, 8, 16, 32"

---

Time and pitch modes

Each track has a TIME mode beneath its sample controls.

The modes determine how sample playback responds to pitch and tempo.

Original speed

The default mode and the playback behavior used by older projects.

Pitch and playback speed move together, like a record:

- Lower pitch also slows the sample.
- Higher pitch also speeds it up.

Keep tempo

Pitch changes without changing playback speed.

Set SAMPLE BPM to the tempo at which the sample was originally made. The sample then follows the project tempo, whether that tempo comes from the host or the plugin's own transport.

For example, a 120 BPM loop follows a project running at 90 BPM or 140 BPM.

Setting SAMPLE BPM to "0" makes the sample play at its own speed.

Fit to lines

The entire sample region is stretched to last a specified number of pattern lines, regardless of pitch.

FIT TO LINES determines the duration:

- "0" uses the pattern length.
- A value of "32" makes the sample span exactly 32 lines.

The sample continues following the project tempo.

AUTO

AUTO calculates the number of lines that matches the sample's length at the current tempo.

In Keep tempo mode, AUTO calculates the sample BPM instead.

Loops are rounded to whole beats.

How tempo-preserving stretching works

The tempo-preserving modes use a time-domain stretcher based on WSOLA (Waveform Similarity Overlap-Add).

The stretcher lays short, overlapping grains of audio end to end at the speed required by the tempo. Each grain is nudged to line up with the previous waveform, helping keep drums and loops tight.

A resampler then applies pitch independently, with the stretcher compensating for the resulting speed change.

At unchanged pitch and tempo, the signal passes through as it is.

Extreme stretching, beyond approximately half or double speed, or extreme pitch changes can sound increasingly processed. Sustained tones may develop a slight warble.

For more extreme spectral smearing and freezing, use the separate "S" tracker effect.

In the two warped TIME modes, note pitch, TUNE, slides, glide, arpeggio, vibrato and roll pitch steps change pitch without changing the tempo.

The "S" effect operates on top of these modes and controls playback speed itself while active.

---

Tracker effects

Effects are entered directly into the pattern grid.

Command| Effect| Values| Duration
"S"| Time stretch| "xy": "00" off, "FF" freeze; otherwise "2^(xy/20)"| Note
"W"| Stretch window size| "x": 0–4, from 46 ms to 740 ms| Note
"0"| Arpeggio| Root, "+x", "+y" semitones, stepping each tick| Line
"1"| Slide up| "xy/32" semitones per tick| Line
"2"| Slide down| "xy/32" semitones per tick| Line
"B"| Glide to next note| "x" speed| Line
"4"| Vibrato| "x" speed, "y" depth| Line
"7"| Tremolo| "x" speed, "y" depth| Line
"A"| Volume slide| "x" up, "y" down, per tick| Line
"L"| Note level| "00"–"FF"| Note
"8"| Pan| "00" left, "80" centre, "FF" right| Note
"9"| Sample offset| "xy/256" into the slice| Note
"R"| Retrigger| Every "x" ticks, "y" fades each hit| Line
"E"| Note roll| "x" repeats per line, for "y" lines| "y" lines
"D"| Note delay| "x" ticks, 0–5| Note
"C"| Note cut / off| "x" ticks, 0–5| Line
"F"| Reverse| "00" forward, anything else backwards| Note

Note roll – E

"E" repeats a note several times within a line.

- "x" determines the number of repeats per line.
- "y" determines how many lines the roll lasts.

Additional roll controls are available below the command row.

Volume step

Changes the level of each successive hit from -100% to +100%.

- Negative values create a decay.
- Positive values create a crescendo.

Pitch step

Adds semitones to each successive hit, from -12 to +12.

The result can be a rising or falling roll. Pitch returns to normal when the roll ends.

Gate

Controls how much of each repeated hit sounds before it closes, from 5% to 100%.

A value of "0" means full gate.

Time stretch – S

The "S" effect is a separate spectral stretching effect, not the WSOLA tempo-preserving TIME mode.

It divides the sound into overlapping windows, keeps their spectral magnitudes while randomizing their phases, and reconstructs the windows as the read position moves through the slice more slowly than the output.

The result is a smooth, evolving texture rather than simply a slowed-down copy.

Examples:

- "S28" – stretch amount 4×.
- "S3C" – stretch amount 8×.
- "S50" – stretch amount 16×.
- "S78" – stretch amount 64×.
- "SFF" – freeze the sound at its current position.
- "S00" – turn stretching off.

Additional controls:

Window

Controls the analysis window size.

- "0" uses the default or the value set by "W".
- "1" to "5" selects approximately 46 ms to 743 ms.

Small windows preserve transients and drums. Larger windows produce a softer, more washed-out sound.

Start position

Selects the position in the slice from which the stretcher reads, from 0% to 100%.

With "SFF", this determines which moment of the sample is held.

Blur

Smears the spectrum, turning tonal material into softer textures.

Mono

Controls phase sharing between left and right channels.

- "0" retains full stereo width.
- "100" makes left and right share their phases, producing a narrower, more focused sound.

Stretch behavior

- Put "S28" on a line with a note to stretch that note.
- The next note starts unstretched.
- "S00" on an empty line turns stretching off for the sounding note.
- With LOOP SLICE enabled, the stretched sound continues until the next note or a cut.
- With LOOP SLICE disabled, the slice stretches once and ends.
- Changing "S" during playback crossfades between the stretched and normal sound.
- Note pitch still applies, as does "F" for backwards stretching.
- Slides and vibrato on a stretched note move in steps of one window.
- Stretched notes smear their attack by half a window.

On a line without a note, changing the extra stretch controls adjusts the currently sounding stretched note. A new start position jumps to that position. A new window size applies the next time stretching starts.

---

Effect keyboard and mouse editing

The effect editor supports keyboard shortcuts and mouse-wheel control directly over tracker cells.

Quick effect keys

Keys "1"–"9" write an effect to the highlighted line:

Key| Effect
"1"| Glide
"2"| Vibrato
"3"| Arpeggio
"4"| Roll
"5"| Delay
"6"| Cut
"7"| Stretch
"8"| Retrigger
"9"| Reverse

Additional effect shortcuts:

Key| Effect
"1" or "X"| Extend
"U"| Slide up
"N"| Slide down
"T"| Tremolo
"A"| Volume slide
"P"| Pan
"O"| Sample offset
"W"| Stretch window
"L"| Note level

Hold a key and turn the wheel

Hold an effect key and turn the mouse wheel over a tracker cell to edit that effect on the cell under the mouse.

- Turning the wheel changes the current parameter.
- Clicking the mouse wheel button advances to the next parameter.
- Turning again changes the newly selected parameter.
- After the last parameter, editing cycles back to the first.
- The footer displays the selected parameter and its value.

Releasing the key resets the next editing session to the first parameter.

Holding a key does not repeatedly write the effect to the highlighted line. Only the initial key press writes it, so subsequent wheel edits are not overwritten.

Parameter order

Key| Parameters
"1" Glide| Speed
"2" Vibrato| Speed, depth
"3" Arpeggio| First note, second note (semitones up)
"4" Roll| Repeats per line, lines, volume step, pitch step, gate
"5" Delay| Ticks
"6" Cut| Ticks
"7" Stretch| Amount, window, start position, blur, mono
"8" Retrigger| Every n ticks, fade per hit
"9" Reverse| Off / on

Mouse-wheel controls

- Ctrl + wheel – changes the slice.
- Shift + wheel – changes the note.
- Wheel over grid – scrolls pattern lines.

---

Track FX

Each track has its own independent effects panel.

Click TRACK FX in the top-right corner to open the selected track's processing controls in the lower part of the window.

Settings are not shared between tracks. For example, track 1 can have a bass cut while track 4 uses compression.

Processing occurs after sample playback and tracker effects, before the tracks are mixed. Settings are saved with the project.

The track dropdown switches between tracks.

Graphic EQ

The graphic equalizer has eight control points:

- One low shelf.
- Six bell filters.
- One high shelf.

Editing:

- Drag a point to change its frequency and level.
- Hold Shift while dragging to change level only.
- Hold Ctrl while dragging to change frequency only.
- Use the wheel over a point to change its width.
- Double-click a point to flatten it.
- Use the sliders beneath the graph to set the selected point precisely.

The displayed curve represents the actual filter response.

EQ ON enables or disables the equalizer. A flat EQ has no processing cost.

Multiband compressor

The compressor uses four frequency bands separated by three crossovers.

The crossover frequencies are adjusted using the sliders above the bands.

Each band has:

- Threshold.
- Ratio.
- Attack.
- Release.
- Makeup gain.
- Bypass.
- Gain-reduction meter.

The four bands add back to the original signal exactly when no compression is occurring.

Left and right channels are linked to prevent the stereo image from moving during compression.

COMPRESSOR ON enables the compressor. It is off by default.

RESET EQ and RESET COMPRESSOR restore the selected track's respective settings to their defaults.

Saturation, Echo and Reverb

The second page of TRACK FX contains Saturation, Echo and Reverb.

The processing order is:

EQ → Saturation → Compressor → Echo → Reverb

Each effect has its own enable switch and mix control.

Saturation

A tanh soft clipper with controls for:

- Drive.
- Warmth.
- Tone low-pass.
- Mix.
- Output level.

Warmth leans the clipping curve to one side, introducing even harmonics.

Saturation runs at twice the sample rate to reduce aliasing from generated harmonics. The measured aliasing level is approximately 96 dB down, compared with 16 dB for a plain shaper.

It adds 15 samples of latency to its own track. The dry signal is delayed to match.

Echo

A stereo delay with:

- Feedback.
- Tone control to darken successive repeats.
- Ping-pong mode.
- Mix.

Delay time can be specified in milliseconds or synchronized to tracker lines.

With SYNC TO LINES enabled, the delay time is set in lines from 1 to 16 and follows the tempo.

Reverb

The reverb controls are:

- Size.
- Damping.
- Pre-delay.
- Width.
- Mix.

The algorithm is a classic Schroeder/Freeverb-style design, intended to provide a clear and smooth reverb rather than reproduce a specific hardware plate or hall.

Effect tails

Echo and reverb continue ringing after pressing Stop.

Channel Mode

Each track can operate in:

- Stereo – preserves the original stereo image.
- Mono – sums the signal to a centred mono signal.

Pan

TRACK FX includes a PAN slider for the selected track.

Double-click the slider to return to centre.

Centre leaves the sound unchanged. Panning uses a constant-power curve and is applied after the effects and mono fold.

---

Track outputs and DAW routing

In addition to the main stereo output, FKStracker provides eight additional stereo outputs:

- Track 1
- Track 2
- Track 3
- Track 4
- Track 5
- Track 6
- Track 7
- Track 8

Each output carries its individual track after volume, mute, solo and effects, but before the master level.

The main stereo output continues to carry the complete mix.

OWN OUTPUT

OWN OUTPUT in the TRACK FX panel removes the selected track from the main mix.

Use this when routing the track's individual output to another mixer channel. This prevents the track from being heard twice.

The status line on the right of the panel indicates whether the DAW has enabled the selected output.

TEST TONE

TEST TONE plays a one-second test signal through the selected track output only.

Use it to check output routing without playing a pattern.

DAW routing examples

Ableton Live

1. Create a new audio track.
2. Set Audio From to the track holding the plugin.
3. Select the plugin output, such as Track 1, in the second dropdown.

Bitwig

1. Create a new audio track.
2. Choose the track holding the plugin as the input source.
3. Select the required plugin output from its submenu.

Reaper

1. Enable 18 channels on the plugin's track.
2. The additional outputs appear as channel pairs: 3/4, 5/6 and so on.
3. Send the required channel pairs to other tracks.

FL Studio

Use the plugin wrapper's Processing / Connections tab to enable the outputs and map each one to a mixer channel.

Cubase, Studio One, Reason and Logic

Use the host's instrument output or routing dialog to enable and route the additional outputs.

DAW support varies. Some hosts require outputs to be enabled manually. Older versions of Ardour may only expose the first two VST3 outputs.

The Track FX implementation is separated from the sample engine in "Source/TrackFx.h" and has its own tests.

---

Oscilloscope

The small oscilloscope in the command panel displays the output of the selected track.

It follows track selection and waits for a rising zero crossing so a steady tone remains visually stable.

When the transport stops, the display flattens.

---

Colour themes

The theme dropdown in the top-right corner changes the interface colour.

Available themes:

Theme| Colour
Yellow| "#FCBA00"
Blue| "#0024F0"
Red| "#D12600"
Green| "#72D600"
Orange| "#FF5900"
White| "#D4FFFB"

Orange is the default.

The selected theme colour is used for the main accent. Panels, text and track colours are derived from it. The logo in the top-left corner also follows the selected theme.

The theme is a user preference remembered across projects and plugin instances.

---

Mute, solo and automation

Each track has M (mute) and S (solo) controls.

When one or more tracks are soloed, only soloed tracks are heard. Soloed tracks also determine which tracks send MIDI.

Multiple tracks can be soloed simultaneously.

Mute and solo are host parameters, so they can be automated and are saved with the project.

Every parameter within the plugin can be automated in the DAW.

---

Clip launcher

The clip selector provides two playback modes.

Immediate

Selecting a clip switches to it immediately.

Quantized

Selecting a clip queues the change. The currently playing clip continues until it reaches its end, then the new clip starts.

While a quantized change is waiting, the currently playing clip is marked with ">".

Quantized mode is intended for live performance and seamless pattern changes.

---

Editing patterns

Moving notes

Left-click a note and drag it to another line or track.

The entire cell moves with it:

- Note.
- Velocity.
- Slice.
- Effect.

The original cell is cleared.

Hold Ctrl while dropping to copy instead of move.

The grid automatically scrolls when dragging near the top or bottom edge.

Copy and paste

1. Select a cell.
2. Press Ctrl+C.
3. Select a destination line, on any track.
4. Press Ctrl+V.

The entire cell is copied, including note, velocity, slice and effect.

The slice number is constrained to the number of slices available on the destination track.

The clipboard survives closing the plugin window.

Delete and Backspace

"Delete" or "Backspace" clears the selected cell, including its note and effect.

Slider reset

Double-click any slider to return it to its starting value. Effect sliders return to zero.

Other interface controls

- Minimise – the dash in the top-right corner shrinks the window to the transport strip. Click again to restore it.
- ON TOP – keeps the plugin window above other windows. Enabled by default. It only affects a window containing the plugin by itself; docked DAW windows are left alone.

---

Sample library

The sample library provides a browser for audio files in a chosen folder.

Choose a folder once and the plugin remembers it in a per-user application settings file.

The folder setting is not stored inside projects, so moving a project to another machine does not automatically change the library location.

Controls:

- LIB FOLDER – choose the library folder.
- SCAN – rescan the folder.
- File list – displays the audio files found.
- Double-click a filename – loads that sample into the selected track.

SAVE CHOPS

SAVE CHOPS writes the original sample and one WAV file per slice into a subfolder named after the sample.

The slices are cut at the markers set in the waveform, so the saved audio corresponds to the visible slice boundaries.

---

Undo and redo

FKStracker maintains an undo history of the last 15 editing actions.

Pattern edits, note edits, sample settings, slices and tracker operations can be undone.

Older actions are discarded as new actions are added beyond the 15-step limit.

Controls:

- Ctrl+Z – Undo.
- Ctrl+Y – Redo.
- Ctrl+Shift+Z – Redo.
- UNDO / REDO buttons – available beside COPY.

---

Standalone application

Every build also produces a standalone application:

- Windows: "FKStracker.exe"
- macOS: "FKStracker.app"
- Linux: "FKStracker"

The standalone application runs without a DAW.

Download the "...-Standalone" artifact from the corresponding GitHub Actions run.

The Options button opens audio and MIDI device settings. The standalone application can also save and load the complete state.

Standalone playback uses its own RUN transport and tempo. HOST SYNC is therefore disabled.

---

FKStracker Studio

FKStracker Studio is a separate application built alongside the plugin.

It extends FKStracker with a timeline arranger and multiple tracker lanes. The tracker itself retains its controls and key bindings; Studio adds the environment for arranging clips into a song.

Download the "...-Studio" artifact from the GitHub Actions run.

Tracker lanes

Every tracker lane is a complete FKStracker instance with:

- Eight tracks.
- Sixteen clips.
- All tracker effects.
- Independent tracker state.

Use + ADD TRACKER LANE to add lanes.

Up to eight lanes are supported, giving a maximum of 64 tracker tracks. Several lanes can play simultaneously.

Arranger page

The ARRANGER page displays bars from left to right and tracker lanes vertically.

Clip placement

Double-click an empty position on a lane to place a clip there.

The placed clip plays the clip selected in that lane's clip launcher.

Clip editing

- Drag a clip – move it along the timeline.
- Drag the right edge – change its length.
- Alt + drag the right edge – resize using a single-beat grid instead of the one-bar grid.
- Right-click a clip – open the clip menu.
- Delete – remove the selected clip.
- Double-click a clip – open its tracker in the TRACKER page.

Timeline navigation

- Ctrl + wheel – zoom the timeline.
- Wheel – scroll.
- Click the ruler – place the playhead.
- Space – play or stop.

Tracker page

The TRACKER page displays the selected lane's own FKStracker window.

Use the LANE selector to choose which tracker lane to edit.

The tracker interface and its controls remain the same as the standalone tracker.

Studio transport

Studio provides:

- PLAY.
- STOP.
- Return to start.
- An independent tempo value that can be typed.

MIDI synchronization

Studio can follow an external MIDI clock, including:

- MIDI clock.
- Start.
- Stop.
- Song position.

It can also send these messages to another device.

Audio settings

Studio provides audio device settings.

ASIO is not included in the downloads because Steinberg's ASIO SDK has its own licence.

To build with ASIO support on Windows, download the SDK and configure the project with:

cmake -S . -B build -DFKS_ASIO_SDK_DIR=C:/path/to/asiosdk

Projects

Studio projects use the ".fksproj" format.

The project commands are:

- NEW.
- OPEN.
- SAVE.

Projects preserve the tracker lanes, clips and each tracker's state.

Planned Studio features

The following features are planned and are not described as currently implemented:

- Audio lanes with recording.
- Automation lanes.
- VST3 plugin lanes.

---

Building and installation

The project uses CMake and JUCE.

Windows

Requirements:

- Visual Studio 2022.
- CMake 3.22 or newer.
- A network connection for the first configure, because JUCE is fetched automatically.

Clone the repository:

git clone https://github.com/sandro611/FKSstudio.git
cd FKSstudio

Configure:

cmake -S . -B build -G "Visual Studio 17 2022" -A x64

Build:

cmake --build build --config Release

The VST3 bundle is created at:

build/FrankensteinTracker2_artefacts/Release/VST3/FrankensteinTracker2.vst3

Copy the complete ".vst3" folder into:

C:\Program Files\Common Files\VST3

Then rescan plugins in your DAW.

Cross-platform build

For a standard Release build:

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release

Linux requires the usual JUCE development packages, including:

- ALSA.
- X11.
- FreeType.
- Fontconfig.
- OpenGL.

GitHub Actions builds

GitHub Actions builds the plugin automatically on pushes. Separate workflows are provided for each operating system.

Open the repository's Actions tab, select the latest successful run and download the corresponding artifact.

Platform| Workflow| Artifact
Windows x64| "build-windows.yml"| "FKStracker-VST3" ("FKStracker.vst3")
macOS Intel and Apple Silicon| "build-macos.yml"| "FKStracker-macOS-VST3" (ZIP)
Linux x64| "build-linux.yml"| "FKStracker-Linux-VST3" (TAR.GZ)

Standalone and Studio builds are also produced by the corresponding workflows.

Installation paths

Platform| VST3 installation folder
Windows| "C:\Program Files\Common Files\VST3"
macOS system-wide| "/Library/Audio/Plug-Ins/VST3"
macOS user| "~/Library/Audio/Plug-Ins/VST3"
Linux| "~/.vst3"

On macOS, downloaded files may be quarantined. After extracting the plugin, run:

xattr -cr FKStracker.vst3

before the first plugin scan.

---

Tests

The audio engine, stretcher and effects have tests that do not require JUCE.

Run the engine tests:

g++ -std=c++17 -O2 -I Source Tests/engine_test.cpp -o engine_test
./engine_test

Run the FX tests:

g++ -std=c++17 -O2 -I Source Tests/fx_test.cpp -o fx_test
./fx_test

The Track FX module in "Source/TrackFx.h" is separate from the sample engine and has its own tests.

---

Known limitations

- Samples are loaded from their original file paths. If a file is moved, the plugin reports it as missing rather than automatically locating it. The sample library can be used to load it again.
- The sample library scans its folder when the list is redrawn. Folders containing many thousands of files may feel sluggish.
- Sample files are limited to 16 million frames.
- Extreme tempo-preserving stretching and pitch changes can sound processed, particularly on sustained tones.
- Older versions of Ardour may only expose the first two VST3 outputs.
- ASIO is not included in the distributed builds because the Steinberg ASIO SDK has a separate licence.

---

Project layout

FKSstudio/
│
├── Source/
│   ├── Shared.h
│   ├── Processor.h
│   ├── Processor.cpp
│   ├── Editor.h
│   ├── Editor.cpp
│   ├── TrackFx.h
│   │
│   └── Studio/
│       ├── ArrangerView.cpp
│       ├── ArrangerView.h
│       ├── StudioEngine.cpp
│       ├── StudioEngine.h
│       └── StudioMain.cpp
│
├── Tests/
│   ├── engine_test.cpp
│   └── fx_test.cpp
│
├── .github/
│   └── workflows/
│       ├── build-windows.yml
│       ├── build-macos.yml
│       └── build-linux.yml
│
├── CMakeLists.txt
└── Readme.md

Main source files

File| Purpose
"Shared.h"| Colours and formatting helpers
"Processor.h/.cpp"| Audio engine, pattern state and sample library
"Editor.h/.cpp"| Plugin window, layout and interface wiring
"TrackFx.h"| Track effects processing
"Studio/ArrangerView.cpp"| Studio timeline arranger
"Studio/StudioEngine.cpp"| Studio playback and arrangement engine
"Studio/StudioMain.cpp"| Studio application entry point

---

License

MIT License.

See the repository for the complete license text.

Repository: https://github.com/sandro611/FKSstudio