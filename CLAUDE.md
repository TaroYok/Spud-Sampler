# Spud Sampler: notes for Claude

JUCE 9 sampler plugin (VST3 / AU / Standalone). Owner: TaroYok. Licence: AGPLv3. README.md lists every feature.
The plan doc is https://claude.ai/artifact/3eFQsXK3NSXNiARRAtkLqn.

## Layout
- `Source/dsp/Analysis.*`: tempo + beatgrid, key (Krumhansl), transient and grid slicing, zero crossings. Plain C++.
- `Source/dsp/Render.h`: renders one slice at a tempo ratio and pitch with Signalsmith Stretch (`exact`).
- `Source/Slices.h`: the Slice struct and key mapping.
- `Source/PluginProcessor.*`: load (background) -> analyse -> slices; a renderer thread turns slices into a Bank;
  the audio thread plays voices from the Bank. Also export (slice WAV, MIDI, Print) and state.
- `Source/PluginEditor.*`: glass, waveform, slice strip, pads, info column. `Source/ui/Neon.*` comes from Potato EQ.
- `Resources/Art`: Potato EQ's pre-rendered panel (1454 x 870; windows at neon::layout).
- `tests/DspTests.cpp` (ctest) and `tests/Harness.cpp` (end-to-end checks + screenshots, Linux with xvfb).

## Owner's rules
- Work on a branch and run the tests before merging. Never push untested work to `main`.
- Batch tweaks per build.
- Never permanently delete files. Move them to a `_TO DELETE` folder.
- Ask before downloading or installing anything on the laptop.
- Commit as `127334506+TaroYok@users.noreply.github.com`.
- Show screenshots in the chat as work goes along.
- The code lives at `C:\Users\Taroy\Documents\Spud Sampler` on the laptop. Prints go to `Documents\Spud Samples`.
