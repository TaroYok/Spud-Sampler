# Spud Sampler

An open-source sampler plugin (VST3, AU, Standalone) built with JUCE. Drop in any audio file and it detects the
tempo and key. Chop it Slicex-style with every slice on its own MIDI key, then play it in time and in key with your
project, or print it to a new file.

![Spud Sampler](docs/screenshot.png)

## Features
- **Load** WAV, AIFF, FLAC, OGG and MP3 (plus M4A/AAC/WMA on Windows and M4A/AAC/ALAC on Mac). Drag a file onto the
  plugin or click Load.
- **Tempo and key detection**, with a beatgrid and a confidence score. Override them with 1/2, x2, Tap, Edit and
  Change key.
- **Slices** are markers on the waveform, with no limit. Double-click to add one, drag its tab to move it, and
  right-click to delete it, reverse it, export it or assign its key. Markers snap to zero crossings and to the
  1/16 grid (Snap menu). Scroll to zoom, and shift-scroll to move sideways.
- **Auto-slice** by transients or by grid (a 1/16 note up to 4 bars). Dull cuts at phrases, Medium at words and
  Sharp at syllables, each slice starting just before its attack. Up to 128 slices, spread over the whole file, or
  switch on "Only the zoomed-in part" to chop just the section on screen.
- **MIDI mapping**: slices map upward from middle C (C5 in FL Studio's naming) onto all keys, white keys or black
  keys. Click a slice's Key button and play a key to assign it, or let Keys > "Assign by playing" walk you through
  every slice.
- **Mono**: Keys > "Mono: one slice at a time" makes every new hit cut whatever is playing.
- **Per slice**: gain, a one-knob low/high-pass filter, attack, release, pitch, fine tune, reverse, one-shot or gate,
  poly, and cut groups.
- **Play at**: follow the DAW's tempo (Sync) or set one, and shift the key by up to 24 semitones plus cents.
  Stretching and shifting use [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch).
- **Drag out**: MIDI drags the chop into the piano roll as one note per slice in the original order. Drag a pad to
  get that slice as a WAV.
- **Print**: renders the whole file at the current tempo and key to `Documents/Spud Samples`. Click it to print the
  file and show it, or drag it straight into the DAW. An earlier print is never overwritten.
- **Stems**: splits the file into vocals, drums, bass and melody, like Serato Sample. It warns how long it will take
  first (about 0.65 x the file's length on a laptop CPU), runs in the background, and saves the stems in
  `%LOCALAPPDATA%\Spud Sampler\Stems`, so each file is only separated once. The first time, it downloads the 166 MB
  HTDemucs model to `%LOCALAPPDATA%\Spud Sampler\Models`. Click a stem pill to turn it on or off, right-click to solo
  it; slices, Print and drag-out all follow the mix. Stems > Print stems writes each stem that's on.
- The look is Potato EQ's neon on black glass, with the Topography and Soft black pearl themes and sizes from 75%
  to 125%.

## Building
You need CMake 3.22 or later and a C++20 compiler (Visual Studio 2022 on Windows).
```
cmake -S . -B build -DJUCE_DIR=<path to JUCE>     # or leave JUCE_DIR out to download the pinned JUCE commit
cmake --build build --config Release --target SpudSampler_VST3 spud_tests
ctest --test-dir build -C Release --output-on-failure
```
The built plugin is at `build/SpudSampler_artefacts/Release/VST3/Spud Sampler.vst3`. Copy it to
`C:\Program Files\Common Files\VST3\`.

On Linux, add `-DSPUD_HEADLESS_LINUX=ON -DSPUD_BUILD_HARNESS=ON` and run `xvfb-run spud_harness docs/screenshot.png`
for the end-to-end checks and screenshots. Set `SPUD_STEM_MODEL` to a downloaded `htdemucs_fp16weights.onnx` to also
run the real stem model in `spud_tests` and `spud_harness`.

## Licence
AGPLv3 (see LICENSE). JUCE is used under its AGPL option. Signalsmith Stretch and Signalsmith Linear are MIT
(`third_party/`). ONNX Runtime is MIT, downloaded when building and shipped next to the plugin binary as
`spud_onnxruntime.dll`. The stem model is [HTDemucs](https://github.com/facebookresearch/demucs) (code MIT; its author
says the weights are for research use), in the [ONNX export by StemSplit](https://huggingface.co/StemSplitio/htdemucs-onnx);
it's downloaded on first use and isn't part of this repository or the installer. Inter is under the SIL Open Font License (`Resources/Fonts/OFL-Inter.txt`). The panel artwork
comes from Potato EQ.
